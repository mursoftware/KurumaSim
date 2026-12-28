#include "Pch.h"

#include <cfloat>
#include <cmath>
#include <climits>
#include <cstdint>

#include "Model.h"
#include "QuadricLod.h"

namespace
{
	// The ten entries of a symmetric 4 by 4 plane-error matrix.
	struct Quadric
	{
		double m_Values[10]{};

		void AddPlane(const Vector3& normal, double distance, double weight)
		{
			const double x = normal.X, y = normal.Y, z = normal.Z, w = distance;
			m_Values[0] += weight * x * x;
			m_Values[1] += weight * x * y;
			m_Values[2] += weight * x * z;
			m_Values[3] += weight * x * w;
			m_Values[4] += weight * y * y;
			m_Values[5] += weight * y * z;
			m_Values[6] += weight * y * w;
			m_Values[7] += weight * z * z;
			m_Values[8] += weight * z * w;
			m_Values[9] += weight * w * w;
		}

		Quadric& operator+=(const Quadric& other)
		{
			for (int i = 0; i < 10; ++i)
				m_Values[i] += other.m_Values[i];
			return *this;
		}

		double Evaluate(const Vector3& position) const
		{
			const double x = position.X, y = position.Y, z = position.Z;
			return max(0.0, m_Values[0] * x * x + 2.0 * m_Values[1] * x * y
				+ 2.0 * m_Values[2] * x * z + 2.0 * m_Values[3] * x
				+ m_Values[4] * y * y + 2.0 * m_Values[5] * y * z
				+ 2.0 * m_Values[6] * y + m_Values[7] * z * z
				+ 2.0 * m_Values[8] * z + m_Values[9]);
		}

		bool OptimalPosition(Vector3& position) const
		{
			const double a = m_Values[0], b = m_Values[1], c = m_Values[2];
			const double d = m_Values[4], e = m_Values[5], f = m_Values[7];
			const double x = -m_Values[3], y = -m_Values[6], z = -m_Values[8];
			const double determinant = a * (d * f - e * e) - b * (b * f - c * e)
				+ c * (b * e - c * d);
			const double scale = max(a, max(d, f));
			if (!(scale > 0.0) || fabs(determinant) <= 1e-12 * scale * scale * scale)
				return false;

			const double px = (x * (d * f - e * e) + y * (c * e - b * f) + z * (b * e - c * d)) / determinant;
			const double py = (x * (c * e - b * f) + y * (a * f - c * c) + z * (b * c - a * e)) / determinant;
			const double pz = (x * (b * e - c * d) + y * (b * c - a * e) + z * (a * d - b * b)) / determinant;
			if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz))
				return false;

			position = Vector3(static_cast<float>(px), static_cast<float>(py), static_cast<float>(pz));
			return true;
		}
	};

	struct LodVertex
	{
		VERTEX_3D m_Data{};
		Vector3 m_Position{};
		Quadric m_Quadric{};
		std::vector<unsigned> m_Faces;
		unsigned m_Group{};
		bool m_Alive{true};
		bool m_Boundary{};
	};

	struct LodGroup
	{
		// The first member has the same index as the group.
		std::vector<unsigned> m_ExtraMembers;
		unsigned m_Version{};
		bool m_Alive{};
		bool m_Boundary{};
		bool m_Locked{};
	};

	struct LodFace
	{
		unsigned m_Vertices[3]{};
		unsigned m_Subset{};
		bool m_Alive{true};

		bool Contains(unsigned vertex) const
		{
			return m_Vertices[0] == vertex || m_Vertices[1] == vertex || m_Vertices[2] == vertex;
		}
	};

	struct Collapse
	{
		double m_Cost{};
		Vector3 m_Position{};
		unsigned m_A{}, m_B{}, m_VersionA{}, m_VersionB{};
	};

	struct CollapseOrder
	{
		bool operator()(const Collapse& a, const Collapse& b) const
		{
			if (a.m_Cost != b.m_Cost)
				return a.m_Cost > b.m_Cost;
			return a.m_A != b.m_A ? a.m_A > b.m_A : a.m_B > b.m_B;
		}
	};

	struct LodSnapshot
	{
		std::vector<VERTEX_3D> m_Vertices;
		std::vector<unsigned> m_Indices;
		std::vector<MODEL_SUBSET> m_Subsets;

		bool Capture(const MODEL& model)
		{
			m_Vertices.assign(model.VertexArray, model.VertexArray + model.VertexNum);
			m_Indices.assign(model.IndexArray, model.IndexArray + model.IndexNum);
			m_Subsets.assign(model.SubsetArray, model.SubsetArray + model.SubsetNum);
			return true;
		}

		bool Save(int level, const std::function<bool(int, const MODEL&)>& saveLevel)
		{
			MODEL model{};
			model.VertexArray = m_Vertices.data();
			model.VertexNum = static_cast<unsigned>(m_Vertices.size());
			model.IndexArray = m_Indices.data();
			model.IndexNum = static_cast<unsigned>(m_Indices.size());
			model.SubsetArray = m_Subsets.data();
			model.SubsetNum = static_cast<unsigned>(m_Subsets.size());
			return saveLevel(level, model);
		}
	};

	Vector3 DecodeNormal(const CompNormal& normal)
	{
		float x = normal.X / static_cast<float>(MAXSHORT);
		float y = normal.Y / static_cast<float>(MAXSHORT);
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

	short InterpolateShort(short a, short b, float t)
	{
		return static_cast<short>(a + (b - a) * t);
	}

	VERTEX_3D InterpolateVertex(const VERTEX_3D& a, const VERTEX_3D& b, float t, const Vector3& position)
	{
		VERTEX_3D result = a;
		result.Position = position;
		result.Position.W = InterpolateShort(a.Position.W, b.Position.W, t);
		result.TexCoord.X = InterpolateShort(a.TexCoord.X, b.TexCoord.X, t);
		result.TexCoord.Y = InterpolateShort(a.TexCoord.Y, b.TexCoord.Y, t);

		const Vector3 normal = DecodeNormal(a.Normal) * (1.0f - t) + DecodeNormal(b.Normal) * t;
		if (normal.LengthSq() > 1e-10f)
			result.Normal = Vector3D(normal.X, normal.Y, normal.Z);
		return result;
	}

	class QuadricSimplifier
	{
	private:
		const MODEL& m_Source;
		std::vector<LodVertex> m_Vertices;
		std::vector<LodGroup> m_Groups;
		std::vector<LodFace> m_Faces;
		std::vector<Collapse> m_Heap;
		size_t m_TriangleCount{};
		size_t m_InitialTriangles{};
		size_t m_LastRebuildTriangles{};
		size_t m_ActiveGroups{};

		template <class Visitor>
		void VisitMembers(unsigned group, const Visitor& visit) const
		{
			visit(group);
			for (unsigned member : m_Groups[group].m_ExtraMembers)
				visit(member);
		}

		size_t GroupSize(unsigned group) const
		{
			return 1 + m_Groups[group].m_ExtraMembers.size();
		}

		void GetNeighbors(unsigned vertex, std::vector<unsigned>& neighbors, bool keepDuplicates = false) const
		{
			neighbors.clear();
			for (unsigned faceIndex : m_Vertices[vertex].m_Faces)
			{
				const LodFace& face = m_Faces[faceIndex];
				if (!face.m_Alive)
					continue;
				for (unsigned other : face.m_Vertices)
					if (other != vertex)
						neighbors.push_back(other);
			}

			std::sort(neighbors.begin(), neighbors.end());
			if (!keepDuplicates)
				neighbors.erase(std::unique(neighbors.begin(), neighbors.end()), neighbors.end());
		}

		void GetGroupNeighbors(unsigned group, std::vector<unsigned>& neighbors) const
		{
			neighbors.clear();
			VisitMembers(group, [&](unsigned member)
			{
				for (unsigned faceIndex : m_Vertices[member].m_Faces)
				{
					const LodFace& face = m_Faces[faceIndex];
					if (!face.m_Alive)
						continue;
					for (unsigned vertex : face.m_Vertices)
					{
						const unsigned other = m_Vertices[vertex].m_Group;
						if (other != group)
							neighbors.push_back(other);
					}
				}
			});
			std::sort(neighbors.begin(), neighbors.end());
			neighbors.erase(std::unique(neighbors.begin(), neighbors.end()), neighbors.end());
		}

		unsigned KeepGroup(unsigned a, unsigned b) const
		{
			if (m_Groups[a].m_Locked != m_Groups[b].m_Locked)
				return m_Groups[a].m_Locked ? a : b;
			if (m_Groups[a].m_Boundary != m_Groups[b].m_Boundary)
				return m_Groups[a].m_Boundary ? a : b;
			if (m_Groups[a].m_Boundary && GroupSize(a) != GroupSize(b))
				return GroupSize(a) > GroupSize(b) ? a : b;
			return a;
		}

		bool IsFixed(unsigned keep, unsigned remove) const
		{
			return m_Groups[keep].m_Locked || m_Groups[keep].m_Boundary != m_Groups[remove].m_Boundary
				|| GroupSize(keep) != GroupSize(remove);
		}

		bool GetPairs(unsigned a, unsigned b, std::vector<std::pair<unsigned, unsigned>>& pairs) const
		{
			pairs.clear();
			if (GroupSize(a) == 1 && GroupSize(b) == 1)
			{
				pairs.push_back({ a, b });
				return true;
			}

			VisitMembers(a, [&](unsigned member)
			{
				for (unsigned faceIndex : m_Vertices[member].m_Faces)
				{
					const LodFace& face = m_Faces[faceIndex];
					if (!face.m_Alive)
						continue;
					for (unsigned vertex : face.m_Vertices)
						if (m_Vertices[vertex].m_Group == b)
							pairs.push_back({ member, vertex });
				}
			});
			std::sort(pairs.begin(), pairs.end());
			pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
			for (size_t i = 0; i < pairs.size(); ++i)
				for (size_t j = i + 1; j < pairs.size(); ++j)
					if (pairs[i].first == pairs[j].first || pairs[i].second == pairs[j].second)
						return false;
			return !pairs.empty();
		}

		bool MakeCollapse(unsigned a, unsigned b, Collapse& result) const
		{
			if (a > b)
				std::swap(a, b);
			const LodGroup& first = m_Groups[a];
			const LodGroup& second = m_Groups[b];
			if (!first.m_Alive || !second.m_Alive || (first.m_Locked && second.m_Locked))
				return false;
			if ((first.m_Locked && !first.m_Boundary && second.m_Boundary)
				|| (second.m_Locked && !second.m_Boundary && first.m_Boundary))
				return false;

			const unsigned keep = KeepGroup(a, b);
			const unsigned remove = keep == a ? b : a;
			const bool fixed = IsFixed(keep, remove);
			if (GroupSize(a) > 1 || GroupSize(b) > 1)
			{
				std::vector<std::pair<unsigned, unsigned>> pairs;
				if (!GetPairs(a, b, pairs) || pairs.size() != GroupSize(remove)
					|| (!fixed && pairs.size() != GroupSize(keep)))
					return false;
			}

			Quadric quadric{};
			VisitMembers(a, [&](unsigned vertex) { quadric += m_Vertices[vertex].m_Quadric; });
			VisitMembers(b, [&](unsigned vertex) { quadric += m_Vertices[vertex].m_Quadric; });
			const Vector3& firstPosition = m_Vertices[a].m_Position;
			const Vector3& secondPosition = m_Vertices[b].m_Position;
			Vector3 position;
			double cost = DBL_MAX;
			auto consider = [&](const Vector3& point)
			{
				const double error = quadric.Evaluate(point);
				if (error < cost)
				{
					cost = error;
					position = point;
				}
			};

			if (fixed)
				consider(m_Vertices[keep].m_Position);
			else if (first.m_Boundary && second.m_Boundary)
			{
				// Move all copies of a seam vertex together along the edge.
				const Vector3 midpoint = (firstPosition + secondPosition) * 0.5f;
				consider(midpoint);
				consider(firstPosition);
				consider(secondPosition);
				const double q0 = quadric.Evaluate(firstPosition), q1 = quadric.Evaluate(secondPosition);
				const double qm = quadric.Evaluate(midpoint);
				const double quadratic = 2.0 * (q0 + q1 - 2.0 * qm);
				if (quadratic > 1e-20)
				{
					const float t = static_cast<float>(max(0.0, min(1.0, (q0 - q1 + quadratic) / (2.0 * quadratic))));
					consider(firstPosition + (secondPosition - firstPosition) * t);
				}
			}
			else
			{
				const Vector3 midpoint = (firstPosition + secondPosition) * 0.5f;
				consider(midpoint);
				consider(firstPosition);
				consider(secondPosition);

				Vector3 optimal;
				const float edgeLengthSq = (firstPosition - secondPosition).LengthSq();
				if (quadric.OptimalPosition(optimal) && (optimal - midpoint).LengthSq() <= edgeLengthSq * 4.0f)
					consider(optimal);
			}

			if (!std::isfinite(cost) || cost == DBL_MAX)
				return false;
			result = { cost, position, a, b, first.m_Version, second.m_Version };
			return true;
		}

		void RebuildHeap()
		{
			m_Heap.clear();
			std::vector<unsigned> neighbors;
			for (unsigned vertex = 0; vertex < m_Groups.size(); ++vertex)
			{
				if (!m_Groups[vertex].m_Alive)
					continue;
				GetGroupNeighbors(vertex, neighbors);
				for (unsigned neighbor : neighbors)
				{
					Collapse collapse;
					if (neighbor > vertex && MakeCollapse(vertex, neighbor, collapse))
						m_Heap.push_back(collapse);
				}
			}
			std::make_heap(m_Heap.begin(), m_Heap.end(), CollapseOrder{});
			m_LastRebuildTriangles = m_TriangleCount;
		}

		bool FaceRemainsValid(const LodFace& face, unsigned a, unsigned b, const Vector3& position) const
		{
			Vector3 before[3], after[3];
			for (int i = 0; i < 3; ++i)
			{
				const unsigned vertex = face.m_Vertices[i];
				before[i] = m_Vertices[vertex].m_Position;
				after[i] = vertex == a || vertex == b ? position : before[i];
			}

			const Vector3 oldNormal = Vector3::Cross(before[1] - before[0], before[2] - before[0]);
			const Vector3 newNormal = Vector3::Cross(after[1] - after[0], after[2] - after[0]);
			const float oldAreaSq = oldNormal.LengthSq(), newAreaSq = newNormal.LengthSq();
			return newAreaSq > oldAreaSq * 1e-4f
				&& Vector3::Dot(oldNormal, newNormal) > 0.1f * sqrtf(oldAreaSq * newAreaSq);
		}

		bool CanCollapse(unsigned keep, unsigned remove, const Vector3& position, unsigned expectedSharedFaces) const
		{
			// The link condition prevents changes to the mesh topology.
			std::vector<unsigned> keepNeighbors, removeNeighbors;
			GetNeighbors(keep, keepNeighbors);
			GetNeighbors(remove, removeNeighbors);
			unsigned common = 0;
			for (unsigned neighbor : removeNeighbors)
				if (std::binary_search(keepNeighbors.begin(), keepNeighbors.end(), neighbor))
					++common;
			if (common != expectedSharedFaces)
				return false;

			unsigned sharedFaces = 0;
			for (unsigned faceIndex : m_Vertices[remove].m_Faces)
			{
				const LodFace& face = m_Faces[faceIndex];
				if (!face.m_Alive)
					continue;
				if (face.Contains(keep))
				{
					++sharedFaces;
					continue;
				}
				if (!FaceRemainsValid(face, keep, remove, position))
					return false;

				// Collapsing a tetrahedron edge would create duplicate faces.
				unsigned other[2]{}, count = 0;
				for (unsigned vertex : face.m_Vertices)
					if (vertex != remove)
						other[count++] = vertex;
				for (unsigned keepFaceIndex : m_Vertices[keep].m_Faces)
				{
					const LodFace& keepFace = m_Faces[keepFaceIndex];
					if (keepFace.m_Alive && keepFace.Contains(other[0]) && keepFace.Contains(other[1]))
						return false;
				}
			}
			if (sharedFaces != expectedSharedFaces)
				return false;

			for (unsigned faceIndex : m_Vertices[keep].m_Faces)
			{
				const LodFace& face = m_Faces[faceIndex];
				if (face.m_Alive && !face.Contains(remove) && !FaceRemainsValid(face, keep, remove, position))
					return false;
			}
			return true;
		}

		void ApplyVertexCollapse(unsigned keep, unsigned remove, const Vector3& position, bool fixed)
		{
			LodVertex& kept = m_Vertices[keep];
			LodVertex& removed = m_Vertices[remove];
			if (!fixed)
			{
				const Vector3 edge = removed.m_Position - kept.m_Position;
				const float lengthSq = edge.LengthSq();
				const float t = lengthSq > 0.0f
					? max(0.0f, min(1.0f, Vector3::Dot(position - kept.m_Position, edge) / lengthSq)) : 0.0f;
				kept.m_Data = InterpolateVertex(kept.m_Data, removed.m_Data, t, position);
				kept.m_Position = position;
			}
			kept.m_Quadric += removed.m_Quadric;

			for (unsigned faceIndex : removed.m_Faces)
			{
				LodFace& face = m_Faces[faceIndex];
				if (!face.m_Alive)
					continue;
				if (face.Contains(keep))
				{
					face.m_Alive = false;
					--m_TriangleCount;
				}
				else
				{
					for (unsigned& vertex : face.m_Vertices)
						if (vertex == remove)
							vertex = keep;
					kept.m_Faces.push_back(faceIndex);
				}
			}
			kept.m_Faces.erase(std::remove_if(kept.m_Faces.begin(), kept.m_Faces.end(),
				[&](unsigned faceIndex) { return !m_Faces[faceIndex].m_Alive; }), kept.m_Faces.end());
			removed.m_Faces.clear();
			removed.m_Alive = false;
		}

		bool ApplyCollapse(unsigned a, unsigned b, const Vector3& position)
		{
			const unsigned keep = KeepGroup(a, b);
			const unsigned remove = keep == a ? b : a;
			const bool fixed = IsFixed(keep, remove);
			const unsigned sharedFaces = m_Groups[a].m_Boundary && m_Groups[b].m_Boundary ? 1 : 2;
			std::vector<std::pair<unsigned, unsigned>> pairs;
			if (!GetPairs(keep, remove, pairs) || pairs.size() != GroupSize(remove)
				|| (!fixed && pairs.size() != GroupSize(keep)))
				return false;

			for (const auto& pair : pairs)
				if (!CanCollapse(pair.first, pair.second, position, sharedFaces))
					return false;
			for (const auto& pair : pairs)
				ApplyVertexCollapse(pair.first, pair.second, position, fixed);

			++m_Groups[keep].m_Version;
			++m_Groups[remove].m_Version;
			m_Groups[remove].m_Alive = false;
			--m_ActiveGroups;
			std::vector<unsigned> neighbors;
			GetGroupNeighbors(keep, neighbors);
			for (unsigned neighbor : neighbors)
			{
				Collapse collapse;
				if (MakeCollapse(keep, neighbor, collapse))
				{
					m_Heap.push_back(collapse);
					std::push_heap(m_Heap.begin(), m_Heap.end(), CollapseOrder{});
				}
			}
			return true;
		}

	public:
		explicit QuadricSimplifier(const MODEL& source) : m_Source(source) {}

		bool Initialize()
		{
			if (!m_Source.VertexArray || !m_Source.IndexArray || !m_Source.SubsetArray || !m_Source.VertexNum)
				return false;

			m_Vertices.resize(m_Source.VertexNum);
			m_Groups.resize(m_Source.VertexNum);
			for (unsigned i = 0; i < m_Source.VertexNum; ++i)
			{
				m_Vertices[i].m_Data = m_Source.VertexArray[i];
				m_Vertices[i].m_Position = m_Source.VertexArray[i].Position;
			}

			m_Faces.reserve(m_Source.IndexNum / 3);
			for (unsigned subset = 0; subset < m_Source.SubsetNum; ++subset)
			{
				const MODEL_SUBSET& group = m_Source.SubsetArray[subset];
				if (group.StartIndex > m_Source.IndexNum || group.IndexNum > m_Source.IndexNum - group.StartIndex || group.IndexNum % 3)
					return false;
				for (unsigned i = group.StartIndex; i < group.StartIndex + group.IndexNum; i += 3)
				{
					LodFace face;
					face.m_Subset = subset;
					for (int corner = 0; corner < 3; ++corner)
					{
						face.m_Vertices[corner] = m_Source.IndexArray[i + corner];
						if (face.m_Vertices[corner] >= m_Vertices.size())
							return false;
					}

					const Vector3 a = m_Vertices[face.m_Vertices[0]].m_Position;
					const Vector3 b = m_Vertices[face.m_Vertices[1]].m_Position;
					const Vector3 c = m_Vertices[face.m_Vertices[2]].m_Position;
					Vector3 normal = Vector3::Cross(b - a, c - a);
					const float area = normal.Length();
					if (!(area > 1e-10f))
						continue;
					normal /= area;
					const double distance = -Vector3::Dot(normal, a);
					const unsigned faceIndex = static_cast<unsigned>(m_Faces.size());
					m_Faces.push_back(face);
					for (unsigned vertex : face.m_Vertices)
					{
						m_Vertices[vertex].m_Faces.push_back(faceIndex);
						m_Vertices[vertex].m_Quadric.AddPlane(normal, distance, area);
					}
				}
			}

			m_TriangleCount = m_InitialTriangles = m_Faces.size();
			if (!m_TriangleCount)
				return false;

			{
				// Group split vertices at the same position so seam collapses stay synchronized.
				std::unordered_map<uint64_t, unsigned> positions;
				positions.reserve(m_Source.VertexNum);
				for (unsigned i = 0; i < m_Source.VertexNum; ++i)
				{
					if (m_Vertices[i].m_Faces.empty())
						continue;
					const CompPosition& position = m_Source.VertexArray[i].Position;
					const uint64_t key = uint64_t(static_cast<unsigned short>(position.X))
						| (uint64_t(static_cast<unsigned short>(position.Y)) << 16)
						| (uint64_t(static_cast<unsigned short>(position.Z)) << 32);
					const auto entry = positions.emplace(key, i);
					const unsigned group = entry.first->second;
					m_Vertices[i].m_Group = group;
					if (entry.second)
					{
						m_Groups[group].m_Alive = true;
						++m_ActiveGroups;
					}
					else
						m_Groups[group].m_ExtraMembers.push_back(i);
				}
			}

			// Constrain open edges and lock nonmanifold and material junctions.
			std::vector<unsigned> neighbors;
			for (unsigned vertex = 0; vertex < m_Vertices.size(); ++vertex)
			{
				const auto& faces = m_Vertices[vertex].m_Faces;
				if (faces.empty())
					continue;
				LodGroup& group = m_Groups[m_Vertices[vertex].m_Group];
				const unsigned subset = m_Faces[faces.front()].m_Subset;
				for (unsigned faceIndex : faces)
					if (m_Faces[faceIndex].m_Subset != subset)
						group.m_Locked = true;

				GetNeighbors(vertex, neighbors, true);
				for (size_t first = 0; first < neighbors.size();)
				{
					size_t end = first + 1;
					while (end < neighbors.size() && neighbors[end] == neighbors[first])
						++end;
					const unsigned neighbor = neighbors[first];
					if (end - first == 1)
					{
						m_Vertices[vertex].m_Boundary = true;
						group.m_Boundary = true;
						if (vertex < neighbor)
						{
							for (unsigned faceIndex : faces)
							{
								const LodFace& face = m_Faces[faceIndex];
								if (!face.Contains(neighbor))
									continue;
								const Vector3 a = m_Vertices[face.m_Vertices[0]].m_Position;
								const Vector3 b = m_Vertices[face.m_Vertices[1]].m_Position;
								const Vector3 c = m_Vertices[face.m_Vertices[2]].m_Position;
								const Vector3 edge = m_Vertices[neighbor].m_Position - m_Vertices[vertex].m_Position;
								Vector3 normal = Vector3::Cross(edge, Vector3::Cross(b - a, c - a));
								const float length = normal.Length();
								if (length > 0.0f)
								{
									normal /= length;
									const double distance = -Vector3::Dot(normal, m_Vertices[vertex].m_Position);
									const double weight = 10.0 * edge.LengthSq();
									m_Vertices[vertex].m_Quadric.AddPlane(normal, distance, weight);
									m_Vertices[neighbor].m_Quadric.AddPlane(normal, distance, weight);
								}
								break;
							}
						}
					}
					else if (end - first > 2)
						group.m_Locked = true;
					first = end;
				}
			}
			for (unsigned group = 0; group < m_Groups.size(); ++group)
			{
				if (!m_Groups[group].m_Alive || m_Groups[group].m_ExtraMembers.empty())
					continue;
				VisitMembers(group, [&](unsigned member)
				{
					if (!m_Vertices[member].m_Boundary)
						m_Groups[group].m_Locked = true;
				});
			}
			RebuildHeap();
			return true;
		}

		size_t TriangleCount() const { return m_TriangleCount; }
		size_t InitialTriangles() const { return m_InitialTriangles; }

		void ReduceTo(size_t target)
		{
			while (m_TriangleCount > target)
			{
				if (m_Heap.empty())
				{
					if (m_LastRebuildTriangles == m_TriangleCount)
						break;
					RebuildHeap();
					continue;
				}

				std::pop_heap(m_Heap.begin(), m_Heap.end(), CollapseOrder{});
				const Collapse collapse = m_Heap.back();
				m_Heap.pop_back();
				const LodGroup& a = m_Groups[collapse.m_A];
				const LodGroup& b = m_Groups[collapse.m_B];
				if (!a.m_Alive || !b.m_Alive || a.m_Version != collapse.m_VersionA || b.m_Version != collapse.m_VersionB)
					continue;

				ApplyCollapse(collapse.m_A, collapse.m_B, collapse.m_Position);

				// Discard stale heap entries before they grow without bound.
				if (m_Heap.size() > max(size_t(10000), m_ActiveGroups * 8))
					RebuildHeap();
			}
		}

		bool Save(const std::function<bool(const MODEL&)>& saveLevel) const
		{
			std::vector<VERTEX_3D> vertices;
			std::vector<unsigned> indices;
			std::vector<unsigned> remap(m_Vertices.size(), UINT_MAX);
			std::vector<MODEL_SUBSET> subsets(m_Source.SubsetArray, m_Source.SubsetArray + m_Source.SubsetNum);
			size_t faceIndex = 0;
			for (unsigned subset = 0; subset < subsets.size(); ++subset)
			{
				subsets[subset].StartIndex = static_cast<unsigned>(indices.size());
				while (faceIndex < m_Faces.size() && m_Faces[faceIndex].m_Subset == subset)
				{
					const LodFace& face = m_Faces[faceIndex++];
					if (!face.m_Alive)
						continue;
					for (unsigned vertex : face.m_Vertices)
					{
						if (remap[vertex] == UINT_MAX)
						{
							remap[vertex] = static_cast<unsigned>(vertices.size());
							VERTEX_3D data = m_Vertices[vertex].m_Data;
							data.Position = m_Vertices[vertex].m_Position;
							vertices.push_back(data);
						}
						indices.push_back(remap[vertex]);
					}
				}
				subsets[subset].IndexNum = static_cast<unsigned>(indices.size()) - subsets[subset].StartIndex;
			}

			MODEL model{};
			model.VertexArray = vertices.data();
			model.VertexNum = static_cast<unsigned>(vertices.size());
			model.IndexArray = indices.data();
			model.IndexNum = static_cast<unsigned>(indices.size());
			model.SubsetArray = subsets.data();
			model.SubsetNum = static_cast<unsigned>(subsets.size());
			return model.IndexNum != 0 && saveLevel(model);
		}
	};
}

bool BuildQuadricLods(const MODEL& source, int lastLevel,
	const std::function<bool(int, const MODEL&)>& saveLevel)
{
	auto simplifier = std::make_unique<QuadricSimplifier>(source);
	if (!simplifier->Initialize())
		return false;
	std::vector<LodSnapshot> snapshots(lastLevel);
	for (int level = 1; level <= lastLevel; ++level)
	{
		const size_t target = max(size_t(1), simplifier->InitialTriangles() >> level);
		simplifier->ReduceTo(target);
		if (simplifier->TriangleCount() > target)
		{
			// Distribute the remaining detail across levels when topology limits reduction.
			const size_t minimum = simplifier->TriangleCount();
			const size_t initial = simplifier->InitialTriangles();
			snapshots.clear();
			snapshots.resize(lastLevel);
			simplifier.reset();
			simplifier = std::make_unique<QuadricSimplifier>(source);
			if (!simplifier->Initialize())
				return false;
			for (int index = 1; index <= lastLevel; ++index)
			{
				const double fraction = static_cast<double>(index) / lastLevel;
				const size_t adaptiveTarget = max(size_t(1), static_cast<size_t>(
					ceil(initial * pow(static_cast<double>(minimum) / initial, fraction))));
				simplifier->ReduceTo(adaptiveTarget);
				if (!simplifier->Save([&](const MODEL& model) { return snapshots[index - 1].Capture(model); }))
					return false;
			}
			break;
		}
		if (!simplifier->Save([&](const MODEL& model) { return snapshots[level - 1].Capture(model); }))
			return false;
	}
	simplifier.reset();
	for (int level = 1; level <= lastLevel; ++level)
		if (!snapshots[level - 1].Save(level, saveLevel))
			return false;
	return true;
}
