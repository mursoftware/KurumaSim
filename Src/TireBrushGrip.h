#pragma once

#include <array>
#include <cmath>

namespace TireBrushGrip
{
	constexpr float NormalLimitPerSample = 1000.0f;

	struct Parameters
	{
		float radius;
		float normalStiffness;
		float longitudinalStiffness;
		float staticFriction;
		float slidingFriction;
		int samplesPerRow;
	};

	struct SlipTargets
	{
		// Fallback values for an invalid or not yet loaded tire profile.
		float brakeStart = 0.06f;
		float brakeFull = 0.14f;
		float tractionStart = 0.16f;
		float tractionRelease = 0.12f;
		float freeDriveSlip = 0.0f;
	};

	class Profile
	{
		static constexpr int LoadCount = 15;
		static constexpr double Pi = 3.14159265358979323846;
		std::array<SlipTargets, LoadCount> m_Targets{};
		float m_StaticFriction = 0.0f;

		static float LoadAt(int index)
		{
			static const float loads[LoadCount] = {
				100, 250, 500, 1000, 2000, 3000, 4000, 5000, 6000,
				8000, 10000, 12000, 16000, 24000, 32000
			};
			return loads[index];
		}

		static double NormalForce(const Parameters& p, double angle)
		{
			const double c = std::cos(angle);
			const double capCos = c + NormalLimitPerSample / (p.normalStiffness * p.radius);
			const double capAngle = capCos < 1.0 ? std::acos(capCos) : 0.0;
			const double force = NormalLimitPerSample * capAngle + p.normalStiffness * p.radius
				* (std::sin(angle) - std::sin(capAngle) - (angle - capAngle) * c);
			return force * p.samplesPerRow / Pi;
		}

		static SlipTargets Calculate(const Parameters& p, float load)
		{
			double low = 0.0, high = Pi * 0.5;
			for (int i = 0; i < 32; ++i)
			{
				const double middle = (low + high) * 0.5;
				if (NormalForce(p, middle) < load) low = middle;
				else high = middle;
			}
			const double angle = (low + high) * 0.5;
			const double freeSlip = angle / std::sin(angle) - 1.0;
			constexpr int Segments = 64;
			double advance[Segments], normal[Segments];
			const double step = 2.0 * angle / Segments;
			for (int i = 0; i < Segments; ++i)
			{
				const double a = angle - i * step;
				const double b = a - step;
				advance[i] = p.radius * (std::sin(a) - std::sin(b));
				normal[i] = std::fmin(NormalLimitPerSample, p.normalStiffness * p.radius
					* (std::cos((a + b) * 0.5) - std::cos(angle)));
			}

			// Integrate the same elastic and sliding law used by TireRB along the patch.
			auto forceAt = [&](double slip, bool braking)
			{
				const double travel = p.radius / (braking ? 1.0 - slip : 1.0 + slip) * step;
				double displacement = 0.0, force = 0.0;
				for (int i = 0; i < Segments; ++i)
				{
					displacement += advance[i] - travel;
					double f = p.longitudinalStiffness * displacement;
					if (std::fabs(f) > p.staticFriction * normal[i])
					{
						f = std::copysign(p.slidingFriction * normal[i], f);
						displacement = f / p.longitudinalStiffness;
					}
					force += f;
				}
				return (braking ? -force : force) * step * p.samplesPerRow / (2.0 * Pi);
			};

			struct Crossings { float start, full; };
			auto crossings = [&](bool braking, double startFraction, double fullFraction)
			{
				constexpr int Steps = 128;
				double slips[Steps + 1], forces[Steps + 1], peak = 0.0;
				const double first = braking ? -freeSlip : freeSlip;
				const double last = braking ? 0.98 : 2.0;
				for (int i = 0; i <= Steps; ++i)
				{
					const double t = static_cast<double>(i) / Steps;
					slips[i] = first + (last - first) * t * t;
					forces[i] = forceAt(slips[i], braking);
					peak = std::fmax(peak, forces[i]);
				}
				auto firstCrossing = [&](double fraction)
				{
					const double goal = peak * fraction;
					for (int i = 1; i <= Steps; ++i)
						if (forces[i] >= goal && forces[i] > forces[i - 1])
							return static_cast<float>(slips[i - 1] + (slips[i] - slips[i - 1])
								* (goal - forces[i - 1]) / (forces[i] - forces[i - 1]));
					return static_cast<float>(last);
				};
				const float start = firstCrossing(startFraction);
				return Crossings{ start, std::fmax(start + 0.0005f, firstCrossing(fullFraction)) };
			};
			// Brake modulation spans high force to near-peak force. Traction
			// starts near the peak and uses the lower level to scale recovery.
			const Crossings brake = crossings(true, 0.75, 0.995);
			const Crossings traction = crossings(false, 0.85, 0.995);
			return { brake.start, brake.full, traction.full, traction.start, static_cast<float>(freeSlip) };
		}

	public:
		void Build(const Parameters& p)
		{
			m_StaticFriction = 0.0f;
			for (auto& target : m_Targets) target = SlipTargets{};
			if (!(p.radius > 0 && p.normalStiffness > 0 && p.longitudinalStiffness > 0
				&& p.staticFriction >= 0 && p.slidingFriction >= 0 && p.samplesPerRow > 0)
				|| !std::isfinite(p.radius + p.normalStiffness + p.longitudinalStiffness
					+ p.staticFriction + p.slidingFriction)) return;
			if (p.staticFriction == 0.0f)
			{
				for (auto& target : m_Targets) target = { 0.0f, 0.002f, 0.005f, 0.002f, 0.0f };
				return;
			}
			m_StaticFriction = p.staticFriction;
			for (int i = 0; i < LoadCount; ++i) m_Targets[i] = Calculate(p, LoadAt(i));
		}

		SlipTargets Get(float load, float lateralForce) const
		{
			if (m_StaticFriction <= 0.0f) return m_Targets[0];
			int upper = 1;
			while (upper < LoadCount - 1 && load > LoadAt(upper)) ++upper;
			const int lower = upper - 1;
			const float t = std::fmax(0.0f, std::fmin(1.0f,
				(load - LoadAt(lower)) / (LoadAt(upper) - LoadAt(lower))));
			const auto& a = m_Targets[lower];
			const auto& b = m_Targets[upper];
			auto blend = [t](float x, float y) { return x + t * (y - x); };
			SlipTargets result{ blend(a.brakeStart, b.brakeStart), blend(a.brakeFull, b.brakeFull),
				blend(a.tractionStart, b.tractionStart), blend(a.tractionRelease, b.tractionRelease),
				blend(a.freeDriveSlip, b.freeDriveSlip) };
			// Lateral force consumes part of the available friction circle.
			const float usage = std::fmin(0.95f, std::fabs(lateralForce) /
				(m_StaticFriction * std::fmax(100.0f, load)));
			const float longitudinal = std::sqrt(1.0f - usage * usage);
			const float brakeFree = -result.freeDriveSlip;
			result.brakeStart = brakeFree + (result.brakeStart - brakeFree) * longitudinal;
			result.brakeFull = brakeFree + (result.brakeFull - brakeFree) * longitudinal;
			result.tractionStart = result.freeDriveSlip + (result.tractionStart - result.freeDriveSlip) * longitudinal;
			result.tractionRelease = result.freeDriveSlip + (result.tractionRelease - result.freeDriveSlip) * longitudinal;
			return result;
		}
	};
}
