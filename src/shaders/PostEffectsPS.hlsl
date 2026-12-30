//
// RT64
//
// Ambient occlusion, shadows, bounced light, water, depth of field and bloom, drawn as full-screen triangles between the 3D scene and the HUD (rt64_post_effects.cpp).
// Based on SsaoPS.hlsl and BloomPS.hlsl by VibinToast (https://github.com/VibinToast/rt64, commit 84770a7, MIT License).
//
//   AO_DEPTH         scene depth -> small buffer with the distance from the camera, 0 for the background.
//   AO_CUTOUT        draws the cutouts again over the previous one, to turn their distances negative.
//   AO_OCCLUSION     small distances -> small buffer (r: light that reaches the surface, g: its distance from the camera).
//                    The light is negative where a shadow may fall.
//   AO_BLUR          averages the 4x4 sample pattern of the previous pass, keeping depth edges.
//   AO_COMPOSITE     small buffer -> scene color, multiplied, keeping depth edges. The shadows of the characters and objects are
//                    drawn here, with every pixel of the scene.
//   SHADOW_MAP       draws the characters and objects again, seen from the light: maps side by side with their depths.
//   SHADOW_MASK      draws them again over the scene, to tell their pixels from the ones that can get their shadows.
//   RELIEF_SOURCE    scene color -> brightness, with every pixel of the scene.
//   RELIEF           the previous one -> scene color, multiplied. Takes the brightness of the textures as their height and lights
//                    their bumps. The characters have none.
//   GI_SOURCE        scene color -> small buffer with the color of the surfaces, without the background.
//   GI_GATHER        small distances and the previous one -> smaller buffer (rgb: light that the surfaces around bounce on this one,
//                    a: its distance from the camera).
//   GI_BLUR          averages the 4x4 sample pattern of the previous pass, keeping depth edges.
//   GI_COMPOSITE     smaller buffer -> scene color, multiplied by it and added, keeping depth edges.
//   WATER            draws the water of the scene again over itself: waves, reflections, the sun and foam around what touches it.
//   DOF_SOURCE       scene color -> small buffer (rgb: color, a: how blurred it must be, from 0 to 1).
//   DOF_BLUR         gathers the blurred surfaces that reach each pixel.
//   DOF_COMPOSITE    small buffer -> scene color, only over what is out of focus.
//   BLOOM_EXTRACT    scene color -> small buffer, what is brighter than the threshold. The background and the fog count less.
//   BLOOM_BLUR       one direction of a separable gaussian.
//   BLOOM_COMPOSITE  small buffer -> scene color, screen blended. Also adds the wide halo to the narrow one.
//

#include "shared/rt64_post_effects.h"

[[vk::push_constant]] ConstantBuffer<PostEffectsCB> gConstants : register(b0);

Texture2D<float4> gInput : register(t1);
float4 loadInput(int2 p) { return gInput.Load(int3(p, 0)); }
void inputSize(out uint w, out uint h) { gInput.GetDimensions(w, h); }

#if defined(MULTISAMPLING)
Texture2DMS<float> gDepth : register(t2);
float loadDepth(int2 p) { return gDepth.Load(p, 0); }
void depthSize(out uint w, out uint h) { uint s; gDepth.GetDimensions(w, h, s); }
#else
Texture2D<float> gDepth : register(t2);
float loadDepth(int2 p) { return gDepth.Load(int3(p, 0)); }
void depthSize(out uint w, out uint h) { gDepth.GetDimensions(w, h); }
#endif

// The depth buffer still holds its clear value where only the background was drawn.
bool isBackground(float depth) {
    return depth >= 1.0f;
}

#if defined(GI_GATHER)
Texture2D<float4> gBounceSource : register(t3);
#elif defined(WATER)
Texture2D<float> gDistances : register(t3);
#else
Texture2D<float> gShadowMap : register(t3);
#endif
Texture2D<float> gShadowMask : register(t4);
SamplerState gNearestSampler : register(s5);
SamplerState gLinearSampler : register(s6);

// How much of the surface the game's fog still lets through.
float fogVisibility(float depth) {
    return 1.0f - saturate((max(depth * 2.0f - 1.0f, 0.0f) * gConstants.fogMul + gConstants.fogOffset) / 255.0f);
}

float viewDistance(float depth) {
    return gConstants.depthMul / (depth * 2.0f - 1.0f - gConstants.depthAdd);
}

// The small buffer at a pixel of the scene, smoothed. For the ones that don't need to keep depth edges.
float4 loadInputSmoothly(float2 pixel) {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const float2 src = pixel / float(gConstants.scale) - 0.5f;
    const int2 p = int2(floor(src));
    const float2 f = src - float2(p);
    const float4 top = lerp(loadInput(clamp(p, 0, maxP)), loadInput(clamp(p + int2(1, 0), 0, maxP)), f.x);
    const float4 bottom = lerp(loadInput(clamp(p + int2(0, 1), 0, maxP)), loadInput(clamp(p + 1, 0, maxP)), f.x);
    return lerp(top, bottom, f.y);
}

#if defined(AO_COMPOSITE) || defined(WATER)
float randomValue(int2 cell) {
    uint h = uint(cell.x) * 0x8DA6B343u + uint(cell.y) * 0xD8163841u;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    return float((h ^ (h >> 13)) & 0xFFFFu) / 65535.0f;
}

// Smooth noise from 0 to 1, and its slope.
float3 noiseAndSlope(float2 x) {
    const int2 cell = int2(floor(x));
    const float2 f = x - float2(cell);
    const float2 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    const float2 du = 30.0f * f * f * (f * (f - 2.0f) + 1.0f);
    const float a = randomValue(cell);
    const float b = randomValue(cell + int2(1, 0));
    const float c = randomValue(cell + int2(0, 1));
    const float d = randomValue(cell + int2(1, 1));
    const float k = a - b - c + d;
    return float3(a + (b - a) * u.x + (c - a) * u.y + k * u.x * u.y, du * (float2(b - a, c - a) + k * u.yx));
}

// Slope of the surface at a point of the water, in game units. The waves that are too small for the pixels are left out.
float2 waveSlope(float2 x, float pixelSize) {
    const float wavelengths[4] = { 310.0f, 125.0f, 54.0f, 23.0f };
    const float heights[4] = { 0.050f, 0.060f, 0.050f, 0.034f };
    const float2 speeds[4] = { float2(26.0f, 9.0f), float2(-15.0f, 17.0f), float2(9.0f, -15.0f), float2(-8.0f, -7.0f) };
    float2 slope = 0.0f;
    [unroll]
    for (int i = 0; i < 4; i++) {
        float2 turn;
        sincos(float(i) * 1.1f + 0.4f, turn.x, turn.y);
        const float2 turned = float2(x.x * turn.y - x.y * turn.x, x.x * turn.x + x.y * turn.y);
        const float2 g = noiseAndSlope((turned + speeds[i] * gConstants.time) / wavelengths[i]).yz;
        slope += float2(g.x * turn.y + g.y * turn.x, g.y * turn.y - g.x * turn.x) * (heights[i] * saturate(wavelengths[i] / (6.0f * pixelSize) - 0.5f));
    }

    return slope;
}
#endif

#if defined(AO_OCCLUSION) || defined(AO_COMPOSITE) || defined(GI_GATHER) || defined(RELIEF)
#if defined(AO_COMPOSITE)
float loadDistance(int2 p) {
    const float depth = loadDepth(p);
    return isBackground(depth) ? 0.0f : viewDistance(depth);
}
#else
float loadDistance(int2 p) { return abs(loadInput(p).r); }
#endif

float3 viewPosition(int2 p, float2 size) {
    // The background is as good as infinitely far.
    const float loaded = loadDistance(p);
    const float z = (loaded > 0.0f) ? loaded : 1e6f;
    const float2 ndc = ((float2(p) + 0.5f) / size) * 2.0f - 1.0f;
    return float3(ndc.x * (size.x / size.y), -ndc.y, 1.0f) * float3(z * gConstants.tanHalfFovY, z * gConstants.tanHalfFovY, z);
}

// How far a surface is from the plane that its next two pixels on one side are on (the inverse of the distance is linear on the screen).
float planeError(float z, float next, float afterNext) {
    return abs(2.0f / next - 1.0f / afterNext - 1.0f / z);
}

// Surface normal from the neighbors on the same plane on each axis, to avoid smearing across silhouettes. The closest in depth isn't
// always the one: where the ground meets a trunk, both are. The border of the screen only has a neighbor on one side.
float3 surfaceNormal(int2 p, float3 P, float2 size) {
    const int2 maxP = int2(size) - 1;
    const float3 Pr = viewPosition(min(p + int2(1, 0), maxP), size);
    const float3 Pl = viewPosition(max(p - int2(1, 0), 0), size);
    const float3 Pd = viewPosition(min(p + int2(0, 1), maxP), size);
    const float3 Pu = viewPosition(max(p - int2(0, 1), 0), size);
    const float right = planeError(P.z, Pr.z, viewPosition(min(p + int2(2, 0), maxP), size).z);
    const float left = planeError(P.z, Pl.z, viewPosition(max(p - int2(2, 0), 0), size).z);
    const float down = planeError(P.z, Pd.z, viewPosition(min(p + int2(0, 2), maxP), size).z);
    const float up = planeError(P.z, Pu.z, viewPosition(max(p - int2(0, 2), 0), size).z);
    const float3 dx = (p.x == 0) || ((p.x < maxP.x) && (right < left)) ? (Pr - P) : (P - Pl);
    const float3 dy = (p.y == 0) || ((p.y < maxP.y) && (down < up)) ? (Pd - P) : (P - Pu);
    const float3 N = normalize(cross(dy, dx));
    return (dot(N, P) > 0.0f) ? -N : N;
}

float surfaceVisibility(float z) {
    return fogVisibility((gConstants.depthMul / z + gConstants.depthAdd) * 0.5f + 0.5f);
}

#if defined(AO_OCCLUSION) || defined(AO_COMPOSITE)
// Shadows of the characters and objects. The maps hold the side of them that is farthest from the light: the light that gets to
// a surface was blocked by them if that side is nearer to the light than the surface.
static const float ShadowMaxDistance = 700.0f; // So nothing shows up on the floor below.
static const float ShadowMaxRadius = 5.0f; // Of the soft edge. Wider than an arm or a leg, it would dissolve them into spots.
static const float ShadowContact = 5.0f; // The feet can be a little below the ground.

// Water lets most of the light in, so there is less shadow on it than on the ground. What there is forms below the surface: the
// waves bend it and its edges are softer.
static const float WaterShadowStrength = 0.65f;
static const float WaterShadowDepth = 160.0f;
static const float WaterShadowRadius = 5.0f;

struct ShadowMapPoint {
    float2 texel;
    float depth;
    float texelSize;
    float fade;
    uint index;
};

// The sharpest map that covers a point. The dither, from 0 to 1, mixes the maps where one takes over from the other.
ShadowMapPoint findOnShadowMaps(float3 P, float dither) {
    const float3 L = gConstants.lightDirection;
    const float3 up = cross(L, gConstants.lightRight);
    ShadowMapPoint found = (ShadowMapPoint)(0);
    [unroll]
    for (uint i = 0; i < ShadowMapCount; i++) {
        const float extent = shadowMapExtent(i);
        const float3 fromCenter = P - shadowMapCenter(i, L, gConstants.lightRight, gConstants.shadowOrigin);
        const float2 uv = float2(dot(fromCenter, gConstants.lightRight), dot(fromCenter, up)) / extent;
        const float border = max(abs(uv.x), abs(uv.y));
        const bool last = (i == (ShadowMapCount - 1));
        if ((found.fade <= 0.0f) && (border < (last ? 0.98f : (0.8f + 0.12f * dither)))) {
            found.texel = float2(uv.x * 0.5f + 0.5f, 0.5f - uv.y * 0.5f) * float(ShadowMapSize);
            found.depth = -dot(fromCenter, L);
            found.texelSize = 2.0f * extent / float(ShadowMapSize);
            found.fade = last ? saturate((0.98f - border) / 0.2f) : 1.0f;
            found.index = i;
        }
    }

    return found;
}

// Distance to what blocks the light, in the 2x2 pixels of the map around a position.
float4 gatherBlockers(ShadowMapPoint found, float2 texel) {
    const float2 position = clamp(floor(texel - 0.5f) + 1.0f, 1.0f, float(ShadowMapSize) - 1.0f) + float2(float(found.index * ShadowMapSize), 0.0f);
    return found.depth - gShadowMap.Gather(gNearestSampler, position / float2(float(ShadowMapSize * ShadowMapCount), float(ShadowMapSize)));
}

bool4 blocksLight(float4 distances) {
    return and(distances > -ShadowContact, distances < ShadowMaxDistance);
}

float2 discSample(uint i, uint count, float rotation) {
    const float angle = float(i) * 2.399963f + rotation;
    return float2(cos(angle), sin(angle)) * sqrt((float(i) + 0.5f) / float(count));
}
#endif

#if defined(AO_OCCLUSION)
// True where the shadow of something may fall. Only those pixels are worth the full shadow.
bool nearShadow(float3 P, float3 N, float pixelsPerUnit, float dither) {
    if (dot(N, gConstants.lightDirection) <= 0.05f) {
        return false;
    }

    const ShadowMapPoint found = findOnShadowMaps(P, 0.0f);
    if (found.fade <= 0.0f) {
        return false;
    }

    const float radius = (ShadowMaxRadius + 2.0f / pixelsPerUnit) / found.texelSize + 2.0f;
    bool blocked = false;
    [unroll]
    for (uint i = 0; i < 12; i++) {
        blocked = blocked || any(blocksLight(gatherBlockers(found, found.texel + discSample(i, 12, dither * 6.2831853f) * radius)));
    }

    return blocked;
}

float ambientLight(int2 p, float3 P, float3 N, float2 size, float pixelsPerUnit, uint2 cell, float visibility) {
    // Spiral of samples over the radius at this distance, rotated in a 4x4 pattern that the blur averages out.
    const int2 maxP = int2(size) - 1;
    const int SampleCount = 16;
    const float discRadius = clamp(gConstants.radius * pixelsPerUnit, 2.0f, size.y * 0.08f);
    const float radius = min(gConstants.radius, discRadius / pixelsPerUnit); // Smaller up close, so faces stay clean.
    const uint index = cell.x * 4 + cell.y;
    const float rotation = float(index) * (6.2831853f / 16.0f);
    const float offset = (float((index * 7) & 15) + 0.5f) / 16.0f; // At the same distances in every pixel they would draw lines along the corners.

    // Flat and gently curved surfaces must not darken themselves: a sample counts when it is clearly above the plane.
    const float planeBias = 0.002f * P.z;
    const float angleBias = 0.4f; // Leaves out shallow folds, such as the ones in the faces.
    float occlusion = 0.0f;
    [unroll]
    for (int i = 0; i < SampleCount; i++) {
        const float t = (float(i) + offset) / float(SampleCount);
        const float angle = t * 7.0f * 6.2831853f + rotation;
        const int2 q = clamp(p + int2(round(float2(cos(angle), sin(angle)) * (t * discRadius))), 0, maxP);
        const float3 v = viewPosition(q, size) - P;
        const float vlen = max(length(v), 1e-2f);
        const float cosine = (dot(v, N) - planeBias) / vlen;
        occlusion += max(0.0f, cosine - angleBias) * saturate(1.0f - vlen / radius);
    }

    // Close to the camera the samples spread over a few large polygons and the result is mostly noise.
    const float closeFade = saturate((P.z - 0.5f * gConstants.radius) / (1.5f * gConstants.radius));
    const float strength = gConstants.strength * 4.0f * closeFade * visibility;
    const float darkness = strength * occlusion / float(SampleCount);
    return exp(-darkness / (1.0f + 0.4f * darkness)); // Deep corners stop short of black.
}
#endif
#endif

#if defined(AO_DEPTH) || defined(AO_CUTOUT)
// Depth of the scene at a pixel of the small buffer.
float loadSmallDepth(int2 p) {
    uint width, height;
    depthSize(width, height);
    const int scale = int(gConstants.scale);
    return loadDepth(min(p * scale + scale / 2, int2(width, height) - 1));
}
#endif

#if defined(AO_DEPTH)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    const float depth = loadSmallDepth(int2(pos.xy));
    return float4(isBackground(depth) ? 0.0f : viewDistance(depth), 0.0f, 0.0f, 1.0f);
}
#elif defined(AO_CUTOUT)
// Trees and bushes are flat pictures that cross each other. Occlusion would draw a dark stripe where they cross.
float4 PSMain(in float4 pos : SV_Position) : SV_TARGET {
    const float depth = loadSmallDepth(int2(pos.xy));
    const float z = viewDistance(depth);
    // Leaves out what is hidden and the transparent parts, where the scene shows something else.
    if (isBackground(depth) || (abs(viewDistance(pos.z) - z) > 0.02f * z)) {
        discard;
    }

    return float4(-z, 0.0f, 0.0f, 1.0f);
}
#elif defined(SHADOW_MAP)
float4 PSMain(in float4 pos : SV_Position, in float depth : TEXCOORD0) : SV_TARGET {
    // A caster that fades out leaves holes in the map. Smoothing the shadow averages them out.
    const uint pattern[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    const uint2 cell = uint2(pos.xy) & 3;
    if (gConstants.strength <= (float(pattern[cell.y * 4 + cell.x]) + 0.5f) / 16.0f) {
        discard;
    }

    return float4(depth, 0.0f, 0.0f, 1.0f);
}
#elif defined(SHADOW_MASK)
float4 PSMain(in float4 pos : SV_Position) : SV_TARGET {
    // Where something else covers the caster, the scene has another distance. The feet can be a little below the ground.
    const float caster = viewDistance(pos.z);
    const float z = viewDistance(loadDepth(int2(pos.xy)));
    if (abs(caster - z) > (0.5f * fwidth(caster) + 0.0004f * z + 0.05f)) {
        discard;
    }

    return gConstants.strength;
}
#elif defined(AO_OCCLUSION)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const float2 size = float2(width, height);
    const int2 p = int2(pos.xy);
    const float loaded = loadInput(p).r;
    const float3 P = viewPosition(p, size);
    const float3 N = surfaceNormal(p, P, size);
    const float pixelsPerUnit = size.y * 0.5f / (P.z * gConstants.tanHalfFovY);
    if (loaded <= 0.0f) {
        // Distance 0 tells the next passes to leave this pixel out. Cutouts stay clean but still darken what is around them.
        // The game also draws some of the ground as one, and the shadows fall on it.
        const bool ground = (loaded < 0.0f) && (gConstants.shadowStrength > 0.0f) && (dot(N, gConstants.worldUp) > 0.7f);
        return float4((ground && nearShadow(P, N, pixelsPerUnit, 0.0f)) ? -1.0f : 1.0f, -loaded, 0.0f, 1.0f);
    }

    const float visibility = surfaceVisibility(P.z);
    const uint2 cell = uint2(p) & 3;
    float light = 1.0f;
    if (gConstants.strength > 0.0f) {
        light *= ambientLight(p, P, N, size, pixelsPerUnit, cell, visibility);
    }

    if ((gConstants.shadowStrength > 0.0f) && (visibility > 0.0f) && nearShadow(P, N, pixelsPerUnit, (float(cell.x * 4 + cell.y) + 0.5f) / 16.0f)) {
        light = -light;
    }

    return float4(light, P.z, 0.0f, 1.0f);
}
#elif defined(RELIEF_SOURCE)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    return float4(sqrt(dot(saturate(loadInput(int2(pos.xy)).rgb), float3(0.2126f, 0.7152f, 0.0722f))), 0.0f, 0.0f, 1.0f);
}
#elif defined(RELIEF)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    const float BumpHeight = 8.0f; // From black to white, in game units.
    const float BumpSize = 1.5f;
    const float MaxSlope = 0.8f;
    uint width, height, sceneWidth, sceneHeight;
    inputSize(width, height);
    gShadowMap.GetDimensions(sceneWidth, sceneHeight);
    const float2 size = float2(width, height);
    const float2 sceneSize = float2(sceneWidth, sceneHeight);
    const int2 p = min(int2(pos.xy) / int(gConstants.scale), int2(size) - 1);
    if ((loadInput(p).r == 0.0f) || ((gConstants.shadowStrength > 0.0f) && (gShadowMask.Load(int3(int2(pos.xy), 0)) > 0.5f))) {
        discard;
    }

    // Far away the bumps are smaller than the pixels and would only sparkle.
    const float3 P = viewPosition(p, size);
    const float pixelsPerUnit = sceneSize.y * 0.5f / (P.z * gConstants.tanHalfFovY);
    const float visibility = saturate(1.5f * pixelsPerUnit - 0.5f) * surfaceVisibility(P.z);
    if (visibility <= 0.0f) {
        discard;
    }

    const float reach = clamp(BumpSize * pixelsPerUnit, 1.0f, 12.0f);
    const float right = gShadowMap.SampleLevel(gLinearSampler, (pos.xy + float2(reach, 0.0f)) / sceneSize, 0);
    const float left = gShadowMap.SampleLevel(gLinearSampler, (pos.xy - float2(reach, 0.0f)) / sceneSize, 0);
    const float down = gShadowMap.SampleLevel(gLinearSampler, (pos.xy + float2(0.0f, reach)) / sceneSize, 0);
    const float up = gShadowMap.SampleLevel(gLinearSampler, (pos.xy - float2(0.0f, reach)) / sceneSize, 0);

    // The plane of the surface tells how far apart those points are on it. Where another surface covers one there is no bump.
    const float3 N = surfaceNormal(p, P, size);
    const int step = max(int(ceil(reach / float(gConstants.scale))), 1);
    const int2 maxP = int2(size) - 1;
    const float3 around[4] = {
        viewPosition(min(p + int2(step, 0), maxP), size),
        viewPosition(max(p - int2(step, 0), 0), size),
        viewPosition(min(p + int2(0, step), maxP), size),
        viewPosition(max(p - int2(0, step), 0), size)
    };
    float flatness = 1.0f;
    [unroll]
    for (int i = 0; i < 4; i++) {
        flatness *= saturate(2.0f - abs(dot(around[i] - P, N)) / (0.5f + 0.001f * P.z));
    }

    const float unitsPerPixel = 1.0f / pixelsPerUnit;
    const float3 view = P / P.z;
    const float facing = min(dot(N, view), -0.15f);
    const float3 across = float3(2.0f * reach * unitsPerPixel, 0.0f, 0.0f);
    const float3 along = float3(0.0f, -2.0f * reach * unitsPerPixel, 0.0f);
    const float3 dx = across - view * (dot(across, N) / facing);
    const float3 dy = along - view * (dot(along, N) / facing);
    const float3 r1 = cross(dy, N);
    const float3 r2 = cross(N, dx);
    const float area = dot(dx, r1);
    float3 slope = (r1 * (right - left) + r2 * (down - up)) * (BumpHeight * sign(area) / max(abs(area), 1e-4f));
    slope *= min(1.0f, MaxSlope / max(length(slope), 1e-4f));

    const float3 bumped = normalize(N - slope);
    const float change = (dot(bumped, gConstants.lightDirection) - dot(N, gConstants.lightDirection)) * gConstants.strength * visibility * saturate(flatness);
    if (abs(change) < 0.004f) {
        discard;
    }

    return float4((0.5f * (1.0f + clamp(change, -0.4f, 0.4f))).xxx, 1.0f);
}
#elif defined(GI_GATHER)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const float2 size = float2(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int scale = int(gConstants.scale);
    const int2 p = min(int2(pos.xy) * scale + scale / 2, maxP);
    const float loaded = loadInput(p).r;
    if (loaded <= 0.0f) {
        // Cutouts and the background, the same as in the occlusion.
        return float4(0.0f, 0.0f, 0.0f, -loaded);
    }

    // Spiral of samples around the pixel. Each one is a small patch of surface that lights this one when it is above its plane.
    const float3 P = viewPosition(p, size);
    const float3 N = surfaceNormal(p, P, size);
    const float pixelsPerUnit = size.y * 0.5f / (P.z * gConstants.tanHalfFovY);
    const float discRadius = clamp(gConstants.radius * pixelsPerUnit, 4.0f, size.y * 0.4f);
    const float radius = discRadius / pixelsPerUnit;
    const uint2 cell = uint2(pos.xy) & 3;
    const uint index = cell.x * 4 + cell.y;
    const float rotation = float(index) * (6.2831853f / 16.0f);
    const float offset = (float((index * 7) & 15) + 0.5f) / 16.0f;
    uint sourceWidth, sourceHeight;
    gBounceSource.GetDimensions(sourceWidth, sourceHeight);
    const float2 toSource = float2(sourceWidth, sourceHeight) / size;
    const int SampleCount = 16;
    float3 sum = 0.0f;
    [unroll]
    for (int i = 0; i < SampleCount; i++) {
        const float t = (float(i) + offset) / float(SampleCount);
        const float angle = float(i) * 2.399963f + rotation;
        const int2 q = p + int2(round(float2(cos(angle), sin(angle)) * (t * discRadius)));
        if (all(q >= 0) && all(q <= maxP)) {
            const float3 v = viewPosition(q, size) - P;
            const float vlen = max(length(v), 1e-2f);
            const float cosine = saturate((dot(v, N) - 0.002f * P.z) / vlen - 0.1f);
            sum += gBounceSource.Load(int3(int2((float2(q) + 0.5f) * toSource), 0)).rgb * (cosine * saturate(1.0f - vlen / radius));
        }
    }

    // Never as much as the light the surface already had, so faces and light walls don't burn out.
    const float3 light = sum * (gConstants.strength / float(SampleCount));
    return float4(light * (surfaceVisibility(P.z) / (1.0f + 1.5f * max(light.r, max(light.g, light.b)))), P.z);
}
#elif defined(GI_BLUR)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int2 p = int2(pos.xy);
    const float4 center = loadInput(p);
    if (center.a <= 0.0f) {
        return center;
    }

    float3 sum = 0.0f;
    float weightSum = 0.0f;
    [unroll]
    for (int y = -2; y <= 2; y++) {
        [unroll]
        for (int x = -2; x <= 2; x++) {
            const float box = ((abs(x) == 2) ? 0.5f : 1.0f) * ((abs(y) == 2) ? 0.5f : 1.0f);
            const float4 s = loadInput(clamp(p + int2(x, y) * int(gConstants.scale), 0, maxP));
            const float w = box * saturate(1.0f - abs(s.a - center.a) / (0.06f * center.a));
            sum += s.rgb * w;
            weightSum += w;
        }
    }

    return float4(sum / weightSum, center.a);
}
#elif defined(AO_BLUR)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int2 p = int2(pos.xy);
    const float2 center = loadInput(p).rg;
    if (center.g <= 0.0f) {
        return float4(center, 0.0f, 1.0f);
    }

    // The inverse of the distance changes evenly over a flat surface. The samples that are where this surface would be belong to it,
    // even on the ground or a wall seen from the side, and what is around a corner doesn't.
    const float inverse = 1.0f / center.g;
    const float right = 1.0f / max(loadInput(min(p + int2(1, 0), maxP)).g, 1e-3f) - inverse;
    const float left = inverse - 1.0f / max(loadInput(max(p - int2(1, 0), 0)).g, 1e-3f);
    const float down = 1.0f / max(loadInput(min(p + int2(0, 1), maxP)).g, 1e-3f) - inverse;
    const float above = inverse - 1.0f / max(loadInput(max(p - int2(0, 1), 0)).g, 1e-3f);
    const float2 gradient = float2((abs(right) < abs(left)) ? right : left, (abs(down) < abs(above)) ? down : above);

    // Four pixels wide with half of each border, so every rotation of the pattern weighs the same. The second pass does it again
    // with the pixels of every fourth one, which smooths out what is left of the pattern.
    const int stride = int(gConstants.directionX);
    float sum = 0.0f;
    float weightSum = 0.0f;
    bool shadowNear = (stride > 1) && (loadInput(p).r < 0.0f);
    [unroll]
    for (int y = -2; y <= 2; y++) {
        [unroll]
        for (int x = -2; x <= 2; x++) {
            const float box = ((abs(x) == 2) ? 0.5f : 1.0f) * ((abs(y) == 2) ? 0.5f : 1.0f);
            const int2 q = clamp(p + int2(x, y) * stride, 0, maxP);
            const float2 s = loadInput(q).rg;
            const float expected = max(inverse + dot(gradient, float2(q - p)), 0.1f * inverse);
            const float w = box * saturate(1.0f - abs(s.g * expected - 1.0f) / 0.02f);
            sum += abs(s.r) * w;
            weightSum += w;
            shadowNear = shadowNear || ((stride == 1) && (s.r < 0.0f));
        }
    }

    return float4(sum / weightSum * (shadowNear ? -1.0f : 1.0f), center.g, 0.0f, 1.0f);
}
#elif defined(AO_COMPOSITE) || defined(GI_COMPOSITE)
#if defined(AO_COMPOSITE)
// Light and distance from the camera. A negative light is looked at more closely, because a shadow may fall there.
float4 loadLight(int2 p) { return loadInput(p).rrrg; }
bool looksTheSame(float3 light) { return light.r > 0.998f; }

bool castsShadow(int2 p) {
    return gShadowMask.Load(int3(p, 0)) > (1.5f * ShadowMaskWater);
}

bool isWater(int2 p) {
    const float mask = gShadowMask.Load(int3(p, 0));
    return (mask > (0.5f * ShadowMaskWater)) && !castsShadow(p);
}

// How directly the light hits a surface that can get a shadow, from 0 to 1. The ones that cast them can't.
float shadowFacing(int2 p, float3 N) {
    return castsShadow(p) ? 0.0f : smoothstep(0.05f, 0.3f, dot(N, gConstants.lightDirection));
}

float planeDistance(float2 position, float2 size, float3 P, float3 N) {
    const float2 ndc = (position / size) * 2.0f - 1.0f;
    const float3 ray = float3(ndc.x * (size.x / size.y) * gConstants.tanHalfFovY, -ndc.y * gConstants.tanHalfFovY, 1.0f);
    return dot(P, N) / dot(ray, N);
}

// The samples of a pixel that are on the plane of a surface.
uint samplesOnPlane(int2 p, float2 size, float3 P, float3 N) {
    const float2 center = float2(p) + 0.5f;
    const float expected = planeDistance(center, size, P, N);
    const float2 slope = float2(planeDistance(center + float2(1.0f, 0.0f), size, P, N), planeDistance(center + float2(0.0f, 1.0f), size, P, N)) - expected;
    const float tolerance = 0.1f * (abs(slope.x) + abs(slope.y)) + 0.0005f * expected;
#if defined(MULTISAMPLING)
    uint width, height, count;
    gDepth.GetDimensions(width, height, count);
    uint samples = 0;
    const float scale = (count == 2) ? -0.5f : 0.5f; // From the standard positions to the ones of generateMultisamplingPattern.
    [loop]
    for (uint i = 0; i < count; i++) {
        const float z = viewDistance(gDepth.Load(p, i)); // The plane was found with the first one of every pixel.
        samples |= (abs(z - expected - dot(slope, gDepth.GetSamplePosition(i) - gDepth.GetSamplePosition(0)) * scale) < tolerance) ? (1U << i) : 0U;
    }

    return samples;
#else
    return (abs(viewDistance(loadDepth(p)) - expected) < tolerance) ? 1U : 0U;
#endif
}

// How much of the light is blocked, from 0 to 1, and the samples of the pixel where it is. Next to what casts a shadow, a pixel
// can hold some of it and some of the ground: only the ground gets darker.
float castShadow(int2 p, inout uint samples) {
    uint width, height;
    depthSize(width, height);
    const float2 size = float2(width, height);
    float3 P = viewPosition(p, size);
    float3 N = surfaceNormal(p, P, size);
    float facing = shadowFacing(p, N);
    const bool caster = castsShadow(p);
    bool casterNear = caster;
    const int2 around[4] = { int2(0, 1), int2(1, 0), int2(-1, 0), int2(0, -1) };
    [loop]
    for (uint n = 0; n < 4; n++) {
        const int2 q = clamp(p + around[n], 0, int2(size) - 1);
        casterNear = casterNear || castsShadow(q);
        if (caster && (facing <= 0.0f)) {
            P = viewPosition(q, size);
            N = surfaceNormal(q, P, size);
            facing = shadowFacing(q, N);
        }
    }

    if (casterNear && (facing > 0.0f)) {
        samples = samplesOnPlane(p, size, P, N);
        if (samples == 0) {
            return 0.0f;
        }
    }

    const bool water = isWater(p);
    if (water) {
        const float3 front = cross(gConstants.worldUp, gConstants.lightRight);
        const float2 x = float2(dot(P, gConstants.lightRight), dot(P, cross(gConstants.lightDirection, gConstants.lightRight))) + gConstants.shadowOrigin;
        const float2 slope = waveSlope(x, 2.0f * P.z * gConstants.tanHalfFovY / (size.y * sqrt(max(-dot(normalize(P), gConstants.worldUp), 0.02f))));
        P += (gConstants.lightRight * slope.x + front * slope.y) * WaterShadowDepth;
    }

    const float noise = frac(52.9829189f * frac(dot(float2(p), float2(0.06711056f, 0.00583715f))));
    const ShadowMapPoint found = findOnShadowMaps(P, noise);
    if ((facing <= 0.0f) || (found.fade <= 0.0f)) {
        return 0.0f;
    }

    // The farther the caster, the softer its shadow. The first samples find out how far it is.
    const uint SearchCount = 12;
    const float softest = water ? WaterShadowRadius : ShadowMaxRadius;
    const float searchRadius = max(softest / found.texelSize, 2.0f);
    float distanceSum = 0.0f;
    float blockers = 0.0f;
    [unroll]
    for (uint i = 0; i < SearchCount; i++) {
        const float4 distances = gatherBlockers(found, found.texel + discSample(i, SearchCount, noise * 6.2831853f) * searchRadius);
        const float4 blocked = float4(blocksLight(distances));
        distanceSum += dot(max(distances, 0.0f), blocked);
        blockers += dot(blocked, 1.0f);
    }

    if (blockers <= 0.0f) {
        return 0.0f;
    }

    const float distance = distanceSum / blockers;
    const float strength = (water ? WaterShadowStrength : 1.0f) * facing * found.fade * saturate((ShadowMaxDistance - distance) / (0.5f * ShadowMaxDistance));
    const uint SampleCount = 24;
    const float radius = max((water ? softest : min(distance * 0.016f, softest)) / found.texelSize, 1.5f);
    float shadow = 0.0f;
    [unroll]
    for (uint j = 0; j < SampleCount; j++) {
        const float2 texel = found.texel + discSample(j, SampleCount, noise * 6.2831853f) * radius;
        const float2 f = frac(texel - 0.5f);
        const float4 blocked = float4(blocksLight(gatherBlockers(found, texel)));
        shadow += lerp(lerp(blocked.w, blocked.z, f.x), lerp(blocked.x, blocked.y, f.x), f.y);
    }

    return strength * shadow / float(SampleCount);
}

// Round lumps with creases between them, from -0.3 to 1. 1 is the bottom of a crease.
float cloudLumps(float2 x) {
    return max(1.0f - 2.0f * abs(2.0f * noiseAndSlope(x).x - 1.0f), -0.3f);
}

// How much of the light the clouds that drift over the scene block, from 0 to 1. They are a flat pattern that the light carries down:
// a grid where most of the cells hold a cloud, made of a row of round puffs that are bigger in the middle.
float cloudShadow(float3 P) {
    const float CloudCell = 2200.0f; // In game units.
    const float3 up = cross(gConstants.lightDirection, gConstants.lightRight);
    const float2 x = (float2(dot(P, gConstants.lightRight), dot(P, up)) + gConstants.shadowOrigin) / CloudCell + gConstants.time * float2(0.037f, 0.0135f);
    const int2 base = int2(floor(x - 0.5f));
    float outside = 1.0f; // Distance to the closest cloud, negative inside.
    [unroll]
    for (int i = 0; i < 4; i++) {
        const int2 cell = base + int2(i & 1, i >> 1);
        const float size = 0.65f + 0.4f * randomValue(cell + int2(211, 0));
        const float tilt = 0.9f * (randomValue(cell + int2(0, 211)) - 0.5f);
        const float2 center = float2(cell) + 0.5f + 0.5f * (float2(randomValue(cell + int2(307, 0)), randomValue(cell + int2(0, 307))) - 0.5f);
        const bool empty = (randomValue(cell) > 0.75f);
        [unroll]
        for (int k = 0; k < 5; k++) {
            const float along = float(k - 2) * 0.5f;
            const float2 r = float2(randomValue(cell + int2(401, 13 * k)), randomValue(cell + int2(13 * k, 401))) - 0.5f;
            const float2 puff = float2(0.3f * along, 0.3f * along * tilt + 0.16f * r.x);
            const float radius = 0.19f - 0.09f * along * along + 0.1f * r.y;
            outside = min(outside, empty ? 1.0f : (length(x - center - puff * size) - radius * size));
        }
    }

    outside += 0.05f * cloudLumps(7.0f * x + 3.0f) + 0.02f * cloudLumps(17.0f * x + 40.0f);
    return smoothstep(0.018f, -0.018f, outside);
}
#else
float4 loadLight(int2 p) { return loadInput(p); }
bool looksTheSame(float3 light) { return max(light.r, max(light.g, light.b)) < 0.004f; }
#endif

#if defined(AO_COMPOSITE) && defined(MULTISAMPLING)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0, out uint coverage : SV_Coverage) : SV_TARGET {
    coverage = 0xFFFFFFFFU;
#else
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
#endif
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const float2 src = pos.xy / float(gConstants.scale) - 0.5f;
    const int2 base = int2(floor(src));
    const float2 f = src - float2(base);
    float4 s[4] = {
        loadLight(clamp(base, 0, maxP)),
        loadLight(clamp(base + int2(1, 0), 0, maxP)),
        loadLight(clamp(base + int2(0, 1), 0, maxP)),
        loadLight(clamp(base + int2(1, 1), 0, maxP))
    };

#if defined(AO_COMPOSITE)
    const bool cloudsUsed = (gConstants.backgroundWeight > 0.0f);
    // The waves can take a shadow farther than the small buffer looks for it.
    const bool shadowNear = (min(min(s[0].r, s[1].r), min(s[2].r, s[3].r)) < 0.0f) || ((gConstants.shadowStrength > 0.0f) && isWater(int2(pos.xy)));
    [unroll]
    for (int n = 0; n < 4; n++) {
        s[n].rgb = abs(s[n].rgb);
    }
#else
    const bool cloudsUsed = false;
    const bool shadowNear = false;
#endif

    // Reading the depth and blending are the expensive parts with MSAA, so pixels that would look the same are skipped.
    if (!cloudsUsed && !shadowNear && looksTheSame(s[0].rgb) && looksTheSame(s[1].rgb) && looksTheSame(s[2].rgb) && looksTheSame(s[3].rgb)) {
        discard;
    }

    const float depth = loadDepth(int2(pos.xy));
    if (isBackground(depth)) {
        discard;
    }

    const float z = viewDistance(depth);
    float3 sum = 0.0f;
    float weightSum = 0.0f;
    float3 nearest = s[0].rgb;
    float nearestDistance = 1e10f;
    [unroll]
    for (int i = 0; i < 4; i++) {
        const float dz = (s[i].a > 0.0f) ? abs(s[i].a - z) : 1e9f;
        const float w = ((i & 1) ? f.x : (1.0f - f.x)) * ((i >> 1) ? f.y : (1.0f - f.y)) * saturate(1.0f - dz / (0.04f * z));
        sum += s[i].rgb * w;
        weightSum += w;
        if (dz < nearestDistance) {
            nearestDistance = dz;
            nearest = s[i].rgb;
        }
    }

    // Surfaces too thin for the small buffer take the pixel closest in depth.
    float3 light = (weightSum > 1e-3f) ? (sum / weightSum) : nearest;
#if defined(AO_COMPOSITE)
    float shadow = 0.0f;
    if (shadowNear) {
        // Occlusion counts less in the shadow, so the two together don't turn black.
        uint samples = 0xFFFFFFFFU;
        shadow = castShadow(int2(pos.xy), samples) * fogVisibility(depth);
#   if defined(MULTISAMPLING)
        coverage = (shadow > 0.0f) ? samples : coverage;
#   endif
        light = lerp(light, 1.0f, 0.6f * shadow) * (1.0f - shadow * gConstants.shadowStrength);
    }

    if (cloudsUsed) {
        // The light that something else blocks already doesn't get any darker.
        uint sceneWidth, sceneHeight;
        depthSize(sceneWidth, sceneHeight);
        const float2 sceneSize = float2(sceneWidth, sceneHeight);
        const float3 P = viewPosition(int2(pos.xy), sceneSize);
        const float mask = gShadowMask.Load(int3(int2(pos.xy), 0));
        const bool onCharacter = (mask > 0.5f);
        float clouds = (onCharacter || (mask < 0.5f * ShadowMaskCloudless)) ? cloudShadow(P) * fogVisibility(depth) : 0.0f;
        if ((clouds > 0.0f) && !onCharacter) {
            // On walls and trees the pattern would stretch into stripes that slide sideways.
            clouds *= smoothstep(0.35f, 0.75f, dot(surfaceNormal(int2(pos.xy), P, sceneSize), gConstants.worldUp));
        }

        light *= 1.0f - (1.0f - shadow) * clouds * gConstants.backgroundWeight;
    }
#endif

    if (looksTheSame(light)) {
        discard;
    }

    return float4(light, 1.0f);
}
#elif defined(WATER)
float aspectRatio() {
    return float(gConstants.directionX) / float(gConstants.directionY);
}

float2 toScreen(float3 P) {
    return P.xy / (P.z * gConstants.tanHalfFovY * float2(aspectRatio(), -1.0f)) * 0.5f + 0.5f;
}

// Distance from the camera to the surface at a point of the screen. The background is as good as infinitely far.
float sceneDistance(float2 uv) {
    const float distance = abs(gDistances.SampleLevel(gNearestSampler, uv, 0.0f));
    return (distance > 0.0f) ? distance : 1e6f;
}

// From a point to the surface at a point of the screen.
float3 toSceneSurface(float3 P, float2 uv) {
    const float2 ndc = uv * 2.0f - 1.0f;
    return float3(ndc.x * aspectRatio() * gConstants.tanHalfFovY, -ndc.y * gConstants.tanHalfFovY, 1.0f) * sceneDistance(uv) - P;
}

float3 sceneColor(float2 uv) {
    return gInput.SampleLevel(gLinearSampler, uv, 0.0f).rgb;
}

// What a ray from the water finds on the screen (rgb), and how much of it is known (a).
float4 reflectedColor(float3 P, float3 R, float noise) {
    const int StepCount = 32;
    float stepSize = 5.0f + 0.004f * P.z;
    float traveled = stepSize * noise;
    float4 hit = 0.0f;
    [loop]
    for (int i = 0; i < StepCount; i++) {
        traveled += stepSize;
        const float3 Q = P + R * traveled;
        const float2 uv = toScreen(Q);
        if ((Q.z < 1.0f) || any(uv != saturate(uv))) {
            break;
        }

        const float behind = Q.z - sceneDistance(uv);
        // A ray that leaves at a low angle is so close to the water that it would find the water itself.
        if ((behind > 0.0f) && (behind < (2.0f * stepSize + 30.0f)) && (dot(toSceneSurface(P, uv), gConstants.worldUp) > (1.0f + 0.0015f * Q.z))) {
            // Finds where it went through the surface.
            float low = traveled - stepSize;
            float high = traveled;
            [unroll]
            for (int j = 0; j < 5; j++) {
                const float middle = (low + high) * 0.5f;
                const float3 M = P + R * middle;
                if (M.z > sceneDistance(toScreen(M))) {
                    high = middle;
                }
                else {
                    low = middle;
                }
            }

            // Fades out at the borders of the screen, where there is nothing to find.
            const float2 found = toScreen(P + R * high);
            const float2 border = saturate(min(found, 1.0f - found) * float2(10.0f, 8.0f));
            hit = float4(sceneColor(found), border.x * border.y);
            break;
        }

        stepSize *= 1.17f;
    }

    // The sky, or the closest thing to it that is on the screen: whatever is farther away than the water.
    const float2 beyond = toScreen(float3(R.xy, max(R.z, 0.05f)) * 1e5f + P);
    float4 sky = 0.0f;
    [unroll]
    for (int k = -2; k <= 2; k++) {
        const float2 uv = clamp(beyond + float2(float(k) * 0.03f, 0.0f), 0.01f, 0.99f);
        const float w = saturate(20.0f * sceneDistance(uv) / P.z - 19.0f) / float(1 + abs(k));
        sky += float4(sceneColor(uv), 1.0f) * w;
    }

    const float skyKnown = saturate(sky.a);
    return float4(lerp(sky.rgb / max(sky.a, 1e-3f), hit.rgb, hit.a), lerp(skyKnown, 1.0f, hit.a));
}

// From 0 to 1, how close the water is to something that comes out of it.
float shoreCloseness(float3 P) {
    const float3 U = gConstants.worldUp;
    const float3 side = normalize(cross(U, float3(0.0f, 0.0f, 1.0f)));
    const float3 front = cross(side, U);
    const int DirectionCount = 12;
    const float reaches[4] = { 7.0f, 17.0f, 32.0f, 55.0f };
    float closest = reaches[3];
    [unroll]
    for (int i = 0; i < DirectionCount; i++) {
        float2 direction;
        sincos(float(i) * (6.2831853f / float(DirectionCount)), direction.y, direction.x);
        [unroll]
        for (int j = 0; j < 4; j++) {
            const float2 uv = toScreen(P + (side * direction.x + front * direction.y) * reaches[j]);
            const float3 toSurface = toSceneSurface(P, uv);
            const float height = dot(toSurface, U);
            if ((height > 3.0f) && (height < 200.0f)) {
                closest = min(closest, length(toSurface - U * height));
            }
        }
    }

    return 1.0f - closest / reaches[3];
}

float4 PSMain(in float4 pos : SV_Position, in float distance : TEXCOORD0) : SV_TARGET {
    const float2 size = float2(gConstants.directionX, gConstants.directionY);
    const float2 ndc = pos.xy / size * 2.0f - 1.0f;
    const float3 P = float3(ndc.x * aspectRatio() * gConstants.tanHalfFovY, -ndc.y * gConstants.tanHalfFovY, 1.0f) * distance;
    const float3 V = -normalize(P);
    const float3 U = gConstants.worldUp;
    const float3 L = gConstants.lightDirection;

    // The same picture can be on something that isn't flat, such as a waterfall.
    const float flatness = abs(dot(normalize(cross(ddx(P), ddy(P))), U));
    const float facing = dot(U, V);
    if ((flatness < 0.97f) || (facing <= 0.0f)) {
        discard;
    }

    // Horizontal axes that stay put in the world.
    const float3 A = normalize(L - U * dot(L, U));
    const float3 B = cross(U, A);
    const float2 x = float2(dot(P, A), dot(P, B)) + gConstants.shadowOrigin;
    const float pixelSize = 2.0f * distance * gConstants.tanHalfFovY / (size.y * sqrt(max(facing, 0.02f)));
    const float2 slope = waveSlope(x, pixelSize);
    const float3 N = normalize(U - A * slope.x - B * slope.y);

    // Seen at a low angle the waves hide each other, so the reflection moves less.
    const float calm = saturate(facing * 2.5f) * 0.55f + 0.05f;
    float3 R = reflect(-V, normalize(U - (A * slope.x + B * slope.y) * calm));
    R = normalize(R + U * max(0.02f - dot(R, U), 0.0f));
    const float noise = frac(52.9829189f * frac(dot(floor(pos.xy), float2(0.06711056f, 0.00583715f))));
    const float4 reflected = reflectedColor(P, R, noise);
    const float grazing = 1.0f - saturate(dot(N, V));
    const float mirror = reflected.a * gConstants.strength * (0.08f + 0.72f * grazing * grazing * grazing);
    float4 result = float4(reflected.rgb * mirror, mirror);

    // The sides of the waves that face the sun are lighter.
    const float relief = (dot(N, L) - dot(U, L)) * gConstants.strength * 0.7f;
    result *= 1.0f - saturate(-relief);
    result.a = 1.0f - (1.0f - mirror) * (1.0f - saturate(-relief));
    result.rgb += saturate(relief) * 0.6f;

    // The sun on the waves.
    const float sun = saturate(dot(reflect(-V, N), L));
    result.rgb += float3(1.0f, 0.95f, 0.82f) * (gConstants.shadowStrength * (0.9f * pow(sun, 220.0f) + 0.12f * pow(sun, 18.0f)));

    // Foam where something touches the water, broken up by moving noise.
    float closeness = 0.0f;
    if (pixelSize < 3.0f) {
        closeness = shoreCloseness(P) * saturate(3.0f - pixelSize);
    }

    const float pattern = noiseAndSlope((x + float2(6.0f, -4.0f) * gConstants.time) / 17.0f).x * 0.6f + noiseAndSlope((x - float2(5.0f, 7.0f) * gConstants.time) / 8.0f).x * 0.4f;
    const float foam = smoothstep(0.0f, 0.25f, closeness * 1.2f + pattern * 0.5f - 0.78f) * 0.6f * gConstants.strength;
    const float light = saturate(dot(sceneColor(pos.xy / size), float3(0.3f, 0.6f, 0.1f)) * 2.2f); // Dark places have darker foam.
    result = lerp(result, float4(float3(0.92f, 0.96f, 1.0f) * light, 1.0f), foam);
    return result * fogVisibility((gConstants.depthMul / distance + gConstants.depthAdd) * 0.5f + 0.5f);
}
#elif defined(DOF_SOURCE) || defined(DOF_BLUR) || defined(DOF_COMPOSITE)
// The blur that reaches half a pixel of the scene. Anything below it is in focus.
float visibleBlur() {
    return 0.5f / (gConstants.radius * float(gConstants.scale));
}

#if defined(DOF_SOURCE) || defined(DOF_COMPOSITE)
// How blurred the scene is at a depth, from 0 to 1. Only what is behind the focus gets blurred, more the farther it is.
// The sky gets less, because its clouds are the only detail that many shots have.
float blurAmount(float depth) {
    const float SkyBlur = 0.5f;
    return gConstants.strength * (isBackground(depth) ? SkyBlur : saturate(1.0f - gConstants.focusDistance / max(viewDistance(depth), 1.0f)));
}
#endif

#if defined(DOF_SOURCE)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int scale = int(gConstants.scale);
    const int2 base = int2(pos.xy) * scale;
    // What is in focus must not leave its color in what is behind it.
    float4 sum = 0.0f;
    float weightSum = 0.0f;
    [unroll]
    for (int i = 0; i < 4; i++) {
        const int2 p = min(base + int2(((i & 1) * 2 + 1) * scale / 4, ((i >> 1) * 2 + 1) * scale / 4), maxP);
        const float blur = blurAmount(loadDepth(p));
        const float w = saturate(blur / visibleBlur()) + 1e-3f;
        sum += float4(loadInput(p).rgb, blur) * w;
        weightSum += w;
    }

    return sum / weightSum;
}
#elif defined(DOF_BLUR)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int2 p = int2(pos.xy);
    const float4 center = loadInput(p);
    const float visible = visibleBlur();
    // In focus, the result only matters next to a silhouette, where it takes the color of what is behind.
    if (center.a <= visible) {
        float near = 0.0f;
        [unroll]
        for (int n = 0; n < 8; n++) {
            const int k = (n < 4) ? n : (n + 1);
            near = max(near, loadInput(clamp(p + int2(k % 3, k / 3) - 1, 0, maxP)).a);
        }

        if (near <= visible) {
            return center;
        }
    }

    const float limit = (center.a > visible) ? center.a : 1.0f;
    const float disc = min(limit * gConstants.radius + 1.0f, gConstants.radius); // Nothing reaches this pixel from farther away.
    const int SampleCount = int(clamp(disc * disc * 4.0f, 12.0f, 48.0f)); // A small disc has few pixels to take.
    float3 sum = center.rgb * (center.a + 1e-3f);
    float weightSum = center.a + 1e-3f;
    [loop]
    for (int i = 0; i < SampleCount; i++) {
        const float r = sqrt((float(i) + 0.5f) / float(SampleCount)) * disc;
        const float angle = float(i) * 2.399963f;
        const float4 s = loadInput(clamp(p + int2(round(float2(cos(angle), sin(angle)) * r)), 0, maxP));
        // Surfaces reach as far as they are blurred, but the ones behind don't spread over a sharper one or outweigh it.
        const float reach = min(s.a, limit);
        const float w = reach * saturate(reach * gConstants.radius - r + 1.0f);
        sum += s.rgb * w;
        weightSum += w;
    }

    return float4(sum / weightSum, center.a);
}
#else
#if defined(MULTISAMPLING)
// Only the samples that are out of focus are drawn, so the silhouettes of the characters stay smooth.
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0, out uint coverage : SV_Coverage) : SV_TARGET {
    uint width, height, sampleCount;
    gDepth.GetDimensions(width, height, sampleCount);
    const float visible = visibleBlur();
    float blur = 0.0f;
    coverage = 0;
    for (uint i = 0; i < sampleCount; i++) {
        const float sampleBlur = blurAmount(gDepth.Load(int2(pos.xy), i));
        if (sampleBlur > visible) {
            blur = max(blur, sampleBlur);
            coverage |= 1u << i;
        }
    }

    if (coverage == 0) {
        discard;
    }
#else
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    const float visible = visibleBlur();
    const float blur = blurAmount(loadDepth(int2(pos.xy)));
    if (blur <= visible) {
        discard;
    }
#endif

    // The small buffer can be blurrier than the scene already, so it comes in little by little.
    return float4(loadInputSmoothly(pos.xy).rgb, saturate((blur - visible) / (visible * float(gConstants.scale))));
}
#endif
#elif defined(BLOOM_EXTRACT) || defined(GI_SOURCE)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int scale = int(gConstants.scale);
    const int2 base = int2(pos.xy) * scale;
    float3 sum = 0.0f;
    float weightSum = 0.0f;
    [unroll]
    for (int y = 0; y < 4; y++) {
        [unroll]
        for (int x = 0; x < 4; x++) {
            const int2 p = min(base + int2(((x * 2 + 1) * scale) / 8, ((y * 2 + 1) * scale) / 8), maxP);
            const float depth = loadDepth(p);
#if defined(GI_SOURCE)
            const float w = isBackground(depth) ? 0.0f : 1.0f;
#else
            const float w = isBackground(depth) ? gConstants.backgroundWeight : lerp(gConstants.backgroundWeight, 1.0f, fogVisibility(depth));
#endif
            sum += loadInput(p).rgb * w;
            weightSum += w;
        }
    }

#if defined(GI_SOURCE)
    // Stronger than the real color, so the tint is noticeable on surfaces that have a color of their own.
    const float3 color = sum / max(weightSum, 1.0f);
    const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    return float4(max(lerp(luminance, color, 1.6f), 0.0f), 1.0f);
#else
    const float3 color = sum / 16.0f;
    // Half of it is luminance, so lights and shots of any color glow but surfaces in plain saturated colors don't.
    const float brightness = (max(color.r, max(color.g, color.b)) + dot(color, float3(0.2126f, 0.7152f, 0.0722f))) * 0.5f;
    // Comes in slowly from the threshold on, so the middle tones glow a little and the lights glow in full.
    return float4(color * smoothstep(gConstants.threshold, 1.0f, brightness), 1.0f);
#endif
}
#elif defined(BLOOM_BLUR)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int scale = int(gConstants.scale);
    const int2 p = min(int2(pos.xy) * scale + scale / 2, maxP);
    const int2 dir = int2(gConstants.directionX, gConstants.directionY) * scale;
    const int taps = int(ceil(gConstants.sigma * 3.0f));
    const float k = -0.5f / (gConstants.sigma * gConstants.sigma);
    float3 sum = loadInput(p).rgb;
    float weightSum = 1.0f;
    for (int i = 1; i <= taps; i++) {
        const float w = exp(float(i * i) * k);
        sum += (loadInput(min(p + dir * i, maxP)).rgb + loadInput(max(p - dir * i, 0)).rgb) * w;
        weightSum += 2.0f * w;
    }

    return float4(sum / weightSum, 1.0f);
}
#elif defined(BLOOM_COMPOSITE)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    const float3 glow = loadInputSmoothly(pos.xy).rgb * gConstants.strength;
    // Same as in the occlusion: pixels that would look the same are skipped.
    if (max(glow.r, max(glow.g, glow.b)) < 0.002f) {
        discard;
    }

    return float4(glow, 0.0f);
}
#endif
