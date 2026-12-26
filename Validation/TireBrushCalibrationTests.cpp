#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace
{
	constexpr double Pi = 3.14159265358979323846;
	constexpr int SamplesPerRow = 100;
	constexpr double ReferenceLoad = 3700.0;

	struct Tire
	{
		double radius = 0.0;
		double lateral = 0.0;
		double normal = 0.0;
		double longitudinal = 0.0;
	};

	bool ReadTire(const char* path, const std::string& section, Tire& tire)
	{
		std::ifstream file(path);
		std::string line, current;
		while (std::getline(file, line))
		{
			if (!line.empty() && line.back() == '\r') line.pop_back();
			if (!line.empty() && line.front() == '[') current = line;
			if (current != section) continue;
			const auto equals = line.find('=');
			if (equals == std::string::npos) continue;
			std::string key = line.substr(0, equals);
			key.erase(key.find_last_not_of(" \t") + 1);
			std::istringstream value(line.substr(equals + 1));
			if (key == "RADIUS") value >> tire.radius;
			if (key == "SPRING_RATIO")
			{
				char comma1 = 0, comma2 = 0;
				value >> tire.lateral >> comma1 >> tire.normal >> comma2 >> tire.longitudinal;
				if (!value || comma1 != ',' || comma2 != ',') return false;
			}
		}
		return tire.radius > 0 && tire.lateral > 0 && tire.normal > 0 && tire.longitudinal > 0;
	}

	// Phase-averaged upright wheel on a flat road, using TireRB's normal force cap.
	double NormalForce(const Tire& tire, double deflection)
	{
		constexpr int phases = 40000;
		double sum = 0.0;
		for (int i = 0; i < phases; ++i)
		{
			const double angle = 2.0 * Pi * i / phases;
			const double compression = tire.radius * std::cos(angle) - tire.radius + deflection;
			if (compression > 0.0)
				sum += std::min(1000.0, tire.normal * compression);
		}
		return sum * SamplesPerRow / phases;
	}

	bool CheckTire(const char* path, const std::string& section, bool strict)
	{
		Tire tire;
		if (!ReadTire(path, section, tire)) return false;
		if (NormalForce(tire, tire.radius) < ReferenceLoad) return false;
		double low = 0.0, high = tire.radius;
		for (int i = 0; i < 40; ++i)
		{
			const double middle = (low + high) * 0.5;
			if (NormalForce(tire, middle) < ReferenceLoad) low = middle;
			else high = middle;
		}
		const double deflection = (low + high) * 0.5;
		const double vertical = (NormalForce(tire, deflection + 0.00001)
			- NormalForce(tire, deflection - 0.00001)) / 0.00002;
		const double angle = std::acos(1.0 - deflection / tire.radius);
		const double rollingRadius = tire.radius * std::sin(angle) / angle;
		// Small-slip, no-sliding continuum estimates for this upright geometry.
		const double longitudinal = tire.longitudinal * SamplesPerRow / Pi * angle * angle * rollingRadius;
		const double lateral = 1.5 * tire.lateral / tire.longitudinal * longitudinal;
		std::cout << section << " deflection_mm=" << deflection * 1000.0
			<< " vertical_N_per_m=" << vertical << " slip_N=" << longitudinal
			<< " cornering_N_per_rad=" << lateral << '\n';
		const bool referenceRange = vertical >= 150000.0 && vertical <= 260000.0
			&& longitudinal >= 25000.0 && longitudinal <= 60000.0
			&& lateral >= 40000.0 && lateral <= 85000.0;
		if (!referenceRange) std::cerr << section << " is outside the reference calibration range\n";
		const bool valid = std::isfinite(vertical) && vertical > 0.0
			&& std::isfinite(longitudinal) && longitudinal > 0.0
			&& std::isfinite(lateral) && lateral > 0.0;
		return valid && (!strict || referenceRange);
	}
}

int main(int argc, char** argv)
{
	const char* path = "Asset/Car/DB06/data.ini";
	bool strict = false;
	for (int i = 1; i < argc; ++i)
	{
		if (std::string(argv[i]) == "--strict") strict = true;
		else path = argv[i];
	}
	const bool front = CheckTire(path, "[TIRE_FRONT]", strict);
	const bool rear = CheckTire(path, "[TIRE_REAR]", strict);
	return front && rear ? 0 : 1;
}
