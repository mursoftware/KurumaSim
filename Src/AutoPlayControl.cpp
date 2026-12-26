#include "Pch.h"
#include "AutoPlay.h"

namespace AutoPlay
{
	// Controller calibration. The racing-line geometry remains independent.
	struct DriverCalibration
	{
		float cornerScale = 1.06000f;
		float brakingScale = 1.00000f;
		float accelerationScale = 1.16000f;
		float previewScale = 1.00000f;
		float throttleGainScale = 1.25000f;
		float brakeGainScale = 0.90000f;
		float brakeFeed = 0.35000f;
		float loadReduction = 0.46000f;
		float speedReserve = 0.02000f;
		float reachScale = 0.90000f;
		float straightReach = 16.00000f;
		float yawDamping = 0.85000f;
		float nearWeight = 0.35000f;
		float curvatureLead = 0.18000f;
		float recoveryScale = 0.75000f;
		float errorForecast = 0.18000f;
		float steeringTime = 0.01500f;
	};
	static constexpr DriverCalibration Driver{};

	static float SteeringRate(float speed)
	{
		constexpr struct { float kmh, degreesPerSecond; } rates[] = {
			{ 0, 800 }, { 54, 520 }, { 100, 440 }, { 180, 260 }, { 240, 180 }
		};
		const float kmh = fmaxf(0, speed * 3.6f);
		for (size_t i = 1; i < sizeof(rates) / sizeof(rates[0]); ++i)
		{
			const auto& a = rates[i - 1];
			const auto& b = rates[i];
			if (kmh <= b.kmh)
				return a.degreesPerSecond + (b.degreesPerSecond - a.degreesPerSecond)
					* (kmh - a.kmh) / (b.kmh - a.kmh);
		}
		return rates[sizeof(rates) / sizeof(rates[0]) - 1].degreesPerSecond;
	}

	Pedals Longitudinal(const std::vector<RACING_LINE_POINT>& line, size_t i, float speed, float target)
	{
		float accel = fmaxf(0, fminf(1, (target - speed) * Tune().throttleGain * Driver.throttleGainScale));
		float brake = fmaxf(0, fminf(1, (speed - target) * Tune().brakeGain * Driver.brakeGainScale));
		if (Driver.brakeFeed > 0 && speed > target - 0.2f)
		{
			const size_t start = i, n = line.size();
			float distance = 0;
			for (size_t k = 0; k + 1 < n && distance < 8.0f; ++k)
			{
				distance += line[i].Distance;
				i = (i + 1) % n;
			}
			const float decel = fmaxf(0, (line[start].Speed * line[start].Speed - line[i].Speed * line[i].Speed)
				/ fmaxf(0.1f, 2 * distance));
			const float gate = fminf(1, fmaxf(0, (speed - target + 0.2f) / 0.6f));
			brake = fmaxf(brake, Driver.brakeFeed * fminf(1, decel / Tune().braking) * gate);
			if (brake > 0) accel = 0;
		}
		return { accel, brake };
	}

	// Minimise the squared change in tangent across a short arc, subject
	// to the available road width. The wider stencil suppresses scan noise.
	static void OptimizeLine(std::vector<RACING_LINE_POINT>& line)
	{
		const size_t n = line.size(), stride = 6;
		std::vector<Vector3> position(n), normal(n), residual(n);
		std::vector<float> lo(n), hi(n), offset(n), bank(n), a(n), b(n), c(n), w(n);
		for (size_t i = 0; i < n; ++i)
		{
			position[i] = line[i].Smooth;
			position[i].Y = 0;
			Vector3 across = line[i].PositiveEdge - line[i].NegativeEdge;
			const float width = fmaxf(0.01f, sqrtf(across.X * across.X + across.Z * across.Z));
			bank[i] = across.Y / width;
			normal[i] = Vector3(across.X / width, 0, across.Z / width);
			lo[i] = Vector3::Dot(line[i].NegativeEdge - line[i].Smooth, normal[i]) + 0.95f;
			hi[i] = Vector3::Dot(line[i].PositiveEdge - line[i].Smooth, normal[i]) - 0.95f;
			if (lo[i] > hi[i]) lo[i] = hi[i] = 0;
		}
		for (size_t i = 0; i < n; ++i)
		{
			const size_t prev = (i + n - stride) % n, next = (i + stride) % n;
			const float left = fmaxf(0.1f, (position[i] - position[prev]).Length());
			const float right = fmaxf(0.1f, (position[next] - position[i]).Length());
			a[i] = 1 / left; c[i] = 1 / right; b[i] = -a[i] - c[i];
			w[i] = 2 / (left + right);
			residual[i] = position[prev] * a[i] + position[i] * b[i] + position[next] * c[i];
		}
		for (int pass = 0; pass < 400; ++pass)
		{
			for (size_t i = 0; i < n; ++i)
			{
				const size_t prev = (i + n - stride) % n, next = (i + stride) % n;
				const Vector3 gradient = residual[prev] * (w[prev] * c[prev])
					+ residual[i] * (w[i] * b[i]) + residual[next] * (w[next] * a[next]);
				const float h = w[prev] * c[prev] * c[prev] + w[i] * b[i] * b[i]
					+ w[next] * a[next] * a[next] + 0.0001f;
				const float desired = offset[i] - 1.2f * (Vector3::Dot(gradient, normal[i])
					+ 0.0001f * offset[i]) / h;
				const float bounded = fmaxf(lo[i], fminf(hi[i], desired));
				const float step = bounded - offset[i];
				offset[i] = bounded;
				const Vector3 move = normal[i] * step;
				residual[prev] += move * c[prev];
				residual[i] += move * b[i];
				residual[next] += move * a[next];
			}
		}
		for (size_t i = 0; i < n; ++i)
		{
			float shift = 0, weight = 0;
			for (int j = -5; j <= 5; ++j)
			{
				const float k = float(6 - abs(j));
				shift += offset[(i + n + j) % n] * k;
				weight += k;
			}
			shift = fmaxf(lo[i], fminf(hi[i], shift / weight));
			line[i].Smooth += normal[i] * shift;
			line[i].Smooth.Y += bank[i] * shift;
		}
	}

	static void TraceLine(std::vector<RACING_LINE_POINT>& line)
	{
		const size_t n = line.size();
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
					if (gap < clearance) { clearance = gap; apex = i; }
				}
				float shift = fminf(3.1f, clearance - 0.50f);
				constexpr int span = 40;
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
				const float weight = expf(-float(j * j) / 200.0f);
				sum += line[(i + n + j) % n].Smooth * weight;
				total += weight;
			}
			smoothed[i] = line[i].Smooth + (sum / total - line[i].Smooth) * mix;
		}
		for (size_t i = 0; i < n; ++i)
			line[i].Smooth = smoothed[i];
		OptimizeLine(line);
	}

	void Plan(std::vector<RACING_LINE_POINT>& line)
	{
		const size_t n = line.size();
		if (n <= 32)
			return;

		TraceLine(line);

		for (size_t i = 0; i < n; ++i)
		{
			Vector3 a = line[i].Smooth - line[(i + n - 8) % n].Smooth;
			Vector3 b = line[(i + 8) % n].Smooth - line[i].Smooth;
			a.Y = b.Y = 0;
			const float turn = atan2f(Vector3::Cross(a, b).Y, Vector3::Dot(a, b));
			line[i].Curvature = turn / fmaxf(0.1f, (a.Length() + b.Length()) * 0.5f);
			const float angle = fabsf(turn);
			const float radius = 0.5f * (a.Length() + b.Length()) / fmaxf(angle, 0.0001f);
			line[i].Speed = fminf(74.0f, sqrtf(Tune().cornerG * Driver.cornerScale * 9.80665f * radius));
			// Keep a small correction margin at speed while using more of the tyre grip.
			const float reserve = fminf(1.0f, fmaxf(0, (line[i].Speed - 29.0f) / 9.0f));
			line[i].Speed *= 1 - Driver.speedReserve * reserve * fminf(1.0f, fabsf(line[i].Curvature) * 160.0f);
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
		// Carry nearby curvature peaks through a direction change. A signed
		// average alone cancels the two sides of a chicane.
		for (size_t i = 0; i < n; ++i)
		{
			float peak = fabsf(line[i].Curvature);
			for (int j = -12; j <= 12; ++j)
			{
				const float weight = 1.0f - float(abs(j)) / 24.0f;
				peak = fmaxf(peak, fabsf(line[(i + n + j) % n].Curvature) * weight);
			}
			const float limit = sqrtf(Tune().cornerG * Driver.cornerScale * 9.80665f / fmaxf(0.0001f, peak));
			line[i].Speed = fminf(line[i].Speed, limit);
		}
		// Bound speed where the steering wheel cannot follow a change of
		// curvature. Use the same speed-dependent ratio and rate as the driver.
		for (size_t i = 0; i < n; ++i)
		{
			const size_t before = (i + n - 8) % n, after = (i + 8) % n;
			float distance = 0;
			for (size_t j = before; j != after; j = (j + 1) % n)
				distance += line[j].Distance;
			const float change = fabsf(atanf(2.4f * line[after].BroadCurvature)
				- atanf(2.4f * line[before].BroadCurvature)) / fmaxf(0.1f, distance);
			float low = 0, high = line[i].Speed;
			for (int k = 0; k < 12; ++k)
			{
				const float v = (low + high) * 0.5f;
				const float wheelRate = change * v * 15.1f * (1 + 0.2f * v) * 180.0f / PI;
				if (wheelRate <= 0.85f * SteeringRate(v)) low = v;
				else high = v;
			}
			line[i].Speed = fminf(line[i].Speed, low);
		}
		// Limit acceleration on exit as well as deceleration on entry.
		for (size_t k = 0; k < 2 * n; ++k)
		{
			const auto& p = line[k % n];
			auto& next = line[(k + 1) % n];
			next.Speed = fminf(next.Speed, sqrtf(p.Speed * p.Speed + 2.0f * Tune().acceleration * Driver.accelerationScale * p.Distance));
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
				const float decel = Tune().braking * Driver.brakingScale * (1.0f - Driver.loadReduction * load * load);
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

	float TargetSpeed(const std::vector<RACING_LINE_POINT>& line, size_t i, Vector3 position, Vector3 velocity,
		float laneOffset, float brakePreview)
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
		const float previewDistance = fmaxf(3.0f, velocity.Length() * Tune().preview * Driver.previewScale * brakePreview);
		float distance = t * line[i].Distance + previewDistance;
		for (size_t steps = 0; steps + 1 < n && distance > line[preview].Distance; ++steps)
		{
			distance -= line[preview].Distance;
			preview = (preview + 1) % n;
		}
		const float fraction = fminf(1.0f, distance / fmaxf(0.001f, line[preview].Distance));
		const float c = line[preview].Speed, d = line[(preview + 1) % n].Speed;
		float planned = fminf(a + (b - a) * t, c + (d - c) * fraction);

		// Project lateral error briefly ahead, ignoring straight-line offsets.
		const Vector3 incoming = line[i].Smooth - line[(i + n - 6) % n].Smooth;
		const Vector3 outgoing = line[(i + 6) % n].Smooth - line[i].Smooth;
		const float turn = Vector3::Cross(incoming, outgoing).Y;
		Vector3 tangent = incoming + outgoing;
		tangent.Y = 0;
		const float length = fmaxf(0.01f, tangent.Length());
		const Vector3 path = PathPoint(line[i], laneOffset) * (1 - t)
			+ PathPoint(line[next], laneOffset) * t;
		const Vector3 error = path - position - velocity * Driver.errorForecast;
		const float outside = Vector3::Cross(tangent, error).Y / length * (turn > 0 ? 1 : -1);
		const float bend = fminf(1, fabsf(turn) / fmaxf(0.01f, incoming.Length() * outgoing.Length() * 0.08f));
		const float departure = fabsf(Vector3::Cross(tangent, error).Y / length);
		const float recovery = fmaxf(0.35f, 1.0f - Driver.recoveryScale * 0.18f * fmaxf(0, departure - 0.8f));
		float cornerScale = 1;
		if (laneOffset != 0)
		{
			const Vector3 across = line[i].PositiveEdge - line[i].NegativeEdge;
			const float side = Vector3::Cross(tangent, across).Y >= 0 ? 1.0f : -1.0f;
			cornerScale = sqrtf(fmaxf(0.70f, 1 - fmaxf(0, line[i].Curvature * side * laneOffset)));

			// The shifted path can bend more sharply where it meets a track edge.
			// Preview its curvature so a passing car can brake before that bend.
			auto advance = [&](size_t index, float distance, bool backwards)
			{
				for (size_t step = 0; step + 1 < n && distance > 0; ++step)
				{
					if (backwards) index = (index + n - 1) % n;
					distance -= fmaxf(0.01f, line[index].Distance);
					if (!backwards) index = (index + 1) % n;
				}
				return index;
			};
			for (float ahead : { 0.0f, 8.0f, 18.0f, 30.0f })
			{
				const size_t middle = advance(i, ahead, false);
				const Vector3 a = PathPoint(line[middle], laneOffset)
					- PathPoint(line[advance(middle, 6, true)], laneOffset);
				const Vector3 b = PathPoint(line[advance(middle, 6, false)], laneOffset)
					- PathPoint(line[middle], laneOffset);
				const float curvature = 2 * fabsf(Vector3::Cross(a, b).Y)
					/ fmaxf(0.01f, a.Length() * b.Length() * (a + b).Length());
				const float curveSpeedSq = 0.90f * Tune().cornerG * 9.80665f / fmaxf(0.0001f, curvature);
				const float approachSpeed = sqrtf(curveSpeedSq + 2 * 6.0f * fmaxf(0, ahead - 4));
				cornerScale = fminf(cornerScale, approachSpeed / fmaxf(1, planned));
			}
			cornerScale = 1 - (1 - cornerScale) * fminf(1, fabsf(laneOffset));
		}
		return planned * cornerScale
			* fminf(recovery, 1 - bend * fminf(0.16f, fmaxf(0, outside - 0.42f) * 0.12f));
	}

	float SmoothSteering(float current, float target, float dt, float speed)
	{
		// Normalized steering spans the full steering-wheel travel.
		const float step = (target - current) * (1.0f - expf(-dt / Driver.steeringTime));
		const float rate = SteeringRate(speed);
		const float limit = rate * dt / SteeringWheelHalfRangeDegrees;
		return fmaxf(-1.0f, fminf(1.0f, current + fmaxf(-limit, fminf(limit, step))));
	}

	float Steering(const std::vector<RACING_LINE_POINT>& line, size_t i,
		Vector3 rear, Vector3 forward, float wheelbase, float speed, float ratio, float yawRate,
		float laneOffset, float reachScale)
	{
		// Blend pursuit curvatures along the same smoothed path as the guide.
		// Near samples correct drift, farther samples anticipate the next bend.
		// A long preview on an uninterrupted straight reduces cross-track
		// correction gain. Shorten it smoothly before a turn.
		float straightCurvature = fabsf(line[i].BroadCurvature);
		float aheadDistance = 0;
		size_t ahead = i;
		for (size_t k = 0; k + 1 < line.size() && aheadDistance < 55; ++k)
		{
			aheadDistance += line[ahead].Distance;
			ahead = (ahead + 1) % line.size();
			straightCurvature = fmaxf(straightCurvature, fabsf(line[ahead].BroadCurvature));
		}
		const float straight = fminf(1, fmaxf(0, (0.0025f - straightCurvature) / 0.002f));
		const float reach = (Driver.reachScale * fminf(32.0f, 5.5f + 0.50f * speed)
			+ Driver.straightReach * straight) * reachScale;
		const float distances[] = { 0.65f * reach, reach, 1.45f * reach };
		const float weights[] = { Driver.nearWeight, 0.50f, 0.50f - Driver.nearWeight };
		const size_t n = line.size();
		const float referenceCurvature = line[i].BroadCurvature;
		forward.Y = 0;
		forward /= fmaxf(0.001f, forward.Length());
		const Vector3 tangent = line[(i + 1) % n].Smooth - line[(i + n - 1) % n].Smooth;
		float station = Vector3::Dot(line[i].Smooth - rear, tangent) / fmaxf(0.001f, tangent.Length());
		float curvature = 0, weight = 0, futureCurvature = 0;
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
			const Vector3 start = PathPoint(line[i], laneOffset), end = PathPoint(line[(i + 1) % n], laneOffset);
			Vector3 delta = start + (end - start) * t - rear;
			delta.Y = 0;
			if (Vector3::Dot(forward, delta) <= 0)
				continue;
			const float lateral = Vector3::Cross(forward, delta).Y;
			curvature += weights[sample] * 2 * lateral / fmaxf(0.01f, Vector3::Dot(delta, delta));
			futureCurvature += weights[sample] * line[i].BroadCurvature;
			weight += weights[sample];
		}
		if (weight == 0)
			return 0;
		// Damp yaw oscillation on straights. In bends, retain the reference
		// yaw rate so damping does not oppose the intended turn.
		const float damping = Driver.yawDamping / (1 + 200 * fabsf(referenceCurvature));
		const float yawError = yawRate / fmaxf(8, speed) - referenceCurvature;
		const float commanded = curvature / weight + Driver.curvatureLead * (futureCurvature / weight - referenceCurvature)
			- damping * yawError;
		const float angle = atanf(wheelbase * commanded);
		// Car negates input before Suspension applies RotationXYZ about Y.
		return fmaxf(-1, fminf(1, angle * ratio / SteeringWheelHalfRangeRadians));
	}
}
