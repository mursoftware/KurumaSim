#pragma once

#include "MatrixVector.h"
#include <cmath>
#include <cstdlib>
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
	// Optional telemetry experiments use the same controller as normal driving.
	struct Tuning
	{
		float cornerG = 1.325f, braking = 9.2f, acceleration = 4.5f;
		float preview = 0.30f, reachFactor = 0.385f, reachMax = 24.0f;
		float chicaneSpeed = 19.55f, throttleGain = 0.65f, brakeGain = 0.585f;
		Tuning()
		{
			const char* value = std::getenv("KURUMA_AI_TUNING");
			if (!value) return;
			float* fields[] = { &cornerG, &braking, &acceleration, &preview, &reachFactor,
				&reachMax, &chicaneSpeed, &throttleGain, &brakeGain };
			for (float* field : fields)
			{
				char* end = nullptr;
				const float parsed = std::strtof(value, &end);
				if (end == value || !std::isfinite(parsed) || parsed <= 0) break;
				*field = parsed;
				if (*end != ',') break;
				value = end + 1;
			}
		}
	};
	inline const Tuning& Tune()
	{
		static const Tuning tuning;
		return tuning;
	}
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

	void Plan(std::vector<RACING_LINE_POINT>& line);

	float TargetSpeed(const std::vector<RACING_LINE_POINT>& line, size_t i, Vector3 position, Vector3 velocity);

	float SmoothSteering(float current, float target, float dt, float speed);

	float Steering(const std::vector<RACING_LINE_POINT>& line, size_t i,
		Vector3 rear, Vector3 forward, float wheelbase, float speed, float ratio, float yawRate, float laneOffset = 0.0f);
	struct Pedals { float Accel, Brake; };
	Pedals Longitudinal(const std::vector<RACING_LINE_POINT>& line, size_t i, float speed, float target);
}
