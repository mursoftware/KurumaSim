#pragma once

#include "Camera.h"

struct OBJECT_CONSTANT;

class ShadowCamera : public Camera
{
private:
	int m_Index{};
	Vector3 m_LightDirection{ 0.0f, 1.0f, 0.0f };
	Vector4 m_CascadePlane{};
	float m_HalfHeight{};
	float m_NormalizedBias{};
	float m_NearFade{};

public:
	ShadowCamera();

	void PreDraw() override;
	void Draw() override;
	void DrawDebug() override;

	void SetIndex(int index) { m_Index = index; }
	void SetLightDirection(Vector3 direction) { m_LightDirection = direction; }

	// Map 0 contains the player's car. Maps 1 and 2 contain the field and rivals.
	static void SetShaderConstants(OBJECT_CONSTANT& constant, ShadowCamera* const* cameras);
};
