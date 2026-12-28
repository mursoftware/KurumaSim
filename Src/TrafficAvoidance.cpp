#include "Pch.h"
#include "TrafficAvoidance.h"
#include <cfloat>

namespace
{
constexpr float Braking = 9.0f;
constexpr float Reaction = 0.004f;
constexpr float MinimumGap = 0.10f;
}

void TrafficAvoidance::Reset()
{
	m_Arc.clear();
	m_Nearest.fill(static_cast<size_t>(-1));
	m_PassingTargets.fill(-1);
	m_PassingSides = {};
	m_PassingOffsets = {};
	m_PassCounts = {};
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
	const TrafficTrackState& leader, float forwardGap, float safetyGap)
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
	const float reaction = Reaction + safetyGap * 0.05f;
	const float available = clearance - MinimumGap - safetyGap
		+ leadSpeed * leadSpeed / (2 * Braking) - oncoming * reaction;
	if (available <= 0) return 0;
	const float term = Braking * reaction + oncoming;
	const float stoppingLimit = fmaxf(0, sqrtf(term * term + 2 * Braking * available) - term);
	const float desiredGap = MinimumGap + safetyGap + 0.0015f * speed;
	const float trackingLimit = fmaxf(0, leadSpeed + 1.6f * (clearance - desiredGap));
	return fminf(stoppingLimit, trackingLimit);
}

void TrafficAvoidance::PlanPassing(const std::vector<RACING_LINE_POINT>& line,
	const std::array<TrafficVehicle, VehicleCount>& vehicles,
	const std::array<TrafficTrackState, VehicleCount>& states)
{
	const float length = m_Arc.back();
	auto signedGap = [&](size_t from, size_t to)
	{
		float gap = states[to].Station - states[from].Station;
		if (gap > length * 0.5f) gap -= length;
		if (gap < -length * 0.5f) gap += length;
		return gap;
	};
	auto canReturn = [&](size_t i)
	{
		const float low = fminf(0, states[i].Lateral);
		const float high = fmaxf(0, states[i].Lateral);
		for (size_t k = 0; k < VehicleCount; ++k)
		{
			if (k == i) continue;
			if (fabsf(signedGap(i, k)) > states[i].HalfLength + states[k].HalfLength + 3.0f) continue;
			const float width = states[i].HalfWidth + states[k].HalfWidth + 0.5f;
			if (states[k].Lateral >= low - width && states[k].Lateral <= high + width) return false;
		}
		return true;
	};
	auto gentleAhead = [&](size_t i, float distance)
	{
		float travelled = 0;
		for (size_t k = m_Nearest[i], steps = 0; steps < line.size() && travelled < distance; ++steps)
		{
			if (fabsf(line[k].BroadCurvature) > 0.018f) return false;
			travelled += m_Arc[k + 1] - m_Arc[k];
			k = (k + 1) % line.size();
		}
		return true;
	};

	for (size_t i = 0; i < VehicleCount; ++i)
	{
		if (!vehicles[i].Automatic)
		{
			m_PassingTargets[i] = -1;
			m_PassingSides[i] = 0;
			m_PassingOffsets[i] = 0;
			continue;
		}

		const float speed = fmaxf(0, states[i].Speed);
		const float range = fminf(40, 8 + speed * 0.85f);
		const int previous = m_PassingTargets[i];
		if (previous >= 0)
		{
			const float gap = signedGap(i, static_cast<size_t>(previous));
			const float clearBehind = states[i].HalfLength + states[previous].HalfLength + 3.0f;
			const bool abandon = gap > clearBehind && (gap > range
				|| !gentleAhead(i, fminf(60, 12 + speed * 1.15f)));
			if ((gap < -clearBehind || abandon) && canReturn(i))
			{
				if (gap < -clearBehind) ++m_PassCounts[i];
				m_PassingTargets[i] = -1;
				m_PassingSides[i] = 0;
				m_PassingOffsets[i] = 0;
			}
			else
			{
				// Follow the target's lateral movement without cutting back
				// sharply while the cars are alongside.
				if (gap > -states[i].HalfLength - states[previous].HalfLength)
				{
					const float desired = states[previous].Lateral + m_PassingSides[i]
						* (states[i].HalfWidth + states[previous].HalfWidth + 1.5f);
					const float delta = desired - m_PassingOffsets[i];
					const float step = delta * m_PassingSides[i] > 0 ? 0.025f : 0.008f;
					m_PassingOffsets[i] += fmaxf(-step, fminf(step, delta));
				}
				continue;
			}
		}
		if (speed < 4) continue;

		int target = -1;
		float targetGap = range;
		const auto driver = AutoPlay::RaceDriver(i);
		const float planned = fminf(line[m_Nearest[i]].Speed, speed + 4.0f);
		for (size_t j = 0; j < VehicleCount; ++j)
		{
			if (i == j) continue;
			const float gap = signedGap(i, j);
			const float width = states[i].HalfWidth + states[j].HalfWidth + 0.8f;
			if (gap <= 0 || gap >= targetGap || fabsf(states[i].Lateral - states[j].Lateral) > width) continue;
			if (planned - states[j].Speed < driver.PassThreshold || speed - states[j].Speed < -1.5f) continue;
			target = static_cast<int>(j);
			targetGap = gap;
		}
		if (target < 0) continue;

		// Leave the normal line only where the road ahead has room to pass.
		if (!gentleAhead(i, fminf(60, targetGap + 10 + speed * 1.15f))) continue;

		float bestScore = -1;
		float bestOffset = 0;
		int bestSide = 0;
		for (int side : { -1, 1 })
		{
			const float separation = states[i].HalfWidth + states[target].HalfWidth + 1.5f;
			const float offset = states[target].Lateral + side * separation;
			auto fits = [&](size_t k)
			{
				const auto bounds = AutoPlay::AvailableLane(line[k]);
				const float clamped = fminf(bounds.Max, fmaxf(bounds.Min, offset));
				return side * (clamped - states[target].Lateral) >= separation - 0.30f;
			};
			if (!fits(m_Nearest[target])) continue;
			bool blocked = false;
			for (size_t k = 0; k < VehicleCount; ++k)
			{
				if (k == i || k == static_cast<size_t>(target)) continue;
				const float gap = signedGap(i, k);
				const float otherOffset = m_PassingTargets[k] >= 0 ? m_PassingOffsets[k] : states[k].Lateral;
				if (gap > -7 && gap < targetGap + 10
					&& fabsf(offset - otherOffset) < states[i].HalfWidth + states[k].HalfWidth + 0.5f)
					blocked = true;
			}
			if (blocked) continue;

			int samples = 0, supported = 0;
			float travelled = 0, nextSample = 0;
			for (size_t k = m_Nearest[i], steps = 0; steps < line.size() && travelled < targetGap + 10; ++steps)
			{
				if (travelled >= nextSample)
				{
					++samples;
					if (fits(k)) ++supported;
					nextSample = travelled + 3;
				}
				travelled += m_Arc[k + 1] - m_Arc[k];
				k = (k + 1) % line.size();
			}
			const float coverage = samples ? float(supported) / samples : 0;
			if (coverage < 0.80f) continue;
			const float score = coverage + (side == driver.PreferredSide ? 0.04f : 0) - 0.005f * fabsf(offset);
			if (score > bestScore) { bestScore = score; bestOffset = offset; bestSide = side; }
		}
		if (bestScore >= 0)
		{
			m_PassingTargets[i] = target;
			m_PassingSides[i] = bestSide;
			m_PassingOffsets[i] = bestOffset;
		}
	}
}

void TrafficAvoidance::Plan(const std::vector<RACING_LINE_POINT>& line,
	const std::array<TrafficVehicle, VehicleCount>& vehicles, std::array<TrafficCommand, VehicleCount>& commands,
	float safetyGap)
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
	PlanPassing(line, vehicles, states);
	for (size_t i = 0; i < VehicleCount; ++i)
	{
		for (size_t j = 0; j < VehicleCount; ++j)
		{
			if (i == j) continue;
			float gap = states[j].Station - states[i].Station;
			if (fabsf(gap) < 0.01f && j < i) gap = 0.01f;
			else if (gap <= 0) gap += length;
			if (gap > length * 0.5f) continue;
			TrafficTrackState follower = states[i], leader = states[j];
			const float width = follower.HalfWidth + leader.HalfWidth + 0.8f;
			const float lateral = follower.Lateral - leader.Lateral;
			const float goalI = vehicles[i].Automatic ? m_PassingOffsets[i] : follower.Lateral + 2 * follower.LateralSpeed;
			const float goalJ = vehicles[j].Automatic ? m_PassingOffsets[j] : leader.Lateral + 2 * leader.LateralSpeed;
			const float goalDelta = goalI - goalJ;
			const bool converging = lateral * goalDelta <= 0 || fabsf(goalDelta) < width;
			const bool nearby = gap < fmaxf(20, fmaxf(0, follower.Speed) * 1.8f + 8);
			// Reserve extra braking room while paths are merging. Cars already
			// aligned use the tighter following limit.
			const bool movingTogether = fabsf(lateral) > 0.5f
				&& (lateral * (goalDelta - lateral) < -0.25f
					|| lateral * (follower.LateralSpeed - leader.LateralSpeed) < -0.25f);
			const bool passingClose = (m_PassingTargets[i] >= 0 || m_PassingTargets[j] >= 0)
				&& fabsf(lateral) < width + 1.5f
				&& (leader.Speed < 5 || vehicles[j].BrakeRequest > 0.25f);
			// A returning car can cross another car's lane before the bodies
			// overlap. Include the planned lateral paths in the following check.
			if (converging && nearby)
			{
				follower.Lateral = leader.Lateral = 0;
				follower.LateralSpeed = leader.LateralSpeed = 0;
			}
			float limit = FollowingLimit(follower, leader, gap, safetyGap);
			if (nearby && ((converging && movingTogether) || passingClose))
			{
				const float clearance = gap - follower.HalfLength - leader.HalfLength;
				const float leadSpeed = fmaxf(0, leader.Speed);
				const float available = clearance - 1.0f - safetyGap + leadSpeed * leadSpeed / (2 * Braking);
				const float reaction = Braking * 0.20f;
				const float mergeLimit = available > 0
					? fmaxf(0, sqrtf(reaction * reaction + 2 * Braking * available) - reaction) : 0;
				limit = fminf(limit, mergeLimit);
			}
			if (limit >= commands[i].SpeedLimit) continue;
			const float clearance = gap - states[i].HalfLength - states[j].HalfLength;
			const float proximity = fminf(1, fmaxf(0, (20.0f - clearance) / 12.0f));
			const float matching = fminf(1, fmaxf(0, (states[i].Speed - states[j].Speed + 2.0f) / 2.0f));
			const float throttleMatch = fminf(1, fmaxf(0, (states[j].Speed - states[i].Speed + 0.5f) / 0.5f));
			// Propagate braking when the remaining stopping distance becomes
			// tight. A fast-closing follower needs it even from farther away.
			const float speed = fmaxf(0, states[i].Speed);
			const float leadSpeed = fmaxf(0, states[j].Speed);
			const float reserve = clearance - MinimumGap - safetyGap - speed * (Reaction + safetyGap * 0.05f)
				+ (leadSpeed * leadSpeed - speed * speed) / (2 * Braking);
			float brakeBlend = fminf(1, fmaxf(0, (6.0f - reserve) / 4.5f));
			// A stopped leader's holding brake must not keep a slow follower
			// stopped several metres away. The speed cap controls the final approach.
			const float stoppedLead = fminf(1, fmaxf(0, 1 - leadSpeed / 0.75f));
			const float roomToCreep = fminf(1, fmaxf(0, (clearance - MinimumGap - safetyGap - 0.02f) / 0.15f));
			const float slowFollower = fminf(1, fmaxf(0, 3.0f - speed));
			brakeBlend *= 1 - stoppedLead * roomToCreep * slowFollower;
			commands[i] = { limit, static_cast<int>(j), brakeBlend * matching, proximity * throttleMatch };
		}
		commands[i].LaneOffset = m_PassingOffsets[i];
		commands[i].PassingTarget = m_PassingTargets[i];
	}
}
