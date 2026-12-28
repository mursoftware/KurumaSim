#pragma once


#include "Model.h"


class Brake
{
private:
	float m_MaxTorque{};
	float m_Ratio{};
	float m_TorqueLen{};
	bool m_MirrorX{};

	class BodyRB* m_Body{};
	class TireRB* m_Tire{};


	std::shared_ptr<Model> m_Model[5];

	Matrix44	m_WorldMatrix;
	Matrix44	m_OldWorldMatrix;

	float		m_LockRotation{};

public:
	static Matrix44 GetMountTransform(Matrix44 tireMatrix);

	void SetRigidBody(BodyRB* Body, TireRB* Tire, bool mirrorX)
	{
		m_Body = Body;
		m_Tire = Tire;
		m_MirrorX = mirrorX;
	}

	void Load(const char* FileName, const char* PartName);
	void Update(float dt);
	void PreDraw();
	void Draw(class Camera* DrawCamera, int LodLevel = 2);
	bool IsLodLoaded(int level) const { return level >= 0 && level < 5 && m_Model[level] && m_Model[level]->IsLoaded(); }
	void DrawDebug(const char* DebugName);

	void SetRatio(float Ratio) {m_Ratio = Ratio;}


};

