#pragma once

#include <string>
#include <vector>

#include "GameObject.h"

#include "RigidBody.h"
#include "BodyRB.h"
#include "Engine.h"
#include "Clutch.h"
#include "TorqueConverter.h"
#include "SportShift.h"
#include "Transmission.h"
#include "Differential.h"
#include "TireRB.h"
#include "Brake.h"
#include "Suspension.h"
#include "Meter.h"
#include "EngineSound.h"




struct INPUT_STATE
{
	//Vector2 AxisL;
	//Vector2 AxisR;
	float	Steering;
	float	Accel;
	float	Brake;
	bool	UpshiftThrottleCut{};
	float	BlipThrottle = -1.0f;
	bool	ShiftUp;
	bool	ShiftDown;
	bool	ShiftUpRelease;
	bool	ShiftDownRelease;
	bool	AutomaticTransmission{};
};

struct BodyPaintOption
{
	std::string Name;
	Vector3 Color{};
	float Metallic{};
	float Roughness{};
};




class Car : public GameObject
{
	protected:


		BodyRB			m_BodyRB;

		Engine			m_Engine;
		EngineSound		m_EngineSound;


		Clutch			m_Clutch;
		TorqueConverter m_TorqueConverter;
		Transmission	m_Transmission;
		Differential	m_DifferentialCenter;
		Differential	m_DifferentialFront;
		Differential	m_DifferentialRear;

		TireRB		m_TireFLRB;
		TireRB		m_TireFRRB;
		TireRB		m_TireRLRB;
		TireRB		m_TireRRRB;

		Brake		m_BrakeFL;
		Brake		m_BrakeFR;
		Brake		m_BrakeRL;
		Brake		m_BrakeRR;

		Suspension	m_SuspensionFL;
		Suspension	m_SuspensionFR;
		Suspension	m_SuspensionRL;
		Suspension	m_SuspensionRR;

		Meter		m_Meter;


		float		m_Throttle{};
		float		m_ClutchRatio{};
		bool m_MtShiftClutchActive{};
		float		m_SteeringAngle{};
		float		m_Brake{};
		std::string m_CarDataPath;
		std::vector<BodyPaintOption> m_BodyPaintOptions;
		bool m_UseAutomaticTransmission{};
		bool m_AutomaticModeActive{};
		float m_AtShiftElapsed{};
		float m_AtShiftDuration{};
		float m_AtShiftCooldown{};
		int m_AtTargetGear{};
		float m_AtTorqueScale = 1.0f;
		bool m_AtShiftIsDown{};
		float m_AtBlipThrottle = -1.0f;
		float m_AtLastEngineRpm{};
		float m_AtRpmRate{};
		SportShift::State m_SportShift;

		void SetTransmissionMode(bool automatic);
		void UpdateAutomaticTransmission(const INPUT_STATE& input, bool acceptInput, float dt);

		bool		m_TcsEnabled = true;
		bool		m_AbsEnabled = true;
		bool		m_EscEnabled = true;
		float		m_EscStrength = 50.0f;
		bool		m_TcsActive{};
		float		m_TcsThrottleLimit = 1.0f;
		float		m_TcsIntegral{};
		float		m_TcsSlip[4]{};
		float		m_TcsFilteredSlip[4]{};
		bool		m_TcsDriven[4]{};
		float		m_AbsBrakeScale[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		int			m_EscBrakeWheel = -1;
		float		m_EscBrakeApplied{};
		float		m_EscBrakeScale = 1.0f;
		float		m_EscTargetYawRate{};
		float		m_EscYawRate{};

		bool IsAbsActive() const
		{
			return m_AbsEnabled && m_Brake > 0.0f && (m_AbsBrakeScale[0] < 1.0f || m_AbsBrakeScale[1] < 1.0f
				|| m_AbsBrakeScale[2] < 1.0f || m_AbsBrakeScale[3] < 1.0f);
		}
		bool IsEscActive() const { return m_EscEnabled && m_EscBrakeApplied > 0.0f; }

		bool		m_ShitUp{};
		bool		m_ShitDown{};



		bool			m_SoundEnable{};
		bool			m_SoundInitialized{};
		bool m_AudioWasPlaying{};
		bool m_EngineOnly{};
		float m_RivalSoundElapsed{};
		void UpdateAudio(float dt, class Scene* scene);
		void UpdateRivalSound(float dt, class Scene* scene);
		int				m_SoundIndexBrake{};
		int				m_SoundIndexEngineNoise{};
		int				m_SoundIndexEngineRedNoise{};
		int				m_SoundIndexGear{};


		bool			m_ButtonLeft{};
		bool			m_ButtonRight{};
		bool			m_ButtonDown{};
		bool			m_ButtonUp{};



		Vector3			m_DriverPosition;


		bool								m_Replay{};
		int									m_ReplayFrame{};
		size_t m_GridReplayFrame{};
		bool m_GridShiftUpHeld{}, m_GridShiftDownHeld{};
		bool m_IsRival{};
		size_t m_DriverIndex{};
		float m_TrafficSpeedLimit = 1000.0f;
		float m_TrafficBrakeFeed{}, m_TrafficThrottleFeed{}, m_LastThrottleRequest{};
		float m_LaneOffset{}, m_RequestedLaneOffset{};
		float m_DriverThrottle{};
		bool m_AutoPlay{};
		int								m_AutoPlayTestProfile{};
		float							m_AutoPlayThrottleCap = 1.0f;
		int								m_AutoShiftCooldown{};
		bool							m_AutoUpshiftPending{};
		float							m_DownshiftTime{};
		float							m_TargetSpeed{}, m_TargetSteering{};
		int								m_AutoLineIndex = -1;
		static std::vector<INPUT_STATE>		m_InputHistory;
		static std::vector<float> m_GridThrottleHistory;


		bool			m_JackUp{};
		int				m_Frame{};


		float			m_SmokeEnergy[4]{};
		Vector3			m_SmokePosition[4]{};
		double			m_SmokeElapsed{};
		float			m_SkidPower{};

		int				m_LodBias{};
		int m_RenderLod{};
		int m_DrawingLod{};
		int m_ShadowLod{};

		float			m_KeybordSteering{};

		float			m_SteeringGearRatio = 15.1f;
		float			m_VariableSteeringRatio = 0.2f;
		float			m_ActiveSteeringGearRatio{};



	public:
		explicit Car(bool soundEnable = true, bool engineOnly = false, const std::string& carId = "DB06");
		~Car();

		void InitPositionRotation(Vector3 Position, float Rotation, class Field* Ground = nullptr);

		void PrepareGridStart();
		void UpdateGridRev(float dt);
		void Update( bool Control, bool Input, float dt );
		void WriteTelemetry(std::ostream& out, class Field* field);
		void PreDraw() override;
		const TEXTURE* GetNumberTexture() const { return m_Meter.GetNumberTexture(); }
		void UpdateRenderLod(class Camera* viewer, Camera* secondary = nullptr, int secondaryWidth = 0, int secondaryHeight = 0);
		void SetLodBias(int bias) { m_LodBias = bias; }
		int GetRenderLod() const { return m_DrawingLod; }
		void DrawDepth(class Camera* DrawCamera);
		void Draw(class Camera* DrawCamera, const Matrix44* rearViewProjection=nullptr);
		void DrawDebug() override;
		//void DrawShadow(class Camera* DrawCamera);
		void DrawUI() override;

		Vector3 GetPosition(){ return m_BodyRB.GetPosition(); }
		Vector3 GetDirection() { return m_BodyRB.GetMatrix().Front(); }
		Vector3 GetRight() { return m_BodyRB.GetMatrix().Right(); }
		Vector3 GetUp() { return m_BodyRB.GetMatrix().Up(); }
		Matrix44 GetRotationMatrix() { return m_BodyRB.GetMatrix(); }
		Vector3 GetVelocity() { return m_BodyRB.GetVelocity(); }
		bool CanCollideWithCars() const { return !m_JackUp && m_Frame >= 60; }
		void TranslateForCollision(Vector3 offset);



		Vector3 GetDriverPosition() { return m_DriverPosition; }


		void SetReplay(bool Replay);
		void SetAudioPaused(bool paused);
		static bool HasReplayData() { return !m_InputHistory.empty(); }
		bool IsReplayFinished() const { return m_Replay && static_cast<size_t>(m_ReplayFrame) >= m_InputHistory.size(); }
		void SetAutomaticTransmission(bool automatic) { m_UseAutomaticTransmission = automatic; }
		bool SetBodyColor(int index);
		const std::vector<BodyPaintOption>& GetBodyPaintOptions() const { return m_BodyPaintOptions; }
		void SetDrivingAssists(bool abs, bool tcs, bool esc) { m_AbsEnabled = abs; m_TcsEnabled = tcs; m_EscEnabled = esc; }
		void SetAutoPlayTestProfile(int profile) { m_AutoPlayTestProfile = profile; }
		void SetAutoPlayThrottleCap(float cap) { m_AutoPlayThrottleCap = cap; }
		void SetAutoPlay(bool AutoPlay) { m_AutoPlay = AutoPlay; m_DriverThrottle = 0; m_DownshiftTime = 0; m_AutoLineIndex = -1; m_AutoShiftCooldown = 0; m_AutoUpshiftPending = false; }
		bool IsAutoPlay() const { return m_AutoPlay; }
		void SetRival(const MATERIAL& paint, size_t driverIndex)
		{
			m_IsRival = true;
			m_DriverIndex = driverIndex;
			m_BodyRB.SetPaintMaterial(paint);
			SetAutoPlay(true);
		}
		void SetGridLaneOffset(float offset) { m_LaneOffset = m_RequestedLaneOffset = offset; }
		float GetLaneOffset() const { return m_LaneOffset; }
		void SetTrafficSpeedLimit(float speed)
		{
			m_TrafficSpeedLimit = speed;
			if (speed >= 1000.0f) m_TrafficBrakeFeed = m_TrafficThrottleFeed = m_RequestedLaneOffset = 0;
		}
		void SetTrafficControl(float speed, float brake, float throttle, float laneOffset)
		{
			m_TrafficSpeedLimit = speed;
			m_TrafficBrakeFeed = brake;
			m_TrafficThrottleFeed = throttle;
			m_RequestedLaneOffset = laneOffset;
		}
		float GetBrakeRequest() const { return m_Brake; }
		float GetThrottleRequest() const { return m_LastThrottleRequest; }
		float GetTrafficSpeedLimit() const { return m_TrafficSpeedLimit; }
		void SetRivalAudible(bool audible)
		{
			if (m_SoundInitialized && !audible)
			{
				m_EngineSound.SetVolume(0.0f);
				m_EngineSound.SetPlaying(false);
			}
		}
		void SetSoundEnable(bool SoundEnable) { m_SoundEnable = SoundEnable; }
		void SetJackUp(bool JackUp) { m_JackUp = JackUp; }


		BodyRB* GetBodyRB(){ return &m_BodyRB; }
		TireRB* GetTireFLRB(){ return &m_TireFLRB; }
		TireRB* GetTireRLRB(){ return &m_TireRLRB; }
		TireRB* GetTireRRRB(){ return &m_TireRRRB; }
		TireRB* GetTireFRRB(){ return &m_TireFRRB; }
};
