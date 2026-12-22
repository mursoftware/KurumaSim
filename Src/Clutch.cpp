

#include "Pch.h"
//#include "Common.h"
#include "Setting.h"
#include "Clutch.h"



void Clutch::Load(const char * FileName, const char * PartName)
{
	m_ClutchMaxTorque = GetPrivateProfileFloat(PartName, "TORQUE", FileName);
}





float Clutch::Solve(float dt, float engineInertia, float drivenInverseInertia)
{
	const float capacity = GetCapacity();
	m_RequiredTorque = 0.0f;
	m_OutputTorque1 = 0.0f;
	if (drivenInverseInertia > 0.0f && capacity > 0.0f)
	{
		// Solve after external loads, using equal and opposite impulses.
		const float slip = m_InputDriveTrain1->GetOutputAngularSpeed1()
			- m_OutputDriveTrain1->GetInputAngularSpeed1();
		m_RequiredTorque = slip / (dt * (1.0f / engineInertia + drivenInverseInertia));
		m_OutputTorque1 = max(-capacity, min(m_RequiredTorque, capacity));
	}
	m_InputTorque1 = -m_OutputTorque1;
	return m_OutputTorque1 * dt;
}


void Clutch::DrawDebug()
{
	if (ImGui::CollapsingHeader("Clutch"))
	{
		char buf[64]{};

		// Read the actual shaft speeds after the physics step has applied the impulse.
		constexpr float rpmPerRadPerSec = 30.0f / PI;
		const float engineSpeed = m_InputDriveTrain1->GetOutputAngularSpeed1();
		const float drivenSpeed = m_OutputDriveTrain1->GetInputAngularSpeed1();

		sprintf(buf, "Clutch input %.1f rpm", engineSpeed * rpmPerRadPerSec);
		ImGui::ProgressBar(engineSpeed / 1000.0f, ImVec2(0, 16), buf);

		sprintf(buf, "Clutch output %.1f rpm", drivenSpeed * rpmPerRadPerSec);
		ImGui::ProgressBar(drivenSpeed / 1000.0f, ImVec2(0, 16), buf);

		sprintf(buf, "Clutch %.2f", m_Clutch);
		ImGui::ProgressBar(m_Clutch, ImVec2(0, 16), buf);

		ImGui::SliderFloat("ClutchTorqueMax", &m_ClutchMaxTorque, 0.0f, 1000.0f, "%.0f Nm");

		sprintf(buf, "ClutchTorque %.0f Nm", m_OutputTorque1);
		ImGui::ProgressBar(m_OutputTorque1 / 2000.0f + 0.5f, ImVec2(0, 16), buf);
	}
}




float Clutch::GetInputTorque1()
{
	return m_InputTorque1;
}

float Clutch::GetOutputTorque1()
{
	return m_OutputTorque1;
}

