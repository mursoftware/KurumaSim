#include "Pch.h"
#include "GameManager.h"
#include "CarSelectScene.h"
#include "GameScene.h"
#include "Camera.h"
#include "CarCamera.h"
#include "EnvCamera.h"
#include "ShadowCamera.h"
#include "Field.h"
#include "Car.h"
#include "BodyRB.h"
#include "Model.h"
#include "RenderManager.h"
#include "Main.h"
#include <cmath>
#include <algorithm>

namespace
{
	constexpr int MenuRows = 5;
	constexpr float PanelWidth = 380.0f, PanelHeight = 548.0f;

	struct MenuLayout
	{
		float X{}, Y{}, Scale{};

		ImVec2 Point(float x, float y) const { return { X + x * Scale, Y + y * Scale }; }
		float RowTop(int row) const { return 80.0f + row * 70.0f; }
	};

	MenuLayout MakeLayout(float width, float height)
	{
		const float scale = fminf(1.5f, fminf(width / 1280.0f, height / 720.0f));
		return { 28.0f * scale, (height - PanelHeight * scale) * 0.5f, scale };
	}

	int StickDirection(float value, int previous)
	{
		if (value > 0.65f || (previous > 0 && value > 0.35f)) return 1;
		if (value < -0.65f || (previous < 0 && value < -0.35f)) return -1;
		return 0;
	}

	void DrawLabel(ImDrawList& draw, ImVec2 position, float size, ImU32 color, const char* label)
	{
		draw.AddText(ImGui::GetFont(), size, position, color, label);
	}

	void DrawArrow(ImDrawList& draw, const MenuLayout& layout, float x, float y, int direction, ImU32 color)
	{
		const ImVec2 tip = layout.Point(x + direction * 4.0f, y);
		const ImVec2 a = layout.Point(x - direction * 3.0f, y - 5.0f);
		const ImVec2 b = layout.Point(x - direction * 3.0f, y + 5.0f);
		draw.AddTriangleFilled(tip, a, b, color);
	}

	int ColorChannel(float value)
	{
		return static_cast<int>(fminf(1.0f, fmaxf(0.0f, value)) * 255.0f + 0.5f);
	}
}

CarSelectScene::CarSelectScene() = default;

CarSelectScene::CarSelectScene(const DriveSelection& selection)
	: m_Selection(selection), m_HasSelection(true)
{
}








CarSelectScene::~CarSelectScene() = default;

Car* CarSelectScene::GetPreviewCar() const
{
	std::lock_guard<std::mutex> lock(m_SelectionMutex);
	return m_CarIndex < m_Vehicles.size() ? m_Vehicles[m_CarIndex].Preview : nullptr;
}

void CarSelectScene::SelectOption(int row, int option)
{
	switch (row)
	{
	case 0:
		if (option >= 0 && static_cast<size_t>(option) < m_Vehicles.size())
		{
			m_CarIndex = static_cast<size_t>(option);
			m_Selection.CarId = m_Vehicles[m_CarIndex].Id;
			const auto& paints = m_Vehicles[m_CarIndex].Preview->GetBodyPaintOptions();
			if (!paints.empty())
			{
				m_ColorIndex = m_Selection.BodyColorIndex > 0
					? static_cast<size_t>(m_Selection.BodyColorIndex) : 0;
				if (m_ColorIndex >= paints.size()) m_ColorIndex = paints.size() - 1;
				m_Selection.BodyColorIndex = static_cast<int>(m_ColorIndex);
				m_Vehicles[m_CarIndex].Preview->SetBodyColor(m_Selection.BodyColorIndex);
			}
			else
			{
				m_ColorIndex = 0;
			}
		}
		break;
	case 1:
		if (m_CarIndex < m_Vehicles.size())
		{
			const auto& paints = m_Vehicles[m_CarIndex].Preview->GetBodyPaintOptions();
			if (option >= 0 && static_cast<size_t>(option) < paints.size())
			{
				m_ColorIndex = static_cast<size_t>(option);
				m_Selection.BodyColorIndex = static_cast<int>(m_ColorIndex);
				m_Vehicles[m_CarIndex].Preview->SetBodyColor(m_Selection.BodyColorIndex);
			}
		}
		break;
	case 2: m_Selection.Automatic = option != 0; break;
	case 3: m_Selection.Mode = option == 0 ? DriveMode::TimeTrial : DriveMode::Race; break;
	case 4: m_Selection.Course = option == 0 ? DriveCourse::Tsukuba : DriveCourse::Forest; break;
	}
}

void CarSelectScene::ChangeOption(int direction)
{
	if (m_Focus == 0 && !m_Vehicles.empty())
	{
		const int count = static_cast<int>(m_Vehicles.size());
		SelectOption(0, (static_cast<int>(m_CarIndex) + direction + count) % count);
	}
	else if (m_Focus == 1 && m_CarIndex < m_Vehicles.size())
	{
		const auto& paints = m_Vehicles[m_CarIndex].Preview->GetBodyPaintOptions();
		if (!paints.empty())
		{
			const int count = static_cast<int>(paints.size());
			SelectOption(1, (static_cast<int>(m_ColorIndex) + direction + count) % count);
		}
	}
	else if (m_Focus > 0 && m_Focus < MenuRows)
		SelectOption(m_Focus, direction > 0 ? 1 : 0);
}

void CarSelectScene::Load()
{



	m_CarCamera = AddGameObject<CarCamera>();
	m_CarCamera->SetViewMode(2);
	m_CarCamera->SetLockViewMode(true);
	m_CarCamera->SetGamepadOrbitEnabled(true);
	m_CarCamera->SetAutoOrbitSpeed(0.12f);
	m_CarCamera->SetOrbitDistance(6.0f);
	m_CarCamera->SetWhiteBalance(6600.0f);
	m_CurrentCamera = m_CarCamera;
	m_DebugVisible = false;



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
	m_Field->Load(0);
	m_GarageModel = std::make_unique<Model>();
	m_GarageModel->Load("Asset\\Road\\ShowRoom\\SelectionGarage.obj", THREAD_PRIORITY_ABOVE_NORMAL, false, true);

	if (!m_HasSelection)
		m_Selection.Course = GetPrivateProfileInt("COURSE", "TSUKUBA", 0, ".\\Setting.ini")
			? DriveCourse::Tsukuba : DriveCourse::Forest;

	WIN32_FIND_DATAA entry{};
	HANDLE search = FindFirstFileA("Asset\\Car\\*", &entry);
	if (search != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || entry.cFileName[0] == '.') continue;
			const std::string path = std::string("Asset\\Car\\") + entry.cFileName + "\\data.ini";
			char fullPath[MAX_PATH]{};
			const DWORD length = GetFullPathNameA(path.c_str(), MAX_PATH, fullPath, nullptr);
			if (!length || length >= MAX_PATH || GetFileAttributesA(fullPath) == INVALID_FILE_ATTRIBUTES) continue;
			char model[256]{}, name[256]{};
			GetPrivateProfileStringA("BODY", "MODEL", "", model, sizeof(model), fullPath);
			if (!model[0]) continue;
			GetPrivateProfileStringA("HEAD", "NAME", entry.cFileName, name, sizeof(name), fullPath);
			m_Vehicles.push_back({ entry.cFileName, name, nullptr });
		} while (FindNextFileA(search, &entry));
		FindClose(search);
	}
	std::sort(m_Vehicles.begin(), m_Vehicles.end(), [](const VehicleOption& a, const VehicleOption& b)
	{
		if (a.Id == "DB06" || b.Id == "DB06") return a.Id == "DB06" && b.Id != "DB06";
		return a.Id < b.Id;
	});
	for (size_t i = 0; i < m_Vehicles.size(); ++i)
	{
		auto& vehicle = m_Vehicles[i];
		vehicle.Preview = AddGameObject<Car>(false, false, vehicle.Id);
		vehicle.Preview->SetLodBias(0);
		vehicle.Preview->InitPositionRotation(Vector3(0.0f, 0.43f, 0.0f), 0.0f, m_Field);
		vehicle.Preview->SetJackUp(true);
		if (vehicle.Id == m_Selection.CarId) m_CarIndex = i;
	}
	if (!m_Vehicles.empty())
	{
		m_Selection.CarId = m_Vehicles[m_CarIndex].Id;
		const auto& paints = m_Vehicles[m_CarIndex].Preview->GetBodyPaintOptions();
		if (!paints.empty())
		{
			m_ColorIndex = m_Selection.BodyColorIndex > 0
				? static_cast<size_t>(m_Selection.BodyColorIndex) : 0;
			if (m_ColorIndex >= paints.size()) m_ColorIndex = paints.size() - 1;
			m_Selection.BodyColorIndex = static_cast<int>(m_ColorIndex);
			m_Vehicles[m_CarIndex].Preview->SetBodyColor(m_Selection.BodyColorIndex);
		}
		else
		{
			m_ColorIndex = 0;
		}
	}
	m_CarCamera->SetTargetCar(GetPreviewCar());

}




void CarSelectScene::Update()
{
	InputManager* input = InputManager::GetInstance();
	const bool mouseDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
	const bool focused = GetForegroundWindow() == GetWindow();
	const Vector2 stick = input->GetAxisLeft();
	const int stickX = StickDirection(stick.X, m_StickX);
	const int stickY = StickDirection(stick.Y, m_StickY);
	const bool left = focused && (input->GetKeyTrigger(VK_LEFT) || input->GetKeyTrigger('A')
		|| input->GetButtonTrigger(10) || (stickX < 0 && m_StickX >= 0));
	const bool right = focused && (input->GetKeyTrigger(VK_RIGHT) || input->GetKeyTrigger('D')
		|| input->GetButtonTrigger(11) || (stickX > 0 && m_StickX <= 0));
	const bool up = focused && (input->GetKeyTrigger(VK_UP) || input->GetKeyTrigger('W')
		|| input->GetButtonTrigger(8) || (stickY > 0 && m_StickY <= 0));
	const bool down = focused && (input->GetKeyTrigger(VK_DOWN) || input->GetKeyTrigger('S')
		|| input->GetButtonTrigger(9) || (stickY < 0 && m_StickY >= 0));
	const bool click = focused && mouseDown && !m_MouseDown;
	m_MouseDown = mouseDown;
	m_StickX = stickX;
	m_StickY = stickY;

	if (focused && input->GetKeyTrigger(VK_F1)) m_DebugVisible = !m_DebugVisible;
	bool start = false;
	DriveSelection selection;
	{
		std::lock_guard<std::mutex> lock(m_SelectionMutex);
		if (!m_Starting)
		{
			constexpr int focusCount = MenuRows + 1;
			if (up) m_Focus = (m_Focus + focusCount - 1) % focusCount;
			else if (down) m_Focus = (m_Focus + 1) % focusCount;
			if (left) ChangeOption(-1);
			else if (right) ChangeOption(1);

			if (click)
			{
				RECT client{};
				POINT cursor{};
				if (GetClientRect(GetWindow(), &client) && GetCursorPos(&cursor) && ScreenToClient(GetWindow(), &cursor))
				{
					const MenuLayout layout = MakeLayout(static_cast<float>(client.right), static_cast<float>(client.bottom));
					if (layout.Scale > 0)
					{
						const float x = (cursor.x - layout.X) / layout.Scale;
						const float y = (cursor.y - layout.Y) / layout.Scale;
						if (x >= 16 && x <= PanelWidth - 16)
						{
							for (int row = 0; row < MenuRows; ++row)
							{
								const float top = layout.RowTop(row);
								if (y < top || y > top + 66) continue;
								m_Focus = row;
								if (row == 0 && y >= top + 25)
								{
									if (x <= 55) ChangeOption(-1);
									else if (x >= PanelWidth - 55) ChangeOption(1);
								}
								else if (row == 1 && y >= top + 25)
								{
									if (x <= 55) ChangeOption(-1);
									else if (x >= PanelWidth - 55) ChangeOption(1);
								}
								else if (row > 0 && y >= top + 25)
									SelectOption(row, x < PanelWidth * 0.5f ? 0 : 1);
								break;
							}
							if (y >= 440 && y <= 486) { m_Focus = MenuRows; start = true; }
						}
					}
				}
			}

			if (focused && (input->GetKeyTrigger(VK_F4) || input->GetButtonTrigger(7))) start = true;
			if (focused && (input->GetKeyTrigger(VK_RETURN) || input->GetKeyTrigger(VK_SPACE) || input->GetButtonTrigger(0)))
			{
				if (m_Focus == MenuRows) start = true;
				else ++m_Focus;
			}
			if (start && !m_Vehicles.empty())
			{
				selection = m_Selection;
				m_Starting = true;
			}
			else start = false;
		}
	}
	if (start && !GameManager::GetInstance()->FadeScene<GameScene>(selection))
	{
		std::lock_guard<std::mutex> lock(m_SelectionMutex);
		m_Starting = false;
	}

	const float dt = 1.0f / 60.0f / 10.0f;
	Car* car = GetPreviewCar();
	m_CarCamera->SetTargetCar(car);
	if (car)
	{
		car->Update(false, false, dt);
		m_CarCamera->Update(dt);
	}
	const Vector3 lightDirection = m_Field->GetLightDirection();
	for (auto* camera : m_ShadowCamera) camera->SetLightDirection(lightDirection);
	m_Field->Update(dt);
	m_CurrentCamera = m_CarCamera;
}

void CarSelectScene::DrawEnvStatic(int Index)
{

	m_EnvCamera[Index]->SetPosition(Vector3(0.0f, 2.0f, 0.0f));
	m_EnvCamera[Index]->PreDraw();
	m_EnvCamera[Index]->Draw();



	m_Field->DrawLighting();
	DrawGarage(m_EnvCamera[Index]);
}



void CarSelectScene::DrawEnv(int Index)
{

	Car* car = GetPreviewCar();
	Vector3 envCamPosition = car ? car->GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
	envCamPosition.Y += 1.0f;
	m_EnvCamera[Index]->SetPosition(envCamPosition);
	m_EnvCamera[Index]->PreDraw();
	m_EnvCamera[Index]->Draw();



	m_Field->DrawLighting();
	DrawGarage(m_EnvCamera[Index]);

}


void CarSelectScene::PreDraw()
{
	Scene::PreDraw();
	if (Car* car = GetPreviewCar())
		car->UpdateRenderLod(m_CarCamera);
}

void CarSelectScene::DrawDepth(int Index)
{

	m_ShadowCamera[Index]->Draw();


	m_Field->DrawDepth(m_ShadowCamera[Index]);

	if (Index == 0)
	{
		std::lock_guard<std::mutex> lock(m_SelectionMutex);
		if (m_CarIndex < m_Vehicles.size()) m_Vehicles[m_CarIndex].Preview->DrawDepth(m_ShadowCamera[Index]);
	}

}



void CarSelectScene::DrawZPrePass()
{
	//Scene::Draw();

	m_CarCamera->Draw();


	//m_Field->DrawDepth(m_CarCamera);
	//m_Sky->DrawDepth(m_CarCamera);
	//m_Car->DrawDepth(m_CarCamera, 0);

}



void CarSelectScene::Draw()
{
	//Scene::Draw();

	m_CarCamera->Draw();


	m_Field->DrawLighting();
	DrawGarage(m_CarCamera);

	std::lock_guard<std::mutex> lock(m_SelectionMutex);
	if (m_CarIndex < m_Vehicles.size()) m_Vehicles[m_CarIndex].Preview->Draw(m_CarCamera);

}

void CarSelectScene::DrawGarage(Camera* drawCamera)
{
	if (!m_GarageModel || !m_GarageModel->IsLoaded())
		return;

	RenderManager* render = RenderManager::GetInstance();
	render->SetPipelineState("Garage");

	const float size = m_GarageModel->GetSize();
	const Matrix44 scale = Matrix44::Scale(size, size, size);
	const Matrix44 view = drawCamera->GetViewMatrix();
	const Matrix44 oldView = drawCamera->GetOldViewMatrix();
	const Matrix44 projection = drawCamera->GetProjectionMatrix();
	const Matrix44 oldProjection = drawCamera->GetOldProjectionMatrix();

	Matrix44 shadowView[3];
	Matrix44 shadowProjection[3];
	for (int i = 0; i < 3; ++i)
	{
		shadowView[i] = m_ShadowCamera[i]->GetViewMatrix();
		shadowProjection[i] = m_ShadowCamera[i]->GetProjectionMatrix();
	}

	OBJECT_CONSTANT constant{};
	constant.WVP = Matrix44::Transpose(scale * view * projection);
	constant.OldWVP = Matrix44::Transpose(scale * oldView * oldProjection);
	constant.World = Matrix44::Transpose(scale);
	struct GarageShadow
	{
		Matrix44 BodyW;
	} shadowConstant{};
	shadowConstant.BodyW = Matrix44::Identity();
	unsigned int shadowIndex = 0;
	if (Car* car = GetPreviewCar())
	{
		BodyRB* body = car->GetBodyRB();
		if (TEXTURE* shadow = body->GetShadowTexture())
		{
			shadowConstant.BodyW = Matrix44::Transpose(Matrix44::Inverse(body->GetMatrix()));
			shadowIndex = shadow->ShaderResourceView.Index;
			constant.Param.W = 1.0f;
		}
	}
	render->SetConstant(4, &shadowConstant, sizeof(shadowConstant));
	render->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 8, shadowIndex);
	for (int i = 0; i < 3; ++i)
		constant.ShadowWVP[i] = Matrix44::Transpose(scale * shadowView[i] * shadowProjection[i]);
	ShadowCamera::SetShaderConstants(constant, m_ShadowCamera);
	render->SetConstant(2, &constant, sizeof(constant));

	m_GarageModel->Draw();
}

void CarSelectScene::DrawUI()
{
	Scene::DrawUI();
	DriveSelection selection;
	size_t carIndex{};
	size_t colorIndex{};
	int focus{};
	{
		std::lock_guard<std::mutex> lock(m_SelectionMutex);
		if (m_Starting) return;
		selection = m_Selection;
		carIndex = m_CarIndex;
		colorIndex = m_ColorIndex;
		focus = m_Focus;
	}
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	const MenuLayout layout = MakeLayout(display.x, display.y);
	if (layout.Scale <= 0) return;
	ImDrawList& draw = *ImGui::GetForegroundDrawList();
	const float scale = layout.Scale;
	const ImU32 panel = IM_COL32(11, 19, 29, 235);
	const ImU32 rowColor = IM_COL32(29, 41, 55, 235);
	const ImU32 buttonColor = IM_COL32(45, 59, 73, 255);
	const ImU32 accent = IM_COL32(73, 206, 184, 255);
	const ImU32 active = IM_COL32(27, 98, 94, 255);
	const ImU32 white = IM_COL32(239, 245, 249, 255);
	const ImU32 muted = IM_COL32(157, 178, 192, 255);
	draw.AddRectFilled(layout.Point(0, 0), layout.Point(PanelWidth, PanelHeight), panel, 10 * scale);
	draw.AddRectFilled(layout.Point(16, 19), layout.Point(20, 51), accent, 2 * scale);
	DrawLabel(draw, layout.Point(30, 13), 25 * scale, white, "DRIVE SETUP");
	DrawLabel(draw, layout.Point(30, 44), 15 * scale, muted, "Session configuration");

	const char* labels[] = { "VEHICLE", "BODY COLOR", "TRANSMISSION", "GAME MODE", "COURSE" };
	const char* choices[][2] = { { "", "" }, { "", "" }, { "MT", "AT" }, { "Time Trial", "Race" }, { "Tsukuba", "Forest" } };
	const int selected[] = { 0, 0, static_cast<int>(selection.Automatic),
		static_cast<int>(selection.Mode == DriveMode::Race), static_cast<int>(selection.Course == DriveCourse::Forest) };
	for (int row = 0; row < MenuRows; ++row)
	{
		const float top = layout.RowTop(row);
		draw.AddRectFilled(layout.Point(16, top), layout.Point(364, top + 66), rowColor, 6 * scale);
		if (focus == row)
			draw.AddRect(layout.Point(16, top), layout.Point(364, top + 66), accent, 6 * scale, 0, 1.5f * scale);
		DrawLabel(draw, layout.Point(27, top + 6), 15 * scale, focus == row ? accent : muted, labels[row]);
		if (row == 0)
		{
			const char* name = carIndex < m_Vehicles.size() ? m_Vehicles[carIndex].Name.c_str() : "No vehicles found";
			for (int side : { 0, 1 })
			{
				const float x = side == 0 ? 22.0f : 330.0f;
				draw.AddRectFilled(layout.Point(x, top + 28), layout.Point(x + 28, top + 58), buttonColor, 4 * scale);
				DrawArrow(draw, layout, x + 14, top + 43, side == 0 ? -1 : 1, muted);
			}
			const float fontSize = 20 * scale;
			const float width = ImGui::CalcTextSize(name).x * fontSize / ImGui::GetFontSize();
			const ImVec4 clip{ layout.Point(55, top + 26).x, layout.Point(55, top + 26).y,
				layout.Point(325, top + 60).x, layout.Point(325, top + 60).y };
			draw.AddText(ImGui::GetFont(), fontSize, { layout.Point(190, top + 31).x - fminf(width * 0.5f, 135 * scale),
				layout.Point(190, top + 31).y }, white, name, nullptr, 0, &clip);
			char count[32]{};
			sprintf_s(count, "%zu / %zu", m_Vehicles.empty() ? 0 : carIndex + 1, m_Vehicles.size());
			const float countWidth = ImGui::CalcTextSize(count).x * (14 * scale) / ImGui::GetFontSize();
			DrawLabel(draw, { layout.Point(352, top + 7).x - countWidth, layout.Point(352, top + 7).y }, 14 * scale, muted, count);
			continue;
		}
		if (row == 1)
		{
			for (int side : { 0, 1 })
			{
				const float x = side == 0 ? 22.0f : 330.0f;
				draw.AddRectFilled(layout.Point(x, top + 28), layout.Point(x + 28, top + 58), buttonColor, 4 * scale);
				DrawArrow(draw, layout, x + 14, top + 43, side == 0 ? -1 : 1, muted);
			}
			if (carIndex < m_Vehicles.size())
			{
				const auto& paints = m_Vehicles[carIndex].Preview->GetBodyPaintOptions();
				if (!paints.empty())
				{
					const BodyPaintOption& paint = paints[colorIndex % paints.size()];
					const ImU32 swatch = IM_COL32(ColorChannel(paint.Color.X), ColorChannel(paint.Color.Y),
						ColorChannel(paint.Color.Z), 255);
					draw.AddRectFilled(layout.Point(61, top + 31), layout.Point(85, top + 55), swatch, 3 * scale);
					const float size = 16 * scale;
					const ImVec4 clip{ layout.Point(93, top + 29).x, layout.Point(93, top + 29).y,
						layout.Point(325, top + 58).x, layout.Point(325, top + 58).y };
					draw.AddText(ImGui::GetFont(), size, layout.Point(93, top + 34), white,
						paint.Name.c_str(), nullptr, 0, &clip);
				}
				else
					DrawLabel(draw, layout.Point(62, top + 34), 16 * scale, muted, "No colors defined");
			}
			continue;
		}
		for (int option = 0; option < 2; ++option)
		{
			const float left = option == 0 ? 22.0f : 193.0f;
			const float right = option == 0 ? 187.0f : 358.0f;
			draw.AddRectFilled(layout.Point(left, top + 28), layout.Point(right, top + 58),
				selected[row] == option ? active : buttonColor, 4 * scale);
			const float size = 18 * scale;
			const float width = ImGui::CalcTextSize(choices[row][option]).x * size / ImGui::GetFontSize();
			DrawLabel(draw, { layout.Point((left + right) * 0.5f, top + 32).x - width * 0.5f,
				layout.Point(0, top + 32).y }, size, selected[row] == option ? white : muted, choices[row][option]);
		}
	}
	draw.AddRectFilled(layout.Point(16, 440), layout.Point(364, 486),
		m_Vehicles.empty() ? buttonColor : active, 6 * scale);
	if (focus == MenuRows) draw.AddRect(layout.Point(16, 440), layout.Point(364, 486), accent, 6 * scale, 0, 1.5f * scale);
	DrawLabel(draw, layout.Point(32, 451), 22 * scale, white, m_Vehicles.empty() ? "START UNAVAILABLE" : "START DRIVE");
	DrawLabel(draw, layout.Point(20, 495), 14 * scale, muted, "UP/DOWN: Row   LEFT/RIGHT: Change");
	DrawLabel(draw, layout.Point(20, 514), 14 * scale, muted, "ENTER/A: Next   F4/START: Drive");
}

