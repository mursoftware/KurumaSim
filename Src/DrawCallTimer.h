#pragma once

#include <d3d12.h>
#include <chrono>

namespace DrawCallTimer
{
	using Clock = std::chrono::steady_clock;

	// All graphics draws and the frame boundary run on the draw thread.
	inline Clock::duration& FrameTotal()
	{
		static Clock::duration total{};
		return total;
	}

	inline void DrawInstanced(ID3D12GraphicsCommandList* list, UINT vertices, UINT instances,
		UINT firstVertex, UINT firstInstance)
	{
		const auto start = Clock::now();
		list->DrawInstanced(vertices, instances, firstVertex, firstInstance);
		FrameTotal() += Clock::now() - start;
	}

	inline void DrawIndexedInstanced(ID3D12GraphicsCommandList* list, UINT indices, UINT instances,
		UINT firstIndex, INT baseVertex, UINT firstInstance)
	{
		const auto start = Clock::now();
		list->DrawIndexedInstanced(indices, instances, firstIndex, baseVertex, firstInstance);
		FrameTotal() += Clock::now() - start;
	}

	inline float FinishFrame()
	{
		const float ms = std::chrono::duration<float, std::milli>(FrameTotal()).count();
		FrameTotal() = Clock::duration::zero();
		return ms;
	}
}
