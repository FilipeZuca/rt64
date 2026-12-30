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
        // The game's own fog, as in RSPFog. The lighting and the bloom fade out with it.
        float fogMul;
        float fogOffset;
        float radius;       // Occlusion and bounced light: how far apart surfaces can be, in game units. Depth of field: largest blur, in pixels of the small buffer.
        float strength;     // Water: of the reflections and waves. Relief: how much the light changes. Occlusion: darkness, 0 for none. Shadow maps: how much of the light a caster blocks. Bounced light and bloom composite: amount added. Depth of field: blur of the background, from 0 to 1.
        float threshold;    // Bloom extract: brightness where the glow starts.
        float sigma;        // Bloom blur: gaussian sigma in pixels of the buffer it draws into.
        uint scale;         // Pixels of the big buffer per pixel of the small one. Bounced light blur: distance between samples.
        uint directionX;    // Bloom blur: 1 for the horizontal pass. Occlusion blur: pixels between the samples. Water: width of the scene.
        uint directionY;    // Bloom blur: 1 for the vertical pass. Water: height of the scene.
        // Passes that draw something of the scene again: from the screen position of a vertex to clip space.
        float2 positionScale;
        float2 positionOffset;
        // Shadows. The directions are x to the right, y up and z away from the camera.
        float3 lightDirection;  // Toward the light.
        float shadowStrength;   // Darkness. Water: brightness of the sun on the waves.
        float3 lightRight;      // Horizontal axis of the shadow map, perpendicular to the light.
        uint shadowMapIndex;    // Which of the maps is being drawn.
        float2 shadowOrigin;    // Position of the camera along the axes of the shadow maps, or the ones of the water, so they stay put in the world.
        float focusDistance;    // Depth of field: everything up to this distance is sharp.
        float backgroundWeight; // Bloom extract: how much the background glows compared to the scene. Lighting: darkness of the shadows of the clouds, 0 for none.
        float3 worldUp;         // Water, shadows and clouds: direction of the sky, in the same space as the light.
        float time;             // In seconds. Moves the water and the clouds.
    };

    // Maps side by side, from a sharp one around the player to one that reaches everything the game keeps active.
    static const uint ShadowMapCount = 4;
    static const uint ShadowMapSize = 2048;

    // In the mask of the casters, which are 1: what the shadows of the clouds skip. No other shadow falls on it either.
    static const float ShadowMaskCloudless = 0.25f;

    // In the same mask: the water that gets waves. The shadows bend with them. Low enough for the shadows of the clouds to fall on it.
    static const float ShadowMaskWater = 0.1f;
#ifdef HLSL_CPU
};
#else
// Half of the width a map covers, in game units.
float shadowMapExtent(uint index) {
    const float extents[ShadowMapCount] = { 400.0f, 1000.0f, 2500.0f, 6000.0f };
    return extents[index];
}

// The shadow maps start a little behind the camera and cover what is in front of it. They only move in steps of whole pixels
// over the world, so the edges of the shadows don't crawl while the camera moves.
float3 shadowMapCenter(uint index, float3 lightDirection, float3 lightRight, float2 shadowOrigin) {
    const float extent = shadowMapExtent(index);
    const float texel = 2.0f * extent / float(ShadowMapSize);
    const float3 center = float3(0.0f, 0.0f, 0.8f * extent);
    const float3 up = cross(lightDirection, lightRight);
    const float2 position = float2(dot(center, lightRight), dot(center, up)) + shadowOrigin;
    const float2 shift = round(position / texel) * texel - position;
    return center + shift.x * lightRight + shift.y * up;
}
#endif
