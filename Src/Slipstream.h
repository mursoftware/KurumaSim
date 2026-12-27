#pragma once

#include "VehicleCollision.h"
#include <cmath>

// Approximate the reduction in local air speed inside a moving car's wake.
namespace Slipstream
{
	inline float SmoothStep(float start, float end, float value)
	{
		const float t = fminf(1.0f, fmaxf(0.0f, (value - start) / (end - start)));
		return t * t * (3.0f - 2.0f * t);
	}

	inline float Strength(const VehicleBox& follower, const VehicleBox& leader, Vector3 leaderVelocity)
	{
		const float forwardSpeed = Vector3::Dot(leaderVelocity, leader.Axis[2]);
		const float speedWeight = SmoothStep(5.0f, 22.0f, forwardSpeed);
		const float headingWeight = SmoothStep(0.65f, 0.95f, Vector3::Dot(follower.Axis[2], leader.Axis[2]));
		if (speedWeight <= 0.0f || headingWeight <= 0.0f)
			return 0.0f;

		const Vector3 delta = leader.Center - follower.Center;
		const float behind = Vector3::Dot(delta, leader.Axis[2]);
		const float rearDistance = behind - leader.HalfSize.Z;
		const float entryWeight = SmoothStep(leader.HalfSize.Z * 0.35f,
			leader.HalfSize.Z + follower.HalfSize.Z * 0.5f, behind);
		const float distance = fmaxf(0.0f, rearDistance);
		const float distanceWeight = 1.0f - SmoothStep(2.0f, 35.0f, distance);
		const float lateral = fabsf(Vector3::Dot(delta, leader.Axis[0]));
		const float lateralWeight = 1.0f - SmoothStep(leader.HalfSize.X * 0.35f,
			leader.HalfSize.X + follower.HalfSize.X + 0.5f + distance * 0.07f, lateral);
		const float height = fabsf(Vector3::Dot(delta, leader.Axis[1]));
		const float heightWeight = 1.0f - SmoothStep(leader.HalfSize.Y * 0.5f,
			leader.HalfSize.Y + follower.HalfSize.Y + 0.75f + distance * 0.04f, height);
		return speedWeight * headingWeight * entryWeight * distanceWeight * lateralWeight * heightWeight;
	}

	inline float DynamicPressureRatio(float strength)
	{
		const float slipStreamStrength = 1.0f;
		const float airSpeedRatio = 1.0f - slipStreamStrength * fminf(1.0f, fmaxf(0.0f, strength));
		return airSpeedRatio * airSpeedRatio;
	}
}
