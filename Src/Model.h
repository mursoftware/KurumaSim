#pragma once

#include <atomic>
#include <array>
#include <memory>

#include "RenderManager.h"
#include "AutoPlay.h"
#include "RoadSurface.h"






struct SUBSET_MATERIAL
{
	char						Name[256];
	MATERIAL					Material;

	std::unique_ptr<TEXTURE>	TextureBaseColor;
	std::unique_ptr<TEXTURE>	TextureSubColor;
};

struct DrawRange
{
    unsigned first, count;
    Vector3 lower, upper;
    bool Visible(const Matrix44& clip, const Vector3* cameraPosition = nullptr, float modelScale = 1.0f) const;
};

struct SUBSET
{
    std::vector<DrawRange> ranges;
    bool isGrass = false;
	char			Name[256];
	unsigned int	StartIndex;
	unsigned int	IndexNum;
	SUBSET_MATERIAL	Material;
	std::unique_ptr<CONSTANT_BUFFER>	ConstantBuffer;

};




struct MODEL_SUBSET_MATERIAL
{
	char						Name[256];
	MATERIAL					Material;

	char						TextureNameBaseColor[256];
	char						TextureNameSubColor[256];
};

struct MODEL_SUBSET
{
	char					Name[256];
	unsigned int			StartIndex;
	unsigned int			IndexNum;
	MODEL_SUBSET_MATERIAL	Material;
};

struct MODEL
{
	VERTEX_3D		*VertexArray;
	unsigned int	VertexNum;

	unsigned int	*IndexArray;
	unsigned int	IndexNum;

	MODEL_SUBSET	*SubsetArray;
	unsigned int	SubsetNum;
};





struct BaldwinWeberTransform
{
	Vector4 m_U{};
	Vector4 m_V{};
	// The W row uses COLLISION_FACE::Normal for its xyz components.
	float m_WOffset{};
	float m_Tolerance{};
	float m_MaxPointScale{};
};

struct COLLISION_FACE
{
	Vector3			Position[3];
	Vector3			Normal;
	BaldwinWeberTransform m_BaldwinWeber{};
	RoadSurface Surface = RoadSurface::Asphalt;
	int				CellMinX;
	int				CellMinZ;
	int				CellMaxX;
	int				CellMaxZ;
};

struct COLLISION_RAY_CANDIDATE
{
	const COLLISION_FACE* Face;
	float PlaneDistance;
};







class Model
{
private:

	std::string		m_FileName;
	std::atomic<bool>	m_Loaded{false};
	bool			m_Collision{};
	bool			m_AO{};
	bool			m_CourseAORequested{};
	bool			m_CourseAOEncoded{};



	ComPtr<ID3D12Resource>	m_VertexBuffer;
	ComPtr<ID3D12Resource>	m_IndexBuffer;
	ComPtr<ID3D12Resource>	m_ReversedIndexBuffer;
	unsigned int	m_VertexNum{};
	unsigned int	m_IndexNum{};


	std::vector<SUBSET>			m_SubsetArray;


	float m_Size{};
	Vector2 m_CarAoXRange{};
	DWORD m_CarAoBakeVersion{};

	float m_BBMinX{};
	float m_BBMaxX{};
	float m_BBMinZ{};
	float m_BBMaxZ{};

	int m_CollisionDevideX{};
	int m_CollisionDevideZ{};

	std::vector<unsigned int>		*m_CollisionFace{};
	std::vector<COLLISION_FACE>		m_CollisionFaceList;

	std::vector<Vector3>			m_PositionList;
	std::vector<RACING_LINE_POINT>	 m_RacingLine;
	std::vector<std::array<Vector3, 3>> m_RoadTriangles;

	template <class Visitor>
	bool VisitCollisionFaces(Vector3 lower, Vector3 upper, const Visitor& visit) const;



	static std::string GetMaterialPath(const std::string& source);
	static bool IsObjBinCurrent(const std::string& source, const std::string& binary);

	void LoadObj( const char *FileName, MODEL *Model );
	void LoadMaterial( const char *FileName, MODEL_SUBSET_MATERIAL **MaterialArray, unsigned int *MaterialNum );

	ID3D12Resource* GetReversedIndexBuffer();
	void LoadObjBin(const char* FileName, MODEL* Model);
	void SaveObjBin(const char* FileName, MODEL* Model);
	bool LoadCourseData(MODEL& model, const std::string& originalBinary);
	void StartLoad(const char* fileName, int priority, bool collision, bool ao, bool courseAO);

public:

	~Model();
	static std::shared_ptr<Model> LoadShared(const char* fileName, int priority, bool ao);
	static bool EnsureCarLods(const std::string& sourceFileName);
	static void LoadCarLods(const std::string& baseName, std::shared_ptr<Model> (&models)[5],
		int firstPriority, int otherPriority);


	void Draw(bool OverridTexture =false, std::unordered_map<std::string, MATERIAL>* OverridMaterial =nullptr, const Matrix44* clip = nullptr, const Vector3* grassCameraPosition = nullptr, float grassModelScale = 1.0f, bool drawGrass = true, bool reverseWinding = false);
	void DrawNonIndex(bool OverrideTexture, std::unordered_map<std::string, MATERIAL>* OverridMaterial = nullptr);
	void DrawMirrorSurfaces();

	void Load(const char *FileName, int Priority= THREAD_PRIORITY_NORMAL, bool Collision=false, bool AO = false);
	void LoadThread();
	void LoadCourse(const char* fileName, int priority);
	bool HasCourseAmbientOcclusion() const { return m_CourseAOEncoded; }


	bool IsLoaded() { return m_Loaded; }


	bool RayHitCheck(Vector3 position, Vector3 direction, Vector3* hitPosition, Vector3* hitNormal);
	void PrepareRayFaceCache(Vector3 position, float radius, std::vector<const COLLISION_FACE*>& faces) const;
	void PrepareRayCandidates(Vector3 position, float radius, std::vector<COLLISION_RAY_CANDIDATE>& candidates) const;
	void PrepareRayCandidates(Vector3 position, float radius, const std::vector<const COLLISION_FACE*>& faces,
		std::vector<COLLISION_RAY_CANDIDATE>& candidates) const;
	static bool RayHitCheck(Vector3 position, Vector3 direction, const std::vector<COLLISION_RAY_CANDIDATE>& candidates,
		Vector3* hitPosition, Vector3* hitNormal, RoadSurface* surface = nullptr);


	std::vector<Vector3>* GetPositionList() { return &m_PositionList; }
	const std::vector<RACING_LINE_POINT>& GetRacingLine() const { return m_RacingLine; }
	const std::vector<std::array<Vector3, 3>>& GetRoadTriangles() const { return m_RoadTriangles; }


	float GetSize() { return m_Size; }
	Vector2 GetCarAoXRange() const { return m_CarAoXRange; }
	bool HasUncorrectedTireAo() const
	{
		return m_CarAoBakeVersion >= 3 && (m_CarAoBakeVersion < 8 || m_CarAoBakeVersion >= 11);
	}
};
