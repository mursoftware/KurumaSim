#pragma once

#include "MatrixVector.h"
#include <array>
#include <mutex>
#include <vector>

struct TEXTURE;

class Map
{
public:
	static constexpr size_t VehicleCount = 3;

	struct Vehicle
	{
		Vector3 Position{};
		Vector3 Direction{};
		bool Visible{};
		int Rank{};
	};

private:
	struct Section
	{
		Vector2 First{};
		Vector2 Second{};
	};

	struct Boundary
	{
		Vector2 First{};
		Vector2 Second{};
		Vector2 FirstNormal{};
		Vector2 SecondNormal{};
	};

	std::vector<Section> m_Sections;
	std::vector<std::array<Vector2, 3>> m_Triangles;
	std::vector<Boundary> m_Boundaries;
	Vector2 m_Min{};
	Vector2 m_Max{};
	bool m_HasBounds{};

	mutable std::mutex m_VehicleMutex;
	std::array<Vehicle, VehicleCount> m_Vehicles{};

	void Include(Vector2 point);
	void BuildBoundaries();

public:
	void Load(const class Model& model);
	void SetVehicles(const std::array<Vehicle, VehicleCount>& vehicles);
	void Draw(const TEXTURE* numberTexture) const;
};
