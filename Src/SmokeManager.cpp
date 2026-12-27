#include "Pch.h"
#include "GameManager.h"
#include "RenderManager.h"
#include "DrawCallTimer.h"
#include "SmokeManager.h"
#include "Camera.h"
#include "ShadowCamera.h"

namespace
{
	struct SmokeInstance
	{
		Vector4 PositionSize;
		Vector4 RotationAlpha;
	};

	static_assert(sizeof(SmokeInstance) == 32, "Smoke instance input layout");
}






SmokeManager::SmokeManager()
{

	RenderManager* render = RenderManager::GetInstance();



	{
		HRESULT hr{};
		D3D12_HEAP_PROPERTIES heapProperties{};
		D3D12_RESOURCE_DESC   resourceDesc{};

		heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
		heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
		heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
		heapProperties.CreationNodeMask = 0;
		heapProperties.VisibleNodeMask = 0;

		resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		resourceDesc.Height = 1;
		resourceDesc.DepthOrArraySize = 1;
		resourceDesc.MipLevels = 1;
		resourceDesc.Format = DXGI_FORMAT_UNKNOWN;
		resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		resourceDesc.SampleDesc.Count = 1;
		resourceDesc.SampleDesc.Quality = 0;


		resourceDesc.Width = sizeof(VERTEX_3D) * 4;
		hr = render->GetDevice()->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE,
			&resourceDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
			IID_PPV_ARGS(&m_VertexBuffer));
		assert(SUCCEEDED(hr));



		VERTEX_3D* buffer{};
		hr = m_VertexBuffer->Map(0, nullptr, (void**)&buffer);
		assert(SUCCEEDED(hr));

		buffer[0].Position = Vector3{ -1.0f,  1.0f,  0.0f };
		buffer[1].Position = Vector3{ 1.0f,  1.0f,  0.0f };
		buffer[2].Position = Vector3{ -1.0f,  -1.0f, 0.0f };
		buffer[3].Position = Vector3{ 1.0f,  -1.0f, 0.0f };
		buffer[0].Normal = Vector3{ -1.0f, 1.0f, -0.1f };
		buffer[1].Normal = Vector3{ 1.0f, 1.0f, -0.1f };
		buffer[2].Normal = Vector3{ -1.0f, -1.0f, -0.1f };
		buffer[3].Normal = Vector3{ 1.0f, -1.0f, -0.1f };
		buffer[0].TexCoord = Vector2{ 0.0f, 1.0f };
		buffer[1].TexCoord = Vector2{ 1.0f, 1.0f };
		buffer[2].TexCoord = Vector2{ 0.0f, 0.0f };
		buffer[3].TexCoord = Vector2{ 1.0f, 0.0f };
		//buffer[0].Color = Vector4{ 1.0f, 1.0f, 0.1f, 0.1f };
		//buffer[1].Color = Vector4{ 1.0f, 1.0f, 0.1f, 0.1f };
		//buffer[2].Color = Vector4{ 1.0f, 1.0f, 0.1f, 0.1f };
		//buffer[3].Color = Vector4{ 1.0f, 1.0f, 0.1f, 0.1f };

		m_VertexBuffer->Unmap(0, nullptr);
	}



	// Each back buffer has its own upload range until its GPU work completes.
	m_InstanceBuffer = render->CreateUploadBuffer(MaxSmokeCount * sizeof(SmokeInstance) * RenderManager::BackBufferCount);
	if (m_InstanceBuffer)
	{
		D3D12_RANGE readRange{ 0, 0 };
		HRESULT hr = m_InstanceBuffer->Map(0, &readRange, reinterpret_cast<void**>(&m_InstanceBufferData));
		assert(SUCCEEDED(hr));
	}

	m_Texture = render->LoadTexture("asset/smoke.dds");



}

SmokeManager::~SmokeManager()
{
	if (m_InstanceBufferData)
		m_InstanceBuffer->Unmap(0, nullptr);
}




void SmokeManager::Create(Vector3 Position, float Alpha)
{
	// Skip particles whose opacity is below the visible range.
	if (Alpha < 0.001f || m_SmokeList.size() >= MaxSmokeCount)
		return;

	m_SmokeList.emplace_back();
	Smoke& smoke = m_SmokeList.back();

	smoke.Position = Position;
	smoke.Alpha = Alpha;
	smoke.Age = 0.0f;
	smoke.Size = 0.5f;

	smoke.Velocity.X = ((float)rand() / RAND_MAX * 2.0f - 1.0f) * 1.0f;
	smoke.Velocity.Y = ((float)rand() / RAND_MAX) * 1.0f;
	smoke.Velocity.Z = ((float)rand() / RAND_MAX * 2.0f - 1.0f) * 1.0f;

	smoke.Rotation = (float)rand() / RAND_MAX * 2.0f * PI;
	smoke.RotationSpeed = ((float)rand() / RAND_MAX * 2.0f - 1.0f) * 3.0f;

	smoke.Destroy = false;
}



void SmokeManager::Update(float dt)
{
	constexpr float lifetime = 6.0f;
	const float decay = powf(0.5f, dt);


	for (auto& smoke : m_SmokeList)
	{
		smoke.Position += smoke.Velocity * dt;
		smoke.Size += 0.5f * dt;
		smoke.Alpha *= decay;
		smoke.Age += dt;
		smoke.Rotation += smoke.RotationSpeed * dt;

		if (smoke.Age >= lifetime)
		{
			smoke.Destroy = true;
		}
	}


	m_SmokeList.remove_if([](Smoke& somke) { return somke.Destroy; });

}



void SmokeManager::PreDraw()
{

	m_PreDrawSmokeList = m_SmokeList;


}


void SmokeManager::Draw(Camera* DrawCamera)
{
	if (m_PreDrawSmokeList.empty() || !m_InstanceBufferData)
		return;

	RenderManager* render = RenderManager::GetInstance();
	ShadowCamera** shadowCamera = GameManager::GetInstance()->GetScene()->GetCurrentShadowCamera();

	Matrix44 view = DrawCamera->GetViewMatrix();
	Matrix44 projection = DrawCamera->GetProjectionMatrix();

	for (auto& smoke : m_PreDrawSmokeList)
	{
		smoke.ViewPosition = Vector3::TransformCoord(view, smoke.Position);
	}

	// Preserve back-to-front order for alpha blending.
	m_PreDrawSmokeList.sort([](const Smoke& left, const Smoke& right)
	{
		return left.ViewPosition.Z > right.ViewPosition.Z;
	});

	const UINT64 frameOffset = static_cast<UINT64>(render->GetBackBufferIndex()) * MaxSmokeCount * sizeof(SmokeInstance);
	UINT instanceCount = 0;
	for (const auto& smoke : m_PreDrawSmokeList)
	{
		if (instanceCount >= MaxSmokeCount)
			break;

		SmokeInstance instance{};
		instance.PositionSize = { smoke.Position.X, smoke.Position.Y, smoke.Position.Z, smoke.Size };
		instance.RotationAlpha = { cosf(smoke.Rotation), sinf(smoke.Rotation), smoke.Alpha, 0.0f };
		memcpy(m_InstanceBufferData + frameOffset + instanceCount * sizeof(SmokeInstance), &instance, sizeof(instance));
		++instanceCount;
	}

	Matrix44 invView = Matrix44::Inverse(view);
	invView.M[3][0] = 0.0f;
	invView.M[3][1] = 0.0f;
	invView.M[3][2] = 0.0f;

	// The billboard rotation and scale vary per instance. Camera transforms are shared.
	OBJECT_CONSTANT constant{};
	constant.World = Matrix44::Transpose(invView);
	constant.WVP = Matrix44::Transpose(view * projection);
	constant.OldWVP = Matrix44::Transpose(DrawCamera->GetOldViewMatrix() * DrawCamera->GetOldProjectionMatrix());
	for (UINT i = 0; i < 3; ++i)
	{
		constant.ShadowWVP[i] = Matrix44::Transpose(shadowCamera[i]->GetViewMatrix() * shadowCamera[i]->GetProjectionMatrix());
	}
	ShadowCamera::SetShaderConstants(constant, shadowCamera);

	MATERIAL material{};
	material.BaseColor = { 0.5f, 0.5f, 0.5f, 1.0f };
	material.EmissionColor = { 0.0f, 0.0f, 0.0f, 0.0f };
	material.BaseRoughness = 1.0f;

	render->SetPipelineState("Smoke");
	render->SetConstant(2, &constant, sizeof(constant));
	render->SetConstant(3, &material, sizeof(material));
	render->SetGraphicsRootDescriptorTable(RenderManager::CBV_REGISTER_MAX + 2, m_Texture->ShaderResourceView.Index);

	D3D12_VERTEX_BUFFER_VIEW vertexViews[2]{};
	vertexViews[0].BufferLocation = m_VertexBuffer->GetGPUVirtualAddress();
	vertexViews[0].StrideInBytes = sizeof(VERTEX_3D);
	vertexViews[0].SizeInBytes = sizeof(VERTEX_3D) * 4;
	vertexViews[1].BufferLocation = m_InstanceBuffer->GetGPUVirtualAddress() + frameOffset;
	vertexViews[1].StrideInBytes = sizeof(SmokeInstance);
	vertexViews[1].SizeInBytes = sizeof(SmokeInstance) * instanceCount;
	render->GetGraphicsCommandList()->IASetVertexBuffers(0, _countof(vertexViews), vertexViews);
	render->GetGraphicsCommandList()->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	DrawCallTimer::DrawInstanced(render->GetGraphicsCommandList(), 4, instanceCount, 0, 0);
}
