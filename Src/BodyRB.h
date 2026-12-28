#pragma once
#include "RigidBody.h"
#include "Model.h"

struct HITPOSITION
{
	Vector3 Position;
	Vector3 OldPosition;
};


class BodyRB : public RigidBody
{
private:

	Vector3		m_Size;
	Vector3		m_Offset;
	float		m_CD{};
	float		m_ShadowSize{};
	float		m_AirDensity{};
	float		m_Slipstream{};
	float		m_AirFoeceLen{};
	float		m_DownForceLenF{};
	float		m_DownForceLenR{};
	float		m_DownForceRatioF{};
	float		m_DownForceRatioR{};
	bool		m_BrakeLamp{};

	bool		m_Visible{};
	std::shared_ptr<Model> m_Model[5];
	Model		m_PointModel;

	Matrix44	m_WorldMatrix;
	Matrix44	m_OldWorldMatrix;

	std::unique_ptr<TEXTURE>	m_ShadowTexture;


	MATERIAL	m_Material{};


	HITPOSITION m_HitPositions[12];
	int m_ContactCount{};


	std::unordered_map<std::string, MATERIAL> m_OverridMaterial;



public:

	void Load(const char* FileName, const char* PartName);

	void Update(float dt);
	void PreDraw();
	void Draw(class Camera* DrawCamera, int LodLevel=2, const Matrix44* rearViewProjection=nullptr, Vector3 driver=Vector3());
	void DrawDebug();
	bool IsLodLoaded(int level) const { return level >= 0 && level < 5 && m_Model[level] && m_Model[level]->IsLoaded(); }

	void SetPaintMaterial(const MATERIAL& paint) { m_Material = paint; }
	void SetPaintColor(Vector3 color, float metallic, float roughness)
	{
		m_Material.BaseColor = Vector4(color.X, color.Y, color.Z, 1.0f);
		m_Material.BaseMetallic = metallic;
		m_Material.BaseRoughness = roughness;
	}
	void SetBrakeLamp(bool BrakeLamp) { m_BrakeLamp = BrakeLamp; }
	void SetSlipstream(float strength) { m_Slipstream = strength; }
	float GetSlipstream() const { return m_Slipstream; }
	int GetContactCount() const { return m_ContactCount; }
	Vector3 GetCollisionSize() const { return m_Size; }
	Vector3 GetCollisionOffset() const { return m_Offset; }
	void TranslateForCollision(Vector3 offset)
	{
		Translate(offset);
		for (HITPOSITION& hit : m_HitPositions) hit.OldPosition += offset;
	}

	
	TEXTURE* GetShadowTexture() { return m_ShadowTexture.get(); }
};
