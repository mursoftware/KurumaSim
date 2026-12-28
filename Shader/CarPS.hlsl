
#include "Common.hlsl"
#include "ShadowSampling.hlsli"

TextureCube<float4> textureEnv : register(t0);
Texture2D<float4> textureIBL : register(t1);
Texture2D<float4> textureDif : register(t2);
//Texture2D<float4> textureIBLStatic : register(t3);

//Texture2D<float4> textureARM : register(t3);
//Texture2D<float4> textureNor : register(t4);
Texture2D<float> textureShadow[3] : register(t5);
#ifdef GARAGE_CONTACT_SHADOW
Texture2D<float4> textureBlobShadowBody : register(t8);
#endif

SamplerState sampler0 : register(s0);
SamplerState sampler1 : register(s1);
SamplerState sampler2 : register(s2);



#ifndef CAR_SHADER_LIBRARY
[earlydepthstencil]
#endif


PS_OUTPUT main(PS_INPUT input)
{
    PS_OUTPUT output;

   

	float3 normal = normalize(input.Normal.xyz);
	float3 position = input.WorldPosition.xyz;
    float ao = saturate(input.Color.r);
#ifdef GARAGE_FLOOR_LIGHT
	float floorLight = 0.0f;
	if (normal.y > 0.9f && abs(position.y) < 0.02f)
	{
		float2 floorTexCoord = (position.xz + 8.0f) / 16.0f;
		floorLight = textureDif.SampleLevel(sampler1, floorTexCoord, 0.0f).r;
		ao *= floorLight;
	}
#endif
#ifdef GARAGE_CONTACT_SHADOW
	if (Param.w > 0.5f && normal.y > 0.9f && abs(position.y) < 0.02f)
	{
		float2 blobTexCoord = mul(float4(position, 1.0f), BodyW).xz;
		blobTexCoord.y /= 1.5f;
		blobTexCoord += float2(-0.01f, 0.04f);
		blobTexCoord = blobTexCoord * 0.171f + 0.5f;
		ao *= pow(saturate(textureBlobShadowBody.Sample(sampler1, blobTexCoord).r), 1.6f);
	}
#endif
	
    
	float4 clearColor = Material.ClearColor;
	float clearCoat = Material.ClearCoat;
	float clearSpecular = Material.ClearSpecular;
	float clearRoughness = Material.ClearRoughness;

   	float4 baseColor = Material.BaseColor;
	float baseMetallic = Material.BaseMetallic;
	float baseSpecular = Material.BaseSpecular;
	float baseRoughness = Material.BaseRoughness;
    
	float4 emissionColor = Material.EmissionColor;
  

	float3 eyeVector = normalize(CameraPosition.xyz - position.xyz);
	float3 eyeRefVector = -reflect(eyeVector, normal.xyz);
	float nde = saturate(dot(normal.xyz, eyeRefVector));
	float ndl = saturate(dot(normal.xyz, LightDirection.xyz));
	float rdl = saturate(dot(eyeRefVector.xyz, LightDirection.xyz));
	float3 halfVector = normalize(eyeVector + LightDirection.xyz);
	float ndh = saturate(dot(normal.xyz, halfVector));
	float edh = saturate(dot(eyeVector, halfVector));


 
	float3 binormal, tangent;
	float binormalLen;
	
	binormal = cross(normal, float3(0.0, 0.0, 1.0));
	binormalLen = length(binormal);
	if (binormalLen > 0.001)
		binormal /= binormalLen;
	else
	{
		binormal = -cross(normal, float3(1.0, 0.0, 0.0));
		binormal = normalize(binormal);
	}
	tangent = cross(normal, binormal);

	
	float aniso = fmod(floor((input.TexCoord.z + 10.0) * 100.0/* + (input.TexCoord.y + 10.0) * 100.0*/ + floor((input.TexCoord.x + 10.0) * 600.0) * 0.5), 2);
	float3 anisoVector = lerp(binormal, tangent, aniso);


   
	output.Color.rgb = 0.0;
#ifdef GARAGE_FLOOR_LIGHT
	if (floorLight > 0.0f)
		output.Color.rgb += baseColor.rgb * ao * GARAGE_FLOOR_LIGHT_STRENGTH;
#endif
    
     
    
    //Sun Light
    {
		float3 light = ScatteringLight;
		

		float shadow = DirectionalShadow(input, textureShadow[0], textureShadow[1], textureShadow[2], normal);
		light *= 1.0 - shadow;
		
		
		
		
		float sunSize = 0.0001;

        
        //Clear Layer Specular
        {
			float x0 = (1 - rdl) - sunSize;
			float x1 = (1 - rdl) + sunSize;
			
			float3 fresnel = Fresnel(clearSpecular, edh, clearRoughness);
			
			float d0, d1, d;
			float a = 1.0 / (clearRoughness * clearRoughness * 0.1 + 0.00001);
			d0 = 1.0 / (1.0 + exp(-x0 * a));
			d1 = 1.0 / (1.0 + exp(-x1 * a));
			d = d1 - d0;
          
			output.Color.rgb += light * 1000.0 * (1.0 - shadow) * fresnel * d * clearCoat;

			light -= light * fresnel * d * clearCoat;
		}
        
       
		//Base Layer Specular
        {
			float anisoRef = length(cross(anisoVector, halfVector));
			float ref = lerp(rdl, anisoRef, Material.Anisotropic);
			
			float anisoFres = length(cross(anisoVector, eyeVector));
			float fres = lerp(edh, anisoFres, Material.Anisotropic);
		
			
			float x0 = (1 - ref) - sunSize;
			float x1 = (1 - ref) + sunSize;

			
			float3 f0 = lerp(baseSpecular, baseColor.rgb, baseMetallic);
			float roughness = lerp(baseRoughness, 0.0, baseMetallic);
			float3 fresnel = Fresnel(f0, fres, roughness);
			
                       			
			float d0, d1, d;
			float a = 1.0 / (baseRoughness * baseRoughness * 0.1 + 0.00001);
			d0 = 1.0 / (1.0 + exp(-x0 * a));
			d1 = 1.0 / (1.0 + exp(-x1 * a));
			d = d1 - d0;
			
			output.Color.rgb += light * 1000.0 * (1.0 - shadow) * fresnel * d;

			light -= light * fresnel * d;

		}
        
        
        //Base Layer Diffuse
        {
			output.Color.rgb += light * ndl * (1.0 - baseMetallic) * baseColor.rgb / PI;
		}
       
	}
    
    
    
    

    //Environment Light
    {
        float lightRatio = pow(ao, 5.0);
        
        
        //Clear Layer Specular
        {
			float fresnel = Fresnel(clearSpecular, nde, clearRoughness);
            
            output.Color.rgb += textureEnv.SampleLevel(sampler1, eyeRefVector, clearRoughness * 10.0 - 0.0).rgb * lightRatio * fresnel * clearCoat;
            
			lightRatio -= lightRatio * fresnel * clearCoat;
		}
        
        
        //Base Layer Specular
        {
			float anisoFres = length(cross(anisoVector, eyeVector));
			float fres = lerp(edh, anisoFres, Material.Anisotropic);

			float3 f0 = lerp(baseSpecular, baseColor.rgb, baseMetallic);
			float roughness = lerp(baseRoughness, 0.0, baseMetallic);
			float3 fresnel = Fresnel(f0, fres, roughness);
            
            output.Color.rgb += textureEnv.SampleLevel(sampler1, eyeRefVector, baseRoughness * 10.0 - 0.0).rgb * lightRatio * fresnel; // * length(cross(anisoVector, eyeRefVector));
            
			lightRatio -= lightRatio * fresnel;
		}
        
        
        //Base Layer Diffuse
        {
			float2 iblTexCoord;
			iblTexCoord.x = atan2(normal.x, normal.z) / (PI * 2);
			iblTexCoord.y = acos(normal.y) / PI;

			output.Color.rgb += textureIBL.Sample(sampler2, iblTexCoord).rgb * ao * (1.0 - baseMetallic) * baseColor.rgb; //Normalized during IBL texture generation
		}
       
	}
 
    
    
    
    //Emission
    {   
		output.Color.rgb += emissionColor.rgb;
	}
    
	
	
    
    //Transmission
    {   
		float fresnel = Fresnel(baseSpecular, nde, baseRoughness);
		output.Color.a = 1.0 - (1.0 - baseColor.a) * (1 - fresnel);
		output.Color.a = saturate(output.Color.a * 2.0);//glass*2

	}
	
	
	//output.Color.rgb = anisoVector;
	
    //output.Color.rgb = pow(ao, 5.0);
    
#ifndef REAR_VIEW_CAPTURE
    output.Velocity = TemporalMotion(input);
#endif

	return output;
}
