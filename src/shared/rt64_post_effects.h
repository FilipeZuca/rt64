//
// RT64
//

#pragma once

#include "shared/rt64_hlsl.h"

#ifdef HLSL_CPU
namespace interop {
#endif
    struct PostEffectsCB {
        // The scene's projection: distance = depthMul / (2 * depth - 1 - depthAdd).
        float depthAdd;
        float depthMul;
        float tanHalfFovY;
        // The game's own fog, as in RSPFog. Both effects fade out with it.
        float fogMul;
        float fogOffset;
        float radius;       // Occlusion: how far apart surfaces can be, in game units.
        float strength;     // Occlusion: darkness. Bloom composite: amount added.
        float threshold;    // Bloom extract: brightness where the glow starts.
        float sigma;        // Bloom blur: gaussian sigma in pixels of the small buffer.
        uint scale;         // Full resolution pixels per pixel of the small buffer.
        uint directionX;    // Bloom blur: 1 for the horizontal pass.
        uint directionY;    // Bloom blur: 1 for the vertical pass.
        // Occlusion of cutouts: from the screen position of a vertex to clip space.
        float2 positionScale;
        float2 positionOffset;
    };
#ifdef HLSL_CPU
};
#endif
