#include "Pch.h"
#include "TrafficAvoidance.h"
#include <cfloat>

namespace
{
constexpr float Braking = 9.0f;
constexpr float Reaction = 0.008f;
constexpr float MinimumGap = 0.15f;
}

void TrafficAvoidance::Reset()
{
	m_Arc.clear();
	m_Nearest.fill(static_cast<size_t>(-1));
	m_LineData = nullptr;
}

TrafficTrackState TrafficAvoidance::Project(const std::vector<RACING_LINE_POINT>& line,
	const TrafficVehicle& vehicle, size_t id)
{
	const size_t n = line.size();
	size_t nearest = m_Nearest[id];
	float best = FLT_MAX;
	auto inspect = [&](size_t i)
	{
		Vector3 d = line[i].Smooth - vehicle.Position;
		d.Y = 0;
		const float distance = d.LengthSq();
		if (distance < best) { best = distance; nearest = i; }
	};
	if (nearest < n)
	{
		const size_t seed = nearest;
		for (int j = -24; j <= 24; ++j) inspect((seed + n + j) % n);
	}
	if (nearest >= n || best > 400.0f)
	{
		for (size_t i = 0; i < n; ++i) inspect(i);
	}
	m_Nearest[id] = nearest;

	// Interpolate the closest segment to avoid a stepped following distance.
	size_t segment = nearest;
	float fraction = 0;
	Vector3 projected = line[nearest].Smooth;
	best = FLT_MAX;
	for (size_t i : { (nearest + n - 1) % n, nearest })
	{
		Vector3 edge = line[(i + 1) % n].Smooth - line[i].Smooth;
		Vector3 delta = vehicle.Position - line[i].Smooth;
		edge.Y = delta.Y = 0;
		const float t = fminf(1, fmaxf(0, Vector3::Dot(delta, edge) / fmaxf(0.001f, edge.LengthSq())));
		const Vector3 error = delta - edge * t;
		if (error.LengthSq() < best)
		{
			best = error.LengthSq(); segment = i; fraction = t;
			projected = line[i].Smooth + (line[(i + 1) % n].Smooth - line[i].Smooth) * t;
		}
	}
	Vector3 tangent = line[(segment + 1) % n].Smooth - line[segment].Smooth;
	tangent.Y = 0;
	tangent /= fmaxf(0.001f, tangent.Length());
	Vector3 across = line[segment].PositiveEdge - line[segment].NegativeEdge;
	across.Y = 0;
	across /= fmaxf(0.001f, across.Length());
	auto extent = [&](Vector3 axis)
	{
		return vehicle.HalfSize.X * fabsf(Vector3::Dot(vehicle.Right, axis))
			+ vehicle.HalfSize.Z * fabsf(Vector3::Dot(vehicle.Forward, axis));
	};
	TrafficTrackState state;
	state.Station = m_Arc[segment] + fraction * (m_Arc[segment + 1] - m_Arc[segment]);
	if (state.Station >= m_Arc.back()) state.Station = 0;
	state.Lateral = Vector3::Dot(vehicle.Position - projected, across);
	state.Speed = Vector3::Dot(vehicle.Velocity, tangent);
	state.LateralSpeed = Vector3::Dot(vehicle.Velocity, across);
	state.HalfLength = extent(tangent);
	state.HalfWidth = extent(across);
	return state;
}

float TrafficAvoidance::FollowingLimit(const TrafficTrackState& follower,
	const TrafficTrackState& leader, float forwardGap)
{
	// Allow for lateral motion and body rotation before dismissing a nearby car.
	const float lateralMargin = follower.HalfWidth + leader.HalfWidth + 0.65f
		+ fminf(4.0f, fabsf(leader.LateralSpeed - follower.LateralSpeed) * 1.5f);
	if (fabsf(leader.Lateral - follower.Lateral) > lateralMargin) return Unrestricted;

	const float speed = fmaxf(0, follower.Speed);
	const float range = 12.0f + speed * 1.1f + speed * speed / (2 * 9.0f);
	if (forwardGap > range) return Unrestricted;
	const float clearance = forwardGap - follower.HalfLength - leader.HalfLength;
	// Both cars share the same brakes. Brake input is also propagated each
	// physics step, so only a short reaction allowance is needed for AI cars.
	const float leadSpeed = fmaxf(0, leader.Speed);
	const float oncoming = fmaxf(0, -leader.Speed);
	const float available = clearance - MinimumGap + leadSpeed * leadSpeed / (2 * Braking) - oncoming * Reaction;
	if (available <= 0) return 0;
	const float term = Braking * Reaction + oncoming;
	const float stoppingLimit = fmaxf(0, sqrtf(term * term + 2 * Braking * available) - term);
	const float desiredGap = MinimumGap + 0.003f * speed;
	const float trackingLimit = fmaxf(0, leadSpeed + 1.6f * (clearance - desiredGap));
	return fminf(stoppingLimit, trackingLimit);
}

void TrafficAvoidance::Plan(const std::vector<RACING_LINE_POINT>& line,
	const std::array<TrafficVehicle, VehicleCount>& vehicles, std::array<TrafficCommand, VehicleCount>& commands)
{
	commands.fill(TrafficCommand{});
	if (line.size() <= 32) { Reset(); return; }
	if (m_LineData != line.data() || m_Arc.size() != line.size() + 1)
	{
		Reset();
		m_LineData = line.data();
		m_Arc.resize(line.size() + 1);
		for (size_t i = 0; i < line.size(); ++i)
		{
			Vector3 d = line[(i + 1) % line.size()].Smooth - line[i].Smooth;
			d.Y = 0;
			m_Arc[i + 1] = m_Arc[i] + fmaxf(0.001f, d.Length());
		}
	}
	const float length = m_Arc.back();
	std::array<TrafficTrackState, VehicleCount> states;
	for (size_t i = 0; i < VehicleCount; ++i) states[i] = Project(line, vehicles[i], i);
	for (size_t i = 0; i < VehicleCount; ++i)
	{
		for (size_t j = 0; j < VehicleCount; ++j)
		{
			if (i == j) continue;
			float gap = states[j].Station - states[i].Station;
			if (fabsf(gap) < 0.01f && j < i) gap = 0.01f;
			else if (gap <= 0) gap += length;
			if (gap > length * 0.5f) continue;
			const float limit = FollowingLimit(states[i], states[j], gap);
			if (limit >= commands[i].SpeedLimit) continue;
			const float clearance = gap - states[i].HalfLength - states[j].HalfLength;
			const float proximity = fminf(1, fmaxf(0, (20.0f - clearance) / 12.0f));
			const float matching = fminf(1, fmaxf(0, (states[i].Speed - states[j].Speed + 2.0f) / 2.0f));
			const float throttleMatch = fminf(1, fmaxf(0, (states[j].Speed - states[i].Speed + 0.5f) / 0.5f));
			// Propagate braking when the remaining stopping distance becomes
			// tight. A fast-closing follower needs it even from farther away.
			const float speed = fmaxf(0, states[i].Speed);
			const float leadSpeed = fmaxf(0, states[j].Speed);
			const float reserve = clearance - MinimumGap - speed * Reaction
				+ (leadSpeed * leadSpeed - speed * speed) / (2 * Braking);
			float brakeBlend = fminf(1, fmaxf(0, (6.0f - reserve) / 4.5f));
			// A stopped leader's holding brake must not keep a slow follower
			// stopped several metres away. The speed cap controls the final approach.
			const float stoppedLead = fminf(1, fmaxf(0, 1 - leadSpeed / 0.75f));
			const float roomToCreep = fminf(1, fmaxf(0, (clearance - MinimumGap - 0.02f) / 0.15f));
			const float slowFollower = fminf(1, fmaxf(0, 3.0f - speed));
			brakeBlend *= 1 - stoppedLead * roomToCreep * slowFollower;
			commands[i] = { limit, static_cast<int>(j), brakeBlend * matching, proximity * throttleMatch };
		}
	}
}
