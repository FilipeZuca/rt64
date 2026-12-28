//
// RT64
//

#include "shared/rt64_post_effects.h"

[[vk::push_constant]] ConstantBuffer<PostEffectsCB> gConstants : register(b0);

// The scales and offsets already include the way from the screen to view space, so what the camera sees is drawn again from the light.
void VSMain(in float4 iPosition : POSITION, out float4 oPosition : SV_Position, out float oDepth : TEXCOORD0) {
    const float3 position = float3((iPosition.xy * gConstants.positionScale + gConstants.positionOffset) * iPosition.w, iPosition.w);
    const float extent = shadowMapExtent(gConstants.shadowMapIndex);
    const float3 fromCenter = position - shadowMapCenter(gConstants.shadowMapIndex, gConstants.lightDirection, gConstants.lightRight, gConstants.shadowOrigin);
    const float3 up = cross(gConstants.lightDirection, gConstants.lightRight);
    oPosition = float4(dot(fromCenter, gConstants.lightRight) / extent, dot(fromCenter, up) / extent, 0.5f, 1.0f);
    oDepth = -dot(fromCenter, gConstants.lightDirection);
}
