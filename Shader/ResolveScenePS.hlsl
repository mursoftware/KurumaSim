Texture2DMS<float4, 4> sceneColor : register(t0);
Texture2DMS<float4, 4> sceneVelocity : register(t1);
Texture2DMS<float, 4> sceneDepth : register(t2);

struct ResolveOutput
{
	float4 Color : SV_TARGET0;
	float4 Velocity : SV_TARGET1;
	float Depth : SV_DEPTH;
};

ResolveOutput main(float4 position : SV_POSITION)
{
	int2 pixel = int2(position.xy);
	ResolveOutput output;
	output.Color = 0.0f;
	output.Depth = sceneDepth.Load(pixel, 0);
	int nearestSample = 0;

	[unroll] for (int sampleIndex = 0; sampleIndex < 4; ++sampleIndex)
	{
		output.Color += sceneColor.Load(pixel, sampleIndex) * 0.25f;
		float depth = sceneDepth.Load(pixel, sampleIndex);
		if (depth < output.Depth)
		{
			output.Depth = depth;
			nearestSample = sampleIndex;
		}
	}
	// Keep motion and depth from the same surface at silhouettes.
	output.Velocity = sceneVelocity.Load(pixel, nearestSample);
	return output;
}
