//
// RT64
//

#include "shared/rt64_post_effects.h"

[[vk::push_constant]] ConstantBuffer<PostEffectsCB> gConstants : register(b0);

// Same position as RasterVS, with its scales and offsets already combined.
void VSMain(in float4 iPosition : POSITION, out float4 oPosition : SV_Position) {
    oPosition = float4((iPosition.xy * gConstants.positionScale + gConstants.positionOffset) * iPosition.w, iPosition.z * iPosition.w, iPosition.w);
}
