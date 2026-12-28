//
// RT64
//

#include "shared/rt64_post_effects.h"

[[vk::push_constant]] ConstantBuffer<PostEffectsCB> gConstants : register(b0);

// Same position as RasterVS, with its scales and offsets already combined. A tiny bit closer, to pass the depth test over itself.
// The bias of the pipeline can't be used for that: it goes wrong in triangles that reach behind the camera.
void VSMain(in float4 iPosition : POSITION, out float4 oPosition : SV_Position, out float oDistance : TEXCOORD0) {
    oPosition = float4((iPosition.xy * gConstants.positionScale + gConstants.positionOffset) * iPosition.w, (iPosition.z - 1e-6f) * iPosition.w, iPosition.w);
    oDistance = iPosition.w;
}
