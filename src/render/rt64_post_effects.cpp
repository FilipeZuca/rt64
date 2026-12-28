//
// RT64
//
// Based on the ambient occlusion and bloom passes by VibinToast (https://github.com/VibinToast/rt64, commit 84770a7, MIT License).
//

#include "rt64_post_effects.h"

#include <algorithm>
#include <cassert>
#include <cmath>

#include "shaders/FullScreenVS.hlsl.spirv.h"
#include "shaders/OcclusionBlurPS.hlsl.spirv.h"
#include "shaders/OcclusionDepthPS.hlsl.spirv.h"
#include "shaders/OcclusionCutoutPS.hlsl.spirv.h"
#include "shaders/OcclusionCutoutPSMS.hlsl.spirv.h"
#include "shaders/OcclusionCutoutVS.hlsl.spirv.h"
#include "shaders/OcclusionPS.hlsl.spirv.h"
#include "shaders/OcclusionDepthPSMS.hlsl.spirv.h"
#include "shaders/OcclusionCompositePS.hlsl.spirv.h"
#include "shaders/OcclusionCompositePSMS.hlsl.spirv.h"
#include "shaders/BloomExtractPS.hlsl.spirv.h"
#include "shaders/BloomExtractPSMS.hlsl.spirv.h"
#include "shaders/BloomBlurPS.hlsl.spirv.h"
#include "shaders/BloomCompositePS.hlsl.spirv.h"
#ifdef _WIN32
#   include "shaders/FullScreenVS.hlsl.dxil.h"
#   include "shaders/OcclusionBlurPS.hlsl.dxil.h"
#   include "shaders/OcclusionDepthPS.hlsl.dxil.h"
#   include "shaders/OcclusionCutoutPS.hlsl.dxil.h"
#   include "shaders/OcclusionCutoutPSMS.hlsl.dxil.h"
#   include "shaders/OcclusionCutoutVS.hlsl.dxil.h"
#   include "shaders/OcclusionPS.hlsl.dxil.h"
#   include "shaders/OcclusionDepthPSMS.hlsl.dxil.h"
#   include "shaders/OcclusionCompositePS.hlsl.dxil.h"
#   include "shaders/OcclusionCompositePSMS.hlsl.dxil.h"
#   include "shaders/BloomExtractPS.hlsl.dxil.h"
#   include "shaders/BloomExtractPSMS.hlsl.dxil.h"
#   include "shaders/BloomBlurPS.hlsl.dxil.h"
#   include "shaders/BloomCompositePS.hlsl.dxil.h"
#elif defined(__APPLE__)
#   include "shaders/FullScreenVS.hlsl.metal.h"
#   include "shaders/OcclusionBlurPS.hlsl.metal.h"
#   include "shaders/OcclusionDepthPS.hlsl.metal.h"
#   include "shaders/OcclusionCutoutPS.hlsl.metal.h"
#   include "shaders/OcclusionCutoutPSMS.hlsl.metal.h"
#   include "shaders/OcclusionCutoutVS.hlsl.metal.h"
#   include "shaders/OcclusionPS.hlsl.metal.h"
#   include "shaders/OcclusionDepthPSMS.hlsl.metal.h"
#   include "shaders/OcclusionCompositePS.hlsl.metal.h"
#   include "shaders/OcclusionCompositePSMS.hlsl.metal.h"
#   include "shaders/BloomExtractPS.hlsl.metal.h"
#   include "shaders/BloomExtractPSMS.hlsl.metal.h"
#   include "shaders/BloomBlurPS.hlsl.metal.h"
#   include "shaders/BloomCompositePS.hlsl.metal.h"
#endif

#ifdef _WIN32
#   define POST_EFFECTS_SHADER(NAME, ENTRY_NAME)\
        (shaderFormat == RenderShaderFormat::DXIL) ? device->createShader(NAME##BlobDXIL, sizeof(NAME##BlobDXIL), ENTRY_NAME, shaderFormat) :\
        device->createShader(NAME##BlobSPIRV, sizeof(NAME##BlobSPIRV), ENTRY_NAME, shaderFormat)
#elif defined(__APPLE__)
#   define POST_EFFECTS_SHADER(NAME, ENTRY_NAME)\
        (shaderFormat == RenderShaderFormat::METAL) ? device->createShader(NAME##BlobMSL, sizeof(NAME##BlobMSL), ENTRY_NAME, shaderFormat) :\
        device->createShader(NAME##BlobSPIRV, sizeof(NAME##BlobSPIRV), ENTRY_NAME, shaderFormat)
#else
#   define POST_EFFECTS_SHADER(NAME, ENTRY_NAME) device->createShader(NAME##BlobSPIRV, sizeof(NAME##BlobSPIRV), ENTRY_NAME, shaderFormat)
#endif

namespace RT64 {
    // The heights the effects work at. They keep the look and most of the cost the same at any resolution.
    static const float OcclusionHeight = 1080.0f;
    static const float BloomHeight = 270.0f;
    static const RenderFormat OcclusionDepthFormat = RenderFormat::R32_FLOAT;
    static const RenderFormat OcclusionFormat = RenderFormat::R16G16_FLOAT;
    static const RenderFormat BloomFormat = RenderFormat::R16G16B16A16_FLOAT;

    struct OcclusionLevel {
        float radius;
        float strength;
    };

    struct BloomLevel {
        float threshold;
        float strength;
        float sigma;
    };

    static const OcclusionLevel OcclusionLevels[] = { { 130.0f, 2.8f }, { 160.0f, 7.0f } };
    static const BloomLevel BloomLevels[] = { { 0.8f, 0.6f, 5.0f }, { 0.65f, 1.4f, 10.0f } };

    // PostEffects

    PostEffects::PostEffects(UserConfiguration::GraphicsAPI graphicsAPI) {
        switch (graphicsAPI) {
        case UserConfiguration::GraphicsAPI::D3D12:
            shaderFormat = RenderShaderFormat::DXIL;
            break;
        case UserConfiguration::GraphicsAPI::Metal:
            shaderFormat = RenderShaderFormat::METAL;
            break;
        default:
            shaderFormat = RenderShaderFormat::SPIRV;
            break;
        }
    }

    PostEffects::~PostEffects() { }

    // Must only be called when the GPU is done with everything that was recorded before.
    void PostEffects::reset() {
        descriptorSets.clear();
        retiredTargets.clear();
    }

    void PostEffects::updateMultisampling() {
        occlusionDepthPipeline.reset();
        occlusionCutoutPipeline.reset();
        occlusionPipeline.reset();
        occlusionBlurPipeline.reset();
        occlusionCompositePipeline.reset();
        bloomExtractPipeline.reset();
        bloomBlurPipeline.reset();
        bloomCompositePipeline.reset();
    }

    void PostEffects::createPipelines(RenderWorker *worker, const RenderTarget *colorTarget) {
        if (occlusionPipeline != nullptr) {
            return;
        }

        RenderDevice *device = worker->device;
        if (pipelineLayout == nullptr) {
            PostEffectsDescriptorSet descriptorSet;
            RenderPipelineLayoutBuilder layoutBuilder;
            layoutBuilder.begin(false, true);
            layoutBuilder.addPushConstant(0, 0, sizeof(interop::PostEffectsCB), RenderShaderStageFlag::VERTEX | RenderShaderStageFlag::PIXEL);
            layoutBuilder.addDescriptorSet(descriptorSet);
            layoutBuilder.end();
            pipelineLayout = layoutBuilder.create(device);
        }

        const bool useMSAA = (colorTarget->multisampling.sampleCount > 1);
        std::unique_ptr<RenderShader> vertexShader = POST_EFFECTS_SHADER(FullScreenVS, "VSMain");
        std::unique_ptr<RenderShader> occlusionDepthShader = useMSAA ? POST_EFFECTS_SHADER(OcclusionDepthPSMS, "PSMain") : POST_EFFECTS_SHADER(OcclusionDepthPS, "PSMain");
        std::unique_ptr<RenderShader> occlusionCutoutVertexShader = POST_EFFECTS_SHADER(OcclusionCutoutVS, "VSMain");
        std::unique_ptr<RenderShader> occlusionCutoutShader = useMSAA ? POST_EFFECTS_SHADER(OcclusionCutoutPSMS, "PSMain") : POST_EFFECTS_SHADER(OcclusionCutoutPS, "PSMain");
        std::unique_ptr<RenderShader> occlusionShader = POST_EFFECTS_SHADER(OcclusionPS, "PSMain");
        std::unique_ptr<RenderShader> occlusionBlurShader = POST_EFFECTS_SHADER(OcclusionBlurPS, "PSMain");
        std::unique_ptr<RenderShader> occlusionCompositeShader = useMSAA ? POST_EFFECTS_SHADER(OcclusionCompositePSMS, "PSMain") : POST_EFFECTS_SHADER(OcclusionCompositePS, "PSMain");
        std::unique_ptr<RenderShader> bloomExtractShader = useMSAA ? POST_EFFECTS_SHADER(BloomExtractPSMS, "PSMain") : POST_EFFECTS_SHADER(BloomExtractPS, "PSMain");
        std::unique_ptr<RenderShader> bloomBlurShader = POST_EFFECTS_SHADER(BloomBlurPS, "PSMain");
        std::unique_ptr<RenderShader> bloomCompositeShader = POST_EFFECTS_SHADER(BloomCompositePS, "PSMain");

        // Passes that draw into the small targets.
        RenderGraphicsPipelineDesc pipelineDesc;
        pipelineDesc.renderTargetBlend[0] = RenderBlendDesc::Copy();
        pipelineDesc.renderTargetFormat[0] = OcclusionDepthFormat;
        pipelineDesc.renderTargetCount = 1;
        pipelineDesc.cullMode = RenderCullMode::NONE;
        pipelineDesc.pipelineLayout = pipelineLayout.get();
        pipelineDesc.primitiveTopology = RenderPrimitiveTopology::TRIANGLE_LIST;
        pipelineDesc.vertexShader = vertexShader.get();
        pipelineDesc.pixelShader = occlusionDepthShader.get();
        occlusionDepthPipeline = device->createGraphicsPipeline(pipelineDesc);

        const RenderInputSlot positionSlot(0, sizeof(interop::float4));
        const RenderInputElement positionElement("POSITION", 0, 0, RenderFormat::R32G32B32A32_FLOAT, 0, 0);
        RenderGraphicsPipelineDesc cutoutDesc = pipelineDesc;
        cutoutDesc.inputSlots = &positionSlot;
        cutoutDesc.inputSlotsCount = 1;
        cutoutDesc.inputElements = &positionElement;
        cutoutDesc.inputElementsCount = 1;
        cutoutDesc.vertexShader = occlusionCutoutVertexShader.get();
        cutoutDesc.pixelShader = occlusionCutoutShader.get();
        occlusionCutoutPipeline = device->createGraphicsPipeline(cutoutDesc);

        pipelineDesc.renderTargetFormat[0] = OcclusionFormat;
        pipelineDesc.pixelShader = occlusionShader.get();
        occlusionPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.pixelShader = occlusionBlurShader.get();
        occlusionBlurPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.renderTargetFormat[0] = BloomFormat;
        pipelineDesc.pixelShader = bloomExtractShader.get();
        bloomExtractPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.pixelShader = bloomBlurShader.get();
        bloomBlurPipeline = device->createGraphicsPipeline(pipelineDesc);

        // Passes that draw into the scene. The alpha of the scene is preserved.
        pipelineDesc.renderTargetFormat[0] = colorTarget->format;
        pipelineDesc.depthTargetFormat = RenderTarget::depthBufferFormat();
        pipelineDesc.multisampling = colorTarget->multisampling;

        RenderBlendDesc &blend = pipelineDesc.renderTargetBlend[0];
        blend.blendEnabled = true;
        blend.srcBlend = RenderBlend::ZERO;
        blend.dstBlend = RenderBlend::SRC_COLOR;
        blend.blendOp = RenderBlendOperation::ADD;
        blend.srcBlendAlpha = RenderBlend::ZERO;
        blend.dstBlendAlpha = RenderBlend::ONE;
        blend.blendOpAlpha = RenderBlendOperation::ADD;
        pipelineDesc.pixelShader = occlusionCompositeShader.get();
        occlusionCompositePipeline = device->createGraphicsPipeline(pipelineDesc);

        // Adds less where the scene is already bright, so light walls and faces keep their detail.
        blend.srcBlend = RenderBlend::INV_DEST_COLOR;
        blend.dstBlend = RenderBlend::ONE;
        pipelineDesc.pixelShader = bloomCompositeShader.get();
        bloomCompositePipeline = device->createGraphicsPipeline(pipelineDesc);
    }

    void PostEffects::setupTarget(RenderWorker *worker, SmallTarget &target, uint32_t width, uint32_t height, RenderFormat format, const char *name) {
        if ((target.width == width) && (target.height == height)) {
            return;
        }

        // The previous target can still be in use by commands recorded for this workload.
        retiredTargets.emplace_back(std::move(target));

        const RenderClearValue clearValue = RenderClearValue::Color(RenderColor(), format);
        target.texture = worker->device->createTexture(RenderTextureDesc::ColorTarget(width, height, format, RenderMultisampling(), &clearValue));
        target.texture->setName(name);
        target.textureView = target.texture->createTextureView(RenderTextureViewDesc::Texture2D(format));
        const RenderTexture *colorTexture = target.texture.get();
        target.framebuffer = worker->device->createFramebuffer(RenderFramebufferDesc(&colorTexture, 1));
        target.width = width;
        target.height = height;
    }

    RenderDescriptorSet *PostEffects::createDescriptorSet(RenderWorker *worker, const RenderTexture *input, const RenderTextureView *inputView, const RenderTarget *depthTarget) {
        std::unique_ptr<PostEffectsDescriptorSet> descriptorSet = std::make_unique<PostEffectsDescriptorSet>(worker->device);
        if (input != nullptr) {
            descriptorSet->setTexture(descriptorSet->gInput, input, RenderTextureLayout::SHADER_READ, inputView);
        }

        if (depthTarget != nullptr) {
            descriptorSet->setTexture(descriptorSet->gDepth, depthTarget->texture.get(), RenderTextureLayout::DEPTH_READ, depthTarget->textureView.get());
        }

        descriptorSets.emplace_back(std::move(descriptorSet));
        return descriptorSets.back()->get();
    }

    void PostEffects::drawIntoTarget(RenderWorker *worker, const SmallTarget &target, const RenderPipeline *pipeline, RenderDescriptorSet *descriptorSet, const interop::PostEffectsCB &constants) {
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(target.texture.get(), RenderTextureLayout::COLOR_WRITE));
        worker->commandList->setFramebuffer(target.framebuffer.get());
        worker->commandList->setPipeline(pipeline);
        worker->commandList->setGraphicsPipelineLayout(pipelineLayout.get());
        worker->commandList->setGraphicsDescriptorSet(descriptorSet, 0);
        worker->commandList->setGraphicsPushConstants(0, &constants);
        worker->commandList->setViewports(RenderViewport(0.0f, 0.0f, float(target.width), float(target.height)));
        worker->commandList->setScissors(RenderRect(0, 0, int32_t(target.width), int32_t(target.height)));
        worker->commandList->drawInstanced(3, 1, 0, 0);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(target.texture.get(), RenderTextureLayout::SHADER_READ));
    }

    void PostEffects::drawIntoScene(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SmallTarget &source, const RenderPipeline *pipeline, const interop::PostEffectsCB &constants) {
        const RenderTarget *colorTarget = fbStorage->colorTarget;
        RenderDescriptorSet *descriptorSet = createDescriptorSet(worker, source.texture.get(), source.textureView.get(), fbStorage->depthTarget);
        worker->commandList->setFramebuffer(fbStorage->colorWriteDepthRead.get());
        worker->commandList->setPipeline(pipeline);
        worker->commandList->setGraphicsPipelineLayout(pipelineLayout.get());
        worker->commandList->setGraphicsDescriptorSet(descriptorSet, 0);
        worker->commandList->setGraphicsPushConstants(0, &constants);
        worker->commandList->setViewports(RenderViewport(0.0f, 0.0f, float(colorTarget->width), float(colorTarget->height)));
        worker->commandList->setScissors(RenderRect(0, 0, int32_t(colorTarget->width), int32_t(colorTarget->height)));
        worker->commandList->drawInstanced(3, 1, 0, 0);
    }

    void PostEffects::drawCutouts(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const Cutouts &cutouts, interop::PostEffectsCB constants) {
        const RenderInputSlot positionSlot(0, sizeof(interop::float4));
        const float scale = float(constants.scale);
        RenderDescriptorSet *descriptorSet = createDescriptorSet(worker, nullptr, nullptr, fbStorage->depthTarget);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(occlusionDepthTarget.texture.get(), RenderTextureLayout::COLOR_WRITE));
        worker->commandList->setFramebuffer(occlusionDepthTarget.framebuffer.get());
        worker->commandList->setPipeline(occlusionCutoutPipeline.get());
        worker->commandList->setGraphicsPipelineLayout(pipelineLayout.get());
        worker->commandList->setGraphicsDescriptorSet(descriptorSet, 0);
        worker->commandList->setViewports(RenderViewport(cutouts.viewport.x / scale, cutouts.viewport.y / scale, cutouts.viewport.width / scale, cutouts.viewport.height / scale));
        worker->commandList->setScissors(RenderRect(0, 0, int32_t(occlusionDepthTarget.width), int32_t(occlusionDepthTarget.height)));
        worker->commandList->setVertexBuffers(0, &cutouts.positionView, 1, &positionSlot);
        worker->commandList->setIndexBuffer(&cutouts.indexView);
        for (const Cutouts::Draw &draw : cutouts.draws) {
            constants.positionScale = draw.positionScale;
            constants.positionOffset = draw.positionOffset;
            worker->commandList->setGraphicsPushConstants(0, &constants);
            worker->commandList->drawIndexedInstanced(draw.indexCount, 1, draw.indexStart, 0, 0);
        }

        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(occlusionDepthTarget.texture.get(), RenderTextureLayout::SHADER_READ));
    }

    void PostEffects::recordAmbientOcclusion(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, const Cutouts &cutouts, uint8_t level) {
        const RenderTarget *colorTarget = fbStorage->colorTarget;
        createPipelines(worker, colorTarget);

        interop::PostEffectsCB constants = {};
        constants.depthAdd = projection.depthAdd;
        constants.depthMul = projection.depthMul;
        constants.tanHalfFovY = projection.tanHalfFovY;
        constants.fogMul = projection.fogMul;
        constants.fogOffset = projection.fogOffset;
        constants.scale = std::max(uint32_t(std::lround(colorTarget->height / OcclusionHeight)), 1U);

        const OcclusionLevel &values = OcclusionLevels[std::min(uint32_t(level), 2U) - 1];
        constants.radius = values.radius;
        constants.strength = values.strength;

        const uint32_t width = (colorTarget->width + constants.scale - 1) / constants.scale;
        const uint32_t height = (colorTarget->height + constants.scale - 1) / constants.scale;
        setupTarget(worker, occlusionDepthTarget, width, height, OcclusionDepthFormat, "Ambient Occlusion Depth");
        setupTarget(worker, occlusionTargets[0], width, height, OcclusionFormat, "Ambient Occlusion #0");
        setupTarget(worker, occlusionTargets[1], width, height, OcclusionFormat, "Ambient Occlusion #1");
        drawIntoTarget(worker, occlusionDepthTarget, occlusionDepthPipeline.get(), createDescriptorSet(worker, nullptr, nullptr, fbStorage->depthTarget), constants);
        if (!cutouts.draws.empty()) {
            drawCutouts(worker, fbStorage, cutouts, constants);
        }

        drawIntoTarget(worker, occlusionTargets[0], occlusionPipeline.get(), createDescriptorSet(worker, occlusionDepthTarget.texture.get(), occlusionDepthTarget.textureView.get(), nullptr), constants);
        drawIntoTarget(worker, occlusionTargets[1], occlusionBlurPipeline.get(), createDescriptorSet(worker, occlusionTargets[0].texture.get(), occlusionTargets[0].textureView.get(), nullptr), constants);
        drawIntoScene(worker, fbStorage, occlusionTargets[1], occlusionCompositePipeline.get(), constants);
    }

    void PostEffects::recordBloom(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, uint8_t level, const ShaderLibrary *shaderLibrary) {
        RenderTarget *colorTarget = fbStorage->colorTarget;
        createPipelines(worker, colorTarget);

        interop::PostEffectsCB constants = {};
        constants.fogMul = projection.fogMul;
        constants.fogOffset = projection.fogOffset;
        constants.scale = std::max(uint32_t(std::lround(colorTarget->height / BloomHeight)), 1U);

        const BloomLevel &values = BloomLevels[std::min(uint32_t(level), 2U) - 1];
        constants.threshold = values.threshold;
        constants.strength = values.strength;
        constants.sigma = values.sigma;

        const uint32_t width = (colorTarget->width + constants.scale - 1) / constants.scale;
        const uint32_t height = (colorTarget->height + constants.scale - 1) / constants.scale;
        setupTarget(worker, bloomTargets[0], width, height, BloomFormat, "Bloom #0");
        setupTarget(worker, bloomTargets[1], width, height, BloomFormat, "Bloom #1");

        // Reading the resolved copy is a lot cheaper than reading a multisampled target, especially with Vulkan.
        colorTarget->markForResolve();
        colorTarget->resolveTarget(worker, shaderLibrary);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(colorTarget->getResolvedTexture(), RenderTextureLayout::SHADER_READ));
        drawIntoTarget(worker, bloomTargets[0], bloomExtractPipeline.get(), createDescriptorSet(worker, colorTarget->getResolvedTexture(), colorTarget->getResolvedTextureView(), fbStorage->depthTarget), constants);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(colorTarget->texture.get(), RenderTextureLayout::COLOR_WRITE));

        constants.directionX = 1;
        drawIntoTarget(worker, bloomTargets[1], bloomBlurPipeline.get(), createDescriptorSet(worker, bloomTargets[0].texture.get(), bloomTargets[0].textureView.get(), nullptr), constants);
        constants.directionX = 0;
        constants.directionY = 1;
        drawIntoTarget(worker, bloomTargets[0], bloomBlurPipeline.get(), createDescriptorSet(worker, bloomTargets[1].texture.get(), bloomTargets[1].textureView.get(), nullptr), constants);
        drawIntoScene(worker, fbStorage, bloomTargets[0], bloomCompositePipeline.get(), constants);
    }
};
