#ifndef SHADOW_SAMPLING_HLSLI
#define SHADOW_SAMPLING_HLSLI

// Estimate the receiver plane in shadow NDC for per-texel depth comparisons.
float2 ShadowDepthGradient(float3 position)
{
	float3 dx = ddx(position);
	float3 dy = ddy(position);
	float determinant = dx.x * dy.y - dx.y * dy.x;
	if (abs(determinant) < 1e-12)
		return 0;
	return float2(dx.z * dy.y - dx.y * dy.z,
		dx.x * dy.z - dx.z * dy.x) / determinant;
}

// Compare depths before filtering so silhouette depth discontinuities stay sharp.
float ShadowPcf(Texture2D<float> map, float3 position, float bias, float2 gradient)
{
	uint width, height;
	map.GetDimensions(width, height);
	float2 uv = position.xy * float2(0.5, -0.5) + 0.5;
	float2 pixel = uv * float2(width, height) - 0.5;
	int2 base = int2(floor(pixel));
	float2 fraction = frac(pixel);
	int2 limit = int2(width, height) - 1;
	int2 a = clamp(base, int2(0, 0), limit);
	int2 b = clamp(base + int2(1, 1), int2(0, 0), limit);
	float4 depths = float4(map.Load(int3(a, 0)), map.Load(int3(b.x, a.y, 0)),
		map.Load(int3(a.x, b.y, 0)), map.Load(int3(b, 0)));
	// Compare each tap against the depth of the receiver plane at its texel.
	// Limit correction at grazing angles, where the plane estimate is unstable.
	float2 deltaA = ((float2(a) + 0.5) / float2(width, height) - uv) * float2(2, -2);
	float2 deltaB = ((float2(b) + 0.5) / float2(width, height) - uv) * float2(2, -2);
	float4 correction = float4(dot(gradient, deltaA),
		dot(gradient, float2(deltaB.x, deltaA.y)),
		dot(gradient, float2(deltaA.x, deltaB.y)), dot(gradient, deltaB));
	float correctionLimit = max(8.0 * bias, 0.00005);
	float4 receiverDepth = position.z + clamp(correction, -correctionLimit, correctionLimit);
	float4 blocked = step(depths + bias, receiverDepth);
	return lerp(lerp(blocked.x, blocked.y, fraction.x),
		lerp(blocked.z, blocked.w, fraction.x), fraction.y);
}

bool ShadowInBounds(float3 p)
{
	return all(abs(p.xy) < 0.999) && p.z > 0 && p.z < 1;
}

float ShadowEdgeWeight(float3 p)
{
	return 1.0 - smoothstep(0.90, 0.99, max(abs(p.x), abs(p.y)));
}

float DirectionalShadow(PS_INPUT input, Texture2D<float> playerMap,
	Texture2D<float> focusMap, Texture2D<float> wideMap, float3 normal)
{
	// Bias is expressed in light-space texels, then normalized by each projection depth.
	float slope = 0.5 + 1.5 * (1.0 - saturate(dot(normal, LightDirection)));
	float3 bias = ShadowDepthBias.xyz * slope;
	float3 player = input.ShadowPosition[0].xyz;
	float3 focus = input.ShadowPosition[1].xyz;
	float3 wide = input.ShadowPosition[2].xyz;
	// Derivatives must be evaluated before the cascade branches.
	float2 playerGradient = ShadowDepthGradient(player);
	float2 focusGradient = ShadowDepthGradient(focus);
	float2 wideGradient = ShadowDepthGradient(wide);

	// The player's map is independent of the two field cascades.
	float playerShadow = 0;
	if (ShadowInBounds(player))
		playerShadow = ShadowPcf(playerMap, player, bias.x, playerGradient) * ShadowEdgeWeight(player);

	float focusWeight = 0;
	if (ShadowInBounds(focus))
	{
		float slice = dot(float4(input.WorldPosition.xyz, 1), ShadowCascadePlane);
		// Keep the closest receivers on the fine map when the slice starts at the eye.
		float nearWeight = lerp(1.0, smoothstep(-1.0, -0.80, slice), ShadowDepthBias.w);
		focusWeight = step(-1.0, slice) * nearWeight
			* (1.0 - smoothstep(0.80, 1.0, slice)) * ShadowEdgeWeight(focus);
	}
	float fieldShadow = 0;
	if (focusWeight >= 1.0)
		fieldShadow = ShadowPcf(focusMap, focus, bias.y, focusGradient);
	else
	{
		if (ShadowInBounds(wide))
			fieldShadow = ShadowPcf(wideMap, wide, bias.z, wideGradient) * ShadowEdgeWeight(wide);
		if (focusWeight > 0)
			fieldShadow = lerp(fieldShadow, ShadowPcf(focusMap, focus, bias.y, focusGradient), focusWeight);
	}
	return max(playerShadow, fieldShadow);
}

#endif
