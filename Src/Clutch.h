#pragma once


#include "DriveTrain.h"


class Clutch : public DriveTrain
{
private:

	float		m_Clutch{};
	float		m_ClutchMaxTorque{};
	float		m_RequiredTorque{};

	float		m_InputTorque1{};
	float		m_OutputTorque1{};

public:

	void Load(const char* FileName, const char* PartName);
	float Solve(float dt, float engineInertia, float drivenInverseInertia);
	void DrawDebug();
	void Reset() { m_Clutch = m_RequiredTorque = m_InputTorque1 = m_OutputTorque1 = 0.0f; }

	void SetClutch(float Clutch) { m_Clutch = Clutch; }
	float GetCapacity() const { return m_ClutchMaxTorque * m_Clutch; }
	float GetRequiredTorque() const { return m_RequiredTorque; }


	float GetInputTorque1() override;
	float GetOutputTorque1() override;
};

