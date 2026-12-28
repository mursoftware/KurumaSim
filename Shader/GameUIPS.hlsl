Texture2D<float> fontTexture : register(t0);
SamplerState fontSampler : register(s1);

float4 main(float4 position : SV_POSITION, float2 uv : TEXCOORD0, float4 color : COLOR0) : SV_TARGET0
{
	return float4(color.rgb, color.a * fontTexture.Sample(fontSampler, uv));
}
