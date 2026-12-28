#define GARAGE_CONTACT_SHADOW 1
#define GARAGE_FLOOR_LIGHT 1
#define GARAGE_FLOOR_LIGHT_STRENGTH 1.25f
#define PLANAR_REFLECTION_GAUSSIAN_BLUR 0
#define CAR_SHADER_LIBRARY 1
#define main GarageBase
#include "CarPS.hlsl"
#undef main

Texture2D<float4> planarReflection : register(t3);

float4 SamplePlanarReflection(float2 uv)
{
#if PLANAR_REFLECTION_GAUSSIAN_BLUR
	uint width, height;
	planarReflection.GetDimensions(width, height);
	float2 texel = 1.0f / float2(width, height);

	// A binomial Gaussian approximation filters color and coverage together.
	static const float weights[9] = { 1.0f, 8.0f, 28.0f, 56.0f, 70.0f, 56.0f, 28.0f, 8.0f, 1.0f };
	float4 reflection = 0.0f;
	[unroll] for (int y = -4; y <= 4; ++y)
	{
		[unroll] for (int x = -4; x <= 4; ++x)
		{
			float weight = weights[x + 4] * weights[y + 4] / 65536.0f;
			reflection += planarReflection.SampleLevel(sampler1, uv + float2(x, y) * texel, 0) * weight;
		}
	}
	return reflection;
#else
	return planarReflection.SampleLevel(sampler1, uv, 0);
#endif
}

[earlydepthstencil]
PS_OUTPUT main(PS_INPUT input)
{
    PS_OUTPUT output = GarageBase(input);
    float3 normal = normalize(input.Normal.xyz);
    if (Param.x > 0.5f && normal.y > 0.9f && abs(input.WorldPosition.y) < 0.02f)
    {
        // The reflected view projects the floor to the same screen coordinates.
        float2 uv = input.Position.xy / SSBufferSize;
        float4 reflection = SamplePlanarReflection(uv);

        float3 eye = normalize(CameraPosition.xyz - input.WorldPosition.xyz);
        float facing = saturate(dot(normal, eye));
        // Schlick-shaped Fresnel with a capped grazing reflectance.
        float reflectance = lerp(0.0f, 0.2f, pow(1.0f - facing, 5.0f));
        output.Color.rgb = output.Color.rgb * (1.0f - reflectance * reflection.a)
            + reflection.rgb * float3(0.94f, 0.97f, 1.0f) * reflectance;
    }
    return output;
}
