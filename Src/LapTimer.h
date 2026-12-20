#pragma once

#include "AutoPlay.h"

class LapTimer
{
	int nextGate = 0;

public:
	static constexpr double Target = 60.0;
	int Lap = 0;
	double Current = 0, Last = 0, Best = 0;

	void Update(const std::vector<RACING_LINE_POINT>& line, Vector3 before, Vector3 after, double dt)
	{
		const size_t n = line.size();
		if (n <= 32)
			return;
		if (Lap)
			Current += dt;

		// Cross four finite gates in order, starting at the painted timing line.
		const size_t i = n * nextGate / 4;
		Vector3 axis = line[(i + 3) % n].Smooth - line[(i + n - 3) % n].Smooth;
		axis.Y = 0;
		const Vector3 origin = line[i].Smooth;
		const float a = Vector3::Dot(before - origin, axis);
		const float b = Vector3::Dot(after - origin, axis);
		if (a >= 0 || b < 0)
			return;

		const float fraction = -a / (b - a);
		Vector3 offset = before + (after - before) * fraction - origin;
		offset.Y = 0;
		if (offset.Length() > 13.0f)
			return;
		if (nextGate == 0)
		{
			const double remainder = (1.0 - fraction) * dt;
			if (Lap)
			{
				Last = Current - remainder;
				if (!Best || Last < Best)
					Best = Last;
			}
			++Lap;
			Current = remainder;
		}
		nextGate = (nextGate + 1) % 4;
	}
};