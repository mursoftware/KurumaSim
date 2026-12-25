#pragma once

#include <cmath>

namespace SportShift
{
	struct State
	{
		float PowerHold{};
		float HandlingHold{};

		void Update(float dt, float throttle, float brake, float lateralAcceleration)
		{
			// Retain the driver's recent demand through a lift or corner exit.
			PowerHold = throttle >= 0.20f ? 2.0f : std::fmax(0.0f, PowerHold - dt);
			HandlingHold = brake > 0.04f || std::fabs(lateralAcceleration) > 2.5f
				? 0.85f : std::fmax(0.0f, HandlingHold - dt);
		}
	};

	struct Conditions
	{
		int Gear{};
		int GearCount{};
		float Throttle{};
		float Brake{};
		float EngineRpm{};
		float WheelRpm{};
		float RoadWheelRpm{};
		float Speed{};
		float Limiter{};
		float RpmRate{};
	};

	// Ratios include the final drive. Wheel speeds are non-negative RPM.
	template<class Ratio>
	int SelectGear(const Conditions& c, const State& state, Ratio ratio)
	{
		if (c.Gear <= 0 || c.Gear > c.GearCount || c.Limiter <= 0.0f)
			return c.Gear;
		const float turbineRpm = c.WheelRpm * ratio(c.Gear);
		const float safeWheelRpm = std::fmax(c.WheelRpm, c.RoadWheelRpm);
		const bool braking = c.Brake > 0.04f;
		const bool handling = state.HandlingHold > 0.0f;
		const float limit = c.Limiter * 0.97f;

		// Protect the engine even while the cornering or lift hold is active.
		if (c.Gear < c.GearCount && (c.EngineRpm >= limit || turbineRpm >= limit))
			return c.Gear + 1;

		if (c.Gear > 1 && c.Speed < 2.5f && safeWheelRpm * ratio(1) < limit)
			return 1;

		if (!braking && !handling && c.Gear < c.GearCount)
		{
			const bool power = c.Throttle > 0.12f;
			const float upRpm = power ? 5000.0f + 1500.0f * std::pow(c.Throttle, 0.7f) : 5200.0f;
			// Start the shift early enough to complete it near the target RPM.
			const float predictedRpm = c.EngineRpm + std::fmin(700.0f, std::fmax(0.0f, c.RpmRate) * 0.10f);
			if ((power || state.PowerHold <= 0.0f) && predictedRpm >= upRpm && turbineRpm >= upRpm * 0.74f)
				return c.Gear + 1;
		}

		if (c.Gear <= 1)
			return c.Gear;

		float targetRpm = 0.0f;
		int maxSteps = 1;
		if (braking && turbineRpm < 2800.0f + 1500.0f * c.Brake)
		{
			// Select a lower gear before the corner as braking builds.
			targetRpm = 4000.0f + 1800.0f * c.Brake;
			maxSteps = 3;
		}
		else if (!braking && !handling && c.Throttle > 0.75f && turbineRpm < 4200.0f)
		{
			targetRpm = 6200.0f;
			maxSteps = 3;
		}
		else if (!handling && turbineRpm < 2300.0f)
			targetRpm = 4200.0f;

		targetRpm = std::fmin(targetRpm, c.Limiter * 0.90f);
		int target = c.Gear;
		for (int lower = c.Gear - 1; lower >= 1 && c.Gear - lower <= maxSteps; --lower)
		{
			if (lower == 1 && c.Speed > 12.0f) break;
			const float predictedRpm = safeWheelRpm * ratio(lower);
			if (predictedRpm > targetRpm || targetRpm <= 0.0f) break;
			target = lower;
		}
		return target;
	}
}
