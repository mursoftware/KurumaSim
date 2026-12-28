#include "Common.hlsl"

Texture2D<float3> sourceTexture : register(t0);
SamplerState linearClamp : register(s1);

float4 main(PS_INPUT input) : SV_TARGET0
{
	uint width, height;
	sourceTexture.GetDimensions(width, height);
	float2 pixel = 1.0f / float2(width, height);
	float2 uv = input.TexCoord.xy;

	if (Param.z > 0.5f)
	{
		// A tent filter smooths each upsampled level.
		float3 color = 0.0f;
		[unroll] for (int y = -1; y <= 1; ++y)
		{
			[unroll] for (int x = -1; x <= 1; ++x)
			{
				float weight = (x == 0 ? 2.0f : 1.0f) * (y == 0 ? 2.0f : 1.0f);
				color += sourceTexture.SampleLevel(linearClamp, uv + float2(x, y) * pixel, 0) * weight;
			}
		}
		return float4(color / 16.0f, 0.65f);
	}

	// Filter the full HDR image as the pyramid is reduced.
	float3 color = sourceTexture.SampleLevel(linearClamp, uv, 0) * 0.125f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2(-2, -2) * pixel, 0) * 0.03125f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2( 2, -2) * pixel, 0) * 0.03125f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2(-2,  2) * pixel, 0) * 0.03125f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2( 2,  2) * pixel, 0) * 0.03125f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2(-2,  0) * pixel, 0) * 0.0625f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2( 2,  0) * pixel, 0) * 0.0625f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2( 0, -2) * pixel, 0) * 0.0625f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2( 0,  2) * pixel, 0) * 0.0625f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2(-1, -1) * pixel, 0) * 0.125f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2( 1, -1) * pixel, 0) * 0.125f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2(-1,  1) * pixel, 0) * 0.125f;
	color += sourceTexture.SampleLevel(linearClamp, uv + float2( 1,  1) * pixel, 0) * 0.125f;
	return float4(color, 1.0f);
}
