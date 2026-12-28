
#include "Pch.h"
#include <cfloat>
#include <climits>
#include "InputManager.h"

#include "GameManager.h"
#include "RigidBody.h"
#include "Car.h"
#include "DrivingAssists.h"
#include "AutoPlay.h"
#include "Field.h"
#include "CarCamera.h"
#include "RenderManager.h"
#include "SmokeManager.h"
//#include "Enemy.h"

#include "Setting.h"


namespace
{
	float PedalInput(float value, float deadZone)
	{
		return fmaxf(0.0f, fminf(1.0f, (value - deadZone) / (1.0f - deadZone)));
	}

	float ReadAccelerator(InputManager& input)
	{
		const float stickDeadZone = static_cast<float>(XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE) / SHRT_MAX;
		const float triggerDeadZone = static_cast<float>(XINPUT_GAMEPAD_TRIGGER_THRESHOLD) / 255.0f;
		const float stick = PedalInput(input.GetAxisRight().Y, stickDeadZone);
		const float trigger = PedalInput(input.GetTriggerRight(), triggerDeadZone);
		const float keyboard = input.GetKeyPress(VK_UP) ? 1.0f : 0.0f;
		return fminf(1.0f, stick + trigger + keyboard);
	}
}

std::vector<INPUT_STATE>		Car::m_InputHistory;
std::vector<float> Car::m_GridThrottleHistory;



Car::Car(bool soundEnable, bool engineOnly, const std::string& carId)
	: m_SoundEnable(soundEnable), m_EngineOnly(engineOnly)
{




	{
		std::string path;
		path = "Asset\\Car\\" + carId + "\\data.ini";
		m_CarDataPath = path;



		m_DriverPosition = GetPrivateProfileVector3("BODY", "CAMERA_POSITON", path.c_str());		


		m_BodyRB.Load(path.c_str(), "BODY");
		const int paintCount = min(32, max(0,
			static_cast<int>(GetPrivateProfileIntA("BODY", "COLOR_COUNT", 0, path.c_str()))));
		for (int i = 0; i < paintCount; ++i)
		{
			char key[32]{};
			char value[256]{};
			sprintf_s(key, "COLOR_%02d", i);
			GetPrivateProfileStringA("BODY", key, "", value, sizeof(value), path.c_str());

			char name[64]{};
			BodyPaintOption paint{};
			if (sscanf_s(value, "%63[^,],%f,%f,%f,%f,%f",
				name, static_cast<unsigned>(sizeof(name)),
				&paint.Color.X, &paint.Color.Y, &paint.Color.Z, &paint.Metallic, &paint.Roughness) != 6)
				continue;

			paint.Name = name;
			m_BodyPaintOptions.push_back(std::move(paint));
		}
		m_Engine.Load(path.c_str(), "ENGINE");
		m_Clutch.Load(path.c_str(), "CLUTCH");
		m_TorqueConverter.Load(path.c_str(), "TORQUE_CONVERTER");
		m_Transmission.Load(path.c_str(), "TRANSMISSION");

		m_DifferentialCenter.Load(path.c_str(), "DIFFERENTIAL_CENTER");
		m_DifferentialFront.Load(path.c_str(), "DIFFERENTIAL_FRONT");
		m_DifferentialRear.Load(path.c_str(), "DIFFERENTIAL_REAR");

		m_TireFLRB.Load(path.c_str(), "TIRE_FRONT", -1.0f);
		m_TireFRRB.Load(path.c_str(), "TIRE_FRONT", 1.0f);
		m_TireRLRB.Load(path.c_str(), "TIRE_REAR", -1.0f);
		m_TireRRRB.Load(path.c_str(), "TIRE_REAR", 1.0f);

		m_BrakeFL.Load(path.c_str(), "BRAKE_FRONT");
		m_BrakeFR.Load(path.c_str(), "BRAKE_FRONT");
		m_BrakeRL.Load(path.c_str(), "BRAKE_REAR");
		m_BrakeRR.Load(path.c_str(), "BRAKE_REAR");

		m_SuspensionFL.Load(path.c_str(), "SUSPENSION_FRONT", -1.0f);
		m_SuspensionFR.Load(path.c_str(), "SUSPENSION_FRONT", 1.0f);
		m_SuspensionRL.Load(path.c_str(), "SUSPENSION_REAR", -1.0f);
		m_SuspensionRR.Load(path.c_str(), "SUSPENSION_REAR", 1.0f);



		m_Engine.SetDrivetrain(nullptr, nullptr, &m_Clutch, nullptr);
		m_Clutch.SetDrivetrain(&m_Engine, nullptr, &m_Transmission, nullptr);
		m_TorqueConverter.SetDrivetrain(&m_Engine, nullptr, &m_Transmission, nullptr);
		m_Transmission.SetDrivetrain(&m_Clutch, nullptr, &m_DifferentialCenter, nullptr);


		m_DifferentialCenter.SetDrivetrain(&m_Transmission, nullptr, &m_DifferentialFront, &m_DifferentialRear);
		m_DifferentialFront.SetDrivetrain(&m_DifferentialCenter, nullptr, &m_TireFLRB, &m_TireFRRB);
		m_DifferentialRear.SetDrivetrain(nullptr, &m_DifferentialCenter, &m_TireRLRB, &m_TireRRRB);


		m_TireFLRB.SetDrivetrain(&m_DifferentialFront, nullptr, nullptr, nullptr);
		m_TireFRRB.SetDrivetrain(nullptr, &m_DifferentialFront, nullptr, nullptr);

		m_TireRLRB.SetDrivetrain(&m_DifferentialRear, nullptr, nullptr, nullptr);
		m_TireRRRB.SetDrivetrain(nullptr, &m_DifferentialRear, nullptr, nullptr);


		m_BrakeFL.SetRigidBody(&m_BodyRB, &m_TireFLRB, false);
		m_BrakeFR.SetRigidBody(&m_BodyRB, &m_TireFRRB, true);

		m_BrakeRL.SetRigidBody(&m_BodyRB, &m_TireRLRB, false);
		m_BrakeRR.SetRigidBody(&m_BodyRB, &m_TireRRRB, true);


		m_SuspensionFL.SetRigidBody(&m_BodyRB, &m_TireFLRB, &m_SuspensionFR);
		m_SuspensionFR.SetRigidBody(&m_BodyRB, &m_TireFRRB, &m_SuspensionFL);

		m_SuspensionRL.SetRigidBody(&m_BodyRB, &m_TireRLRB, &m_SuspensionRR);
		m_SuspensionRR.SetRigidBody(&m_BodyRB, &m_TireRRRB, &m_SuspensionRL);

	}







	{


		m_TireFLRB.SetBodyRB(&m_BodyRB);

		m_TireFRRB.SetBodyRB(&m_BodyRB);

		m_TireRLRB.SetBodyRB(&m_BodyRB);

		m_TireRRRB.SetBodyRB(&m_BodyRB);
		InitPositionRotation(Vector3(0.0f, 0.0f, 0.0f), 0.0f);
	}



	{
		m_ClutchRatio = 1.0f;
		m_LodBias = 1;
	}


	if(m_SoundEnable)
	{			
		SoundManager* soundManager = SoundManager::GetInstance();

		if (!m_EngineOnly)
		{
			m_SoundIndexEngineNoise = soundManager->Play("sound\\noise.wav", true, 0.0f);
			m_SoundIndexEngineRedNoise = soundManager->Play("sound\\rednoise.wav", true, 0.0f);
			m_SoundIndexGear = soundManager->Play("sound\\gear.wav", true, 0.0f);
			m_SoundIndexBrake = soundManager->Play("sound\\brake.wav", true, 0.0f);
		}

		m_EngineSound.Initialize(soundManager->GetXAudio(), soundManager->GetOutputChannels());
		if (m_EngineOnly) m_EngineSound.SetVolume(0.0f);
		m_SoundInitialized = true;
	}

}



Car::~Car()
{
	if (m_SoundInitialized)
	{
		SoundManager* soundManager = SoundManager::GetInstance();

		if (!m_EngineOnly)
		{
			soundManager->Stop("sound\\noise.wav", m_SoundIndexEngineNoise);
			soundManager->Stop("sound\\rednoise.wav", m_SoundIndexEngineRedNoise);
			soundManager->Stop("sound\\gear.wav", m_SoundIndexGear);
			soundManager->Stop("sound\\brake.wav", m_SoundIndexBrake);
		}

		m_EngineSound.Uninitialize();
	}

}

bool Car::SetBodyColor(int index)
{
	if (index < 0 || static_cast<size_t>(index) >= m_BodyPaintOptions.size()) return false;
	const BodyPaintOption& paint = m_BodyPaintOptions[static_cast<size_t>(index)];
	m_BodyRB.SetPaintColor(paint.Color, paint.Metallic, paint.Roughness);
	return true;
}


void Car::InitPositionRotation(Vector3 Position, float Rotation, Field* Ground)
{
	m_AutoLineIndex = -1;
	m_LaneOffset = m_RequestedLaneOffset = 0;
	m_DriverThrottle = 0;
	m_TcsActive = false;
	m_TcsThrottleLimit = 1.0f;
	m_TcsIntegral = 0.0f;
	for (float& scale : m_AbsBrakeScale)
		scale = 1.0f;
	m_EscBrakeWheel = -1;
	m_EscBrakeApplied = 0.0f;
	m_EscBrakeScale = 1.0f;
	m_EscTargetYawRate = 0.0f;
	m_EscYawRate = 0.0f;
	m_AutoShiftCooldown = 0;
	m_AutoUpshiftPending = false;
	m_DownshiftTime = 0;
	for (float& energy : m_SmokeEnergy)
		energy = 0.0f;
	m_SmokeElapsed = 0.0;
	m_SkidPower = 0.0f;
	const Quaternion rotation = Quaternion::RotationAxis(Vector3(0.0f, Rotation, 0.0f));
	auto initPose = [&](Vector3 position)
	{
		m_BodyRB.Init(position, rotation);
		m_SuspensionFL.InitTirePose();
		m_SuspensionFR.InitTirePose();
		m_SuspensionRL.InitTirePose();
		m_SuspensionRR.InitTirePose();
	};
	initPose(Position);

	TireRB* const tires[] = { &m_TireFLRB, &m_TireFRRB, &m_TireRLRB, &m_TireRRRB };
	if (Ground)
	{
		float lift = 0.0f;
		for (TireRB* tire : tires)
		{
			const Vector3 center = tire->GetPosition();
			const float radius = tire->GetRadius();
			Vector3 hit, normal;
			if (Ground->RayHitCheck(center + Vector3(0.0f, radius, 0.0f),
				Vector3(0.0f, -2.0f * radius, 0.0f), &hit, &normal) && normal.Y > 0.5f)
				lift = max(lift, hit.Y + radius - center.Y);
		}
		if (lift > 0.0f)
			initPose(Position + Vector3(0.0f, lift, 0.0f));
	}
	for (TireRB* tire : tires)
		tire->InitBursh();
	m_Frame = 0;
}




void Car::TranslateForCollision(Vector3 offset)
{
	m_BodyRB.TranslateForCollision(offset);
	m_TireFLRB.TranslateForCollision(offset);
	m_TireFRRB.TranslateForCollision(offset);
	m_TireRLRB.TranslateForCollision(offset);
	m_TireRRRB.TranslateForCollision(offset);
	m_SuspensionFL.TranslateForCollision(offset);
	m_SuspensionFR.TranslateForCollision(offset);
	m_SuspensionRL.TranslateForCollision(offset);
	m_SuspensionRR.TranslateForCollision(offset);
}

void Car::SetReplay(bool Replay)
{ 
	m_Replay = Replay;
	m_ReplayFrame = 0;
	m_GridReplayFrame = 0;

	if (!m_Replay)
	{
		m_InputHistory.clear();
		m_GridThrottleHistory.clear();
	}
}


void Car::SetAudioPaused(bool paused)
{
	if (!m_SoundInitialized) return;
	if (paused)
	{
		m_AudioWasPlaying = m_EngineSound.IsPlaying();
		m_EngineSound.SetPlaying(false);
		if (!m_EngineOnly)
		{
			SoundManager* sounds = SoundManager::GetInstance();
			sounds->SetVolume("sound\\noise.wav", m_SoundIndexEngineNoise, 0.0f);
			sounds->SetVolume("sound\\rednoise.wav", m_SoundIndexEngineRedNoise, 0.0f);
			sounds->SetVolume("sound\\gear.wav", m_SoundIndexGear, 0.0f);
			sounds->SetVolume("sound\\brake.wav", m_SoundIndexBrake, 0.0f);
		}
	}
	else
		m_EngineSound.SetPlaying(m_AudioWasPlaying);
}

void Car::SetTransmissionMode(bool automatic)
{
	const int oldGear = m_Transmission.GetGear();
	const float oldRatio = m_Transmission.GetGearRatio();
	m_Transmission.Load(m_CarDataPath.c_str(), automatic ? "TRANSMISSION_AT" : "TRANSMISSION");
	DriveTrain* const coupling = automatic ? static_cast<DriveTrain*>(&m_TorqueConverter) : &m_Clutch;
	m_Engine.SetDrivetrain(nullptr, nullptr, coupling, nullptr);
	m_Transmission.SetDrivetrain(coupling, nullptr, &m_DifferentialCenter, nullptr);

	int gear = oldGear < 0 ? -1 : 0;
	if (oldGear > 0)
	{
		float bestError = FLT_MAX;
		for (int candidate = 1; candidate <= m_Transmission.GetGearCount(); ++candidate)
		{
			const float error = fabsf(m_Transmission.GetForwardRatio(candidate) - oldRatio);
			if (error < bestError) { bestError = error; gear = candidate; }
		}
	}
	else if (automatic && oldGear == 0)
		gear = 1;
	m_Transmission.SetGear(gear);
	m_Clutch.Reset();
	m_TorqueConverter.Reset();
	m_ClutchRatio = automatic ? 1.0f : 0.0f;
	m_MtShiftClutchActive = false;
	m_ShitUp = m_ShitDown = m_AutoUpshiftPending = false;
	m_DownshiftTime = 0.0f;
	m_AutoShiftCooldown = 0;
	m_AtShiftElapsed = m_AtShiftDuration = m_AtShiftCooldown = 0.0f;
	m_AtTargetGear = 0;
	m_AtTorqueScale = 1.0f;
	m_AtShiftIsDown = false;
	m_AtBlipThrottle = -1.0f;
	m_AtLastEngineRpm = m_Engine.GetOutputAngularSpeed1() * 30.0f / PI;
	m_AtRpmRate = 0.0f;
	m_SportShift = {};
	m_AutomaticModeActive = automatic;
}

void Car::UpdateAutomaticTransmission(const INPUT_STATE& input, bool acceptInput, float dt)
{
	int gear = m_Transmission.GetGear();
	const float speed = m_BodyRB.GetVelocity().Length();
	const float throttle = max(0.0f, min(1.0f, input.Accel));
	const Vector3 forward = m_BodyRB.GetMatrix().Front();
	const float forwardSpeed = Vector3::Dot(m_BodyRB.GetVelocity(), forward);
	const float yawRate = Vector3::Dot(m_BodyRB.GetAngularVelocityWorld(), m_BodyRB.GetMatrix().Up());
	const float wheelRpm = fabsf(m_DifferentialCenter.GetInputAngularSpeed1()) * 30.0f / PI;
	const float roadWheelRpm = fabsf(forwardSpeed) / m_TireRRRB.GetRadius() * 30.0f / PI;
	const float engineRpm = m_Engine.GetOutputAngularSpeed1() * 30.0f / PI;
	if (dt > 0.0f)
	{
		const float rpmRate = max(-15000.0f, min(15000.0f, (engineRpm - m_AtLastEngineRpm) / dt));
		m_AtRpmRate += (rpmRate - m_AtRpmRate) * (1.0f - expf(-dt / 0.05f));
	}
	m_AtLastEngineRpm = engineRpm;
	m_SportShift.Update(dt, throttle, input.Brake, forwardSpeed * yawRate);
	m_AtShiftCooldown = max(0.0f, m_AtShiftCooldown - dt);

	// At a standstill the existing shift buttons select R, N and D in order.
	if (acceptInput && speed < 1.0f && m_AtShiftDuration == 0.0f)
	{
		if (input.ShiftDownRelease && gear >= 0 && gear <= 1) --gear;
		else if (input.ShiftUpRelease && gear >= -1 && gear <= 0) ++gear;
		m_Transmission.SetGear(gear);
	}

	if (gear > 0 && m_AtShiftDuration == 0.0f && m_AtShiftCooldown == 0.0f && !m_JackUp && m_Frame >= 60)
	{
		const SportShift::Conditions conditions{ gear, m_Transmission.GetGearCount(), throttle, input.Brake,
			engineRpm, wheelRpm, roadWheelRpm, speed, m_Engine.GetLimiter(), m_AtRpmRate };
		const int target = SportShift::SelectGear(conditions, m_SportShift,
			[this](int candidate) { return m_Transmission.GetForwardRatio(candidate); });
		if (target != gear)
		{
			m_AtTargetGear = target;
			m_AtShiftIsDown = target < gear;
			m_AtShiftElapsed = 0.0f;
			m_AtShiftDuration = m_AtShiftIsDown ? 0.28f : 0.20f;
		}
	}

	m_AtTorqueScale = 1.0f;
	m_AtBlipThrottle = -1.0f;
	if (m_AtShiftDuration > 0.0f)
	{
		m_AtShiftElapsed += dt;
		const float progress = min(1.0f, m_AtShiftElapsed / m_AtShiftDuration);
		m_AtTorqueScale = 1.0f - 0.70f * sinf(PI * progress);
		if (m_AtShiftIsDown && throttle < 0.65f)
		{
			const float targetRpm = wheelRpm * m_Transmission.GetForwardRatio(m_AtTargetGear);
			const float error = targetRpm - engineRpm;
			if (error > 100.0f)
				m_AtBlipThrottle = min(0.65f, 0.10f + error / 2000.0f) * sinf(PI * progress);
		}
		if (progress >= 0.5f) m_Transmission.SetGear(m_AtTargetGear);
		if (progress >= 1.0f)
		{
			m_AtShiftDuration = m_AtShiftElapsed = 0.0f;
			m_AtShiftCooldown = m_AtShiftIsDown ? 0.18f : 0.35f;
			m_AtShiftIsDown = false;
			m_AtTorqueScale = 1.0f;
		}
	}
	gear = m_Transmission.GetGear();
	// Keep engine braking available on a lift while the shaft speed is sufficient.
	m_TorqueConverter.SetLockupTarget(gear >= 2 && speed > 4.5f
		&& wheelRpm * m_Transmission.GetForwardRatio(gear) > 1100.0f
		&& m_AtShiftDuration == 0.0f && !m_JackUp && m_Frame >= 60);
	m_TorqueConverter.UpdateLockup(dt);
}

void Car::PrepareGridStart()
{
	if (m_AutomaticModeActive != m_UseAutomaticTransmission)
		SetTransmissionMode(m_UseAutomaticTransmission);

	m_Transmission.SetGear(1);
	m_Clutch.Reset();
	m_TorqueConverter.Reset();
	m_ClutchRatio = m_AutomaticModeActive ? 1.0f : 0.0f;
	m_MtShiftClutchActive = !m_AutomaticModeActive;
	m_ShitUp = m_ShitDown = false;
	m_GridReplayFrame = 0;
	m_GridShiftUpHeld = m_GridShiftDownHeld = false;
}

void Car::UpdateGridRev(float dt)
{
	InputManager* input = InputManager::GetInstance();
	float accelerator = 0.0f;
	if (!m_IsRival)
	{
		if (m_Replay)
		{
			if (m_GridReplayFrame < m_GridThrottleHistory.size())
				accelerator = m_GridThrottleHistory[m_GridReplayFrame++];
		}
		else
		{
			accelerator = m_AutoPlay ? 0.3f : ReadAccelerator(*input);
			m_GridThrottleHistory.push_back(accelerator);
			m_GridShiftUpHeld = input->GetButtonPress(5) || input->GetButtonPress(0);
			m_GridShiftDownHeld = input->GetButtonPress(4) || input->GetButtonPress(2);
		}
	}

	const float rpm = m_Engine.GetOutputAngularSpeed1() * 30.0f / PI;
	const float idleThrottle = fmaxf(0.0f, fminf(1.0f, 0.15f + (850.0f - rpm) * 0.003f));
	const float throttle = fmaxf(accelerator, idleThrottle);
	m_Throttle += (throttle - m_Throttle) * 0.03f;
	m_LastThrottleRequest = accelerator;
	m_Brake = 0.0f;
	m_Engine.SetThrottle(m_Throttle);
	m_Engine.Update(dt);

	m_Meter.SetGear(m_Transmission.GetGear(), m_AutomaticModeActive, m_MtShiftClutchActive);
	m_Meter.Update(dt, { m_AbsEnabled, false }, { m_TcsEnabled, false }, { m_EscEnabled, false });
	UpdateAudio(dt, GameManager::GetInstance()->GetScene());
}

void Car::Update( bool Control, bool Input, float dt )
{

	InputManager* inputManager = InputManager::GetInstance();

	GameManager* gameManager = GameManager::GetInstance();
	Scene* scene = gameManager->GetScene();








	INPUT_STATE inputState{};

	if (m_Replay)
	{
		if (static_cast<size_t>(m_ReplayFrame) < m_InputHistory.size())
			inputState = m_InputHistory[m_ReplayFrame++];
	}
	else if (!m_IsRival)
	{
		//inputState.AxisL = inputManager->GetAxisLeft();
		//inputState.AxisR = inputManager->GetAxisRight();
		
		inputState.Steering = inputManager->GetAxisLeft().X;

		// Remove the XInput dead zones before combining stick and trigger pedals.
		const float stickDeadZone = static_cast<float>(XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE) / SHRT_MAX;
		const float pedalAxis = inputManager->GetAxisRight().Y;
		inputState.Accel = ReadAccelerator(*inputManager);
		inputState.Brake = PedalInput(-pedalAxis, stickDeadZone)
			+ PedalInput(inputManager->GetTriggerLeft(),
				static_cast<float>(XINPUT_GAMEPAD_TRIGGER_THRESHOLD) / 255.0f);

		inputState.Accel = min(inputState.Accel, 1.0f);
		inputState.Brake = min(inputState.Brake, 1.0f);

		inputState.ShiftUp = inputManager->GetButtonPress(5) || inputManager->GetButtonPress(0);
		inputState.ShiftDown = inputManager->GetButtonPress(4) || inputManager->GetButtonPress(2);
		inputState.ShiftUpRelease = inputManager->GetButtonRelease(5) || inputManager->GetButtonRelease(0);
		inputState.ShiftDownRelease = inputManager->GetButtonRelease(4) || inputManager->GetButtonRelease(2);

		if (inputManager->GetKeyPress(VK_LEFT))
		{
			if (m_KeybordSteering > -1.0)
			{
				m_KeybordSteering -= 0.008f;
				if (m_KeybordSteering < -1.0)
					m_KeybordSteering = -1.0;
			}
		}
		else if (inputManager->GetKeyPress(VK_RIGHT))
		{
			if (m_KeybordSteering < 1.0)
			{
				m_KeybordSteering += 0.008f;
				if (m_KeybordSteering > 1.0)
					m_KeybordSteering = 1.0;
			}
		}
		else
		{
			if (m_KeybordSteering > 0.0)
			{
				m_KeybordSteering -= 0.008f;
				if (m_KeybordSteering < 0.0)
					m_KeybordSteering = 0.0;
			}
			else if (m_KeybordSteering < 0.0)
			{
				m_KeybordSteering += 0.008f;
				if (m_KeybordSteering > 0.0)
					m_KeybordSteering = 0.0;
			}
		}


		inputState.Steering += m_KeybordSteering;



		if (inputManager->GetKeyPress(VK_DOWN))
			inputState.Brake += 1.0f;

		if (inputManager->GetKeyTrigger('Z'))
			inputState.ShiftDownRelease |= true;
		if (inputManager->GetKeyTrigger('X'))
			inputState.ShiftUpRelease |= true;
		// A shift held on the grid must be released before it can shift.
		if (m_GridShiftUpHeld)
		{
			const bool held = inputState.ShiftUp;
			inputState.ShiftUp = inputState.ShiftUpRelease = false;
			if (!held) m_GridShiftUpHeld = false;
		}
		if (m_GridShiftDownHeld)
		{
			const bool held = inputState.ShiftDown;
			inputState.ShiftDown = inputState.ShiftDownRelease = false;
			if (!held) m_GridShiftDownHeld = false;
		}


	}




	if (m_Replay)
		m_UseAutomaticTransmission = inputState.AutomaticTransmission;
	else
		inputState.AutomaticTransmission = m_UseAutomaticTransmission;
	if (m_AutomaticModeActive != m_UseAutomaticTransmission)
		SetTransmissionMode(m_UseAutomaticTransmission);

	Field* field = scene ? scene->GetGameObject<Field>() : nullptr;
	if (m_AutoPlay && !m_Replay && field)
	{
		const std::vector<RACING_LINE_POINT>& line = field->GetModel()->GetRacingLine();
		if (line.size() > 32)
		{
			const std::size_t count = line.size();
			const Vector3 position = m_BodyRB.GetPosition();
			const Vector3 forward = m_BodyRB.GetMatrix().Front();
			std::size_t nearest = m_AutoLineIndex < 0 ? 0 : (std::size_t)m_AutoLineIndex % count;
			float nearestDistanceSq = FLT_MAX;
			const std::size_t searchStart = m_AutoLineIndex < 0 ? 0 : (nearest + count - 6) % count;
			const std::size_t searchCount = m_AutoLineIndex < 0 ? count : 31;
			for (std::size_t step = 0; step < searchCount; ++step)
			{
				const std::size_t i = (searchStart + step) % count;
				const Vector3 delta = line[i].Smooth - position;
				const float distanceSq = delta.X * delta.X + delta.Z * delta.Z;
				if (distanceSq < nearestDistanceSq)
				{
					nearestDistanceSq = distanceSq;
					nearest = i;
				}
			}
			m_AutoLineIndex = (int)nearest;

			const float speed = m_BodyRB.GetVelocity().Length();
			const AutoPlay::RaceDriverProfile driver = AutoPlay::RaceDriver(m_DriverIndex);
			const float laneStep = fminf(3.0f, 0.8f + speed * 0.065f) * dt;
			m_LaneOffset += fmaxf(-laneStep, fminf(laneStep, m_RequestedLaneOffset - m_LaneOffset));
			const Vector3 rear = (m_TireRLRB.GetPosition() + m_TireRRRB.GetPosition()) * 0.5f;
			const Vector3 front = (m_TireFLRB.GetPosition() + m_TireFRRB.GetPosition()) * 0.5f;
			const Vector3 velocity = m_BodyRB.GetVelocity();
			const float targetSteering = AutoPlay::Steering(line, nearest, rear, forward,
				(front - rear).Length(), speed, m_ActiveSteeringGearRatio,
				m_BodyRB.GetAngularVelocityWorld().Y, m_LaneOffset, driver.SteeringReach);
			const float currentSteering = -m_SteeringAngle * m_ActiveSteeringGearRatio
				/ AutoPlay::SteeringWheelHalfRangeRadians;
			m_TargetSteering = targetSteering;
			inputState.Steering = AutoPlay::SmoothSteering(currentSteering, targetSteering, dt, speed);
			// Allow for the proportional brake input to build up.
			const float targetSpeed = AutoPlay::TargetSpeed(line, nearest, position, velocity,
				m_LaneOffset, driver.BrakePreview)
				* (m_AutoPlayTestProfile == 1 || m_AutoPlayTestProfile == 4 ? 0.65f : 1.0f);
			const float limitedTargetSpeed = fminf(targetSpeed, m_TrafficSpeedLimit);
			m_TargetSpeed = limitedTargetSpeed;
			const AutoPlay::Pedals pedals = AutoPlay::Longitudinal(line, nearest, speed, limitedTargetSpeed);
			m_DriverThrottle = fminf(pedals.Accel, m_DriverThrottle + driver.ThrottleRate * dt);
			inputState.Accel = m_DriverThrottle;
			inputState.Brake = pedals.Brake;
			if (m_TrafficBrakeFeed > 0.005f)
			{
				inputState.Brake = max(inputState.Brake, m_TrafficBrakeFeed);
				inputState.Accel = 0;
				m_DriverThrottle = 0;
			}
			else if (limitedTargetSpeed < targetSpeed - 0.5f && speed < limitedTargetSpeed + 0.1f
				&& inputState.Brake == 0)
				inputState.Accel = max(inputState.Accel, m_TrafficThrottleFeed);
			if (m_TrafficSpeedLimit < 0.1f && speed < 0.5f)
			{
				inputState.Accel = 0;
				inputState.Brake = max(inputState.Brake, 0.35f);
			}
			// Telemetry profiles leave ordinary AutoPlay and manual input unchanged.
			if (m_AutoPlayTestProfile == 1 || m_AutoPlayTestProfile == 2 || m_AutoPlayTestProfile == 3)
				inputState.Accel = min(inputState.Accel, 0.25f);
			if (m_AutoPlayTestProfile == 2 || m_AutoPlayTestProfile == 5)
			{
				inputState.Steering = m_TargetSteering = 0.0f;
				inputState.Accel = m_AutoPlayTestProfile == 2 ? 0.25f : 1.0f;
				inputState.Brake = 0.0f;
			}
			inputState.Accel = min(inputState.Accel, m_AutoPlayThrottleCap);

			inputState.ShiftDown = inputState.ShiftUp = false;
			inputState.ShiftDownRelease = inputState.ShiftUpRelease = false;
			if (!m_AutomaticModeActive)
			{
				if (m_AutoShiftCooldown > 0)
					--m_AutoShiftCooldown;
				const float rpm = m_Engine.GetOutputAngularSpeed1() * 30.0f / PI;
				const int gear = m_Transmission.GetGear();
				const bool slowing = inputState.Brake > 0.04f;
				bool upshift = false;
				if (gear > 0 && gear < m_Transmission.GetGearCount())
				{
					// Compare wheel torque in the two gears at clutch engagement.
					// Allow for the revs gained while the shift is being initiated.
					const float shiftRpm = fminf(m_Engine.GetLimiter(), rpm + 150.0f);
					const float currentRatio = m_Transmission.GetForwardRatio(gear);
					const float nextRatio = m_Transmission.GetForwardRatio(gear + 1);
					const float nextRpm = shiftRpm * nextRatio / currentRatio;
					const float currentTorque = m_Engine.GetTorqueAtRpm(shiftRpm) * currentRatio;
					const float nextTorque = m_Engine.GetTorqueAtRpm(nextRpm) * nextRatio;
					upshift = rpm >= 4500.0f && (nextTorque > currentTorque * 1.01f
						|| rpm >= m_Engine.GetLimiter() - 180.0f);
				}
				if (m_AutoShiftCooldown == 0 && !m_AutoUpshiftPending)
				{
					if (gear <= 0)
					{
						inputState.ShiftUpRelease = true;
						m_AutoShiftCooldown = 55;
					}
					else if (m_DownshiftTime == 0 && !slowing && upshift)
					{
						m_AutoUpshiftPending = true;
					}
					else if (gear > 1 && (m_DownshiftTime > 0 || slowing || rpm < 3500.0f))
					{
						// Braking slip can understate road speed at the driven wheels.
						const float wheelSpeed = fmaxf(m_DifferentialCenter.GetInputAngularSpeed1(),
							speed / m_TireRRRB.GetRadius());
						const float lowerRpm = wheelSpeed * m_Transmission.GetForwardRatio(gear - 1) * 30.0f / PI;
						if (lowerRpm < min(6250.0f, m_Engine.GetLimiter() * 0.90f))
						{
							m_DownshiftTime += dt;
							inputState.BlipThrottle = AutoPlay::Blip(m_ClutchRatio, rpm, lowerRpm,
								m_DownshiftTime, inputState.ShiftDownRelease);
							inputState.ShiftDown = !inputState.ShiftDownRelease;
							if (inputState.ShiftDownRelease)
								m_AutoShiftCooldown = 120;
						}
					}
				}

				// Keep the throttle closed while disengaging and re-engaging the clutch.
				if (m_AutoUpshiftPending || (m_ShitUp && m_ClutchRatio < 1.0f))
				{
					inputState.Accel = 0.0f;
					inputState.UpshiftThrottleCut = true;
				}
				if (m_AutoUpshiftPending)
				{
					inputState.ShiftUp = m_ClutchRatio > 0.0f;
					inputState.ShiftUpRelease = !inputState.ShiftUp;
					if (inputState.ShiftUpRelease)
					{
						m_AutoUpshiftPending = false;
						m_AutoShiftCooldown = 55;
					}
				}
			}
		}
	}

	if (!inputState.ShiftDown || inputState.BlipThrottle < 0)
		m_DownshiftTime = 0;
	if (!m_Replay && !m_IsRival)
		m_InputHistory.push_back(inputState);

	float throttle = 0.0f;


	if( Input )
	{
		//Accelerator/Brake
		throttle = inputState.Accel;
		m_LastThrottleRequest = inputState.Accel;
		m_Brake = inputState.Brake;

		if(m_Brake > 0.0f)
			m_BodyRB.SetBrakeLamp(true);
		else
			m_BodyRB.SetBrakeLamp(false);





		//steering
		Vector3 velocity = m_BodyRB.GetVelocity();
		m_ActiveSteeringGearRatio = m_SteeringGearRatio * (1.0f + velocity.Length() * m_VariableSteeringRatio);



		m_SteeringAngle = -inputState.Steering * AutoPlay::SteeringWheelHalfRangeRadians
			/ m_ActiveSteeringGearRatio;



		if (!m_AutomaticModeActive)
		{
			//shift
			int gear = m_Transmission.GetGear();
			int gearCount = m_Transmission.GetGearCount();

			//MT
			{
				if (inputState.ShiftDownRelease && gear > -1)
				{
					gear--;
					// AutoPlay has already matched revs before releasing the clutch.
					m_ShitDown = inputState.BlipThrottle < 0;
				}

				if (inputState.ShiftUpRelease && gear < gearCount)
				{
					gear++;
					m_ShitUp = true;
				}
			}


			float rpm = m_Engine.GetOutputAngularSpeed1() * 60.0f / 2.0f / PI;

			if (rpm < 750.0f)
				gear = 0;

			if (throttle < 0.1f && rpm < 750.0f)
				throttle = (750.0f - rpm) / 750.0f;

			m_Transmission.SetGear(gear);
		}

	}


	if (!m_AutomaticModeActive)
	{
		//automatic clutch
		if (inputState.ShiftDown && m_Transmission.GetGear() > 1)
		{
			m_MtShiftClutchActive = true;
			m_ClutchRatio -= 15.0f * dt;
			throttle = (1.0f - m_ClutchRatio) * 1.0f;
		}
		else if (inputState.ShiftUp && m_Transmission.GetGear() < m_Transmission.GetGearCount())
		{
			m_MtShiftClutchActive = true;
			m_ClutchRatio -= 15.0f * dt;
			throttle = m_ClutchRatio;

			if (throttle < 0.1f)
				throttle = 0.1f;
		}
		else
		{
			m_ClutchRatio += 15.0f * dt;

			if (m_ShitDown)
				throttle = 1.0f - m_ClutchRatio;

			if (m_ShitUp)
				throttle = m_ClutchRatio;
		}


		if (m_ClutchRatio < 0.0f)
			m_ClutchRatio = 0.0f;
		if (m_ClutchRatio > 1.0f)
		{
			m_ClutchRatio = 1.0f;
			m_ShitDown = false;
			m_ShitUp = false;
		}

		if (m_ClutchRatio >= 1.0f)
			m_MtShiftClutchActive = false;
	}
	else
	{
		UpdateAutomaticTransmission(inputState, Input, dt);
		m_ClutchRatio = 1.0f;
		// Keep the engine running while the converter slips at a stop.
		const float rpm = m_Engine.GetOutputAngularSpeed1() * 30.0f / PI;
		const float idleThrottle = max(0.0f, min(1.0f, 0.15f + (850.0f - rpm) * 0.003f));
		throttle = max(throttle, idleThrottle);
	}

	// The engine also filters throttle. Use a faster pedal response for the
	// short unloaded blip, then resume traction control on engagement.
	if (inputState.BlipThrottle >= 0)
		m_Throttle += (inputState.BlipThrottle - m_Throttle) * 0.25f;
	else if (m_AutomaticModeActive && m_AtBlipThrottle > 0.0f)
		m_Throttle += (max(throttle, m_AtBlipThrottle) - m_Throttle) * 0.25f;
	else
	{
		m_Throttle += (throttle - m_Throttle) * 0.03f;
		if (inputState.UpshiftThrottleCut)
			m_Throttle = 0.0f;
	}


	const bool settling = m_Frame < 60;
	const bool bodyHeld = m_JackUp || settling;

	const float gearRatio = m_Transmission.GetGearRatio();
	const float frontSplit = m_DifferentialCenter.GetTractionRatio();
	const float frontLeftSplit = m_DifferentialFront.GetTractionRatio();
	const float rearLeftSplit = m_DifferentialRear.GetTractionRatio();
	TireRB* const wheels[] = { &m_TireFLRB, &m_TireFRRB, &m_TireRLRB, &m_TireRRRB };
	const float splits[] = {
		frontSplit * frontLeftSplit,
		frontSplit * (1.0f - frontLeftSplit),
		(1.0f - frontSplit) * rearLeftSplit,
		(1.0f - frontSplit) * (1.0f - rearLeftSplit)
	};

	// Measure the road speed along each steered wheel's rolling direction.
	const Vector3 up = m_BodyRB.GetMatrix().Up();
	const Vector3 velocity = m_BodyRB.GetVelocity();
	const Vector3 omega = m_BodyRB.GetAngularVelocityWorld();
	const Vector3 position = m_BodyRB.GetPosition();
	// Keep the limit while the filtered throttle is still above it on pedal lift.
	const bool tractionRequest = inputState.Accel > 0.0f || m_TcsThrottleLimit < m_Throttle;
	const bool controlTraction = m_TcsEnabled && !bodyHeld && gearRatio != 0.0f
		&& m_ClutchRatio > 0.0f && tractionRequest && inputState.BlipThrottle < 0.0f;
	const float brake = bodyHeld ? 1.0f : m_Brake;
	const bool controlBraking = m_AbsEnabled && !bodyHeld && m_Brake > 0.0f;
	float brakeRequests[] = { brake, brake, brake, brake };
	const int previousEscWheel = m_EscBrakeWheel;
	m_EscBrakeWheel = -1;
	m_EscBrakeApplied = 0.0f;
	m_EscTargetYawRate = 0.0f;
	m_EscYawRate = Vector3::Dot(omega, up);
	const Vector3 forward = m_BodyRB.GetMatrix().Front();
	const float forwardSpeed = Vector3::Dot(velocity, forward);
	if (m_EscEnabled && m_EscStrength > 0.0f && !bodyHeld && forwardSpeed > 5.0f)
	{
		const Vector3 front = (wheels[0]->GetPosition() + wheels[1]->GetPosition()) * 0.5f;
		const Vector3 rear = (wheels[2]->GetPosition() + wheels[3]->GetPosition()) * 0.5f;
		const float wheelbase = max(0.1f, Vector3::Dot(front - rear, forward));
		// Suspension applies the opposite sign to the physical steering angle.
		const float steer = max(-0.7f, min(0.7f, -m_SteeringAngle));
		const float yawLimit = 11.0f / forwardSpeed;
		m_EscTargetYawRate = max(-yawLimit, min(yawLimit, forwardSpeed * tanf(steer) / wheelbase));
		const float yawError = m_EscTargetYawRate - m_EscYawRate;
		const float correction = max(0.0f, fabsf(yawError) - 0.15f);
		if (correction > 0.0f && brake < 1.0f)
		{
			// Brake the inside rear to add yaw, or the outside front to oppose excess yaw.
			const bool addYaw = yawError * m_EscTargetYawRate > 0.0f;
			const int wheel = (addYaw ? 2 : 0) + (yawError > 0.0f ? 1 : 0);
			if (wheels[wheel]->IsGrounded())
			{
				const float speedBlend = min(1.0f, (forwardSpeed - 5.0f) / 5.0f);
				const float intervention = min(1.0f, min(0.45f, correction * 0.75f) * m_EscStrength);
				brakeRequests[wheel] += (1.0f - brake) * speedBlend * intervention;
				m_EscBrakeWheel = wheel;
			}
		}
	}
	if (m_EscBrakeWheel != previousEscWheel || m_EscBrakeWheel < 0 || controlBraking)
		m_EscBrakeScale = 1.0f;
	const float driveDirection = gearRatio < 0.0f ? -1.0f : 1.0f;
	// Keep the worst signed demand. A negative value permits torque recovery.
	float tractionDemand = -1.0f;
	for (int i = 0; i < 4; ++i)
	{
		float& brakeScale = m_AbsBrakeScale[i];
		const bool controlEscBrake = i == m_EscBrakeWheel && !controlBraking;
		const bool driven = controlTraction && splits[i] > 0.0f;
		const bool wasDriven = m_TcsDriven[i];
		m_TcsDriven[i] = driven;
		m_TcsSlip[i] = 0.0f;
		const bool grounded = wheels[i]->IsGrounded();
		if ((!driven && !controlBraking && !controlEscBrake) || (!grounded && !driven))
		{
			brakeScale = 1.0f;
			continue;
		}

		TireRB& wheel = *wheels[i];
		const Vector3 wheelVelocity = velocity + Vector3::Cross(omega, wheel.GetPosition() - position);
		const Vector3 rolling = Vector3::Cross(wheel.GetMatrix().Right(), up);
		const float roadSpeed = Vector3::Dot(wheelVelocity, rolling) / max(0.001f, rolling.Length());
		const float treadSpeed = wheel.GetInputAngularSpeed1() * wheel.GetRadius();
		const TireBrushGrip::SlipTargets targets = wheel.GetSlipTargets();
		if (driven)
		{
			const float slip = DrivingAssists::TractionSlip(roadSpeed, treadSpeed, driveDirection);
			m_TcsSlip[i] = slip;
			float& filtered = m_TcsFilteredSlip[i];
			filtered = wasDriven ? DrivingAssists::FilterTractionSlip(filtered, slip, dt) : slip;
			// Ignore brief oscillations while still responding quickly to large wheelspin.
			const float demand = max(DrivingAssists::TractionDemand(filtered, targets),
				DrivingAssists::TractionDemand(slip, targets) - 1.0f);
			tractionDemand = max(tractionDemand, demand);
		}

		if (!grounded)
		{
			brakeScale = 1.0f;
			continue;
		}

		const float speed = fabsf(roadSpeed);
		if ((controlBraking || controlEscBrake) && speed > DrivingAssists::BrakeMinSpeed)
		{
			const float slip = DrivingAssists::BrakeSlip(roadSpeed, treadSpeed);
			if (controlBraking)
				brakeScale = DrivingAssists::UpdateBrakeScale(brakeScale, slip, targets, dt);
			else
			{
				m_EscBrakeScale = DrivingAssists::UpdateBrakeScale(m_EscBrakeScale, slip, targets, dt);
				brakeRequests[i] = brake + (brakeRequests[i] - brake) * m_EscBrakeScale;
				brakeScale = 1.0f;
			}
		}
		else
		{
			brakeScale = 1.0f;
			if (controlEscBrake)
				m_EscBrakeScale = 1.0f;
		}
	}
	if (m_EscBrakeWheel >= 0)
		m_EscBrakeApplied = (brakeRequests[m_EscBrakeWheel] - brake) * m_AbsBrakeScale[m_EscBrakeWheel];
	if (!controlTraction)
	{
		m_TcsThrottleLimit = 1.0f;
		m_TcsIntegral = 0.0f;
	}
	else
		m_TcsThrottleLimit = DrivingAssists::UpdateTractionLimit(m_TcsThrottleLimit, m_Throttle,
			tractionDemand, m_TcsIntegral, dt);
	m_TcsActive = controlTraction && m_TcsThrottleLimit + 0.0001f < m_Throttle;
	m_Meter.SetGear(m_Transmission.GetGear(), m_AutomaticModeActive, m_MtShiftClutchActive);
	m_Meter.Update(dt, { m_AbsEnabled, IsAbsActive(), m_Brake > 0.0f }, { m_TcsEnabled, m_TcsActive },
		{ m_EscEnabled, IsEscActive() });
	const float shiftThrottleScale = m_AutomaticModeActive && m_AtShiftDuration > 0.0f && !m_AtShiftIsDown
		? m_AtTorqueScale : 1.0f;
	m_Engine.SetThrottle(min(m_Throttle, m_TcsThrottleLimit) * shiftThrottleScale);
	m_Engine.Update(dt);
	m_Clutch.SetClutch(settling || m_AutomaticModeActive ? 0.0f : m_ClutchRatio);

	// The previous clutch load sets the LSD limits. Only the LSD torque
	// corrections are integrated here, before solving the new clutch impulse.
	m_DifferentialCenter.Update(dt);
	m_DifferentialFront.Update(dt);
	m_DifferentialRear.Update(dt);
	const float previousDriveTorque = m_Transmission.GetOutputTorque1();
	const float wheelTorques[] = {
		m_DifferentialFront.GetOutputTorque1(), m_DifferentialFront.GetOutputTorque2(),
		m_DifferentialRear.GetOutputTorque1(), m_DifferentialRear.GetOutputTorque2()
	};


	//gravity
	{
		Vector3 g = Vector3(0.0f, -9.80665f, 0.0f);
		m_BodyRB.AddForceWorld(g*m_BodyRB.GetMass(), dt);
		m_TireFLRB.AddForceWorld(g*m_TireFLRB.GetMass(), dt);
		m_TireFRRB.AddForceWorld(g*m_TireFRRB.GetMass(), dt);
		m_TireRLRB.AddForceWorld(g*m_TireRLRB.GetMass(), dt);
		m_TireRRRB.AddForceWorld(g*m_TireRRRB.GetMass(), dt);
	}

	//brake
	{
		Brake* const brakes[] = { &m_BrakeFL, &m_BrakeFR, &m_BrakeRL, &m_BrakeRR };
		for (int i = 0; i < 4; ++i)
		{
			brakes[i]->SetRatio(brakeRequests[i] * m_AbsBrakeScale[i]);
			brakes[i]->Update(dt);
		}
	}





	//suspension
	{
		m_SuspensionFL.Update(dt);
		m_SuspensionFR.Update(dt);
		m_SuspensionRL.Update(dt);
		m_SuspensionRR.Update(dt);

	}




	//Tire grounding/update
	{
		for (int i = 0; i < 4; ++i)
			wheels[i]->Update(dt, wheelTorques[i] - previousDriveTorque * splits[i]);
	}




	if (!bodyHeld)
		m_BodyRB.Update(dt);

	m_Frame++;



	//Suspension Geometry
	{

		m_SuspensionFL.SetSteeringAngle(m_SteeringAngle);
		m_SuspensionFL.UpdateGeometry(dt);

		m_SuspensionFR.SetSteeringAngle(m_SteeringAngle);
		m_SuspensionFR.UpdateGeometry(dt);

		m_SuspensionRL.UpdateGeometry(dt);

		m_SuspensionRR.UpdateGeometry(dt);

	}




	//Displacement, Velocity, Force, torque, steering torque calculation
	{
		Vector3 force, torque, torqueUp;
		float steeringTorqueL, steeringTorqueR;
		Matrix44 matrix;
		matrix = m_BodyRB.GetMatrix();

		if (!bodyHeld)
			m_BodyRB.CalcVelocity(dt, &force, &torque);


		m_TireFLRB.CalcVelocity(dt, &force, &torque);
		m_BodyRB.AddForceWorld(m_TireFLRB.GetPosition(), -force, dt);

		steeringTorqueL = Vector3::Dot(torque, matrix.Up());
		torqueUp = matrix.Up() * steeringTorqueL;
		torque -= torqueUp;
		m_BodyRB.AddTorqueWorld(m_TireFLRB.GetPosition(), -torque, dt);


		m_TireFRRB.CalcVelocity(dt, &force, &torque);
		m_BodyRB.AddForceWorld(m_TireFRRB.GetPosition(), -force, dt);

		steeringTorqueR = Vector3::Dot(torque, matrix.Up());
		torqueUp = matrix.Up() * steeringTorqueR;
		torque -= torqueUp;
		m_BodyRB.AddTorqueWorld(m_TireFRRB.GetPosition(), -torque, dt);


		if(m_Replay)
			inputManager->SetTorque(0.0f);
		else
			inputManager->SetTorque((steeringTorqueL + steeringTorqueR) / m_ActiveSteeringGearRatio);


		Vector3 torqueL, torqueR;

		m_TireRLRB.CalcVelocity(dt, &force, &torqueL);
		m_BodyRB.AddForceWorld(m_TireRLRB.GetPosition(), -force, dt);
		m_BodyRB.AddTorqueWorld(m_TireRLRB.GetPosition(), -torqueL, dt);


		m_TireRRRB.CalcVelocity(dt, &force, &torqueR);
		m_BodyRB.AddForceWorld(m_TireRRRB.GetPosition(), -force, dt);
		m_BodyRB.AddTorqueWorld(m_TireRRRB.GetPosition(), -torqueR, dt);

	}
	// The same gear and torque split map wheel speed back to the clutch.
	float drivenInverseInertia = 0.0f;
	for (int i = 0; i < 4; ++i)
	{
		const float ratio = gearRatio * splits[i];
		drivenInverseInertia += ratio * ratio / wheels[i]->GetSpinInertia();
	}
	const float engineInertia = m_Engine.GetInertia();
	float inputImpulse = 0.0f, outputImpulse = 0.0f;
	if (m_AutomaticModeActive)
	{
		const TorqueConverter::Impulses impulses = m_TorqueConverter.Solve(dt, engineInertia,
			settling ? 0.0f : drivenInverseInertia, m_AtTorqueScale);
		inputImpulse = impulses.Input;
		outputImpulse = impulses.Output;
	}
	else
		inputImpulse = outputImpulse = m_Clutch.Solve(dt, engineInertia, drivenInverseInertia);
	m_Engine.SetOutputAngularSpeed1(m_Engine.GetOutputAngularSpeed1() - inputImpulse / engineInertia);
	for (int i = 0; i < 4; ++i)
		wheels[i]->ApplyDriveImpulse(outputImpulse * gearRatio * splits[i]);

	if (bodyHeld)
		m_BodyRB.Init(m_BodyRB.GetPosition(), m_BodyRB.GetRotation());



	// Emit at a fixed cadence and use the interval's friction work for opacity.
	constexpr double smokeInterval = 1.0 / 30.0;
	constexpr float joulesPerFullAlpha = 10000.0f;
	constexpr float minimumSmokePower = 1000.0f;
	constexpr float minimumSmokeEnergy = static_cast<float>(minimumSmokePower * smokeInterval);
	float frictionEnergy = 0.0f;
	float wheelEnergy[4]{};
	for (int i = 0; i < 4; ++i)
	{
		wheelEnergy[i] = wheels[i]->GetFrictionEnergy();
		frictionEnergy += wheelEnergy[i];
		if (wheelEnergy[i] > 0.0f)
			m_SmokePosition[i] = wheels[i]->GetFrictionPosition();
	}
	if (dt > 0.0f)
	{
		double remaining = dt;
		while (remaining > 0.0)
		{
			const double untilEmission = smokeInterval - m_SmokeElapsed;
			const double slice = remaining < untilEmission ? remaining : untilEmission;
			const float fraction = static_cast<float>(slice / dt);
			for (int i = 0; i < 4; ++i)
				m_SmokeEnergy[i] += wheelEnergy[i] * fraction;
			remaining -= slice;
			if (slice < untilEmission)
			{
				m_SmokeElapsed += slice;
				continue;
			}

			m_SmokeElapsed = 0.0;
			SmokeManager* smokeManager = scene ? scene->GetGameObject<SmokeManager>() : nullptr;
			for (int i = 0; i < 4; ++i)
			{
				if (smokeManager && m_SmokeEnergy[i] > minimumSmokeEnergy)
				{
					const float alpha = fminf(1.0f, m_SmokeEnergy[i] / joulesPerFullAlpha);
					smokeManager->Create(m_SmokePosition[i] + Vector3(0.0f, 0.05f, 0.0f), alpha);
				}
				m_SmokeEnergy[i] = 0.0f;
			}
		}
	}
	if (dt > 0.0f)
	{
		// Smooth power for the looping sound while preserving the steady-state scale.
		const float blend = 1.0f - expf(-dt / 0.04f);
		m_SkidPower += (frictionEnergy / dt - m_SkidPower) * blend;
	}



	UpdateAudio(dt, scene);
}




void Car::UpdateAudio(float dt, Scene* scene)
{
	SoundManager* soundManager = SoundManager::GetInstance();

	if (m_IsRival && m_SoundEnable && m_SoundInitialized)
		UpdateRivalSound(dt, scene);

	if (m_SoundEnable && !m_IsRival && scene && scene->GetCurrentCamera())
	{
		Camera* camera = scene->GetCurrentCamera();
		Vector3 cameraDirection = camera->GetPosition() - m_BodyRB.GetPosition();
		float distance = cameraDirection.Length();
		cameraDirection.Normalize();

		float volume = 1.0f;
		float pitch = 1.0f;

		if (camera->GetViewMode() == 4)
		{
			Vector3 carVelocity = m_BodyRB.GetVelocity();
			float cvd = Vector3::Dot(carVelocity, cameraDirection);
			pitch = 340.29f / (340.29f - cvd);

			volume = 50.0f / distance;
			volume = min(volume, 4.0f);
		}
		else
		{
			pitch = 1.0f;
			volume = 1.0f;
		}

		float rpm = m_Engine.GetOutputAngularSpeed1() * 60.0f / 2.0f / PI;

		


		m_EngineSound.SetState(rpm, m_Engine.GetThrottle());
		m_EngineSound.SetPitch(pitch);
		m_EngineSound.SetVolume(volume);


		if (camera->GetViewMode() == 1)
		{
			m_EngineSound.SetPipeEnabled(2, true);
		}
		else
		{
			m_EngineSound.SetPipeEnabled(2, false);
		}


		//soundManager->SetPitch("sound\\noise.wav", m_SoundIndexEngineNoise, 0.9f + rpm / 20000.0f);
		//soundManager->SetVolume("sound\\noise.wav", m_SoundIndexEngineNoise, rpm * rpm / 300000000.0f * volume);

		soundManager->SetVolume("sound\\rednoise.wav", m_SoundIndexEngineRedNoise, m_TireFLRB.GetInputAngularSpeed1() * 0.003f * volume);


		soundManager->SetPitch("sound\\gear.wav", m_SoundIndexGear, m_TireRLRB.GetInputAngularSpeed1() * 0.005f * pitch);
		soundManager->SetVolume("sound\\gear.wav", m_SoundIndexGear, m_TireRLRB.GetInputAngularSpeed1() * 0.0003f * volume);


		soundManager->SetPitch("sound\\brake.wav", m_SoundIndexBrake, 0.5f * pitch);
		constexpr float wattsPerUnitVolume = 400000.0f;
		const float skidVolume = 2.0f * fminf(2.0f, m_SkidPower / wattsPerUnitVolume * volume);
		soundManager->SetVolume("sound\\brake.wav", m_SoundIndexBrake, skidVolume, 4.0f);

	}




}

void Car::UpdateRivalSound(float dt, Scene* scene)
{
	m_RivalSoundElapsed += dt;
	if (m_RivalSoundElapsed < 1.0f / 60.0f) return;
	m_RivalSoundElapsed = 0;
	Camera* camera = scene ? scene->GetCurrentCamera() : nullptr;
	if (!camera)
	{
		SetRivalAudible(false);
		return;
	}

	const Vector3 source = GetPosition();
	const Vector3 listener = camera->GetPosition();
	Vector3 toward = listener - source;
	const float distance = toward.Length();
	// Stop distant voices and wake them with hysteresis.
	if (distance > 110.0f || (!m_EngineSound.IsPlaying() && distance > 90.0f))
	{
		SetRivalAudible(false);
		return;
	}
	toward /= fmaxf(0.01f, distance);
	Vector3 listenerVelocity(0, 0, 0);
	if (camera->GetViewMode() != 4 && camera->GetViewMode() != 6)
		if (Car* player = scene->GetGameObject<Car>()) listenerVelocity = player->GetVelocity();
	const float sourceToward = Vector3::Dot(GetVelocity(), toward);
	const float listenerAway = Vector3::Dot(listenerVelocity, toward);
	const float doppler = (343.0f - listenerAway) / fmaxf(200.0f, 343.0f - sourceToward);
	const float fade = 1.0f - fminf(1.0f, fmaxf(0.0f, (distance - 65.0f) / 45.0f));
	const float normalizedDistance = distance / 14.0f;
	const float viewVolume = camera->GetViewMode() == 1 ? 0.5f : 1.0f;
	const float volume = viewVolume * fade * fade * (3.0f - 2.0f * fade)
		/ (1.0f + normalizedDistance * normalizedDistance);
	Vector3 right = Vector3::Cross(Vector3(0, 1, 0), camera->GetTarget() - listener);
	right /= fmaxf(0.01f, right.Length());
	const float pan = Vector3::Dot(-toward, right);

	m_EngineSound.SetState(m_Engine.GetOutputAngularSpeed1() * 30.0f / PI, m_Engine.GetThrottle());
	m_EngineSound.SetPitch(fmaxf(0.75f, fminf(1.35f, doppler)));
	m_EngineSound.SetPan(pan);
	m_EngineSound.SetVolume(volume);
	m_EngineSound.SetPlaying(true);
}

void Car::DrawDebug()
{
	if (m_IsRival) return;

	ImGui::Begin("CarDebug");


		ImGui::SliderInt("LodBias", &m_LodBias, -5, 5);
		ImGui::Text("Render LOD %d", GetRenderLod());


		ImGui::SliderFloat("SteeringRatio", &m_SteeringGearRatio, 1.0f, 200.0f, "%.1f");
		ImGui::SliderFloat("VGS", &m_VariableSteeringRatio, 0.0f, 1.0f, "%.2f");
		ImGui::Text("ActiveSteeringRatio: %.1f", m_ActiveSteeringGearRatio);

		ImGui::Checkbox("TCS", &m_TcsEnabled);
		ImGui::SameLine();
		ImGui::Text("%s (throttle limit %.0f%%)", m_TcsActive ? "Active" : "Idle", 100.0f * m_TcsThrottleLimit);

		ImGui::Checkbox("ABS", &m_AbsEnabled);
		ImGui::SameLine();
		ImGui::TextUnformatted(IsAbsActive() ? "Active" : "Idle");

		ImGui::Checkbox("ESC", &m_EscEnabled);
		ImGui::SameLine();
		if (m_EscBrakeWheel >= 0)
		{
			const char* const wheelNames[] = { "FL", "FR", "RL", "RR" };
			ImGui::Text("%s (%s +%.0f%% brake)", m_EscBrakeApplied > 0.0f ? "Active" : "ABS limiting",
				wheelNames[m_EscBrakeWheel], 100.0f * m_EscBrakeApplied);
		}
		else
			ImGui::TextUnformatted("Idle");
		ImGui::SliderFloat("ESC strength", &m_EscStrength, 0.0f, 50.0f, "%.2f");


		m_BodyRB.DrawDebug();
		m_Engine.DrawDebug();



		if (m_Replay)
			ImGui::Text("Transmission: %s (replay)", m_AutomaticModeActive ? "AT" : "MT");
		else
			ImGui::Checkbox("AutomaticTransmission", &m_UseAutomaticTransmission);


		if (m_AutomaticModeActive)
			m_TorqueConverter.DrawDebug();
		else
			m_Clutch.DrawDebug();


		m_Transmission.DrawDebug();

		m_DifferentialCenter.DrawDebug("DifferentialCenter");
		m_DifferentialFront.DrawDebug("DifferentialFront");
		m_DifferentialRear.DrawDebug("DifferentialRear");

		m_SuspensionFL.DrawDebug("SuspensionF");
		m_SuspensionFR.DrawDebug("SuspensionF");
		m_SuspensionRL.DrawDebug("SuspensionR");
		m_SuspensionRR.DrawDebug("SuspensionR");

		m_BrakeFL.DrawDebug("BrakeF");
		m_BrakeFR.DrawDebug("BrakeF");
		m_BrakeRL.DrawDebug("BrakeR");
		m_BrakeRR.DrawDebug("BrakeR");

	ImGui::End();






	m_TireFLRB.DrawDebug("TireFL");
	m_TireFRRB.DrawDebug("TireFR");
	m_TireRLRB.DrawDebug("TireRL");
	m_TireRRRB.DrawDebug("TireRR");







	ImGui::Begin("Car");

		char buf[32];
		float rpm = m_Engine.GetOutputAngularSpeed1() * 30.0f / PI;

		ImVec4 color[4] =
		{
			{1.0f, 1.0f, 0.0f, 1.0f},
			{1.0f, 1.0f, 0.0f, 1.0f},
			{1.0f, 1.0f, 0.0f, 1.0f},
			{1.0f, 0.0f, 0.0f, 1.0f}
		};

		for (int i = 0; i < 4; i++)
		{
			ImGui::SameLine();

			if (rpm > 4000 + i * 500)
				ImGui::PushStyleColor(ImGuiCol_Button, color[i]);
			else
				ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
			ImGui::Button(" ");
			ImGui::PopStyleColor(1);
		}


		sprintf(buf, "%.0f RPM", rpm);
		ImGui::ProgressBar(rpm / 40000.0f, ImVec2(0, 16), buf);


		int gear = m_Transmission.GetGear();
		sprintf(buf, "Gear %d", gear);
		ImGui::ProgressBar(gear / 10.0f, ImVec2(0, 0), buf);




		float speedkmph;
		speedkmph = m_BodyRB.GetVelocity().Length() / 4000.0f * 60.0f * 60.0f;
		speedkmph = abs(speedkmph);
		sprintf(buf, "%.0f km/h", speedkmph);
		ImGui::ProgressBar(speedkmph / 300.0f, ImVec2(0, 16), buf);

	ImGui::End();



	ImGui::Begin("Controller");

		sprintf(buf, "SterlingAngle %.1f", -m_SteeringAngle);
		ImGui::ProgressBar(-m_SteeringAngle + 0.5f, ImVec2(0, 0), buf);

		sprintf(buf, "Throttle %.2f", m_Throttle);
		ImGui::ProgressBar(m_Throttle, ImVec2(0, 0), buf);
		sprintf(buf, "Brake %.2f", m_Brake);
		ImGui::ProgressBar(m_Brake, ImVec2(0, 0), buf);

	ImGui::End();



	m_EngineSound.DrawDebug();

}






void Car::PreDraw()
{

	m_BodyRB.PreDraw();

	m_TireFLRB.PreDraw();
	m_TireFRRB.PreDraw();
	m_TireRLRB.PreDraw();
	m_TireRRRB.PreDraw();

	m_BrakeFL.PreDraw();
	m_BrakeFR.PreDraw();
	m_BrakeRL.PreDraw();
	m_BrakeRR.PreDraw();


	m_SuspensionFL.PreDraw();
	m_SuspensionFR.PreDraw();
	m_SuspensionRL.PreDraw();
	m_SuspensionRR.PreDraw();

}




namespace
{
	float ProjectedCarDiameter(Camera* viewer, const Vector3& center, const Vector3& size, int width, int height, bool visibleOnly)
	{
		const Matrix44 projection = viewer->GetProjectionMatrix();
		const Matrix44 view = viewer->GetViewMatrix();
		const float scaleX = fabsf(projection.M[0][0]);
		const float scaleY = fabsf(projection.M[1][1]);
		if (!(scaleX > 0.0f) || !(scaleY > 0.0f) || width <= 0 || height <= 0)
			return FLT_MAX;

		// A bounding sphere keeps the estimate stable as the car turns.
		const float radius = max(size.Length() * 0.5f, 0.1f);
		const float radiusSq = radius * radius;
		const Vector3 offset = center - viewer->GetDrawPosition();
		const float distanceSq = offset.LengthSq();
		if (distanceSq <= radiusSq)
			return FLT_MAX;

		const Vector3 right(view.M[0][0], view.M[1][0], view.M[2][0]);
		const Vector3 up(view.M[0][1], view.M[1][1], view.M[2][1]);
		const Vector3 forward(view.M[0][2], view.M[1][2], view.M[2][2]);
		const float x = Vector3::Dot(offset, right);
		const float y = Vector3::Dot(offset, up);
		const float depth = Vector3::Dot(offset, forward);
		const float pixelsX = scaleX * width;
		const float pixelsY = scaleY * height;

		// For visible cars, project the sphere's tangent bounds into pixels.
		const bool inView = depth + radius > 0.0f
			&& fabsf(x) * scaleX <= depth + radius * sqrtf(1.0f + scaleX * scaleX)
			&& fabsf(y) * scaleY <= depth + radius * sqrtf(1.0f + scaleY * scaleY);
		if (inView && depth > radius)
		{
			const float denominator = depth * depth - radiusSq;
			const float diameterX = pixelsX * radius * sqrtf(max(0.0f, denominator + x * x)) / denominator;
			const float diameterY = pixelsY * radius * sqrtf(max(0.0f, denominator + y * y)) / denominator;
			return max(diameterX, diameterY);
		}

		if (visibleOnly)
			return inView ? FLT_MAX : 0.0f;

		// Off-screen cars can still cast shadows. Use distance for their estimate.
		return radius * max(pixelsX, pixelsY) / sqrtf(distanceSq - radiusSq);
	}
}

void Car::UpdateRenderLod(Camera* viewer, Camera* secondary, int secondaryWidth, int secondaryHeight)
{
	if (!viewer)
		return;

	RenderManager* render = RenderManager::GetInstance();
	const Vector3 center = GetPosition();
	const Vector3 size = m_BodyRB.GetCollisionSize();
	float diameter = ProjectedCarDiameter(viewer, center, size,
		render->GetSSBufferWidth(), render->GetSSBufferHeight(), false);
	if (secondary)
	{
		const float secondaryDiameter = ProjectedCarDiameter(secondary, center, size, secondaryWidth, secondaryHeight, true);
		diameter = max(diameter, secondaryDiameter);
	}

	// Pixel diameters at the transition points. Hysteresis avoids flicker.
	constexpr float thresholds[] = { 720.0f, 320.0f, 150.0f, 80.0f };
	while (m_RenderLod < 4 && diameter < thresholds[m_RenderLod] * 0.90f)
		++m_RenderLod;
	while (m_RenderLod > 0 && diameter > thresholds[m_RenderLod - 1] * 1.10f)
		--m_RenderLod;

	int level = min(max(m_RenderLod + m_LodBias, 0), 4);
	auto loaded = [&](int lod)
	{
		return m_BodyRB.IsLodLoaded(lod)
			&& m_TireFLRB.IsLodLoaded(lod) && m_TireFRRB.IsLodLoaded(lod)
			&& m_TireRLRB.IsLodLoaded(lod) && m_TireRRRB.IsLodLoaded(lod)
			&& (lod >= 2 || (m_BrakeFL.IsLodLoaded(lod) && m_BrakeFR.IsLodLoaded(lod)
				&& m_BrakeRL.IsLodLoaded(lod) && m_BrakeRR.IsLodLoaded(lod)));
	};
	// Resolve streaming fallbacks once for both the shadow and color passes.
	while (level < 4 && !loaded(level))
		++level;
	m_DrawingLod = level;

	int shadowLevel = min(m_DrawingLod + 1, 4);
	while (shadowLevel < 4 && !loaded(shadowLevel))
		++shadowLevel;
	m_ShadowLod = shadowLevel;
}

void Car::DrawDepth(Camera* DrawCamera)
{
	// Test a conservative sphere against the shadow camera's clip planes.
	const Matrix44 clipMatrix = DrawCamera->GetViewMatrix() * DrawCamera->GetProjectionMatrix();
	const Vector4 center = Vector3::Transform(clipMatrix, GetPosition());
	const float c[] = { center.X, center.Y, center.Z, center.W };
	for (int plane = 0; plane < 6; ++plane)
	{
		const int axis = plane / 2;
		const float sign = (plane & 1) ? -1.0f : 1.0f;
		const float w = plane == 4 ? 0.0f : 1.0f;
		const float x = w * clipMatrix.M[0][3] + sign * clipMatrix.M[0][axis];
		const float y = w * clipMatrix.M[1][3] + sign * clipMatrix.M[1][axis];
		const float z = w * clipMatrix.M[2][3] + sign * clipMatrix.M[2][axis];
		if (w * c[3] + sign * c[axis] < -3.5f * sqrtf(x*x + y*y + z*z))
			return;
	}
	const int LodLevel = m_ShadowLod;

	m_BodyRB.Draw(DrawCamera, LodLevel);
	m_TireFLRB.Draw(DrawCamera, LodLevel);
	m_TireFRRB.Draw(DrawCamera, LodLevel);
	m_TireRLRB.Draw(DrawCamera, LodLevel);
	m_TireRRRB.Draw(DrawCamera, LodLevel);
	if (LodLevel < 2)
	{
		m_BrakeFL.Draw(DrawCamera, LodLevel);
		m_BrakeFR.Draw(DrawCamera, LodLevel);
		m_BrakeRL.Draw(DrawCamera, LodLevel);
		m_BrakeRR.Draw(DrawCamera, LodLevel);
	}
	if (LodLevel == 0)
	{
		m_SuspensionFL.Draw(DrawCamera);
		m_SuspensionFR.Draw(DrawCamera);
		m_SuspensionRL.Draw(DrawCamera);
		m_SuspensionRR.Draw(DrawCamera);
	}
}



void Car::Draw(Camera* DrawCamera, const Matrix44* rearViewProjection)
{
	RenderManager* render = RenderManager::GetInstance();
	render->SetPipelineState(render->IsPlanarReflectionPass() ? "PlanarCar" :
		(render->IsRearViewPass() ? "RearViewCar" : "Car"));


	const int LodLevel = m_DrawingLod;

	m_BodyRB.Draw(DrawCamera, LodLevel, rearViewProjection, m_DriverPosition);
	
	m_TireFLRB.Draw(DrawCamera, LodLevel);
	m_TireFRRB.Draw(DrawCamera, LodLevel);
	m_TireRLRB.Draw(DrawCamera, LodLevel);
	m_TireRRRB.Draw(DrawCamera, LodLevel);

	if (LodLevel < 2)
	{
		m_BrakeFL.Draw(DrawCamera, LodLevel);
		m_BrakeFR.Draw(DrawCamera, LodLevel);
		m_BrakeRL.Draw(DrawCamera, LodLevel);
		m_BrakeRR.Draw(DrawCamera, LodLevel);
	}
	if (LodLevel == 0)
	{
		m_SuspensionFL.Draw(DrawCamera);
		m_SuspensionFR.Draw(DrawCamera);
		m_SuspensionRL.Draw(DrawCamera);
		m_SuspensionRR.Draw(DrawCamera);
	}

}



//
//void Car::DrawShadow(Camera* DrawCamera)
//{
//	RenderManager* render = RenderManager::GetInstance();
//	render->SetPipelineState("Shadow");
//
//	m_BodyRB.DrawShadow(DrawCamera);
//
//	//m_TireFLRB.DrawShadow(DrawCamera);
//	//m_TireFRRB.DrawShadow(DrawCamera);
//	//m_TireRLRB.DrawShadow(DrawCamera);
//	//m_TireRRRB.DrawShadow(DrawCamera);
//
//}






void Car::DrawUI()
{
	if (m_IsRival) return;



	RenderManager* render = RenderManager::GetInstance();
	render->SetPipelineState("Ui");

	m_Meter.SetRPM(m_Engine.GetOutputAngularSpeed1());
	m_Meter.SetSpeed(m_BodyRB.GetVelocity().Length());

	m_Meter.DrawUI();


}



void Car::WriteTelemetry(std::ostream& out, Field* field)
{
	const auto& line = field->GetModel()->GetRacingLine();
	const size_t i = m_AutoLineIndex, n = line.size();
	const Vector3 pos = GetPosition(), v = GetVelocity(), forward = GetDirection();
	const Vector3 omega = m_BodyRB.GetAngularVelocityWorld();
	Vector3 tangent = line[(i + 1) % n].Smooth - line[(i + n - 1) % n].Smooth;
	tangent.Y = 0;
	tangent.Normalize();
	const float lateral = Vector3::Cross(tangent, pos - line[i].Smooth).Y;
	const float heading = atan2f(Vector3::Cross(tangent, forward).Y, Vector3::Dot(tangent, forward));
	constexpr float deg = 180.0f / PI;
	out << i << ',' << pos.X << ',' << pos.Y << ',' << pos.Z << ','
		<< v.X << ',' << v.Y << ',' << v.Z << ',' << v.Length() * 3.6f << ',' << m_TargetSpeed * 3.6f << ','
		<< lateral << ',' << heading * deg << ',' << omega.Y * deg << ',' << line[i].Curvature << ','
		<< Vector3::Dot(v, GetRight()) << ','
		<< m_TargetSteering * AutoPlay::SteeringWheelHalfRangeDegrees << ','
		<< -m_SteeringAngle * m_ActiveSteeringGearRatio * deg << ','
		<< m_Throttle << ',' << m_Brake << ',' << m_TcsThrottleLimit << ','
		<< (m_AutomaticModeActive ? m_TorqueConverter.GetLockup() : m_ClutchRatio) << ','
		<< m_Transmission.GetGear() << ',' << m_Engine.GetOutputAngularSpeed1() * 30 / PI << ','
		<< m_Transmission.GetGearRatio() << ',' << m_Transmission.GetInputAngularSpeed1() * 30 / PI << ','
		<< m_Clutch.GetRequiredTorque() << ',' << m_Clutch.GetOutputTorque1() << ',' << m_Clutch.GetCapacity() << ','
		<< (m_AutomaticModeActive ? "AT" : "MT") << ',' << m_TorqueConverter.GetLockup() << ','
		<< m_TorqueConverter.GetSpeedRatio() << ',' << -m_TorqueConverter.GetInputTorque1() << ','
		<< m_TorqueConverter.GetOutputTorque1();
	// Positive slip denotes wheelspin, negative slip denotes braking slip.
	TireRB* const wheels[] = { &m_TireFLRB, &m_TireFRRB, &m_TireRLRB, &m_TireRRRB };
	const float direction = m_Transmission.GetGearRatio() < 0.0f ? -1.0f : 1.0f;
	for (TireRB* wheel : wheels)
	{
		const Vector3 rolling = Vector3::Cross(wheel->GetMatrix().Right(), m_BodyRB.GetMatrix().Up());
		const Vector3 wheelVelocity = v + Vector3::Cross(omega, wheel->GetPosition() - pos);
		const float roadSpeed = Vector3::Dot(wheelVelocity, rolling) / max(0.001f, rolling.Length());
		out << ',' << DrivingAssists::TractionSlip(roadSpeed,
			wheel->GetInputAngularSpeed1() * wheel->GetRadius(), direction);
	}
	for (float scale : m_AbsBrakeScale) out << ',' << scale;
	out << ',' << m_EscBrakeApplied;
	for (TireRB* wheel : wheels) out << ',' << wheel->GetGripLoad();
	for (TireRB* wheel : wheels) out << ',' << (wheel->IsGrounded() ? 1 : 0);
	out << ',' << m_BodyRB.GetContactCount() << ',' << m_SkidPower << '\n';
}
