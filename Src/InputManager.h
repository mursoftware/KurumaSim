#pragma once

#include <atomic>
#include <deque>
#include <mutex>






class InputManager
{

private:
	static InputManager* m_Instance;

	std::mutex m_KeyboardMutex;
	std::mutex m_UIInputMutex;
	std::deque<POINT> m_PendingLeftClicks;
	std::deque<POINT> m_GameLeftClicks;
	POINT m_UIFrameClick{};
	POINT m_GameLeftClick{};
	bool m_HasUIFrameClick{};
	bool m_HasGameLeftClick{};
	std::atomic<bool> m_UIKeyboardCaptured{false};
	BYTE m_MessageKeyState[256]{};
	BYTE m_OldKeyState[256]{};
	BYTE m_KeyState[256]{};

	POINT m_OldMousePosition{};
	POINT m_MousePosition{};


	Vector2 m_AxisLeft;
	Vector2 m_AxisRight;
	float	m_TriggerLeft{};
	float	m_TriggerRight{};
	bool	m_Button[12]{};
	bool	m_ButtonOld[12]{};



	float	m_Torque{};
	int		m_TorqueCount{};

	float	m_TorqueAverage{};
	float	m_TorqureRatio{};

public:
	static InputManager* GetInstance() { return m_Instance; }

	InputManager();
	~InputManager();

	void CaptureKeyboardState();
	void QueueLeftClick(POINT position);
	bool BeginUIFrame(POINT& click);
	void EndUIFrame(bool mouseCaptured, bool keyboardCaptured);
	bool IsUIKeyboardCaptured() const { return m_UIKeyboardCaptured.load(); }
	bool GetGameLeftClick(POINT& position) const;
	void Update();
	void DrawDebug();

	bool GetKeyPress(BYTE KeyCode);
	bool GetKeyTrigger(BYTE KeyCode);

	POINT GetMouseMove();

	void SetTorque(float Torque);


	Vector2 GetAxisLeft() { return m_AxisLeft; }
	Vector2 GetAxisRight() { return m_AxisRight; }
	float GetTriggerLeft() { return m_TriggerLeft; }
	float GetTriggerRight() { return m_TriggerRight; }
	bool GetButtonPress(int index) { return m_Button[index]; }
	bool GetButtonTrigger(int index) { return (m_Button[index] && !m_ButtonOld[index]); }
	bool GetButtonRelease(int index) { return (!m_Button[index] && m_ButtonOld[index]); }

};

