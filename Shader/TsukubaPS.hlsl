#ifndef TC_CAPTURE
#define TSUKUBA_GUIDE
#endif
#define FIELD_CONTACTS
#include "Common.hlsl"
#include "Noise.hlsl"

#ifdef TSUKUBA_GUIDE
float2 guidePoint(uint i)
{
    int bits = asint(guidePoints[i / 4][i % 4]);
    return float2((bits << 16) >> 16, bits >> 16) / 64.0;
}
#endif

Texture2D<float4> albedoMap : register(t2);
#ifndef TC_CAPTURE
TextureCube<float4> courseProbe : register(t0);
Texture2D<float4> skyIrradiance : register(t3);
#endif
Texture2D<float4> aggregate : register(t4);
Texture2D<float> shadowMaps[3] : register(t5);
Texture2D<float4> carContact : register(t8);
SamplerState clampLinear : register(s1);
SamplerState latLong : register(s2);
SamplerState trackSampler : register(s4);

float3 sky(float3 dir)
{
#ifdef TC_CAPTURE
    // The environment and irradiance targets may still be under construction.
    float up = saturate(.5+.5*dir.y);
    return ScatteringLight * lerp(float3(.016,.015,.014),float3(.045,.062,.088),up);
#else
    float2 uv = float2(atan2(dir.x, dir.z + 1e-7)*0.5, acos(clamp(dir.y,-1,1))) / PI;
    return skyIrradiance.SampleLevel(latLong,uv,0).rgb;
#endif
}

float occlusion(PS_INPUT input)
{
    // Vehicle shadow and the two field maps are independent casters.
    float blocked = 0;
    [unroll] for (int i=0; i<3; ++i)
    {
        float3 p = input.ShadowPosition[i].xyz;
        float2 uv = p.xy * float2(.5,-.5) + .5;
        if (all(abs(p.xy)<.99) && p.z>0 && p.z<1)
        {
         
            uint w,h;
            shadowMaps[i].GetDimensions(w,h);
            // Compare each texel before filtering to avoid depth interpolation at silhouettes.
            float2 pixel = uv*float2(w,h)-.5;
            int2 c = int2(floor(pixel));
            float2 f = frac(pixel);
            float4 depths = float4(shadowMaps[i].Load(int3(c,0)),
                shadowMaps[i].Load(int3(c+int2(1,0),0)),
                shadowMaps[i].Load(int3(c+int2(0,1),0)),
                shadowMaps[i].Load(int3(c+1,0)));
            float4 mask = step(depths,p.z-.0002);
            float coverage = lerp(lerp(mask.x,mask.y,f.x),lerp(mask.z,mask.w,f.x),f.y);
            blocked = max(blocked,coverage);
        }
    }
    return blocked;
}

// #Road UVs cover 164 repeats over 2045 m. V=0.5 follows the racing line.
// Keep rubber on the asphalt itself, with the same normal and lighting.
float brakingDeposit(float2 uv, float2 position, float variation)
{
    float metres = uv.x * (2045.0 / 164.0);
    float4 phase = (metres - float4(109,512,1100,1620)) / float4(75,68,80,96);
    float4 zones = smoothstep(0,.24,phase) * (1-smoothstep(.76,1,phase));
    float intensity = dot(zones,float4(.76,.88,1,.72));
    // The loader rounds V to 0.02, about 40 cm here. Fit each braking
    // line to the world-space centre samples instead, in a local frame.
    float2 origin, axis;
    float4 curve;
    float bias, span;
    if (metres < 350) {
        origin=float2(-145,-4.08965); axis=float2(-.999794,.020307);
        curve=float4(-2.01231,-.90577,.59352,2.28717); bias=.00424; span=75;
    } else if (metres < 840) {
        origin=float2(-37.533,76.7361); axis=float2(.993763,-.111516);
        curve=float4(22.0098,-17.4692,-27.2576,22.9649); bias=-.02423; span=68;
    } else if (metres < 1400) {
        origin=float2(-267.998,296.9676); axis=float2(-.995518,.094574);
        curve=float4(1.9503,-20.6008,25.6752,-6.8927); bias=-.04254; span=80;
    } else {
        origin=float2(-15.3363,206.6272); axis=float2(.907249,-.420594);
        curve=float4(-7.05052,8.38702,-3.17601,1.82065); bias=-.01032; span=96;
    }
    float2 local = position-origin;
    float t = dot(local,axis)/span;
    float bend = (((curve.x*t+curve.y)*t+curve.z)*t+curve.w)*t+bias;
    float lateral = (dot(local,float2(-axis.y,axis.x))-bend)*.05;
    float footprint = max(.0001,fwidth(lateral));
    float deposit = 0;
    [branch] if (intensity > 0 && footprint < .05 && abs(lateral)<.15)
    {
        float streak = perlinNoise2(float2(t*4,lateral*90));
        float y = lateral + .004*variation + .005*t;
        float tracks = 0;
        [unroll] for (int i=0; i<3; ++i)
        {
            float wheelPath = i-1;
            float shift = wheelPath*(.026+.009*t) + .004*streak;
            float d = abs(abs(y-shift)-(.039+.003*wheelPath));
            float aa = min(.014,footprint*.5);
            float band = 1-smoothstep(.002-aa,.008+aa,d);
            float ribs = 1-smoothstep(.0004,.0016,abs(d-.0032));
            float tread = lerp(band, .8*band+.2*ribs,1-smoothstep(.001,.004,footprint));
            tracks += tread*(1-.47*abs(wheelPath));
        }
        float ink = saturate(tracks*(.78+.43*streak+.25*variation));
        deposit = intensity * ink * (1-smoothstep(.009,.05,footprint));
    }
    return deposit;
}

PS_OUTPUT main(PS_INPUT input)
{
    PS_OUTPUT output = (PS_OUTPUT)0;
    float3 p = input.WorldPosition.xyz;
    // Terrain U carries continuous soil coverage across both material subsets.
    bool gravel = input.TexCoord.x >= -129 && input.TexCoord.x < -117;
    bool turf = input.TexCoord.x >= -201 && input.TexCoord.x < -189;
    bool terrain = gravel || turf;
    float2 groundXZ = -p.xz - float2(36,0);
    float4 base = albedoMap.Sample(trackSampler,terrain ? groundXZ/(gravel ? 5 : 9) : input.TexCoord.xy);
    float grassMix = 0;
    float terrainMottle = 0;
    if (terrain)
    {
        float soil = saturate((input.TexCoord.x + (gravel ? 128 : 200))*.1);
        float patch = perlinNoise2(p.xz*.23);
        float fleck = perlinNoise2(p.xz*1.4);
        float aa = 1-smoothstep(.3,1.2,length(fwidth(p.xz))*1.4);
        soil = saturate(soil+(.27*patch+.16*fleck*aa)*4*soil*(1-soil));
        grassMix = 1-soil;
        float3 other = aggregate.Sample(trackSampler,groundXZ/(gravel ? 9 : 5)).rgb;
        base.rgb = lerp(base.rgb,other,gravel ? grassMix : 1-grassMix);
        terrainMottle = .10*patch+.055*fleck*aa;
    }
    clip(base.a - .5);
    // BC1 transparent texels are black. Undo filtered edge darkening.
    base.rgb /= max(base.a, .5);
    float3 n = normalize(input.Normal.xyz);
    float3 toEye = CameraPosition.xyz-p;
    float3 v = normalize(toEye);
    if (terrain)
    {
        // A small, continuous slope adds granular relief between mesh samples.
        float detail = (1-smoothstep(12,42,length(toEye))) *
                       (1-smoothstep(.18,.7,length(fwidth(p.xz))*2.7));
        [branch] if (detail > 0)
        {
            float h = perlinNoise2(p.xz*2.7);
            float2 slope = (float2(perlinNoise2(p.xz*2.7+float2(.08,0)),
                                   perlinNoise2(p.xz*2.7+float2(0,.08)))-h)/.08;
            n = normalize(n-float3(slope.x,0,slope.y)*lerp(.19,.10,grassMix)*detail);
        }
    }
    float3 l = normalize(LightDirection.xyz);
    float3 h = normalize(v+l);
    float rough = terrain ? lerp(.9,.95,grassMix) : Material.BaseRoughness;
    float metal = Material.BaseMetallic;
    float braking = 0;
    // BC7_UNORM supplies raw palette values. Expand midtone contrast before lighting.
    float3 colour = lerp(base.rgb*base.rgb,base.rgb,.12) * input.Color.g;
    if (terrain) colour *= 1+terrainMottle;
    float2 contactUV = (mul(float4(p,1),BodyW).xz * float2(1,1/1.5) + float2(-.01,.04))*.171+.5;
    float contact = saturate(carContact.Sample(clampLinear,contactUV).r);
    [unroll] for (int i = 0; i < 2; ++i)
        contact = min(contact, rivalContact(carContact, clampLinear, p, rivalContacts[i]));
    float ao = pow(input.Color.r,4)*pow(contact,1.6);
    if (Material.NormalWeight < -.5)
    {
        float3 grain = aggregate.Sample(trackSampler,p.xz/2.048).rgb * 2 - 1;
        float strength = (1-smoothstep(10,48,length(toEye))) * saturate(n.y);
        n = normalize(n + float3(grain.x,0,grain.y)*(.19*strength));
        rough = clamp(rough + grain.z*.14*strength,.35,.96);
        colour *= 1 + grain.z*.12*strength;
    }
    if (Material.NormalWeight < -1.5)
    {
        // V tracks the racing line. Vary the two wheel paths independently
        // of the twelve-metre base texture, including roughness under rubber.
        float2 uv = input.TexCoord.xy;
        float variation = perlinNoise2(p.xz*.097);
        float longWave = perlinNoise2(p.xz*.027);
        float wander = .011*variation + .017*longWave;
        float lane = abs(uv.y-.5 + wander);
#ifdef TSUKUBA_GUIDE
        // Distance to the smoothed path in metres, independent of UV rounding.
        float guideAA = clamp(.5*length(fwidth(p.xz)),.01,.24);
        float ahead = frac(uv.x/164.0 - (Param.y-1)/2045.0)*2045.0;
        [branch] if (Param.y > 0 && ahead < 102 && lane < .18)
        {
            uint sampleIndex = (uint)ahead;
            uint first = sampleIndex > 0 ? sampleIndex - 1 : 0;
            float2 a = guidePoint(first);
            float distSq = 100;
            [unroll] for (uint j = 1; j <= 3; ++j)
            {
                float2 b = guidePoint(first+j);
                float2 ab = b-a;
                float2 d = p.xz-a;
                d -= ab*saturate(dot(d,ab)/max(.0001,dot(ab,ab)));
                distSq = min(distSq,dot(d,d));
                a = b;
            }
            uint word = guideColors[sampleIndex/64][(sampleIndex/16)%4];
            uint code = (word >> (2*(sampleIndex%16))) & 3;
            float3 paint = code == 1 ? float3(1,.045,.015)
                         : code == 2 ? float3(1,.65,.015) : float3(.03,.85,.09);
            colour = lerp(colour,paint,.9*(1-smoothstep(.26-guideAA,.26+guideAA,sqrt(distSq))));
        }
#endif
        float streak = perlinNoise2(float2(uv.x*.83,uv.y*101));
        braking = brakingDeposit(uv,p.xz,variation);
        float contact = 1-smoothstep(.008,.055,abs(lane-.045+.004*streak));
        float wear = saturate(.62+variation+.6*streak);
        float rubber = wear*(contact*.52+.32*(1-smoothstep(.05,.18,lane)));
        float mottling = perlinNoise2(p.xz*1.27);
        colour *= float3(.90,.97,1.035)*(1+.25*variation+.19*longWave+.09*mottling-.46*rubber);
        rough = clamp(rough-.125*rubber+.065*variation,.45,.97);
        // Cross the longitudinal UV repeats with an oblique aggregate sample.
        float2 gravelUV = float2(.83*p.x-.56*p.z,.56*p.x+.83*p.z);
        float fragment = aggregate.Sample(trackSampler,gravelUV/4.76).b-.5;
        float grains = saturate(1-length(toEye)/27);
        colour *= 1+(.68*fragment+.16*mottling)*grains;
        rough += .1*fragment*grains;
        // Faint longitudinal paving joint on the back straight, 17:33.
        float2 delta = p.xz - float2(-179.1433,281.2647);
        float2 axis = float2(.90564,-.42404);
        float station = dot(delta,axis);
        float offset = dot(delta,float2(-axis.y,axis.x));
        float edge = offset-.22-.035*perlinNoise2(float2(station*.64,4.31));
        float aa = max(.003,fwidth(offset)*.6);
        float joint = 1-smoothstep(.008-aa,.013+aa,abs(edge));
        joint *= min(1,.014/aa)*smoothstep(-124,-83,station)*(1-smoothstep(182,225,station));
        colour *= 1-joint*(.28+.25*mottling);
        rough += .035*joint;
    }
    // Stationary rubber deposits at staggered grid boxes. The simulator
    // mirrors OBJ X and places the car 36 metres before the timing line.
    if (Material.NormalWeight < -1.5 && abs(p.z)<6 && p.x>-32 && p.x<56)
    {
        float slot = clamp(round((p.x+30)/7),0,12);
        float dx = p.x+30-slot*7;
        float dz = abs(p.z - (frac(.5*slot)>.25 ? -3.5 : 3.5));
        float ribs = perlinNoise2(float2(p.x*.72,p.z*57));
        float belt = 1-smoothstep(.064,.18,abs(dz-.785+.018*ribs));
        float stain = belt*smoothstep(-3.4,.15,dx)*(1-smoothstep(1.45,2.1,dx));
        float deposit = saturate(stain*(.38+.36*ribs+.22*perlinNoise2(p.xz*3)));
        colour *= 1-.56*deposit;
        rough -= .08*deposit;
    }
    // The tuft's second texture is the same 9 m grass tile as the verge.
    // OBJ mirrors X, translates it by four repeats and inverts V.
    bool tuft = Material.NormalWeight > 1.5 && Material.NormalWeight < 2.5;
    if (tuft)
    {
        float3 ground = aggregate.SampleLevel(trackSampler,-p.xz/9.0,6).rgb;
        float tip = smoothstep(.05,.68,1-input.TexCoord.y);
        float3 blade = lerp(ground,base.rgb,.16+.23*tip);
        blade *= lerp(.96,1.08,tip);
        colour = lerp(blade*blade,blade,.12);
        n = normalize(float3(0,1,0)+float3(n.x,0,n.z)*(.14*tip));
        rough = .95;
    }
    float3 sun = ScatteringLight * (1-occlusion(input));
    if (Material.NormalWeight > .5 && !tuft)
    {
        float crown = saturate(1-input.TexCoord.y);
        float backlit = pow(saturate(dot(-v,l)),4);
        if (Material.NormalWeight > 2.5)
        {
            // A crown consists of several outward-facing sprays. Use a
            // wrapped diffuse lobe and transmit a little direct sunlight.
            float side = .45 + .55*saturate(dot(n,l)*.65+.35);
            float light = saturate(.66+.30*n.y + .22*perlinNoise2(p.xz*.67));
            float3 transmission = sun*float3(.78,1,.52)*(.13*backlit)/PI;
            output.Color.rgb = colour * (sky(float3(0,1,0))*ao*light
                + sun*side*light*.48/PI + transmission);
        }
        else
        {
            output.Color.rgb = colour * (sky(float3(0,1,0))*ao + sun*(.15+.16*backlit)/PI)
                               * lerp(.62,1.05,crown);
        }
    }
    else
    {
        float nv = max(.03,saturate(dot(n,v)));
        float nl = saturate(dot(n,l));
        float nh = saturate(dot(n,h));
        float vh = saturate(dot(v,h));
        float spec = terrain ? lerp(.03,.022,grassMix) : (tuft ? .022 : Material.BaseSpecular);
        float3 f0 = lerp(spec.xxx,colour,metal);
        float3 F = f0 + (1-f0)*pow(1-vh,5);
        float a2 = pow(rough,4);
        float d = nh*nh*(a2-1)+1;
        float D = a2/(PI*d*d);
        float vis = .5/max(.001,nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
        float3 diffuse = colour*(1-metal);
        float3 direct = sun*nl*((1-F)*diffuse/PI + F*D*vis);
        // Broad sky reflection from the existing static irradiance panorama.
        float3 envF = f0 + (max(1-rough,f0)-f0)*pow(1-nv,5);
        float3 reflected = reflect(-v,n);
        float3 reflectedSky = sky(reflected);
        // Restrict near-horizon reflections below the local skyline.
        float skyView = smoothstep(-.20,.32,reflected.y);
        reflectedSky *= lerp(float3(.23,.23,.21),float3(.86,.95,1.06),skyView);
        float3 environment = reflectedSky*(1-.65*rough);
        float reflectionAO = ao;
#ifndef TC_CAPTURE
        // Project the reflection ray onto a local ground/sky shell, relative
        // to the moving car probe. Fade away for detached replay cameras.
        float glass = Material.ClearCoat;
        float weight = max(glass, max(metal*.77,1-smoothstep(.23,.44,rough)));
        [branch] if (weight > .01)
        {
            float3 probeToPixel = mul(float4(p,1),BodyW).xyz;
            float3 origin = p - mul(probeToPixel,transpose((float3x3)BodyW)) + float3(0,1,0);
            if (Param.x > .5) origin = CameraPosition.xyz;
            float probeDistance = length(p-origin);
            float rayLength = reflected.y<-.055 ? min(45,max(.5,p.y-origin.y+1)/(-reflected.y)) : 45;
            float3 lookup = normalize(p-origin+reflected*rayLength);
            float lod = clamp(rough*rough*10+.55,0,max(1,EnvBufferMipLevel-1));
            float3 local = courseProbe.SampleLevel(clampLinear,lookup,lod).rgb;
            weight *= (1-smoothstep(44,115,probeDistance));
            environment = lerp(environment,local,weight);
            reflectionAO = lerp(ao,1,weight*.84);
            envF = lerp(envF,Fresnel(float3(.065,.07,.075),nv,.12),glass);
        }
#endif
        float3 indirect = sky(n)*diffuse*(1-envF)*ao + environment*envF*reflectionAO;
        // Attenuate both diffuse and reflected light so a low sun cannot
        // turn these marks into bright stripes. No alpha or depth overlay.
        output.Color.rgb = (direct + indirect) * (1-.43*braking);
    }
    output.Color.a = 1;
    output.Velocity = TemporalMotion(input);
    return output;
}
