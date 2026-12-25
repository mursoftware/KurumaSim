#pragma once

#include "DriveTrain.h"

class TorqueConverter : public DriveTrain
{
public:
	struct Impulses
	{
		float Input{};
		float Output{};
	};

	void Load(const char* fileName, const char* partName);
	void Reset();
	void SetLockupTarget(bool locked) { m_LockupTarget = locked; }
	void UpdateLockup(float dt);
	Impulses Solve(float dt, float engineInertia, float drivenInverseInertia, float torqueScale = 1.0f);
	void DrawDebug();

	float GetLockup() const { return m_Lockup; }
	float GetSpeedRatio() const { return m_SpeedRatio; }
	float GetInputTorque1() override { return -m_InputTorque; }
	float GetOutputTorque1() override { return m_OutputTorque; }

private:
	float m_CapacityFactor = 90.0f; // rpm / sqrt(Nm)
	float m_StallTorqueRatio = 1.8f;
	float m_CouplingRatio = 0.85f;
	float m_LockupMaxTorque = 900.0f;
	float m_Lockup{};
	bool m_LockupTarget{};
	float m_SpeedRatio{};
	float m_InputTorque{};
	float m_OutputTorque{};
};
