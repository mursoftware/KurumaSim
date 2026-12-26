#include "Pch.h"
#include <cmath>
#include <cfloat>
#include "GameManager.h"
#include "RenderManager.h"
#include "ShadowCamera.h"
#include "Car.h"

namespace
{
	Vector3 UnitOr(const Vector3& value, const Vector3& fallback)
	{
		const float lengthSq = value.LengthSq();
		return lengthSq > 1e-8f ? value / sqrtf(lengthSq) : fallback;
	}

	float SmoothRange(float low, float high, float value)
	{
		const float t = min(max((value - low) / (high - low), 0.0f), 1.0f);
		return t * t * (3.0f - 2.0f * t);
	}

	float SnapToTexel(float value, float texelSize)
	{
		return floorf(value / texelSize + 0.5f) * texelSize;
	}

	float StableHalfHeight(float required, float previous)
	{
		// Quantize changes in scale and delay shrinking to avoid shadow shimmer.
		required = max(required * 1.06f, 1.0f);
		if (previous >= required && required >= previous * 0.85f)
			return previous;
		return powf(2.0f, ceilf(log2f(required) * 8.0f) / 8.0f);
	}
}

ShadowCamera::ShadowCamera() = default;

void ShadowCamera::PreDraw()
{
	Scene* scene = GameManager::GetInstance()->GetScene();
	Camera* viewer = scene->GetCurrentCamera();
	Car* car = scene->GetGameObject<Car>();
	if (!viewer || !car)
		return;

	const int size = max(RenderManager::GetInstance()->GetShadowDepthBufferSize(), 1);
	const Vector3 lightForward = UnitOr(-m_LightDirection, Vector3(0, -1, 0));
	const Vector3 referenceUp = fabsf(lightForward.Y) > 0.95f
		? Vector3(0, 0, 1) : Vector3(0, 1, 0);
	const Vector3 lightRight = UnitOr(Vector3::Cross(referenceUp, lightForward), Vector3(1, 0, 0));
	const Vector3 lightUp = Vector3::Cross(lightForward, lightRight);

	float centerX{}, centerY{}, nearZ{}, width{}, height{}, depth{};
	if (m_Index == 0)
	{
		// The player remains a separate caster so its shadow is sharp at any distance.
		const Vector3 position = car->GetPosition();
		centerX = Vector3::Dot(position, lightRight);
		centerY = Vector3::Dot(position, lightUp);
		nearZ = Vector3::Dot(position, lightForward) - 12.5f;
		width = height = 8.0f;
		depth = 25.0f;
	}
	else
	{
		// PreDraw runs after the viewer's PreDraw. Read only the projection scale,
		// which is unaffected by the temporal jitter in the projection matrix.
		const Matrix44 view = viewer->GetViewMatrix();
		const Matrix44 projection = viewer->GetProjectionMatrix();
		const Vector3 eye = viewer->GetDrawPosition();
		const Vector3 right(view.M[0][0], view.M[1][0], view.M[2][0]);
		const Vector3 up(view.M[0][1], view.M[1][1], view.M[2][1]);
		const Vector3 forward(view.M[0][2], view.M[1][2], view.M[2][2]);
		const float scaleX = max(fabsf(projection.M[0][0]), 0.0001f);
		const float scaleY = max(fabsf(projection.M[1][1]), 0.0001f);
		const Vector3 carOffset = car->GetPosition() - eye;
		const float carDepth = Vector3::Dot(carOffset, forward);
		const bool carInView = carDepth > 0.5f
			&& fabsf(Vector3::Dot(carOffset, right)) < carDepth / scaleX * 1.2f
			&& fabsf(Vector3::Dot(carOffset, up)) < carDepth / scaleY * 1.2f;
		const float zoom = viewer->GetViewMode() == 4 ? 1.0f
			: SmoothRange(55.0f, 85.0f, viewer->GetFocalLength());
		const float focusAmount = carInView ? zoom * SmoothRange(20.0f, 50.0f, carDepth)
			* (1.0f - SmoothRange(800.0f, 820.0f, carDepth)) : 0.0f;
		const float radius = min(max(carDepth * 0.12f, 12.0f), 35.0f);
		const float focusNear = 0.5f + (max(0.5f, carDepth - radius) - 0.5f) * focusAmount;
		const float focusFar = 40.0f + (min(800.0f, max(40.0f, carDepth + radius)) - 40.0f) * focusAmount;
		const float sliceNear = m_Index == 1 ? focusNear : 0.5f;
		const float sliceFar = m_Index == 1 ? focusFar : min(800.0f, max(200.0f, focusFar + 30.0f));
		if (m_Index == 1)
		{
			const float middle = (focusNear + focusFar) * 0.5f;
			const float radius = max((focusFar - focusNear) * 0.5f, 0.1f);
			// The shader uses this plane to blend at the ends of the focused slice.
			m_NearFade = SmoothRange(0.5f, 4.5f, focusNear);
			m_CascadePlane = Vector4(forward.X / radius, forward.Y / radius, forward.Z / radius,
				-(Vector3::Dot(eye, forward) + middle) / radius);
		}

		float minX = FLT_MAX, minY = FLT_MAX, minZ = FLT_MAX;
		float maxX = -FLT_MAX, maxY = -FLT_MAX, maxZ = -FLT_MAX;
		for (int z = 0; z < 2; ++z)
		{
			const float distance = z ? sliceFar : sliceNear;
			for (int y = -1; y <= 1; y += 2)
			{
				for (int x = -1; x <= 1; x += 2)
				{
					const Vector3 corner = eye + forward * distance
						+ right * (x * distance / scaleX) + up * (y * distance / scaleY);
					const float lx = Vector3::Dot(corner, lightRight);
					const float ly = Vector3::Dot(corner, lightUp);
					const float lz = Vector3::Dot(corner, lightForward);
					minX = min(minX, lx); maxX = max(maxX, lx);
					minY = min(minY, ly); maxY = max(maxY, ly);
					minZ = min(minZ, lz); maxZ = max(maxZ, lz);
				}
			}
		}

		centerX = (minX + maxX) * 0.5f;
		centerY = (minY + maxY) * 0.5f;
		// The depth textures are 2:1. Match the projection aspect to keep
		// world-space texels square.
		const float required = max((maxY - minY) * 0.5f, (maxX - minX) * 0.25f);
		m_HalfHeight = StableHalfHeight(required, m_HalfHeight);
		height = 2.0f * m_HalfHeight;
		width = 2.0f * height;
		// Include off-screen casters between the receivers and the light.
		const float casterMargin = m_Index == 1 ? 80.0f : 200.0f;
		nearZ = minZ - casterMargin;
		depth = ceilf((maxZ - nearZ + 10.0f) / 10.0f) * 10.0f;
	}

	const float texelX = width / (2.0f * size);
	const float texelY = height / size;
	centerX = SnapToTexel(centerX, texelX);
	centerY = SnapToTexel(centerY, texelY);
	m_Position = lightRight * centerX + lightUp * centerY + lightForward * nearZ;
	m_Target = m_Position + lightForward;
	m_Up = lightUp;
	m_OldViewMatrix = m_ViewMatrix;
	m_OldProjectionMatrix = m_ProjectionMatrix;
	m_DrawPosition = m_Position;
	m_ViewMatrix = Matrix44::LookAt(m_Position, m_Target, m_Up);
	m_ProjectionMatrix = Matrix44::OrthoCenter(width, height, depth);
	// Scale receiver bias with world-space texel size and light-space depth.
	m_NormalizedBias = max(0.003f, max(texelX, texelY) * 0.25f) / depth;
}

void ShadowCamera::SetShaderConstants(OBJECT_CONSTANT& constant, ShadowCamera* const* cameras)
{
	constant.ShadowCascadePlane = cameras[1]->m_CascadePlane;
	constant.ShadowDepthBias = Vector4(cameras[0]->m_NormalizedBias,
		cameras[1]->m_NormalizedBias, cameras[2]->m_NormalizedBias, cameras[1]->m_NearFade);
}

void ShadowCamera::Draw()
{
	CAMERA_CONSTANT constant{};
	constant.CameraPosition = { m_DrawPosition.X, m_DrawPosition.Y, m_DrawPosition.Z, 0.0f };
	RenderManager::GetInstance()->SetConstant(1, &constant, sizeof(constant));
}

void ShadowCamera::DrawDebug()
{
}
