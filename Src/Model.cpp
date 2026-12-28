
#include "Pch.h"

#include <stdio.h>
#include <map>
#include <set>
#include <sstream>
#include <cmath>
#include <cfloat>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

#include "GameManager.h"
#include "RenderManager.h"
#include "DrawCallTimer.h"
#include "MatrixVector.h"
#include "Model.h"
#include "VertexAmbientOcclusion.h"

namespace
{
	constexpr float COLLISION_CELL_SIZE = 5.0f;
	constexpr DWORD CourseAoMagic = 0x31414F43; // COA1
	constexpr DWORD CourseAoVersion = 2;

	struct CourseAoStamp
	{
		DWORD m_Magic{};
		DWORD m_Version{};
		DWORD m_SourceKind{};
	};

	bool IsExpandedObj(const std::string& path)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file)
			return false;

		constexpr char pointer[] = "version https://git-lfs.github.com/spec/v1";
		char header[sizeof(pointer) - 1]{};
		return !file.read(header, sizeof(header)) || memcmp(header, pointer, sizeof(header)) != 0;
	}

	bool IsNewerFile(const std::string& path, const FILETIME& time)
	{
		WIN32_FILE_ATTRIBUTE_DATA info{};
		return !path.empty() && GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &info)
			&& CompareFileTime(&info.ftLastWriteTime, &time) > 0;
	}

	bool IsCourseAoCacheCurrent(const std::string& cache, const std::string& source,
		const std::string& originalBinary, const std::string& material, bool expanded)
	{
		WIN32_FILE_ATTRIBUTE_DATA info{};
		if (!GetFileAttributesExA(cache.c_str(), GetFileExInfoStandard, &info))
			return false;

		std::ifstream file(cache, std::ios::binary);
		CourseAoStamp stamp{};
		file.seekg(-static_cast<std::streamoff>(sizeof(stamp)), std::ios::end);
		if (!file.read(reinterpret_cast<char*>(&stamp), sizeof(stamp))
			|| stamp.m_Magic != CourseAoMagic || stamp.m_Version != CourseAoVersion
			|| stamp.m_SourceKind != (expanded ? 1u : 0u))
			return false;

		return !IsNewerFile(expanded ? source : originalBinary, info.ftLastWriteTime)
			&& !IsNewerFile(material, info.ftLastWriteTime);
	}

	bool WriteCourseAoBytes(HANDLE file, const void* data, size_t size)
	{
		const auto* bytes = static_cast<const unsigned char*>(data);
		while (size)
		{
			const DWORD count = static_cast<DWORD>(min(size, size_t(1) << 30));
			DWORD written{};
			if (!WriteFile(file, bytes, count, &written, nullptr) || written != count)
				return false;

			bytes += count;
			size -= count;
		}

		return true;
	}

	bool SaveCourseAoCache(const std::string& path, float scale, const MODEL& model, bool expanded)
	{
		HANDLE file = INVALID_HANDLE_VALUE;
		std::string temporary;
		for (unsigned attempt = 0; attempt < 32 && file == INVALID_HANDLE_VALUE; ++attempt)
		{
			temporary = path + ".tmp." + std::to_string(GetCurrentProcessId()) + "." + std::to_string(attempt);
			file = CreateFileA(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
				FILE_ATTRIBUTE_NORMAL, nullptr);
		}
		if (file == INVALID_HANDLE_VALUE)
			return false;

		const CourseAoStamp stamp{ CourseAoMagic, CourseAoVersion, expanded ? 1u : 0u };
		bool ok = WriteCourseAoBytes(file, &scale, sizeof(scale))
			&& WriteCourseAoBytes(file, &model.VertexNum, sizeof(model.VertexNum))
			&& WriteCourseAoBytes(file, model.VertexArray, sizeof(VERTEX_3D) * size_t(model.VertexNum))
			&& WriteCourseAoBytes(file, &model.IndexNum, sizeof(model.IndexNum))
			&& WriteCourseAoBytes(file, model.IndexArray, sizeof(unsigned) * size_t(model.IndexNum))
			&& WriteCourseAoBytes(file, &model.SubsetNum, sizeof(model.SubsetNum))
			&& WriteCourseAoBytes(file, model.SubsetArray, sizeof(MODEL_SUBSET) * size_t(model.SubsetNum))
			&& WriteCourseAoBytes(file, &stamp, sizeof(stamp));
		if (ok)
			ok = FlushFileBuffers(file) != 0;
		CloseHandle(file);

		if (ok)
			ok = MoveFileExA(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
		if (!ok)
			DeleteFileA(temporary.c_str());
		return ok;
	}

	int ToCollisionCell(float value, float minimum, float maximum, int count)
	{
		const int cell = (int)((value - minimum) / (maximum - minimum) * count);
		return max(0, min(count - 1, cell));
	}

	float MaxAbsComponent(const Vector3& value)
	{
		return max(fabsf(value.X), max(fabsf(value.Y), fabsf(value.Z)));
	}

	float CoefficientMagnitude(const Vector4& row)
	{
		return fabsf(row.X) + fabsf(row.Y) + fabsf(row.Z);
	}

	float TransformDirection(const Vector4& row, const Vector3& direction)
	{
		return row.X * direction.X + row.Y * direction.Y + row.Z * direction.Z;
	}

	float TransformPosition(const Vector4& row, const Vector3& position)
	{
		return TransformDirection(row, position) + row.W;
	}

	bool IsFiniteRow(const Vector4& row)
	{
		return std::isfinite(row.X) && std::isfinite(row.Y) && std::isfinite(row.Z) && std::isfinite(row.W);
	}

	void BuildBaldwinWeberTransform(COLLISION_FACE& face)
	{
		const Vector3 edge1 = face.Position[1] - face.Position[0];
		const Vector3 edge2 = face.Position[2] - face.Position[0];
		const Vector3 normal = Vector3::Cross(edge1, edge2);
		const float determinant = Vector3::Dot(normal, face.Normal);
		if (!(determinant > 0.0f) || !std::isfinite(determinant))
			return;

		// Invert the basis formed by the two edges and the face normal.
		const float inverse = 1.0f / determinant;
		const Vector3 u = Vector3::Cross(edge2, face.Normal) * inverse;
		const Vector3 v = Vector3::Cross(face.Normal, edge1) * inverse;
		const Vector3& w = face.Normal;
		const Vector3& origin = face.Position[0];
		const Vector4 rowU(u.X, u.Y, u.Z, -Vector3::Dot(u, origin));
		const Vector4 rowV(v.X, v.Y, v.Z, -Vector3::Dot(v, origin));
		const Vector4 rowW(w.X, w.Y, w.Z, -Vector3::Dot(w, origin));
		if (!IsFiniteRow(rowU) || !IsFiniteRow(rowV) || !IsFiniteRow(rowW))
			return;

		const float gradient = max(CoefficientMagnitude(rowU), CoefficientMagnitude(rowV));
		const float vertexScale = max(MaxAbsComponent(face.Position[0]),
			max(MaxAbsComponent(face.Position[1]), MaxAbsComponent(face.Position[2])));
		// Allow for rounding in the affine transforms near triangle edges.
		const float tolerance = 8.0f * FLT_EPSILON * max(1.0f, gradient)
			* max(1.0f, CoefficientMagnitude(rowW)) * (vertexScale + 8.0f);
		if (!(tolerance > 0.0f) || tolerance >= 0.05f || !std::isfinite(tolerance))
			return;

		face.m_BaldwinWeber.m_U = rowU;
		face.m_BaldwinWeber.m_V = rowV;
		face.m_BaldwinWeber.m_WOffset = rowW.W;
		face.m_BaldwinWeber.m_Tolerance = tolerance;
		face.m_BaldwinWeber.m_MaxPointScale = vertexScale + 8.0f;
	}

	// CPU counterpart of Noise.hlsl perlinNoise2 for the Tsukuba rubber lane.
	float RoadNoise(float x, float z)
	{
		const float ix = floorf(x), iz = floorf(z);
		const float u = x - ix, v = z - iz;
		auto gradient = [&](float dx, float dz)
		{
			auto random = [](float phase)
			{
				const float r = sinf(phase) * 43758.5453123f;
				return 2.0f * (r - floorf(r)) - 1.0f;
			};
			const float a = ix + dx, b = iz + dz;
			return random(a * 127.1f + b * 311.7f) * (u - dx)
				+ random(a * 269.5f + b * 183.3f) * (v - dz);
		};
		const float sx = u * u * (3 - 2 * u), sz = v * v * (3 - 2 * v);
		const float top = gradient(0, 0) * (1 - sx) + gradient(1, 0) * sx;
		const float bottom = gradient(0, 1) * (1 - sx) + gradient(1, 1) * sx;
		return top * (1 - sz) + bottom * sz;
	}

	// Forest's road is a closed strip with two boundary loops.
	void BuildRoadLine(const std::vector<std::array<Vector3, 3>>& triangles, std::vector<RACING_LINE_POINT>& line)
	{
		using Key = std::pair<long long, long long>;
		using Edge = std::pair<Key, Key>;
		auto key = [](Vector3 point) -> Key
		{
			return { std::llround(static_cast<double>(point.X) * 100.0),
				std::llround(static_cast<double>(point.Z) * 100.0) };
		};
		std::map<Key, Vector3> vertices;
		std::map<Edge, int> edges;
		for (const auto& triangle : triangles)
		{
			for (size_t i = 0; i < 3; ++i)
			{
				const Vector3 a = triangle[i], b = triangle[(i + 1) % 3];
				const Key first = key(a), second = key(b);
				if (first == second) continue;
				vertices[first] = a;
				vertices[second] = b;
				++edges[first < second ? Edge{ first, second } : Edge{ second, first }];
			}
		}

		std::map<Key, std::vector<Key>> boundary;
		for (const auto& entry : edges)
		{
			if (entry.second != 1) continue;
			boundary[entry.first.first].push_back(entry.first.second);
			boundary[entry.first.second].push_back(entry.first.first);
		}
		for (const auto& entry : boundary)
			if (entry.second.size() != 2) return;

		std::set<Key> visited;
		std::vector<std::vector<Vector3>> loops;
		for (const auto& entry : boundary)
		{
			const Key start = entry.first;
			if (visited.count(start)) continue;
			Key current = start, previous{};
			bool hasPrevious = false;
			std::vector<Vector3> loop;
			do
			{
				if (!visited.insert(current).second) return;
				loop.push_back(vertices.at(current));
				const auto& neighbors = boundary.at(current);
				const Key next = hasPrevious && neighbors[0] == previous ? neighbors[1] : neighbors[0];
				previous = current;
				current = next;
				hasPrevious = true;
			} while (current != start);
			loops.push_back(std::move(loop));
		}
		if (loops.size() != 2 || loops[0].size() < 32 || loops[0].size() != loops[1].size()) return;

		const int count = static_cast<int>(loops[0].size());
		int bestShift = 0, bestDirection = 1;
		double bestDistance = DBL_MAX;
		auto index = [count](int shift, int direction, int i)
		{
			return (shift + direction * i + count * 2) % count;
		};
		// Match stations across the strip, including reversed loop order.
		for (int direction : { -1, 1 })
		for (int shift = 0; shift < count; ++shift)
		{
			double distance = 0;
			for (int i = 0; i < count; ++i)
			{
				const Vector3 delta = loops[0][i] - loops[1][index(shift, direction, i)];
				distance += delta.X * delta.X + delta.Z * delta.Z;
			}
			if (distance < bestDistance)
			{
				bestDistance = distance;
				bestShift = shift;
				bestDirection = direction;
			}
		}

		std::vector<Vector3> first(count), second(count), centers(count);
		int start = 0;
		float nearest = FLT_MAX;
		for (int i = 0; i < count; ++i)
		{
			first[i] = loops[0][i];
			second[i] = loops[1][index(bestShift, bestDirection, i)];
			const Vector3 across = second[i] - first[i];
			const float width = sqrtf(across.X * across.X + across.Z * across.Z);
			if (width < 2.0f || width > 40.0f) return;
			centers[i] = (first[i] + second[i]) * 0.5f;
			const float distance = centers[i].X * centers[i].X + centers[i].Z * centers[i].Z;
			if (distance < nearest) { nearest = distance; start = i; }
		}
		const Vector3 tangent = centers[(start + 1) % count] - centers[(start + count - 1) % count];
		const int direction = tangent.X <= 0 ? 1 : -1;
		const Vector3 right{ direction * tangent.Z, 0, -direction * tangent.X };
		const bool firstIsPositive = Vector3::Dot(first[start] - second[start], right) > 0;
		std::vector<float> distance(count + 1, 0.0f);
		for (int i = 0; i < count; ++i)
		{
			const Vector3 delta = centers[index(start, direction, i + 1)] - centers[index(start, direction, i)];
			distance[i + 1] = distance[i] + sqrtf(delta.X * delta.X + delta.Z * delta.Z);
		}
		if (distance.back() < 32.0f) return;
		// Sample at a uniform distance for the steering and speed planners.
		const int samples = static_cast<int>(ceilf(distance.back() / 0.8f));
		const float spacing = distance.back() / samples;
		std::vector<RACING_LINE_POINT> result;
		result.reserve(samples);
		int segment = 0;
		for (int i = 0; i < samples; ++i)
		{
			const float position = i * spacing;
			while (segment + 1 < count && distance[segment + 1] <= position) ++segment;
			const float t = (position - distance[segment]) / fmaxf(0.001f, distance[segment + 1] - distance[segment]);
			const int a = index(start, direction, segment), b = index(start, direction, segment + 1);
			const Vector3 edgeA = first[a] + (first[b] - first[a]) * t;
			const Vector3 edgeB = second[a] + (second[b] - second[a]) * t;
			const Vector3 center = (edgeA + edgeB) * 0.5f;
			result.push_back({ center, center, 0, 0, firstIsPositive ? edgeA : edgeB,
				firstIsPositive ? edgeB : edgeA });
		}
		AutoPlay::Plan(result);
		// Forest has narrow guardrails beside the road.
		for (auto& point : result) point.Speed *= 0.8f;
		line = std::move(result);
	}
}



Model::~Model()
{
	if(m_CollisionFace)
		delete[] m_CollisionFace;
}



std::shared_ptr<Model> Model::LoadShared(const char* fileName, int priority, bool ao)
{
	// Car parts are identical across vehicles. Keep one GPU model per file.
	static std::mutex mutex;
	static std::unordered_map<std::string, std::weak_ptr<Model>> cache;
	std::lock_guard<std::mutex> lock(mutex);
	const std::string key = std::string(fileName) + (ao ? "|ao" : "|plain");
	if (auto existing = cache[key].lock())
		return existing;
	auto model = std::make_shared<Model>();
	model->m_FileName = fileName;
	model->m_AO = ao;
	cache[key] = model;
	if (priority == THREAD_PRIORITY_ABOVE_NORMAL)
		model->LoadThread();
	else
		std::thread([model] { model->LoadThread(); }).detach();
	return model;
}

void Model::Load(const char* FileName, int Priority, bool Collision, bool AO)
{
	StartLoad(FileName, Priority, Collision, AO, false);
}

void Model::LoadCourse(const char* fileName, int priority)
{
	StartLoad(fileName, priority, true, false, true);
}

void Model::StartLoad(const char* FileName, int Priority, bool Collision, bool AO, bool courseAO)
{
	m_FileName = FileName;
	m_Collision = Collision;
	m_AO = AO;
	m_CourseAORequested = courseAO;
	m_CourseAOEncoded = false;


	if (Priority == THREAD_PRIORITY_ABOVE_NORMAL)
	{
		LoadThread();
	}
	else
	{
		std::thread thLoad(&Model::LoadThread, this);
		//SetThreadPriority(thLoad.native_handle(), Priority);
		thLoad.detach();
	}
}



std::string Model::GetMaterialPath(const std::string& source)
{
	std::ifstream file(source);
	std::string line;
	while (std::getline(file, line))
	{
		std::istringstream tokens(line);
		std::string command, name;
		if (!(tokens >> command) || command != "mtllib" || !(tokens >> name))
			continue;

		const size_t separator = source.find_last_of("\\/");
		const std::string directory = separator == std::string::npos ? "." : source.substr(0, separator);
		const std::string path = directory + "\\" + name;
		if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
			return path;

		const size_t dot = source.find_last_of('.');
		return source.substr(0, dot) + "_0.mtl";
	}
	return {};
}

bool Model::IsObjBinCurrent(const std::string& source, const std::string& binary)
{
	WIN32_FILE_ATTRIBUTE_DATA binaryInfo{}, sourceInfo{}, materialInfo{};
	auto getFileInfo = [](const std::string& path, WIN32_FILE_ATTRIBUTE_DATA& info)
	{
		return GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &info)
			&& !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
	};
	if (!getFileInfo(binary, binaryInfo))
		return false;

	// Binary-only distributions may omit the source OBJ.
	if (!getFileInfo(source, sourceInfo))
		return true;
	if (CompareFileTime(&binaryInfo.ftLastWriteTime, &sourceInfo.ftLastWriteTime) < 0)
		return false;

	const std::string material = GetMaterialPath(source);
	return material.empty() || !getFileInfo(material, materialInfo)
		|| CompareFileTime(&binaryInfo.ftLastWriteTime, &materialInfo.ftLastWriteTime) >= 0;
}

bool Model::LoadCourseData(MODEL& model, const std::string& originalBinary)
{
	const bool expanded = IsExpandedObj(m_FileName);
	const std::string cache = originalBinary.substr(0, originalBinary.size() - 7) + "_ao.objbin";
	const std::string material = expanded ? GetMaterialPath(m_FileName) : std::string{};
	if (IsCourseAoCacheCurrent(cache, m_FileName, originalBinary, material, expanded))
	{
		LoadObjBin(cache.c_str(), &model);
		m_CourseAOEncoded = true;
		return true;
	}

	if (expanded)
	{
		m_Size = 0.0f;
		LoadObj(m_FileName.c_str(), &model);
	}
	else if (GetFileAttributesA(originalBinary.c_str()) != INVALID_FILE_ATTRIBUTES)
	{
		LoadObjBin(originalBinary.c_str(), &model);
	}
	else
	{
		OutputDebugStringA(("Course source missing: " + m_FileName + "\n").c_str());
		return false;
	}

	if (!model.VertexArray || !model.IndexArray || !model.SubsetArray || !model.IndexNum)
	{
		delete[] model.VertexArray;
		delete[] model.IndexArray;
		delete[] model.SubsetArray;
		model = {};
		OutputDebugStringA(("Invalid course: " + m_FileName + "\n").c_str());
		return false;
	}

	try
	{
		const ULONGLONG start = GetTickCount64();
		OutputDebugStringA(("[Course AO] Baking " + m_FileName + "\n").c_str());
		m_CourseAOEncoded = BakeVertexAmbientOcclusion(model, m_Size, AmbientOcclusionTarget::Course);
		if (m_CourseAOEncoded)
		{
			OutputDebugStringA(("[Course AO] Baked in " + std::to_string(GetTickCount64() - start) + " ms\n").c_str());
			if (!SaveCourseAoCache(cache, m_Size, model, expanded))
				OutputDebugStringA(("[Course AO] Could not save " + cache + "\n").c_str());
		}
		else
		{
			OutputDebugStringA(("[Course AO] Bake failed: " + m_FileName + "\n").c_str());
		}
	}
	catch (const std::exception& error)
	{
		OutputDebugStringA(("[Course AO] Bake failed: " + std::string(error.what()) + "\n").c_str());
	}

	// The original geometry remains usable if baking or caching fails.
	return true;
}

void Model::LoadThread()
{


	std::string dir(m_FileName);
	dir = dir.substr(0, dir.find_last_of("\\"));
	dir += "\\";


	std::string path(m_FileName);
	path = path.substr(0, path.find_last_of("."));
	path += ".objbin";

	



	MODEL model{};

	{
		std::unique_lock<std::mutex> lock(*GameManager::GetInstance()->GetFileMutex());


		const bool binaryFile = m_FileName.size() >= 7
			&& m_FileName.compare(m_FileName.size() - 7, 7, ".objbin") == 0;
		const bool findBin = binaryFile
			? GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES
			: IsObjBinCurrent(m_FileName, path);

		if (m_CourseAORequested)
		{
			if (!LoadCourseData(model, path))
				return;
		}
		else if (findBin)
		//if (false)
		{
			LoadObjBin(path.c_str(), &model);
		}
		else
		{
			if (GetFileAttributesA(m_FileName.c_str()) == INVALID_FILE_ATTRIBUTES || binaryFile)
			{
				OutputDebugStringA(("Model file missing: " + m_FileName + "\n").c_str());
				return;
			}
			LoadObj(m_FileName.c_str(), &model);
			if (!model.VertexArray || !model.IndexArray || !model.SubsetArray || !model.IndexNum)
			{
				delete[] model.VertexArray;
				delete[] model.IndexArray;
				delete[] model.SubsetArray;
				OutputDebugStringA(("Invalid model: " + m_FileName + "\n").c_str());
				return;
			}
			SaveObjBin(path.c_str(), &model);
		}

	}




	//Data construction for collision detection
	if (m_Collision)
	{
		m_RacingLine.clear();
		m_RoadTriangles.clear();
		m_BBMinX = 0.0f;
		m_BBMaxX = 0.0f;
		m_BBMinZ = 0.0f;
		m_BBMaxZ = 0.0f;
		std::size_t collisionFaceCount = 0;

		for (unsigned int s = 0; s < model.SubsetNum; s++)
		{
			if (model.SubsetArray[s].Name[0] == '#')
			{
				collisionFaceCount += model.SubsetArray[s].IndexNum / 3;
				for (unsigned int i = model.SubsetArray[s].StartIndex; i < model.SubsetArray[s].StartIndex + model.SubsetArray[s].IndexNum; i++)
				{
					Vector3 position = model.VertexArray[model.IndexArray[i]].Position;
					position *= m_Size;

					m_BBMinX = min(m_BBMinX, position.X);
					m_BBMaxX = max(m_BBMaxX, position.X);
					m_BBMinZ = min(m_BBMinZ, position.Z);
					m_BBMaxZ = max(m_BBMaxZ, position.Z);
				}
			}
		}


		m_BBMinX -= 10.0f;
		m_BBMaxX += 10.0f;

		m_BBMinZ -= 10.0f;
		m_BBMaxZ += 10.0f;

		m_CollisionDevideX = (int)((m_BBMaxX - m_BBMinX) / COLLISION_CELL_SIZE);
		m_CollisionDevideZ = (int)((m_BBMaxZ - m_BBMinZ) / COLLISION_CELL_SIZE);


		m_CollisionFaceList.clear();
		m_CollisionFaceList.reserve(collisionFaceCount);
		m_CollisionFace = new std::vector<unsigned int>[m_CollisionDevideX * m_CollisionDevideZ];


		for (unsigned int s = 0; s < model.SubsetNum; s++)
		{
			if (model.SubsetArray[s].Name[0] == '#')
			{
				const RoadSurface surface = ClassifyRoadSurface(model.SubsetArray[s].Name, model.SubsetArray[s].Material.Name);
				for (unsigned int i = model.SubsetArray[s].StartIndex; i < model.SubsetArray[s].StartIndex + model.SubsetArray[s].IndexNum; i += 3)
					//for (unsigned int i = 0; i < model.IndexNum; i += 3)
				{
					COLLISION_FACE collisionFace{};
					collisionFace.Surface = surface;

					collisionFace.Position[0] = model.VertexArray[model.IndexArray[i + 0]].Position;
					collisionFace.Position[0] *= m_Size;

					collisionFace.Position[1] = model.VertexArray[model.IndexArray[i + 1]].Position;
					collisionFace.Position[1] *= m_Size;

					collisionFace.Position[2] = model.VertexArray[model.IndexArray[i + 2]].Position;
					collisionFace.Position[2] *= m_Size;

					Vector3 v01, v12, c;
					v01 = collisionFace.Position[1] - collisionFace.Position[0];
					v12 = collisionFace.Position[2] - collisionFace.Position[1];
					c = Vector3::Cross(v01, v12);

					//c = Vector3(0.0f, 1.0f, 0.0f);

					float l = c.Length();
					if (l > 0.0f)
					{
						c /= l;
						collisionFace.Normal = c;
						BuildBaldwinWeberTransform(collisionFace);

						const float minX = min(collisionFace.Position[0].X, min(collisionFace.Position[1].X, collisionFace.Position[2].X));
						const float maxX = max(collisionFace.Position[0].X, max(collisionFace.Position[1].X, collisionFace.Position[2].X));
						const float minZ = min(collisionFace.Position[0].Z, min(collisionFace.Position[1].Z, collisionFace.Position[2].Z));
						const float maxZ = max(collisionFace.Position[0].Z, max(collisionFace.Position[1].Z, collisionFace.Position[2].Z));
						auto toCell = [](float value, float minimum, float maximum, int count)
						{
							int cell = (int)((value - minimum) / (maximum - minimum) * count);
							return max(0, min(count - 1, cell));
						};
						collisionFace.CellMinX = toCell(minX, m_BBMinX, m_BBMaxX, m_CollisionDevideX);
						collisionFace.CellMinZ = toCell(minZ, m_BBMinZ, m_BBMaxZ, m_CollisionDevideZ);
						collisionFace.CellMaxX = toCell(maxX, m_BBMinX, m_BBMaxX, m_CollisionDevideX);
						collisionFace.CellMaxZ = toCell(maxZ, m_BBMinZ, m_BBMaxZ, m_CollisionDevideZ);

						const unsigned int faceIndex = (unsigned int)m_CollisionFaceList.size();
						m_CollisionFaceList.push_back(collisionFace);
						for (int x = collisionFace.CellMinX; x <= collisionFace.CellMaxX; ++x)
							for (int z = collisionFace.CellMinZ; z <= collisionFace.CellMaxZ; ++z)
								m_CollisionFace[z + x * m_CollisionDevideZ].push_back(faceIndex);
					}
				}
			}
			else if (model.SubsetArray[s].Name[0] == '@')
			{
				Vector3 position = Vector3(0.0f, 0.0f, 0.0f);

				for (unsigned int i = model.SubsetArray[s].StartIndex; i < model.SubsetArray[s].StartIndex + model.SubsetArray[s].IndexNum; i++)
				{
					position += model.VertexArray[model.IndexArray[i]].Position;
				}

				position /= (float)model.SubsetArray[s].IndexNum;
				position *= m_Size;

				m_PositionList.push_back(position);
			}

		}

		// Recover the rubber lane from the same packed UVs the shader reads.
		if (m_FileName.find("Tsukuba.obj") != std::string::npos)
		{
			constexpr int linePointCount = 2045;
			std::vector<std::map<short, Vector3>> sections(linePointCount);
			for (unsigned int subset = 0; subset < model.SubsetNum; ++subset)
			{
				const auto& road = model.SubsetArray[subset];
				if (strncmp(road.Name, "#Road_", 6) != 0)
					continue;
				for (unsigned int i = road.StartIndex; i < road.StartIndex + road.IndexNum; ++i)
				{
					const auto& vertex = model.VertexArray[model.IndexArray[i]];
					const Vector2 uv = vertex.TexCoord;
					const int station = (int)roundf(uv.X * linePointCount / 164.0f);
					if (station < 0 || station >= linePointCount)
						continue;
					const Vector3 position = vertex.Position;
					sections[station].emplace(vertex.TexCoord.Y, position * m_Size);
				}
			}

			m_RacingLine.clear();
			m_RacingLine.reserve(linePointCount);
			for (const auto& section : sections)
			{
				// Missing samples would shift all subsequent guide colours.
				if (section.size() < 2)
				{
					m_RacingLine.clear();
					break;
				}
				auto atV = [&](float v)
				{
					const float packed = v * 50.0f;
					auto hi = section.lower_bound((short)ceilf(packed));
					if (hi == section.end())
						return section.rbegin()->second;
					if (hi == section.begin())
						return hi->second;
					auto lo = std::prev(hi);
					const float t = (packed - lo->first) / (hi->first - lo->first);
					return lo->second + (hi->second - lo->second) * t;
				};

				// Solve V - 0.5 + wander(position) = 0, as in TsukubaPS.
				Vector3 p = atV(0.5f);
				for (int iteration = 0; iteration < 4; ++iteration)
				{
					const float wander = 0.011f * RoadNoise(p.X * 0.097f, p.Z * 0.097f)
						+ 0.017f * RoadNoise(p.X * 0.027f, p.Z * 0.027f);
					p = atV(0.5f - wander);
				}
				m_RacingLine.push_back({ p, p, 0, 0, section.begin()->second, section.rbegin()->second });
			}
			AutoPlay::Plan(m_RacingLine);
		}

		// Keep the road surface for maps of courses without a racing line.
		if (m_RacingLine.empty())
		{
			for (unsigned int subset = 0; subset < model.SubsetNum; ++subset)
			{
				const auto& road = model.SubsetArray[subset];
				if (!RoadSurfaceNameEquals(road.Material.Name, "Road")
					&& !RoadSurfaceNameStartsWith(road.Name, "#Road_")
					&& !RoadSurfaceNameStartsWith(road.Name, "#Road."))
					continue;

				for (unsigned int i = road.StartIndex; i + 2 < road.StartIndex + road.IndexNum; i += 3)
				{
					std::array<Vector3, 3> triangle{};
					for (int corner = 0; corner < 3; ++corner)
					{
						triangle[corner] = model.VertexArray[model.IndexArray[i + corner]].Position;
						triangle[corner] *= m_Size;
					}
					m_RoadTriangles.push_back(triangle);
				}
			}
			if (m_FileName.find("Forest.obj") != std::string::npos)
				BuildRoadLine(m_RoadTriangles, m_RacingLine);
		}
	}

	if (m_AO && model.VertexNum)
	{
		short minX = model.VertexArray[0].Position.X;
		short maxX = minX;
		for (unsigned i = 1; i < model.VertexNum; ++i)
		{
			minX = min(minX, model.VertexArray[i].Position.X);
			maxX = max(maxX, model.VertexArray[i].Position.X);
		}
		m_CarAoXRange = { minX / 32767.0f, maxX / 32767.0f };
	}

	{
		ComPtr<ID3D12Device> device = RenderManager::GetInstance()->GetDevice();

		HRESULT hr;
		D3D12_HEAP_PROPERTIES heapProperties{};
		D3D12_RESOURCE_DESC   resourceDesc{};

		heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
		heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
		heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
		heapProperties.CreationNodeMask = 0;
		heapProperties.VisibleNodeMask = 0;

		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.Format = DXGI_FORMAT_UNKNOWN;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.SampleDesc.Quality = 0;





		m_VertexNum = model.VertexNum;
		resourceDesc.Width = sizeof(VERTEX_3D) * m_VertexNum;
		hr = device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_VertexBuffer));
		assert(SUCCEEDED(hr));

		VERTEX_3D* vertex;
		hr = m_VertexBuffer->Map(0, nullptr, (void**)&vertex);
		assert(SUCCEEDED(hr));

		memcpy(vertex, model.VertexArray, sizeof(VERTEX_3D) * m_VertexNum);

		m_VertexBuffer->Unmap(0, nullptr);





        // Only reorder render indices, after collision faces and cameras have been copied.
        m_SubsetArray.resize(model.SubsetNum);
        const bool track = m_FileName.find("Tsukuba.obj") != std::string::npos;
        for (unsigned i = 0; i < model.SubsetNum; ++i)
        {
            const auto& src = model.SubsetArray[i];
            auto& subset = m_SubsetArray[i];
            subset.ranges.clear();
            subset.isGrass = strcmp(src.Name, "Verge_Tuft") == 0;
            if (src.Name[0] == '@' || (!track && !subset.isGrass)) continue;

            const unsigned end = src.StartIndex + src.IndexNum;
            auto addRange = [&](unsigned first, unsigned count) {
                Vector3 lo = model.VertexArray[model.IndexArray[first]].Position;
                Vector3 hi = lo;
                for (unsigned j = first + 1; j < first + count; ++j)
                {
                    const Vector3 p = model.VertexArray[model.IndexArray[j]].Position;
                    lo.X=min(lo.X,p.X); lo.Y=min(lo.Y,p.Y); lo.Z=min(lo.Z,p.Z);
                    hi.X=max(hi.X,p.X); hi.Y=max(hi.Y,p.Y); hi.Z=max(hi.Z,p.Z);
                }
                subset.ranges.push_back({first, count, lo, hi});
            };
            if (subset.isGrass)
            {
                constexpr unsigned batch = 256 * 12;
                for (unsigned j = src.StartIndex; j < end; j += batch)
                    addRange(j, min(batch, end-j));
                continue;
            }

            // Bin by centroid in metres. Bound the full triangles in packed space.
            constexpr float cellSize = 32.0f;
            std::map<std::pair<int,int>, std::vector<unsigned>> cells;
            assert(src.IndexNum % 3 == 0);
            for (unsigned j = src.StartIndex; j < end; j += 3)
            {
                const auto* tri = model.IndexArray + j;
                const Vector3 a = model.VertexArray[tri[0]].Position;
                const Vector3 b = model.VertexArray[tri[1]].Position;
                const Vector3 c = model.VertexArray[tri[2]].Position;
                const float scale = m_Size / (3 * cellSize);
                int x = int(std::floor((a.X+b.X+c.X)*scale));
                int z = int(std::floor((a.Z+b.Z+c.Z)*scale));
                auto& cell = cells[{x,z}];
                cell.insert(cell.end(), tri, tri+3);
            }
            unsigned first = src.StartIndex;
            for (const auto& cell : cells)
            {
                const unsigned count = static_cast<unsigned>(cell.second.size());
                memcpy(model.IndexArray + first, cell.second.data(), count * sizeof(unsigned));
                addRange(first, count);
                first += count;
            }
            assert(first == end);
        }

		m_IndexNum = model.IndexNum;
		resourceDesc.Width = sizeof(unsigned int) * m_IndexNum;
		hr = device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_IndexBuffer));
		assert(SUCCEEDED(hr));

		unsigned int* index;
		hr = m_IndexBuffer->Map(0, nullptr, (void**)&index);
		assert(SUCCEEDED(hr));

		memcpy(index, model.IndexArray, sizeof(unsigned int) * m_IndexNum);

		m_IndexBuffer->Unmap(0, nullptr);
	}







	{
		std::unique_lock<std::mutex> lock(*RenderManager::GetInstance()->GetResourceCommandMutex());
		//RenderManager::GetInstance()->WaitGPU();

		//GameManager::GetInstance()->WaitDraw();
		//RenderManager::GetInstance()->ResourceCommandBegin();


		{


			for (unsigned int i = 0; i < model.SubsetNum; i++)
			{
				strcpy(m_SubsetArray[i].Name, model.SubsetArray[i].Name);
				m_SubsetArray[i].StartIndex = model.SubsetArray[i].StartIndex;
				m_SubsetArray[i].IndexNum = model.SubsetArray[i].IndexNum;
				m_SubsetArray[i].Material.Material = model.SubsetArray[i].Material.Material;

				strcpy(m_SubsetArray[i].Material.Name, model.SubsetArray[i].Material.Name);

				m_SubsetArray[i].Material.TextureBaseColor = RenderManager::GetInstance()->LoadTexture((dir + model.SubsetArray[i].Material.TextureNameBaseColor).c_str());
				m_SubsetArray[i].Material.TextureSubColor = RenderManager::GetInstance()->LoadTexture((dir + model.SubsetArray[i].Material.TextureNameSubColor).c_str());
				//m_SubsetArray[i].Material.TextureARM = RenderManager::GetInstance()->LoadTexture((dir + model.SubsetArray[i].Material.TextureNameARM).c_str());
				//m_SubsetArray[i].Material.TextureNormal = RenderManager::GetInstance()->LoadTexture((dir + model.SubsetArray[i].Material.TextureNameNormal).c_str());


				if (strncmp(m_SubsetArray[i].Material.Name, "Tree", 4) == 0)
					m_SubsetArray[i].Material.Material.NormalWeight = 1.0f;
				else if (strncmp(m_SubsetArray[i].Material.Name, "Bush", 4) == 0)
					m_SubsetArray[i].Material.Material.NormalWeight = 1.0f;
				else if (strcmp(model.SubsetArray[i].Material.TextureNameSubColor, "TC_Detail.dds") == 0)
					m_SubsetArray[i].Material.Material.NormalWeight =
						strcmp(m_SubsetArray[i].Material.Name, "Asphalt") == 0 ? -2.0f : -1.0f;
				else if (strcmp(m_SubsetArray[i].Material.Name, "Tuft") == 0)
					m_SubsetArray[i].Material.Material.NormalWeight = 2.0f;
				else
					m_SubsetArray[i].Material.Material.NormalWeight = 0.0f;




				{
					m_SubsetArray[i].ConstantBuffer = RenderManager::GetInstance()->CreateConstantBuffer(256);

					SUBSET_CONSTANT* constant;
					HRESULT hr = m_SubsetArray[i].ConstantBuffer->Resource->Map(0, nullptr, (void**)&constant);
					assert(SUCCEEDED(hr));

					constant->Material = m_SubsetArray[i].Material.Material;

					m_SubsetArray[i].ConstantBuffer->Resource->Unmap(0, nullptr);
				}

			}
		}

		//RenderManager::GetInstance()->ResourceCommandEnd();
		//GameManager::GetInstance()->StartDraw();

	}






	assert(model.VertexArray);
	assert(model.IndexArray);
	assert(model.SubsetArray);

	delete[] model.VertexArray;
	delete[] model.IndexArray;
	delete[] model.SubsetArray;


	m_Loaded = true;
}





// The field passes its transposed WVP. Bounds stay in packed model space.
bool DrawRange::Visible(const Matrix44& clip, const Vector3* cameraPosition, float modelScale) const
{
    if (cameraPosition)
    {
        const float x = max(lower.X * modelScale, min(upper.X * modelScale, cameraPosition->X));
        const float y = max(lower.Y * modelScale, min(upper.Y * modelScale, cameraPosition->Y));
        const float z = max(lower.Z * modelScale, min(upper.Z * modelScale, cameraPosition->Z));
        const float dx = x - cameraPosition->X;
        const float dy = y - cameraPosition->Y;
        const float dz = z - cameraPosition->Z;
        if (dx*dx + dy*dy + dz*dz > 100.0f * 100.0f) return false;
    }
    const auto& m = clip.M;
    for (int plane = 0; plane < 6; ++plane)
    {
        // D3D clip volume: -w <= x,y <= w, 0 <= z <= w.
        const int axis = plane / 2;
        const float sign = (plane & 1) ? -1.f : 1.f;
        const float w = plane == 4 ? 0.f : 1.f;
        float x = w*m[3][0]+sign*m[axis][0];
        float y = w*m[3][1]+sign*m[axis][1];
        float z = w*m[3][2]+sign*m[axis][2];
        float d = w*m[3][3]+sign*m[axis][3];
        if (d + x*(x>0 ? upper.X : lower.X) + y*(y>0 ? upper.Y : lower.Y)
              + z*(z>0 ? upper.Z : lower.Z) < -.001f) return false;
    }
    return true;
}

ID3D12Resource* Model::GetReversedIndexBuffer()
{
	if (m_ReversedIndexBuffer)
		return m_ReversedIndexBuffer.Get();

	if (!m_IndexBuffer || !m_IndexNum || m_IndexNum % 3 != 0)
		return nullptr;

	// Mirrored models need the opposite winding for back-face culling.
	ComPtr<ID3D12Resource> reversed;
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_UPLOAD;
	heap.CreationNodeMask = 1;
	heap.VisibleNodeMask = 1;
	const D3D12_RESOURCE_DESC desc = m_IndexBuffer->GetDesc();
	ID3D12Device* device = RenderManager::GetInstance()->GetDevice();
	if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&reversed))))
		return nullptr;

	const SIZE_T bytes = sizeof(unsigned int) * m_IndexNum;
	const D3D12_RANGE readRange{ 0, bytes };
	const D3D12_RANGE noWrite{ 0, 0 };
	unsigned int* source{};
	unsigned int* destination{};
	if (FAILED(m_IndexBuffer->Map(0, &readRange, reinterpret_cast<void**>(&source))))
		return nullptr;
	if (FAILED(reversed->Map(0, &noWrite, reinterpret_cast<void**>(&destination))))
	{
		m_IndexBuffer->Unmap(0, &noWrite);
		return nullptr;
	}

	for (unsigned int i = 0; i < m_IndexNum; i += 3)
	{
		destination[i] = source[i];
		destination[i + 1] = source[i + 2];
		destination[i + 2] = source[i + 1];
	}
	reversed->Unmap(0, nullptr);
	m_IndexBuffer->Unmap(0, &noWrite);
	m_ReversedIndexBuffer = reversed;
	return m_ReversedIndexBuffer.Get();
}

void Model::Draw(bool OverrideTexture, std::unordered_map<std::string, MATERIAL>* OverridMaterial, const Matrix44* clip, const Vector3* grassCameraPosition, float grassModelScale, bool drawGrass, bool reverseWinding)
{
	if (!m_Loaded)
		return;



	ID3D12GraphicsCommandList* CommandList = RenderManager::GetInstance()->GetGraphicsCommandList();


	D3D12_VERTEX_BUFFER_VIEW vertexView{};
	vertexView.BufferLocation = m_VertexBuffer->GetGPUVirtualAddress();
	vertexView.StrideInBytes = sizeof(VERTEX_3D);
	vertexView.SizeInBytes = sizeof(VERTEX_3D) * m_VertexNum;
	CommandList->IASetVertexBuffers(0, 1, &vertexView);



	D3D12_INDEX_BUFFER_VIEW indexView{};
	ID3D12Resource* indexBuffer = reverseWinding ? GetReversedIndexBuffer() : m_IndexBuffer.Get();
	if (!indexBuffer)
		return;
	indexView.BufferLocation = indexBuffer->GetGPUVirtualAddress();
	indexView.SizeInBytes = sizeof(unsigned int) * m_IndexNum;
	indexView.Format = DXGI_FORMAT_R32_UINT;
	CommandList->IASetIndexBuffer(&indexView);



	CommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);



	for( unsigned int i = 0; i < m_SubsetArray.size(); i++ )
	{
		if (!drawGrass && m_SubsetArray[i].isGrass)
			continue;
		if (m_SubsetArray[i].Name[0] != '@')
		if (m_SubsetArray[i].Material.Material.BaseColor.W == 1.0f)
		{

			if (OverridMaterial && (*OverridMaterial).count(m_SubsetArray[i].Material.Name))
			{
				RenderManager::GetInstance()->SetConstant(3, &(*OverridMaterial)[m_SubsetArray[i].Material.Name], sizeof(MATERIAL));
			}
			else
			{
				RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(3, m_SubsetArray[i].ConstantBuffer->ShaderResourceView.Index);
			}



			if (!OverrideTexture)
			{
				RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 2, m_SubsetArray[i].Material.TextureBaseColor->ShaderResourceView.Index);
				RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 4, m_SubsetArray[i].Material.TextureSubColor->ShaderResourceView.Index);
			}


			if (clip && !m_SubsetArray[i].ranges.empty())
            {
                // Merge adjacent visible batches under the same material binding.
                unsigned first = 0, count = 0;
                auto flush = [&]() {
                    if (!count) return;
                    DrawCallTimer::DrawIndexedInstanced(CommandList, count, 1, first, 0, 0);
                    RenderManager::GetInstance()->AddIndexCount(count);
                    count = 0;
                };
                for (const auto& range : m_SubsetArray[i].ranges)
                {
                    if (!range.Visible(*clip, m_SubsetArray[i].isGrass ? grassCameraPosition : nullptr, grassModelScale)) { flush(); continue; }
                    if (!count) first = range.first;
                    count += range.count;
                }
                flush();
                continue;
            }
            DrawCallTimer::DrawIndexedInstanced(CommandList, m_SubsetArray[i].IndexNum, 1, m_SubsetArray[i].StartIndex, 0, 0);
			RenderManager::GetInstance()->AddIndexCount(m_SubsetArray[i].IndexNum);
		}

	}



	for (unsigned int i = 0; i < m_SubsetArray.size(); i++)
	{
		if (!drawGrass && m_SubsetArray[i].isGrass)
			continue;
		if (m_SubsetArray[i].Name[0] != '@')
		if (m_SubsetArray[i].Material.Material.BaseColor.W != 1.0f)
		{

			if (OverridMaterial && (*OverridMaterial).count(m_SubsetArray[i].Material.Name))
			{
				RenderManager::GetInstance()->SetConstant(3, &(*OverridMaterial)[m_SubsetArray[i].Material.Name], sizeof(MATERIAL));
			}
			else
			{
				RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(3, m_SubsetArray[i].ConstantBuffer->ShaderResourceView.Index);
			}




			if (!OverrideTexture)
			{
				RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 2, m_SubsetArray[i].Material.TextureBaseColor->ShaderResourceView.Index);
			}


			DrawCallTimer::DrawIndexedInstanced(CommandList, m_SubsetArray[i].IndexNum, 1, m_SubsetArray[i].StartIndex, 0, 0);
			RenderManager::GetInstance()->AddIndexCount(m_SubsetArray[i].IndexNum);
		}

	}

}




void Model::DrawMirrorSurfaces()
{
	// The DB06 shares this material with other parts. The mirror shader
	// restricts the draw to the glass faces in model space.
	if (!m_Loaded || m_FileName.find("DB06_body_") == std::string::npos)
		return;

	ID3D12GraphicsCommandList* commandList = RenderManager::GetInstance()->GetGraphicsCommandList();
	D3D12_VERTEX_BUFFER_VIEW vertices{};
	vertices.BufferLocation = m_VertexBuffer->GetGPUVirtualAddress();
	vertices.StrideInBytes = sizeof(VERTEX_3D);
	vertices.SizeInBytes = sizeof(VERTEX_3D) * m_VertexNum;
	commandList->IASetVertexBuffers(0, 1, &vertices);

	D3D12_INDEX_BUFFER_VIEW indices{};
	indices.BufferLocation = m_IndexBuffer->GetGPUVirtualAddress();
	indices.SizeInBytes = sizeof(unsigned int) * m_IndexNum;
	indices.Format = DXGI_FORMAT_R32_UINT;
	commandList->IASetIndexBuffer(&indices);
	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	for (const SUBSET& subset : m_SubsetArray)
	{
		if (subset.Name[0] == '@' || strcmp(subset.Material.Name, "02___Default") != 0)
			continue;

		DrawCallTimer::DrawIndexedInstanced(commandList, subset.IndexNum, 1, subset.StartIndex, 0, 0);
		RenderManager::GetInstance()->AddIndexCount(subset.IndexNum);
	}
}

void Model::DrawNonIndex(bool OverrideTexture, std::unordered_map<std::string, MATERIAL>* OverridMaterial)
{
	if (!m_Loaded)
		return;



	ID3D12GraphicsCommandList* CommandList = RenderManager::GetInstance()->GetGraphicsCommandList();


	D3D12_VERTEX_BUFFER_VIEW vertexView{};
	vertexView.BufferLocation = m_VertexBuffer->GetGPUVirtualAddress();
	vertexView.StrideInBytes = sizeof(VERTEX_3D);
	vertexView.SizeInBytes = sizeof(VERTEX_3D) * m_VertexNum;
	CommandList->IASetVertexBuffers(0, 1, &vertexView);



	//D3D12_INDEX_BUFFER_VIEW indexView{};
	//indexView.BufferLocation = m_IndexBuffer->GetGPUVirtualAddress();
	//indexView.SizeInBytes = sizeof(unsigned int) * m_IndexNum;
	//indexView.Format = DXGI_FORMAT_R32_UINT;
	//CommandList->IASetIndexBuffer(&indexView);



	CommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);



	for (unsigned int i = 0; i < m_SubsetArray.size(); i++)
	{
		if (m_SubsetArray[i].Name[0] != '@' && strcmp(m_SubsetArray[i].Name, "#BarrierProxy_Armco") != 0)
			if (m_SubsetArray[i].Material.Material.BaseColor.W == 1.0f)
			{

				if (OverridMaterial && (*OverridMaterial).count(m_SubsetArray[i].Material.Name))
				{
					RenderManager::GetInstance()->SetConstant(3, &(*OverridMaterial)[m_SubsetArray[i].Material.Name], sizeof(MATERIAL));
				}
				else
				{
					RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(3, m_SubsetArray[i].ConstantBuffer->ShaderResourceView.Index);
				}



				if (!OverrideTexture)
				{
					RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 2, m_SubsetArray[i].Material.TextureBaseColor->ShaderResourceView.Index);
					RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 4, m_SubsetArray[i].Material.TextureSubColor->ShaderResourceView.Index);
				}


				//CommandList->DrawIndexedInstanced(m_SubsetArray[i].IndexNum, 1, m_SubsetArray[i].StartIndex, 0, 0);
				DrawCallTimer::DrawInstanced(CommandList, m_SubsetArray[i].IndexNum, 1, 0, 0);
				RenderManager::GetInstance()->AddIndexCount(m_SubsetArray[i].IndexNum);
			}

	}



	for (unsigned int i = 0; i < m_SubsetArray.size(); i++)
	{
		if (m_SubsetArray[i].Name[0] != '@' && strcmp(m_SubsetArray[i].Name, "#BarrierProxy_Armco") != 0)
			if (m_SubsetArray[i].Material.Material.BaseColor.W != 1.0f)
			{

				if (OverridMaterial && (*OverridMaterial).count(m_SubsetArray[i].Material.Name))
				{
					RenderManager::GetInstance()->SetConstant(3, &(*OverridMaterial)[m_SubsetArray[i].Material.Name], sizeof(MATERIAL));
				}
				else
				{
					RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(3, m_SubsetArray[i].ConstantBuffer->ShaderResourceView.Index);
				}




				if (!OverrideTexture)
				{
					RenderManager::GetInstance()->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 2, m_SubsetArray[i].Material.TextureBaseColor->ShaderResourceView.Index);
				}


				//CommandList->DrawIndexedInstanced(m_SubsetArray[i].IndexNum, 1, m_SubsetArray[i].StartIndex, 0, 0);
				DrawCallTimer::DrawInstanced(CommandList, m_SubsetArray[i].IndexNum, 1, 0, 0);
				RenderManager::GetInstance()->AddIndexCount(m_SubsetArray[i].IndexNum);
			}

	}

}




void Model::LoadObjBin(const char* FileName, MODEL* Model)
{
	m_CarAoBakeVersion = 0;
	FILE* file = fopen(FileName, "rb");
	assert(file);


	fread(&m_Size, sizeof(m_Size), 1, file);


	fread(&Model->VertexNum, sizeof(Model->VertexNum), 1, file);

	Model->VertexArray = new VERTEX_3D[Model->VertexNum]{};

	fread(Model->VertexArray, sizeof(VERTEX_3D), Model->VertexNum, file);




	fread(&Model->IndexNum, sizeof(Model->IndexNum), 1, file);

	Model->IndexArray = new unsigned int[Model->IndexNum]{};

	fread(Model->IndexArray, sizeof(unsigned int), Model->IndexNum, file);




	fread(&Model->SubsetNum, sizeof(Model->SubsetNum), 1, file);

	Model->SubsetArray = new MODEL_SUBSET[Model->SubsetNum]{};

	fread(Model->SubsetArray, sizeof(MODEL_SUBSET), Model->SubsetNum, file);

	DWORD stamp[8]{};
	if (m_AO && fread(stamp, sizeof(DWORD), 8, file) == 8 && stamp[0] == 0x31444C51)
	{
		m_CarAoBakeVersion = stamp[1];
		// Older binary-only brake caches contain unscaled AO. Match the new bake on load.
		if ((stamp[1] == 10 || stamp[1] == 11) && stamp[7] == static_cast<DWORD>(AmbientOcclusionTarget::Brake))
		{
			for (unsigned i = 0; i < Model->VertexNum; ++i)
			{
				const unsigned packed = static_cast<unsigned short>(Model->VertexArray[i].Position.W);
				const unsigned ao = (packed & 0x7fffu) + 1u;
				Model->VertexArray[i].Position.W = static_cast<short>((packed & 0x8000u) | (ao / 2u));
			}
		}
	}



	fclose(file);

}



void Model::SaveObjBin(const char* FileName, MODEL* Model)
{
	FILE* file = fopen(FileName, "wb");
	assert(file);


	fwrite(&m_Size, sizeof(m_Size), 1, file);

	fwrite(&Model->VertexNum, sizeof(Model->VertexNum), 1, file);
	fwrite(Model->VertexArray, sizeof(VERTEX_3D), Model->VertexNum, file);


	fwrite(&Model->IndexNum, sizeof(Model->IndexNum), 1, file);
	fwrite(Model->IndexArray, sizeof(unsigned int), Model->IndexNum, file);


	fwrite(&Model->SubsetNum, sizeof(Model->SubsetNum), 1, file);
	fwrite(Model->SubsetArray, sizeof(MODEL_SUBSET), Model->SubsetNum, file);



	fclose(file);

}



void Model::LoadObj( const char *FileName, MODEL *Model )
{

	std::string dir(FileName);
	const size_t separator = dir.find_last_of("\\/");
	dir = separator == std::string::npos ? "." : dir.substr(0, separator);


	Vector3		*positionArray{};
	Vector3		*normalArray{};
	Vector2		*texcoordArray{};
	Vector4		*colorArray{};

	unsigned int	positionNum = 0;
	unsigned int	normalNum = 0;
	unsigned int	texcoordNum = 0;
	unsigned int	colorNum = 0;

	//unsigned int	vertexNum = 0;
	unsigned int	indexNum = 0;
	unsigned int	in = 0;
	unsigned int	subsetNum = 0;

	MODEL_SUBSET_MATERIAL	*materialArray{};
	unsigned int	materialNum{};

	char str[256]{};
	char *s{};
	char c{};


	FILE *file = fopen( FileName, "rt" );
	if (!file)
		return;




	while( true )
	{
		(void)fscanf( file, "%s", str );

		if( feof( file ) != 0 )
			break;

		if( strcmp( str, "v" ) == 0 )
		{
			for (int i = 0; i < 3; i++)
			{
				float pos;
				(void)fscanf(file, "%f", &pos);
				m_Size = max(m_Size, abs(pos));
			}

			positionNum++;
		}
		else if( strcmp( str, "vn" ) == 0 )
		{
			normalNum++;
		}
		else if (strcmp(str, "vc") == 0)
		{
			colorNum++;
		}
		else if( strcmp( str, "vt" ) == 0 )
		{
			texcoordNum++;
		}
		else if( strcmp( str, "usemtl" ) == 0 )
		{
			subsetNum++;
		}
		else if( strcmp( str, "f" ) == 0 )
		{
			in = 0;

			do
			{
				(void)fscanf( file, "%s", str );
				//vertexNum++;
				in++;
				c = fgetc( file );
			}
			while( c != '\n' && c!= '\r' );


			//if( in == 4 )
			//	in = 6;

			indexNum += in;
		}
	}



	if (!positionNum || !indexNum || !subsetNum || !(m_Size > 0.0f))
	{
		fclose(file);
		return;
	}

	positionArray = new Vector3[ positionNum ];
	normalArray = new Vector3[ normalNum ];
	texcoordArray = new Vector2[ texcoordNum ];
	colorArray = new Vector4[ colorNum ];


	//Model->VertexArray = new VERTEX_3D[ positionNum ]{};
	//Model->VertexNum = positionNum;

	// Course vertices with different material weights must remain distinct.
	struct VertexHash
	{
		bool m_IncludeColor{};

		size_t operator()(const VERTEX_3D& v) const noexcept
		{
			size_t h = 0;
			for (short n : {v.Position.X, v.Position.Y, v.Position.Z, v.Normal.X,
				v.Normal.Y, v.TexCoord.X, v.TexCoord.Y})
				h = (h ^ static_cast<unsigned short>(n)) * 16777619u;
			if (m_IncludeColor)
				h = (h ^ static_cast<unsigned short>(v.Position.W)) * 16777619u;
			return h;
		}
	};
	struct VertexEqual
	{
		bool m_IncludeColor{};

		bool operator()(const VERTEX_3D& a, const VERTEX_3D& b) const noexcept
		{
			return a == b && (!m_IncludeColor || a.Position.W == b.Position.W);
		}
	};
	std::unordered_map<VERTEX_3D, unsigned int, VertexHash, VertexEqual> vertexIndices(
		0, VertexHash{ m_CourseAORequested }, VertexEqual{ m_CourseAORequested });
	std::vector<VERTEX_3D> vertexArray;

	Model->IndexArray = new unsigned int[ indexNum ]{};
	Model->IndexNum = indexNum;

	Model->SubsetArray = new MODEL_SUBSET[ subsetNum ]{};
	Model->SubsetNum = subsetNum;





	Vector3* position = positionArray;
	Vector3* normal = normalArray;
	Vector2* texcoord = texcoordArray;
	Vector4* color = colorArray;

	//unsigned int vc = 0;
	unsigned int ic = 0;
	unsigned int sc = 0;

	char objectName[256]{};


	fseek( file, 0, SEEK_SET );

	while( true )
	{
		(void)fscanf( file, "%s", str );

		if( feof( file ) != 0 )
			break;

		if( strcmp( str, "mtllib" ) == 0 )
		{

			(void)fscanf( file, "%s", str );

			std::string path = dir + "\\" + str;
			if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
			{
				const std::string source(FileName);
				const size_t dot = source.find_last_of('.');
				path = source.substr(0, dot) + "_0.mtl";
			}
			LoadMaterial(path.c_str(), &materialArray, &materialNum);
		}
		else if( strcmp( str, "o" ) == 0 )
		{
			(void)fscanf( file, "%s", objectName);
		}
		else if( strcmp( str, "v" ) == 0 )
		{
			(void)fscanf( file, "%f", &position->X );
			(void)fscanf( file, "%f", &position->Y );
			(void)fscanf( file, "%f", &position->Z );
			position->X *= -1.0f;
			position++;
		}
		else if( strcmp( str, "vn" ) == 0 )
		{
			(void)fscanf( file, "%f", &normal->X );
			(void)fscanf( file, "%f", &normal->Y );
			(void)fscanf( file, "%f", &normal->Z );
			normal->X *= -1.0f;
			normal++;
		}
		else if (strcmp(str, "vc") == 0)
		{
			(void)fscanf(file, "%f", &color->X);
			(void)fscanf(file, "%f", &color->Y);
			(void)fscanf(file, "%f", &color->Z);
			(void)fscanf(file, "%f", &color->W);
			color++;
		}

		else if( strcmp( str, "vt" ) == 0 )
		{
			(void)fscanf( file, "%f", &texcoord->X );
			(void)fscanf( file, "%f", &texcoord->Y );
			texcoord->Y = 1.0f - texcoord->Y;
			texcoord++;
		}
		else if( strcmp( str, "usemtl" ) == 0 )
		{
			(void)fscanf( file, "%s", str );

			assert(sc < subsetNum);
			strcpy(Model->SubsetArray[sc].Name, objectName);

			if( sc != 0 )
				Model->SubsetArray[ sc - 1 ].IndexNum = ic - Model->SubsetArray[ sc - 1 ].StartIndex;

			Model->SubsetArray[ sc ].StartIndex = ic;


			for( unsigned int i = 0; i < materialNum; i++ )
			{
				if( strcmp( str, materialArray[i].Name ) == 0 )
				{
					Model->SubsetArray[ sc ].Material = materialArray[i];
					break;
				}
			}

			sc++;
			
		}
		else if( strcmp( str, "f" ) == 0 )
		{
			in = 0;

			do
			{
				VERTEX_3D vertex{};

				(void)fscanf(file, "%s", str);

				s = strtok(str, "/");
				vertex.Position = positionArray[atoi(s) - 1] / m_Size;


				s = strtok(NULL, "/");
				vertex.TexCoord = texcoordArray[atoi(s) - 1];

				s = strtok(NULL, "/");
				vertex.Normal = normalArray[atoi(s) - 1];

				s = strtok(NULL, "/");
				Vector4 color;
				if (s)
					color = colorArray[atoi(s) - 1];
				else
					color = { 1.0f, 1.0f, 1.0f, 1.0f };

				if (m_AO)
					vertex.Position.W = (short)(color.X * 0x7fff);
				else
					vertex.Position.W = (short)(color.X * 0xf) | ((short)(color.Y * 0xf)) << 4 | ((short)(color.Z * 0xf)) << 8 | ((short)(color.W * 0xf)) << 12;


				const auto result = vertexIndices.emplace(vertex, static_cast<unsigned int>(vertexArray.size()));
				if (result.second)
					vertexArray.push_back(vertex);
				Model->IndexArray[ic++] = result.first->second;

				in++;
				c = fgetc( file );
			}
			while( c != '\n' && c != '\r' );


			assert(in == 3);


			//flip face
			std::swap(Model->IndexArray[ic - in], Model->IndexArray[ic - in + 1]);
		}
	}


	if( sc != 0 )
		Model->SubsetArray[ sc - 1 ].IndexNum = ic - Model->SubsetArray[ sc - 1 ].StartIndex;


	fclose(file);




	Model->VertexNum = (unsigned int)vertexArray.size();
	Model->VertexArray = new VERTEX_3D[Model->VertexNum]{};
	unsigned int vc = 0;
	for (auto vertex : vertexArray)
	{
		Model->VertexArray[vc] = vertex;
		vc++;
	}


	assert(positionArray);
	assert(normalArray);
	assert(texcoordArray);
	assert(colorArray);

	delete[] positionArray;
	delete[] normalArray;
	delete[] texcoordArray;
	delete[] colorArray;



	delete[] materialArray;
}




void Model::LoadMaterial( const char *FileName, MODEL_SUBSET_MATERIAL **MaterialArray, unsigned int *MaterialNum )
{


	char str[256]{};

	FILE *file  = fopen( FileName, "rt" );
	if (!file)
	{
		*MaterialArray = nullptr;
		*MaterialNum = 0;
		return;
	}

	MODEL_SUBSET_MATERIAL* materialArray{};
	unsigned int materialNum = 0;

	while( true )
	{
		(void)fscanf( file, "%s", str );

		if( feof( file ) != 0 )
			break;

		if( strcmp( str, "newmtl" ) == 0 )
		{
			materialNum++;
		}
	}


	materialArray = new MODEL_SUBSET_MATERIAL[ materialNum ]{};


	int mc = -1;

	fseek( file, 0, SEEK_SET );

	while( true )
	{
		(void)fscanf( file, "%s", str );

		if( feof( file ) != 0 )
			break;


		if( strcmp( str, "newmtl" ) == 0 )
		{
			mc++;
			(void)fscanf( file, "%s", materialArray[ mc ].Name );
			//strcpy( materialArray[ mc ].TextureName, "" );
			//materialArray[mc].TextureBaseColor.ViewIndex = 0;
			//materialArray[mc].TextureARM.ViewIndex = 0;
			//materialArray[mc].TextureNormal.ViewIndex = 0;

			strcpy(materialArray[mc].TextureNameBaseColor, "");
			strcpy(materialArray[mc].TextureNameSubColor, "");
/*
			strcpy(materialArray[mc].TextureNameARM, "");
			strcpy(materialArray[mc].TextureNameNormal, "");
*/
		}
		else if( strcmp( str, "Ka" ) == 0 )
		{
			float ambient;
			(void)fscanf(file, "%f", &ambient);
			(void)fscanf(file, "%f", &ambient);
			(void)fscanf(file, "%f", &ambient);
		}
		else if( strcmp( str, "Kd" ) == 0 )
		{
			(void)fscanf( file, "%f", &materialArray[ mc ].Material.BaseColor.X );
			(void)fscanf( file, "%f", &materialArray[ mc ].Material.BaseColor.Y );
			(void)fscanf( file, "%f", &materialArray[ mc ].Material.BaseColor.Z );
			materialArray[ mc ].Material.BaseColor.W = 1.0f;
		}
		else if (strcmp(str, "Ke") == 0)
		{
			(void)fscanf(file, "%f", &materialArray[mc].Material.EmissionColor.X);
			(void)fscanf(file, "%f", &materialArray[mc].Material.EmissionColor.Y);
			(void)fscanf(file, "%f", &materialArray[mc].Material.EmissionColor.Z);
			materialArray[mc].Material.EmissionColor.W = 1.0f;
		}
		else if( strcmp( str, "Ks" ) == 0 )
		{
			float specular;
			(void)fscanf( file, "%f", &specular );
			(void)fscanf( file, "%f", &specular );
			(void)fscanf( file, "%f", &specular );

			materialArray[mc].Material.BaseSpecular = specular;
		}
		else if( strcmp( str, "Ns" ) == 0 )
		{
			float shininess;
			(void)fscanf( file, "%f", &shininess);
		}
		else if( strcmp( str, "d" ) == 0 )
		{
			(void)fscanf( file, "%f", &materialArray[ mc ].Material.BaseColor.W );
		}
		else if (strcmp(str, "Metallic") == 0)
		{
			(void)fscanf(file, "%f", &materialArray[mc].Material.BaseMetallic);
		}
		else if (strcmp(str, "Roughness") == 0)
		{
			(void)fscanf(file, "%f", &materialArray[mc].Material.BaseRoughness);
		}
		else if (strcmp(str, "Clearcoat") == 0)
		{
			(void)fscanf(file, "%f", &materialArray[mc].Material.ClearCoat);
		}
		else if( strcmp( str, "map_Kd" ) == 0 )
		{
			(void)fscanf( file, "%s", str );
			strcat( materialArray[ mc ].TextureNameBaseColor, str);
		}
		else if (strcmp(str, "map_Ns") == 0)
		{
			(void)fscanf(file, "%s", str);
			strcat(materialArray[mc].TextureNameSubColor, str);
		}/*
		else if (strcmp(str, "refl") == 0)
		{
			(void)fscanf(file, "%s", str);
			strcat( materialArray[ mc ].TextureNameARM, str);
		}
		else if (strcmp(str, "map_Bump") == 0)
		{
			(void)fscanf(file, "%s", str);
			strcat( materialArray[ mc ].TextureNameNormal, str);
		}*/
	}

	fclose(file);


	*MaterialArray = materialArray;
	*MaterialNum = materialNum;

}



template <class Visitor>
bool Model::VisitCollisionFaces(Vector3 lower, Vector3 upper, const Visitor& visit) const
{
	if (!m_Loaded || !m_CollisionFace)
		return false;

	const int minX = ToCollisionCell(lower.X, m_BBMinX, m_BBMaxX, m_CollisionDevideX);
	const int maxX = ToCollisionCell(upper.X, m_BBMinX, m_BBMaxX, m_CollisionDevideX);
	const int minZ = ToCollisionCell(lower.Z, m_BBMinZ, m_BBMaxZ, m_CollisionDevideZ);
	const int maxZ = ToCollisionCell(upper.Z, m_BBMinZ, m_BBMaxZ, m_CollisionDevideZ);

	for (int x = minX; x <= maxX; ++x)
	{
		for (int z = minZ; z <= maxZ; ++z)
		{
			for (unsigned int faceIndex : m_CollisionFace[z + x * m_CollisionDevideZ])
			{
				const COLLISION_FACE& face = m_CollisionFaceList[faceIndex];
				const int firstX = max(minX, face.CellMinX);
				const int firstZ = max(minZ, face.CellMinZ);
				if (x == firstX && z == firstZ && visit(face))
					return true;
			}
		}
	}


	return false;
}

static bool ContainsCollisionPointReference(const COLLISION_FACE& face, const Vector3& point)
{
	for (int i = 0; i < 3; ++i)
	{
		const Vector3 edge = face.Position[(i + 1) % 3] - face.Position[i];
		const Vector3 edgeNormal = Vector3::Cross(face.Normal, edge);
		if (Vector3::Dot(edgeNormal, point - face.Position[i]) < 0.0f)
			return false;
	}

	return true;
}

static bool IntersectCollisionFace(const COLLISION_FACE& face, float planeDistance,
	const Vector3& position, const Vector3& direction, Vector3* hitPosition, Vector3* hitNormal)
{
	// The W coordinate is the face plane. Reuse its cached distance and normal.
	const float denominator = Vector3::Dot(face.Normal, direction);
	if (denominator >= 0.0f)
		return false;

	const float t = planeDistance / denominator;
	if (t < 0.0f || t > 1.0f)
		return false;

	const Vector3 point = position + direction * t;
	const BaldwinWeberTransform& transform = face.m_BaldwinWeber;
	const float tolerance = transform.m_Tolerance;
	bool inside = true;

	if (tolerance == 0.0f)
	{
		inside = ContainsCollisionPointReference(face, point);
	}
	else
	{
		const float u = TransformPosition(transform.m_U, point);
		if (u < -tolerance)
			return false;

		const float v = TransformPosition(transform.m_V, point);
		const float nearest = min(u, min(v, 1.0f - (u + v)));
		if (nearest < -tolerance)
			return false;

		// Resolve edge cases with the original edge planes.
		if (nearest <= tolerance || MaxAbsComponent(point) > transform.m_MaxPointScale)
			inside = ContainsCollisionPointReference(face, point);
	}

	if (!inside)
		return false;

	*hitPosition = point;
	*hitNormal = face.Normal;
	return true;
}

bool Model::RayHitCheck(Vector3 position, Vector3 direction, Vector3* hitPosition, Vector3* hitNormal)
{
	const Vector3 end = position + direction;
	const Vector3 lower(min(position.X, end.X), 0.0f, min(position.Z, end.Z));
	const Vector3 upper(max(position.X, end.X), 0.0f, max(position.Z, end.Z));
	return VisitCollisionFaces(lower, upper, [&](const COLLISION_FACE& face)
	{
		const float distance = Vector3::Dot(face.Normal, face.Position[0] - position);
		return IntersectCollisionFace(face, distance, position, direction, hitPosition, hitNormal);
	});
}

static bool OverlapsRayBounds(const COLLISION_FACE& face, const Vector3& lower, const Vector3& upper)
{
	const Vector3& a = face.Position[0];
	const Vector3& b = face.Position[1];
	const Vector3& c = face.Position[2];
	return !((a.X < lower.X && b.X < lower.X && c.X < lower.X)
		|| (a.X > upper.X && b.X > upper.X && c.X > upper.X)
		|| (a.Y < lower.Y && b.Y < lower.Y && c.Y < lower.Y)
		|| (a.Y > upper.Y && b.Y > upper.Y && c.Y > upper.Y)
		|| (a.Z < lower.Z && b.Z < lower.Z && c.Z < lower.Z)
		|| (a.Z > upper.Z && b.Z > upper.Z && c.Z > upper.Z));
}

static void AppendRayCandidate(const COLLISION_FACE& face, const Vector3& position, float extent,
	const Vector3& lower, const Vector3& upper, std::vector<COLLISION_RAY_CANDIDATE>& candidates)
{
	const float distance = Vector3::Dot(face.Normal, face.Position[0] - position);
	if (distance > 0.0f || distance < -extent || !OverlapsRayBounds(face, lower, upper))
		return;

	candidates.push_back({ &face, distance });
}

void Model::PrepareRayFaceCache(Vector3 position, float radius, std::vector<const COLLISION_FACE*>& faces) const
{
	faces.clear();
	const float extent = radius + 0.001f;
	const Vector3 lower = position - Vector3(extent, extent, extent);
	const Vector3 upper = position + Vector3(extent, extent, extent);
	VisitCollisionFaces(lower, upper, [&](const COLLISION_FACE& face)
	{
		// A moving row can approach a plane from either side of the cache center.
		const float distance = Vector3::Dot(face.Normal, face.Position[0] - position);
		if (fabsf(distance) <= extent && OverlapsRayBounds(face, lower, upper))
			faces.push_back(&face);
		return false;
	});
}

void Model::PrepareRayCandidates(Vector3 position, float radius, std::vector<COLLISION_RAY_CANDIDATE>& candidates) const
{
	candidates.clear();
	// Pad the bounds to account for rounding when constructing the ray endpoints.
	const float extent = radius + 0.001f;
	const Vector3 lower = position - Vector3(extent, extent, extent);
	const Vector3 upper = position + Vector3(extent, extent, extent);
	VisitCollisionFaces(lower, upper, [&](const COLLISION_FACE& face)
	{
		AppendRayCandidate(face, position, extent, lower, upper, candidates);
		return false;
	});
}

void Model::PrepareRayCandidates(Vector3 position, float radius, const std::vector<const COLLISION_FACE*>& faces,
	std::vector<COLLISION_RAY_CANDIDATE>& candidates) const
{
	candidates.clear();
	if (!m_Loaded || !m_CollisionFace || m_CollisionDevideX <= 0 || m_CollisionDevideZ <= 0)
		return;

	const float extent = radius + 0.001f;
	const Vector3 lower = position - Vector3(extent, extent, extent);
	const Vector3 upper = position + Vector3(extent, extent, extent);
	const int minX = ToCollisionCell(lower.X, m_BBMinX, m_BBMaxX, m_CollisionDevideX);
	const int maxX = ToCollisionCell(upper.X, m_BBMinX, m_BBMaxX, m_CollisionDevideX);
	const int minZ = ToCollisionCell(lower.Z, m_BBMinZ, m_BBMaxZ, m_CollisionDevideZ);
	const int maxZ = ToCollisionCell(upper.Z, m_BBMinZ, m_BBMaxZ, m_CollisionDevideZ);

	for (const COLLISION_FACE* face : faces)
	{
		if (face->CellMaxX < minX || face->CellMinX > maxX || face->CellMaxZ < minZ || face->CellMinZ > maxZ)
			continue;
		AppendRayCandidate(*face, position, extent, lower, upper, candidates);
	}

	// Keep the grid traversal order, which determines the first reported hit.
	std::sort(candidates.begin(), candidates.end(), [&](const COLLISION_RAY_CANDIDATE& a, const COLLISION_RAY_CANDIDATE& b)
	{
		const int ax = max(minX, a.Face->CellMinX);
		const int bx = max(minX, b.Face->CellMinX);
		if (ax != bx)
			return ax < bx;

		const int az = max(minZ, a.Face->CellMinZ);
		const int bz = max(minZ, b.Face->CellMinZ);
		if (az != bz)
			return az < bz;

		return a.Face < b.Face;
	});
}

bool Model::RayHitCheck(Vector3 position, Vector3 direction, const std::vector<COLLISION_RAY_CANDIDATE>& candidates,
	Vector3* hitPosition, Vector3* hitNormal, RoadSurface* surface)
{
	for (const COLLISION_RAY_CANDIDATE& candidate : candidates)
		if (IntersectCollisionFace(*candidate.Face, candidate.PlaneDistance, position, direction, hitPosition, hitNormal))
		{
			if (surface)
				*surface = candidate.Face->Surface;
			return true;
		}
	return false;
}

