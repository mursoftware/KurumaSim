#pragma once

#include "MatrixVector.h"
#include <cmath>
#include <vector>

struct RACING_LINE_POINT
{
	Vector3 Position;
	Vector3 Smooth;
	float Distance;
	float Speed;
	Vector3 PositiveEdge, NegativeEdge;
	float Curvature{};
	float BroadCurvature{};
};

namespace AutoPlay
{
	constexpr float SteeringWheelHalfRangeDegrees = 450.0f;
	constexpr float SteeringWheelHalfRangeRadians = SteeringWheelHalfRangeDegrees * PI / 180.0f;

	// Hold the downshift button until the clutch is open and revs match.
	// A negative throttle means the ordinary clutch logic owns the pedal.
	inline float Blip(float clutch, float rpm, float target, float elapsed, bool& release)
	{
		release = clutch <= 0.001f && (target - rpm <= 100.0f || elapsed >= 0.45f);
		if (release || clutch > 0.001f)
			return 0.0f;
		return fminf(1.0f, (target - rpm) / 550.0f + 0.25f);
	}

	constexpr float Braking = 9.2f;
	inline void Plan(std::vector<RACING_LINE_POINT>& line)
	{
		const size_t n = line.size();
		if (n <= 32)
			return;

		// Smooth the tyre trace across the lap seam before selecting apexes.
		for (size_t i = 0; i < n; ++i)
		{
			Vector3 sum(0, 0, 0);
			float total = 0;
			for (int j = -14; j <= 14; ++j)
			{
				const float weight = expf(-float(j * j) / 40.0f);
				sum += line[(i + n + j) % n].Position * weight;
				total += weight;
			}
			line[i].Smooth = sum / total;
		}

		// Tsukuba kerb spans from Tools/Tsukuba.py. Positive lateral
		// coordinates map to smaller V because the OBJ loader flips V.
		struct Kerb { int begin, end, side; };
		constexpr Kerb kerbs[] = {
			{218,301,1}, {302,363,-1}, {423,469,-1}, {508,548,1},
			{606,682,-1}, {681,725,1}, {816,862,1}, {938,997,-1},
			{1190,1254,1}, {1268,1320,-1}, {1848,1919,1}, {1965,2020,-1}
		};
		if (n == 2045)
		{
			for (const auto& kerb : kerbs)
			{
				int apex = kerb.begin;
				float clearance = 100;
				for (int i = kerb.begin + 10; i < kerb.end - 10; ++i)
				{
					const auto& p = line[i];
					const Vector3 edge = kerb.side > 0 ? p.PositiveEdge : p.NegativeEdge;
					const float gap = (edge - p.Smooth).Length();
					if (gap < clearance)
					{
						clearance = gap;
						apex = i;
					}
				}
				// Leave the body centre on asphalt, with the inside tyre
				// beyond the 16 cm painted stripe. Ease in and out over the approach and exit.
				float shift = fminf(3.1f, clearance - 0.50f);
				constexpr int span = 40;
				// Keep tyres clear of the unprotected verge beyond each kerb.
				for (int j = -span + 1; j < span; ++j)
				{
					const auto& p = line[(apex + j) % n];
					const Vector3 edge = kerb.side > 0 ? p.PositiveEdge : p.NegativeEdge;
					const float margin = apex + j < kerb.begin || apex + j >= kerb.end ? 0.95f : 0.46f;
					const float w = 0.5f + 0.5f * cosf(PI * j / span);
					shift = fminf(shift, ((edge - p.Smooth).Length() - margin) / w);
				}
				for (int j = -span; j <= span; ++j)
				{
					auto& p = line[(apex + j) % n];
					const Vector3 across = p.PositiveEdge - p.NegativeEdge;
					const float w = 0.5f + 0.5f * cosf(PI * j / span);
					p.Smooth += across * (kerb.side * shift * w / fmaxf(0.1f, across.Length()));
				}
			}
		}
		// Remove the texture's lateral wander on straights. Preserve apexes
		// and turn-in by measuring the bend of the road centre, not the rubber.
		std::vector<Vector3> smoothed(n);
		auto centre = [&](size_t i) {
			const auto& p = line[i % n];
			return (p.PositiveEdge + p.NegativeEdge) * 0.5f;
		};
		for (size_t i = 0; i < n; ++i)
		{
			const Vector3 a = centre(i) - centre(i + n - 24);
			const Vector3 b = centre(i + 24) - centre(i);
			const float bend = fabsf(atan2f(Vector3::Cross(a, b).Y, Vector3::Dot(a, b)));
			const float mix = expf(-bend * bend / 0.01f);
			Vector3 sum(0, 0, 0);
			float total = 0;
			for (int j = -28; j <= 28; ++j)
			{
				const float w = expf(-float(j * j) / 200.0f);
				sum += line[(i + n + j) % n].Smooth * w;
				total += w;
			}
			smoothed[i] = line[i].Smooth + (sum / total - line[i].Smooth) * mix;
		}
		for (size_t i = 0; i < n; ++i)
			line[i].Smooth = smoothed[i];

		for (size_t i = 0; i < n; ++i)
		{
			Vector3 a = line[i].Smooth - line[(i + n - 8) % n].Smooth;
			Vector3 b = line[(i + 8) % n].Smooth - line[i].Smooth;
			a.Y = b.Y = 0;
			const float turn = atan2f(Vector3::Cross(a, b).Y, Vector3::Dot(a, b));
			line[i].Curvature = turn / fmaxf(0.1f, (a.Length() + b.Length()) * 0.5f);
			const float angle = fabsf(turn);
			const float radius = 0.5f * (a.Length() + b.Length()) / fmaxf(angle, 0.0001f);
			line[i].Speed = fminf(74.0f, sqrtf(1.25f * 9.80665f * radius));
			// Keep a small correction margin at speed while using more of the tyre grip.
			const float reserve = fminf(1.0f, fmaxf(0, (line[i].Speed - 29.0f) / 9.0f));
			line[i].Speed *= 1 - 0.020f * reserve * fminf(1.0f, fabsf(line[i].Curvature) * 160.0f);
			line[i].Distance = (line[(i + 1) % n].Smooth - line[i].Smooth).Length();
		}
		// A longer reference arc keeps small changes in local curvature from
		// swinging the yaw and slip corrections at high speed.
		for (size_t i = 0; i < n; ++i)
		{
			float sum = 0;
			for (int j = -14; j <= 14; ++j)
				sum += line[(i + n + j) % n].Curvature * (15 - abs(j));
			line[i].BroadCurvature = sum / 225.0f;
		}
		// Limit acceleration on exit as well as deceleration on entry.
		for (size_t k = 0; k < 2 * n; ++k)
		{
			const auto& p = line[k % n];
			auto& next = line[(k + 1) % n];
			next.Speed = fminf(next.Speed, sqrtf(p.Speed * p.Speed + 9.0f * p.Distance));
		}
		auto limitBraking = [&]()
		{
			// Propagate braking limits backwards, including across the lap seam.
			for (size_t k = 2 * n; k > 0; --k)
			{
				auto& point = line[(k - 1) % n];
				const float next = line[k % n].Speed;
				// Brake before turn-in. Leave more longitudinal grip in reserve
				// when the next section already demands substantial lateral force.
				const float lateral = next * next * fabsf(point.BroadCurvature);
				const float load = fminf(1.0f, lateral / 13.0f);
				const float decel = Braking * (1.0f - 0.54f * load * load);
				point.Speed = fminf(point.Speed, sqrtf(next * next + 2 * decel * point.Distance));
			}
		};
		limitBraking();
		// Round transitions between power, corner and braking limits.
		std::vector<float> speeds(n);
		for (size_t i = 0; i < n; ++i)
		{
			for (int j = -5; j <= 5; ++j)
				speeds[i] += line[(i + n + j) % n].Speed * (6 - abs(j)) / 36.0f;
		}
		for (size_t i = 0; i < n; ++i)
			line[i].Speed = fminf(line[i].Speed, speeds[i]);
		limitBraking();
	}

	inline float TargetSpeed(const std::vector<RACING_LINE_POINT>& line, size_t i, Vector3 position, Vector3 velocity)
	{
		const size_t n = line.size();
		const size_t prev = (i + n - 1) % n, next = (i + 1) % n;
		if (Vector3::Dot(position - line[i].Smooth, line[next].Smooth - line[prev].Smooth) < 0)
			i = prev;
		const Vector3 segment = line[(i + 1) % n].Smooth - line[i].Smooth;
		const float t = fminf(1, fmaxf(0, Vector3::Dot(position - line[i].Smooth, segment)
			/ fmaxf(0.001f, Vector3::Dot(segment, segment))));
		const float a = line[i].Speed, b = line[(i + 1) % n].Speed;
		// Give the brake controller a speed-dependent preview of falling targets.
		size_t preview = i;
		float distance = t * line[i].Distance + fmaxf(3.0f, velocity.Length() * 0.15f);
		for (size_t steps = 0; steps + 1 < n && distance > line[preview].Distance; ++steps)
		{
			distance -= line[preview].Distance;
			preview = (preview + 1) % n;
		}
		const float fraction = fminf(1.0f, distance / fmaxf(0.001f, line[preview].Distance));
		const float c = line[preview].Speed, d = line[(preview + 1) % n].Speed;
		const float planned = fminf(a + (b - a) * t, c + (d - c) * fraction);

		// Project lateral error briefly ahead, ignoring straight-line offsets.
		const Vector3 incoming = line[i].Smooth - line[(i + n - 6) % n].Smooth;
		const Vector3 outgoing = line[(i + 6) % n].Smooth - line[i].Smooth;
		const float turn = Vector3::Cross(incoming, outgoing).Y;
		Vector3 tangent = incoming + outgoing;
		tangent.Y = 0;
		const float length = fmaxf(0.01f, tangent.Length());
		const Vector3 error = line[i].Smooth + segment * t - position - velocity * 0.25f;
		const float outside = Vector3::Cross(tangent, error).Y / length * (turn > 0 ? 1 : -1);
		const float bend = fminf(1, fabsf(turn) / fmaxf(0.01f, incoming.Length() * outgoing.Length() * 0.08f));
		const float departure = fabsf(Vector3::Cross(tangent, error).Y / length);
		const float recovery = fmaxf(0.35f, 1.0f - 0.18f * fmaxf(0, departure - 0.8f));
		return planned * fminf(recovery, 1 - bend * fminf(0.16f, fmaxf(0, outside - 0.42f) * 0.12f));
	}

	inline float SmoothSteering(float current, float target, float dt, float speed)
	{
		// Normalized steering spans the full steering-wheel travel.
		const float step = (target - current) * (1.0f - expf(-dt / 0.015f));
		// Interpolate steering wheel rates across the full speed range.
		constexpr struct { float kmh, degreesPerSecond; } rates[] = {
			{ 0, 800 }, { 54, 520 }, { 100, 440 }, { 180, 260 }, { 240, 180 }
		};
		const float kmh = fmaxf(0.0f, speed * 3.6f);
		float rate = rates[0].degreesPerSecond;
		for (size_t i = 1; i < sizeof(rates) / sizeof(rates[0]); ++i)
		{
			const auto& a = rates[i - 1];
			const auto& b = rates[i];
			const float t = fminf(1.0f, (kmh - a.kmh) / (b.kmh - a.kmh));
			rate = a.degreesPerSecond + t * (b.degreesPerSecond - a.degreesPerSecond);
			if (kmh <= b.kmh)
				break;
		}
		const float limit = rate * dt / SteeringWheelHalfRangeDegrees;
		return fmaxf(-1.0f, fminf(1.0f, current + fmaxf(-limit, fminf(limit, step))));
	}

	inline float Steering(const std::vector<RACING_LINE_POINT>& line, size_t i,
		Vector3 rear, Vector3 forward, float wheelbase, float speed, float ratio, float laneOffset = 0.0f)
	{
		// Blend pursuit curvatures along the same smoothed path as the guide.
		// Near samples correct drift, farther samples anticipate the next bend.
		const float reach = fminf(24.0f, 5.5f + 0.36f * speed);
		const float distances[] = { 0.72f * reach, reach, 1.40f * reach };
		const float weights[] = { 0.25f, 0.50f, 0.25f };
		const size_t n = line.size();
		forward.Y = 0;
		forward /= fmaxf(0.001f, forward.Length());
		const Vector3 tangent = line[(i + 1) % n].Smooth - line[(i + n - 1) % n].Smooth;
		float station = Vector3::Dot(line[i].Smooth - rear, tangent) / fmaxf(0.001f, tangent.Length());
		float curvature = 0, weight = 0;
		size_t steps = 0;
		for (int sample = 0; sample < 3; ++sample)
		{
			while (steps < n && station + line[i].Distance < distances[sample])
			{
				station += line[i].Distance;
				i = (i + 1) % n;
				++steps;
			}
			if (steps == n)
				break;
			const float t = fmaxf(0, distances[sample] - station) / fmaxf(0.001f, line[i].Distance);
			auto pathPoint = [&](size_t index) {
				const auto& p = line[index];
				Vector3 across = p.PositiveEdge - p.NegativeEdge;
				across.Y = 0;
				across /= fmaxf(0.01f, across.Length());
				const float room = laneOffset >= 0 ? Vector3::Dot(p.PositiveEdge - p.Smooth, across)
					: Vector3::Dot(p.Smooth - p.NegativeEdge, across);
				const float offset = fminf(fabsf(laneOffset), fmaxf(0.0f, room - 1.0f));
				return p.Smooth + across * (laneOffset < 0 ? -offset : offset);
			};
			const Vector3 start = pathPoint(i), end = pathPoint((i + 1) % n);
			Vector3 delta = start + (end - start) * t - rear;
			delta.Y = 0;
			if (Vector3::Dot(forward, delta) <= 0)
				continue;
			const float lateral = Vector3::Cross(forward, delta).Y;
			curvature += weights[sample] * 2 * lateral / fmaxf(0.01f, Vector3::Dot(delta, delta));
			weight += weights[sample];
		}
		if (weight == 0)
			return 0;
		const float angle = atanf(wheelbase * curvature / weight);
		// Car negates input before Suspension applies RotationXYZ about Y.
		return fmaxf(-1, fminf(1, angle * ratio / SteeringWheelHalfRangeRadians));
	}
}
