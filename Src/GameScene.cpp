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
#include "SmokeManager.h"




GameScene::GameScene(bool soundEnabled, bool rivalsEnabled)
	: m_RivalsEnabled(rivalsEnabled), m_SoundEnabled(soundEnabled)
{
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
	m_Field->Load(1);



	m_Sky = AddGameObject<Sky>();



	m_Car = AddGameObject<Car>(m_SoundEnabled);
	m_Car->InitPositionRotation(Vector3(0.0f, 0.45f, 0.0f), -PI * 0.5f, m_Field);

	const auto& line = m_Field->GetModel()->GetRacingLine();
	if (m_Field->IsTsukuba() && line.size() > 32 && m_RivalsEnabled)
	{
		m_Rivals[0] = AddGameObject<Car>(m_SoundEnabled, true);
		m_Rivals[0]->SetRival(Vector4(0.02f, 0.11f, 0.30f, 1.0f), 1.35f, 0.88f);
		m_Rivals[1] = AddGameObject<Car>(m_SoundEnabled, true);
		m_Rivals[1]->SetRival(Vector4(0.40f, 0.25f, 0.02f, 1.0f), -1.35f, 0.94f);
		PlaceRivals();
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
	}



	m_CarCamera->SetLoacation(m_Field);
}




void GameScene::PlaceRivals()
{
	const auto& line = m_Field->GetModel()->GetRacingLine();
	if (line.size() <= 32) return;
	const Vector3 player = m_Car->GetPosition();
	size_t nearest = 0;
	float best = FLT_MAX;
	for (size_t i = 0; i < line.size(); ++i)
	{
		Vector3 d = line[i].Smooth - player;
		const float distance = d.X * d.X + d.Z * d.Z;
		if (distance < best) { best = distance; nearest = i; }
	}
	const float offsets[RivalCount] = { 1.35f, -1.35f };
	const int ahead[RivalCount] = { 16, 34 };
	for (int r = 0; r < RivalCount; ++r)
	{
		if (!m_Rivals[r]) continue;
		const size_t i = (nearest + ahead[r]) % line.size();
		Vector3 across = line[i].PositiveEdge - line[i].NegativeEdge;
		across.Y = 0;
		across /= fmaxf(0.01f, across.Length());
		Vector3 forward = line[(i + 2) % line.size()].Smooth
			- line[(i + line.size() - 2) % line.size()].Smooth;
		const float yaw = atan2f(forward.X, forward.Z);
		Vector3 position = line[i].Smooth + across * offsets[r];
		position.Y += 0.45f;
		m_Rivals[r]->InitPositionRotation(position, yaw, m_Field);
		m_Rivals[r]->SetRivalTraffic(offsets[r], 1000.0f);
	}
}

void GameScene::UpdateRivals(float dt)
{
	if (!m_RivalsEnabled) return;
	const float offsets[RivalCount] = { 1.35f, -1.35f };
	// Snapshot positions before advancing either opponent.
	Vector3 positions[RivalCount + 1], velocities[RivalCount + 1];
	positions[0] = m_Car->GetPosition();
	velocities[0] = m_Car->GetVelocity();
	for (int r = 0; r < RivalCount; ++r)
	{
		if (!m_Rivals[r]) return;
		positions[r + 1] = m_Rivals[r]->GetPosition();
		velocities[r + 1] = m_Rivals[r]->GetVelocity();
	}
	for (int r = 0; r < RivalCount; ++r)
	{
		Vector3 forward = m_Rivals[r]->GetDirection();
		forward.Y = 0;
		forward /= fmaxf(0.01f, forward.Length());
		float limit = 1000.0f;
		for (int other = 0; other <= RivalCount; ++other)
		{
			if (other == r + 1) continue;
			Vector3 delta = positions[other] - positions[r + 1];
			delta.Y = 0;
			const float gap = Vector3::Dot(delta, forward);
			const float lateral = fabsf(Vector3::Cross(forward, delta).Y);
			if (gap > 0 && gap < 32 && lateral < 2.5f)
			{
				const float leadSpeed = fmaxf(0.0f, Vector3::Dot(velocities[other], forward));
				limit = fminf(limit, leadSpeed + fmaxf(0.0f, gap - 6.0f) * 0.9f);
			}
		}
		m_Rivals[r]->SetRivalTraffic(offsets[r], limit);
	}
	for (Car* rival : m_Rivals)
		rival->Update(true, true, dt);
}

void GameScene::ResolveVehicleCollisions()
{
	if (!m_RivalsEnabled) return;
	Car* cars[RivalCount + 1] = { m_Car };
	for (int i = 0; i < RivalCount; ++i) cars[i + 1] = m_Rivals[i];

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
				VehicleContact contact;
				if (!FindVehicleContact(boxA, boxB, contact)) continue;
				Vector3 translationA, translationB;
				ResolveVehicleContact(a, b, contact, translationA, translationB);
				if (translationA.LengthSq() > 0.0f) cars[i]->TranslateForCollision(translationA);
				if (translationB.LengthSq() > 0.0f) cars[j]->TranslateForCollision(translationB);
			}
		}
	}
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
		else for (Car* rival : m_Rivals) if (rival) rival->SetRivalAudible(false);
	}
	if (InputManager::GetInstance()->GetKeyTrigger(VK_F7))
		m_RacingLineVisible = !m_RacingLineVisible;



	float dt = 1.0f / 60.0f / 10.0f;

	const Vector3 before = m_Car->GetPosition();
	m_Car->Update(true, true, dt);
	UpdateRivals(dt);
	ResolveVehicleCollisions();
	m_Timer.Update(m_Field->GetModel()->GetRacingLine(), before, m_Car->GetPosition(), dt);





	Vector3 lightDirection = m_Field->GetLightDirection();
	m_ShadowCamera[0]->SetLightDirection(lightDirection);
	m_ShadowCamera[1]->SetLightDirection(lightDirection);
	m_ShadowCamera[2]->SetLightDirection(lightDirection);


	m_CarCamera->Update();



	m_Field->Update(dt);
	m_Sky->Update();


	m_SmokeManager->Update(dt);


	m_CurrentCamera = m_CarCamera;



	InputManager* inputManager = InputManager::GetInstance();
	GameManager* gameManager = GameManager::GetInstance();

	if (inputManager->GetButtonTrigger(6) || inputManager->GetKeyTrigger(VK_F3))
	{
		GameScene* scene = gameManager->FadeScene<GameScene>();
		if (scene)
		{
			scene->m_Replay = true;
		}
	}
	
	if (inputManager->GetButtonTrigger(7) || inputManager->GetKeyTrigger(VK_F4) || inputManager->GetKeyTrigger(VK_RETURN))
	{
		gameManager->FadeScene<CarSelectScene>();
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


namespace
{
	int ProjectedShadowLod(Camera* viewer, Car* car)
	{
		const float distance = max((car->GetPosition() - viewer->GetDrawPosition()).Length(), 0.5f);
		const float projectedHeight = 1.5f * fabsf(viewer->GetProjectionMatrix().M[1][1]) / (2.0f * distance);
		if (projectedHeight > 0.08f) return 1;
		if (projectedHeight > 0.025f) return 2;
		return 4;
	}
}
void GameScene::DrawDepth(int Index)
{
	RenderManager::GetInstance()->SetPipelineState("ShadowDepth");

	m_ShadowCamera[Index]->Draw();

	if (Index == 0)
	{
		m_Car->DrawDepth(m_ShadowCamera[Index], ProjectedShadowLod(m_CarCamera, m_Car), false);
	}
	else
	{
		m_Field->DrawDepth(m_ShadowCamera[Index], true);

		if (m_RivalsEnabled)
		{
			for (Car* rival : m_Rivals)
			{
				if (!rival) continue;
				const int lod = ProjectedShadowLod(m_CarCamera, rival);
				rival->DrawDepth(m_ShadowCamera[Index], lod, Index == 2 && lod == 4);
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
	const Vector3 eye = m_CarCamera->GetDrawPosition();
	//m_Car->Draw(m_CarCamera, m_Car->GetRenderLod(eye));
	m_Car->Draw(m_CarCamera, 0);
	if (m_RivalsEnabled)
		for (Car* rival : m_Rivals)
			//if (rival) rival->Draw(m_CarCamera, rival->GetRenderLod(eye));
			if (rival) rival->Draw(m_CarCamera, 0);

}



void GameScene::DrawShrink()
{

	m_SmokeManager->Draw(m_CarCamera);

}

void GameScene::DrawUI()
{
	Scene::DrawUI();

	if (m_Field->IsTsukuba())
	{
		auto* hud = ImGui::GetForegroundDrawList();
		const float x = ImGui::GetIO().DisplaySize.x - 238.0f;
		const ImU32 white = IM_COL32(245, 248, 252, 255);
		const ImU32 mint = IM_COL32(95, 240, 181, 255);
		hud->AddRectFilled({ x, 18 }, { x + 220, 156 }, IM_COL32(9, 16, 25, 215), 8);
		char text[64];
		sprintf_s(text, "LAP %02d       TARGET  1:00.000", m_Timer.Lap);
		hud->AddText({ x + 14, 30 }, mint, text);
		auto timeRow = [&](double seconds, const char* label, float y, float size)
		{
			const int ms = (int)lround(seconds * 1000);
			if (seconds > 0 || !label[0])
				sprintf_s(text, "%s%d:%02d.%03d", label, ms / 60000, ms / 1000 % 60, ms % 1000);
			else
				sprintf_s(text, "%s-:--.---", label);
			hud->AddText(ImGui::GetFont(), size, { x + 14, y },
				seconds > 0 && seconds <= LapTimer::Target && label[0] ? mint : white, text);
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


int GameScene::RunTelemetry(const wchar_t* path, int seconds, int hz, bool automatic, int assists, int profile, int throttlePercent, int physicsHz)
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
		"load_fl,load_fr,load_rl,load_rr,ground_fl,ground_fr,ground_rl,ground_rr,body_contacts\n";
	out.precision(9);
	m_Car->SetAutoPlay(true);
	m_Car->SetAutomaticTransmission(automatic);
	m_Car->SetAutoPlayTestProfile(profile);
	m_Car->SetAutoPlayThrottleCap(throttlePercent * 0.01f);
	m_Car->SetDrivingAssists((assists & 1) != 0, (assists & 2) != 0, (assists & 4) != 0);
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
		m_Car->Update(true, true, dt);
		m_Timer.Update(line, before, m_Car->GetPosition(), dt);
		if (tick % (physicsHz / hz) == 0)
		{
			out << tick / double(physicsHz) << ',' << m_Timer.Lap << ',' << m_Timer.Current << ',';
			m_Car->WriteTelemetry(out, m_Field);
		}
		if (tick % physicsHz == 0 && !out.flush()) return 5;
	}
	out.close();
	return out ? 0 : 5;
}
