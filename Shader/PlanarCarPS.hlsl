#define CAR_SHADER_LIBRARY 1
#define REAR_VIEW_CAPTURE 1
#define main CarBase
#include "CarPS.hlsl"
#undef main

PS_OUTPUT main(PS_INPUT input)
{
    // Only the portion of the vehicle above the showroom floor is reflected.
    clip(input.WorldPosition.y + 0.002f);
    PS_OUTPUT output = CarBase(input);
    output.Color.rgb *= output.Color.a;
    return output;
}
