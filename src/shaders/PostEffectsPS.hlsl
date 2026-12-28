//
// RT64
//
// Ambient occlusion and bloom, drawn as full-screen triangles between the 3D scene and the HUD (rt64_post_effects.cpp).
// Based on SsaoPS.hlsl and BloomPS.hlsl by VibinToast (https://github.com/VibinToast/rt64, commit 84770a7, MIT License).
//
//   AO_DEPTH         scene depth -> small buffer with the distance from the camera, 0 for the background.
//   AO_CUTOUT        draws the cutouts again over the previous one, to turn their distances negative.
//   AO_OCCLUSION     small distances -> small buffer (r: light that reaches the surface, g: its distance from the camera).
//   AO_BLUR          averages the 4x4 sample pattern of the previous pass, keeping depth edges.
//   AO_COMPOSITE     small buffer -> scene color, multiplied, keeping depth edges.
//   BLOOM_EXTRACT    scene color -> small buffer, only what is brighter than the threshold. The background and the fog are left out.
//   BLOOM_BLUR       one direction of a separable gaussian.
//   BLOOM_COMPOSITE  small buffer -> scene color, screen blended.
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

// How much of the surface the game's fog still lets through.
float fogVisibility(float depth) {
    return 1.0f - saturate((max(depth * 2.0f - 1.0f, 0.0f) * gConstants.fogMul + gConstants.fogOffset) / 255.0f);
}

float viewDistance(float depth) {
    return gConstants.depthMul / (depth * 2.0f - 1.0f - gConstants.depthAdd);
}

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
#elif defined(AO_OCCLUSION)
float3 viewPosition(int2 p, float2 size) {
    // The background is as good as infinitely far.
    const float loaded = abs(loadInput(p).r);
    const float z = (loaded > 0.0f) ? loaded : 1e6f;
    const float2 ndc = ((float2(p) + 0.5f) / size) * 2.0f - 1.0f;
    return float3(ndc.x * (size.x / size.y), -ndc.y, 1.0f) * float3(z * gConstants.tanHalfFovY, z * gConstants.tanHalfFovY, z);
}

float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const float2 size = float2(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int2 p = int2(pos.xy);
    const float loaded = loadInput(p).r;
    if (loaded <= 0.0f) {
        // Distance 0 tells the next passes to leave this pixel out. Cutouts stay clean but still darken what is around them.
        return float4(1.0f, -loaded, 0.0f, 1.0f);
    }

    // Surface normal from the neighbors closest in depth on each axis, to avoid smearing across silhouettes. The border of the
    // screen only has a neighbor on one side.
    const float3 P = viewPosition(p, size);
    const float3 Pr = viewPosition(min(p + int2(1, 0), maxP), size);
    const float3 Pl = viewPosition(max(p - int2(1, 0), 0), size);
    const float3 Pd = viewPosition(min(p + int2(0, 1), maxP), size);
    const float3 Pu = viewPosition(max(p - int2(0, 1), 0), size);
    const float3 dx = (p.x == 0) || ((p.x < maxP.x) && (abs(Pr.z - P.z) < abs(P.z - Pl.z))) ? (Pr - P) : (P - Pl);
    const float3 dy = (p.y == 0) || ((p.y < maxP.y) && (abs(Pd.z - P.z) < abs(P.z - Pu.z))) ? (Pd - P) : (P - Pu);
    float3 N = normalize(cross(dy, dx));
    if (dot(N, P) > 0.0f) {
        N = -N;
    }

    // Spiral of samples over the radius at this distance, rotated in a 4x4 pattern that the composite averages out.
    const int SampleCount = 16;
    const float pixelsPerUnit = size.y * 0.5f / (P.z * gConstants.tanHalfFovY);
    const float discRadius = clamp(gConstants.radius * pixelsPerUnit, 2.0f, size.y * 0.08f);
    const float radius = min(gConstants.radius, discRadius / pixelsPerUnit); // Smaller up close, so faces stay clean.
    const uint2 cell = uint2(p) & 3;
    const float rotation = float(cell.x * 4 + cell.y) * (6.2831853f / 16.0f);

    // Flat and gently curved surfaces must not darken themselves: a sample counts when it is clearly above the plane.
    const float planeBias = 0.002f * P.z;
    const float angleBias = 0.4f; // Leaves out shallow folds, such as the ones in the faces.
    float occlusion = 0.0f;
    [unroll]
    for (int i = 0; i < SampleCount; i++) {
        const float t = (float(i) + 0.5f) / float(SampleCount);
        const float angle = t * 7.0f * 6.2831853f + rotation;
        const int2 q = clamp(p + int2(round(float2(cos(angle), sin(angle)) * (t * discRadius))), 0, maxP);
        const float3 v = viewPosition(q, size) - P;
        const float vlen = max(length(v), 1e-2f);
        const float cosine = (dot(v, N) - planeBias) / vlen;
        occlusion += max(0.0f, cosine - angleBias) * saturate(1.0f - vlen / radius);
    }

    // Close to the camera the samples spread over a few large polygons and the result is mostly noise.
    const float closeFade = saturate((P.z - 0.5f * gConstants.radius) / (1.5f * gConstants.radius));
    const float strength = gConstants.strength * 4.0f * closeFade * fogVisibility((gConstants.depthMul / P.z + gConstants.depthAdd) * 0.5f + 0.5f);
    const float darkness = strength * occlusion / float(SampleCount);
    return float4(exp(-darkness / (1.0f + 0.4f * darkness)), P.z, 0.0f, 1.0f); // Deep corners stop short of black.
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

    // Four pixels wide with half of each border, so every rotation of the pattern weighs the same.
    float sum = 0.0f;
    float weightSum = 0.0f;
    [unroll]
    for (int y = -2; y <= 2; y++) {
        [unroll]
        for (int x = -2; x <= 2; x++) {
            const float box = ((abs(x) == 2) ? 0.5f : 1.0f) * ((abs(y) == 2) ? 0.5f : 1.0f);
            const float2 s = loadInput(clamp(p + int2(x, y), 0, maxP)).rg;
            const float w = box * saturate(1.0f - abs(s.g - center.g) / (0.04f * center.g));
            sum += s.r * w;
            weightSum += w;
        }
    }

    return float4(sum / weightSum, center.g, 0.0f, 1.0f);
}
#elif defined(AO_COMPOSITE)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const float2 src = pos.xy / float(gConstants.scale) - 0.5f;
    const int2 base = int2(floor(src));
    const float2 f = src - float2(base);
    const float2 s[4] = {
        loadInput(clamp(base, 0, maxP)).rg,
        loadInput(clamp(base + int2(1, 0), 0, maxP)).rg,
        loadInput(clamp(base + int2(0, 1), 0, maxP)).rg,
        loadInput(clamp(base + int2(1, 1), 0, maxP)).rg
    };

    // Reading the depth and blending are the expensive parts with MSAA, so pixels that would look the same are skipped.
    const float Lit = 0.998f;
    if (min(min(s[0].r, s[1].r), min(s[2].r, s[3].r)) > Lit) {
        discard;
    }

    const float depth = loadDepth(int2(pos.xy));
    if (isBackground(depth)) {
        discard;
    }

    const float z = viewDistance(depth);
    float sum = 0.0f;
    float weightSum = 0.0f;
    float nearest = 1.0f;
    float nearestDistance = 1e9f;
    [unroll]
    for (int i = 0; i < 4; i++) {
        const float dz = (s[i].g > 0.0f) ? abs(s[i].g - z) : 1e9f;
        const float w = ((i & 1) ? f.x : (1.0f - f.x)) * ((i >> 1) ? f.y : (1.0f - f.y)) * saturate(1.0f - dz / (0.04f * z));
        sum += s[i].r * w;
        weightSum += w;
        if (dz < nearestDistance) {
            nearestDistance = dz;
            nearest = s[i].r;
        }
    }

    // Surfaces too thin for the small buffer take the pixel closest in depth.
    const float light = (weightSum > 1e-3f) ? (sum / weightSum) : nearest;
    if (light > Lit) {
        discard;
    }

    return float4(light, light, light, 1.0f);
}
#elif defined(BLOOM_EXTRACT)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int scale = int(gConstants.scale);
    const int2 base = int2(pos.xy) * scale;
    float3 sum = 0.0f;
    [unroll]
    for (int y = 0; y < 4; y++) {
        [unroll]
        for (int x = 0; x < 4; x++) {
            const int2 p = min(base + int2(((x * 2 + 1) * scale) / 8, ((y * 2 + 1) * scale) / 8), maxP);
            const float depth = loadDepth(p);
            sum += isBackground(depth) ? 0.0f : loadInput(p).rgb * fogVisibility(depth);
        }
    }

    const float3 color = sum / 16.0f;
    // Half of it is luminance, so lights and shots of any color glow but surfaces in plain saturated colors don't.
    const float brightness = (max(color.r, max(color.g, color.b)) + dot(color, float3(0.2126f, 0.7152f, 0.0722f))) * 0.5f;
    const float Knee = 0.1f;
    float soft = clamp(brightness - gConstants.threshold + Knee, 0.0f, 2.0f * Knee);
    soft = (soft * soft) / (4.0f * Knee);
    const float contribution = max(soft, brightness - gConstants.threshold) / max(brightness, 1e-4f);
    return float4(color * contribution, 1.0f);
}
#elif defined(BLOOM_BLUR)
float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const int2 p = int2(pos.xy);
    const int2 dir = int2(gConstants.directionX, gConstants.directionY);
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
    uint width, height;
    inputSize(width, height);
    const int2 maxP = int2(width, height) - 1;
    const float2 src = pos.xy / float(gConstants.scale) - 0.5f;
    const int2 p = int2(floor(src));
    const float2 f = src - float2(p);
    const float3 top = lerp(loadInput(clamp(p, 0, maxP)).rgb, loadInput(clamp(p + int2(1, 0), 0, maxP)).rgb, f.x);
    const float3 bottom = lerp(loadInput(clamp(p + int2(0, 1), 0, maxP)).rgb, loadInput(clamp(p + 1, 0, maxP)).rgb, f.x);
    const float3 glow = lerp(top, bottom, f.y) * gConstants.strength;
    // Same as in the occlusion: pixels that would look the same are skipped.
    if (max(glow.r, max(glow.g, glow.b)) < 0.002f) {
        discard;
    }

    return float4(glow, 0.0f);
}
#endif
