#pragma once

#include <array>
#include <atomic>
#include "InputManager.h"
#include "RenderManager.h"
#include "SoundManager.h"
#include "Scene.h"
#include <utility>


class GameManager
{
public:
	struct UpdateTimeHistory
	{
		std::array<float, 180> samples{};
		std::array<float, 180> inputMs{};
		int count{};
		int next{};
	};

private:
	UpdateTimeHistory m_UpdateTimes;
	mutable std::mutex m_UpdateTimeMutex;
	static GameManager* m_Instance;

	InputManager m_InputManager;
	RenderManager m_RenderManger;
	SoundManager m_SoundManager;





	std::unique_ptr<Scene> m_Scene;
	std::unique_ptr<Scene> m_NextScene;


	int m_DrawCount{};


	int m_Fade{};
	float m_FadeTime{};



	std::thread m_UpdateThread;
	std::thread m_DrawThread;

	std::atomic<bool> m_RunningUpdate{true};
	std::atomic<bool> m_RunningDraw{false};
	std::atomic<float> m_FadeOpacity{0.0f};

	std::mutex m_FileMutex;
	std::mutex m_UpdateMutex;
	//std::mutex m_CommandMutex;



	std::atomic<unsigned long> m_FrameIndex{0};



	void RunUpdate();
	void Update();
	void Draw();
	void UpdateFade();
	void DrawFade();
	void StartDraw();
	void WaitDraw();

public:
	static GameManager* GetInstance() { return m_Instance; }

	explicit GameManager(bool batch = false);
	~GameManager();


	UpdateTimeHistory GetUpdateTimes() const;



	template <class T, class... Args>
	T* SetScene(Args&&... args)
	{
		m_Scene = std::make_unique<T>(std::forward<Args>(args)...);
		m_Scene->Load();
		m_Scene->OnEnter();

		return (T*)m_Scene.get();
	}


	template <class T, class... Args>
	T* FadeScene(Args&&... args)
	{
		if (m_Fade != 0)
			return nullptr;

		m_NextScene = std::make_unique<T>(std::forward<Args>(args)...);

		m_Fade = 1;
		m_FadeTime = 0.0f;


		return (T*)m_NextScene.get();
	}



	Scene* GetScene() { return m_Scene.get(); }
	//std::mutex* GetCommandMutex() { return &m_CommandMutex; }
	std::mutex* GetFileMutex() { return &m_FileMutex; }

	unsigned long GetFrameIndex() { return m_FrameIndex; }

};

