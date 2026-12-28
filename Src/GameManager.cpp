#include "Pch.h"
#include "Main.h"
#include "UI.h"
#include <chrono>

#include "GameManager.h"
#include "GameScene.h"
#include "CarSelectScene.h"


GameManager* GameManager::m_Instance{};





GameManager::GameManager(bool batch)
{
	m_Instance = this;
	if (batch) return;



	//m_RenderManger.ResourceCommandBegin();

	if (capturePath)
	{
		SetScene<GameScene>();
		m_Scene->Update();
		StartDraw();
		return;
	}
	SetScene<CarSelectScene>();

	//m_RenderManger.ResourceCommandEnd();

	StartDraw();
	try
	{
		m_UpdateThread = std::thread(&GameManager::RunUpdate, this);
	}
	catch (...)
	{
		WaitDraw();
		throw;
	}
}




GameManager::~GameManager()
{
	m_RunningUpdate = false;
	if (m_UpdateThread.joinable()) m_UpdateThread.join();
	WaitDraw();
}




void GameManager::StartDraw()
{
	m_RunningDraw = true;
	m_DrawThread = std::thread(&GameManager::Draw, this);
}




void GameManager::WaitDraw()
{
	m_RunningDraw = false;

	if (m_DrawThread.joinable()) m_DrawThread.join();
	m_RenderManger.WaitGPU();
}




void GameManager::UpdateFade()
{

	float dt = 1.0f / 60.0f / 10.0f;

	if (m_Fade == 1)
	{

		if (m_FadeTime > 0.5f)
		{
			WaitDraw();
			m_Scene = std::move(m_NextScene);
			m_Scene->Load();
			m_FrameIndex = 0;
			StartDraw();

			m_FadeTime = 0.5f;
			m_Fade = -1;

			//return;
		}

		m_FadeTime += dt;

	}
	else if (m_Fade == -1)
	{
		m_FadeTime -= dt;

		if (m_FadeTime < 0.0f)
		{
			m_FadeTime = 0.0f;
			m_Fade = 0;
			m_Scene->OnEnter();
		}

	}

}





void GameManager::DrawFade()
{
	//フェード描画
	const float opacity = m_FadeOpacity.load();
	if (opacity > 0.0f)
	{
		m_RenderManger.SetPipelineState("Ui");

		m_RenderManger.SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 0, 0);
		m_RenderManger.DrawSprite(
			Vector3(0.0f, 0.0f, 1.0f),
			Vector3((float)m_RenderManger.GetBackBufferWidth(), (float)m_RenderManger.GetBackBufferHeight(), 1.0f),
			Vector3(0.0f, 0.0f, 0.0f),
			Vector4(0.0f, 0.0f, 0.0f, opacity));

	}

}






void GameManager::RunUpdate()
{
	SetThreadDescription(GetCurrentThread(), L"UpdateThread");


	//SetPriorityClass(GetCurrentProcess(),REALTIME_PRIORITY_CLASS);
	//SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_TIME_CRITICAL);
	SetThreadAffinityMask(GetCurrentThread(),1ULL << 0);



	using Clock = std::chrono::steady_clock;
	const auto interval = std::chrono::nanoseconds(1000000000 / 600);
	HANDLE timer = CreateWaitableTimerEx(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
		TIMER_MODIFY_STATE | SYNCHRONIZE);
	auto next = Clock::now() + interval;
	while (m_RunningUpdate)
	{
		const auto now = Clock::now();
		if (now < next)
		{
			LARGE_INTEGER due{};
			due.QuadPart = -1 - std::chrono::duration_cast<std::chrono::nanoseconds>(next - now).count() / 100;
			if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
				WaitForSingleObject(timer, INFINITE);
			else
				std::this_thread::yield();
			continue;
		}

		next = now + interval;
		Update();
	}
	if (timer)
		CloseHandle(timer);
}

void GameManager::Update()
{

	{
		std::lock_guard<std::mutex> lock(m_UpdateMutex);

		const auto start = std::chrono::steady_clock::now();
		m_InputManager.Update();
		const auto inputEnd = std::chrono::steady_clock::now();
		m_Scene->Update();

		const std::chrono::duration<float, std::milli> elapsed = std::chrono::steady_clock::now() - start;

		{
			std::lock_guard<std::mutex> lock(m_UpdateTimeMutex);
			const int capacity = static_cast<int>(m_UpdateTimes.samples.size());
			const std::chrono::duration<float, std::milli> inputTime = inputEnd - start;
			m_UpdateTimes.inputMs[m_UpdateTimes.next] = inputTime.count();
			m_UpdateTimes.samples[m_UpdateTimes.next] = elapsed.count();
			m_UpdateTimes.next = (m_UpdateTimes.next + 1) % capacity;
			if (m_UpdateTimes.count < capacity)
				++m_UpdateTimes.count;
		}

	}


	UpdateFade();
	m_FadeOpacity = m_FadeTime * 2.0f;

}

GameManager::UpdateTimeHistory GameManager::GetUpdateTimes() const
{
	std::lock_guard<std::mutex> lock(m_UpdateTimeMutex);
	return m_UpdateTimes;
}




void GameManager::Draw()
{
	SetThreadDescription(GetCurrentThread(), L"DrawThread");


	//SetPriorityClass(GetCurrentProcess(),REALTIME_PRIORITY_CLASS);
	//SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_TIME_CRITICAL);
	SetThreadAffinityMask(GetCurrentThread(), 1ULL << 1);



	while (m_RunningDraw)
	{

		{




			{
				std::lock_guard<std::mutex> lock(m_UpdateMutex);


				m_Scene->PreDraw();
			}





			{
				//std::lock_guard<std::mutex> lock(m_CommandMutex);



				m_RenderManger.PreDraw(!capturePath && m_Scene->GetDebugVisible());


				m_RenderManger.StartCommandTime("Total");


				m_RenderManger.StartCommandTime("ShadowMap");

				{
					m_RenderManger.DrawDepthBegin(0);
					m_Scene->DrawDepth(0);
					m_RenderManger.DrawDepthEnd(0);
				}

				for (int i = 1; i < 3; i++)
				{
					//int i = m_FrameIndex % 2 + 1;
					m_RenderManger.DrawDepthBegin(i);
					m_Scene->DrawDepth(i);
					m_RenderManger.DrawDepthEnd(i);
				}

				m_RenderManger.EndCommandTime("ShadowMap");





				//if(m_FrameIndex < 60)
				{
					m_RenderManger.StartCommandTime("EnvMapStatic");
					//for (int i = 0; i < 6; i++)
					{
						//if (m_FrameIndex % 2 == i % 2)
						{
							int i = m_FrameIndex % 6;
							m_RenderManger.DrawEnvStaticBegin(i);
							m_Scene->DrawEnvStatic(i);
							m_RenderManger.DrawEnvStaticEnd(i);
						}
					}
					m_RenderManger.EndCommandTime("EnvMapStatic");


					m_RenderManger.StartCommandTime("IBLStatic");
					m_RenderManger.DrawIBLStatic();
					m_RenderManger.EndCommandTime("IBLStatic");
				}



				{
					m_RenderManger.StartCommandTime("EnvMap");
					for (int i = 0; i < 6; i++)
					{
						if (m_FrameIndex % 2 == i % 2)
						{
							m_RenderManger.DrawEnvBegin(i);
							m_Scene->DrawEnv(i);
							m_RenderManger.DrawEnvEnd(i);
						}
					}
					m_RenderManger.EndCommandTime("EnvMap");




					m_RenderManger.StartCommandTime("IBL");
					m_RenderManger.DrawIBL();
					m_RenderManger.EndCommandTime("IBL");
				}

				
				//m_RenderManger.DrawIBLStatic();

				if (m_Scene->HasPlanarReflection())
				{
					m_RenderManger.StartCommandTime("PlanarReflection");
					m_RenderManger.DrawPlanarReflectionBegin();
					m_Scene->DrawPlanarReflection();
					m_RenderManger.DrawPlanarReflectionEnd();
					m_RenderManger.EndCommandTime("PlanarReflection");
				}

				if (m_Scene->HasRearView())
				{
					m_RenderManger.StartCommandTime("RearView");
					m_RenderManger.DrawRearViewBegin();
					m_Scene->DrawRearView();
					m_RenderManger.DrawRearViewEnd();
					m_RenderManger.EndCommandTime("RearView");
				}


#if 0
				m_RenderManger.StartCommandTime("ZPrePass");
				m_RenderManger.DrawZPrePassBegin();
				m_Scene->DrawZPrePass();
				m_RenderManger.DrawZPrePassEnd();
				m_RenderManger.EndCommandTime("ZPrePass");

#endif

				m_RenderManger.StartCommandTime("Scene");
				m_RenderManger.DrawBegin();
				m_Scene->Draw();
				m_RenderManger.DrawEnd();
				m_RenderManger.EndCommandTime("Scene");


				m_RenderManger.StartCommandTime("AntiAliasing");
				m_RenderManger.DrawAntiAliasing();
				m_RenderManger.EndCommandTime("AntiAliasing");


				m_RenderManger.StartCommandTime("ShrinkBlur");
				m_RenderManger.DrawShrinkBlur();
				m_RenderManger.EndCommandTime("ShrinkBlur");

				m_RenderManger.StartCommandTime("Bloom");
				m_RenderManger.DrawBloom();
				m_RenderManger.EndCommandTime("Bloom");


				m_RenderManger.StartCommandTime("Shrink");
				m_RenderManger.DrawShrinkBegin();
				m_Scene->DrawShrink();
				m_RenderManger.DrawShrinkEnd();
				m_RenderManger.EndCommandTime("Shrink");


				m_RenderManger.StartCommandTime("Post");
				m_RenderManger.DrawPost();
				m_RenderManger.EndCommandTime("Post");


				m_RenderManger.EndCommandTime("Total");

				if (!capturePath)
				{
					UI& ui = UI::Get();
					ui.Begin(m_RenderManger.GetBackBufferWidth(), m_RenderManger.GetBackBufferHeight());
					m_Scene->DrawUI();
					ui.End();
					DrawFade();
					if (m_Scene->GetDebugVisible()) m_InputManager.DrawDebug();
				}
				// Warm up environment faces, shadows and temporal history.
				const bool save = capturePath && m_FrameIndex == 31;
				m_RenderManger.DrawUI(!capturePath && m_Scene->GetDebugVisible(), save);
				if (save)
				{
					PostMessage(GetWindow(), WM_CLOSE, 0, 0);
					return;
				}




			}


			m_FrameIndex++;


		}


	}



}


