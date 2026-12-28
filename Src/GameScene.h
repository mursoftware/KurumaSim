#pragma once

#include "Scene.h"
#include "LapTimer.h"
#include "TrafficAvoidance.h"
#include "Map.h"
#include "RaceProgress.h"
#include "DriveSelection.h"
#include <atomic>




class GameScene : public Scene
{
public:
	static constexpr int RivalCount = 2;
	static_assert(Map::VehicleCount == RivalCount + 1, "Map vehicle count must include the player and rivals");
	enum class TrafficTest { Normal, BrakeCheck, LateBrakeCheck, Rejoin, PassCheck };

private:
private:

	class CarCamera* m_CarCamera{};
	Matrix44 m_RearViewProjection{};
	class EnvCamera* m_EnvCamera[6]{};
	class ShadowCamera* m_ShadowCamera[3]{};

	class Sky*		m_Sky{};
	class Field*	m_Field{};
	class Car* m_Car{};
	class Car* m_Rivals[RivalCount]{};
	Map m_Map;
	std::array<RaceProgress, Map::VehicleCount> m_RaceProgress{};
	std::atomic<bool> m_MapVisible{ true };
	bool m_RivalsEnabled = true;
	DriveSelection m_Selection{};
	bool m_HasSelection{};
	TrafficAvoidance m_Traffic;
	float m_TrafficCountdown{};
	std::array<TrafficCommand, TrafficAvoidance::VehicleCount> m_TrafficCommands{};
	std::array<unsigned long long, 3> m_TrafficContactTicks{};
	std::array<float, 3> m_TrafficMinClearance{ 1000, 1000, 1000 };
	bool m_MeasureTrafficClearance{};
	void PlaceStartingGrid();
	void PlaceRivals();
	void UpdateTraffic(float dt);
	void UpdateSlipstreams();
	void UpdateRivals(float dt);
	void ResolveVehicleCollisions();
	void UpdateMap();
	class SmokeManager* m_SmokeManager{};

	LapTimer		m_Timer{};
	bool			m_Replay{};
	bool			m_RacingLineVisible = true;
	bool			m_SoundEnabled;

public:
	class Car* GetRival(int index) const
	{
		return m_RivalsEnabled && index >= 0 && index < RivalCount ? m_Rivals[index] : nullptr;
	}


	explicit GameScene(bool soundEnabled = true, bool rivalsEnabled = true);
	explicit GameScene(const DriveSelection& selection);
	~GameScene();

	void Load();
	int RunTelemetry(const wchar_t* path, int seconds, int hz, bool automatic = false, int assists = 7, int profile = 0, int throttlePercent = 100, int physicsHz = 600, TrafficTest trafficTest = TrafficTest::Normal);

	void Update() override;
	void PreDraw() override;
	void DrawEnvStatic(int Index) override;
	void DrawEnv(int Index) override;
	bool HasRearView() const override;
	void DrawRearView() override;
	void DrawDepth(int Index) override;
	void DrawZPrePass() override;
	void Draw() override;
	void DrawShrink() override;
	void DrawUI() override;


};

