#include "Pch.h"
#include "Map.h"
#include "Model.h"
#include "UI.h"
#include <cmath>
#include <initializer_list>
#include <map>
#include <utility>

namespace
{
	Vector2 MapPoint(Vector3 position)
	{
		return { position.X, position.Z };
	}

	bool IsFinite(Vector2 point)
	{
		return std::isfinite(point.X) && std::isfinite(point.Y);
	}

	float DistanceToSegmentSq(Vector2 point, Vector2 start, Vector2 end)
	{
		const float dx = end.X - start.X, dy = end.Y - start.Y;
		const float lengthSq = dx * dx + dy * dy;
		const float t = lengthSq > 0.0f
			? fminf(1.0f, fmaxf(0.0f, ((point.X - start.X) * dx + (point.Y - start.Y) * dy) / lengthSq))
			: 0.0f;
		const float x = point.X - (start.X + t * dx);
		const float y = point.Y - (start.Y + t * dy);
		return x * x + y * y;
	}

	// Keep both edges within the same error tolerance when simplifying the circuit.
	void SimplifyLine(const std::vector<RACING_LINE_POINT>& line, size_t first, size_t last,
		float toleranceSq, std::vector<size_t>& indices)
	{
		const auto& start = line[first % line.size()];
		const auto& end = line[last % line.size()];
		float largest = toleranceSq;
		size_t split = last;
		for (size_t i = first + 1; i < last; ++i)
		{
			const auto& point = line[i % line.size()];
			const float error = fmaxf(
				DistanceToSegmentSq(MapPoint(point.PositiveEdge), MapPoint(start.PositiveEdge), MapPoint(end.PositiveEdge)),
				DistanceToSegmentSq(MapPoint(point.NegativeEdge), MapPoint(start.NegativeEdge), MapPoint(end.NegativeEdge)));
			if (error > largest)
			{
				largest = error;
				split = i;
			}
		}

		if (split != last)
		{
			SimplifyLine(line, first, split, toleranceSq, indices);
			SimplifyLine(line, split, last, toleranceSq, indices);
		}
		else
			indices.push_back(last);
	}

	Vector2 Offset(Vector2 point, Vector2 direction, float distance)
	{
		return { point.X + direction.X * distance, point.Y + direction.Y * distance };
	}

	void DrawPlayer(UI& ui, Vector2 position, Vector3 direction, float scale)
	{
		const float length = sqrtf(direction.X * direction.X + direction.Z * direction.Z);
		const Vector2 forward = length > 0.001f
			? Vector2{ direction.X / length, -direction.Z / length } : Vector2{ 0.0f, -1.0f };
		const Vector2 side{ -forward.Y, forward.X };
		auto arrow = [&](float tipLength, float backLength, float halfWidth, Vector4 color)
		{
			const Vector2 tip = Offset(position, forward, tipLength * scale);
			const Vector2 back = Offset(position, forward, -backLength * scale);
			ui.Triangle(tip, Offset(back, side, halfWidth * scale), Offset(back, side, -halfWidth * scale), color);
		};
		arrow(9.0f, 5.5f, 5.0f, UI::Color(11, 19, 29, UITheme::TextAlpha));
		arrow(7.0f, 4.0f, 3.5f, UITheme::AccentText());
	}
}
void Map::Include(Vector2 point)
{
	if (!m_HasBounds)
	{
		m_Min = m_Max = point;
		m_HasBounds = true;
		return;
	}
	m_Min.X = fminf(m_Min.X, point.X);
	m_Min.Y = fminf(m_Min.Y, point.Y);
	m_Max.X = fmaxf(m_Max.X, point.X);
	m_Max.Y = fmaxf(m_Max.Y, point.Y);
}

void Map::BuildBoundaries()
{
	using VertexKey = std::pair<long long, long long>;
	using EdgeKey = std::pair<VertexKey, VertexKey>;
	struct Edge
	{
		Vector2 First{};
		Vector2 Second{};
		Vector2 Normal{};
		int Count{};
	};

	auto key = [](Vector2 point) -> VertexKey
	{
		return { std::llround(static_cast<double>(point.X) * 100.0),
			std::llround(static_cast<double>(point.Y) * 100.0) };
	};
	std::map<EdgeKey, Edge> edges;
	auto addFace = [&](std::initializer_list<Vector2> points)
	{
		const Vector2 origin = *points.begin();
		float area = 0.0f;
		Vector2 previous = origin;
		for (Vector2 point : points)
		{
			area += (previous.X - origin.X) * (point.Y - origin.Y)
				- (previous.Y - origin.Y) * (point.X - origin.X);
			previous = point;
		}
		if (fabsf(area) < 0.0001f)
			return;

		previous = *(points.end() - 1);
		for (Vector2 point : points)
		{
			const float dx = point.X - previous.X, dy = point.Y - previous.Y;
			const float length = sqrtf(dx * dx + dy * dy);
			const VertexKey firstKey = key(previous), secondKey = key(point);
			if (length > 0.0001f && firstKey != secondKey)
			{
				const EdgeKey edgeKey = firstKey < secondKey
					? EdgeKey{ firstKey, secondKey } : EdgeKey{ secondKey, firstKey };
				auto& edge = edges[edgeKey];
				if (edge.Count++ == 0)
				{
					const float winding = area > 0.0f ? 1.0f : -1.0f;
					edge.First = previous;
					edge.Second = point;
					edge.Normal = { winding * dy / length, -winding * dx / length };
				}
			}
			previous = point;
		}
	};

	for (size_t i = 0; i < m_Sections.size(); ++i)
	{
		const auto& first = m_Sections[i];
		const auto& second = m_Sections[(i + 1) % m_Sections.size()];
		addFace({ first.First, first.Second, second.Second, second.First });
	}
	for (const auto& triangle : m_Triangles)
		addFace({ triangle[0], triangle[1], triangle[2] });

	// Average only exterior edge normals so adjacent faces do not create seams.
	std::map<VertexKey, Vector2> normals;
	for (const auto& entry : edges)
	{
		const auto& edge = entry.second;
		if (edge.Count != 1)
			continue;
		for (Vector2 point : { edge.First, edge.Second })
		{
			auto& normal = normals[key(point)];
			normal.X += edge.Normal.X;
			normal.Y += edge.Normal.Y;
		}
	}
	auto cornerNormal = [&](Vector2 point, Vector2 edgeNormal) -> Vector2
	{
		const Vector2 sum = normals[key(point)];
		const float length = sqrtf(sum.X * sum.X + sum.Y * sum.Y);
		if (length < 0.0001f)
			return edgeNormal;
		const Vector2 normal{ sum.X / length, sum.Y / length };
		const float dot = normal.X * edgeNormal.X + normal.Y * edgeNormal.Y;
		const float miter = 1.0f / fmaxf(dot, 0.67f);
		return { normal.X * miter, normal.Y * miter };
	};

	m_Boundaries.clear();
	for (const auto& entry : edges)
	{
		const auto& edge = entry.second;
		if (edge.Count == 1)
			m_Boundaries.push_back({ edge.First, edge.Second,
				cornerNormal(edge.First, edge.Normal), cornerNormal(edge.Second, edge.Normal) });
	}
}

void Map::Load(const Model& model)
{
	m_Sections.clear();
	m_Triangles.clear();
	m_Boundaries.clear();
	m_HasBounds = false;
	SetVehicles({});

	const auto& line = model.GetRacingLine();
	bool hasLine = line.size() > 32;
	for (const auto& point : line)
	{
		if (!IsFinite(MapPoint(point.PositiveEdge)) || !IsFinite(MapPoint(point.NegativeEdge)))
		{
			hasLine = false;
			break;
		}
	}

	if (hasLine)
	{
		for (const auto& point : line)
		{
			Include(MapPoint(point.PositiveEdge));
			Include(MapPoint(point.NegativeEdge));
		}
		const float extent = fmaxf(m_Max.X - m_Min.X, m_Max.Y - m_Min.Y);
		const float tolerance = extent / 1200.0f;
		std::vector<size_t> indices{ 0 };
		SimplifyLine(line, 0, line.size() / 2, tolerance * tolerance, indices);
		SimplifyLine(line, line.size() / 2, line.size(), tolerance * tolerance, indices);
		indices.pop_back(); // The final point closes the circuit at index zero.
		for (size_t index : indices)
			m_Sections.push_back({ MapPoint(line[index].PositiveEdge), MapPoint(line[index].NegativeEdge) });
		BuildBoundaries();
		return;
	}

	// Courses without a racing line use their road triangles.
	for (const auto& triangle : model.GetRoadTriangles())
	{
		const std::array<Vector2, 3> points{
			MapPoint(triangle[0]), MapPoint(triangle[1]), MapPoint(triangle[2]) };
		if (!IsFinite(points[0]) || !IsFinite(points[1]) || !IsFinite(points[2]))
			continue;
		const float area = (points[1].X - points[0].X) * (points[2].Y - points[0].Y)
			- (points[1].Y - points[0].Y) * (points[2].X - points[0].X);
		if (fabsf(area) < 0.0001f)
			continue;

		m_Triangles.push_back(points);
		for (Vector2 point : points)
			Include(point);
	}
	BuildBoundaries();
}

void Map::SetVehicles(const std::array<Vehicle, VehicleCount>& vehicles)
{
	std::lock_guard<std::mutex> lock(m_VehicleMutex);
	m_Vehicles = vehicles;
}



void Map::Draw() const
{
	UI& ui = UI::Get();
	const float scale = fminf(1.5f, fminf(ui.GetWidth() / 1280.0f, ui.GetHeight() / 720.0f));
	const float worldWidth = m_Max.X - m_Min.X, worldHeight = m_Max.Y - m_Min.Y;
	if (scale <= 0.0f || !m_HasBounds || worldWidth <= 0.001f || worldHeight <= 0.001f)
		return;

	const float margin = 18.0f * scale;
	const Vector2 mapMin{ margin, ui.GetHeight() - margin - 190.0f * scale };
	const Vector2 mapMax{ margin + 270.0f * scale, ui.GetHeight() - margin };
	const Vector2 trackMin{ mapMin.X + 18.0f * scale, mapMin.Y + 40.0f * scale };
	const Vector2 trackMax{ mapMax.X - 18.0f * scale, mapMax.Y - 18.0f * scale };
	const float mapScale = fminf((trackMax.X - trackMin.X) / worldWidth,
		(trackMax.Y - trackMin.Y) / worldHeight);
	const Vector2 center{ (trackMin.X + trackMax.X) * 0.5f, (trackMin.Y + trackMax.Y) * 0.5f };
	const Vector2 worldCenter{ (m_Min.X + m_Max.X) * 0.5f, (m_Min.Y + m_Max.Y) * 0.5f };
	auto project = [&](Vector2 point) -> Vector2
	{
		return { center.X + (point.X - worldCenter.X) * mapScale,
			center.Y - (point.Y - worldCenter.Y) * mapScale };
	};
	auto projectVehicle = [&](Vector3 point) -> Vector2
	{
		const Vector2 position = project(MapPoint(point));
		return { fminf(trackMax.X, fmaxf(trackMin.X, position.X)),
			fminf(trackMax.Y, fmaxf(trackMin.Y, position.Y)) };
	};

	std::array<Vehicle, VehicleCount> vehicles;
	{
		std::lock_guard<std::mutex> lock(m_VehicleMutex);
		vehicles = m_Vehicles;
	}

	int vehicleCount = 0;
	for (const Vehicle& vehicle : vehicles)
		if (vehicle.Visible) ++vehicleCount;

	auto point = [&](float x, float y) -> Vector2 { return { mapMin.X + x * scale, mapMin.Y + y * scale }; };
	ui.Rect(mapMin, mapMax, UITheme::Panel(), 8.0f * scale);
	ui.TextInRect(point(12, 4), point(120, 27), 13.0f * scale, UITheme::AccentText(), "MAP", UI::TextAlignment::Left);
	if (vehicles[0].Visible && vehicles[0].Rank > 0)
	{
		char label[32]{};
		sprintf_s(label, "POS %d/%d", vehicles[0].Rank, vehicleCount);
		ui.TextInRect(point(130, 4), point(258, 27), 13.0f * scale, UITheme::MutedText(), label, UI::TextAlignment::Right);
	}
	ui.Rect(point(9, 30), point(261, 181), UITheme::Row(), 5.0f * scale);

	const Vector4 road = UITheme::MutedText();
	const Vector4 transparent = UI::Color(157, 178, 192, 0);
	ui.PushClip(point(9, 30), point(261, 181));
	for (size_t i = 0; i < m_Sections.size(); ++i)
	{
		const auto& a = m_Sections[i];
		const auto& b = m_Sections[(i + 1) % m_Sections.size()];
		ui.Quad(project(a.First), road, project(a.Second), road, project(b.Second), road, project(b.First), road);
	}
	for (const auto& triangle : m_Triangles)
		ui.Triangle(project(triangle[0]), project(triangle[1]), project(triangle[2]), road);

	// Fade the exterior by one screen pixel without drawing internal face edges.
	const float feather = fmaxf(1.0f, 0.85f * scale);
	for (const auto& boundary : m_Boundaries)
	{
		const Vector2 first = project(boundary.First), second = project(boundary.Second);
		const Vector2 firstOuter{ first.X + boundary.FirstNormal.X * feather, first.Y - boundary.FirstNormal.Y * feather };
		const Vector2 secondOuter{ second.X + boundary.SecondNormal.X * feather, second.Y - boundary.SecondNormal.Y * feather };
		ui.Quad(first, road, second, road, secondOuter, transparent, firstOuter, transparent);
	}

	for (size_t i = 0; i < vehicles.size(); ++i)
	{
		if (!vehicles[i].Visible) continue;
		if (i == 0 || !IsFinite(MapPoint(vehicles[i].Position))) continue;
		const Vector2 position = projectVehicle(vehicles[i].Position);
		ui.Circle(position, 4.5f * scale, UI::Color(11, 19, 29, UITheme::TextAlpha));
		ui.Circle(position, 3.0f * scale, UITheme::Text());
	}
	if (vehicles[0].Visible && IsFinite(MapPoint(vehicles[0].Position)))
		DrawPlayer(ui, projectVehicle(vehicles[0].Position), vehicles[0].Direction, scale);
	ui.PopClip();
}
