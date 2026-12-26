#include "../Src/DrivingAssists.h"

#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
	void Near(float actual, float expected)
	{
		assert(std::fabs(actual - expected) < 0.00001f);
	}
}

int main()
{
	using namespace DrivingAssists;

	Near(BrakeSlip(20.0f, 18.0f), 0.1f);
	Near(BrakeSlip(-20.0f, -18.0f), 0.1f);
	Near(BrakeSlip(2.5f, 2.0f), 0.2f);
	Near(BrakeSlip(1.0f, 0.0f), 0.0f);
	Near(BrakeSlip(20.0f, 22.0f), -0.1f);

	Near(TractionSlip(20.0f, 21.0f, 1.0f), 0.05f);
	Near(TractionSlip(-20.0f, -21.0f, -1.0f), 0.05f);
	Near(TractionSlip(0.0f, 1.0f, 1.0f), 0.2f);
	Near(TractionSlip(20.0f, 21.0f, 0.0f), 0.0f);

	const float dt = 1.0f / 600.0f;
	const TireBrushGrip::SlipTargets targets;
	Near(UpdateBrakeScale(1.0f, 0.05f, targets, dt), 1.0f);
	Near(UpdateBrakeScale(1.0f, 0.10f, targets, dt), 0.5f);
	Near(UpdateBrakeScale(1.0f, 0.14f, targets, dt), 0.0f);
	Near(UpdateBrakeScale(0.0f, 0.0f, targets, dt), 8.0f * dt);
	Near(UpdateBrakeScale(0.0f, 0.0f, targets, -dt), 0.0f);
	Near(TractionDemand(0.20f, targets), 1.0f);
	Near(TractionDemand(0.14f, targets), -0.5f);
	Near(FilterTractionSlip(0.1f, 0.2f, 0.0f), 0.1f);
	const float filtered = FilterTractionSlip(0.1f, 0.2f, 0.03f);
	Near(filtered, FilterTractionSlip(FilterTractionSlip(0.1f, 0.2f, 0.015f), 0.2f, 0.015f));
	assert(filtered > 0.1f && filtered < 0.2f);
	float integral = 0.0f;
	Near(UpdateTractionLimit(1.0f, 0.8f, 1.0f, integral, 0.01f), 0.75f);
	Near(integral, 0.008f);
	// Sustained slip holds a torque reduction, then negative error releases it.
	float limit = 0.75f;
	for (int i = 0; i < 100; ++i)
		limit = UpdateTractionLimit(limit, 0.8f, 1.0f, integral, 0.01f);
	assert(limit < 0.2f && integral <= 0.8f);
	for (int i = 0; i < 200; ++i)
		limit = UpdateTractionLimit(limit, 0.8f, TractionDemand(0.14f, targets), integral, 0.01f);
	Near(limit, 1.0f);
	Near(integral, 0.0f);
	// A large error cannot wind up the integral or bypass the fall rate.
	Near(UpdateTractionLimit(1.0f, 0.3f, 10.0f, integral, 0.01f), 0.15f);
	Near(integral, 0.0f);
	Near(UpdateTractionLimit(0.5f, 0.8f, -1.0f, integral, -0.01f), 0.5f);

	// A delayed tire response should settle near the target without cycling.
	float slip = 0.04f, cap = 1.0f, state = 0.0f;
	float minCap = 1.0f, maxCap = 0.0f;
	const float blend = 1.0f - std::exp(-dt / 0.03f);
	for (int i = 0; i < 3600; ++i)
	{
		cap = UpdateTractionLimit(cap, 1.0f, (slip - 0.20f) / 0.10f, state, dt);
		slip += (0.04f + 0.30f * cap - slip) * blend;
		if (i >= 3000)
		{
			minCap = std::fmin(minCap, cap);
			maxCap = std::fmax(maxCap, cap);
		}
	}
	assert(std::fabs(slip - 0.20f) < 0.005f);
	assert(maxCap - minCap < 0.01f);

	std::puts("Driving assists tests passed");
}
