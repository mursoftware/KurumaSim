#pragma once

#include "AutoPlay.h"
#include <array>

// Track-relative state used by the following-distance controller.
struct TrafficVehicle
{
	Vector3 Position, Velocity, Right, Forward, HalfSize;
	bool Automatic = true;
	float BrakeRequest{};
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
	float LaneOffset{};
	int PassingTarget = -1;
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
		std::array<TrafficCommand, VehicleCount>& commands, float safetyGap = 0.0f);
	const std::array<unsigned, VehicleCount>& GetPassCounts() const { return m_PassCounts; }

	static float FollowingLimit(const TrafficTrackState& follower, const TrafficTrackState& leader,
		float forwardGap, float safetyGap = 0.0f);

private:
	std::vector<float> m_Arc;
	std::array<size_t, VehicleCount> m_Nearest{};
	std::array<int, VehicleCount> m_PassingTargets{ -1, -1, -1 };
	std::array<int, VehicleCount> m_PassingSides{};
	std::array<float, VehicleCount> m_PassingOffsets{};
	std::array<unsigned, VehicleCount> m_PassCounts{};
	const RACING_LINE_POINT* m_LineData{};
	TrafficTrackState Project(const std::vector<RACING_LINE_POINT>& line, const TrafficVehicle& vehicle, size_t id);
	void PlanPassing(const std::vector<RACING_LINE_POINT>& line,
		const std::array<TrafficVehicle, VehicleCount>& vehicles,
		const std::array<TrafficTrackState, VehicleCount>& states);
};
