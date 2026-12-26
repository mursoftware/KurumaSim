#pragma once

#include "TireBrushGrip.h"
#include <cmath>

namespace DrivingAssists
{
	// Slip uses the tire's nominal radius.
	constexpr float BrakeMinSpeed = 2.0f;

	inline float Clamp01(float value)
	{
		return std::fmax(0.0f, std::fmin(1.0f, value));
	}

	inline float BrakeSlip(float roadSpeed, float treadSpeed)
	{
		const float speed = std::fabs(roadSpeed);
		if (speed <= BrakeMinSpeed)
			return 0.0f;
		const float signedTread = roadSpeed < 0.0f ? -treadSpeed : treadSpeed;
		return (speed - signedTread) / speed;
	}

	inline float TractionSlip(float roadSpeed, float treadSpeed, float driveDirection)
	{
		if (driveDirection == 0.0f)
			return 0.0f;
		const float speed = std::fmax(0.0f, driveDirection * roadSpeed);
		return (driveDirection * treadSpeed - speed) / std::fmax(5.0f, speed);
	}

	inline float UpdateBrakeScale(float previous, float slip, const TireBrushGrip::SlipTargets& targets, float dt)
	{
		const float target = Clamp01((targets.brakeFull - slip) / std::fmax(0.0005f, targets.brakeFull - targets.brakeStart));
		// Release immediately and rebuild braking torque at a bounded rate.
		return std::fmin(target, Clamp01(previous + 8.0f * std::fmax(0.0f, dt)));
	}

	inline float TractionDemand(float slip, const TireBrushGrip::SlipTargets& targets)
	{
		return (slip - targets.tractionStart) / std::fmax(0.0005f, targets.tractionStart - targets.tractionRelease);
	}

	inline float FilterTractionSlip(float previous, float measured, float dt)
	{
		const float blend = 1.0f - std::exp(-std::fmax(0.0f, dt) / 0.03f);
		return previous + (measured - previous) * blend;
	}

	inline float UpdateTractionLimit(float previous, float requested, float demand, float& integral, float dt)
	{
		const float step = std::fmax(0.0f, dt);
		requested = Clamp01(requested);
		const float error = std::fmax(-1.0f, std::fmin(4.0f, demand));
		const float proportional = 0.12f * std::fmax(0.0f, error);
		// Keep the integral from accumulating while the throttle is saturated.
		if (error < 0.0f || integral + proportional < requested)
			integral = std::fmax(0.0f, std::fmin(requested, integral + 0.8f * error * step));
		else
			integral = std::fmin(integral, requested);

		const float target = std::fmax(0.0f, requested - integral - proportional);
		const float current = std::fmin(Clamp01(previous), requested);
		// Bound both directions to avoid cycling the engine torque at the grip limit.
		const float fallRate = error > 2.0f ? 15.0f : 5.0f;
		const float limit = std::fmax(current - fallRate * step,
			std::fmin(current + 1.5f * step, target));
		return limit >= requested - 0.00001f ? 1.0f : Clamp01(limit);
	}
}
