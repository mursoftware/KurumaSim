
#include "Pch.h"

#include "GameManager.h"
#include "RenderManager.h"
#include "Camera.h"
#include "Meter.h"



Meter::Meter()
{

	m_PanleTexture = RenderManager::GetInstance()->LoadTexture("Asset\\meter.dds");
	m_NeedleTexture = RenderManager::GetInstance()->LoadTexture("Asset\\needle.dds");
	m_NumberTexture = RenderManager::GetInstance()->LoadTexture("Asset\\number_digi.dds");
	m_GearTexture = RenderManager::GetInstance()->LoadTexture("Asset\\gear_display.dds");
	m_AssistTexture = RenderManager::GetInstance()->LoadTexture("Asset\\assist_indicators.dds");

}



Meter::~Meter()
{
}



void Meter::Update(float dt, AssistStatus abs, AssistStatus tcs, AssistStatus esc)
{
	const AssistStatus statuses[] = { abs, tcs, esc };
	unsigned int displayState = 0;
	for (int i = 0; i < 3; ++i)
	{
		Indicator& indicator = m_AssistIndicators[i];
		indicator.Enabled = statuses[i].Enabled;
		if (!indicator.Enabled || !statuses[i].AllowHold)
			indicator.HoldTime = 0.0f;
		else if (statuses[i].Active)
			indicator.HoldTime = 0.2f;
		else
			indicator.HoldTime = max(0.0f, indicator.HoldTime - dt);
		if (indicator.Enabled)
			displayState |= 1u << (2 * i);
		if (indicator.HoldTime > 0.0f)
			displayState |= 2u << (2 * i);
	}
	// The simulation updates the lamps while the draw thread renders them.
	m_AssistDisplayState.store(displayState);
}



void Meter::DrawUI()
{
	RenderManager* render = RenderManager::GetInstance();
	Camera* camera = GameManager::GetInstance()->GetScene()->GetCurrentCamera();

	int cameraViewMode = camera->GetViewMode();


	if (!(cameraViewMode == 1 || cameraViewMode == 0))
		return;


	Vector3 position;
	float size = 160.0f;


	if (cameraViewMode == 0)
		position = Vector3(780.0f, -360.0f, 0.0f);

	if (cameraViewMode == 1)
		position = Vector3(0.0f, -380.0f, 0.0f);



	{
		render->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 0, m_PanleTexture->ShaderResourceView.Index);
		render->DrawSprite(
			position,
			Vector3(size, size, 1.0f),
			Vector3(0.0f, 0.0f, 0.0f),
			Vector4(1.0f, 1.0f, 1.0f, 0.8f));
	}






	if (m_GearTexture && m_GearTexture->Resource.Get())
	{
		const int displayState = m_GearDisplayState.load();
		const bool clutchDisengaged = displayState >= GearDisplayCellCount;
		const int displayIndex = displayState % GearDisplayCellCount;
		const int column = displayIndex % GearDisplayColumns;
		const int row = displayIndex / GearDisplayColumns;
		const float cellWidth = 1.0f / GearDisplayColumns;
		const float cellHeight = 1.0f / GearDisplayRows;

		// The first row is MT, and the second contains the AT positions.
		render->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 0, m_GearTexture->ShaderResourceView.Index);
		render->DrawSprite(
			position + Vector3(0.0f, 65.0f, 0.0f),
			Vector3(size / 5.0f, size / 5.0f, 1.0f),
			Vector3(0.0f, 0.0f, 0.0f),
			Vector4(1.0f, 1.0f, 1.0f, clutchDisengaged ? 0.3f : 0.75f),
			Vector2(column * cellWidth, row * cellHeight),
			Vector2(cellWidth, cellHeight));
	}




	{
		int speedkmph{};
		speedkmph = (int)(m_Speed / 1000.0f * 60.0f * 60.0f);
		speedkmph = abs(speedkmph);

		render->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 0, m_NumberTexture->ShaderResourceView.Index);

		for (int i = 0; i < 3; i++)
		{
			int num = speedkmph % 10;
			speedkmph /= 10;

			render->DrawSprite(
				position + Vector3(130.0, -85.0f, 0.0f) + Vector3(-30.0f * i, 0.0f, 0.0f),
				Vector3(size / 10.0f, size / 5.0f, 1.0f),
				Vector3(0.0f, 0.0f, 0.0f),
				Vector4(1.0f, 1.0f, 1.0f, 0.75f),
				Vector2(num * 0.1f, 0.0f),
				Vector2(0.1f, 1.0f));
		}

	}



	{
		float needleRotation = -PI + m_RPM / 200.0f;

		render->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 0, m_NeedleTexture->ShaderResourceView.Index);
		render->DrawSprite(
			position,
			Vector3(size / 4.0f, size, 1.0f),
			Vector3(0.0f, 0.0f, needleRotation),
			Vector4(1.0f, 1.0f, 1.0f, 0.8f));
	}

	// Draw the assist lamps over the dial and needle. The fourth atlas cell is
	// a slash for an assist that has been switched off.
	if (m_AssistTexture && m_AssistTexture->Resource.Get())
	{
		const unsigned int displayState = m_AssistDisplayState.load();
		const Vector3 lampPosition[3] = {{80.0f, -20.0f, 0.0f}, {80.0f, 20.0f, 0.0f}, {120.0f, 20.0f, 0.0f}};
		render->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 0, m_AssistTexture->ShaderResourceView.Index);
		for (int i = 0; i < 3; ++i)
		{
			const bool enabled = (displayState & (1u << (2 * i))) != 0;
			const bool active = (displayState & (2u << (2 * i))) != 0;
			const Vector3 lampSize(20.0f, 20.0f, 1.0f);
			const Vector3 rotation(0.0f, 0.0f, 0.0f);
			const Vector4 color = !enabled ? Vector4(0.38f, 0.40f, 0.42f, 0.5f)
								: active ? Vector4(1.0f, 0.67f, 0.16f, 1.0f)
								: Vector4(0.62f, 0.65f, 0.68f, 0.5f);

			render->DrawSprite(position + lampPosition[i], lampSize, rotation, color,
				Vector2(i * 0.25f, 0.0f), Vector2(0.25f, 1.0f));

			if (!enabled)
				render->DrawSprite(position + lampPosition[i], lampSize, rotation, color,
					Vector2(0.75f, 0.0f), Vector2(0.25f, 1.0f));
		}
	}


}
