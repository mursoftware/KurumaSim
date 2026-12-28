#include "Common.hlsl"

Texture2D<float4> rearView : register(t0);
TextureCube<float4> environmentMap : register(t1);
SamplerState clampLinear : register(s1);

float BoxDistance(float3 p, float3 lower, float3 upper)
{
    float3 distance = min(p - lower, upper - p);
    return min(distance.x, min(distance.y, distance.z));
}

PS_OUTPUT main(PS_INPUT input)
{
    // DB06 glass faces, in the model's original coordinate system.
    float3 local = input.TexCoord.xyz * Param.x;
    float center = BoxDistance(local, float3(-0.121f, 0.947f, 0.070f), float3(0.121f, 1.008f, 0.081f));
    float side = BoxDistance(float3(abs(local.x), local.yz),
        float3(0.812f, 0.768f, 0.054f), float3(0.997f, 0.890f, 0.119f));
    clip(max(center, side));

    float3 forward = normalize(mul(float4(0, 0, 1, 0), World).xyz);
    clip(abs(dot(normalize(input.Normal.xyz), forward)) - 0.75f);

    // Aim each mirror at its rearward field of view from the driver's eye.
    bool isCenter = center >= side;
    float3 mirrorCenter = isCenter ? float3(0, 0.978f, 0.075f)
        : float3(sign(local.x) * 0.905f, 0.829f, 0.086f);
    float3 direction = normalize(float3(isCenter ? 0.0f : sign(local.x) * 0.2f, -0.00f, -1.0f));
    float3 localNormal = normalize(normalize(Param.yzw - mirrorCenter) + direction);
    float3 normal = normalize(mul(float4(localNormal, 0), World).xyz);
    float3 incident = normalize(input.WorldPosition.xyz - CameraPosition.xyz);
    float3 reflected = reflect(incident, normal);

    float3 aim = normalize(mul(float4(direction, 0), World).xyz);
    float scale = isCenter ? 3.0f : 3.0f;
    float3 axial = aim * dot(reflected, aim);
    reflected = normalize(axial + (reflected - axial) * scale);

    // InvVP holds the shared rear camera's view-projection matrix.
    float4 projected = mul(float4(reflected, 0), InvVP);
    float2 uv = projected.xy / max(projected.w, 0.0001f) * float2(0.5f, -0.5f) + 0.5f;
    float edge = min(min(uv.x, uv.y), min(1.0f - uv.x, 1.0f - uv.y));
    float coverage = smoothstep(0.0f, 0.025f, edge) * step(0.0001f, projected.w);
    float3 color = lerp(environmentMap.SampleLevel(clampLinear, reflected, 0).rgb,
        rearView.SampleLevel(clampLinear, saturate(uv), 0).rgb, coverage);

    PS_OUTPUT output;
    output.Color = float4(color * float3(0.90f, 0.94f, 0.95f), 1.0f);
    // Reflected objects have different motion from the mirror surface.
    output.Velocity = float4(0, 0, 0, 0);
    return output;
}
