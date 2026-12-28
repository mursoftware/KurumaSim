#include "Pch.h"
#include "Main.h"
#include "GameManager.h"
#include "InputManager.h"
#include "RenderManager.h"
#include "CarCamera.h"
#include "Car.h"
#include "Field.h"

#include "GameScene.h"




CarCamera::CarCamera()
{
	m_Position = Vector3{ 10.0f, 0.0f, 0.0f };
	m_Target = Vector3{ 0.0f, 0.5f, 0.0f };
	m_Rotation = Vector3{ 0.0f, 1.0f, 0.0f };
	m_TargetRotation = m_Rotation;
	m_Distance = 5.0f;
	m_TargetDistance = m_Distance;

	m_DronePosition = Vector3{ 10.0f, 0.0f, 0.0f };
	m_DroneRotationSpeed = Vector3{ 0.0f, 0.0f, 0.0f };


	m_AutoExposure = false;
	m_Exposure = 12.0f;
	//m_Gamma = 2.2f;
	m_Gamma = 1.2f;
	m_Vignette = 0.3f;
	m_LensFlare = 1.0f;
	m_TemporalRatio = 1.0f;
	m_MotionBlurCount = 4;
	m_MotionBlur = 0.5f;
	m_FocalBlur = 50.0f;



	{
		std::string path;
		path = ".\\Setting.ini";

		m_AntiAliasng = GetPrivateProfileInt("RENDER", "ANTI_ALIASING", 0, path.c_str());
	}

}






void CarCamera::ResetChase(Vector3 carPosition, Vector3 carDirection)
{
	m_ViewMode = 0;
	m_Position = carPosition - carDirection * 6.5f + Vector3(0.0f, 1.6f, 0.0f);
	m_Target = carPosition + Vector3(0.0f, 1.6f, 0.0f);
	m_Up = Vector3(0.0f, 1.0f, 0.0f);
}

void CarCamera::Update(float dt)
{
	GameManager* gameManager = GameManager::GetInstance();
	InputManager* inputManager = InputManager::GetInstance();



	// Allow the headless renderer to validate the cockpit mirrors.
	const bool captureMirrors = capturePath && GetEnvironmentVariableW(L"KURUMA_CAPTURE_MIRRORS", nullptr, 0) > 0;
	if (captureMirrors)
	{
		m_ViewMode = 1;
		m_FocalLength = 16.0f;
		m_FocalBlur = 0.0f;
	}

	// Optional headless replay shot for shadow validation.
	if (capturePath && !captureMirrors)
	{
		wchar_t value[32]{};
		const DWORD count = GetEnvironmentVariableW(L"KURUMA_SHADOW_REPLAY_DISTANCE", value, _countof(value));
		if (count > 0 && count < _countof(value))
		{
			const float distance = wcstof(value, nullptr);
			if (distance >= 7.0f && distance <= 300.0f)
			{
				Car* car = gameManager->GetScene()->GetGameObject<Car>();
				const Vector3 position = car->GetPosition();
				const Vector3 direction = car->GetDirection();
				const Vector3 right = car->GetRight();
				m_ViewMode = 4;
				m_Position = position - direction * (distance * 0.8f)
					+ right * (distance * 0.6f) + Vector3(0, 5.4f, 0);
				m_Target = position + Vector3(0, 0.55f, 0);
				m_Up = Vector3(0, 1, 0);
				m_FocalLength = min(max(distance * 5.0f, 35.0f), 600.0f);
				m_FocalBlur = 0;
				return;
			}
		}
	}

	// Stationary course views are independent of the trackside replay cameras.
	if (!captureMirrors && (capturePath || (m_Tsukuba && (m_ViewMode == 0 || m_ViewMode == 6))))
	{
		struct Shot { Vector3 eye, target; float lens; };
		static const Shot shots[] = {
			{{-8,1.44f,-6}, {-38,4.16f,2}, 28},
			{{-34.2f,1.78f,12.5f}, {-49,3.28f,15.8f}, 28},
			{{-61,1.69f,11.42f}, {-70,2.42f,17.44f}, 24},
			{{63,.78f,80.17f}, {65.98f,.43f,86.31f}, 25},
			{{-107.02f,1.07f,133.02f}, {-117.1f,4.48f,149.82f}, 26},
			{{-315.43f,2.37f,302.06f}, {-360.29f,3.70f,313.16f}, 30},
			{{-179.14f,1.8f,281.26f}, {-124.8f,2.40f,255.82f}, 36},
			{{-106.33f,1.55f,250.48f}, {-70.04f,2.38f,231.29f}, 29}
		};
		auto velocity = gameManager->GetScene()->GetGameObject<Car>()->GetVelocity();
		const bool moving = velocity.X * velocity.X + velocity.Z * velocity.Z > .04f;
		if (capturePath)
		{
			m_ViewMode = 6;
			m_CourseView = captureView;
		}
		else if (!moving && inputManager->GetKeyTrigger(VK_F6))
		{
			if (m_ViewMode == 0)
			{
				m_SavedPosition = m_Position;
				m_SavedFocalLength = m_FocalLength;
				m_SavedFocalBlur = m_FocalBlur;
				m_CourseView = 0;
				m_ViewMode = 6;
			}
			else
				++m_CourseView;
		}
		if (m_ViewMode == 6)
		{
			if (!moving && m_CourseView < int(_countof(shots)) &&
				!inputManager->GetKeyTrigger('W') && !inputManager->GetKeyTrigger('S') &&
				!inputManager->GetButtonTrigger(8) && !inputManager->GetButtonTrigger(9))
			{
				const Shot& shot = shots[m_CourseView];
				m_Position = shot.eye;
				m_Target = shot.target;
				m_Up = Vector3(0.0f, 1.0f, 0.0f);
				m_FocalLength = shot.lens;
				m_FocalBlur = 0;
				return;
			}
			m_ViewMode = 0;
			m_Position = m_SavedPosition;
			m_FocalLength = m_SavedFocalLength;
			m_FocalBlur = m_SavedFocalBlur;
		}
	}

	bool changeViewMode = false;
	if (!m_LockViewMode && (inputManager->GetButtonTrigger(8) || inputManager->GetKeyTrigger('W')))
	{
		m_ViewMode++;
		if (m_ViewMode > 5)
			m_ViewMode = 0;

		changeViewMode = true;
	}
	if (!m_LockViewMode && (inputManager->GetButtonTrigger(9) || inputManager->GetKeyTrigger('S')))
	{
		m_ViewMode--;
		if (m_ViewMode < 0)
			m_ViewMode = 5;

		changeViewMode = true;
	}


	if (changeViewMode)
	{

		if (m_ViewMode == 1)
		{
			m_DriverLookYaw = 0.0f;
			m_DriverLookPitch = 0.0f;
			m_DriverMouseYaw = 0.0f;
			m_DriverMousePitch = 0.0f;
			m_FocalBlur = 0.0f;
			m_FocalLength = 16.0f;
			//m_Exposure = -0.8f;
		}
		else
		{
			m_FocalBlur = 50.0f;
			m_FocalLength = 35.0f;
			//m_Exposure = -0.5f;
		}

	}

	if (m_ViewMode == 4)
		m_FocalBlur = 300.0f;



	Scene* scene = gameManager->GetScene();
	Car* car = m_TargetCar ? m_TargetCar : scene->GetGameObject<Car>();
	Field* field = scene->GetGameObject<Field>();
	Vector3 playerPosition = car->GetPosition();
	//	Vector3 playerRotation = player->getRotation();

	Vector3 playerDirection = car->GetDirection();
	Vector3 playerRight = car->GetRight();
	// XInput D-pad left and right.
	const float lookHorizontal = m_LockViewMode ? 0.0f : (inputManager->GetButtonPress(11) ? 1.0f : 0.0f)
		- (inputManager->GetButtonPress(10) ? 1.0f : 0.0f);
	//float playerSpeed = player->GetSpeed();



	if (m_ViewMode == 0)
	{
		//Third Person View


		m_Up = Vector3(0.0f, 1.0f, 0.0f);


		m_Target = playerPosition;


		Vector3 vec, nvec, pos;
		float len;

		playerPosition.Y += 1.3f;

		vec = playerPosition - m_Position;
		len = vec.Length();
		nvec = vec / len;

		//if( len > 5.5f && !rot )
		{
			m_Position += nvec * (len - 6.5f);
		}/*
		else
		{
			pos.X = playerPosition.X + cosf( Rotation.Y ) * 5.0f;
			pos.Z = playerPosition.Z + sinf( Rotation.Y ) * 5.0f;
			pos.Y = playerPosition.Y;
			Position -= (Position - pos) * 0.1f;
		}*/

		if (m_Position.Y < playerPosition.Y)
			m_Position.Y = playerPosition.Y;

		m_Target.X = playerPosition.X;// -cosf(playerRotation.Y + Rotation.Y) * 2.0f;
		m_Target.Z = playerPosition.Z;// -sinf(playerRotation.Y + Rotation.Y) * 2.0f;
		//Target.Y = -sinf( playerRotation.X ) * 5.0f + 1.0;
		m_Target.Y = 0.5;


		m_Target = playerPosition;// +playerDirection * playerSpeed * 10.0f;
		m_Target.Y = m_Position.Y - 1.0f;
	}
	else if (m_ViewMode == 1)
	{
		//First Person View

		m_Up = car->GetUp();

		Vector3 driverPosition = car->GetDriverPosition();
		m_Position = playerPosition + playerRight * driverPosition.X + playerDirection * driverPosition.Z + m_Up * driverPosition.Y;


		Vector3 velocity = m_Position - m_OldPosition;
		Vector3 acc = velocity - m_OldVelocity;

		m_OldVelocity = velocity;
		m_OldPosition = m_Position;

		//m_Position += -acc * 20.0f;

		if (inputManager->GetKeyPress(VK_RBUTTON))
		{
			const POINT mouseMove = inputManager->GetMouseMove();
			m_DriverMouseYaw = min(max(m_DriverMouseYaw + mouseMove.x * 0.0025f, -1.35f), 1.35f);
			m_DriverMousePitch = min(max(m_DriverMousePitch - mouseMove.y * 0.0025f, -0.55f), 0.55f);
		}
		else
		{
			m_DriverMouseYaw = 0.0f;
			m_DriverMousePitch = 0.0f;
		}

		const float targetYaw = lookHorizontal != 0.0f ? lookHorizontal * 1.15f : m_DriverMouseYaw;
		const float blend = 1.0f - expf(-10.0f * max(dt, 0.0f));
		m_DriverLookYaw += (targetYaw - m_DriverLookYaw) * blend;
		m_DriverLookPitch += (m_DriverMousePitch - m_DriverLookPitch) * blend;
		const Vector3 look = playerDirection * cosf(m_DriverLookYaw) + playerRight * sinf(m_DriverLookYaw);
		m_Target = m_Position + look * cosf(m_DriverLookPitch) + m_Up * sinf(m_DriverLookPitch);
	}
	else if (m_ViewMode == 2)
	{
		//around view

		const bool mouseOrbit = inputManager->GetKeyPress(VK_RBUTTON);
		Vector2 orbitStick{};
		bool stickOrbit = false;
		if (m_GamepadOrbitEnabled && !mouseOrbit)
		{
			const Vector2 stick = inputManager->GetAxisRight();
			const float magnitude = sqrtf(stick.X * stick.X + stick.Y * stick.Y);
			const float deadZone = static_cast<float>(XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE) / SHRT_MAX;
			if (magnitude > deadZone)
			{
				const float scale = min(1.0f, (magnitude - deadZone) / (1.0f - deadZone)) / magnitude;
				orbitStick = Vector2(stick.X * scale, stick.Y * scale);
				stickOrbit = true;
			}
		}

		if (mouseOrbit)
		{
			const POINT mouseMove = inputManager->GetMouseMove();

			m_TargetRotation.Y += mouseMove.x * 0.002f;
			m_TargetRotation.X += mouseMove.y * 0.002f;
		}
		else if (stickOrbit)
		{
			const float elapsed = max(dt, 0.0f);
			m_TargetRotation.Y += orbitStick.X * 1.4f * elapsed;
			m_TargetRotation.X = min(0.35f, max(-0.08f, m_TargetRotation.X + orbitStick.Y * 0.8f * elapsed));
		}
		else if (lookHorizontal == 0.0f)
			m_TargetRotation.Y += m_AutoOrbitSpeed * max(dt, 0.0f);
		if (m_LockViewMode)
			m_TargetRotation.X = min(0.26f, max(-0.08f, m_TargetRotation.X));

		m_TargetRotation.Y -= lookHorizontal * 1.8f * dt;
		if (m_AutoOrbitSpeed != 0.0f && fabsf(m_TargetRotation.Y) > PI)
		{
			const float wrappedYaw = remainderf(m_TargetRotation.Y, 2.0f * PI);
			m_Rotation.Y += wrappedYaw - m_TargetRotation.Y;
			m_TargetRotation.Y = wrappedYaw;
		}

		const float blend = 1.0f - expf(-30.0f * max(dt, 0.0f));
		m_Rotation += (m_TargetRotation - m_Rotation) * blend;

		//m_TargetRotation.Y += 0.0001f;

		if (InputManager::GetInstance()->GetKeyPress(VK_MBUTTON))
		{
			POINT mouseMove = InputManager::GetInstance()->GetMouseMove();
			m_TargetDistance += mouseMove.y * 0.02f;
		}
		m_Distance += (m_TargetDistance - m_Distance) * 0.05f;


		m_Up = car->GetUp();

		m_Target = Vector3(0.0f, 0.8f, 0.0f);
		m_Position.X = m_Target.X + cosf(m_Rotation.X) * sinf(m_Rotation.Y) * m_Distance;
		m_Position.Z = m_Target.Z + cosf(m_Rotation.X) * cosf(m_Rotation.Y) * m_Distance;
		m_Position.Y = m_Target.Y + sinf(m_Rotation.X) * m_Distance;

	}
	else if (m_ViewMode == 3)
	{
		//Tire View

		m_Up = car->GetUp();

		m_Position = playerPosition + playerRight * 1.2f + playerDirection * -2.6f + m_Up * -0.1f;
		m_Target = m_Position + playerDirection;

	}
	else if (m_ViewMode == 4)
	{
		// Replay camera: keep the car centered above trackside barriers.
		m_Up = Vector3(0.0f, 1.0f, 0.0f);

		float minLength = 10000.0f;


		Vector3 oldPosition = m_Position;
		const auto& racingLine = field->GetModel()->GetRacingLine();
		const bool canUseLineDistance = !racingLine.empty()
			&& m_LocationStation.size() == m_Location.size();
		if (canUseLineDistance && !m_Location.empty())
		{
			// Compare route stations so a nearby parallel section cannot steal the shot.
			size_t carStation = 0;
			float nearestLineDistanceSq = FLT_MAX;
			for (size_t station = 0; station < racingLine.size(); ++station)
			{
				const Vector3 delta = playerPosition - racingLine[station].Position;
				const float distanceSq = delta.LengthSq();
				if (distanceSq < nearestLineDistanceSq)
				{
					carStation = station;
					nearestLineDistanceSq = distanceSq;
				}
			}

			size_t nearestCamera = 0;
			size_t nearestStationDistance = racingLine.size();
			for (size_t camera = 0; camera < m_Location.size(); ++camera)
			{
				const size_t cameraStation = m_LocationStation[camera] % racingLine.size();
				const size_t stationDifference = cameraStation > carStation
					? cameraStation - carStation : carStation - cameraStation;
				const size_t lineDistance = min(stationDifference, racingLine.size() - stationDifference);
				if (lineDistance < nearestStationDistance)
				{
					nearestCamera = camera;
					nearestStationDistance = lineDistance;
				}
			}
			m_Position = m_Location[nearestCamera];
		}
		else
		{
			for (auto location : m_Location)
			{
				float length = (playerPosition - location).Length();
				if (length < minLength)
				{
					m_Position = location;
					minLength = length;
				}
			}
		}

		if (m_Location.empty())
		{
			m_Position = playerPosition - playerDirection * 8.0f + playerRight * 4.0f + Vector3(0.0f, 5.4f, 0.0f);
		}
		else
		{
			// Keep the authored trackside height so fences and low walls stay below the lens.
			m_Position.Y = max(m_Position.Y, playerPosition.Y + 5.4f);
		}

		m_Target = playerPosition + Vector3(0.0f, 0.55f, 0.0f);

		// If a solid track barrier crosses the shot, lift the camera until the view clears.
		const Vector3 basePosition = m_Position;
		Vector3 hitPosition, hitNormal;
		bool clearView = false;
		for (float lift = 0.0f; lift <= 12.0f; lift += 1.5f)
		{
			m_Position = basePosition + Vector3(0.0f, lift, 0.0f);
			if (!field->RayHitCheck(m_Position, m_Target - m_Position, &hitPosition, &hitNormal))
			{
				clearView = true;
				break;
			}
		}

		// Use a high rear three-quarter angle if the fixed trackside point stays blocked.
		if (!clearView)
		{
			const Vector3 fallbackPosition = playerPosition - playerDirection * 10.0f
				+ playerRight * 5.0f + Vector3(0.0f, 8.0f, 0.0f);
			for (float lift = 0.0f; lift <= 12.0f; lift += 2.0f)
			{
				m_Position = fallbackPosition + Vector3(0.0f, lift, 0.0f);
				if (!field->RayHitCheck(m_Position, m_Target - m_Position, &hitPosition, &hitNormal))
					break;
			}
		}

		minLength = (playerPosition - m_Position).Length();

		if ((oldPosition - m_Position).LengthSq() > 1.0f)
			changeViewMode = true;

		m_FocalLength = minLength * 5.0f;

		m_FocalLength = min(m_FocalLength, 600.0f);
		m_FocalLength = max(m_FocalLength, 35.0f);
	}
	else if (m_ViewMode == 5)
	{
		//drone view

		m_Up = Vector3(0.0f, 1.0f, 0.0f);

		m_DroneRotationSpeed.Y += lookHorizontal * (0.03f * dt);
		if (inputManager->GetKeyPress(VK_RBUTTON))
		{
			const POINT mouseMove = inputManager->GetMouseMove();
			m_Rotation.Y += mouseMove.x * 0.002f;
			m_Rotation.X -= mouseMove.y * 0.002f;
		}
		const float ticks = max(dt, 0.0f) * 600.0f;
		m_DroneRotationSpeed *= powf(0.99f, ticks);
		m_Rotation += m_DroneRotationSpeed * ticks;


		m_DronePosition.Y -= inputManager->GetTriggerLeft() * 0.005f;
		m_DronePosition.Y += inputManager->GetTriggerRight() * 0.005f;

		m_DronePosition += Vector3(-sinf(m_Rotation.Y), 0.0f, -cosf(m_Rotation.Y)) * inputManager->GetAxisLeft().X * 0.01f;
		m_DronePosition += Vector3(cosf(m_Rotation.Y), 0.0f, -sinf(m_Rotation.Y)) * inputManager->GetAxisLeft().Y * 0.01f;


		m_Position += ((playerPosition + m_DronePosition) - m_Position) * 0.005f;


		m_Target = m_Position 
			+ Vector3(cosf(m_Rotation.Y) * cosf(m_Rotation.X), 
					sinf(m_Rotation.X), 
					-sinf(m_Rotation.Y) * cosf(m_Rotation.X));

	}


/*
	if (changeViewMode)
	{
		PreDraw();
	}
*/

}



Vector2 g_Halton[] =
{
	{0.000000f, 0.000000f},
	{0.500000f, 0.333333f},
	{0.250000f, 0.666667f},
	{0.750000f, 0.111111f},
	{0.125000f, 0.444444f},
	{0.625000f, 0.777778f},
	{0.375000f, 0.222222f},
	{0.875000f, 0.555556f},
	{0.062500f, 0.888889f},
	{0.562500f, 0.037037f},
};


float Halton(int index, int radix)
{
	float result = 0.0f;
	float fraction = 1.0f / float(radix);


	while (index > 0)
	{
		result += float(index % radix) * fraction;

		index /= radix;
		fraction /= float(radix);
	}

	return result;
}



void CarCamera::PreDraw()
{
	RenderManager::GetInstance()->SetSceneMSAAEnabled(m_AntiAliasng == 2);
	float ox = (float)rand() / RAND_MAX * 0.001f;
	float oy = (float)rand() / RAND_MAX * 0.001f;
	float oz = (float)rand() / RAND_MAX * 0.001f;



	m_OldViewMatrix = m_ViewMatrix;
	m_OldDrawPosition = m_DrawPosition;
	m_ViewMatrix = Matrix44::LookAt(m_Position, m_Target, m_Up);




	m_DrawPosition = m_Position;

	m_OldProjectionMatrix = m_ProjectionMatrix;


	float width = (float)RenderManager::GetInstance()->GetBackBufferWidth();
	float height = (float)RenderManager::GetInstance()->GetBackBufferHeight();

	float sswidth = (float)RenderManager::GetInstance()->GetSSBufferWidth();
	float ssheight = (float)RenderManager::GetInstance()->GetSSBufferHeight();

	float fov = atan2(24.0f, m_FocalLength);
	float aspect = (float)width / height;
	m_ProjectionMatrix = Matrix44::PerspectiveFov(fov, aspect, 0.5f, 800.0f);



	float dx{}, dy{};


	switch (m_AntiAliasng)
	{
		case 0://None
		{

			break;
		}

		case 1://FXAA
		{

			break;
		}



		case 2://TAA
		{
			static int haltonIndex;
			haltonIndex = (haltonIndex + 1) % 32;
			m_TaaFrame = haltonIndex;

			dx = (Halton(haltonIndex, 2) - 0.5f) * 2.0f / sswidth;
			dy = (Halton(haltonIndex, 3) - 0.5f) * 2.0f / ssheight;

			// Reduce the jitter radius when the scene already has four coverage samples.
			if (RenderManager::GetInstance()->IsSceneMSAAEnabled())
			{
				dx *= 0.5f;
				dy *= 0.5f;
			}

			break;
		}


		case 3://TSR
		{
			static int haltonIndex;
			haltonIndex = (haltonIndex + 1) % 32;

			dx = (Halton(haltonIndex / 4, 2) - 0.5f) * 2.0f / width;
			dy = (Halton(haltonIndex / 4, 3) - 0.5f) * 2.0f / height;

			m_TaaFrame = (m_TaaFrame + 1) % 4;
			dx += -(m_TaaFrame % 2 - 0.5f) * 2.0f / width;
			dy += (m_TaaFrame / 2 - 0.5f) * 2.0f / height;

			break;
		}


		default:
			break;
	}



	m_ProjectionMatrix *= Matrix44::TranslateXYZ(dx, dy, 0.0f);

	// Projection translation is in NDC, while motion vectors use texture UVs.
	const Vector2 jitterUV(dx * 0.5f, -dy * 0.5f);
	m_TemporalJitterDelta = Vector2(jitterUV.X - m_TemporalJitterUV.X, jitterUV.Y - m_TemporalJitterUV.Y);
	m_TemporalJitterUV = jitterUV;
	Vector3 forward = m_Target - m_Position;
	forward.Normalize();
	m_CameraCut = !m_HasPreviousFrame || m_PreviousViewMode != m_ViewMode
		|| m_PreviousAAMode != m_AntiAliasng
		|| (m_ViewMode == 6 && m_PreviousCourseView != m_CourseView)
		|| m_FocalLength > m_PreviousFocalLength * 1.5f
		|| m_FocalLength < m_PreviousFocalLength / 1.5f
		|| (m_DrawPosition - m_OldDrawPosition).LengthSq() > 25.0f
		|| Vector3::Dot(forward, m_PreviousForward) < 0.75f;
	if (!m_HasPreviousFrame)
	{
		m_OldViewMatrix = m_ViewMatrix;
		m_OldProjectionMatrix = m_ProjectionMatrix;
		m_OldDrawPosition = m_DrawPosition;
		m_TemporalJitterDelta = Vector2(0.0f, 0.0f);
	}
	m_PreviousForward = forward;
	m_PreviousViewMode = m_ViewMode;
	m_PreviousAAMode = m_AntiAliasng;
	m_PreviousCourseView = m_CourseView;
	m_PreviousFocalLength = m_FocalLength;
	m_HasPreviousFrame = true;

	
}




void CarCamera::Draw()
{
	GameManager* gameManager = GameManager::GetInstance();
	GameScene* scene = (GameScene*)gameManager->GetScene();
	Car* car = scene->GetGameObject<Car>();
	Vector3 playerPosition = car->GetPosition();




	RenderManager* render = RenderManager::GetInstance();
	if (m_CameraCut)
		render->InvalidateTemporalHistory();
	CAMERA_CONSTANT constant{};
	constant.TemporalJitterDelta = m_TemporalJitterDelta;
	constant.TemporalHistoryValid = render->IsTemporalHistoryValid() ? 1 : 0;
	constant.CameraPosition = { m_DrawPosition.X, m_DrawPosition.Y, m_DrawPosition.Z, 0.0f };	

	constant.Exposure = std::powf(2.0f, -m_Exposure) * 10000.0f;//Luminance unit in shader is 1/10000 nit
	constant.WhiteBalance = m_WhiteBalance;
	constant.Gamma = m_Gamma;
	constant.AutoExposure = m_AutoExposure;

	constant.LensFlare = m_LensFlare;

	constant.Vignette = m_Vignette;

	constant.FocalLength = m_FocalLength / 1000.0f;
	constant.FocalDistance = (playerPosition - m_Position).Length();
	constant.FocalBlur = m_FocalBlur;

	constant.MotionBlur = m_MotionBlur;
	constant.MotionBlurCount = m_MotionBlurCount;

	constant.AntiAliasing = m_AntiAliasng;
	constant.TemporalRatio = m_TemporalRatio;
	constant.TemporalFrame = m_TaaFrame;
	constant.TonemapMode = m_TonemapMode;

	constant.SSBufferSize.X = (float)RenderManager::GetInstance()->GetSSBufferWidth();
	constant.SSBufferSize.Y = (float)RenderManager::GetInstance()->GetSSBufferHeight();
	//constant.SSRatio = RenderManager::GetInstance()->GetSSRatio();

	constant.EnvBufferMipLevel = RenderManager::GetInstance()->GetEnvBufferMipLevel();

	RenderManager::GetInstance()->SetConstant(1, &constant, sizeof(constant));


	//m_TSSCount++;

	//if (m_TSSCount > 64)
	//	m_TSSCount = 64;


}



void CarCamera::DrawDebug()
{
	ImGui::Begin("Camera");


	ImGui::SliderFloat("FocalLength", &m_FocalLength, 10.0f, 200.0f, "%.0f mm");
	ImGui::SliderFloat("FocalBlur", &m_FocalBlur, 0.0f, 1000.0f, "%.0f");
	ImGui::SliderFloat("LensFlare", &m_LensFlare, 0.0f, 10.0f, "%.1f");
	ImGui::SliderFloat("MotionBlur", &m_MotionBlur, 0.0f, 2.0f, "%.1f");
	ImGui::SliderInt("MotionBlurCount", &m_MotionBlurCount, 1, 10);
	ImGui::SliderFloat("Vignette", &m_Vignette, 0.0f, 1.0f, "%.2f");


	ImGui::Separator();


	ImGui::Checkbox("AutoExposure", &m_AutoExposure);
	if(m_AutoExposure)
		ImGui::SliderFloat("Compensation", &m_Exposure, -5.0f, 5.0f, "%.2f EV");
	else
		ImGui::SliderFloat("Exposure", &m_Exposure, 1.0f, 20.0f, "%.2f EV");

	ImGui::SliderFloat("WhiteBalance", &m_WhiteBalance, 1000.0f, 10000.0f, "%.0f K");
	{
		const char* items[] = { "None", "ACES", "Reinhard", "exp" };
		ImGui::Combo("TonemapMode", &m_TonemapMode, items, IM_ARRAYSIZE(items));
	}
	ImGui::SliderFloat("Gamma", &m_Gamma, 1.0f, 3.0f, "%.2f");


	ImGui::Separator();


	{
		const char* items[] = { "None", "FXAA", "TAA", "TSR" };
		ImGui::Combo("AntiAliasing", &m_AntiAliasng, items, IM_ARRAYSIZE(items));
		if (m_AntiAliasng == 2 && !RenderManager::GetInstance()->IsSceneMSAASupported())
			ImGui::TextUnformatted("TAA: using single-sample fallback");
	}
	ImGui::SliderFloat("TemporalRatio", &m_TemporalRatio, 0.0f, 1.0f, "%.2f");


	ImGui::End();

}

void CarCamera::SetLoacation(Field* CameraField)
{
	m_Tsukuba = CameraField->IsTsukuba();
	Model* model = CameraField->GetModel();
	std::vector<Vector3>* cameraPositionList = model->GetPositionList();
	const auto& racingLine = model->GetRacingLine();

	for (auto cameraPosition : *cameraPositionList)
	{
		m_Location.push_back(cameraPosition);
		if (!racingLine.empty())
		{
			size_t nearestStation = 0;
			float nearestDistanceSq = FLT_MAX;
			for (size_t station = 0; station < racingLine.size(); ++station)
			{
				Vector3 delta = cameraPosition - racingLine[station].Position;
				delta.Y = 0.0f;
				const float distanceSq = delta.LengthSq();
				if (distanceSq < nearestDistanceSq)
				{
					nearestStation = station;
					nearestDistanceSq = distanceSq;
				}
			}
			m_LocationStation.push_back((unsigned int)nearestStation);
		}
	}

}




