#include "../Src/TrafficAvoidance.h"
#include <cassert>
#include <cmath>

namespace
{
TrafficTrackState State(float speed, float lateral = 0)
{
	TrafficTrackState s;
	s.Speed = speed;
	s.Lateral = lateral;
	s.HalfLength = 2.2f;
	s.HalfWidth = 1.0f;
	return s;
}

TrafficVehicle OnCircle(int station, float speed)
{
	const float angle = 2 * PI * station / 400;
	const Vector3 radial(cosf(angle), 0, sinf(angle));
	const Vector3 forward(-sinf(angle), 0, cosf(angle));
	return { radial * 64.0f, forward * speed, radial, forward, Vector3(1, 0.6f, 2.2f) };
}
}

int main()
{
	const auto follower = State(30);
	const float close = TrafficAvoidance::FollowingLimit(follower, State(0), 30);
	const float distant = TrafficAvoidance::FollowingLimit(follower, State(0), 60);
	const float moving = TrafficAvoidance::FollowingLimit(follower, State(25), 30);
	assert(close >= 0 && close < distant && close < moving);
	assert(TrafficAvoidance::FollowingLimit(follower, State(0), 4.5f) == 0);
	const float closeFollowing = TrafficAvoidance::FollowingLimit(follower, State(30), 5.2f);
	assert(closeFollowing > 29 && closeFollowing < 31);
	assert(TrafficAvoidance::FollowingLimit(follower, State(-15), 30) < close);
	assert(TrafficAvoidance::FollowingLimit(follower, State(20, 8), 30) == TrafficAvoidance::Unrestricted);
	assert(TrafficAvoidance::FollowingLimit(follower, State(0), 500) == TrafficAvoidance::Unrestricted);

	// Following across the lap seam and after a cached projection moves.
	std::vector<RACING_LINE_POINT> line(400);
	for (int i = 0; i < 400; ++i)
	{
		const auto car = OnCircle(i, 0);
		line[i].Smooth = car.Position;
		line[i].PositiveEdge = car.Position + car.Right * 5;
		line[i].NegativeEdge = car.Position - car.Right * 5;
	}
	TrafficAvoidance planner;
	std::array<TrafficCommand, 3> commands;
	std::array<TrafficVehicle, 3> cars{ OnCircle(390, 30), OnCircle(10, 0), OnCircle(200, 20) };
	planner.Plan(line, cars, commands);
	assert(commands[0].SpeedLimit < 30 && commands[0].Leader == 1);
	assert(commands[1].SpeedLimit == TrafficAvoidance::Unrestricted);
	cars[0] = OnCircle(395, 30);
	planner.Plan(line, cars, commands);
	assert(commands[0].SpeedLimit < 30);
	planner.Reset();
	planner.Plan(line, cars, commands);
	assert(commands[0].SpeedLimit < 30);

	// Brake requests are passed to a close follower and to a fast-closing
	// follower before the gap becomes small.
	cars = { OnCircle(100, 20), OnCircle(105, 20), OnCircle(200, 20) };
	planner.Plan(line, cars, commands);
	assert(commands[0].Leader == 1 && commands[0].BrakeBlend > 0.99f);
	cars = { OnCircle(100, 30), OnCircle(135, 20), OnCircle(250, 20) };
	planner.Plan(line, cars, commands);
	assert(commands[0].Leader == 1 && commands[0].BrakeBlend > 0);
	cars[1] = OnCircle(135, 30);
	planner.Plan(line, cars, commands);
	assert(commands[0].Leader == 1 && commands[0].BrakeBlend == 0);
	cars = { OnCircle(100, 0), OnCircle(107, 0), OnCircle(200, 0) };
	planner.Plan(line, cars, commands);
	assert(commands[0].Leader == 1 && commands[0].BrakeBlend == 0 && commands[0].SpeedLimit > 0);
}
