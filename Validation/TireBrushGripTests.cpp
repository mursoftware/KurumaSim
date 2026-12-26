#include "../Src/TireBrushGrip.h"

#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
	void CheckTargets(const TireBrushGrip::SlipTargets& t)
	{
		assert(std::isfinite(t.brakeStart) && std::isfinite(t.brakeFull));
		assert(std::isfinite(t.tractionStart) && std::isfinite(t.tractionRelease));
		assert(t.brakeFull > t.brakeStart);
		assert(t.tractionStart > t.tractionRelease);
	}

	void Print(const char* name, const TireBrushGrip::SlipTargets& t)
	{
		std::printf("%s brake %.3f-%.3f traction %.3f/%.3f\n", name,
			t.brakeStart, t.brakeFull, t.tractionStart, t.tractionRelease);
	}
}

int main()
{
	TireBrushGrip::Parameters p{ 0.331f, 16000.0f, 30000.0f, 1.2f, 1.1f, 100 };
	TireBrushGrip::Profile standard, stiff, wet;
	standard.Build(p);
	p.longitudinalStiffness = 60000.0f;
	stiff.Build(p);
	p.longitudinalStiffness = 30000.0f;
	p.staticFriction = 0.65f;
	p.slidingFriction = 0.55f;
	wet.Build(p);

	const auto base = standard.Get(3700.0f, 0.0f);
	const auto harder = stiff.Get(3700.0f, 0.0f);
	const auto lowGrip = wet.Get(3700.0f, 0.0f);
	const auto turning = standard.Get(3700.0f, 0.8f * 1.2f * 3700.0f);
	for (const auto& t : { base, harder, lowGrip, turning, standard.Get(1000.0f, 0.0f),
		standard.Get(8000.0f, 0.0f), standard.Get(0.0f, 0.0f) }) CheckTargets(t);
	Print("standard", base);
	Print("stiff", harder);
	Print("low grip", lowGrip);
	Print("cornering", turning);
	assert(harder.brakeFull < base.brakeFull && harder.tractionStart < base.tractionStart);
	assert(lowGrip.brakeFull < base.brakeFull && lowGrip.tractionStart < base.tractionStart);
	assert(turning.brakeFull < base.brakeFull && turning.tractionStart < base.tractionStart);
	assert(std::fabs(standard.Get(2000.0f, 0.0f).brakeFull - standard.Get(8000.0f, 0.0f).brakeFull) > 0.001f);
	const float mid = (standard.Get(3000.0f, 0.0f).brakeFull + standard.Get(4000.0f, 0.0f).brakeFull) * 0.5f;
	assert(std::fabs(standard.Get(3500.0f, 0.0f).brakeFull - mid) < 0.00001f);
	// A stiff tire should reach near its longitudinal-force peak before TCS cuts.
	TireBrushGrip::Profile reference;
	reference.Build({ 0.331f, 30000.0f, 60000.0f, 1.2f, 1.1f, 100 });
	const auto referenceTargets = reference.Get(3700.0f, 0.0f);
	CheckTargets(referenceTargets);
	assert(referenceTargets.tractionStart > 0.20f && referenceTargets.tractionStart < 0.28f);

	TireBrushGrip::Profile invalid;
	p.radius = 0.0f;
	invalid.Build(p);
	CheckTargets(invalid.Get(3700.0f, 0.0f));
	p.radius = 0.331f;
	p.staticFriction = p.slidingFriction = 0.0f;
	invalid.Build(p);
	const auto noGrip = invalid.Get(3700.0f, 0.0f);
	CheckTargets(noGrip);
	assert(noGrip.brakeFull < 0.01f && noGrip.tractionStart < 0.01f);
}
