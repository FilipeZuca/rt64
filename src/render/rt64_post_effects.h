//
// RT64
//

#pragma once

#include <chrono>
#include <memory>
#include <vector>

#include "common/rt64_user_configuration.h"
#include "shared/rt64_post_effects.h"

#include "rt64_descriptor_sets.h"
#include "rt64_render_target_manager.h"
#include "rt64_render_worker.h"

namespace RT64 {
    // Ambient occlusion, shadows, bounced light, water, depth of field and bloom for the 3D scene of a framebuffer. The renderer picks the point of the frame
    // where they are recorded and must bind its own pipeline state again afterwards. All expect the depth target in read mode
    // and leave the framebuffer that reads depth bound. Levels: 0 is off, 1 is low and 2 is high.
    struct PostEffects {
        // Taken from the draw calls of the scene.
        struct SceneProjection {
            float depthAdd = 0.0f;
            float depthMul = 0.0f;
            float tanHalfFovY = 0.0f;
            float fogMul = 0.0f;
            float fogOffset = 0.0f;
        };

        // Where the light and the world are, in the space of the shaders: x to the right, y up and z away from the camera.
        struct SceneSpace {
            interop::float3 lightDirection = {}; // Toward the light.
            interop::float3 lightRight = {}; // Perpendicular to it.
            interop::float3 cameraPosition = {}; // Along the two of them and their cross product.
            interop::float3 worldUp = {};
        };

        // Draw calls of the scene that some passes draw again.
        struct SceneDraws {
            struct Draw {
                uint32_t indexStart;
                uint32_t indexCount;
                interop::float2 positionScale;
                interop::float2 positionOffset;
                float strength = 1.0f; // Of its shadow.
                bool fog = true; // The game's fog covers it.
            };

            std::vector<Draw> cutouts; // Triangles with see-through parts, such as trees. They don't get occlusion or shadows.
            std::vector<Draw> shadowCasters;
            std::vector<Draw> cloudless; // The shadows of the clouds skip them.
            std::vector<Draw> water;
            RenderVertexBufferView positionView;
            RenderIndexBufferView indexView;
            RenderViewport viewport;
        };

        // A color target smaller than the scene.
        struct SmallTarget {
            std::unique_ptr<RenderTexture> texture;
            std::unique_ptr<RenderTextureView> textureView;
            std::unique_ptr<RenderFramebuffer> framebuffer;
            uint32_t width = 0;
            uint32_t height = 0;
        };

        const SamplerLibrary &samplerLibrary;
        RenderShaderFormat shaderFormat = RenderShaderFormat::UNKNOWN;
        std::unique_ptr<RenderPipelineLayout> pipelineLayout;
        std::unique_ptr<RenderPipeline> occlusionDepthPipeline;
        std::unique_ptr<RenderPipeline> occlusionCutoutPipeline;
        std::unique_ptr<RenderPipeline> shadowMapPipeline;
        std::unique_ptr<RenderPipeline> shadowMaskPipeline;
        std::unique_ptr<RenderPipeline> waterPipeline;
        std::unique_ptr<RenderPipeline> occlusionPipeline;
        std::unique_ptr<RenderPipeline> occlusionBlurPipeline;
        std::unique_ptr<RenderPipeline> occlusionCompositePipeline;
        std::unique_ptr<RenderPipeline> reliefSourcePipeline;
        std::unique_ptr<RenderPipeline> reliefPipeline;
        std::unique_ptr<RenderPipeline> bounceSourcePipeline;
        std::unique_ptr<RenderPipeline> bounceGatherPipeline;
        std::unique_ptr<RenderPipeline> bounceBlurPipeline;
        std::unique_ptr<RenderPipeline> bounceCompositePipeline;
        std::unique_ptr<RenderPipeline> focusSourcePipeline;
        std::unique_ptr<RenderPipeline> focusBlurPipeline;
        std::unique_ptr<RenderPipeline> focusCompositePipeline;
        std::unique_ptr<RenderPipeline> bloomExtractPipeline;
        std::unique_ptr<RenderPipeline> bloomBlurPipeline;
        std::unique_ptr<RenderPipeline> bloomSpreadPipeline;
        std::unique_ptr<RenderPipeline> bloomCompositePipeline;
        SmallTarget occlusionDepthTarget;
        SmallTarget shadowMapTarget;
        SmallTarget shadowMaskTarget;
        SmallTarget waterSourceTarget;
        SmallTarget waterDistanceTarget;
        SmallTarget occlusionTargets[2];
        SmallTarget reliefTarget;
        SmallTarget bounceSourceTarget;
        SmallTarget bounceTargets[2];
        SmallTarget focusTargets[2];
        SmallTarget bloomTargets[2];
        SmallTarget wideBloomTargets[2];
        std::vector<std::unique_ptr<PostEffectsDescriptorSet>> descriptorSets;
        std::vector<SmallTarget> retiredTargets;
        std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now(); // The waves and the clouds move with real time.

        PostEffects(UserConfiguration::GraphicsAPI graphicsAPI, const SamplerLibrary &samplerLibrary);
        ~PostEffects();
        void reset();
        void updateMultisampling();
        // Ambient occlusion, shadows and bounced light share the distances.
        void recordLighting(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, const SceneDraws &sceneDraws, uint8_t ambientOcclusionLevel, uint8_t contactShadowLevel, uint8_t cloudShadowLevel, uint8_t globalIlluminationLevel, const SceneSpace &space, const ShaderLibrary *shaderLibrary);
        // Draws waves and reflections over the water of the scene, which has to be on the screen already.
        void recordWater(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, const SceneDraws &sceneDraws, uint8_t level, const SceneSpace &space, const ShaderLibrary *shaderLibrary);
        // Blurs what is farther than the focus. The strength goes from 0 to 1.
        void recordDepthOfField(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, float focusDistance, float strength, const ShaderLibrary *shaderLibrary);
        void recordBloom(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, uint8_t level, const ShaderLibrary *shaderLibrary);

    private:
        float secondsSinceStart() const;
        void createPipelines(RenderWorker *worker, const RenderTarget *colorTarget);
        void setupTarget(RenderWorker *worker, SmallTarget &target, uint32_t width, uint32_t height, RenderFormat format, const char *name);
        RenderDescriptorSet *createDescriptorSet(RenderWorker *worker, const RenderTexture *input, const RenderTextureView *inputView, const RenderTarget *depthTarget);
        RenderDescriptorSet *createDescriptorSet(RenderWorker *worker, const SmallTarget &input);
        void drawFromScene(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SmallTarget &target, const RenderPipeline *pipeline, const interop::PostEffectsCB &constants, const ShaderLibrary *shaderLibrary);
        void drawOcclusion(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneDraws &sceneDraws, const interop::PostEffectsCB &constants);
        void drawBouncedLight(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, interop::PostEffectsCB constants, uint8_t level, const ShaderLibrary *shaderLibrary);
        void drawIntoTarget(RenderWorker *worker, const SmallTarget &target, const RenderPipeline *pipeline, RenderDescriptorSet *descriptorSet, const interop::PostEffectsCB &constants);
        void drawAgain(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SmallTarget &target, const RenderPipeline *pipeline, const SceneDraws &sceneDraws, const std::vector<SceneDraws::Draw> &draws, interop::PostEffectsCB constants, bool clear = false);
        void drawTriangles(RenderWorker *worker, const RenderPipeline *pipeline, RenderDescriptorSet *descriptorSet, const SceneDraws &sceneDraws, const std::vector<SceneDraws::Draw> &draws, interop::PostEffectsCB constants);
        void drawShadowMaps(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneDraws &sceneDraws, interop::PostEffectsCB constants);
        void drawIntoScene(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SmallTarget &source, const RenderPipeline *pipeline, const interop::PostEffectsCB &constants);
        void drawIntoScene(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, RenderDescriptorSet *descriptorSet, const RenderPipeline *pipeline, const interop::PostEffectsCB &constants);
    };
};
