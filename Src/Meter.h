#pragma once

#include <atomic>

struct TEXTURE;




class Meter
{
private:

	std::unique_ptr<TEXTURE>	m_PanleTexture;
	std::unique_ptr<TEXTURE>	m_NeedleTexture;
	std::unique_ptr<TEXTURE>	m_NumberTexture;
	std::unique_ptr<TEXTURE>	m_GearTexture;
	std::unique_ptr<TEXTURE>	m_AssistTexture;

	// Columns are B, N, 1-8. Rows are MT and AT.
	static constexpr int GearDisplayColumns = 10;
	static constexpr int GearDisplayRows = 2;
	static constexpr int GearDisplayCellCount = GearDisplayColumns * GearDisplayRows;
	std::atomic<int> m_GearDisplayState{ 1 };

	struct Indicator
	{
		bool Enabled{};
		float HoldTime{};
	};
	Indicator m_AssistIndicators[3]{};
	std::atomic<unsigned int> m_AssistDisplayState{};

	float						m_RPM{};
	float						m_Speed{};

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
	const TEXTURE* GetNumberTexture() const { return m_NumberTexture.get(); }


	void SetRPM(float RPM) { m_RPM = RPM; };
	void SetSpeed(float Speed) { m_Speed = Speed; };
	void SetGear(int gear, bool automatic, bool clutchDisengaged)
	{
		const int column = gear >= -1 && gear <= GearDisplayColumns - 2 ? gear + 1 : 1;
		const int displayIndex = column + (automatic ? GearDisplayColumns : 0);
		m_GearDisplayState.store(displayIndex + (!automatic && clutchDisengaged ? GearDisplayCellCount : 0));
	}

};

