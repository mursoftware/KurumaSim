
#include "Common.hlsl"


#define FXAA_PC 1
#define FXAA_HLSL_5 1
#define FXAA_QUALITY__PRESET 20
#define FXAA_GREEN_AS_LUMA 1
#include "FXAA.hlsl"



Texture2D<float4> textureColor : register(t0);
Texture2D<float4> textureColorOld : register(t1);
Texture2D<float4> textureVelocity : register(t2);
//Texture2D<float4> textureVelocityOld : register(t3);
Texture2D<float> textureDepth : register(t3);
Texture2D<float> textureDepthOld : register(t4);

SamplerState sampler0 : register(s0);
SamplerState sampler1 : register(s1);
SamplerState sampler3 : register(s3);


static const float3 Perception = float3(0.299, 0.587, 0.114);

float ReinhardF(float input)
{
	return input / (1 + input);
}


float3 Reinhard(float3 input)
{
	return input / (1 + input);
}

float3 InvReinhard(float3 input)
{
	return input / (1 - input);
}


// Spatial fallback for pixels with little usable temporal history.
float3 SpatialEdgeAA(float2 uv)
{
	FxaaTex tex = { sampler1, textureColor };
	return FxaaPixelShader(uv, float4(0, 0, 0, 0), tex, tex, tex,
		1.0 / SSBufferSize, float4(0, 0, 0, 0), float4(0, 0, 0, 0),
		float4(0, 0, 0, 0), 0.5, 0.125, 0.05, 0, 0, 0, float4(0, 0, 0, 0)).rgb;
}

bool HasDepthEdge(float2 uv, float z)
{
	float2 pixel = 1.0 / SSBufferSize;
	float tolerance = max(0.05, z * 0.02);
	float4 neighbors = float4(
		textureVelocity.SampleLevel(sampler3, uv + float2(pixel.x, 0), 0).z,
		textureVelocity.SampleLevel(sampler3, uv - float2(pixel.x, 0), 0).z,
		textureVelocity.SampleLevel(sampler3, uv + float2(0, pixel.y), 0).z,
		textureVelocity.SampleLevel(sampler3, uv - float2(0, pixel.y), 0).z);
	return any(abs(neighbors - z) > tolerance);
}

float4 main(PS_INPUT input) : SV_TARGET0
{
  
    float4 color;
	float2 texcoord = input.TexCoord;
	
	
	
	switch (AntiAliasing)
	{
		case 0: //None
		{
			color.rgb = textureColor.SampleLevel(sampler1, texcoord, 0).rgb;
			color.a = 1.0;

			break;
		}

		case 1: //FXAA
		{
			FxaaTex InputFXAATex = { sampler1, textureColor };
        
			float2 size;
			size.x = 1.0 / SSBufferSize.x;
			size.y = 1.0 / SSBufferSize.y;

			color = FxaaPixelShader(
				texcoord, // FxaaFloat2 pos,
				FxaaFloat4(0.0f, 0.0f, 0.0f, 0.0f), // FxaaFloat4 fxaaConsolePosPos,
				InputFXAATex, // FxaaTex tex,
				InputFXAATex, // FxaaTex fxaaConsole360TexExpBiasNegOne,
				InputFXAATex, // FxaaTex fxaaConsole360TexExpBiasNegTwo,
				size, // FxaaFloat2 fxaaQualityRcpFrame,
				FxaaFloat4(0.0f, 0.0f, 0.0f, 0.0f), // FxaaFloat4 fxaaConsoleRcpFrameOpt,
				FxaaFloat4(0.0f, 0.0f, 0.0f, 0.0f), // FxaaFloat4 fxaaConsoleRcpFrameOpt2,
				FxaaFloat4(0.0f, 0.0f, 0.0f, 0.0f), // FxaaFloat4 fxaaConsole360RcpFrameOpt2,
				1.0, // FxaaFloat fxaaQualitySubpix,
				0.166, // FxaaFloat fxaaQualityEdgeThreshold,
				0.0833, // FxaaFloat fxaaQualityEdgeThresholdMin,
				0.0, // FxaaFloat fxaaConsoleEdgeSharpness,
				0.0, // FxaaFloat fxaaConsoleEdgeThreshold,
				0.0, // FxaaFloat fxaaConsoleEdgeThresholdMin,
				FxaaFloat4(0.0f, 0.0f, 0.0f, 0.0f) // FxaaFloat fxaaConsole360ConstDir,
			);
			color.a = 1.0;

			break;
		}



		case 2: //TAA
		{
			float3 current = textureColor.SampleLevel(sampler1, texcoord, 0).rgb;
			color = float4(current, 1);
			float4 motion = textureVelocity.SampleLevel(sampler3, texcoord, 0);
			float2 historyUV = texcoord - motion.xy;
			// Depth is stored on the previous jittered raster, while history
			// and motion use the unjittered output grid.
			float2 previousDepthUV = historyUV - TemporalJitterDelta;
			uint historyWidth, historyHeight;
			textureColorOld.GetDimensions(historyWidth, historyHeight);
			float2 historyMargin = 0.5 / float2(historyWidth, historyHeight);
			float2 depthMargin = 0.5 / SSBufferSize;
			if (TemporalHistoryValid == 0 || motion.w < 0.5 || motion.z <= 0
				|| any(historyUV < historyMargin) || any(historyUV > 1 - historyMargin)
				|| any(previousDepthUV < depthMargin) || any(previousDepthUV > 1 - depthMargin))
			{
				color = float4(SpatialEdgeAA(texcoord), 1);
				break;
			}

			float previousDepth = textureDepthOld.SampleLevel(sampler3, previousDepthUV, 0);
			// Convert D3D perspective depth to view-space metres (near .5, far 800).
			float previousZ = 400.0 / max(800.0 - previousDepth * 799.5, 0.5);
			float depthTolerance = max(0.05, motion.z * 0.01);
			float edgeConfidence = 1.0;
			if (abs(previousZ - motion.z) > depthTolerance)
			{
				// Jitter can change coverage at a stationary silhouette. Accept
				// the history when the previous surface is still in this pixel's
				// neighborhood and has coherent screen-space motion.
				edgeConfidence = 0.0;
				[unroll] for (int ey = -1; ey <= 1; ++ey)
				{
					[unroll] for (int ex = -1; ex <= 1; ++ex)
					{
						if (ex == 0 && ey == 0)
							continue;
						float2 neighborUV = texcoord + float2(ex, ey) / SSBufferSize;
						float4 neighbor = textureVelocity.SampleLevel(sampler3, neighborUV, 0);
						float tolerance = max(0.05, neighbor.z * 0.01);
						if (neighbor.w > 0.5 && neighbor.z > 0
							&& abs(neighbor.z - previousZ) <= tolerance)
						{
							float motionDifference = length((neighbor.xy - motion.xy) * SSBufferSize);
							edgeConfidence = max(edgeConfidence, 1.0 - smoothstep(0.25, 1.0, motionDifference));
						}
					}
				}
				if (edgeConfidence <= 0.0)
				{
					color = float4(SpatialEdgeAA(texcoord), 1);
					break;
				}
			}

			float motionPixels = length(motion.xy * SSBufferSize);
			if (motionPixels > 4.0 && HasDepthEdge(texcoord, motion.z))
				current = SpatialEdgeAA(texcoord);
			float3 currentMapped = Reinhard(current);
			float3 history = Reinhard(textureColorOld.SampleLevel(sampler1, historyUV, 0).rgb);
			// Restrict reprojected history to the current 3x3 neighborhood.
			float3 low = currentMapped, high = currentMapped;
			[unroll] for (int y = -1; y <= 1; ++y)
			{
				[unroll] for (int x = -1; x <= 1; ++x)
				{
					float2 uv = texcoord + float2(x, y) / SSBufferSize;
					float3 sampleColor = Reinhard(textureColor.SampleLevel(sampler3, uv, 0).rgb);
					low = min(low, sampleColor);
					high = max(high, sampleColor);
				}
			}
			history = clamp(history, low, high);
			float weight = min(saturate(TemporalRatio), 0.98) * exp2(-0.02 * motionPixels) * edgeConfidence;
			float3 resolved = lerp(currentMapped, history, weight);
			color.rgb = InvReinhard(min(resolved, 0.9999));
			break;
		}

		case 3: //TSR
		{
			float2 velocity = textureVelocity.Sample(sampler1, texcoord);
			//float2 oldVelocity = textureVelocity.Sample(sampler1, texcoord - velocity);
			float3 newColor = textureColor.SampleLevel(sampler3, texcoord, 0).rgb;		
			float3 oldColor = textureColorOld.SampleLevel(sampler1, texcoord - velocity, 0).rgb;
			
			
			float newDepth = textureDepth.SampleLevel(sampler1, texcoord, 0).r;
			float oldDepth, ddmin = 100.0;
			
			oldDepth = textureDepthOld.SampleLevel(sampler1, texcoord - velocity + float2(-1.0 / SSBufferSize.x, 1.0 / SSBufferSize.y), 0).r;
			ddmin = min(ddmin, abs(newDepth - oldDepth));
			
			oldDepth = textureDepthOld.SampleLevel(sampler1, texcoord - velocity + float2(1.0 / SSBufferSize.x, 1.0 / SSBufferSize.y), 0).r;
			ddmin = min(ddmin, abs(newDepth - oldDepth));
			
			oldDepth = textureDepthOld.SampleLevel(sampler1, texcoord - velocity + float2(-1.0 / SSBufferSize.x, -1.0 / SSBufferSize.y), 0).r;
			ddmin = min(ddmin, abs(newDepth - oldDepth));
			
			oldDepth = textureDepthOld.SampleLevel(sampler1, texcoord - velocity + float2(1.0 / SSBufferSize.x, -1.0 / SSBufferSize.y), 0).r;
			ddmin = min(ddmin, abs(newDepth - oldDepth));

			
			newColor = Reinhard(newColor);
			oldColor = Reinhard(oldColor);
		
			float dl = abs(dot(newColor, Perception) - dot(oldColor, Perception));
			//float vd = length(velocity - oldVelocity);
		
	
			float a;
		
			if (((int) input.Position.x % 2) == (TemporalFrame % 2) && ((int) input.Position.y % 2) == (int) (TemporalFrame / 2))
			{
				a = saturate(TemporalRatio /*- vd * 100.0*/ - length(velocity) * 100.0 - dl * 0.1/* - step(0.001, ddmin)*/);
			}
			else
			{
				a = saturate(1.0 /*- vd * 100.0*/ - length(velocity) * 100.0 - dl * 0.1/* - step(0.1, ddmin)*/);
			}
		
			color.rgb = lerp(newColor, oldColor, a);
			color.rgb = InvReinhard(color.rgb);
			color.a = 1.0;

			break;
		}

	} 
    
    return color;
}

