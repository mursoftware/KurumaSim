#include "Pch.h"
#include "Setting.h"
#include "TorqueConverter.h"

void TorqueConverter::Load(const char* fileName, const char* partName)
{
	const float capacity = GetPrivateProfileFloat(partName, "CAPACITY_FACTOR", fileName);
	const float stall = GetPrivateProfileFloat(partName, "STALL_TORQUE_RATIO", fileName);
	const float coupling = GetPrivateProfileFloat(partName, "COUPLING_RATIO", fileName);
	const float lockup = GetPrivateProfileFloat(partName, "LOCKUP_TORQUE", fileName);
	if (capacity > 0.0f) m_CapacityFactor = capacity;
	if (stall >= 1.0f) m_StallTorqueRatio = stall;
	if (coupling > 0.0f && coupling < 1.0f) m_CouplingRatio = coupling;
	if (lockup > 0.0f) m_LockupMaxTorque = lockup;
}

void TorqueConverter::Reset()
{
	m_Lockup = m_SpeedRatio = m_InputTorque = m_OutputTorque = 0.0f;
	m_LockupTarget = false;
}

void TorqueConverter::UpdateLockup(float dt)
{
	// Release faster than engagement during a shift.
	m_Lockup = max(0.0f, min(1.0f, m_Lockup + (m_LockupTarget ? 5.0f : -15.0f) * dt));
}

TorqueConverter::Impulses TorqueConverter::Solve(float dt, float engineInertia,
	float drivenInverseInertia, float torqueScale)
{
	m_InputTorque = m_OutputTorque = m_SpeedRatio = 0.0f;
	if (dt <= 0.0f || engineInertia <= 0.0f || drivenInverseInertia <= 0.0f)
		return {};

	const float pump = m_InputDriveTrain1->GetOutputAngularSpeed1();
	const float turbine = m_OutputDriveTrain1->GetInputAngularSpeed1();
	const float slip = pump - turbine;
	m_SpeedRatio = pump > 0.001f ? max(0.0f, min(1.0f, turbine / pump)) : 1.0f;
	const float inverseEngineInertia = 1.0f / engineInertia;
	const float scale = max(0.0f, min(1.0f, torqueScale));

	float torqueRatio = 1.0f;
	float fluidInput = 0.0f;
	if (slip > 0.0f)
	{
		const float rpm = max(0.0f, pump * 30.0f / PI);
		const float multiplication = max(0.0f, 1.0f - m_SpeedRatio / m_CouplingRatio);
		torqueRatio = 1.0f + (m_StallTorqueRatio - 1.0f) * multiplication;
		const float coupling = min(1.0f, (1.0f - m_SpeedRatio) / (1.0f - m_CouplingRatio));
		const float pumpTorque = (rpm / m_CapacityFactor) * (rpm / m_CapacityFactor) * coupling;
		const float limit = slip / (inverseEngineInertia + torqueRatio * drivenInverseInertia);
		fluidInput = min(limit, pumpTorque * dt * (1.0f - m_Lockup) * scale);
	}
	else if (slip < 0.0f)
	{
		// On overrun the fluid coupling transfers torque back to the engine.
		const float limit = slip / (inverseEngineInertia + drivenInverseInertia);
		fluidInput = max(limit, slip * 5.0f * dt * (1.0f - m_Lockup) * scale);
	}

	const float fluidOutput = fluidInput * torqueRatio;
	const float remainingSlip = slip - fluidInput * inverseEngineInertia - fluidOutput * drivenInverseInertia;
	const float lockRequired = remainingSlip / (inverseEngineInertia + drivenInverseInertia);
	const float lockLimit = m_LockupMaxTorque * m_Lockup * dt * scale;
	const float lockImpulse = max(-lockLimit, min(lockRequired, lockLimit));
	const Impulses result{ fluidInput + lockImpulse, fluidOutput + lockImpulse };
	m_InputTorque = result.Input / dt;
	m_OutputTorque = result.Output / dt;
	return result;
}

void TorqueConverter::DrawDebug()
{
	if (ImGui::CollapsingHeader("Torque converter"))
	{
		ImGui::Text("SpeedRatio %.3f  Lockup %.0f%%", m_SpeedRatio, m_Lockup * 100.0f);
		ImGui::Text("Pump %.1f Nm  Turbine %.1f Nm", m_InputTorque, m_OutputTorque);
		ImGui::SliderFloat("CapacityFactor", &m_CapacityFactor, 40.0f, 200.0f, "%.1f");
		ImGui::SliderFloat("StallTorque ratio", &m_StallTorqueRatio, 1.0f, 3.0f, "%.2f");
		ImGui::SliderFloat("CouplingRatio", &m_CouplingRatio, 0.5f, 0.98f, "%.2f");
		ImGui::SliderFloat("LockupTorque", &m_LockupMaxTorque, 100.0f, 1500.0f, "%.0f Nm");
	}
}
