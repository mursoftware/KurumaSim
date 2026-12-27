#include "Common.hlsl"

struct SmokeInput
{
	int4 Position : POSITION;
	int2 Normal : NORMAL;
	int2 TexCoord : TEXCOORD;
	float4 PositionSize : INSTANCE_DATA0;
	float4 RotationAlpha : INSTANCE_DATA1;
};

float3 RotateSmoke(float3 value, float2 rotation)
{
	return float3(value.x * rotation.x + value.y * rotation.y,
		-value.x * rotation.y + value.y * rotation.x, value.z);
}

PS_INPUT main(SmokeInput input)
{
	PS_INPUT output;
	float4 position = DecodePosition(input.Position.xyz);
	float3 localPosition = RotateSmoke(position.xyz, input.RotationAlpha.xy) * input.PositionSize.w;
	float3 worldPosition = mul(float4(localPosition, 0.0f), World).xyz + input.PositionSize.xyz;
	float4 world = float4(worldPosition, 1.0f);

	output.Position = mul(world, WVP);
	output.OldPosition = mul(world, OldWVP);
	output.WorldPosition = float4(worldPosition, output.Position.z);

	float3 normal = RotateSmoke(DecodeNormal(input.Normal).xyz, input.RotationAlpha.xy) * input.PositionSize.w;
	output.Normal = mul(float4(normal, 0.0f), World);
	output.TexCoord = float4(DecodeTexCoord(input.TexCoord), 0.0f, 0.0f);
	output.Color = float4(1.0f, 1.0f, 1.0f, input.RotationAlpha.z);
	for (int i = 0; i < 3; ++i)
		output.ShadowPosition[i] = mul(world, ShadowWVP[i]);

	return output;
}
