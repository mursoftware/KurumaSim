#include "Common.hlsl"


PS_INPUT main(VS_INPUT input)
{
    PS_INPUT output;
    
    

    //float4 position = float4(input.Position, 1.0);
	float4 position = DecodePosition(input.Position);
    
    output.Position = mul(position, WVP);
    output.OldPosition = mul(position, OldWVP);
    output.WorldPosition.xyz = mul(position, World).xyz;
    output.WorldPosition.w = output.Position.z;
    
    //float4 normal = float4(input.Normal, 0.0);
	float4 normal = DecodeNormal(input.Normal);
    
    output.Normal = mul(normal, World);

    //output.TexCoord = input.TexCoord;
	//output.TexCoord = DecodeTexCoord(input.TexCoord);
	output.TexCoord = position;
    
	int packedAo = input.Position.w;
	output.Color = DecodeAO(packedAo & 0x7fff);
	output.Color.a = packedAo < 0 ? 1.0f : 0.0f;
	// Tires pass their local X range in Param. Negative X faces outward.
	if (Param.z == -1.0f)
	{
		float span = Param.y - Param.x;
		float outward = 0.0f;
		if (span > 0.0f)
		{
			outward = 1.0f - saturate((position.x - Param.x) / span);
		}
		output.Color.r *= lerp(0.5f, 1.0f, outward);
	}
    //output.Occlusion = input.Occlusion;

    output.ShadowPosition[0] = mul(position, ShadowWVP[0]);
    output.ShadowPosition[1] = mul(position, ShadowWVP[1]);
    output.ShadowPosition[2] = mul(position, ShadowWVP[2]);
      
    
    
    return output;
}

