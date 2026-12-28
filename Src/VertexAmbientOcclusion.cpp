#include "Pch.h"

#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <system_error>

#include "Model.h"
#include "VertexAmbientOcclusion.h"

namespace
{
	constexpr unsigned SampleCount = 128;
	constexpr unsigned BinCount = 12;
	constexpr unsigned MaxLeafSize = 8;
	constexpr unsigned MaxTreeDepth = 48;
	constexpr float TwoPi = 6.283185307179586f;

	float Component(const Vector3& v, unsigned axis)
	{
		return axis == 0 ? v.X : axis == 1 ? v.Y : v.Z;
	}

	struct Bounds
	{
		Vector3 m_Lower{ FLT_MAX, FLT_MAX, FLT_MAX };
		Vector3 m_Upper{ -FLT_MAX, -FLT_MAX, -FLT_MAX };

		bool IsValid() const { return m_Lower.X <= m_Upper.X; }
		bool Contains(const Vector3& point) const
		{
			return point.X >= m_Lower.X && point.X <= m_Upper.X
				&& point.Y >= m_Lower.Y && point.Y <= m_Upper.Y
				&& point.Z >= m_Lower.Z && point.Z <= m_Upper.Z;
		}
		bool Overlaps(const Bounds& other) const
		{
			return m_Lower.X <= other.m_Upper.X && m_Upper.X >= other.m_Lower.X
				&& m_Lower.Y <= other.m_Upper.Y && m_Upper.Y >= other.m_Lower.Y
				&& m_Lower.Z <= other.m_Upper.Z && m_Upper.Z >= other.m_Lower.Z;
		}

		void Include(const Vector3& point)
		{
			m_Lower.X = min(m_Lower.X, point.X);
			m_Lower.Y = min(m_Lower.Y, point.Y);
			m_Lower.Z = min(m_Lower.Z, point.Z);
			m_Upper.X = max(m_Upper.X, point.X);
			m_Upper.Y = max(m_Upper.Y, point.Y);
			m_Upper.Z = max(m_Upper.Z, point.Z);
		}

		void Include(const Bounds& bounds)
		{
			if (!bounds.IsValid())
				return;

			Include(bounds.m_Lower);
			Include(bounds.m_Upper);
		}

		void Expand(float amount)
		{
			m_Lower.X -= amount;
			m_Lower.Y -= amount;
			m_Lower.Z -= amount;
			m_Upper.X += amount;
			m_Upper.Y += amount;
			m_Upper.Z += amount;
		}

		float Area() const
		{
			if (!IsValid())
				return 0.0f;

			const Vector3 extent = m_Upper - m_Lower;
			return 2.0f * (extent.X * extent.Y + extent.Y * extent.Z + extent.Z * extent.X);
		}
	};

	struct Triangle
	{
		Vector3 m_A{};
		Vector3 m_Edge1{};
		Vector3 m_Edge2{};
		Vector3 m_Centroid{};
		Bounds m_Bounds;
		unsigned m_Indices[3]{};
		float m_DeterminantEpsilon{};
	};

	struct Ray
	{
		Vector3 m_Origin{};
		Vector3 m_Direction{};
		Vector3 m_InverseDirection{};

		Ray(const Vector3& origin, const Vector3& direction)
			: m_Origin(origin), m_Direction(direction),
			  m_InverseDirection(direction.X != 0.0f ? 1.0f / direction.X : 0.0f,
				direction.Y != 0.0f ? 1.0f / direction.Y : 0.0f,
				direction.Z != 0.0f ? 1.0f / direction.Z : 0.0f)
		{
		}
	};

	bool IntersectSlab(float lower, float upper, float origin, float direction,
		float inverse, float& nearDistance, float& farDistance)
	{
		if (direction == 0.0f)
			return origin >= lower && origin <= upper;

		float first = (lower - origin) * inverse;
		float last = (upper - origin) * inverse;
		if (first > last)
			std::swap(first, last);

		nearDistance = max(nearDistance, first);
		farDistance = min(farDistance, last);
		return nearDistance <= farDistance;
	}

	bool IntersectBounds(const Bounds& bounds, const Ray& ray, float distance)
	{
		float nearDistance = 0.0f;
		float farDistance = distance;
		return IntersectSlab(bounds.m_Lower.X, bounds.m_Upper.X, ray.m_Origin.X,
			ray.m_Direction.X, ray.m_InverseDirection.X, nearDistance, farDistance)
			&& IntersectSlab(bounds.m_Lower.Y, bounds.m_Upper.Y, ray.m_Origin.Y,
				ray.m_Direction.Y, ray.m_InverseDirection.Y, nearDistance, farDistance)
			&& IntersectSlab(bounds.m_Lower.Z, bounds.m_Upper.Z, ray.m_Origin.Z,
				ray.m_Direction.Z, ray.m_InverseDirection.Z, nearDistance, farDistance);
	}

	bool IntersectTriangle(const Triangle& triangle, const Ray& ray, float minDistance, float& closest)
	{
		// Two-sided Moller-Trumbore intersection for thin body panels.
		const Vector3 cross = Vector3::Cross(ray.m_Direction, triangle.m_Edge2);
		const float determinant = Vector3::Dot(triangle.m_Edge1, cross);
		if (fabsf(determinant) <= triangle.m_DeterminantEpsilon)
			return false;

		const float inverse = 1.0f / determinant;
		const Vector3 offset = ray.m_Origin - triangle.m_A;
		const float u = Vector3::Dot(offset, cross) * inverse;
		if (u < 0.0f || u > 1.0f)
			return false;

		const Vector3 q = Vector3::Cross(offset, triangle.m_Edge1);
		const float v = Vector3::Dot(ray.m_Direction, q) * inverse;
		if (v < 0.0f || u + v > 1.0f)
			return false;

		const float distance = Vector3::Dot(triangle.m_Edge2, q) * inverse;
		if (distance <= minDistance || distance >= closest)
			return false;

		closest = distance;
		return true;
	}

	struct BvhNode
	{
		Bounds m_Bounds;
		unsigned m_First{};
		unsigned m_Count{};
		unsigned m_Right{};
		unsigned m_Axis{};
	};

	struct Bin
	{
		Bounds m_Bounds;
		unsigned m_Count{};
	};

	class TriangleBvh
	{
	private:
		std::vector<Triangle> m_Triangles;
		std::vector<unsigned> m_Order;
		std::vector<BvhNode> m_Nodes;
		const VERTEX_3D* m_Vertices{};

		static unsigned BinIndex(float value, float lower, float extent)
		{
			const float scaled = (value - lower) / extent * static_cast<float>(BinCount);
			return min(BinCount - 1, static_cast<unsigned>(max(0.0f, scaled)));
		}

		unsigned BuildNode(unsigned first, unsigned count, unsigned depth)
		{
			const unsigned nodeIndex = static_cast<unsigned>(m_Nodes.size());
			m_Nodes.emplace_back();

			Bounds bounds;
			Bounds centroids;
			for (unsigned i = first; i < first + count; ++i)
			{
				const Triangle& triangle = m_Triangles[m_Order[i]];
				bounds.Include(triangle.m_Bounds);
				centroids.Include(triangle.m_Centroid);
			}

			m_Nodes[nodeIndex].m_Bounds = bounds;
			m_Nodes[nodeIndex].m_First = first;
			m_Nodes[nodeIndex].m_Count = count;
			if (count <= 4 || depth >= MaxTreeDepth)
				return nodeIndex;

			int bestAxis = -1;
			unsigned bestSplit = 0;
			float bestCost = FLT_MAX;
			for (unsigned axis = 0; axis < 3; ++axis)
			{
				const float lower = Component(centroids.m_Lower, axis);
				const float extent = Component(centroids.m_Upper, axis) - lower;
				if (!(extent > 0.0f))
					continue;

				Bin bins[BinCount];
				for (unsigned i = first; i < first + count; ++i)
				{
					const Triangle& triangle = m_Triangles[m_Order[i]];
					Bin& bin = bins[BinIndex(Component(triangle.m_Centroid, axis), lower, extent)];
					++bin.m_Count;
					bin.m_Bounds.Include(triangle.m_Bounds);
				}

				Bounds leftBounds[BinCount - 1];
				unsigned leftCounts[BinCount - 1]{};
				Bounds accumulated;
				unsigned accumulatedCount = 0;
				for (unsigned i = 0; i < BinCount - 1; ++i)
				{
					accumulated.Include(bins[i].m_Bounds);
					accumulatedCount += bins[i].m_Count;
					leftBounds[i] = accumulated;
					leftCounts[i] = accumulatedCount;
				}

				Bounds rightBounds;
				unsigned rightCount = 0;
				for (unsigned i = BinCount - 1; i > 0; --i)
				{
					rightBounds.Include(bins[i].m_Bounds);
					rightCount += bins[i].m_Count;
					if (!leftCounts[i - 1] || !rightCount)
						continue;

					const float cost = leftBounds[i - 1].Area() * leftCounts[i - 1]
						+ rightBounds.Area() * rightCount;
					if (cost < bestCost)
					{
						bestCost = cost;
						bestAxis = static_cast<int>(axis);
						bestSplit = i - 1;
					}
				}
			}

			if (count <= MaxLeafSize && (bestAxis < 0 || bestCost >= bounds.Area() * count))
				return nodeIndex;

			unsigned axis = bestAxis >= 0 ? static_cast<unsigned>(bestAxis) : 0;
			unsigned middle = first;
			if (bestAxis >= 0)
			{
				const float lower = Component(centroids.m_Lower, axis);
				const float extent = Component(centroids.m_Upper, axis) - lower;
				const auto split = std::partition(m_Order.begin() + first, m_Order.begin() + first + count,
					[&](unsigned index)
					{
						return BinIndex(Component(m_Triangles[index].m_Centroid, axis), lower, extent) <= bestSplit;
					});
				middle = static_cast<unsigned>(split - m_Order.begin());
			}

			// Keep pathological partitions bounded in depth.
			if (middle == first || middle == first + count
				|| (count > 16 && (middle - first < count / 8 || first + count - middle < count / 8)))
			{
				const Vector3 extent = centroids.m_Upper - centroids.m_Lower;
				axis = extent.Y > extent.X ? 1 : 0;
				if (extent.Z > Component(extent, axis))
					axis = 2;

				middle = first + count / 2;
				std::nth_element(m_Order.begin() + first, m_Order.begin() + middle, m_Order.begin() + first + count,
					[&](unsigned a, unsigned b)
					{
						const float x = Component(m_Triangles[a].m_Centroid, axis);
						const float y = Component(m_Triangles[b].m_Centroid, axis);
						return x != y ? x < y : a < b;
					});
			}

			BuildNode(first, middle - first, depth + 1);
			const unsigned right = BuildNode(middle, first + count - middle, depth + 1);
			m_Nodes[nodeIndex].m_Count = 0;
			m_Nodes[nodeIndex].m_Right = right;
			m_Nodes[nodeIndex].m_Axis = axis;
			return nodeIndex;
		}

	public:
		bool Build(const MODEL& model, const std::vector<Vector3>& positions, bool course,
			const std::vector<Bounds>* regions = nullptr)
		{
			m_Vertices = model.VertexArray;
			std::vector<unsigned char> excluded;
			if (course && !model.SubsetArray)
				return false;

			if (model.SubsetArray)
			{
				excluded.resize(model.IndexNum / 3);
				for (unsigned s = 0; s < model.SubsetNum; ++s)
				{
					const MODEL_SUBSET& subset = model.SubsetArray[s];
					const char* material = subset.Material.Name;
					// Transparent surfaces and cutout cards do not block a full ray.
					const bool skip = subset.Material.Material.BaseColor.W < 0.999f
						|| (course && (subset.Name[0] == '@' || _strnicmp(subset.Name, "#BarrierProxy_", 14) == 0
							|| _strnicmp(material, "Tree", 4) == 0 || _stricmp(material, "Tuft") == 0
							|| _stricmp(material, "Net") == 0 || _stricmp(material, "Glass") == 0));
					if (!skip)
						continue;

					if (subset.StartIndex % 3 || subset.IndexNum % 3 || subset.StartIndex > model.IndexNum
						|| subset.IndexNum > model.IndexNum - subset.StartIndex)
						return false;

					for (unsigned i = subset.StartIndex; i < subset.StartIndex + subset.IndexNum; i += 3)
						excluded[i / 3] = 1;
				}
			}

			m_Triangles.reserve(regions ? min(size_t(model.IndexNum / 3), size_t(8192)) : model.IndexNum / 3);
			for (unsigned i = 0; i < model.IndexNum; i += 3)
			{
				if (!excluded.empty() && excluded[i / 3])
					continue;

				Triangle triangle;
				for (unsigned corner = 0; corner < 3; ++corner)
				{
					const unsigned index = model.IndexArray[i + corner];
					if (index >= positions.size())
						return false;

					triangle.m_Indices[corner] = index;
					triangle.m_Bounds.Include(positions[index]);
				}

			if (regions && std::none_of(regions->begin(), regions->end(),
				[&](const Bounds& region) { return region.Overlaps(triangle.m_Bounds); }))
				continue;

				triangle.m_A = positions[triangle.m_Indices[0]];
				const Vector3 b = positions[triangle.m_Indices[1]];
				const Vector3 c = positions[triangle.m_Indices[2]];
				triangle.m_Edge1 = b - triangle.m_A;
				triangle.m_Edge2 = c - triangle.m_A;
				const float areaSquared = Vector3::Cross(triangle.m_Edge1, triangle.m_Edge2).LengthSq();
				if (!(areaSquared > 1e-24f) || !std::isfinite(areaSquared))
					continue;

				triangle.m_DeterminantEpsilon = sqrtf(areaSquared) * 1e-8f;
				triangle.m_Centroid = (triangle.m_A + b + c) / 3.0f;
				// Pad boxes for rounding at shared edges in the slab test.
				triangle.m_Bounds.Expand(1e-6f);
				m_Triangles.push_back(triangle);
			}

			if (m_Triangles.empty())
				return regions != nullptr;

			m_Order.resize(m_Triangles.size());
			std::iota(m_Order.begin(), m_Order.end(), 0u);
			m_Nodes.reserve(m_Triangles.size());
			BuildNode(0, static_cast<unsigned>(m_Order.size()), 0);
			return true;
		}

		float TraceClosest(const Ray& ray, const CompPosition* source, float minDistance, float radius) const
		{
			if (m_Nodes.empty())
				return radius;

			// One pending sibling per level, bounded by MaxTreeDepth.
			unsigned stack[MaxTreeDepth + 2]{};
			unsigned stackSize = 0;
			stack[stackSize++] = 0;
			float closest = radius;
			while (stackSize)
			{
				const BvhNode& node = m_Nodes[stack[--stackSize]];
				if (!IntersectBounds(node.m_Bounds, ray, closest))
					continue;

				if (node.m_Count)
				{
					for (unsigned i = node.m_First; i < node.m_First + node.m_Count; ++i)
					{
						const Triangle& triangle = m_Triangles[m_Order[i]];
						float hit = closest;
						if (!IntersectTriangle(triangle, ray, minDistance, hit))
							continue;

						// Triangles touching the source position include UV and normal seams.
						bool incident = false;
						if (source)
							for (unsigned index : triangle.m_Indices)
								incident = incident || m_Vertices[index].Position == *source;
						if (!incident)
							closest = hit;
					}
				}
				else
				{
					const unsigned left = static_cast<unsigned>(&node - m_Nodes.data()) + 1;
					const unsigned right = node.m_Right;
					if (Component(ray.m_Direction, node.m_Axis) < 0.0f)
					{
						stack[stackSize++] = left;
						stack[stackSize++] = right;
					}
					else
					{
						stack[stackSize++] = right;
						stack[stackSize++] = left;
					}
				}
			}

			return closest;
		}
	};

	struct SceneMesh
	{
		Bounds m_Bounds;
		std::vector<Bounds> m_Regions;
		TriangleBvh m_Bvh;
	};

	struct PreparedOccluder
	{
		const TriangleBvh* m_Bvh{};
		Matrix44 m_Transform{};
		Bounds m_ReachBounds;
		float m_Scale{};
		float m_Ratio{};
	};

	struct ActiveOccluder
	{
		const PreparedOccluder* m_Occluder{};
		Vector3 m_Origin{};
	};

	Vector3 DecodeNormal(const CompNormal& normal)
	{
		float x = normal.X / 32767.0f;
		float y = normal.Y / 32767.0f;
		const float z = 1.0f - fabsf(x) - fabsf(y);
		if (z < 0.0f)
		{
			const float oldX = x;
			x = (1.0f - fabsf(y)) * (x >= 0.0f ? 1.0f : -1.0f);
			y = (1.0f - fabsf(oldX)) * (y >= 0.0f ? 1.0f : -1.0f);
		}

		Vector3 result(x, y, z);
		const float length = result.Length();
		return length > 0.0f ? result / length : Vector3(0.0f, 1.0f, 0.0f);
	}

	struct VertexKey
	{
		short m_X{}, m_Y{}, m_Z{}, m_NormalX{}, m_NormalY{};

		bool operator==(const VertexKey& other) const
		{
			return m_X == other.m_X && m_Y == other.m_Y && m_Z == other.m_Z
				&& m_NormalX == other.m_NormalX && m_NormalY == other.m_NormalY;
		}
	};

	VertexKey MakeVertexKey(const VERTEX_3D& vertex)
	{
		VertexKey key;
		key.m_X = vertex.Position.X;
		key.m_Y = vertex.Position.Y;
		key.m_Z = vertex.Position.Z;
		key.m_NormalX = vertex.Normal.X;
		key.m_NormalY = vertex.Normal.Y;
		return key;
	}

	struct VertexKeyHash
	{
		uint32_t operator()(const VertexKey& key) const
		{
			uint32_t hash = 2166136261u;
			for (short value : { key.m_X, key.m_Y, key.m_Z, key.m_NormalX, key.m_NormalY })
				hash = (hash ^ static_cast<unsigned short>(value)) * 16777619u;

			hash ^= hash >> 16;
			hash *= 0x7feb352du;
			hash ^= hash >> 15;
			hash *= 0x846ca68bu;
			return hash ^ (hash >> 16);
		}
	};

	float RadicalInverse(unsigned bits)
	{
		bits = (bits << 16) | (bits >> 16);
		bits = ((bits & 0x55555555u) << 1) | ((bits & 0xaaaaaaaau) >> 1);
		bits = ((bits & 0x33333333u) << 2) | ((bits & 0xccccccccu) >> 2);
		bits = ((bits & 0x0f0f0f0fu) << 4) | ((bits & 0xf0f0f0f0u) >> 4);
		bits = ((bits & 0x00ff00ffu) << 8) | ((bits & 0xff00ff00u) >> 8);
		return static_cast<float>(bits) * 2.3283064365386963e-10f;
	}

	struct JoinThreads
	{
		std::vector<std::thread>& m_Threads;

		~JoinThreads()
		{
			for (std::thread& thread : m_Threads)
				if (thread.joinable())
					thread.join();
		}
	};
}

bool BakeVertexAmbientOcclusion(MODEL& model, float modelScale, AmbientOcclusionTarget target,
	const std::vector<AmbientOcclusionPose>& poses)
{
	if (!model.VertexArray || !model.IndexArray || !model.VertexNum || !model.IndexNum
		|| model.IndexNum % 3 != 0 || !(modelScale > 0.0f) || !std::isfinite(modelScale))
		return false;

	const bool course = target == AmbientOcclusionTarget::Course;
	const float radiusInUnits = course ? 2.0f : target == AmbientOcclusionTarget::Tire ? 0.15f : 0.1f;
	// Course vertices have much coarser quantization than vehicle vertices.
	const float offsetInUnits = course ? max(0.005f, modelScale * (1.5f / 32767.0f)) : 0.00015f;
	const float radius = radiusInUnits / modelScale;
	const float offset = offsetInUnits / modelScale;
	if (!(radius > 0.0f) || !std::isfinite(radius) || !(offset > 0.0f))
		return false;

	std::vector<Vector3> positions(model.VertexNum);
	float targetRadius = 0.0f;
	for (unsigned i = 0; i < model.VertexNum; ++i)
	{
		positions[i] = static_cast<Vector3>(model.VertexArray[i].Position);
		if (!poses.empty())
			targetRadius = max(targetRadius, positions[i].Length() * modelScale);
	}

	TriangleBvh bvh;
	if (!bvh.Build(model, positions, course))
		return false;

	// Each external mesh is indexed once in its own space. Limit the BVH to
	// triangles that can be reached from any of the installed target poses.
	std::unordered_map<const MODEL*, std::unique_ptr<SceneMesh>> sceneMeshes;
	std::vector<std::vector<PreparedOccluder>> prepared(max(size_t(1), poses.size()));
	for (size_t p = 0; p < poses.size(); ++p)
	{
		for (const AmbientOcclusionInstance& instance : poses[p].m_Occluders)
		{
			if (!instance.m_Model || !(instance.m_Scale > 0.0f)
				|| !std::isfinite(instance.m_Scale))
				return false;

			const MODEL& mesh = *instance.m_Model;
			if (!mesh.VertexArray || !mesh.IndexArray || !mesh.VertexNum || !mesh.IndexNum || mesh.IndexNum % 3)
				return false;

			auto& entry = sceneMeshes[instance.m_Model];
			if (!entry)
			{
				entry = std::make_unique<SceneMesh>();
				for (unsigned i = 0; i < mesh.VertexNum; ++i)
					entry->m_Bounds.Include(static_cast<Vector3>(mesh.VertexArray[i].Position));
			}

			const Matrix44 transform = poses[p].m_TargetTransform * Matrix44::Inverse(instance.m_Transform);
			Matrix44 centerTransform = transform;
			const Vector3 center = centerTransform.Position() / instance.m_Scale;
			const float extent = (targetRadius + radiusInUnits) / instance.m_Scale;
			const Vector3 padding(extent, extent, extent);
			Bounds region;
			region.Include(center - padding);
			region.Include(center + padding);
			entry->m_Regions.push_back(region);
			Bounds reachBounds;
			const Matrix44 toTarget = instance.m_Transform * Matrix44::Inverse(poses[p].m_TargetTransform);
			for (unsigned corner = 0; corner < 8; ++corner)
			{
				const Bounds& bounds = entry->m_Bounds;
				const Vector3 point(corner & 1 ? bounds.m_Upper.X : bounds.m_Lower.X,
					corner & 2 ? bounds.m_Upper.Y : bounds.m_Lower.Y,
					corner & 4 ? bounds.m_Upper.Z : bounds.m_Lower.Z);
				reachBounds.Include(Vector3::TransformCoord(toTarget, point * instance.m_Scale) / modelScale);
			}
			reachBounds.Expand(radius);
			prepared[p].push_back({ &entry->m_Bvh, transform, reachBounds, instance.m_Scale,
				modelScale / instance.m_Scale });
		}
	}

	for (const auto& entry : sceneMeshes)
	{
		const MODEL& mesh = *entry.first;
		std::vector<Vector3> meshPositions(mesh.VertexNum);
		for (unsigned i = 0; i < mesh.VertexNum; ++i)
			meshPositions[i] = static_cast<Vector3>(mesh.VertexArray[i].Position);

		if (!entry.second->m_Bvh.Build(mesh, meshPositions, false, &entry.second->m_Regions))
			return false;
	}

	// UV splits at the same position and normal must receive identical AO.
	std::vector<unsigned> representatives;
	std::vector<unsigned> workIndex(model.VertexNum);
	{
		std::unordered_map<VertexKey, unsigned, VertexKeyHash> indices;
		indices.reserve(model.VertexNum);
		representatives.reserve(model.VertexNum);
		for (unsigned i = 0; i < model.VertexNum; ++i)
		{
			const auto result = indices.emplace(MakeVertexKey(model.VertexArray[i]),
				static_cast<unsigned>(representatives.size()));
			if (result.second)
				representatives.push_back(i);

			workIndex[i] = result.first->second;
		}
	}

	const unsigned samplesPerPose = max(32u, SampleCount / static_cast<unsigned>(prepared.size()));
	Vector3 samples[SampleCount];
	for (unsigned i = 0; i < samplesPerPose; ++i)
	{
		const float u = (static_cast<float>(i) + 0.5f) / samplesPerPose;
		const float angle = TwoPi * RadicalInverse(i);
		const float z = 1.0f - u;
		const float diskRadius = sqrtf(1.0f - z * z);
		samples[i] = Vector3(diskRadius * cosf(angle), diskRadius * sinf(angle), z);
	}

	std::vector<short> values(representatives.size());
	std::atomic<size_t> next{ 0 };
	auto bake = [&]()
	{
		constexpr size_t BatchSize = 64;
		std::vector<ActiveOccluder> active;
		for (;;)
		{
			const size_t first = next.fetch_add(BatchSize, std::memory_order_relaxed);
			if (first >= representatives.size())
				break;

			const size_t end = min(first + BatchSize, representatives.size());
			for (size_t work = first; work < end; ++work)
			{
				const unsigned index = representatives[work];
				const VERTEX_3D& vertex = model.VertexArray[index];
				const Vector3 normal = DecodeNormal(vertex.Normal);
				const Vector3 reference = fabsf(normal.Z) < 0.999f
					? Vector3(0.0f, 0.0f, 1.0f) : Vector3(0.0f, 1.0f, 0.0f);
				Vector3 tangent = Vector3::Cross(reference, normal);
				tangent /= tangent.Length();
				const Vector3 bitangent = Vector3::Cross(normal, tangent);

				// A stable rotation decorrelates the Hammersley pattern between vertices and poses.
				const uint32_t hash = VertexKeyHash{}(MakeVertexKey(vertex));
				const float baseAngle = TwoPi * static_cast<float>(hash & 0x00ffffffu) / 16777216.0f;
				const Vector3 origin = positions[index] + normal * offset;

				float occlusion = 0.0f;
				for (size_t p = 0; p < prepared.size(); ++p)
				{
					active.clear();
					for (const PreparedOccluder& occluder : prepared[p])
					{
						if (occluder.m_ReachBounds.Contains(origin))
							active.push_back({ &occluder, Vector3::TransformCoord(occluder.m_Transform, origin * modelScale)
								/ occluder.m_Scale });
					}

					const float angle = baseAngle + static_cast<float>(p) * 2.39996323f;
					const float cosine = cosf(angle);
					const float sine = sinf(angle);
					const Vector3 rotatedTangent = tangent * cosine + bitangent * sine;
					const Vector3 rotatedBitangent = bitangent * cosine - tangent * sine;
					for (unsigned s = 0; s < samplesPerPose; ++s)
					{
						const Vector3& sample = samples[s];
						const Vector3 direction = rotatedTangent * sample.X + rotatedBitangent * sample.Y + normal * sample.Z;
						float hit = bvh.TraceClosest(Ray(origin, direction), &vertex.Position, offset * 0.25f, radius);
						for (const ActiveOccluder& candidate : active)
						{
							const PreparedOccluder& occluder = *candidate.m_Occluder;
							const Vector3 localDirection = Vector3::TransformNormal(occluder.m_Transform, direction);
							const float localHit = occluder.m_Bvh->TraceClosest(Ray(candidate.m_Origin, localDirection), nullptr,
								offset * 0.25f * occluder.m_Ratio, hit * occluder.m_Ratio);
							hit = min(hit, localHit / occluder.m_Ratio);
						}

						const float t = min(1.0f, hit / radius);
						occlusion += 1.0f - t * t * (3.0f - 2.0f * t);
					}
				}

				const float count = static_cast<float>(samplesPerPose * prepared.size());
				const float visibility = max(0.0f, min(1.0f, 1.0f - occlusion / count));
				values[work] = static_cast<short>(visibility * 32767.0f + 0.5f);
			}
		}
	};

	{
		std::vector<std::thread> threads;
		JoinThreads join{ threads };
		const unsigned available = std::thread::hardware_concurrency();
		const unsigned workers = min(16u, max(1u, available));
		threads.reserve(workers - 1);
		for (unsigned i = 1; i < workers; ++i)
		{
			try
			{
				threads.emplace_back(bake);
			}
			catch (const std::system_error&)
			{
				break;
			}
		}

		bake();
	}

	for (unsigned i = 0; i < model.VertexNum; ++i)
	{
		VERTEX_3D& vertex = model.VertexArray[i];
		const short value = values[workIndex[i]];
		if (course)
		{
			// Preserve green and blue material weights. Red and alpha carry 8-bit AO.
			const unsigned ao = (static_cast<unsigned>(value) * 255u + 16383u) / 32767u;
			const unsigned packed = static_cast<unsigned short>(vertex.Position.W);
			vertex.Position.W = static_cast<short>((packed & 0x0ff0u) | (ao & 0x0fu) | ((ao & 0xf0u) << 8));
		}
		else
		{
			// The spare sign bit marks linear, newly baked AO for the car shader.
			vertex.Position.W = static_cast<short>(static_cast<unsigned short>(value) | 0x8000u);
		}
	}

	return true;
}
