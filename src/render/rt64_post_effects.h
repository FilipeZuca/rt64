//
// RT64
//

#pragma once

#include <memory>
#include <vector>

#include "common/rt64_user_configuration.h"
#include "shared/rt64_post_effects.h"

#include "rt64_descriptor_sets.h"
#include "rt64_render_target_manager.h"
#include "rt64_render_worker.h"

namespace RT64 {
    // Ambient occlusion and bloom for the 3D scene of a framebuffer. The renderer picks the point of the frame where each one
    // is recorded and must bind its own pipeline state again afterwards. Both expect the depth target in read mode and leave
    // the framebuffer that reads depth bound. Levels: 0 is off, 1 is low and 2 is high.
    struct PostEffects {
        // Taken from the draw calls of the scene.
        struct SceneProjection {
            float depthAdd = 0.0f;
            float depthMul = 0.0f;
            float tanHalfFovY = 0.0f;
            float fogMul = 0.0f;
            float fogOffset = 0.0f;
        };

        // Triangles with see-through parts, such as trees. They don't get occlusion.
        struct Cutouts {
            struct Draw {
                uint32_t indexStart;
                uint32_t indexCount;
                interop::float2 positionScale;
                interop::float2 positionOffset;
            };

            std::vector<Draw> draws;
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

        RenderShaderFormat shaderFormat = RenderShaderFormat::UNKNOWN;
        std::unique_ptr<RenderPipelineLayout> pipelineLayout;
        std::unique_ptr<RenderPipeline> occlusionDepthPipeline;
        std::unique_ptr<RenderPipeline> occlusionCutoutPipeline;
        std::unique_ptr<RenderPipeline> occlusionPipeline;
        std::unique_ptr<RenderPipeline> occlusionBlurPipeline;
        std::unique_ptr<RenderPipeline> occlusionCompositePipeline;
        std::unique_ptr<RenderPipeline> bloomExtractPipeline;
        std::unique_ptr<RenderPipeline> bloomBlurPipeline;
        std::unique_ptr<RenderPipeline> bloomCompositePipeline;
        SmallTarget occlusionDepthTarget;
        SmallTarget occlusionTargets[2];
        SmallTarget bloomTargets[2];
        std::vector<std::unique_ptr<PostEffectsDescriptorSet>> descriptorSets;
        std::vector<SmallTarget> retiredTargets;

        PostEffects(UserConfiguration::GraphicsAPI graphicsAPI);
        ~PostEffects();
        void reset();
        void updateMultisampling();
        void recordAmbientOcclusion(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, const Cutouts &cutouts, uint8_t level);
        void recordBloom(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, uint8_t level, const ShaderLibrary *shaderLibrary);

    private:
        void createPipelines(RenderWorker *worker, const RenderTarget *colorTarget);
        void setupTarget(RenderWorker *worker, SmallTarget &target, uint32_t width, uint32_t height, RenderFormat format, const char *name);
        RenderDescriptorSet *createDescriptorSet(RenderWorker *worker, const RenderTexture *input, const RenderTextureView *inputView, const RenderTarget *depthTarget);
        void drawIntoTarget(RenderWorker *worker, const SmallTarget &target, const RenderPipeline *pipeline, RenderDescriptorSet *descriptorSet, const interop::PostEffectsCB &constants);
        void drawCutouts(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const Cutouts &cutouts, interop::PostEffectsCB constants);
        void drawIntoScene(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SmallTarget &source, const RenderPipeline *pipeline, const interop::PostEffectsCB &constants);
    };
};
