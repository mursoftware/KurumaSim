#pragma once

#include <atomic>




class Meter
{
private:

	std::unique_ptr<TEXTURE>	m_PanleTexture;
	std::unique_ptr<TEXTURE>	m_NeedleTexture;
	std::unique_ptr<TEXTURE>	m_NumberTexture;
	std::unique_ptr<TEXTURE>	m_AssistTexture;

	struct Indicator
	{
		bool Enabled{};
		float HoldTime{};
	};
	Indicator m_AssistIndicators[3]{};
	std::atomic<unsigned int> m_AssistDisplayState{};

	float						m_RPM{};
	float						m_Speed{};
	int							m_Gear{};

public:
	struct AssistStatus
	{
		bool Enabled{};
		bool Active{};
		bool AllowHold = true;
	};
	Meter();
	~Meter();


	void Update(float dt, AssistStatus abs, AssistStatus tcs, AssistStatus esc);
	void DrawUI();


	void SetRPM(float RPM) { m_RPM = RPM; };
	void SetSpeed(float Speed) { m_Speed = Speed; };
	void SetGear(int Gear) { m_Gear = Gear; };

};

