

#include "Pch.h"

#include "GameManager.h"
#include "RenderManager.h"
#include "Model.h"
#include "GameScene.h"
#include "Field.h"

#include "BodyRB.h"
#include "Slipstream.h"
#include "Camera.h"
#include "ShadowCamera.h"

#include "Setting.h"


void BodyRB::Load(const char * FileName, const char * PartName)
{

	std::string path = FileName;
	path = path.substr(0, path.rfind('\\') + 1);


	{
		m_Offset = GetPrivateProfileVector3(PartName, "OFFSET", FileName);
		m_Size = GetPrivateProfileVector3(PartName, "SIZE", FileName);

		//float bodyMass = GetPrivateProfileFloat(PartName, "MASS", FileName);
		//CalcInertiaBox(bodyMass, m_Size);

		//m_Inertia *= GetPrivateProfileVector3(PartName, "INERTIA_RATIO", FileName);

		m_Mass = GetPrivateProfileFloat(PartName, "MASS", FileName);

		m_Inertia = GetPrivateProfileVector3(PartName, "INERTIA", FileName);



		m_CD = GetPrivateProfileFloat(PartName, "CD", FileName);

		m_ShadowSize = GetPrivateProfileFloat(PartName, "SHADOW_SIZE", FileName);


		m_DownForceRatioF = GetPrivateProfileFloat(PartName, "DOWN_FORCE_RATIO_FRONT", FileName);
		m_DownForceRatioR = GetPrivateProfileFloat(PartName, "DOWN_FORCE_RATIO_REAR", FileName);


		m_AirDensity = 1.205f;


		m_Visible = true;
	}

	

	{
		std::string fileName;
		fileName = path;
		fileName += GetPrivateProfileStdString(PartName, "MODEL", FileName);
		m_Model[4] = Model::LoadShared((fileName + "_4.obj").c_str(), THREAD_PRIORITY_ABOVE_NORMAL, true);
		m_Model[3] = Model::LoadShared((fileName + "_3.obj").c_str(), THREAD_PRIORITY_NORMAL, true);
		m_Model[2] = Model::LoadShared((fileName + "_2.obj").c_str(), THREAD_PRIORITY_NORMAL, true);
		m_Model[1] = Model::LoadShared((fileName + "_1.obj").c_str(), THREAD_PRIORITY_NORMAL, true);
		m_Model[0] = Model::LoadShared((fileName + "_0.obj").c_str(), THREAD_PRIORITY_NORMAL, true);
	}
	
	



	{
		RenderManager* render = RenderManager::GetInstance();



		std::string fileName;
		fileName = path;
		fileName += GetPrivateProfileStdString(PartName, "SHADOW", FileName);
		m_ShadowTexture = render->LoadTexture(fileName.c_str());
	}



	m_Material.ClearCoat = 1.0f;
	m_Material.ClearColor = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
	m_Material.ClearRoughness = 0.0f;
	m_Material.ClearSpecular = 0.07f;

	m_Material.BaseColor = Vector4(0.35f, 0.0f, 0.02f, 1.0f);
	m_Material.BaseRoughness = 0.9f;
	m_Material.BaseMetallic = 0.0f;
	m_Material.BaseSpecular = 0.0f;


	m_HitPositions[0].Position = Vector3(-m_Size.X * 0.5f, -m_Size.Y * 0.2f, m_Size.Z * 0.4f);
	m_HitPositions[1].Position = Vector3(m_Size.X * 0.5f, -m_Size.Y * 0.2f, m_Size.Z * 0.4f);
	m_HitPositions[2].Position = Vector3(-m_Size.X * 0.5f, -m_Size.Y * 0.2f, -m_Size.Z * 0.4f);
	m_HitPositions[3].Position = Vector3(m_Size.X * 0.5f, -m_Size.Y * 0.2f, -m_Size.Z * 0.4f);

	m_HitPositions[4].Position = Vector3(-m_Size.X * 0.5f, m_Size.Y * 0.1f, m_Size.Z * 0.5f);
	m_HitPositions[5].Position = Vector3(m_Size.X * 0.5f, m_Size.Y * 0.1f, m_Size.Z * 0.5f);
	m_HitPositions[6].Position = Vector3(-m_Size.X * 0.5f, m_Size.Y * 0.2f, -m_Size.Z * 0.5f);
	m_HitPositions[7].Position = Vector3(m_Size.X * 0.5f, m_Size.Y * 0.2f, -m_Size.Z * 0.5f);

	m_HitPositions[8].Position = Vector3(-m_Size.X * 0.3f, m_Size.Y * 0.7f, m_Size.Z * 0.0f);
	m_HitPositions[9].Position = Vector3(m_Size.X * 0.3f, m_Size.Y * 0.7f, m_Size.Z * 0.0f);
	m_HitPositions[10].Position = Vector3(-m_Size.X * 0.3f, m_Size.Y * 0.7f, -m_Size.Z * 0.25f);
	m_HitPositions[11].Position = Vector3(m_Size.X * 0.3f, m_Size.Y * 0.7f, -m_Size.Z * 0.25f);



	//m_PointModel.Load("Asset\\sphere.obj", THREAD_PRIORITY_ABOVE_NORMAL, false, true);

}





void BodyRB::Update(float dt)
{
	m_ContactCount = 0;
	GameScene* scene = (GameScene*)GameManager::GetInstance()->GetScene();
	Field* field = scene->GetGameObject<Field>();





	Vector3 v = GetVelocity();
	const float vl = v.Length();
	const float pressureRatio = Slipstream::DynamicPressureRatio(m_Slipstream);
	if (vl > 0.0f)
		v /= vl;


	//air resistance
	{
		Vector3 airForce = v * vl * vl * 0.5f * m_AirDensity * m_CD * m_Size.X * m_Size.Y * pressureRatio;
		AddForceWorld(-airForce, dt);
		m_AirFoeceLen = airForce.Length();
	}


	//downforce
	{
		Matrix44 bodyMatrix = GetMatrix();

		Vector3 pointF = Vector3::TransformCoord(bodyMatrix, Vector3(0.0f, 0.0f, 1.0f));
		Vector3 pointR = Vector3::TransformCoord(bodyMatrix, Vector3(0.0f, 0.0f, -1.0f));

		Vector3 downForce = GetMatrix().Up() * vl * vl * 0.5f * m_AirDensity * pressureRatio;

		Vector3 downForceF = downForce * -m_DownForceRatioF;
		AddForceWorld(pointF, downForceF, dt);
		m_DownForceLenF = downForceF.Length();

		Vector3 downForceR = downForce * -m_DownForceRatioR;
		AddForceWorld(pointR, downForceR, dt);
		m_DownForceLenR = downForceR.Length();
	}








/*


	//if(false)
	{
		Matrix44 bodyMatrix = GetMatrix();
		Vector3 bodyPos = GetPosition();

		//Vector3 pointArray[8];
		//pointArray[0] = Vector3(-m_Size.X / 2.0f, -m_Size.Y / 6.0f, m_Size.Z / 2.0f);
		//pointArray[1] = Vector3(m_Size.X / 2.0f, -m_Size.Y / 6.0f, m_Size.Z / 2.0f);
		//pointArray[2] = Vector3(-m_Size.X / 2.0f, -m_Size.Y / 6.0f, -m_Size.Z / 2.0f);
		//pointArray[3] = Vector3(m_Size.X / 2.0f, -m_Size.Y / 6.0f, -m_Size.Z / 2.0f);

		//pointArray[4] = Vector3(-m_Size.X / 2.0f, m_Size.Y / 2.0f, m_Size.Z / 2.0f);
		//pointArray[5] = Vector3(m_Size.X / 2.0f, m_Size.Y / 2.0f, m_Size.Z / 2.0f);
		//pointArray[6] = Vector3(-m_Size.X / 2.0f, m_Size.Y / 2.0f, -m_Size.Z / 2.0f);
		//pointArray[7] = Vector3(m_Size.X / 2.0f, m_Size.Y / 2.0f, -m_Size.Z / 2.0f);

		Vector3 pointArray[4];
		pointArray[0] = Vector3(-m_Size.X / 2.0f, 0.0f, m_Size.Z / 2.0f);
		pointArray[1] = Vector3(m_Size.X / 2.0f, 0.0f, m_Size.Z / 2.0f);
		pointArray[2] = Vector3(-m_Size.X / 2.0f, 0.0f, -m_Size.Z / 2.0f);
		pointArray[3] = Vector3(m_Size.X / 2.0f, 0.0f, -m_Size.Z / 2.0f);

		for (Vector3& point : pointArray)
		{
			point = Vector3::TransformCoord(bodyMatrix, point);
		}


		bool hit{};
		Vector3 hitPosition;
		Vector3 hitNormal;
		Vector3 hitDirection;
		float hitLength{};
		Vector3 direction;
		Vector3 offset;
		Vector3 offsetPosition = bodyPos;
		Vector3 force;
		Vector3 rotateAxis;


		for (Vector3& point : pointArray)
		{
			direction = point - bodyPos;
			hit = field->RayHitCheck(bodyPos, direction, &hitPosition, &hitNormal);

			if (hit)
			{
				hitDirection = point - hitPosition;
				hitLength = Vector3::Dot(hitDirection, hitNormal);
				offset = hitNormal * -hitLength;

				offsetPosition += offset;


				rotateAxis = Vector3::Cross(direction, offset) / direction.Length() / 5.0f;

				RotateAxisWorld(rotateAxis);
			}

		}

		SetPosition(offsetPosition);

	}


*/

	//if(false)
	{
		Matrix44 bodyMatrix = GetMatrix();
		Vector3 bodyPos = GetPosition();



		bool hit{};
		Vector3 hitPosition;
		Vector3 hitNormal;
		Vector3 hitDirection;
		float hitLength{};
		Vector3 direction;
		Vector3 offset;
		Vector3 offsetPosition = bodyPos;
		Vector3 force;
		Vector3 rotateAxis;


		for (HITPOSITION& hitPos : m_HitPositions)
		{
			Vector3 worldPos = Vector3::TransformCoord(bodyMatrix, hitPos.Position);

			direction = worldPos - bodyPos;
			hit = field->RayHitCheck(bodyPos, direction, &hitPosition, &hitNormal);

			if (hit)
			{
				Vector3 hitVelocity = (worldPos - hitPos.OldPosition) / dt;

				if (Vector3::Dot(hitVelocity, hitNormal) < 0.0f)
				{
					++m_ContactCount;
					hitDirection = hitPosition - worldPos;
					hitLength = Vector3::Dot(hitDirection, hitNormal);
					offset = hitNormal * hitLength;

					AddForceWorld(worldPos, offset * 1000000.0f, dt);


					float hitVelocityLen = hitVelocity.Length();
					hitVelocity.Normalize();

					hitVelocityLen *= 10000.0f;

					if (hitVelocityLen > 100000.0f)
						hitVelocityLen = 100000.0f;

					AddForceWorld(worldPos, hitVelocity * -hitVelocityLen, dt);
				}

				hitPos.OldPosition = worldPos;
			}

		}

	}

	StorePositionRotation();
	UpdatePositionRotation(dt);

}



void BodyRB::DrawDebug()
{

	if (ImGui::CollapsingHeader("BodyMaterial"))
	{
		ImGui::SliderFloat("ClearCoat", &m_Material.ClearCoat, 0.0f, 1.0f, "%.3f");
		ImGui::SliderFloat("ClearRoughness", &m_Material.ClearRoughness, 0.0f, 1.0f, "%.3f");
		ImGui::SliderFloat("ClearSpecular", &m_Material.ClearSpecular, 0.0f, 1.0f, "%.3f");

		ImGui::SliderFloat("BaseMetallic", &m_Material.BaseMetallic, 0.0f, 1.0f, "%.3f");
		//ImGui::ColorPicker3("MetalColor", &m_Material.ClearColor.X);
		ImGui::ColorPicker3("BaseColor", &m_Material.BaseColor.X);
		ImGui::SliderFloat("BaseRoughness", &m_Material.BaseRoughness, 0.0f, 1.0f, "%.3f");
		ImGui::SliderFloat("BaseSpecular", &m_Material.BaseSpecular, 0.0f, 1.0f, "%.3f");
		ImGui::SliderFloat("BaseAnisotropic", &m_Material.Anisotropic, 0.0f, 1.0f, "%.3f");
	}

	if (ImGui::CollapsingHeader("Body"))
	{
		char buf[32];

		ImGui::Checkbox("Visible", &m_Visible);



		Vector3 v = GetVelocity();
		float vl = v.Length();
		sprintf(buf, "Velocity %.1f m/s", vl);
		ImGui::ProgressBar(vl / 100.0f, ImVec2(0, 16), buf);

		ImGui::SliderFloat("CD", &m_CD, 0.0f, 1.0f, "%.3f");
		ImGui::SliderFloat("AirDensity", &m_AirDensity, 0.0f, 10.0f, "%.3f kg/m3");
		ImGui::Text("Slipstream %.0f%%", m_Slipstream * 100.0f);

		sprintf(buf, "AirResistance %.0f N", m_AirFoeceLen);
		ImGui::ProgressBar(m_AirFoeceLen / 10000.0f, ImVec2(0, 16), buf);


		ImGui::SliderFloat("DownForceRatioF", &m_DownForceRatioF, 0.0f, 10.0f, "%.3f");
		sprintf(buf, "DownForceF %.0f N", m_DownForceLenF);
		ImGui::ProgressBar(m_DownForceLenF / 10000.0f, ImVec2(0, 16), buf);

		ImGui::SliderFloat("DownForceRatioR", &m_DownForceRatioR, 0.0f, 10.0f, "%.3f");
		sprintf(buf, "DownForceR %.0f N", m_DownForceLenR);
		ImGui::ProgressBar(m_DownForceLenR / 10000.0f, ImVec2(0, 16), buf);


		ImGui::SliderFloat3("BodyOffset", (float*)&m_Offset, -0.5f, 0.5f, "%.3f m");




		Vector3 hitPosition;
		Vector3 hitNormal;
		Vector3 dir;
		
		GameScene* scene = (GameScene*)GameManager::GetInstance()->GetScene();
		Field* field = scene->GetGameObject<Field>();
		field->RayHitCheck(GetPosition(), -GetMatrix().Up(), &hitPosition, &hitNormal);
		

		dir = GetPosition() - hitPosition;

		sprintf(buf, "GCenterHeight %.3f m", dir.Length());
		ImGui::LabelText("", buf);
	}

}




void BodyRB::PreDraw()
{
	m_OldWorldMatrix = m_WorldMatrix;

	m_WorldMatrix = Matrix44::Identity();
	m_WorldMatrix *= Matrix44::TranslateXYZ(m_Offset.X, m_Offset.Y, m_Offset.Z);
	m_WorldMatrix *= GetMatrix();

}



void BodyRB::Draw(Camera* DrawCamera, int LodLevel, const Matrix44* rearViewProjection, Vector3 driver)
{
	if (!m_Visible)
		return;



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


	RenderManager* render = RenderManager::GetInstance();

	ShadowCamera** shadowCamera = GameManager::GetInstance()->GetScene()->GetCurrentShadowCamera();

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


	OBJECT_CONSTANT constant{};
	constant.WVP = Matrix44::Transpose(scale * m_WorldMatrix * view * projection);
	constant.OldWVP = Matrix44::Transpose(scale * m_OldWorldMatrix * oldView * oldProjection);
	constant.World = Matrix44::Transpose(scale * m_WorldMatrix);
	constant.ShadowWVP[0] = Matrix44::Transpose(scale * m_WorldMatrix * shadowView0 * shadowProjection0);
	constant.ShadowWVP[1] = Matrix44::Transpose(scale * m_WorldMatrix * shadowView1 * shadowProjection1);
	constant.ShadowWVP[2] = Matrix44::Transpose(scale * m_WorldMatrix * shadowView2 * shadowProjection2);
	ShadowCamera::SetShaderConstants(constant, shadowCamera);
	constant.Param = { 0.0f, 0.0f, 0.1f, 1.0f };
	render->SetConstant(2, &constant, sizeof(constant));




	MATERIAL material{};

	material.BaseColor = Vector4(0.0f, 0.0f, 0.0f, 0.2f);
	material.BaseSpecular = 0.08f;
	m_OverridMaterial["Object_Glass_|_Colored"] = material;

	material.BaseColor = Vector4(0.0f, 0.0f, 0.0f, 0.3f);
	m_OverridMaterial["camd"] = material;

	
	material.BaseSpecular = 0.05f;
	material.BaseMetallic= 0.0f;
	material.BaseRoughness = 0.0f;

	material.BaseColor = Vector4(0.0f, 0.0f, 0.0f, 1.0f);
	material.EmissionColor = Vector4(10.0f, 10.0f, 10.0f, 1.0f);
	m_OverridMaterial["camc"] = material;

	material.BaseColor = Vector4(0.5f, 0.0f, 0.0f, 1.0f);
	material.EmissionColor = Vector4(10.0f, 0.1f, 0.1f, 1.0f);
	m_OverridMaterial["tail"] = material;
	m_OverridMaterial["stop_side"] = material;
	m_OverridMaterial["Material_#256"] = m_Material;

	if (m_BrakeLamp)
	{
		material.BaseColor = Vector4(0.5f, 0.0f, 0.0f, 1.0f);
		material.EmissionColor = Vector4(50.0f, 1.0f, 1.0f, 1.0f);
		m_OverridMaterial["stop_side"] = material;
	}
	else
	{
		material.BaseColor = Vector4(0.5f, 0.0f, 0.0f, 1.0f);
		material.EmissionColor = Vector4(0.0f, 0.0f, 0.0f, 1.0f);
	}

	m_OverridMaterial["stop_top"] = material;



	m_Model[level]->Draw(false, &m_OverridMaterial);

	if (rearViewProjection)
	{
		// Reuse the body's exact mirror faces and depth from the main draw.
		const Vector3 localEye = driver - m_Offset;
		constant.InvVP = Matrix44::Transpose(*rearViewProjection);
		constant.Param = { size, localEye.X, localEye.Y, localEye.Z };
		render->SetConstant(2, &constant, sizeof(constant));
		render->BindMirrorSurfaces();
		m_Model[level]->DrawMirrorSurfaces();
		render->EndMirrorSurfaces();
	}
	//m_Model[level]->DrawNonIndex(false, &overridMaterial);

	//m_Model[LodLevel].Draw(false, &overridMaterial);


/*
	for (HITPOSITION& hitPos : m_HitPositions)
	{
		Matrix44 worldMatrix, transMatrix, rotMatrix;

		worldMatrix = Matrix44::Identity();
		worldMatrix *= Matrix44::Scale(0.02f, 0.02f, 0.02f);
		worldMatrix *= Matrix44::TranslateXYZ(hitPos.Position.X, hitPos.Position.Y, hitPos.Position.Z);
		worldMatrix *= GetMatrix();

		OBJECT_CONSTANT constant{};
		constant.WVP = Matrix44::Transpose(worldMatrix * view * projection);
		constant.OldWVP = Matrix44::Transpose(worldMatrix * view * projection);
		constant.World = Matrix44::Transpose(worldMatrix);
		constant.ShadowWVP[0] = Matrix44::Transpose(scale * worldMatrix * shadowView0 * shadowProjection0);
		constant.ShadowWVP[1] = Matrix44::Transpose(scale * worldMatrix * shadowView1 * shadowProjection1);
		constant.ShadowWVP[2] = Matrix44::Transpose(scale * worldMatrix * shadowView2 * shadowProjection2);
		ShadowCamera::SetShaderConstants(constant, shadowCamera);
		constant.Param = { 0.0f, 0.0f, 0.1f, 1.0f };
		render->SetConstant(2, &constant, sizeof(constant));

		m_PointModel.Draw();
	}
*/
}

