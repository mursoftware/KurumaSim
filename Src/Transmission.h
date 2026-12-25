#pragma once


#include "DriveTrain.h"


class Transmission : public DriveTrain
{
private:

	int			m_Gear{};
	int			m_GearCount{};
	float		m_GearRatio{};
	static constexpr int MaxForwardGears = 8;
	float		m_GearRatioMap[MaxForwardGears + 1]{};
	float		m_GearRatioFinal{};



public:


	void Load(const char* FileName, const char* PartName);
	void DrawDebug();

	int GetGear() { return m_Gear; }
	void SetGear(int gear);
	int GetGearCount() { return m_GearCount; }
	float GetGearRatio() { return m_GearRatio; }
	float GetForwardRatio(int gear) const { return m_GearRatioMap[gear] * m_GearRatioFinal; }


	float GetOutputTorque1() override;
	float GetInputAngularSpeed1() override;

};
