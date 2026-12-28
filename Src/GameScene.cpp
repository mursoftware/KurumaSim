#include "Pch.h"
#include <cfloat>
#include "GameManager.h"
#include "GameScene.h"
#include "CarSelectScene.h"
#include "Camera.h"
#include "CarCamera.h"
#include "EnvCamera.h"
#include "ShadowCamera.h"
#include "Sky.h"
#include "Field.h"
#include "Car.h"
#include "VehicleCollision.h"
#include "Slipstream.h"
#include "SmokeManager.h"

namespace
{
	class RearViewCamera final : public Camera
	{
	public:
		void SetView(Vector3 position, Vector3 direction, Vector3 up, float aspect)
		{
			m_Position = m_DrawPosition = m_OldDrawPosition = position;
			m_Target = position + direction;
			m_Up = up;
			m_ViewMatrix = Matrix44::LookAt(position, m_Target, up);
			// DB06 mirror rays span about -35 to +32 degrees with the default seat.
			// Keep a margin around the side mirrors and the vertical reflections.
			constexpr float horizontalFov = 84.0f * PI / 180.0f;
			const float verticalFov = 2.0f * atanf(tanf(horizontalFov * 0.5f) / aspect);
			m_ProjectionMatrix = Matrix44::PerspectiveFov(verticalFov, aspect, 0.2f, 800.0f);
			m_OldViewMatrix = m_ViewMatrix;
			m_OldProjectionMatrix = m_ProjectionMatrix;
		}

		void Draw() override
		{
			CAMERA_CONSTANT constant{};
			constant.CameraPosition = { m_DrawPosition.X, m_DrawPosition.Y, m_DrawPosition.Z, 0.0f };
			RenderManager::GetInstance()->SetConstant(1, &constant, sizeof(constant));
		}
	};

	struct LineLocation
	{
		size_t Segment{};
		float Fraction{};
	};

	LineLocation FindLineLocation(const std::vector<RACING_LINE_POINT>& line, Vector3 position)
	{
		size_t nearest = 0;
		float best = FLT_MAX;
		for (size_t i = 0; i < line.size(); ++i)
		{
			const Vector3 delta = line[i].Smooth - position;
			const float distance = delta.X * delta.X + delta.Z * delta.Z;
			if (distance < best) { best = distance; nearest = i; }
		}
		LineLocation location{ nearest, 0 };
		best = FLT_MAX;
		for (size_t i : { (nearest + line.size() - 1) % line.size(), nearest })
		{
			Vector3 edge = line[(i + 1) % line.size()].Smooth - line[i].Smooth;
			Vector3 delta = position - line[i].Smooth;
			edge.Y = delta.Y = 0;
			const float fraction = fminf(1, fmaxf(0, Vector3::Dot(delta, edge) / fmaxf(0.001f, edge.LengthSq())));
			const float distance = (delta - edge * fraction).LengthSq();
			if (distance < best) { best = distance; location = { i, fraction }; }
		}
		return location;
	}

	LineLocation MoveAlongLine(const std::vector<RACING_LINE_POINT>& line, LineLocation location, float distance)
	{
		const bool backwards = distance < 0;
		float remaining = fabsf(distance);
		for (size_t step = 0; step < line.size(); ++step)
		{
			Vector3 edge = line[(location.Segment + 1) % line.size()].Smooth - line[location.Segment].Smooth;
			edge.Y = 0;
			const float length = fmaxf(0.001f, edge.Length());
			const float available = length * (backwards ? location.Fraction : 1 - location.Fraction);
			if (remaining <= available)
			{
				location.Fraction += (backwards ? -remaining : remaining) / length;
				break;
			}
			remaining -= available;
			location.Segment = backwards ? (location.Segment + line.size() - 1) % line.size()
				: (location.Segment + 1) % line.size();
			location.Fraction = backwards ? 1.0f : 0.0f;
		}
		return location;
	}

	void PlaceCarOnLine(Car& car, Field& field, const std::vector<RACING_LINE_POINT>& line,
		LineLocation location, float offset)
	{
		const size_t i = location.Segment, next = (i + 1) % line.size();
		const Vector3 start = AutoPlay::PathPoint(line[i], offset);
		const Vector3 end = AutoPlay::PathPoint(line[next], offset);
		const Vector3 forward = end - start;
		Vector3 position = start + forward * location.Fraction;
		position.Y += 0.45f;
		car.InitPositionRotation(position, atan2f(forward.X, forward.Z), &field);
		car.SetGridLaneOffset(offset);
	}
}




GameScene::GameScene(bool soundEnabled, bool rivalsEnabled)
	: m_RivalsEnabled(rivalsEnabled), m_SoundEnabled(soundEnabled)
{
}

GameScene::GameScene(const DriveSelection& selection)
	: GameScene(true, selection.Mode == DriveMode::Race)
{
	m_Selection = selection;
	m_HasSelection = true;
}



GameScene::~GameScene()
{
}




void GameScene::Load()
{

	m_CarCamera = AddGameObject<CarCamera>();
	m_CurrentCamera = m_CarCamera;



	m_ShadowCamera[0] = AddGameObject<ShadowCamera>();
	m_ShadowCamera[0]->SetIndex(0);

	m_ShadowCamera[1] = AddGameObject<ShadowCamera>();
	m_ShadowCamera[1]->SetIndex(1);

	m_ShadowCamera[2] = AddGameObject<ShadowCamera>();
	m_ShadowCamera[2]->SetIndex(2);

	m_CurrentShadowCamera = m_ShadowCamera;



	m_EnvCamera[0] = AddGameObject<EnvCamera>();
	m_EnvCamera[0]->SetAxis(Vector3(1.0f, 0.0f, 0.0f));
	m_EnvCamera[0]->SetUp(Vector3(0.0f, 1.0f, 0.0f));

	m_EnvCamera[1] = AddGameObject<EnvCamera>();
	m_EnvCamera[1]->SetAxis(Vector3(-1.0f, 0.0f, 0.0f));
	m_EnvCamera[1]->SetUp(Vector3(0.0f, 1.0f, 0.0f));

	m_EnvCamera[2] = AddGameObject<EnvCamera>();
	m_EnvCamera[2]->SetAxis(Vector3(0.0f, 1.0f, 0.0f));
	m_EnvCamera[2]->SetUp(Vector3(0.0f, 0.0f, -1.0f));

	m_EnvCamera[3] = AddGameObject<EnvCamera>();
	m_EnvCamera[3]->SetAxis(Vector3(0.0f, -1.0f, 0.0f));
	m_EnvCamera[3]->SetUp(Vector3(0.0f, 0.0f, 1.0f));

	m_EnvCamera[4] = AddGameObject<EnvCamera>();
	m_EnvCamera[4]->SetAxis(Vector3(0.0f, 0.0f, 1.0f));
	m_EnvCamera[4]->SetUp(Vector3(0.0f, 1.0f, 0.0f));

	m_EnvCamera[5] = AddGameObject<EnvCamera>();
	m_EnvCamera[5]->SetAxis(Vector3(0.0f, 0.0f, -1.0f));
	m_EnvCamera[5]->SetUp(Vector3(0.0f, 1.0f, 0.0f));






	m_Field = AddGameObject<Field>();
	if (m_HasSelection)
		m_Field->Load(1, m_Selection.Course == DriveCourse::Tsukuba);
	else
	{
		m_Field->Load(1);
		m_Selection.Course = m_Field->IsTsukuba() ? DriveCourse::Tsukuba : DriveCourse::Forest;
		m_Selection.Mode = m_RivalsEnabled ? DriveMode::Race : DriveMode::TimeTrial;
	}



	m_Sky = AddGameObject<Sky>();



	m_Car = AddGameObject<Car>(m_SoundEnabled, false, m_Selection.CarId);
	m_Car->InitPositionRotation(Vector3(0.0f, 0.45f, 0.0f), -PI * 0.5f, m_Field);
	m_Car->SetAutomaticTransmission(m_Selection.Automatic);
	m_Car->SetBodyColor(m_Selection.BodyColorIndex);
	m_Car->SetAutoPlay(false);

	const auto& line = m_Field->GetModel()->GetRacingLine();
	if (!m_Field->IsTsukuba() && line.size() > 32)
		PlaceCarOnLine(*m_Car, *m_Field, line, { 0, 0 }, 0);
	if (line.size() > 32 && m_RivalsEnabled)
	{
		MATERIAL whitePaint{};
		whitePaint.ClearColor = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
		whitePaint.ClearCoat = 1.0f;
		whitePaint.ClearSpecular = 0.07f;
		whitePaint.ClearRoughness = 0.04f;
		whitePaint.BaseColor = Vector4(0.78f, 0.81f, 0.84f, 1.0f);
		whitePaint.BaseMetallic = 0.15f;
		whitePaint.BaseSpecular = 0.02f;
		whitePaint.BaseRoughness = 0.35f;

		MATERIAL yellowPaint = whitePaint;
		yellowPaint.BaseColor = Vector4(0.85f, 0.55f, 0.0025f, 1.0f);
		yellowPaint.BaseMetallic = 0.0f;
		yellowPaint.BaseRoughness = 0.32f;

		m_Rivals[0] = AddGameObject<Car>(m_SoundEnabled, true, m_Selection.CarId);
		m_Rivals[0]->SetRival(whitePaint, 1);
		m_Rivals[1] = AddGameObject<Car>(m_SoundEnabled, true, m_Selection.CarId);
		m_Rivals[1]->SetRival(yellowPaint, 2);
		PlaceStartingGrid();
	}



	m_SmokeManager = AddGameObject<SmokeManager>();





	InputManager* inputManager = InputManager::GetInstance();

	if (m_Replay)
	{
		m_Car->SetReplay(true);
		m_CarCamera->SetViewMode(4);
	}
	else
	{
		m_Car->SetReplay(false);
		m_CarCamera->ResetChase(m_Car->GetPosition(), m_Car->GetDirection());
	}



	m_CarCamera->SetLoacation(m_Field);
	m_Map.Load(*m_Field->GetModel());
	UpdateMap();
}

void GameScene::UpdateMap()
{
	std::array<Map::Vehicle, Map::VehicleCount> vehicles{};
	if (m_Car)
		vehicles[0] = { m_Car->GetPosition(), m_Car->GetDirection(), true, 0 };
	if (m_RivalsEnabled)
	{
		for (int i = 0; i < RivalCount; ++i)
		{
			if (m_Rivals[i])
				vehicles[i + 1] = { m_Rivals[i]->GetPosition(), m_Rivals[i]->GetDirection(), true, 0 };
		}
	}

	const auto& line = m_Field->GetModel()->GetRacingLine();
	for (size_t i = 0; i < vehicles.size(); ++i)
	{
		if (vehicles[i].Visible)
			m_RaceProgress[i].Update(line, vehicles[i].Position, m_RaceProgress[0].GetProgress());
		else
			m_RaceProgress[i].Reset();
	}
	vehicles[0].Rank = 1;
	for (size_t i = 1; i < vehicles.size(); ++i)
	{
		if (vehicles[i].Visible && m_RaceProgress[i].GetProgress() > m_RaceProgress[0].GetProgress())
			++vehicles[0].Rank;
	}
	m_Map.SetVehicles(vehicles);
}




void GameScene::PlaceStartingGrid()
{
	m_Traffic.Reset();
	m_TrafficCountdown = 0;
	m_TrafficCommands = {};
	const auto& line = m_Field->GetModel()->GetRacingLine();
	if (line.size() <= 32) return;
	const LineLocation pole = FindLineLocation(line, m_Car->GetPosition());
	// Place the patient driver on pole and the late braker behind.
	std::array<Car*, 3> cars{ m_Rivals[1], m_Rivals[0], m_Car };
	for (size_t i = 0; i < cars.size(); ++i)
	{
		const LineLocation slot = MoveAlongLine(line, pole, -8.5f * static_cast<float>(i));
		const auto bounds = AutoPlay::AvailableLane(line[slot.Segment]);
		const float center = (bounds.Min + bounds.Max) * 0.5f;
		const float halfSpacing = fminf(1.55f, fmaxf(0, (bounds.Max - bounds.Min) * 0.5f));
		const float offset = center + (i % 2 == 0 ? halfSpacing : -halfSpacing);
		PlaceCarOnLine(*cars[i], *m_Field, line, slot, offset);
	}
}

void GameScene::PlaceRivals()
{
	m_Traffic.Reset();
	m_TrafficCountdown = 0;
	m_TrafficCommands = {};
	const auto& line = m_Field->GetModel()->GetRacingLine();
	if (line.size() <= 32) return;
	const LineLocation start = FindLineLocation(line, m_Car->GetPosition());
	const Vector3 forward = line[(start.Segment + 1) % line.size()].Smooth - line[start.Segment].Smooth;
	// Rejoining stationary rivals are placed behind a moving player.
	const bool behind = Vector3::Dot(m_Car->GetVelocity(), forward) > 2.0f * forward.Length();
	float distance = 0;
	for (int r = 0; r < RivalCount; ++r)
	{
		if (!m_Rivals[r]) continue;
		Car* preceding = r == 0 ? m_Car : m_Rivals[r - 1];
		distance += 0.5f * (preceding->GetBodyRB()->GetCollisionSize().Z
			+ m_Rivals[r]->GetBodyRB()->GetCollisionSize().Z) + 0.35f;
		PlaceCarOnLine(*m_Rivals[r], *m_Field, line, MoveAlongLine(line, start, behind ? -distance : distance), 0);
		m_Rivals[r]->SetTrafficSpeedLimit(TrafficAvoidance::Unrestricted);
	}
}

void GameScene::UpdateTraffic(float dt)
{
	if (!m_RivalsEnabled) return;
	std::array<Car*, TrafficAvoidance::VehicleCount> cars{ m_Car, m_Rivals[0], m_Rivals[1] };
	if (!cars[0] || !cars[1] || !cars[2]) return;
	m_TrafficCountdown -= dt;
	if (m_TrafficCountdown <= 0)
	{
		m_TrafficCountdown = 0.01f;
		std::array<TrafficVehicle, TrafficAvoidance::VehicleCount> vehicles;
		for (size_t i = 0; i < cars.size(); ++i)
		{
			BodyRB& body = *cars[i]->GetBodyRB();
			const VehicleBox box = MakeVehicleBox(body, body.GetCollisionSize(), body.GetCollisionOffset());
			vehicles[i] = { box.Center, cars[i]->GetVelocity(), box.Axis[0], box.Axis[2], box.HalfSize,
				cars[i]->IsAutoPlay(), cars[i]->GetBrakeRequest() };
		}
		m_Traffic.Plan(m_Field->GetModel()->GetRacingLine(), vehicles, m_TrafficCommands,
			m_Field->IsTsukuba() ? 0.0f : 3.0f);
	}
	// Copy the preceding car's pedal requests every physics step between plans.
	for (size_t i = 0; i < cars.size(); ++i)
	{
		const auto& command = m_TrafficCommands[i];
		Car* leader = command.Leader >= 0 ? cars[command.Leader] : nullptr;
		cars[i]->SetTrafficControl(command.SpeedLimit, leader ? leader->GetBrakeRequest() * command.BrakeBlend : 0,
			leader ? leader->GetThrottleRequest() * command.ThrottleBlend : 0, command.LaneOffset);
	}
}

void GameScene::UpdateRivals(float dt)
{
	if (!m_RivalsEnabled) return;
	for (Car* rival : m_Rivals)
		if (rival) rival->Update(true, true, dt);
}

void GameScene::UpdateSlipstreams()
{
	if (!m_Car) return;
	m_Car->GetBodyRB()->SetSlipstream(0.0f);
	if (!m_RivalsEnabled) return;

	const std::array<Car*, TrafficAvoidance::VehicleCount> cars{ m_Car, m_Rivals[0], m_Rivals[1] };
	std::array<VehicleBox, TrafficAvoidance::VehicleCount> boxes{};
	std::array<Vector3, TrafficAvoidance::VehicleCount> velocities{};
	for (size_t i = 0; i < cars.size(); ++i)
	{
		if (!cars[i]) continue;
		BodyRB& body = *cars[i]->GetBodyRB();
		boxes[i] = MakeVehicleBox(body, body.GetCollisionSize(), body.GetCollisionOffset());
		velocities[i] = cars[i]->GetVelocity();
	}

	// Use one snapshot for every car so update order cannot change the wake.
	for (size_t i = 0; i < cars.size(); ++i)
	{
		if (!cars[i]) continue;
		float strength = 0.0f;
		for (size_t j = 0; j < cars.size(); ++j)
		{
			if (i == j || !cars[j]) continue;
			strength = fmaxf(strength, Slipstream::Strength(boxes[i], boxes[j], velocities[j]));
		}
		cars[i]->GetBodyRB()->SetSlipstream(strength);
	}
}

void GameScene::ResolveVehicleCollisions()
{
	if (!m_RivalsEnabled) return;
	Car* cars[RivalCount + 1] = { m_Car };
	for (int i = 0; i < RivalCount; ++i) cars[i + 1] = m_Rivals[i];
	bool touched[3]{};

	// Recheck pairs after correction when several cars touch at once.
	for (int iteration = 0; iteration < 2; ++iteration)
	{
		for (int i = 0; i <= RivalCount; ++i)
		{
			if (!cars[i] || !cars[i]->CanCollideWithCars()) continue;
			for (int j = i + 1; j <= RivalCount; ++j)
			{
				if (!cars[j] || !cars[j]->CanCollideWithCars()) continue;
				BodyRB& a = *cars[i]->GetBodyRB();
				BodyRB& b = *cars[j]->GetBodyRB();
				const VehicleBox boxA = MakeVehicleBox(a, a.GetCollisionSize(), a.GetCollisionOffset());
				const VehicleBox boxB = MakeVehicleBox(b, b.GetCollisionSize(), b.GetCollisionOffset());
				const int pair = i == 0 ? j - 1 : 2;
				if (m_MeasureTrafficClearance && iteration == 0 && (boxB.Center - boxA.Center).LengthSq() < 400.0f)
					m_TrafficMinClearance[pair] = fminf(m_TrafficMinClearance[pair], VehicleBoxSeparation(boxA, boxB));
				VehicleContact contact;
				if (!FindVehicleContact(boxA, boxB, contact)) continue;
				touched[pair] = true;
				Vector3 translationA, translationB;
				ResolveVehicleContact(a, b, contact, translationA, translationB);
				if (translationA.LengthSq() > 0.0f) cars[i]->TranslateForCollision(translationA);
				if (translationB.LengthSq() > 0.0f) cars[j]->TranslateForCollision(translationB);
			}
		}
	}
	for (int pair = 0; pair < 3; ++pair)
		if (touched[pair]) ++m_TrafficContactTicks[pair];
}

void GameScene::Update()
{
	//Scene::Update();

	if (InputManager::GetInstance()->GetKeyTrigger(VK_F1))
	{
		m_DebugVisible = !m_DebugVisible;
	}
	if (InputManager::GetInstance()->GetKeyTrigger(VK_F5))
	{
		m_Car->SetAutoPlay(!m_Car->IsAutoPlay());
	}
	if (InputManager::GetInstance()->GetKeyTrigger(VK_F8) && m_Rivals[0])
	{
		m_RivalsEnabled = !m_RivalsEnabled;
		if (m_RivalsEnabled) PlaceRivals();
		else
		{
			m_Traffic.Reset();
			m_TrafficCountdown = 0;
			m_TrafficCommands = {};
			m_Car->SetTrafficSpeedLimit(TrafficAvoidance::Unrestricted);
			for (Car* rival : m_Rivals) if (rival) rival->SetRivalAudible(false);
		}
	}
	if (InputManager::GetInstance()->GetKeyTrigger(VK_F7))
		m_RacingLineVisible = !m_RacingLineVisible;
	if (InputManager::GetInstance()->GetKeyTrigger(VK_F9))
		m_MapVisible.store(!m_MapVisible.load());



	float dt = 1.0f / 60.0f / 10.0f;

	const Vector3 before = m_Car->GetPosition();
	UpdateTraffic(dt);
	UpdateSlipstreams();
	m_Car->Update(true, true, dt);
	UpdateRivals(dt);
	ResolveVehicleCollisions();
	m_Timer.Update(m_Field->GetModel()->GetRacingLine(), before, m_Car->GetPosition(), dt);
	UpdateMap();




	Vector3 lightDirection = m_Field->GetLightDirection();
	m_ShadowCamera[0]->SetLightDirection(lightDirection);
	m_ShadowCamera[1]->SetLightDirection(lightDirection);
	m_ShadowCamera[2]->SetLightDirection(lightDirection);


	m_CarCamera->Update(dt);



	m_Field->Update(dt);
	m_Sky->Update();


	m_SmokeManager->Update(dt);


	m_CurrentCamera = m_CarCamera;



	InputManager* inputManager = InputManager::GetInstance();
	GameManager* gameManager = GameManager::GetInstance();

	if (inputManager->GetButtonTrigger(6) || inputManager->GetKeyTrigger(VK_F3))
	{
		GameScene* scene = gameManager->FadeScene<GameScene>(m_Selection);
		if (scene)
		{
			scene->m_Replay = true;
		}
	}
	
	if (inputManager->GetButtonTrigger(7) || inputManager->GetKeyTrigger(VK_F4) || inputManager->GetKeyTrigger(VK_RETURN))
	{
		gameManager->FadeScene<CarSelectScene>(m_Selection);
	}
	

}


bool GameScene::HasRearView() const
{
	return m_Car && m_CarCamera && m_CarCamera->GetViewMode() == 1;
}

void GameScene::DrawRearView()
{
	RearViewCamera camera;
	camera.SetView(m_CarCamera->GetDrawPosition(), -m_Car->GetDirection(), m_Car->GetUp(),
		RenderManager::GetInstance()->GetRearViewAspect());
	m_RearViewProjection = camera.GetViewMatrix() * camera.GetProjectionMatrix();
	camera.Draw();

	m_Field->Draw(&camera, true);
	m_Sky->Draw(&camera);

	// Exclude the player's car and the mirror surfaces from the capture.
	if (m_RivalsEnabled)
	{
		for (Car* rival : m_Rivals)
		{
			if (rival)
				rival->Draw(&camera);
		}
	}
}

void GameScene::DrawEnvStatic(int Index)
{


	m_EnvCamera[Index]->SetPosition(Vector3(20.0f, 2.0f, 0.0f));
	m_EnvCamera[Index]->PreDraw();
	m_EnvCamera[Index]->Draw();



	m_Field->Draw(m_EnvCamera[Index], true);
	m_Sky->Draw(m_EnvCamera[Index]);

	//m_Car->DrawShadow(m_EnvCamera[Index]);

}

void GameScene::DrawEnv(int Index)
{


	Vector3 envCamPosition = m_Car->GetPosition();
	envCamPosition.Y += 1.0f;
	if (m_CarCamera->GetViewMode() == 6)
		envCamPosition = m_CarCamera->GetPosition();
	m_EnvCamera[Index]->SetPosition(envCamPosition);
	m_EnvCamera[Index]->PreDraw();
	m_EnvCamera[Index]->Draw();



	m_Field->Draw(m_EnvCamera[Index], true);
	m_Sky->Draw(m_EnvCamera[Index]);

	//m_Car->DrawShadow(m_EnvCamera[Index]);

}


void GameScene::PreDraw()
{
	Scene::PreDraw();
	if (m_Car)
		m_Car->UpdateRenderLod(m_CarCamera);
	if (!m_RivalsEnabled)
		return;

	// Use the most detailed view for every pass, including the rear-view texture.
	RearViewCamera rearCamera;
	RenderManager* render = RenderManager::GetInstance();
	const bool rearView = HasRearView();
	if (rearView)
		rearCamera.SetView(m_CarCamera->GetDrawPosition(), -m_Car->GetDirection(), m_Car->GetUp(),
			render->GetRearViewAspect());
	for (Car* rival : m_Rivals)
		if (rival)
			rival->UpdateRenderLod(m_CarCamera, rearView ? &rearCamera : nullptr,
				render->GetRearViewWidth(), render->GetRearViewHeight());
}

void GameScene::DrawDepth(int Index)
{
	RenderManager::GetInstance()->SetPipelineState("ShadowDepth");

	m_ShadowCamera[Index]->Draw();

	if (Index == 0)
	{
		m_Car->DrawDepth(m_ShadowCamera[Index]);
	}
	else
	{
		m_Field->DrawDepth(m_ShadowCamera[Index], true);

		if (m_RivalsEnabled)
		{
			for (Car* rival : m_Rivals)
			{
				if (!rival) continue;
				rival->DrawDepth(m_ShadowCamera[Index]);
			}
		}

	}


}



void GameScene::DrawZPrePass()
{
	//Scene::Draw();

	m_CarCamera->Draw();


	m_Field->DrawDepth(m_CarCamera);
	//m_Sky->DrawDepth(m_CarCamera);
	//m_Car->DrawDepth(m_CarCamera, 0);

}



void GameScene::Draw()
{
	//Scene::Draw();

	m_CarCamera->Draw();


	Field::RacingGuide guide{};
	const std::vector<RACING_LINE_POINT>& racingLine = m_Field->GetModel()->GetRacingLine();
	const int cameraViewMode = m_CarCamera->GetViewMode();
	const bool racingLineView = cameraViewMode == 0 || cameraViewMode == 1;
	if (m_RacingLineVisible && racingLineView && racingLine.size() > 32)
	{
		const std::size_t count = racingLine.size();
		const Vector3 carPosition = m_Car->GetPosition();
		std::size_t nearest = 0;
		float nearestDistanceSq = FLT_MAX;
		for (std::size_t i = 0; i < count; ++i)
		{
			const Vector3 delta = racingLine[i].Smooth - carPosition;
			const float distanceSq = delta.X * delta.X + delta.Z * delta.Z;
			if (distanceSq < nearestDistanceSq)
			{
				nearestDistanceSq = distanceSq;
				nearest = i;
			}
		}

		guide.Start = (float)nearest;
		const float currentSpeed = m_Car->GetVelocity().Length();
		for (std::size_t ahead = 0; ahead < 104; ++ahead)
		{
			const std::size_t i0 = (nearest + ahead) % count;
			const Vector3 p = racingLine[i0].Smooth;
			// Signed fixed point XZ at 1/64 m, shared with TsukubaPS.
			guide.Points[ahead] = (unsigned(lroundf(p.X * 64)) & 0xffffu)
				| (unsigned(lroundf(p.Z * 64)) << 16);
			const float speedMargin = racingLine[i0].Speed - currentSpeed;
			// Two bits per metre, 16 samples per shader word.
			const unsigned color = speedMargin < -1.5f ? 1u : speedMargin < 4.0f ? 2u : 3u;
			guide.Colors[ahead / 16] |= color << (2 * (ahead % 16));
		}
	}
	m_Field->Draw(m_CarCamera, false, &guide);
	m_Sky->Draw(m_CarCamera);

	//m_Car->DrawShadow(m_CarCamera);
	m_Car->Draw(m_CarCamera, HasRearView() ? &m_RearViewProjection : nullptr);
	if (m_RivalsEnabled)
		for (Car* rival : m_Rivals)
			if (rival) rival->Draw(m_CarCamera);

}



void GameScene::DrawShrink()
{

	m_SmokeManager->Draw(m_CarCamera);

}

void GameScene::DrawUI()
{
	Scene::DrawUI();
	if (m_MapVisible.load())
		m_Map.Draw(m_Car ? m_Car->GetNumberTexture() : nullptr);

	if (m_Field->GetModel()->GetRacingLine().size() > 32)
	{
		auto* hud = ImGui::GetForegroundDrawList();
		const float x = ImGui::GetIO().DisplaySize.x - 238.0f;
		const ImU32 white = IM_COL32(245, 248, 252, 255);
		const ImU32 mint = IM_COL32(95, 240, 181, 255);
		hud->AddRectFilled({ x, 18 }, { x + 220, 156 }, IM_COL32(9, 16, 25, 215), 8);
		char text[64];
		if (m_Field->IsTsukuba())
			sprintf_s(text, "LAP %02d       TARGET  1:00.000", m_Timer.Lap);
		else
			sprintf_s(text, "LAP %02d", m_Timer.Lap);
		hud->AddText({ x + 14, 30 }, mint, text);
		auto timeRow = [&](double seconds, const char* label, float y, float size)
		{
			const int ms = (int)lround(seconds * 1000);
			if (seconds > 0 || !label[0])
				sprintf_s(text, "%s%d:%02d.%03d", label, ms / 60000, ms / 1000 % 60, ms % 1000);
			else
				sprintf_s(text, "%s-:--.---", label);
			hud->AddText(ImGui::GetFont(), size, { x + 14, y },
				m_Field->IsTsukuba() && seconds > 0 && seconds <= LapTimer::Target && label[0] ? mint : white, text);
		};
		timeRow(m_Timer.Current, "", 49, 35);
		timeRow(m_Timer.Last, "LAST   ", 94, 19);
		timeRow(m_Timer.Best, "BEST   ", 120, 19);
	}

	ImGui::Begin("Control");

	ImGui::Text("[Game Pad]");
	ImGui::Text("RStickUp or RT : Throttle");
	ImGui::Text("RStickDown or LT : Brake");
	ImGui::Text("LStick : Steering");
	ImGui::Text("RB or A : ShiftUp");
	ImGui::Text("LB or B : ShiftDown");
	ImGui::Text("D-Pad Up/Down : ChangeCamera");

	ImGui::Separator();

	ImGui::Text("[Keyboard]");
	ImGui::Text("ArrawUp : Throttle");
	ImGui::Text("ArrawDown : Brake");
	ImGui::Text("ArrawLeftRight : Steering");
	ImGui::Text("X : ShiftUp");
	ImGui::Text("Z : ShiftDown");
	ImGui::Text("W/S : ChangeCamera");
	if (m_Field->IsTsukuba())
		ImGui::Text("F6 : Course views (parked, chase camera)");

	ImGui::Separator();

	ImGui::Text("Enter : Next Sceen");
	ImGui::Text("F3 : Replay");
	ImGui::Text("F5 : AutoPlay (%s, line %s)", m_Car->IsAutoPlay() ? "ON" : "OFF",
		m_Field->GetModel()->GetRacingLine().size() > 32 ? "ready" : "missing");
	const int cameraViewMode = m_CarCamera->GetViewMode();
	const bool racingLineVisible = m_RacingLineVisible && (cameraViewMode == 0 || cameraViewMode == 1);
	ImGui::Text("F7 : Racing line (%s)", racingLineVisible ? "ON" : "OFF");
	if (m_Rivals[0])
		ImGui::Text("F8 : AI rivals (%s)", m_RivalsEnabled ? "ON" : "OFF");

	ImGui::End();

}


int GameScene::RunTelemetry(const wchar_t* path, int seconds, int hz, bool automatic, int assists, int profile, int throttlePercent, int physicsHz, TrafficTest trafficTest)
{
	if (!m_Field->IsTsukuba() || m_Field->GetModel()->GetRacingLine().size() <= 32)
		return 3;
	std::ofstream out(path, std::ios::out | std::ios::_Noreplace);
	if (!out) return 4;
	out << "time_s,lap,lap_s,station,x_m,y_m,z_m,vx_mps,vy_mps,vz_mps,speed_kmh,target_kmh,"
		"lateral_m,heading_error_deg,yaw_deg_s,curvature_m_inv,lateral_mps,"
		"target_steer_deg,steer_deg,throttle,brake,tcs_limit,clutch,gear,rpm,gear_ratio,driven_rpm,clutch_required_nm,clutch_torque_nm,clutch_capacity_nm,"
		"transmission_mode,converter_lockup,converter_speed_ratio,converter_pump_nm,converter_turbine_nm,"
		"slip_fl,slip_fr,slip_rl,slip_rr,abs_fl,abs_fr,abs_rl,abs_rr,esc_brake,"
		"load_fl,load_fr,load_rl,load_rr,ground_fl,ground_fr,ground_rl,ground_rr,body_contacts,skid_power_w\n";
	out.precision(9);
	m_Car->SetAutoPlay(true);
	m_Car->SetAutomaticTransmission(automatic);
	m_Car->SetAutoPlayTestProfile(profile);
	m_Car->SetAutoPlayThrottleCap(throttlePercent * 0.01f);
	m_Car->SetDrivingAssists((assists & 1) != 0, (assists & 2) != 0, (assists & 4) != 0);
	std::ofstream traffic;
	if (m_RivalsEnabled)
	{
		const std::wstring trafficPath = std::wstring(path) + L".traffic.csv";
		traffic.open(trafficPath.c_str(), std::ios::out | std::ios::_Noreplace);
		if (!traffic) return 4;
		traffic << "time_s,contacts_01,contacts_02,contacts_12,min_clearance_01,min_clearance_02,min_clearance_12";
		for (int i = 0; i <= RivalCount; ++i)
			traffic << ",x_" << i << ",z_" << i << ",speed_mps_" << i << ",limit_mps_" << i
				<< ",lane_offset_" << i << ",pass_target_" << i << ",passes_" << i << ",slipstream_" << i;
		traffic << '\n';
		traffic.precision(9);
		m_TrafficContactTicks = {};
		m_TrafficMinClearance = { 1000, 1000, 1000 };
		m_MeasureTrafficClearance = true;
		for (Car* rival : m_Rivals)
		{
			if (!rival) return 3;
			rival->SetAutomaticTransmission(automatic);
			rival->SetDrivingAssists((assists & 1) != 0, (assists & 2) != 0, (assists & 4) != 0);
		}
	}
	const auto& line = m_Field->GetModel()->GetRacingLine();
	// Optional geometry export for reviewing the planned line in telemetry.
	if (const char* linePath = std::getenv("KURUMA_AI_LINE_CSV"))
	{
		std::ofstream geometry(linePath, std::ios::out | std::ios::_Noreplace);
		if (!geometry) return 4;
		geometry << "station,x,z,positive_x,positive_z,negative_x,negative_z,original_x,original_z,speed,curvature,broad_curvature\n";
		geometry.precision(9);
		for (size_t i = 0; i < line.size(); ++i)
		{
			const auto& p = line[i];
			geometry << i << ',' << p.Smooth.X << ',' << p.Smooth.Z << ','
				<< p.PositiveEdge.X << ',' << p.PositiveEdge.Z << ','
				<< p.NegativeEdge.X << ',' << p.NegativeEdge.Z << ','
				<< p.Position.X << ',' << p.Position.Z << ',' << p.Speed << ','
				<< p.Curvature << ',' << p.BroadCurvature << '\n';
		}
	}
	const float dt = 1.0f / physicsHz;
	for (int tick = 1; tick <= seconds * physicsHz; ++tick)
	{
		const Vector3 before = m_Car->GetPosition();
		if (trafficTest == TrafficTest::Rejoin && m_RivalsEnabled && tick == 20 * physicsHz)
			PlaceRivals();
		UpdateTraffic(dt);
		if (trafficTest == TrafficTest::PassCheck && tick >= 5 * physicsHz && tick < 45 * physicsHz)
			m_Rivals[1]->SetTrafficSpeedLimit(12.0f);
		// A telemetry-only emergency stop by the middle car tests following distance.
		const int brakeStart = trafficTest == TrafficTest::BrakeCheck ? 12 : 45;
		const bool brakeTest = trafficTest == TrafficTest::BrakeCheck || trafficTest == TrafficTest::LateBrakeCheck;
		if (brakeTest && m_RivalsEnabled && tick >= brakeStart * physicsHz && tick < (brakeStart + 6) * physicsHz)
			m_Rivals[0]->SetTrafficSpeedLimit(0);
		UpdateSlipstreams();
		m_Car->Update(true, true, dt);
		UpdateRivals(dt);
		ResolveVehicleCollisions();
		m_Timer.Update(line, before, m_Car->GetPosition(), dt);
		if (tick % (physicsHz / hz) == 0)
		{
			out << tick / double(physicsHz) << ',' << m_Timer.Lap << ',' << m_Timer.Current << ',';
			m_Car->WriteTelemetry(out, m_Field);
			if (m_RivalsEnabled)
			{
				traffic << tick / double(physicsHz);
				for (auto contacts : m_TrafficContactTicks) traffic << ',' << contacts;
				for (float clearance : m_TrafficMinClearance) traffic << ',' << clearance;
				const std::array<Car*, TrafficAvoidance::VehicleCount> cars{ m_Car, m_Rivals[0], m_Rivals[1] };
				for (size_t i = 0; i < cars.size(); ++i)
				{
					Car* car = cars[i];
					const Vector3 p = car->GetPosition();
					traffic << ',' << p.X << ',' << p.Z << ',' << car->GetVelocity().Length()
						<< ',' << car->GetTrafficSpeedLimit() << ',' << car->GetLaneOffset()
						<< ',' << m_TrafficCommands[i].PassingTarget << ',' << m_Traffic.GetPassCounts()[i]
						<< ',' << car->GetBodyRB()->GetSlipstream();
				}
				traffic << '\n';
			}
		}
		if (tick % physicsHz == 0 && (!out.flush() || (m_RivalsEnabled && !traffic.flush()))) return 5;
	}
	out.close();
	if (m_RivalsEnabled) traffic.close();
	m_MeasureTrafficClearance = false;
	return out && (!m_RivalsEnabled || traffic) ? 0 : 5;
}
