

#include "Pch.h"
//#include "Common.h"
#include "GameManager.h"
#include "GameScene.h"
#include "Field.h"
#include "TireRB.h"
#include "Setting.h"
#include "Camera.h"
#include "ShadowCamera.h"
#include <cfloat>




void TireRB::Load(const char* FileName, const char* PartName, float ScaleX)
{

	std::string path = FileName;
	path = path.substr(0, path.rfind('\\') + 1);


	std::string fileName;
	fileName = path;
	fileName += GetPrivateProfileStdString(PartName, "MODEL", FileName);
	m_Model[4] = Model::LoadShared((fileName + "_4.obj").c_str(), THREAD_PRIORITY_ABOVE_NORMAL, true);
	m_Model[3] = Model::LoadShared((fileName + "_3.obj").c_str(), THREAD_PRIORITY_LOWEST, true);
	m_Model[2] = Model::LoadShared((fileName + "_2.obj").c_str(), THREAD_PRIORITY_LOWEST, true);
	m_Model[1] = Model::LoadShared((fileName + "_1.obj").c_str(), THREAD_PRIORITY_LOWEST, true);
	m_Model[0] = Model::LoadShared((fileName + "_0.obj").c_str(), THREAD_PRIORITY_LOWEST, true);

	m_ScaleX = ScaleX;


	m_Radius = GetPrivateProfileFloat(PartName, "RADIUS", FileName);
	m_Width = GetPrivateProfileFloat(PartName, "WIDTH", FileName);
	m_Mass = GetPrivateProfileFloat(PartName, "MASS", FileName);

	Init(Vector3(0.0f, 0.0f, 0.0f), Quaternion::Identity());
	//CalcInertiaCylinderX(mass, width, m_Radius);

	//m_Inertia *= GetPrivateProfileVector3(PartName, "INERTIA_RATIO", FileName);;
	m_Inertia = GetPrivateProfileVector3(PartName, "INERTIA", FileName);


	m_BrushStaticFrictionRatio = GetPrivateProfileFloat(PartName, "STATIC_FRICTION", FileName);
	m_BrushDynamicFrictionRatio = GetPrivateProfileFloat(PartName, "DYNAMIC_FRICTION", FileName);

	m_BrushSpringRatio = GetPrivateProfileVector3(PartName, "SPRING_RATIO", FileName) / static_cast<float>(BRUSH_ROW_COUNT);
	for (std::size_t i = 0; i < RoadSurfaceCount; ++i)
	{
		const auto& friction = RoadSurfaceFrictionScales[i];
		m_GripProfiles[i].Build({ m_Radius, m_BrushSpringRatio.Y * BRUSH_ROW_COUNT,
			m_BrushSpringRatio.Z * BRUSH_ROW_COUNT, m_BrushStaticFrictionRatio * friction.StaticScale,
			m_BrushDynamicFrictionRatio * friction.SlidingScale, BRUSHES_PER_ROW });
	}

	m_BrushDamping = 1000.0f;
	m_BrushDampingMax = 5000.0f;


	InitBursh();




}

void TireRB::InitBursh()
{
	m_Grounded = false;
	m_GripLoad = m_GripLateralForce = 0.0f;
	m_FrictionEnergy = 0.0f;
	m_FrictionPosition = Vector3{};
	m_SurfaceLoads.fill(0.0f);

	const float rowWidth = m_Width / BRUSH_ROW_COUNT;
	for (int row = 0; row < BRUSH_ROW_COUNT; row++)
	{
		// Place each row at the center of its share of the tread width.
		const float x = (row - (BRUSH_ROW_COUNT - 1) * 0.5f) * rowWidth;
		for (int i = 0; i < BRUSHES_PER_ROW; i++)
		{
			const float angle = i * 2.0f * PI / BRUSHES_PER_ROW;
			TIRE_BRUSH& brush = m_Brush[row * BRUSHES_PER_ROW + i];
			brush.Position = Vector3(x, sinf(-angle) * m_Radius, cosf(angle) * m_Radius);
			brush.Hit = false;
			brush.HitPosition = Vector3(0.0f, 0.0f, 0.0f);
			brush.Displacement = Vector3(0.0f, 0.0f, 0.0f);
			brush.dx = 0.0f;
		}
	}

}



void TireRB::TranslateForCollision(Vector3 offset)
{
	Translate(offset);
	// Move the brush anchors along the road plane with the corrected wheel.
	for (TIRE_BRUSH& brush : m_Brush)
		if (brush.Hit)
			brush.HitPosition += offset - brush.HitNormal * Vector3::Dot(offset, brush.HitNormal);
}

void TireRB::ApplyDriveImpulse(float impulse)
{
	m_AngularVelocity.X += impulse / m_Inertia.X;
	m_BodyRB->AddTorqueWorld(GetPosition(), GetMatrix().Right() * -impulse, 1.0f);
}

TireBrushGrip::SlipTargets TireRB::GetSlipTargets() const
{
	if (m_GripLoad <= 0.0f)
		return m_GripProfiles[RoadSurfaceIndex(RoadSurface::Asphalt)].Get(0.0f, 0.0f);

	// Blend assist targets by the normal load on each surface across the tread.
	TireBrushGrip::SlipTargets result{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	for (std::size_t i = 0; i < RoadSurfaceCount; ++i)
	{
		const float weight = m_SurfaceLoads[i] / m_GripLoad;
		if (weight <= 0.0f)
			continue;
		const auto targets = m_GripProfiles[i].Get(m_GripLoad, m_GripLateralForce * weight);
		result.brakeStart += targets.brakeStart * weight;
		result.brakeFull += targets.brakeFull * weight;
		result.tractionStart += targets.tractionStart * weight;
		result.tractionRelease += targets.tractionRelease * weight;
		result.freeDriveSlip += targets.freeDriveSlip * weight;
	}
	return result;
}


void TireRB::Update(float dt, float differentialTorque)
{
	GameScene* scene = (GameScene*)GameManager::GetInstance()->GetScene();
	Field* field = scene->GetGameObject<Field>();




	const Model* road = field->GetModel();
	Vector3 hitPosition;
	Vector3 hitNormal;


	m_FrictionEnergy = 0.0f;
	Vector3 frictionPositionSum{};




	StorePositionRotation();



	float ddt = dt / 5.0f;
	float gripLoad = 0.0f, gripLateral = 0.0f;
	std::array<float, RoadSurfaceCount> surfaceLoads{};
	constexpr int brushesPerGroup = 10;
	constexpr float cachePadding = 0.1f;
	// Arc length bounds the distance from the middle brush to either end.
	const float groupRadius = m_Radius * (brushesPerGroup / 2) * (2.0f * PI / BRUSHES_PER_ROW);
	Vector3 cacheCenter{};
	bool cacheValid = false;

	for (int d = 0; d < 5; d++)
	{
		m_Grounded = false;
		ApplyDriveImpulse(differentialTorque * ddt);


		Matrix44 matrix = GetMatrix();
		Vector3 position = GetPosition();
		Vector3 tireRight = matrix.Right();
		const float roundoff = 8.0f * FLT_EPSILON * (fabsf(position.X) + fabsf(position.Y)
			+ fabsf(position.Z) + m_Width + m_Radius + 1.0f);

		// Reuse the spatial search while all rows remain inside the cached volume.
		const Vector3 cacheOffset = position - cacheCenter;
		if (!cacheValid || Vector3::Dot(cacheOffset, cacheOffset) > cachePadding * cachePadding)
		{
			cacheCenter = position;
			const float cacheRadius = m_Radius + fabsf(m_Width) * 0.5f + cachePadding + 0.002f + roundoff;
			road->PrepareRayFaceCache(cacheCenter, cacheRadius, m_RayFaceCache);
			cacheValid = true;
		}

		for (int row = 0; row < BRUSH_ROW_COUNT; ++row)
		{
			TIRE_BRUSH* const brushes = m_Brush + row * BRUSHES_PER_ROW;
			const Vector3 rowCenter = position + tireRight * brushes[0].Position.X;
			road->PrepareRayCandidates(rowCenter, m_Radius, m_RayFaceCache, m_RayCandidates);
			bool groupMayHit = false;
			for (int i = 0; i < BRUSHES_PER_ROW; ++i)
			{
				if (i % brushesPerGroup == 0 && !m_RayCandidates.empty())
				{
					const int middle = i + min(brushesPerGroup, BRUSHES_PER_ROW - i) / 2;
					const Vector3 direction = Vector3::TransformCoord(matrix, brushes[middle].Position) - rowCenter;
					groupMayHit = false;
					for (const auto& candidate : m_RayCandidates)
					{
						// All rays start in front of the plane. At least one tip must reach it.
						if (Vector3::Dot(candidate.Face->Normal, direction) <= candidate.PlaneDistance + groupRadius + roundoff)
						{
							groupMayHit = true;
							break;
						}
					}
				}

				TIRE_BRUSH& brush = brushes[i];
				Vector3 bp;
				RoadSurface surface = RoadSurface::Asphalt;
				if (groupMayHit)
					bp = Vector3::TransformCoord(matrix, brush.Position);
				if (groupMayHit && Model::RayHitCheck(rowCenter, bp - rowCenter, m_RayCandidates, &hitPosition, &hitNormal, &surface))
				{
					m_Grounded = true;
					if (!brush.Hit)
					{
						brush.Hit = true;
						brush.HitPosition = hitPosition;
					}

					brush.HitNormal = hitNormal;
					Vector3 dv = (brush.HitPosition - bp);

					float dy = Vector3::Dot(dv, hitNormal);
					Vector3 dvy = hitNormal * dy;

					float dx = Vector3::Dot(dv - dvy, tireRight);
					Vector3 dvx = tireRight * dx;

					brush.dx = dx;

					Vector3 dvz = dv - dvy - dvx;
					float dz = dvz.Length();


					//Vector3 rfv = (dv - brush.Displacement) / ddt * m_BrushDamping;
					//float rfl = rfv.Length();
					//if (rfl > m_BrushDampingMax)
					//{
					//	rfl = m_BrushDampingMax;
					//	rfv.Normalize();
					//	rfv *= rfl;
					//}

					brush.Displacement = dv;

					Vector3 fy = dvy * m_BrushSpringRatio.Y;
					Vector3 fx = dvx * m_BrushSpringRatio.X;
					Vector3 fz = dvz * m_BrushSpringRatio.Z;

					Vector3 fh = fx + fz;
					float fhl = fh.Length();

					constexpr float brushNormalForceLimit = TireBrushGrip::NormalLimitPerSample / BRUSH_ROW_COUNT;
					float fyl = fy.Length();
					if (fyl > brushNormalForceLimit)
					{
						fy /= fyl;
						fyl = brushNormalForceLimit;
						fy *= fyl;
					}
					gripLoad += fyl / 5.0f;
					surfaceLoads[RoadSurfaceIndex(surface)] += fyl / 5.0f;
					
					const auto& friction = RoadSurfaceFrictionScales[RoadSurfaceIndex(surface)];
					Vector3 slipCorrection{};
					const bool sliding = fhl > fyl * m_BrushStaticFrictionRatio * friction.StaticScale;
					if (sliding)
					{
						float fhld = fyl * m_BrushDynamicFrictionRatio * friction.SlidingScale;
						fh.Normalize();
						fh *= fhld;
						Vector3 fxd = tireRight * Vector3::Dot(fh, tireRight);
						Vector3 fzd = fh - fxd;
						slipCorrection = (fxd - fx) / m_BrushSpringRatio.X + (fzd - fz) / m_BrushSpringRatio.Z;
						brush.HitPosition += slipCorrection;
					}

					// Stretch the friction circle laterally after the brush slip update.
					// Project onto the road so camber cannot add normal force.
					constexpr float lateralGrip = 1.5f;
					const Vector3 lateral = tireRight - hitNormal * Vector3::Dot(tireRight, hitNormal);
					const float lateralSq = Vector3::Dot(lateral, lateral);
					if (lateralSq > 1e-6f)
					{
						const float lateralForce = Vector3::Dot(fh, lateral);
						gripLateral += fabsf(lateralForce) / (5.0f * sqrtf(lateralSq));
						fh += lateral * ((lateralGrip - 1.0f) * lateralForce / lateralSq);
					}

					if (ddt > 0.0f && sliding)
					{
						// Friction work over the plastic brush displacement, in joules.
						// Remove normal components so suspension motion contributes no skid energy.
						const Vector3 slip = slipCorrection - hitNormal * Vector3::Dot(slipCorrection, hitNormal);
						const Vector3 force = fh - hitNormal * Vector3::Dot(fh, hitNormal);
						const float energy = fmaxf(0.0f, -Vector3::Dot(force, slip));
						m_FrictionEnergy += energy;
						frictionPositionSum += hitPosition * energy;
					}

					AddForceWorld(hitPosition, fy + fh, ddt);

				}
				else if (brush.Hit)
				{
					brush.Hit = false;
					brush.HitPosition = Vector3(0.0f, 0.0f, 0.0f);
					brush.Displacement = Vector3(0.0f, 0.0f, 0.0f);
				}
			}


		}


		UpdatePositionRotation(ddt);
	}
	m_FrictionPosition = m_FrictionEnergy > 0.0f ? frictionPositionSum / m_FrictionEnergy : GetPosition();
	// Smooth the load estimate used by the assist thresholds across contact samples.
	if (!m_Grounded)
	{
		m_GripLoad = m_GripLateralForce = 0.0f;
		m_SurfaceLoads.fill(0.0f);
	}
	else if (m_GripLoad <= 0.0f)
	{
		m_GripLoad = gripLoad;
		m_GripLateralForce = gripLateral;
		m_SurfaceLoads = surfaceLoads;
	}
	else
	{
		const float blend = 1.0f - expf(-fmaxf(0.0f, dt) / 0.03f);
		m_GripLoad += (gripLoad - m_GripLoad) * blend;
		m_GripLateralForce += (gripLateral - m_GripLateralForce) * blend;
		for (std::size_t i = 0; i < RoadSurfaceCount; ++i)
			m_SurfaceLoads[i] += (surfaceLoads[i] - m_SurfaceLoads[i]) * blend;
	}

}




void TireRB::DrawDebug(const char* DebugName)
{
	if (ImGui::Begin(DebugName))
	{
		ImGui::Text("Friction work this step: %.1f J", m_FrictionEnergy);
		//ImGui::TextUnformatted("Tread: -X to +X, left to right");

		float contactY = 0.0f;
		float contactZ = 0.0f;
		bool contactSamples[BRUSHES_PER_ROW]{};
		int contactCount = 0;
		for (int i = 0; i < BRUSH_ROW_COUNT * BRUSHES_PER_ROW; ++i)
		{
			const TIRE_BRUSH& brush = m_Brush[i];
			if (brush.Hit)
			{
				contactY += brush.Position.Y;
				contactZ += brush.Position.Z;
				contactSamples[i % BRUSHES_PER_ROW] = true;
				++contactCount;
			}
		}
		//if (contactCount == 0)
		//{
		//	ImGui::TextUnformatted("No contact");
		//	ImGui::End();
		//	return;
		//}
		const bool hasContactCenter = fabsf(contactY) + fabsf(contactZ) > 1.0e-6f;
		if (!hasContactCenter)
		{
			Matrix44 wheel = GetMatrix();
			contactY = -wheel.Up().Y;
			contactZ = -wheel.Front().Y;
		}
		constexpr int centerRow = BRUSHES_PER_ROW / 2;
		const float angle = atan2f(-contactY, contactZ);
		const int centerSample = static_cast<int>(floorf(angle * BRUSHES_PER_ROW / (2.0f * PI)));
		//ImGui::TextUnformatted(hasContactCenter ? "Outlined row: contact center" : "Outlined row: bottom of tire");

		const int firstSample = centerSample - centerRow + BRUSHES_PER_ROW;
		const auto sampleAtRow = [firstSample](int row)
		{
			return (firstSample + row) % BRUSHES_PER_ROW;
		};
		constexpr int contextRows = 2;
		int firstVisibleRow = centerRow;
		int lastVisibleRow = centerRow;
		for (int row = 0; row < BRUSHES_PER_ROW; ++row)
		{
			if (contactSamples[sampleAtRow(row)])
			{
				firstVisibleRow = min(firstVisibleRow, row);
				lastVisibleRow = max(lastVisibleRow, row);
			}
		}
		firstVisibleRow = max(0, firstVisibleRow - contextRows);
		lastVisibleRow = min(BRUSHES_PER_ROW - 1, lastVisibleRow + contextRows);
		const int visibleRows = lastVisibleRow - firstVisibleRow + 1;

		const ImVec4 negativeColor(0.25f, 0.60f, 1.0f, 1.0f);
		const ImVec4 positiveColor(1.0f, 0.55f, 0.20f, 1.0f);
		const ImVec4 neutralColor(0.75f, 0.75f, 0.75f, 1.0f);
		//ImGui::TextColored(negativeColor, "-10 mm");
		//ImGui::SameLine();
		//ImGui::TextColored(neutralColor, "0");
		//ImGui::SameLine();
		//ImGui::TextColored(positiveColor, "+10 mm");
		//ImGui::SameLine();
		//ImGui::TextDisabled("Dark: no contact");

		// Scale both axes equally so the grid follows the physical brush spacing.
		const float treadSpacing = m_Width / BRUSH_ROW_COUNT;
		const float arcSpacing = 2.0f * PI * m_Radius / BRUSHES_PER_ROW;
		const float heightToWidth = treadSpacing > 0.0f && arcSpacing > 0.0f
			? arcSpacing / treadSpacing : 1.0f;
		const float preferredWidth = ImGui::GetTextLineHeight() * 12.0f;
		const float gridWidth = max(1.0f, min(preferredWidth, ImGui::GetContentRegionAvail().x));
		const float cellWidth = gridWidth / BRUSH_ROW_COUNT;
		const float cellHeight = cellWidth * heightToWidth;
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(gridWidth, cellHeight * visibleRows));

		ImDrawList* drawList = ImGui::GetWindowDrawList();
		for (int row = 0; row < visibleRows; row++)
		{
			const int sample = sampleAtRow(firstVisibleRow + row);
			for (int column = 0; column < BRUSH_ROW_COUNT; column++)
			{
				const TIRE_BRUSH& brush = m_Brush[column * BRUSHES_PER_ROW + sample];
				ImU32 color = IM_COL32(42, 42, 42, 255);
				if (brush.Hit)
				{
					const ImVec4& limitColor = brush.dx < 0.0f ? negativeColor : positiveColor;
					const float amount = min(fabsf(brush.dx) / 0.01f, 1.0f);
					const ImVec4 contactColor(
						neutralColor.x + (limitColor.x - neutralColor.x) * amount,
						neutralColor.y + (limitColor.y - neutralColor.y) * amount,
						neutralColor.z + (limitColor.z - neutralColor.z) * amount, 1.0f);
					color = ImGui::ColorConvertFloat4ToU32(contactColor);
				}
				constexpr float cellInset = 0.025f;
				const ImVec2 topLeft(origin.x + (column + cellInset) * cellWidth, origin.y + (row + cellInset) * cellHeight);
				const ImVec2 bottomRight(origin.x + (column + 1.0f - cellInset) * cellWidth, origin.y + (row + 1.0f - cellInset) * cellHeight);
				drawList->AddRectFilled(topLeft, bottomRight, color);
			}
		}

		//const float centerY = origin.y + (centerRow - firstVisibleRow) * cellHeight;
		//drawList->AddRect(ImVec2(origin.x, centerY), ImVec2(origin.x + gridWidth, centerY + cellHeight),
		//	IM_COL32(255, 255, 255, 200));

		//if (ImGui::IsItemHovered())
		//{
		//	const ImVec2 mouse = ImGui::GetMousePos();
		//	const int row = static_cast<int>((mouse.y - origin.y) / cellHeight);
		//	const int column = static_cast<int>((mouse.x - origin.x) / cellWidth);
		//	if (row >= 0 && row < visibleRows && column >= 0 && column < BRUSH_ROW_COUNT)
		//	{
		//		const TIRE_BRUSH& brush = m_Brush[column * BRUSHES_PER_ROW + sampleAtRow(firstVisibleRow + row)];
		//		ImGui::BeginTooltip();
		//		ImGui::Text("Tread offset: %+.1f mm", brush.Position.X * 1000.0f);
		//		if (brush.Hit)
		//			ImGui::Text("Lateral displacement: %+.2f mm", brush.dx * 1000.0f);
		//		else
		//			ImGui::TextUnformatted("No contact");
		//		ImGui::EndTooltip();
		//	}
		//}
	}
	ImGui::End();
}


bool TireRB::RayHitCheck(Vector3 facePosition, Vector3 faceNormal, Vector3 position, Vector3 direction, Vector3* hitPosition, Vector3* hitNormal)
{

	Vector3 vp0;
	float dnp{}, dnd{}, t{};

	vp0 = facePosition - position;
	dnp = Vector3::Dot(faceNormal, vp0);
	dnd = Vector3::Dot(faceNormal, direction);

	if (dnd >= 0.0f)
		return false;

	t = dnp / dnd;

	if (t < 0.0f || 1.0f < t)
		return false;


	Vector3 hp;

	hp = position + direction * t;




	*hitPosition = hp;
	*hitNormal = faceNormal;

	return true;

}



void TireRB::PreDraw()
{
	m_OldWorldMatrix = m_WorldMatrix;


	m_WorldMatrix = Matrix44::Identity();
	m_WorldMatrix *= Matrix44::Scale(-m_ScaleX, 1.0f, -m_ScaleX);
	m_WorldMatrix *= GetMatrix();




}


void TireRB::Draw(Camera* DrawCamera, int LodLevel)
{

	RenderManager* render = RenderManager::GetInstance();

	ShadowCamera** shadowCamera = GameManager::GetInstance()->GetScene()->GetCurrentShadowCamera();



	int level = LodLevel;
	for (; level < 5; level++)
	{
		if (m_Model[level]->IsLoaded())
		{
			break;
		}
	}

	if (level >= 5)
		return;



	float size = m_Model[level]->GetSize();
	Matrix44 scale = Matrix44::Scale(size, size, size);

	Matrix44 view = DrawCamera->GetViewMatrix();
	Matrix44 oldView = DrawCamera->GetOldViewMatrix();

	Matrix44 projection = DrawCamera->GetProjectionMatrix();
	Matrix44 oldProjection = DrawCamera->GetOldProjectionMatrix();


	Matrix44 shadowView0 = shadowCamera[0]->GetViewMatrix();
	Matrix44 shadowProjection0 = shadowCamera[0]->GetProjectionMatrix();

	Matrix44 shadowView1 = shadowCamera[1]->GetViewMatrix();
	Matrix44 shadowProjection1 = shadowCamera[1]->GetProjectionMatrix();

	Matrix44 shadowView2 = shadowCamera[2]->GetViewMatrix();
	Matrix44 shadowProjection2 = shadowCamera[2]->GetProjectionMatrix();




	// Use the exact transform drawn in the preceding frame.
	OBJECT_CONSTANT constant{};
	constant.WVP = Matrix44::Transpose(scale * m_WorldMatrix * view * projection);
	constant.OldWVP = Matrix44::Transpose(scale * m_OldWorldMatrix * oldView * oldProjection);
	constant.World = Matrix44::Transpose(scale * m_WorldMatrix);
	constant.ShadowWVP[0] = Matrix44::Transpose(scale * m_WorldMatrix * shadowView0 * shadowProjection0);
	constant.ShadowWVP[1] = Matrix44::Transpose(scale * m_WorldMatrix * shadowView1 * shadowProjection1);
	constant.ShadowWVP[2] = Matrix44::Transpose(scale * m_WorldMatrix * shadowView2 * shadowProjection2);
	ShadowCamera::SetShaderConstants(constant, shadowCamera);
	constant.Param = { 0.0f, 0.0f, 0.2f, 1.0f };
	render->SetConstant(2, &constant, sizeof(constant));


	for (int level = LodLevel; level < 5; level++)
	{
		if (m_Model[level]->IsLoaded())
		{
			m_Model[level]->Draw();
			break;
		}
	}

	//m_Model[LodLevel].Draw();

}

