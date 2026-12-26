#pragma once

#include "AutoPlay.h"
#include <array>

// Track-relative state used by the following-distance controller.
struct TrafficVehicle
{
	Vector3 Position, Velocity, Right, Forward, HalfSize;
};

struct TrafficTrackState
{
	float Station{}, Lateral{}, Speed{}, LateralSpeed{}, HalfLength{}, HalfWidth{};
};

struct TrafficCommand
{
	float SpeedLimit = 1000.0f;
	int Leader = -1;
	float BrakeBlend{}, ThrottleBlend{};
};

// Returns a speed cap in m/s, or Unrestricted when the other vehicle is not a threat.
class TrafficAvoidance
{
public:
	static constexpr size_t VehicleCount = 3;
	static constexpr float Unrestricted = 1000.0f;

	void Reset();
	void Plan(const std::vector<RACING_LINE_POINT>& line,
		const std::array<TrafficVehicle, VehicleCount>& vehicles,
		std::array<TrafficCommand, VehicleCount>& commands);

	static float FollowingLimit(const TrafficTrackState& follower, const TrafficTrackState& leader,
		float forwardGap);

private:
	std::vector<float> m_Arc;
	std::array<size_t, VehicleCount> m_Nearest{};
	const RACING_LINE_POINT* m_LineData{};
	TrafficTrackState Project(const std::vector<RACING_LINE_POINT>& line, const TrafficVehicle& vehicle, size_t id);
};
