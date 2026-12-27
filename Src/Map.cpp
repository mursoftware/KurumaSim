#include "Pch.h"
#include "Map.h"
#include "Model.h"
#include "RenderManager.h"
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

	ImVec2 Offset(ImVec2 point, ImVec2 direction, float distance)
	{
		return { point.x + direction.x * distance, point.y + direction.y * distance };
	}

	void DrawPlayer(ImDrawList& draw, ImVec2 position, Vector3 direction, float scale)
	{
		const float length = sqrtf(direction.X * direction.X + direction.Z * direction.Z);
		const ImVec2 forward = length > 0.001f
			? ImVec2(direction.X / length, -direction.Z / length) : ImVec2(0.0f, -1.0f);
		const ImVec2 side{ -forward.y, forward.x };
		const ImVec2 tip = Offset(position, forward, 9.0f * scale);
		const ImVec2 back = Offset(position, forward, -5.0f * scale);
		const ImVec2 left = Offset(back, side, 5.0f * scale);
		const ImVec2 right = Offset(back, side, -5.0f * scale);
		draw.AddTriangleFilled(tip, left, right, IM_COL32(255, 0, 0, 191));
	}

	void DrawFeather(ImDrawList& draw, ImVec2 first, ImVec2 second, ImVec2 firstOuter, ImVec2 secondOuter)
	{
		const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
		const ImU32 white = IM_COL32(255, 255, 255, 191);
		const ImU32 transparent = IM_COL32(255, 255, 255, 0);
		draw.PrimReserve(6, 4);
		const ImDrawIdx index = static_cast<ImDrawIdx>(draw._VtxCurrentIdx);
		draw.PrimWriteIdx(index);
		draw.PrimWriteIdx(index + 1);
		draw.PrimWriteIdx(index + 2);
		draw.PrimWriteIdx(index);
		draw.PrimWriteIdx(index + 2);
		draw.PrimWriteIdx(index + 3);
		draw.PrimWriteVtx(first, uv, white);
		draw.PrimWriteVtx(second, uv, white);
		draw.PrimWriteVtx(secondOuter, uv, transparent);
		draw.PrimWriteVtx(firstOuter, uv, transparent);
	}

	void DrawRank(ImDrawList& draw, const TEXTURE* numberTexture, ImVec2 position, int rank, int count, float scale)
	{
		char label[16]{};
		sprintf_s(label, "%d/%d", rank, count);
		const ImU32 white = IM_COL32(255, 255, 255, 191);
		const float height = 40.0f * scale;
		if (!numberTexture || !numberTexture->Resource.Get() || !numberTexture->ShaderResourceView.Index)
		{
			draw.AddText(ImGui::GetFont(), height, position, white, label);
			return;
		}

		const auto handle = RenderManager::GetInstance()->GetGpuDescriptorHandle(numberTexture->ShaderResourceView.Index);
		const ImTextureID texture = reinterpret_cast<ImTextureID>(handle.ptr);
		const auto description = numberTexture->Resource->GetDesc();
		const float insetX = 0.5f / static_cast<float>(description.Width);
		const float insetY = 0.5f / static_cast<float>(description.Height);
		const float digitWidth = height * 0.5f;
		const float slashWidth = 12.0f * scale;
		float x = position.x;
		for (const char* character = label; *character; ++character)
		{
			if (*character == '/')
			{
				draw.AddLine({ x + 2.0f * scale, position.y + height * 0.85f },
					{ x + slashWidth - 2.0f * scale, position.y + height * 0.15f }, white, 2.5f * scale);
				x += slashWidth;
				continue;
			}

			// The meter atlas contains the digits 0 through 9 in one row.
			const int digit = *character - '0';
			const float left = digit * 0.1f + insetX;
			const float right = (digit + 1) * 0.1f - insetX;
			draw.AddImage(texture, { x, position.y }, { x + digitWidth, position.y + height },
				{ left, insetY }, { right, 1.0f - insetY }, white);
			x += digitWidth;
		}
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



void Map::Draw(const TEXTURE* numberTexture) const
{
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	const float scale = fminf(1.5f, fminf(display.x / 1280.0f, display.y / 720.0f));
	const float worldWidth = m_Max.X - m_Min.X, worldHeight = m_Max.Y - m_Min.Y;
	if (scale <= 0.0f || !m_HasBounds || worldWidth <= 0.001f || worldHeight <= 0.001f)
		return;

	const float margin = 18.0f * scale;
	const ImVec2 mapMin{ margin, display.y - margin - 210.0f * scale };
	const ImVec2 mapMax{ margin + 300.0f * scale, display.y - margin };
	const ImVec2 trackMin{ mapMin.x + 12.0f * scale, mapMin.y + 12.0f * scale };
	const ImVec2 trackMax{ mapMax.x - 12.0f * scale, mapMax.y - 50.0f * scale };
	const float mapScale = fminf((trackMax.x - trackMin.x) / worldWidth,
		(trackMax.y - trackMin.y) / worldHeight);
	const ImVec2 center{ (trackMin.x + trackMax.x) * 0.5f, (trackMin.y + trackMax.y) * 0.5f };
	const Vector2 worldCenter{ (m_Min.X + m_Max.X) * 0.5f, (m_Min.Y + m_Max.Y) * 0.5f };
	auto project = [&](Vector2 point) -> ImVec2
	{
		return { center.x + (point.X - worldCenter.X) * mapScale,
			center.y - (point.Y - worldCenter.Y) * mapScale };
	};
	auto projectVehicle = [&](Vector3 point) -> ImVec2
	{
		const ImVec2 position = project(MapPoint(point));
		const float inset = 9.0f * scale;
		return { fminf(mapMax.x - inset, fmaxf(mapMin.x + inset, position.x)),
			fminf(trackMax.y, fmaxf(trackMin.y, position.y)) };
	};

	std::array<Vehicle, VehicleCount> vehicles;
	{
		std::lock_guard<std::mutex> lock(m_VehicleMutex);
		vehicles = m_Vehicles;
	}

	ImDrawList& draw = *ImGui::GetBackgroundDrawList();
	const ImU32 white = IM_COL32(255, 255, 255, 191);
	draw.PushClipRect(mapMin, mapMax, true);

	// Draw the road as a single color without outlining individual faces.
	const ImDrawListFlags flags = draw.Flags;
	draw.Flags &= ~ImDrawListFlags_AntiAliasedFill;
	for (size_t i = 0; i < m_Sections.size(); ++i)
	{
		const auto& a = m_Sections[i];
		const auto& b = m_Sections[(i + 1) % m_Sections.size()];
		draw.AddQuadFilled(project(a.First), project(a.Second), project(b.Second), project(b.First), white);
	}
	for (const auto& triangle : m_Triangles)
		draw.AddTriangleFilled(project(triangle[0]), project(triangle[1]), project(triangle[2]), white);
	draw.Flags = flags;

	// Fade the exterior by one screen pixel without drawing internal face edges.
	const float feather = fmaxf(1.0f, 0.85f * scale);
	for (const auto& boundary : m_Boundaries)
	{
		const ImVec2 first = project(boundary.First), second = project(boundary.Second);
		const ImVec2 firstOuter{ first.x + boundary.FirstNormal.X * feather,
			first.y - boundary.FirstNormal.Y * feather };
		const ImVec2 secondOuter{ second.x + boundary.SecondNormal.X * feather,
			second.y - boundary.SecondNormal.Y * feather };
		DrawFeather(draw, first, second, firstOuter, secondOuter);
	}

	int vehicleCount = 0;
	for (size_t i = 0; i < vehicles.size(); ++i)
	{
		if (!vehicles[i].Visible)
			continue;
		++vehicleCount;
		if (i == 0 || !IsFinite(MapPoint(vehicles[i].Position)))
			continue;
		draw.AddCircleFilled(projectVehicle(vehicles[i].Position), 4.0f * scale, IM_COL32(40, 135, 255, 191), 16);
	}
	if (vehicles[0].Visible && IsFinite(MapPoint(vehicles[0].Position)))
		DrawPlayer(draw, projectVehicle(vehicles[0].Position), vehicles[0].Direction, scale);

	if (vehicles[0].Visible && vehicles[0].Rank > 0)
	{
		const ImVec2 rankPosition{ mapMin.x, mapMax.y - 40.0f * scale };
		DrawRank(draw, numberTexture, rankPosition, vehicles[0].Rank, vehicleCount, scale);
	}
	draw.PopClipRect();
}
