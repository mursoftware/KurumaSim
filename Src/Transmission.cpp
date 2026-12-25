

#include "Pch.h"
//#include "Common.h"
#include "Transmission.h"
#include "Setting.h"




void Transmission::Load(const char * FileName, const char * PartName)
{

	m_GearCount = max(0, min(MaxForwardGears, GetPrivateProfileInt(PartName, "GEAR_COUNT", 0, FileName)));

	m_GearRatioMap[0] = GetPrivateProfileFloat(PartName, "GEAR_R", FileName);
	for (int gear = 1; gear <= MaxForwardGears; ++gear)
	{
		m_GearRatioMap[gear] = 0.0f;
		if (gear <= m_GearCount)
		{
			const std::string key = "GEAR_" + std::to_string(gear);
			m_GearRatioMap[gear] = GetPrivateProfileFloat(PartName, key.c_str(), FileName);
		}
	}

	m_GearRatioFinal = GetPrivateProfileFloat(PartName, "GEAR_F", FileName);

}





void Transmission::SetGear(int gear)
{
	m_Gear = gear < -1 || gear > m_GearCount ? 0 : gear;
	gear = m_Gear;
	m_GearRatio = gear == 0 ? 0.0f : GetForwardRatio(gear == -1 ? 0 : gear);
}


void Transmission::DrawDebug()
{
	if (ImGui::CollapsingHeader("Transmission"))
	{
		char buf[32];
		sprintf(buf, "Gear %d", m_Gear);
		ImGui::LabelText("", buf);
		sprintf(buf, "GearRatio %.2f", m_GearRatio);
		ImGui::LabelText("", buf);
	}

}




float Transmission::GetOutputTorque1()
{
	float inputTorque1 = m_InputDriveTrain1->GetOutputTorque1();
	float outputTorque1 = 0.0f;

	if (m_Gear != 0)
	{
		outputTorque1 = inputTorque1 * m_GearRatio;
	}

	return outputTorque1;
}

float Transmission::GetInputAngularSpeed1()
{
	return m_OutputDriveTrain1->GetInputAngularSpeed1() * m_GearRatio;
}
