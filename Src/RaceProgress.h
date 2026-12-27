#pragma once

#include "AutoPlay.h"
#include <cfloat>
#include <cmath>

// Tracks a vehicle's continuous position along the closed racing line.
class RaceProgress
{
private:
	size_t m_Segment{};
	double m_Progress{};
	Vector3 m_LastPosition{};
	bool m_Valid{};

public:
	void Reset()
	{
		m_Segment = 0;
		m_Progress = 0.0;
		m_LastPosition = Vector3{};
		m_Valid = false;
	}

	double GetProgress() const { return m_Progress; }

	void Update(const std::vector<RACING_LINE_POINT>& line, Vector3 position, double reference)
	{
		const size_t count = line.size();
		if (count <= 32 || !std::isfinite(position.X) || !std::isfinite(position.Z))
		{
			Reset();
			return;
		}

		const float dx = position.X - m_LastPosition.X, dz = position.Z - m_LastPosition.Z;
		const bool relocated = !m_Valid || dx * dx + dz * dz > 400.0f;
		size_t nearest = 0;
		float fraction = 0.0f, best = FLT_MAX;
		auto consider = [&](size_t i)
		{
			const Vector3& start = line[i].Smooth;
			const Vector3& end = line[(i + 1) % count].Smooth;
			const float x = end.X - start.X, z = end.Z - start.Z;
			const float lengthSq = x * x + z * z;
			const float t = lengthSq > 0.0001f ? fminf(1.0f, fmaxf(0.0f,
				((position.X - start.X) * x + (position.Z - start.Z) * z) / lengthSq)) : 0.0f;
			const float ex = position.X - (start.X + t * x), ez = position.Z - (start.Z + t * z);
			const float distance = ex * ex + ez * ez;
			if (distance < best)
			{
				best = distance;
				nearest = i;
				fraction = t;
			}
		};

		if (relocated)
		{
			for (size_t i = 0; i < count; ++i)
				consider(i);
		}
		else
		{
			// Search near the previous station to avoid jumping to a nearby
			// parallel part of the circuit.
			constexpr size_t radius = 12;
			const size_t start = (m_Segment + count - radius) % count;
			for (size_t i = 0; i <= 2 * radius; ++i)
				consider((start + i) % count);

			if (best > 625.0f)
			{
				// Reacquire the line when the vehicle returns from far off track.
				for (size_t i = 0; i < count; ++i)
					consider(i);
			}
		}
		m_LastPosition = position;
		if (best > 625.0f)
			return;

		const double station = static_cast<double>(nearest) + fraction;
		const double period = static_cast<double>(count);
		if (relocated)
		{
			// Align a newly placed vehicle with the player's current lap.
			m_Progress = station + std::round((reference - station) / period) * period;
			m_Valid = true;
		}
		else
		{
			const double previous = m_Progress - std::floor(m_Progress / period) * period;
			double delta = station - previous;
			if (delta > period * 0.5) delta -= period;
			if (delta < -period * 0.5) delta += period;
			m_Progress += delta;
		}
		m_Segment = nearest;
	}
};
