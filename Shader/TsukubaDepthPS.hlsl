#include "Common.hlsl"
Texture2D<float4> albedoMap : register(t2);
SamplerState trackSampler : register(s4);

void main(PS_INPUT input)
{
    // Match the colour and reflection cutoff for both depth passes.
    float alpha = albedoMap.Sample(trackSampler, input.TexCoord.xy).a;
    clip(alpha - 0.5);
}
