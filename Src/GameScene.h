#pragma once

#include "Scene.h"
#include "LapTimer.h"




class GameScene : public Scene
{
private:

	class CarCamera* m_CarCamera{};
	class EnvCamera* m_EnvCamera[6]{};
	class ShadowCamera* m_ShadowCamera[3]{};

	class Sky*		m_Sky{};
	class Field*	m_Field{};
	class Car*		m_Car{};
	class SmokeManager* m_SmokeManager{};

	LapTimer		m_Timer{};
	bool			m_Replay{};
	bool			m_RacingLineVisible = true;
	bool			m_SoundEnabled;

public:

	explicit GameScene(bool soundEnabled = true);
	~GameScene();

	void Load();
	int RunTelemetry(const wchar_t* path, int seconds, int hz, bool automatic = false, int assists = 7, int profile = 0, int throttlePercent = 100);

	void Update() override;
	void DrawEnvStatic(int Index) override;
	void DrawEnv(int Index) override;
	void DrawDepth(int Index) override;
	void DrawZPrePass() override;
	void Draw() override;
	void DrawShrink() override;
	void DrawUI() override;


};

