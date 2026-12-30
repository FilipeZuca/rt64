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
#include "shaders/ShadowMapPS.hlsl.spirv.h"
#include "shaders/ShadowMapVS.hlsl.spirv.h"
#include "shaders/ShadowMaskPS.hlsl.spirv.h"
#include "shaders/ShadowMaskPSMS.hlsl.spirv.h"
#include "shaders/OcclusionDepthPSMS.hlsl.spirv.h"
#include "shaders/OcclusionCompositePS.hlsl.spirv.h"
#include "shaders/OcclusionCompositePSMS.hlsl.spirv.h"
#include "shaders/ReliefPS.hlsl.spirv.h"
#include "shaders/ReliefSourcePS.hlsl.spirv.h"
#include "shaders/BounceSourcePS.hlsl.spirv.h"
#include "shaders/BounceSourcePSMS.hlsl.spirv.h"
#include "shaders/BounceGatherPS.hlsl.spirv.h"
#include "shaders/BounceBlurPS.hlsl.spirv.h"
#include "shaders/BounceCompositePS.hlsl.spirv.h"
#include "shaders/BounceCompositePSMS.hlsl.spirv.h"
#include "shaders/FocusSourcePS.hlsl.spirv.h"
#include "shaders/FocusSourcePSMS.hlsl.spirv.h"
#include "shaders/FocusBlurPS.hlsl.spirv.h"
#include "shaders/FocusCompositePS.hlsl.spirv.h"
#include "shaders/FocusCompositePSMS.hlsl.spirv.h"
#include "shaders/BloomExtractPS.hlsl.spirv.h"
#include "shaders/BloomExtractPSMS.hlsl.spirv.h"
#include "shaders/BloomBlurPS.hlsl.spirv.h"
#include "shaders/BloomCompositePS.hlsl.spirv.h"
#include "shaders/WaterPS.hlsl.spirv.h"
#include "shaders/WaterVS.hlsl.spirv.h"
#ifdef _WIN32
#   include "shaders/FullScreenVS.hlsl.dxil.h"
#   include "shaders/OcclusionBlurPS.hlsl.dxil.h"
#   include "shaders/OcclusionDepthPS.hlsl.dxil.h"
#   include "shaders/OcclusionCutoutPS.hlsl.dxil.h"
#   include "shaders/OcclusionCutoutPSMS.hlsl.dxil.h"
#   include "shaders/OcclusionCutoutVS.hlsl.dxil.h"
#   include "shaders/OcclusionPS.hlsl.dxil.h"
#   include "shaders/ShadowMapPS.hlsl.dxil.h"
#   include "shaders/ShadowMapVS.hlsl.dxil.h"
#   include "shaders/ShadowMaskPS.hlsl.dxil.h"
#   include "shaders/ShadowMaskPSMS.hlsl.dxil.h"
#   include "shaders/OcclusionDepthPSMS.hlsl.dxil.h"
#   include "shaders/OcclusionCompositePS.hlsl.dxil.h"
#   include "shaders/OcclusionCompositePSMS.hlsl.dxil.h"
#   include "shaders/ReliefPS.hlsl.dxil.h"
#   include "shaders/ReliefSourcePS.hlsl.dxil.h"
#   include "shaders/BounceSourcePS.hlsl.dxil.h"
#   include "shaders/BounceSourcePSMS.hlsl.dxil.h"
#   include "shaders/BounceGatherPS.hlsl.dxil.h"
#   include "shaders/BounceBlurPS.hlsl.dxil.h"
#   include "shaders/BounceCompositePS.hlsl.dxil.h"
#   include "shaders/BounceCompositePSMS.hlsl.dxil.h"
#   include "shaders/FocusSourcePS.hlsl.dxil.h"
#   include "shaders/FocusSourcePSMS.hlsl.dxil.h"
#   include "shaders/FocusBlurPS.hlsl.dxil.h"
#   include "shaders/FocusCompositePS.hlsl.dxil.h"
#   include "shaders/FocusCompositePSMS.hlsl.dxil.h"
#   include "shaders/BloomExtractPS.hlsl.dxil.h"
#   include "shaders/BloomExtractPSMS.hlsl.dxil.h"
#   include "shaders/BloomBlurPS.hlsl.dxil.h"
#   include "shaders/BloomCompositePS.hlsl.dxil.h"
#   include "shaders/WaterPS.hlsl.dxil.h"
#   include "shaders/WaterVS.hlsl.dxil.h"
#elif defined(__APPLE__)
#   include "shaders/FullScreenVS.hlsl.metal.h"
#   include "shaders/OcclusionBlurPS.hlsl.metal.h"
#   include "shaders/OcclusionDepthPS.hlsl.metal.h"
#   include "shaders/OcclusionCutoutPS.hlsl.metal.h"
#   include "shaders/OcclusionCutoutPSMS.hlsl.metal.h"
#   include "shaders/OcclusionCutoutVS.hlsl.metal.h"
#   include "shaders/OcclusionPS.hlsl.metal.h"
#   include "shaders/ShadowMapPS.hlsl.metal.h"
#   include "shaders/ShadowMapVS.hlsl.metal.h"
#   include "shaders/ShadowMaskPS.hlsl.metal.h"
#   include "shaders/ShadowMaskPSMS.hlsl.metal.h"
#   include "shaders/OcclusionDepthPSMS.hlsl.metal.h"
#   include "shaders/OcclusionCompositePS.hlsl.metal.h"
#   include "shaders/OcclusionCompositePSMS.hlsl.metal.h"
#   include "shaders/ReliefPS.hlsl.metal.h"
#   include "shaders/ReliefSourcePS.hlsl.metal.h"
#   include "shaders/BounceSourcePS.hlsl.metal.h"
#   include "shaders/BounceSourcePSMS.hlsl.metal.h"
#   include "shaders/BounceGatherPS.hlsl.metal.h"
#   include "shaders/BounceBlurPS.hlsl.metal.h"
#   include "shaders/BounceCompositePS.hlsl.metal.h"
#   include "shaders/BounceCompositePSMS.hlsl.metal.h"
#   include "shaders/FocusSourcePS.hlsl.metal.h"
#   include "shaders/FocusSourcePSMS.hlsl.metal.h"
#   include "shaders/FocusBlurPS.hlsl.metal.h"
#   include "shaders/FocusCompositePS.hlsl.metal.h"
#   include "shaders/FocusCompositePSMS.hlsl.metal.h"
#   include "shaders/BloomExtractPS.hlsl.metal.h"
#   include "shaders/BloomExtractPSMS.hlsl.metal.h"
#   include "shaders/BloomBlurPS.hlsl.metal.h"
#   include "shaders/BloomCompositePS.hlsl.metal.h"
#   include "shaders/WaterPS.hlsl.metal.h"
#   include "shaders/WaterVS.hlsl.metal.h"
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
    static const float BounceSourceHeight = 270.0f;
    static const float FocusHeight = 1080.0f;
    static const float WaterSourceHeight = 540.0f;
    static const float BloomHeight = 270.0f;
    static const uint32_t BounceScale = 2; // Of the occlusion.
    static const uint32_t WideBloomScale = 4; // Of the bloom.
    static const RenderFormat OcclusionDepthFormat = RenderFormat::R32_FLOAT;
    static const RenderFormat OcclusionFormat = RenderFormat::R16G16_FLOAT;
    static const RenderFormat ShadowMapFormat = RenderFormat::R16_FLOAT;
    static const RenderFormat ReliefFormat = RenderFormat::R16_FLOAT;
    static const RenderFormat ShadowMaskFormat = RenderFormat::R8_UNORM;
    static const RenderFormat BounceFormat = RenderFormat::R16G16B16A16_FLOAT;
    static const RenderFormat FocusFormat = RenderFormat::R16G16B16A16_FLOAT;
    static const RenderFormat BloomFormat = RenderFormat::R16G16B16A16_FLOAT;

    struct OcclusionLevel {
        float radius;
        float strength;
    };

    static const float ShadowMapEmpty = -60000.0f;

    struct ShadowLevel {
        float strength;
    };

    struct WaterLevel {
        float strength; // Of the reflections, the waves and the foam.
        float sun; // Brightness of its reflection.
    };

    struct BounceLevel {
        float radius;
        float strength;
        float relief; // How much the light that hits the bumps of the textures changes.
    };

    struct BloomLevel {
        float threshold;
        float strength;
        float backgroundWeight;
        float sigma;
        float wideSigma; // In pixels of the wide halo's buffer.
        float wideStrength; // Of the wide halo compared to the narrow one.
    };

    static const OcclusionLevel OcclusionLevels[] = { { 130.0f, 2.8f }, { 160.0f, 7.0f } };
    static const ShadowLevel ShadowLevels[] = { { 0.3f }, { 0.5f } };
    static const float CloudLevels[] = { 0.18f, 0.32f }; // Darkness.
    static const WaterLevel WaterLevels[] = { { 0.55f, 0.4f }, { 1.0f, 1.0f } };
    static const BounceLevel BounceLevels[] = { { 350.0f, 3.5f, 0.45f }, { 450.0f, 7.0f, 0.8f } };
    static const BloomLevel BloomLevels[] = { { 0.65f, 0.2f, 0.15f, 5.0f, 8.0f, 0.5f }, { 0.65f, 0.32f, 0.15f, 6.0f, 10.0f, 0.5f } };
    static const float FocusRadius = 0.007f; // Largest blur, as a fraction of the height of the screen.

    // PostEffects

    PostEffects::PostEffects(UserConfiguration::GraphicsAPI graphicsAPI, const SamplerLibrary &samplerLibrary) : samplerLibrary(samplerLibrary) {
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
        shadowMapPipeline.reset();
        shadowMaskPipeline.reset();
        waterPipeline.reset();
        occlusionPipeline.reset();
        occlusionBlurPipeline.reset();
        occlusionCompositePipeline.reset();
        reliefSourcePipeline.reset();
        reliefPipeline.reset();
        bounceSourcePipeline.reset();
        bounceGatherPipeline.reset();
        bounceBlurPipeline.reset();
        bounceCompositePipeline.reset();
        focusSourcePipeline.reset();
        focusBlurPipeline.reset();
        focusCompositePipeline.reset();
        bloomExtractPipeline.reset();
        bloomBlurPipeline.reset();
        bloomSpreadPipeline.reset();
        bloomCompositePipeline.reset();
    }

    void PostEffects::createPipelines(RenderWorker *worker, const RenderTarget *colorTarget) {
        if (occlusionPipeline != nullptr) {
            return;
        }

        RenderDevice *device = worker->device;
        if (pipelineLayout == nullptr) {
            PostEffectsDescriptorSet descriptorSet(samplerLibrary);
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
        std::unique_ptr<RenderShader> shadowMapVertexShader = POST_EFFECTS_SHADER(ShadowMapVS, "VSMain");
        std::unique_ptr<RenderShader> shadowMapShader = POST_EFFECTS_SHADER(ShadowMapPS, "PSMain");
        std::unique_ptr<RenderShader> shadowMaskShader = useMSAA ? POST_EFFECTS_SHADER(ShadowMaskPSMS, "PSMain") : POST_EFFECTS_SHADER(ShadowMaskPS, "PSMain");
        std::unique_ptr<RenderShader> waterVertexShader = POST_EFFECTS_SHADER(WaterVS, "VSMain");
        std::unique_ptr<RenderShader> waterShader = POST_EFFECTS_SHADER(WaterPS, "PSMain");
        std::unique_ptr<RenderShader> occlusionShader = POST_EFFECTS_SHADER(OcclusionPS, "PSMain");
        std::unique_ptr<RenderShader> occlusionBlurShader = POST_EFFECTS_SHADER(OcclusionBlurPS, "PSMain");
        std::unique_ptr<RenderShader> occlusionCompositeShader = useMSAA ? POST_EFFECTS_SHADER(OcclusionCompositePSMS, "PSMain") : POST_EFFECTS_SHADER(OcclusionCompositePS, "PSMain");
        std::unique_ptr<RenderShader> reliefSourceShader = POST_EFFECTS_SHADER(ReliefSourcePS, "PSMain");
        std::unique_ptr<RenderShader> reliefShader = POST_EFFECTS_SHADER(ReliefPS, "PSMain");
        std::unique_ptr<RenderShader> bounceSourceShader = useMSAA ? POST_EFFECTS_SHADER(BounceSourcePSMS, "PSMain") : POST_EFFECTS_SHADER(BounceSourcePS, "PSMain");
        std::unique_ptr<RenderShader> bounceGatherShader = POST_EFFECTS_SHADER(BounceGatherPS, "PSMain");
        std::unique_ptr<RenderShader> bounceBlurShader = POST_EFFECTS_SHADER(BounceBlurPS, "PSMain");
        std::unique_ptr<RenderShader> bounceCompositeShader = useMSAA ? POST_EFFECTS_SHADER(BounceCompositePSMS, "PSMain") : POST_EFFECTS_SHADER(BounceCompositePS, "PSMain");
        std::unique_ptr<RenderShader> focusSourceShader = useMSAA ? POST_EFFECTS_SHADER(FocusSourcePSMS, "PSMain") : POST_EFFECTS_SHADER(FocusSourcePS, "PSMain");
        std::unique_ptr<RenderShader> focusBlurShader = POST_EFFECTS_SHADER(FocusBlurPS, "PSMain");
        std::unique_ptr<RenderShader> focusCompositeShader = useMSAA ? POST_EFFECTS_SHADER(FocusCompositePSMS, "PSMain") : POST_EFFECTS_SHADER(FocusCompositePS, "PSMain");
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

        cutoutDesc.renderTargetFormat[0] = ShadowMaskFormat;
        cutoutDesc.pixelShader = shadowMaskShader.get();
        shadowMaskPipeline = device->createGraphicsPipeline(cutoutDesc);

        // Keeps the side of the casters that is farthest from the light, which is the one the shadow starts from.
        cutoutDesc.renderTargetFormat[0] = ShadowMapFormat;
        cutoutDesc.renderTargetBlend[0].blendEnabled = true;
        cutoutDesc.renderTargetBlend[0].dstBlend = RenderBlend::ONE;
        cutoutDesc.renderTargetBlend[0].blendOp = RenderBlendOperation::MAX;
        cutoutDesc.vertexShader = shadowMapVertexShader.get();
        cutoutDesc.pixelShader = shadowMapShader.get();
        shadowMapPipeline = device->createGraphicsPipeline(cutoutDesc);

        pipelineDesc.renderTargetFormat[0] = ReliefFormat;
        pipelineDesc.pixelShader = reliefSourceShader.get();
        reliefSourcePipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.renderTargetFormat[0] = OcclusionFormat;
        pipelineDesc.pixelShader = occlusionShader.get();
        occlusionPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.pixelShader = occlusionBlurShader.get();
        occlusionBlurPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.renderTargetFormat[0] = BounceFormat;
        pipelineDesc.pixelShader = bounceSourceShader.get();
        bounceSourcePipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.pixelShader = bounceGatherShader.get();
        bounceGatherPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.pixelShader = bounceBlurShader.get();
        bounceBlurPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.renderTargetFormat[0] = FocusFormat;
        pipelineDesc.pixelShader = focusSourceShader.get();
        focusSourcePipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.pixelShader = focusBlurShader.get();
        focusBlurPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.renderTargetFormat[0] = BloomFormat;
        pipelineDesc.pixelShader = bloomExtractShader.get();
        bloomExtractPipeline = device->createGraphicsPipeline(pipelineDesc);

        pipelineDesc.pixelShader = bloomBlurShader.get();
        bloomBlurPipeline = device->createGraphicsPipeline(pipelineDesc);

        // Adds the wide halo to the narrow one, so only one of them has to be drawn over the whole scene.
        pipelineDesc.renderTargetBlend[0].blendEnabled = true;
        pipelineDesc.renderTargetBlend[0].srcBlend = RenderBlend::ONE;
        pipelineDesc.renderTargetBlend[0].dstBlend = RenderBlend::ONE;
        pipelineDesc.renderTargetBlend[0].blendOp = RenderBlendOperation::ADD;
        pipelineDesc.pixelShader = bloomCompositeShader.get();
        bloomSpreadPipeline = device->createGraphicsPipeline(pipelineDesc);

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

        // Half leaves the scene as it is, so this one can make it brighter too.
        blend.srcBlend = RenderBlend::DEST_COLOR;
        pipelineDesc.pixelShader = reliefShader.get();
        reliefPipeline = device->createGraphicsPipeline(pipelineDesc);

        // The light that reaches a surface comes back in the color of the surface.
        blend.srcBlend = RenderBlend::DEST_COLOR;
        blend.dstBlend = RenderBlend::ONE;
        pipelineDesc.pixelShader = bounceCompositeShader.get();
        bounceCompositePipeline = device->createGraphicsPipeline(pipelineDesc);

        blend.srcBlend = RenderBlend::SRC_ALPHA;
        blend.dstBlend = RenderBlend::INV_SRC_ALPHA;
        pipelineDesc.pixelShader = focusCompositeShader.get();
        focusCompositePipeline = device->createGraphicsPipeline(pipelineDesc);

        RenderGraphicsPipelineDesc waterDesc = pipelineDesc;
        waterDesc.renderTargetBlend[0].srcBlend = RenderBlend::ONE;
        waterDesc.inputSlots = &positionSlot;
        waterDesc.inputSlotsCount = 1;
        waterDesc.inputElements = &positionElement;
        waterDesc.inputElementsCount = 1;
        waterDesc.vertexShader = waterVertexShader.get();
        waterDesc.pixelShader = waterShader.get();
        waterDesc.depthEnabled = true;
        waterDesc.depthFunction = RenderComparisonFunction::LESS_EQUAL;
        waterPipeline = device->createGraphicsPipeline(waterDesc);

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
        std::unique_ptr<PostEffectsDescriptorSet> descriptorSet = std::make_unique<PostEffectsDescriptorSet>(samplerLibrary, worker->device);
        if (input != nullptr) {
            descriptorSet->setTexture(descriptorSet->gInput, input, RenderTextureLayout::SHADER_READ, inputView);
        }

        if (depthTarget != nullptr) {
            descriptorSet->setTexture(descriptorSet->gDepth, depthTarget->texture.get(), RenderTextureLayout::DEPTH_READ, depthTarget->textureView.get());
        }

        descriptorSets.emplace_back(std::move(descriptorSet));
        return descriptorSets.back()->get();
    }

    RenderDescriptorSet *PostEffects::createDescriptorSet(RenderWorker *worker, const SmallTarget &input) {
        return createDescriptorSet(worker, input.texture.get(), input.textureView.get(), nullptr);
    }

    // Reading the resolved copy is a lot cheaper than reading a multisampled target, especially with Vulkan.
    void PostEffects::drawFromScene(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SmallTarget &target, const RenderPipeline *pipeline, const interop::PostEffectsCB &constants, const ShaderLibrary *shaderLibrary) {
        RenderTarget *colorTarget = fbStorage->colorTarget;
        colorTarget->markForResolve();
        colorTarget->resolveTarget(worker, shaderLibrary);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(colorTarget->getResolvedTexture(), RenderTextureLayout::SHADER_READ));
        drawIntoTarget(worker, target, pipeline, createDescriptorSet(worker, colorTarget->getResolvedTexture(), colorTarget->getResolvedTextureView(), fbStorage->depthTarget), constants);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(colorTarget->texture.get(), RenderTextureLayout::COLOR_WRITE));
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
        drawIntoScene(worker, fbStorage, createDescriptorSet(worker, source.texture.get(), source.textureView.get(), fbStorage->depthTarget), pipeline, constants);
    }

    void PostEffects::drawIntoScene(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, RenderDescriptorSet *descriptorSet, const RenderPipeline *pipeline, const interop::PostEffectsCB &constants) {
        const RenderTarget *colorTarget = fbStorage->colorTarget;
        worker->commandList->setFramebuffer(fbStorage->colorWriteDepthRead.get());
        worker->commandList->setPipeline(pipeline);
        worker->commandList->setGraphicsPipelineLayout(pipelineLayout.get());
        worker->commandList->setGraphicsDescriptorSet(descriptorSet, 0);
        worker->commandList->setGraphicsPushConstants(0, &constants);
        worker->commandList->setViewports(RenderViewport(0.0f, 0.0f, float(colorTarget->width), float(colorTarget->height)));
        worker->commandList->setScissors(RenderRect(0, 0, int32_t(colorTarget->width), int32_t(colorTarget->height)));
        worker->commandList->drawInstanced(3, 1, 0, 0);
    }

    void PostEffects::drawAgain(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SmallTarget &target, const RenderPipeline *pipeline, const SceneDraws &sceneDraws, const std::vector<SceneDraws::Draw> &draws, interop::PostEffectsCB constants, bool clear) {
        const float scale = float(constants.scale);
        RenderDescriptorSet *descriptorSet = createDescriptorSet(worker, nullptr, nullptr, fbStorage->depthTarget);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(target.texture.get(), RenderTextureLayout::COLOR_WRITE));
        worker->commandList->setFramebuffer(target.framebuffer.get());
        if (clear) {
            worker->commandList->clearColor(0, RenderColor());
        }

        worker->commandList->setViewports(RenderViewport(sceneDraws.viewport.x / scale, sceneDraws.viewport.y / scale, sceneDraws.viewport.width / scale, sceneDraws.viewport.height / scale));
        worker->commandList->setScissors(RenderRect(0, 0, int32_t(target.width), int32_t(target.height)));
        drawTriangles(worker, pipeline, descriptorSet, sceneDraws, draws, constants);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(target.texture.get(), RenderTextureLayout::SHADER_READ));
    }

    void PostEffects::drawTriangles(RenderWorker *worker, const RenderPipeline *pipeline, RenderDescriptorSet *descriptorSet, const SceneDraws &sceneDraws, const std::vector<SceneDraws::Draw> &draws, interop::PostEffectsCB constants) {
        const float fogMul = constants.fogMul;
        const float fogOffset = constants.fogOffset;
        const RenderInputSlot positionSlot(0, sizeof(interop::float4));
        worker->commandList->setPipeline(pipeline);
        worker->commandList->setGraphicsPipelineLayout(pipelineLayout.get());
        worker->commandList->setGraphicsDescriptorSet(descriptorSet, 0);
        worker->commandList->setVertexBuffers(0, &sceneDraws.positionView, 1, &positionSlot);
        worker->commandList->setIndexBuffer(&sceneDraws.indexView);
        for (const SceneDraws::Draw &draw : draws) {
            constants.positionScale = draw.positionScale;
            constants.positionOffset = draw.positionOffset;
            constants.fogMul = draw.fog ? fogMul : 0.0f;
            constants.fogOffset = draw.fog ? fogOffset : 0.0f;
            worker->commandList->setGraphicsPushConstants(0, &constants);
            worker->commandList->drawIndexedInstanced(draw.indexCount, 1, draw.indexStart, 0, 0);
        }
    }

    void PostEffects::drawShadowMaps(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneDraws &sceneDraws, interop::PostEffectsCB constants) {
        // From the clip space of the scene to view space, in units of the distance from the camera. Matches viewPosition() in the shader.
        const float targetWidth = float(fbStorage->colorTarget->width);
        const float targetHeight = float(fbStorage->colorTarget->height);
        const RenderViewport &viewport = sceneDraws.viewport;
        const float viewX = constants.tanHalfFovY * targetWidth / targetHeight;
        const float viewY = constants.tanHalfFovY;
        const interop::float2 viewScale = { viewX * viewport.width / targetWidth, viewY * viewport.height / targetHeight };
        const interop::float2 viewOffset = { viewX * ((2.0f * viewport.x + viewport.width) / targetWidth - 1.0f), viewY * (1.0f - (2.0f * viewport.y + viewport.height) / targetHeight) };
        const RenderInputSlot positionSlot(0, sizeof(interop::float4));
        const RenderColor empty(ShadowMapEmpty, 0.0f, 0.0f, 0.0f);
        setupTarget(worker, shadowMapTarget, interop::ShadowMapSize * interop::ShadowMapCount, interop::ShadowMapSize, ShadowMapFormat, "Shadow Maps");
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(shadowMapTarget.texture.get(), RenderTextureLayout::COLOR_WRITE));
        worker->commandList->setFramebuffer(shadowMapTarget.framebuffer.get());
        worker->commandList->clearColor(0, empty);
        worker->commandList->setPipeline(shadowMapPipeline.get());
        worker->commandList->setGraphicsPipelineLayout(pipelineLayout.get());
        worker->commandList->setVertexBuffers(0, &sceneDraws.positionView, 1, &positionSlot);
        worker->commandList->setIndexBuffer(&sceneDraws.indexView);
        for (uint32_t i = 0; i < interop::ShadowMapCount; i++) {
            const int32_t size = int32_t(interop::ShadowMapSize);
            const int32_t left = size * int32_t(i);
            worker->commandList->setViewports(RenderViewport(float(left), 0.0f, float(size), float(size)));
            worker->commandList->setScissors(RenderRect(left, 0, left + size, size));
            constants.shadowMapIndex = i;
            for (const SceneDraws::Draw &draw : sceneDraws.shadowCasters) {
                constants.positionScale = { draw.positionScale.x * viewScale.x, draw.positionScale.y * viewScale.y };
                constants.positionOffset = { draw.positionOffset.x * viewScale.x + viewOffset.x, draw.positionOffset.y * viewScale.y + viewOffset.y };
                constants.strength = draw.strength;
                worker->commandList->setGraphicsPushConstants(0, &constants);
                worker->commandList->drawIndexedInstanced(draw.indexCount, 1, draw.indexStart, 0, 0);
            }
        }

        worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(shadowMapTarget.texture.get(), RenderTextureLayout::SHADER_READ));
    }

    float PostEffects::secondsSinceStart() const {
        return std::fmod(std::chrono::duration<float>(std::chrono::steady_clock::now() - startTime).count(), 3600.0f);
    }

    void PostEffects::recordLighting(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, const SceneDraws &sceneDraws, uint8_t ambientOcclusionLevel, uint8_t contactShadowLevel, uint8_t cloudShadowLevel, uint8_t globalIlluminationLevel, const SceneSpace &space, const ShaderLibrary *shaderLibrary) {
        const RenderTarget *colorTarget = fbStorage->colorTarget;
        createPipelines(worker, colorTarget);

        interop::PostEffectsCB constants = {};
        constants.depthAdd = projection.depthAdd;
        constants.depthMul = projection.depthMul;
        constants.tanHalfFovY = projection.tanHalfFovY;
        constants.fogMul = projection.fogMul;
        constants.fogOffset = projection.fogOffset;
        constants.scale = std::max(uint32_t(std::lround(colorTarget->height / OcclusionHeight)), 1U);

        if (ambientOcclusionLevel > 0) {
            const OcclusionLevel &values = OcclusionLevels[std::min(uint32_t(ambientOcclusionLevel), 2U) - 1];
            constants.radius = values.radius;
            constants.strength = values.strength;
        }

        const bool shadowsUsed = (contactShadowLevel > 0) && !sceneDraws.shadowCasters.empty();
        if (shadowsUsed || (cloudShadowLevel > 0) || (globalIlluminationLevel > 0)) {
            constants.lightDirection = space.lightDirection;
            constants.lightRight = space.lightRight;
            constants.shadowOrigin = { space.cameraPosition.y, space.cameraPosition.z };
            constants.worldUp = space.worldUp;
        }

        if (shadowsUsed) {
            constants.shadowStrength = ShadowLevels[std::min(uint32_t(contactShadowLevel), 2U) - 1].strength;
        }

        if (cloudShadowLevel > 0) {
            constants.backgroundWeight = CloudLevels[std::min(uint32_t(cloudShadowLevel), 2U) - 1];
        }

        constants.time = secondsSinceStart();

        const bool occlusionUsed = (constants.strength > 0.0f) || (constants.shadowStrength > 0.0f) || (constants.backgroundWeight > 0.0f);
        if (!occlusionUsed && (globalIlluminationLevel == 0)) {
            return;
        }

        const uint32_t width = (colorTarget->width + constants.scale - 1) / constants.scale;
        const uint32_t height = (colorTarget->height + constants.scale - 1) / constants.scale;
        setupTarget(worker, occlusionDepthTarget, width, height, OcclusionDepthFormat, "Ambient Occlusion Depth");
        drawIntoTarget(worker, occlusionDepthTarget, occlusionDepthPipeline.get(), createDescriptorSet(worker, nullptr, nullptr, fbStorage->depthTarget), constants);
        if (!sceneDraws.cutouts.empty()) {
            drawAgain(worker, fbStorage, occlusionDepthTarget, occlusionCutoutPipeline.get(), sceneDraws, sceneDraws.cutouts, constants);
        }

        if (occlusionUsed) {
            drawOcclusion(worker, fbStorage, sceneDraws, constants);
        }

        // After the occlusion, so surfaces in the shadow bounce less light.
        if (globalIlluminationLevel > 0) {
            drawBouncedLight(worker, fbStorage, constants, globalIlluminationLevel, shaderLibrary);
        }
    }

    void PostEffects::drawOcclusion(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneDraws &sceneDraws, const interop::PostEffectsCB &constants) {
        setupTarget(worker, occlusionTargets[0], occlusionDepthTarget.width, occlusionDepthTarget.height, OcclusionFormat, "Ambient Occlusion #0");
        setupTarget(worker, occlusionTargets[1], occlusionDepthTarget.width, occlusionDepthTarget.height, OcclusionFormat, "Ambient Occlusion #1");
        const bool shadowsUsed = (constants.shadowStrength > 0.0f);
        const bool maskUsed = shadowsUsed || (constants.backgroundWeight > 0.0f);
        if (maskUsed) {
            interop::PostEffectsCB maskConstants = constants;
            maskConstants.scale = 1;
            maskConstants.strength = 1.0f;
            setupTarget(worker, shadowMaskTarget, fbStorage->colorTarget->width, fbStorage->colorTarget->height, ShadowMaskFormat, "Shadow Mask");
            drawAgain(worker, fbStorage, shadowMaskTarget, shadowMaskPipeline.get(), sceneDraws, sceneDraws.shadowCasters, maskConstants, true);
            if (shadowsUsed && !sceneDraws.water.empty()) {
                maskConstants.strength = interop::ShadowMaskWater;
                drawAgain(worker, fbStorage, shadowMaskTarget, shadowMaskPipeline.get(), sceneDraws, sceneDraws.water, maskConstants);
            }

            if (!sceneDraws.cloudless.empty()) {
                maskConstants.strength = interop::ShadowMaskCloudless;
                drawAgain(worker, fbStorage, shadowMaskTarget, shadowMaskPipeline.get(), sceneDraws, sceneDraws.cloudless, maskConstants);
            }
        }

        if (shadowsUsed) {
            drawShadowMaps(worker, fbStorage, sceneDraws, constants);
        }

        // The shaders don't read the maps they don't need, but there must be a texture there anyway.
        auto addShadows = [&](RenderDescriptorSet *descriptorSet) {
            const SmallTarget &map = shadowsUsed ? shadowMapTarget : occlusionDepthTarget;
            const SmallTarget &mask = maskUsed ? shadowMaskTarget : occlusionDepthTarget;
            PostEffectsDescriptorSet &textures = *descriptorSets.back();
            textures.setTexture(textures.gSecondInput, map.texture.get(), RenderTextureLayout::SHADER_READ, map.textureView.get());
            textures.setTexture(textures.gThirdInput, mask.texture.get(), RenderTextureLayout::SHADER_READ, mask.textureView.get());
            return descriptorSet;
        };

        drawIntoTarget(worker, occlusionTargets[0], occlusionPipeline.get(), addShadows(createDescriptorSet(worker, occlusionDepthTarget)), constants);
        interop::PostEffectsCB blurConstants = constants;
        blurConstants.directionX = 1;
        drawIntoTarget(worker, occlusionTargets[1], occlusionBlurPipeline.get(), createDescriptorSet(worker, occlusionTargets[0]), blurConstants);
        blurConstants.directionX = 4;
        drawIntoTarget(worker, occlusionTargets[0], occlusionBlurPipeline.get(), createDescriptorSet(worker, occlusionTargets[1]), blurConstants);
        drawIntoScene(worker, fbStorage, addShadows(createDescriptorSet(worker, occlusionTargets[0].texture.get(), occlusionTargets[0].textureView.get(), fbStorage->depthTarget)), occlusionCompositePipeline.get(), constants);
    }

    void PostEffects::drawBouncedLight(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, interop::PostEffectsCB constants, uint8_t level, const ShaderLibrary *shaderLibrary) {
        const RenderTarget *colorTarget = fbStorage->colorTarget;
        const BounceLevel &values = BounceLevels[std::min(uint32_t(level), 2U) - 1];
        const uint32_t occlusionScale = constants.scale;

        // The brightness of the textures works as the height of their bumps, and the light of the shadows hits them.
        interop::PostEffectsCB reliefConstants = constants;
        reliefConstants.strength = values.relief;
        setupTarget(worker, reliefTarget, colorTarget->width, colorTarget->height, ReliefFormat, "Relief");
        drawFromScene(worker, fbStorage, reliefTarget, reliefSourcePipeline.get(), reliefConstants, shaderLibrary);
        RenderDescriptorSet *reliefSet = createDescriptorSet(worker, occlusionDepthTarget);
        const SmallTarget &mask = (constants.shadowStrength > 0.0f) ? shadowMaskTarget : occlusionDepthTarget;
        descriptorSets.back()->setTexture(descriptorSets.back()->gSecondInput, reliefTarget.texture.get(), RenderTextureLayout::SHADER_READ, reliefTarget.textureView.get());
        descriptorSets.back()->setTexture(descriptorSets.back()->gThirdInput, mask.texture.get(), RenderTextureLayout::SHADER_READ, mask.textureView.get());
        drawIntoScene(worker, fbStorage, reliefSet, reliefPipeline.get(), reliefConstants);

        constants.radius = values.radius;
        constants.strength = values.strength;

        const uint32_t width = (occlusionDepthTarget.width + BounceScale - 1) / BounceScale;
        const uint32_t height = (occlusionDepthTarget.height + BounceScale - 1) / BounceScale;
        constants.scale = std::max(uint32_t(std::lround(colorTarget->height / BounceSourceHeight)), 1U);
        setupTarget(worker, bounceSourceTarget, (colorTarget->width + constants.scale - 1) / constants.scale, (colorTarget->height + constants.scale - 1) / constants.scale, BounceFormat, "Bounced Light Source");
        setupTarget(worker, bounceTargets[0], width, height, BounceFormat, "Bounced Light #0");
        setupTarget(worker, bounceTargets[1], width, height, BounceFormat, "Bounced Light #1");
        drawFromScene(worker, fbStorage, bounceSourceTarget, bounceSourcePipeline.get(), constants, shaderLibrary);

        constants.scale = BounceScale;
        RenderDescriptorSet *gatherSet = createDescriptorSet(worker, occlusionDepthTarget);
        descriptorSets.back()->setTexture(descriptorSets.back()->gSecondInput, bounceSourceTarget.texture.get(), RenderTextureLayout::SHADER_READ, bounceSourceTarget.textureView.get());
        drawIntoTarget(worker, bounceTargets[0], bounceGatherPipeline.get(), gatherSet, constants);

        // The first one averages the sample pattern out and the second one, with its samples farther apart, smooths the rest.
        constants.scale = 1;
        drawIntoTarget(worker, bounceTargets[1], bounceBlurPipeline.get(), createDescriptorSet(worker, bounceTargets[0]), constants);
        constants.scale = 3;
        drawIntoTarget(worker, bounceTargets[0], bounceBlurPipeline.get(), createDescriptorSet(worker, bounceTargets[1]), constants);
        constants.scale = occlusionScale * BounceScale;
        drawIntoScene(worker, fbStorage, bounceTargets[0], bounceCompositePipeline.get(), constants);
    }

    void PostEffects::recordWater(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, const SceneDraws &sceneDraws, uint8_t level, const SceneSpace &space, const ShaderLibrary *shaderLibrary) {
        const RenderTarget *colorTarget = fbStorage->colorTarget;
        createPipelines(worker, colorTarget);

        interop::PostEffectsCB constants = {};
        constants.depthAdd = projection.depthAdd;
        constants.depthMul = projection.depthMul;
        constants.tanHalfFovY = projection.tanHalfFovY;
        constants.fogMul = projection.fogMul;
        constants.fogOffset = projection.fogOffset;

        // The scene that the water reflects: its colors and its distances.
        constants.scale = std::max(uint32_t(std::lround(colorTarget->height / WaterSourceHeight)), 1U);
        constants.radius = 1.0f;
        setupTarget(worker, waterSourceTarget, (colorTarget->width + constants.scale - 1) / constants.scale, (colorTarget->height + constants.scale - 1) / constants.scale, FocusFormat, "Water Source");
        drawFromScene(worker, fbStorage, waterSourceTarget, focusSourcePipeline.get(), constants, shaderLibrary);
        constants.scale = std::max(uint32_t(std::lround(colorTarget->height / OcclusionHeight)), 1U);
        setupTarget(worker, waterDistanceTarget, (colorTarget->width + constants.scale - 1) / constants.scale, (colorTarget->height + constants.scale - 1) / constants.scale, OcclusionDepthFormat, "Water Distances");
        drawIntoTarget(worker, waterDistanceTarget, occlusionDepthPipeline.get(), createDescriptorSet(worker, nullptr, nullptr, fbStorage->depthTarget), constants);

        const WaterLevel &values = WaterLevels[std::min(uint32_t(level), 2U) - 1];
        constants.strength = values.strength;
        constants.shadowStrength = values.sun;
        constants.directionX = colorTarget->width;
        constants.directionY = colorTarget->height;
        constants.lightDirection = space.lightDirection;
        constants.worldUp = space.worldUp;
        constants.time = secondsSinceStart();

        // Position of the camera along the horizontal axes of the shader.
        auto dot = [](const interop::float3 &a, const interop::float3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
        const interop::float3 &l = space.lightDirection;
        const interop::float3 &u = space.worldUp;
        const float height = dot(l, u);
        const float length = std::max(std::sqrt(1.0f - height * height), 1e-3f);
        const interop::float3 a = { (l.x - u.x * height) / length, (l.y - u.y * height) / length, (l.z - u.z * height) / length };
        const interop::float3 b = { u.y * a.z - u.z * a.y, u.z * a.x - u.x * a.z, u.x * a.y - u.y * a.x };
        const interop::float3 &r = space.lightRight;
        const interop::float3 lightUp = { l.y * r.z - l.z * r.y, l.z * r.x - l.x * r.z, l.x * r.y - l.y * r.x };
        auto cameraAlong = [&](const interop::float3 &axis) { return space.cameraPosition.x * dot(axis, l) + space.cameraPosition.y * dot(axis, r) + space.cameraPosition.z * dot(axis, lightUp); };
        constants.shadowOrigin = { cameraAlong(a), cameraAlong(b) };

        RenderDescriptorSet *descriptorSet = createDescriptorSet(worker, waterSourceTarget);
        descriptorSets.back()->setTexture(descriptorSets.back()->gSecondInput, waterDistanceTarget.texture.get(), RenderTextureLayout::SHADER_READ, waterDistanceTarget.textureView.get());
        worker->commandList->setFramebuffer(fbStorage->colorWriteDepthRead.get());
        worker->commandList->setViewports(sceneDraws.viewport);
        worker->commandList->setScissors(RenderRect(0, 0, int32_t(colorTarget->width), int32_t(colorTarget->height)));
        drawTriangles(worker, waterPipeline.get(), descriptorSet, sceneDraws, sceneDraws.water, constants);
    }

    void PostEffects::recordDepthOfField(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, float focusDistance, float strength, const ShaderLibrary *shaderLibrary) {
        const RenderTarget *colorTarget = fbStorage->colorTarget;
        createPipelines(worker, colorTarget);

        interop::PostEffectsCB constants = {};
        constants.depthAdd = projection.depthAdd;
        constants.depthMul = projection.depthMul;
        constants.focusDistance = focusDistance;
        constants.strength = strength;
        constants.scale = std::max(uint32_t(std::lround(colorTarget->height / FocusHeight)), 1U);

        const uint32_t width = (colorTarget->width + constants.scale - 1) / constants.scale;
        const uint32_t height = (colorTarget->height + constants.scale - 1) / constants.scale;
        constants.radius = FocusRadius * float(height);
        setupTarget(worker, focusTargets[0], width, height, FocusFormat, "Depth of Field #0");
        setupTarget(worker, focusTargets[1], width, height, FocusFormat, "Depth of Field #1");
        drawFromScene(worker, fbStorage, focusTargets[0], focusSourcePipeline.get(), constants, shaderLibrary);
        drawIntoTarget(worker, focusTargets[1], focusBlurPipeline.get(), createDescriptorSet(worker, focusTargets[0]), constants);
        drawIntoScene(worker, fbStorage, focusTargets[1], focusCompositePipeline.get(), constants);
    }

    void PostEffects::recordBloom(RenderWorker *worker, const RenderFramebufferStorage *fbStorage, const SceneProjection &projection, uint8_t level, const ShaderLibrary *shaderLibrary) {
        const RenderTarget *colorTarget = fbStorage->colorTarget;
        createPipelines(worker, colorTarget);

        interop::PostEffectsCB constants = {};
        constants.fogMul = projection.fogMul;
        constants.fogOffset = projection.fogOffset;
        constants.scale = std::max(uint32_t(std::lround(colorTarget->height / BloomHeight)), 1U);

        const BloomLevel &values = BloomLevels[std::min(uint32_t(level), 2U) - 1];
        constants.threshold = values.threshold;
        constants.backgroundWeight = values.backgroundWeight;

        const uint32_t width = (colorTarget->width + constants.scale - 1) / constants.scale;
        const uint32_t height = (colorTarget->height + constants.scale - 1) / constants.scale;
        setupTarget(worker, bloomTargets[0], width, height, BloomFormat, "Bloom #0");
        setupTarget(worker, bloomTargets[1], width, height, BloomFormat, "Bloom #1");

        setupTarget(worker, wideBloomTargets[0], (width + WideBloomScale - 1) / WideBloomScale, (height + WideBloomScale - 1) / WideBloomScale, BloomFormat, "Wide Bloom #0");
        setupTarget(worker, wideBloomTargets[1], wideBloomTargets[0].width, wideBloomTargets[0].height, BloomFormat, "Wide Bloom #1");
        drawFromScene(worker, fbStorage, bloomTargets[0], bloomExtractPipeline.get(), constants, shaderLibrary);

        // The wide halo starts from the narrow one, in a smaller buffer that keeps it cheap.
        const uint32_t sceneScale = constants.scale;
        auto blur = [&](const SmallTarget &source, const SmallTarget &temporary, const SmallTarget &target, float sigma, uint32_t scale) {
            constants.sigma = sigma;
            constants.scale = scale;
            constants.directionX = 1;
            constants.directionY = 0;
            drawIntoTarget(worker, temporary, bloomBlurPipeline.get(), createDescriptorSet(worker, source), constants);
            constants.scale = 1;
            constants.directionX = 0;
            constants.directionY = 1;
            drawIntoTarget(worker, target, bloomBlurPipeline.get(), createDescriptorSet(worker, temporary), constants);
        };

        blur(bloomTargets[0], bloomTargets[1], bloomTargets[0], values.sigma, 1);
        blur(bloomTargets[0], wideBloomTargets[1], wideBloomTargets[0], values.wideSigma, WideBloomScale);
        constants.scale = WideBloomScale;
        constants.strength = values.wideStrength;
        drawIntoTarget(worker, bloomTargets[0], bloomSpreadPipeline.get(), createDescriptorSet(worker, wideBloomTargets[0]), constants);
        constants.scale = sceneScale;
        constants.strength = values.strength;
        drawIntoScene(worker, fbStorage, bloomTargets[0], bloomCompositePipeline.get(), constants);
    }
};
