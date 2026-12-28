#pragma once

#include "Camera.h"


class CarCamera : public Camera
{

private:
	class Car* m_TargetCar{};
	bool m_LockViewMode{};
	bool m_GamepadOrbitEnabled{};
	float m_AutoOrbitSpeed{};

	std::vector<Vector3> m_Location;
	std::vector<unsigned int> m_LocationStation;

	bool m_Tsukuba{};
	int m_CourseView{};
	bool m_HasPreviousFrame{};
	bool m_CameraCut = true;
	int m_PreviousViewMode = -1;
	int m_PreviousAAMode = -1;
	int m_PreviousCourseView = -1;
	float m_PreviousFocalLength = 0.0f;
	Vector3 m_PreviousForward{};
	Vector3 m_SavedPosition{};
	float m_SavedFocalLength{};
	float m_SavedFocalBlur{};
	float m_DriverLookYaw{};
	float m_DriverLookPitch{};
	float m_DriverMouseYaw{};
	float m_DriverMousePitch{};

	Vector3		m_DronePosition;
	Vector3		m_DroneRotationSpeed;

	Vector3		m_TargetRotation;
	float		m_TargetDistance{};

public:


	CarCamera();
	void SetTargetCar(class Car* car) { m_TargetCar = car; }
	void SetLockViewMode(bool locked) { m_LockViewMode = locked; }
	void SetGamepadOrbitEnabled(bool enabled) { m_GamepadOrbitEnabled = enabled; }
	void SetAutoOrbitSpeed(float radiansPerSecond) { m_AutoOrbitSpeed = radiansPerSecond; }
	void SetOrbitDistance(float distance) { m_Distance = m_TargetDistance = distance; }

	void Update() override { Update(1.0f / 600.0f); }
	void Update(float dt);
	void PreDraw();
	void Draw();
	void DrawDebug();

	void ResetChase(Vector3 carPosition, Vector3 carDirection);
	void SetLoacation(class Field* CameraField);

};

