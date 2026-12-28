#pragma once

#include "GameObject.h"
#include "Model.h"


class Field : public GameObject
{
private:
	bool m_Tsukuba{};

	Model			m_Model;

	float			m_Fog{};
	Vector2			m_LightRotation{};
	float			m_LightTemperature{};
	float			m_LightIntensity{};
	float			m_Time{};
	float			m_CloudDensity{};
	float			m_CloudHeight{};


	std::unique_ptr<TEXTURE>	m_ShadowTexture;


public:
	Field();
	~Field();

	void Load(int Index);
	void Load(int Index, bool tsukuba);
	bool IsTsukuba() const { return m_Tsukuba; }

	void Update(float dt);
	void DrawDepth(class Camera* DrawCamera, bool shadow = false);
	void DrawLighting();
	struct RacingGuide
	{
		float Start = -1.0f;
		unsigned Colors[8]{};
		unsigned Points[104]{};
	};
	void Draw(class Camera* DrawCamera, bool capture = false, const RacingGuide* guide = nullptr);
	void DrawDebug();

	bool RayHitCheck(Vector3 position, Vector3 direction, Vector3* hitPosition, Vector3* hitNormal);



	Model* GetModel() { return &m_Model; }




	Vector3 GetLightDirection();
};

