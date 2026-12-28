#pragma once
#include "RigidBody.h"
#include "DriveTrain.h"
#include "Model.h"
#include "TireBrushGrip.h"



struct TIRE_BRUSH
{
	Vector3		Position;
	bool		Hit{};
	Vector3		HitPosition;
	Vector3		HitNormal;
	Vector3		Displacement;

	float		dx{};
};




class TireRB : public RigidBody, public DriveTrain
{
private:

	RigidBody*	m_BodyRB{};
	float		m_Radius{};
	float		m_Width{};


	static const int	BRUSHES_PER_ROW = 100;
	static const int	BRUSH_ROW_COUNT = 5;
	TIRE_BRUSH	m_Brush[BRUSH_ROW_COUNT * BRUSHES_PER_ROW];
	std::vector<const COLLISION_FACE*> m_RayFaceCache;
	std::vector<COLLISION_RAY_CANDIDATE> m_RayCandidates;

	float		m_FrictionEnergy{};
	Vector3		m_FrictionPosition{};
	bool		m_Grounded{};
	float		m_GripLoad{};
	float		m_GripLateralForce{};
	std::array<float, RoadSurfaceCount> m_SurfaceLoads{};
	std::array<TireBrushGrip::Profile, RoadSurfaceCount> m_GripProfiles;

	float		m_ScaleX{};

	std::shared_ptr<Model> m_Model[5];

	Matrix44	m_WorldMatrix;
	Matrix44	m_OldWorldMatrix;

	Vector3		m_BrushSpringRatio;//(N/m)
	float		m_BrushDamping{};
	float		m_BrushDampingMax{};
	float		m_BrushStaticFrictionRatio{};
	float		m_BrushDynamicFrictionRatio{};

	//std::unique_ptr<TEXTURE>	m_ShadowTexture;


public:
	static Matrix44 GetModelTransform(Matrix44 tireMatrix, float scaleX);

	void SetBodyRB(RigidBody* BodyRB) { m_BodyRB = BodyRB; }
	void Load(const char * FileName, const char * PartName, float ScaleX);
	void InitBursh();
	void TranslateForCollision(Vector3 offset);
	void Update(float dt, float differentialTorque);
	void ApplyDriveImpulse(float impulse);
	float GetSpinInertia() const { return m_Inertia.X; }
	void DrawDebug(const char* DebugName);
	void PreDraw();
	void Draw(class Camera* DrawCamera, int LodLevel = 2);
	bool IsLodLoaded(int level) const { return level >= 0 && level < 5 && m_Model[level] && m_Model[level]->IsLoaded(); }


	float GetFrictionEnergy() const { return m_FrictionEnergy; }
	Vector3 GetFrictionPosition() const { return m_FrictionPosition; }
	bool IsGrounded() const { return m_Grounded; }
	float GetGripLoad() const { return m_GripLoad; }
	TireBrushGrip::SlipTargets GetSlipTargets() const;

	bool RayHitCheck(Vector3 facePosition, Vector3 faceNormal, Vector3 position, Vector3 direction, Vector3* hitPosition, Vector3* hitNormal);

	float GetRadius() { return m_Radius; }

	float GetInputAngularSpeed1() override { return m_AngularVelocity.X; }


	//TEXTURE* GetShadowTexture() { return m_ShadowTexture.get(); }

};
