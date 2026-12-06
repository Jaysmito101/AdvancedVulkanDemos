#include "scenes/erosion_simulation/avd_scenes_erosion_simulation.h"

#include "avd_application.h"
#include "core/avd_utils.h"
#include "geom/avd_3d_matrices.h"
#include "math/avd_math_base.h"
#include "scenes/avd_scenes.h"
#include "vulkan/avd_vulkan_pipeline_utils.h"

#define AVD_EROSION_TERRAIN_MIN_RESOLUTION              512u
#define AVD_EROSION_TERRAIN_MAX_RESOLUTION_INDEX        8u
#define AVD_EROSION_TERRAIN_BINDLESS_DESCRIPTOR_INDEX   17u
#define AVD_EROSION_TERRAIN_SIZE                        9.5f
#define AVD_EROSION_TERRAIN_HEIGHT_SCALE                1.25f
#define AVD_EROSION_TERRAIN_CAMERA_HORIZONTAL_LIMIT     (AVD_EROSION_TERRAIN_SIZE * 0.75f)
#define AVD_EROSION_TERRAIN_CAMERA_MAX_HEIGHT           AVD_EROSION_TERRAIN_SIZE
#define AVD_EROSION_TERRAIN_MIN_RENDER_GRID_RESOLUTION  128u
#define AVD_EROSION_TERRAIN_RENDER_GRID_RESOLUTION_STEP 16u
#define AVD_EROSION_TERRAIN_FOV_DEGREES                 55.0f
#define AVD_EROSION_TERRAIN_LOD_TARGET_CELL_PIXELS      1.5f

typedef struct {
    uint32_t seed;
    uint32_t heightmapDescriptorIndex;
} AVD_ErosionTerrainGenerationPushConstants;

typedef struct {
    AVD_Matrix4x4 viewProjectionMatrix;
    uint32_t gridResolution;
    uint32_t textureResolution;
    float terrainSize;
    float heightScale;
    uint32_t heightmapDescriptorIndex;
} AVD_ErosionTerrainDrawPushConstants;

static AVD_SceneErosionSimulation *PRIV_avdSceneErosionSimulationGetTypePtr(AVD_Scene *scene)
{
    AVD_ASSERT(scene != NULL);
    AVD_ASSERT(scene->type == AVD_SCENE_TYPE_EROSION_SIMULATION);
    return &scene->erosionSimulation;
}

static void PRIV_avdSceneErosionSimulationResetCamera(AVD_SceneErosionSimulation *erosionSimulation)
{
    AVD_ASSERT(erosionSimulation != NULL);

    avdFpsCameraInit(&erosionSimulation->camera);
    avdFpsCameraSetPositionBounds(
        &erosionSimulation->camera,
        avdVec3(
            -AVD_EROSION_TERRAIN_CAMERA_HORIZONTAL_LIMIT,
            AVD_EROSION_TERRAIN_HEIGHT_SCALE + 0.15f,
            -AVD_EROSION_TERRAIN_CAMERA_HORIZONTAL_LIMIT),
        avdVec3(
            AVD_EROSION_TERRAIN_CAMERA_HORIZONTAL_LIMIT,
            AVD_EROSION_TERRAIN_CAMERA_MAX_HEIGHT,
            AVD_EROSION_TERRAIN_CAMERA_HORIZONTAL_LIMIT));
    avdFpsCameraSetPitchLimits(&erosionSimulation->camera, avdVec2(-AVD_PI * 0.45f, -avdDeg2Rad(2.0f)));
    avdFpsCameraSetPosition(&erosionSimulation->camera, avdVec3(8.8f, 7.0f, 9.6f));
    avdFpsCameraLookAt(
        &erosionSimulation->camera,
        avdVec3(0.0f, 0.35f, 0.0f),
        avdVec3(0.0f, 1.0f, 0.0f));
    erosionSimulation->camera.moveSpeed = 3.0f;
}

static bool PRIV_avdSceneErosionSimulationCreateWorkFence(
    AVD_AppState *appState,
    AVD_SceneErosionSimulation *erosionSimulation)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(erosionSimulation != NULL);

    erosionSimulation->terrainWorkFence = VK_NULL_HANDLE;
    VkFenceCreateInfo fenceCreateInfo   = {
          .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
          .flags = VK_FENCE_CREATE_SIGNALED_BIT,
    };
    AVD_CHECK_VK_RESULT(
        vkCreateFence(
            appState->vulkan.device,
            &fenceCreateInfo,
            NULL,
            &erosionSimulation->terrainWorkFence),
        "Failed to create the terrain work fence\n");
    AVD_DEBUG_VK_SET_OBJECT_NAME(
        VK_OBJECT_TYPE_FENCE,
        erosionSimulation->terrainWorkFence,
        "[Fence][Scene]:ErosionSimulation/TerrainWork");

    return true;
}

static bool PRIV_avdSceneErosionSimulationCreateTerrainComputeCommandBuffer(
    AVD_AppState *appState,
    AVD_SceneErosionSimulation *erosionSimulation)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(erosionSimulation != NULL);

    erosionSimulation->terrainComputeCommandBuffer = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo allocateInfo       = {
              .sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
              .commandPool        = appState->vulkan.computeCommandPool,
              .level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
              .commandBufferCount = 1,
    };
    AVD_CHECK_VK_RESULT(
        vkAllocateCommandBuffers(
            appState->vulkan.device,
            &allocateInfo,
            &erosionSimulation->terrainComputeCommandBuffer),
        "Failed to allocate the terrain compute command buffer\n");
    AVD_DEBUG_VK_SET_OBJECT_NAME(
        VK_OBJECT_TYPE_COMMAND_BUFFER,
        erosionSimulation->terrainComputeCommandBuffer,
        "[CommandBuffer][Scene]:ErosionSimulation/TerrainGeneration");

    return true;
}

static bool PRIV_avdSceneErosionSimulationCreateHeightmapImage(
    AVD_AppState *appState,
    AVD_VulkanImage *heightmap,
    uint32_t resolution,
    VkImageUsageFlags usage,
    const char *label)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(heightmap != NULL);
    AVD_ASSERT(resolution > 0);

    AVD_VulkanImageCreateInfo imageCreateInfo = avdVulkanImageGetDefaultCreateInfo(
        resolution,
        resolution,
        VK_FORMAT_R16_UNORM,
        usage,
        label);
    uint32_t queueFamilyIndices[2] = {
        (uint32_t)appState->vulkan.graphicsQueueFamilyIndex,
        (uint32_t)appState->vulkan.computeQueueFamilyIndex,
    };
    if (queueFamilyIndices[0] != queueFamilyIndices[1]) {
        imageCreateInfo.sharingMode           = VK_SHARING_MODE_CONCURRENT;
        imageCreateInfo.queueFamilyIndexCount = (uint32_t)AVD_ARRAY_COUNT(queueFamilyIndices);
        imageCreateInfo.pQueueFamilyIndices   = queueFamilyIndices;
    }
    imageCreateInfo.samplerAddressMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    imageCreateInfo.samplerFilter      = VK_FILTER_NEAREST;

    return avdVulkanImageCreate(&appState->vulkan, heightmap, imageCreateInfo);
}

static bool PRIV_avdSceneErosionSimulationUpdateTerrainImageDescriptor(
    AVD_AppState *appState,
    const AVD_VulkanImage *heightmap,
    AVD_VulkanDescriptorType descriptorType,
    VkImageLayout imageLayout)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(heightmap != NULL);
    AVD_ASSERT(heightmap->initialized);
    AVD_ASSERT(descriptorType < AVD_VULKAN_DESCRIPTOR_TYPE_COUNT);
    AVD_ASSERT(AVD_EROSION_TERRAIN_BINDLESS_DESCRIPTOR_INDEX < AVD_VULKAN_DESCRIPTOR_COUNT_PER_TYPE);

    VkDescriptorImageInfo imageInfo = avdVulkanImageSubresourceGetDescriptorInfo(
        &heightmap->defaultSubresource,
        imageLayout);
    VkWriteDescriptorSet descriptorWrite = {0};
    AVD_CHECK(avdWriteImageDescriptorSet(
        &descriptorWrite,
        appState->vulkan.bindlessDescriptorSet,
        (uint32_t)descriptorType,
        avdVulkanToVkDescriptorType(descriptorType),
        &imageInfo));
    descriptorWrite.dstArrayElement = AVD_EROSION_TERRAIN_BINDLESS_DESCRIPTOR_INDEX;
    vkUpdateDescriptorSets(appState->vulkan.device, 1, &descriptorWrite, 0, NULL);
    return true;
}

static bool PRIV_avdSceneErosionSimulationReplaceTerrainImage(
    AVD_AppState *appState,
    AVD_VulkanImage *heightmap,
    uint32_t resolution,
    VkImageUsageFlags usage,
    const char *label,
    AVD_VulkanDescriptorType descriptorType,
    VkImageLayout imageLayout)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(heightmap != NULL);
    AVD_ASSERT(resolution > 0);

    AVD_VulkanImage newHeightmap = {0};
    AVD_CHECK(PRIV_avdSceneErosionSimulationCreateHeightmapImage(
        appState,
        &newHeightmap,
        resolution,
        usage,
        label));

    avdVulkanWaitIdle(&appState->vulkan);
    avdVulkanImageDestroy(&appState->vulkan, heightmap);
    *heightmap = newHeightmap;
    AVD_CHECK(PRIV_avdSceneErosionSimulationUpdateTerrainImageDescriptor(
        appState,
        heightmap,
        descriptorType,
        imageLayout));

    return true;
}

static bool PRIV_avdSceneErosionSimulationCreateTerrainImages(
    AVD_AppState *appState,
    AVD_SceneErosionSimulation *erosionSimulation,
    uint32_t resolution)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(erosionSimulation != NULL);
    AVD_ASSERT(resolution > 0);
    AVD_ASSERT(AVD_EROSION_TERRAIN_BINDLESS_DESCRIPTOR_INDEX < AVD_VULKAN_DESCRIPTOR_COUNT_PER_TYPE);

    AVD_VulkanImage newTerrainGenerationHeightmap = {0};
    AVD_VulkanImage newTerrainHeightmap           = {0};
    if (!PRIV_avdSceneErosionSimulationCreateHeightmapImage(
            appState,
            &newTerrainGenerationHeightmap,
            resolution,
            VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
            "Scene/ErosionSimulation/TerrainGenerationHeightmap")) {
        return false;
    }
    if (!PRIV_avdSceneErosionSimulationCreateHeightmapImage(
            appState,
            &newTerrainHeightmap,
            resolution,
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            "Scene/ErosionSimulation/TerrainHeightmap")) {
        avdVulkanImageDestroy(&appState->vulkan, &newTerrainGenerationHeightmap);
        return false;
    }

    avdVulkanWaitIdle(&appState->vulkan);
    avdVulkanImageDestroy(&appState->vulkan, &erosionSimulation->terrainGenerationHeightmap);
    avdVulkanImageDestroy(&appState->vulkan, &erosionSimulation->terrainHeightmap);
    erosionSimulation->terrainGenerationHeightmap    = newTerrainGenerationHeightmap;
    erosionSimulation->terrainHeightmap              = newTerrainHeightmap;
    erosionSimulation->terrainGeneration.state       = AVD_EROSION_TERRAIN_STATE_NEEDS_GENERATION;
    erosionSimulation->terrainGeneration.requested   = true;
    erosionSimulation->terrainGeneration.renderState = AVD_EROSION_TERRAIN_RENDER_STATE_EMPTY;

    AVD_CHECK(PRIV_avdSceneErosionSimulationUpdateTerrainImageDescriptor(
        appState,
        &erosionSimulation->terrainGenerationHeightmap,
        AVD_VULKAN_DESCRIPTOR_TYPE_STORAGE_IMAGE,
        VK_IMAGE_LAYOUT_GENERAL));
    AVD_CHECK(PRIV_avdSceneErosionSimulationUpdateTerrainImageDescriptor(
        appState,
        &erosionSimulation->terrainHeightmap,
        AVD_VULKAN_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));

    return true;
}

static bool PRIV_avdSceneErosionSimulationGenerateTerrain(
    AVD_AppState *appState,
    AVD_SceneErosionSimulation *erosionSimulation)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(erosionSimulation != NULL);
    AVD_ASSERT(erosionSimulation->terrainGenerationHeightmap.initialized);
    AVD_ASSERT(erosionSimulation->terrainWorkFence != VK_NULL_HANDLE);
    AVD_ASSERT(erosionSimulation->terrainComputeCommandBuffer != VK_NULL_HANDLE);
    AVD_ASSERT(erosionSimulation->terrainGeneration.state != AVD_EROSION_TERRAIN_STATE_GENERATING);
    AVD_ASSERT(erosionSimulation->terrainGeneration.state != AVD_EROSION_TERRAIN_STATE_COPYING);

    AVD_Vulkan *vulkan                         = &appState->vulkan;
    erosionSimulation->terrainGeneration.state = AVD_EROSION_TERRAIN_STATE_NEEDS_GENERATION;

    AVD_CHECK_VK_RESULT(
        vkResetCommandBuffer(erosionSimulation->terrainComputeCommandBuffer, 0),
        "Failed to reset the terrain compute command buffer\n");

    VkCommandBuffer commandBuffer      = erosionSimulation->terrainComputeCommandBuffer;
    VkCommandBufferBeginInfo beginInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    AVD_CHECK_VK_RESULT(vkBeginCommandBuffer(commandBuffer, &beginInfo), "Failed to begin terrain compute command buffer\n");

    // The generation image is fully overwritten, so discard its previous contents.
    AVD_CHECK(avdVulkanImageTransitionLayout(
        &erosionSimulation->terrainGenerationHeightmap,
        commandBuffer,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_GENERAL,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        NULL));

    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, erosionSimulation->computePipeline);
    vkCmdBindDescriptorSets(
        commandBuffer,
        VK_PIPELINE_BIND_POINT_COMPUTE,
        erosionSimulation->computePipelineLayout,
        0,
        1,
        &appState->vulkan.bindlessDescriptorSet,
        0,
        NULL);

    AVD_ErosionTerrainGenerationPushConstants pushConstants = {
        .seed                     = erosionSimulation->terrainGeneration.seed,
        .heightmapDescriptorIndex = AVD_EROSION_TERRAIN_BINDLESS_DESCRIPTOR_INDEX,
    };
    vkCmdPushConstants(
        commandBuffer,
        erosionSimulation->computePipelineLayout,
        VK_SHADER_STAGE_COMPUTE_BIT,
        0,
        sizeof(pushConstants),
        &pushConstants);

    uint32_t workgroupCount = (erosionSimulation->terrainGenerationHeightmap.info.width + 15u) / 16u;
    vkCmdDispatch(commandBuffer, workgroupCount, workgroupCount, 1);

    // Leave the generated image ready for the next compute-queue transfer copy.
    AVD_CHECK(avdVulkanImageTransitionLayout(
        &erosionSimulation->terrainGenerationHeightmap,
        commandBuffer,
        VK_IMAGE_LAYOUT_GENERAL,
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        NULL));

    AVD_CHECK_VK_RESULT(vkEndCommandBuffer(commandBuffer), "Failed to end terrain compute command buffer\n");

    // Update polls this fence before re-recording the command buffer for the copy.
    VkSubmitInfo submitInfo = {
        .sType              = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers    = &commandBuffer,
    };
    AVD_CHECK_VK_RESULT(
        vkResetFences(vulkan->device, 1, &erosionSimulation->terrainWorkFence),
        "Failed to reset the terrain work fence\n");
    AVD_DEBUG_VK_QUEUE_BEGIN_LABEL(vulkan->computeQueue, NULL, "[Queue][Scene]:ErosionSimulation/TerrainGeneration");
    VkResult submitResult = vkQueueSubmit(vulkan->computeQueue, 1, &submitInfo, erosionSimulation->terrainWorkFence);
    AVD_DEBUG_VK_QUEUE_END_LABEL(vulkan->computeQueue);
    AVD_CHECK_VK_RESULT(submitResult, "Failed to submit terrain generation to the compute queue\n");

    erosionSimulation->terrainGeneration.state     = AVD_EROSION_TERRAIN_STATE_GENERATING;
    erosionSimulation->terrainGeneration.requested = false;
    return true;
}

static bool PRIV_avdSceneErosionSimulationCopyTerrainToRenderImage(
    AVD_AppState *appState,
    AVD_SceneErosionSimulation *erosionSimulation,
    uint32_t resolution)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(erosionSimulation != NULL);
    AVD_ASSERT(erosionSimulation->terrainGenerationHeightmap.initialized);
    AVD_ASSERT(erosionSimulation->terrainHeightmap.initialized);
    AVD_ASSERT(erosionSimulation->terrainComputeCommandBuffer != VK_NULL_HANDLE);
    AVD_ASSERT(erosionSimulation->terrainGeneration.state == AVD_EROSION_TERRAIN_STATE_GENERATING);
    AVD_ASSERT(resolution == erosionSimulation->terrainHeightmap.info.width);
    AVD_ASSERT(erosionSimulation->terrainHeightmap.info.width == erosionSimulation->terrainGenerationHeightmap.info.width);
    AVD_ASSERT(erosionSimulation->terrainHeightmap.info.height == erosionSimulation->terrainGenerationHeightmap.info.height);

    VkCommandBuffer commandBuffer = erosionSimulation->terrainComputeCommandBuffer;
    AVD_CHECK_VK_RESULT(
        vkResetCommandBuffer(commandBuffer, 0),
        "Failed to reset the terrain compute command buffer before copying\n");

    VkCommandBufferBeginInfo beginInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    AVD_CHECK_VK_RESULT(vkBeginCommandBuffer(commandBuffer, &beginInfo), "Failed to begin terrain copy command buffer\n");

    VkImageLayout oldRenderLayout       = erosionSimulation->terrainGeneration.renderState == AVD_EROSION_TERRAIN_RENDER_STATE_EMPTY
                                              ? VK_IMAGE_LAYOUT_UNDEFINED
                                              : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkPipelineStageFlags oldRenderStage = erosionSimulation->terrainGeneration.renderState == AVD_EROSION_TERRAIN_RENDER_STATE_EMPTY
                                              ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                                              : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    AVD_CHECK(avdVulkanImageTransitionLayout(
        &erosionSimulation->terrainHeightmap,
        commandBuffer,
        oldRenderLayout,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        oldRenderStage,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        NULL));

    VkImageCopy copyRegion = {
        .srcSubresource = {
            .aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT,
            .mipLevel       = 0,
            .baseArrayLayer = 0,
            .layerCount     = 1,
        },
        .dstSubresource = {
            .aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT,
            .mipLevel       = 0,
            .baseArrayLayer = 0,
            .layerCount     = 1,
        },
        .extent = {
            .width  = resolution,
            .height = resolution,
            .depth  = 1,
        },
    };
    vkCmdCopyImage(
        commandBuffer,
        erosionSimulation->terrainGenerationHeightmap.image,
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        erosionSimulation->terrainHeightmap.image,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1,
        &copyRegion);

    AVD_CHECK(avdVulkanImageTransitionLayout(
        &erosionSimulation->terrainHeightmap,
        commandBuffer,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
        NULL));

    AVD_CHECK_VK_RESULT(vkEndCommandBuffer(commandBuffer), "Failed to end terrain copy command buffer\n");

    AVD_Vulkan *vulkan      = &appState->vulkan;
    VkSubmitInfo submitInfo = {
        .sType              = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers    = &commandBuffer,
    };
    AVD_CHECK_VK_RESULT(
        vkResetFences(vulkan->device, 1, &erosionSimulation->terrainWorkFence),
        "Failed to reset the terrain work fence before copying\n");
    AVD_DEBUG_VK_QUEUE_BEGIN_LABEL(vulkan->computeQueue, NULL, "[Queue][Scene]:ErosionSimulation/TerrainCopy");
    VkResult submitResult = vkQueueSubmit(vulkan->computeQueue, 1, &submitInfo, erosionSimulation->terrainWorkFence);
    AVD_DEBUG_VK_QUEUE_END_LABEL(vulkan->computeQueue);
    AVD_CHECK_VK_RESULT(submitResult, "Failed to submit terrain copy to the compute queue\n");

    erosionSimulation->terrainGeneration.state = AVD_EROSION_TERRAIN_STATE_COPYING;
    return true;
}

static uint32_t PRIV_avdSceneErosionSimulationGetRenderGridResolution(
    const AVD_SceneErosionSimulation *erosionSimulation,
    uint32_t textureResolution,
    uint32_t viewportHeight)
{
    AVD_ASSERT(erosionSimulation != NULL);

    if (!erosionSimulation->terrainLodEnabled || viewportHeight == 0) {
        return textureResolution;
    }

    AVD_Vector3 terrainCenter = avdVec3(0.0f, AVD_EROSION_TERRAIN_HEIGHT_SCALE * 0.5f, 0.0f);
    float cameraDistance      = avdVec3Length(avdVec3Subtract(erosionSimulation->camera.cameraPosition, terrainCenter));
    cameraDistance            = avdMax(cameraDistance, 0.1f);

    float verticalFieldOfView = avdDeg2Rad(AVD_EROSION_TERRAIN_FOV_DEGREES);
    float pixelsPerWorldUnit  = (float)viewportHeight /
                               (2.0f * avdTan(verticalFieldOfView * 0.5f) * cameraDistance);
    float desiredGridResolution = AVD_EROSION_TERRAIN_SIZE * pixelsPerWorldUnit /
                                  AVD_EROSION_TERRAIN_LOD_TARGET_CELL_PIXELS;
    if (desiredGridResolution >= (float)textureResolution) {
        return textureResolution;
    }
    if (desiredGridResolution <= (float)AVD_EROSION_TERRAIN_MIN_RENDER_GRID_RESOLUTION) {
        return AVD_MIN(textureResolution, AVD_EROSION_TERRAIN_MIN_RENDER_GRID_RESOLUTION);
    }

    uint32_t gridResolution = (uint32_t)desiredGridResolution;
    if ((float)gridResolution < desiredGridResolution) {
        gridResolution++;
    }
    gridResolution = avdRoundUpToMultipleU32(
        gridResolution,
        AVD_EROSION_TERRAIN_RENDER_GRID_RESOLUTION_STEP);
    return AVD_MIN(gridResolution, textureResolution);
}

static void PRIV_avdSceneErosionSimulationFormatStatusText(
    const AVD_SceneErosionSimulation *erosionSimulation,
    uint32_t viewportHeight,
    char *statusText,
    size_t statusTextSize)
{
    AVD_ASSERT(erosionSimulation != NULL);
    AVD_ASSERT(statusText != NULL);
    AVD_ASSERT(statusTextSize > 0);

    uint32_t resolution           = AVD_EROSION_TERRAIN_MIN_RESOLUTION << erosionSimulation->terrainGeneration.resolutionIndex;
    uint32_t renderGridResolution = PRIV_avdSceneErosionSimulationGetRenderGridResolution(
        erosionSimulation,
        resolution,
        viewportHeight);
    const char *generationStatus = erosionSimulation->terrainGeneration.state == AVD_EROSION_TERRAIN_STATE_GENERATING
                                       ? "generating"
                                   : erosionSimulation->terrainGeneration.state == AVD_EROSION_TERRAIN_STATE_COPYING
                                       ? "copying"
                                   : erosionSimulation->terrainGeneration.state == AVD_EROSION_TERRAIN_STATE_READY &&
                                           erosionSimulation->terrainGeneration.renderState == AVD_EROSION_TERRAIN_RENDER_STATE_READY
                                       ? "ready"
                                       : "preparing";
    snprintf(
        statusText,
        statusTextSize,
        "R16_UNORM terrain: %u x %u  |  seed %u\n"
        "W/A/S/D move  Q/E up/down  Arrows or left-drag look\n"
        "Wheel zoom  [ / ] resolution  R regenerate  Esc menu\n"
        "Home reset camera  L toggle LOD\n"
        "Terrain: %s  |  LOD %s  |  grid %u x %u",
        resolution,
        resolution,
        erosionSimulation->terrainGeneration.seed,
        generationStatus,
        erosionSimulation->terrainLodEnabled ? "on" : "off",
        renderGridResolution,
        renderGridResolution);
}

static bool PRIV_avdSceneErosionSimulationUpdateStatusText(
    AVD_AppState *appState,
    AVD_SceneErosionSimulation *erosionSimulation)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(erosionSimulation != NULL);

    char statusText[256] = {0};
    PRIV_avdSceneErosionSimulationFormatStatusText(
        erosionSimulation,
        appState->renderer.sceneFramebuffer.height,
        statusText,
        sizeof(statusText));

    AVD_CHECK(avdRenderableTextUpdate(
        &erosionSimulation->status,
        &appState->fontRenderer,
        &appState->vulkan,
        statusText));
    return true;
}

bool avdSceneErosionSimulationCheckIntegrity(struct AVD_AppState *appState, const char **statusMessage)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(statusMessage != NULL);
    *statusMessage = NULL;

    if (!appState->vulkan.supportedFeatures.shaderStorageImageExtendedFormats) {
        *statusMessage = "The selected GPU does not support 16-bit storage images required by this terrain.";
        return false;
    }

    VkFormatFeatureFlags requiredFormatFeatures = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT |
                                                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                                  VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
                                                  VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if (!avdVulkanImageSupportsFormatFeatures(&appState->vulkan, VK_FORMAT_R16_UNORM, requiredFormatFeatures)) {
        *statusMessage = "The selected GPU cannot generate, copy, and sample the R16_UNORM terrain heightmap.";
        return false;
    }

    return true;
}

bool avdSceneErosionSimulationRegisterApi(AVD_SceneAPI *api)
{
    AVD_ASSERT(api != NULL);

    api->checkIntegrity = avdSceneErosionSimulationCheckIntegrity;
    api->init           = avdSceneErosionSimulationInit;
    api->render         = avdSceneErosionSimulationRender;
    api->update         = avdSceneErosionSimulationUpdate;
    api->destroy        = avdSceneErosionSimulationDestroy;
    api->load           = avdSceneErosionSimulationLoad;
    api->inputEvent     = avdSceneErosionSimulationInputEvent;

    api->displayName    = "Erosion Simulation";
    api->id             = "ErosionSimulation";
    api->thumbnailAsset = "DeccerCubes";

    return true;
}

bool avdSceneErosionSimulationInit(struct AVD_AppState *appState, union AVD_Scene *scene)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(scene != NULL);

    AVD_SceneErosionSimulation *erosionSimulation        = PRIV_avdSceneErosionSimulationGetTypePtr(scene);
    erosionSimulation->terrainGeneration.resolutionIndex = 1;
    erosionSimulation->terrainGeneration.seed            = 1;
    erosionSimulation->terrainGeneration.state           = AVD_EROSION_TERRAIN_STATE_NEEDS_GENERATION;
    erosionSimulation->terrainGeneration.requested       = true;
    erosionSimulation->terrainLodEnabled                 = true;
    erosionSimulation->terrainGeneration.renderState     = AVD_EROSION_TERRAIN_RENDER_STATE_EMPTY;

    PRIV_avdSceneErosionSimulationResetCamera(erosionSimulation);

    char initialStatusText[256] = {0};
    uint32_t initialResolution  = AVD_EROSION_TERRAIN_MIN_RESOLUTION << erosionSimulation->terrainGeneration.resolutionIndex;
    PRIV_avdSceneErosionSimulationFormatStatusText(
        erosionSimulation,
        appState->renderer.sceneFramebuffer.height,
        initialStatusText,
        sizeof(initialStatusText));

    AVD_CHECK(avdRenderableTextCreate(
        &erosionSimulation->title,
        &appState->fontRenderer,
        &appState->vulkan,
        "ShantellSansBold",
        "Erosion Simulation",
        42.0f));
    AVD_CHECK(avdRenderableTextCreate(
        &erosionSimulation->status,
        &appState->fontRenderer,
        &appState->vulkan,
        "RobotoCondensedRegular",
        initialStatusText,
        19.0f));

    AVD_CHECK(PRIV_avdSceneErosionSimulationCreateTerrainImages(
        appState,
        erosionSimulation,
        initialResolution));

    AVD_CHECK(avdPipelineUtilsCreateComputeLayoutAndPipeline(
        &erosionSimulation->computePipelineLayout,
        &erosionSimulation->computePipeline,
        appState->vulkan.device,
        (VkDescriptorSetLayout[]){appState->vulkan.bindlessDescriptorSetLayout},
        1,
        sizeof(AVD_ErosionTerrainGenerationPushConstants),
        "ErosionTerrainComp",
        NULL));

    AVD_VulkanPipelineCreationInfo graphicsPipelineInfo = {0};
    avdPipelineUtilsPipelineCreationInfoInit(&graphicsPipelineInfo);
    graphicsPipelineInfo.enableDepthTest = true;
    graphicsPipelineInfo.enableBlend     = false;
    AVD_CHECK(avdPipelineUtilsCreateGraphicsLayoutAndPipeline(
        &erosionSimulation->graphicsPipelineLayout,
        &erosionSimulation->graphicsPipeline,
        appState->vulkan.device,
        (VkDescriptorSetLayout[]){appState->vulkan.bindlessDescriptorSetLayout},
        1,
        sizeof(AVD_ErosionTerrainDrawPushConstants),
        appState->renderer.sceneFramebuffer.renderPass,
        (uint32_t)appState->renderer.sceneFramebuffer.colorAttachments.count,
        "ErosionTerrainVert",
        "ErosionTerrainFrag",
        NULL,
        &graphicsPipelineInfo));

    AVD_CHECK(PRIV_avdSceneErosionSimulationCreateTerrainComputeCommandBuffer(appState, erosionSimulation));
    AVD_CHECK(PRIV_avdSceneErosionSimulationCreateWorkFence(appState, erosionSimulation));

    return true;
}

void avdSceneErosionSimulationDestroy(struct AVD_AppState *appState, union AVD_Scene *scene)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(scene != NULL);

    AVD_SceneErosionSimulation *erosionSimulation = PRIV_avdSceneErosionSimulationGetTypePtr(scene);

    avdVulkanWaitIdle(&appState->vulkan);
    if (erosionSimulation->terrainComputeCommandBuffer != VK_NULL_HANDLE) {
        vkFreeCommandBuffers(
            appState->vulkan.device,
            appState->vulkan.computeCommandPool,
            1,
            &erosionSimulation->terrainComputeCommandBuffer);
        erosionSimulation->terrainComputeCommandBuffer = VK_NULL_HANDLE;
    }
    if (erosionSimulation->terrainWorkFence != VK_NULL_HANDLE) {
        vkDestroyFence(appState->vulkan.device, erosionSimulation->terrainWorkFence, NULL);
        erosionSimulation->terrainWorkFence = VK_NULL_HANDLE;
    }
    avdVulkanImageDestroy(&appState->vulkan, &erosionSimulation->terrainGenerationHeightmap);
    avdVulkanImageDestroy(&appState->vulkan, &erosionSimulation->terrainHeightmap);
    avdRenderableTextDestroy(&erosionSimulation->title, &appState->vulkan);
    avdRenderableTextDestroy(&erosionSimulation->status, &appState->vulkan);

    vkDestroyPipeline(appState->vulkan.device, erosionSimulation->computePipeline, NULL);
    vkDestroyPipelineLayout(appState->vulkan.device, erosionSimulation->computePipelineLayout, NULL);
    vkDestroyPipeline(appState->vulkan.device, erosionSimulation->graphicsPipeline, NULL);
    vkDestroyPipelineLayout(appState->vulkan.device, erosionSimulation->graphicsPipelineLayout, NULL);
}

bool avdSceneErosionSimulationLoad(struct AVD_AppState *appState, union AVD_Scene *scene, const char **statusMessage, float *progress)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(scene != NULL);
    AVD_ASSERT(statusMessage != NULL);
    AVD_ASSERT(progress != NULL);

    *statusMessage = "Terrain compute and render pipelines are ready";
    *progress      = 1.0f;
    return true;
}

void avdSceneErosionSimulationInputEvent(struct AVD_AppState *appState, union AVD_Scene *scene, AVD_InputEvent *event)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(scene != NULL);
    AVD_ASSERT(event != NULL);

    AVD_SceneErosionSimulation *erosionSimulation = PRIV_avdSceneErosionSimulationGetTypePtr(scene);
    if (event->type == AVD_INPUT_EVENT_KEY && event->key.action == GLFW_PRESS) {
        if (event->key.key == GLFW_KEY_ESCAPE) {
            avdSceneManagerSwitchToScene(
                &appState->sceneManager,
                AVD_SCENE_TYPE_MAIN_MENU,
                appState);
            return;
        }
        if (event->key.key == GLFW_KEY_HOME) {
            PRIV_avdSceneErosionSimulationResetCamera(erosionSimulation);
        } else if (event->key.key == GLFW_KEY_L) {
            erosionSimulation->terrainLodEnabled = !erosionSimulation->terrainLodEnabled;
        } else if (event->key.key == GLFW_KEY_LEFT_BRACKET && erosionSimulation->terrainGeneration.resolutionIndex > 0) {
            erosionSimulation->terrainGeneration.resolutionIndex--;
        } else if (event->key.key == GLFW_KEY_RIGHT_BRACKET &&
                   erosionSimulation->terrainGeneration.resolutionIndex < AVD_EROSION_TERRAIN_MAX_RESOLUTION_INDEX) {
            erosionSimulation->terrainGeneration.resolutionIndex++;
        } else if (event->key.key == GLFW_KEY_R) {
            erosionSimulation->terrainGeneration.seed++;
            erosionSimulation->terrainGeneration.requested = true;
        }
    } else if ((event->type == AVD_INPUT_EVENT_MOUSE_MOVE && appState->input.mouseButtonState[GLFW_MOUSE_BUTTON_LEFT]) ||
               event->type == AVD_INPUT_EVENT_MOUSE_SCROLL) {
        avdFpsCameraOnInputEvent(&erosionSimulation->camera, event, &appState->input);
    }
}

bool avdSceneErosionSimulationUpdate(struct AVD_AppState *appState, union AVD_Scene *scene)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(scene != NULL);

    AVD_SceneErosionSimulation *erosionSimulation = PRIV_avdSceneErosionSimulationGetTypePtr(scene);
    if (erosionSimulation->terrainGeneration.state == AVD_EROSION_TERRAIN_STATE_GENERATING) {
        VkResult fenceStatus = vkGetFenceStatus(
            appState->vulkan.device,
            erosionSimulation->terrainWorkFence);
        if (fenceStatus == VK_SUCCESS) {
            uint32_t requestedResolution =
                AVD_EROSION_TERRAIN_MIN_RESOLUTION << erosionSimulation->terrainGeneration.resolutionIndex;
            if (requestedResolution != erosionSimulation->terrainGenerationHeightmap.info.width) {
                erosionSimulation->terrainGeneration.state     = AVD_EROSION_TERRAIN_STATE_NEEDS_GENERATION;
                erosionSimulation->terrainGeneration.requested = true;
            } else {
                if (erosionSimulation->terrainHeightmap.info.width != erosionSimulation->terrainGenerationHeightmap.info.width) {
                    AVD_CHECK(PRIV_avdSceneErosionSimulationReplaceTerrainImage(
                        appState,
                        &erosionSimulation->terrainHeightmap,
                        erosionSimulation->terrainGenerationHeightmap.info.width,
                        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                        "Scene/ErosionSimulation/TerrainHeightmap",
                        AVD_VULKAN_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));
                    erosionSimulation->terrainGeneration.renderState = AVD_EROSION_TERRAIN_RENDER_STATE_EMPTY;
                } else if (erosionSimulation->terrainGeneration.renderState == AVD_EROSION_TERRAIN_RENDER_STATE_READY) {
                    // Keep the old terrain visible during generation; wait only at the short publish step.
                    AVD_CHECK_VK_RESULT(
                        vkQueueWaitIdle(appState->vulkan.graphicsQueue),
                        "Failed to wait for terrain rendering before copying\n");
                }
                AVD_CHECK(PRIV_avdSceneErosionSimulationCopyTerrainToRenderImage(
                    appState,
                    erosionSimulation,
                    requestedResolution));
            }
        } else if (fenceStatus != VK_NOT_READY) {
            AVD_CHECK_VK_RESULT(fenceStatus, "Failed to query terrain work completion\n");
        }
    }

    if (erosionSimulation->terrainGeneration.state == AVD_EROSION_TERRAIN_STATE_COPYING) {
        VkResult fenceStatus = vkGetFenceStatus(appState->vulkan.device, erosionSimulation->terrainWorkFence);
        if (fenceStatus == VK_SUCCESS) {
            erosionSimulation->terrainGeneration.state       = AVD_EROSION_TERRAIN_STATE_READY;
            erosionSimulation->terrainGeneration.renderState = AVD_EROSION_TERRAIN_RENDER_STATE_READY;
        } else if (fenceStatus != VK_NOT_READY) {
            AVD_CHECK_VK_RESULT(fenceStatus, "Failed to query terrain copy completion\n");
        }
    }

    if (erosionSimulation->terrainGeneration.state != AVD_EROSION_TERRAIN_STATE_GENERATING &&
        erosionSimulation->terrainGeneration.state != AVD_EROSION_TERRAIN_STATE_COPYING) {
        uint32_t requestedResolution = AVD_EROSION_TERRAIN_MIN_RESOLUTION << erosionSimulation->terrainGeneration.resolutionIndex;
        if (erosionSimulation->terrainGenerationHeightmap.info.width != requestedResolution) {
            AVD_CHECK(PRIV_avdSceneErosionSimulationReplaceTerrainImage(
                appState,
                &erosionSimulation->terrainGenerationHeightmap,
                requestedResolution,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                "Scene/ErosionSimulation/TerrainGenerationHeightmap",
                AVD_VULKAN_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                VK_IMAGE_LAYOUT_GENERAL));
            erosionSimulation->terrainGeneration.state     = AVD_EROSION_TERRAIN_STATE_NEEDS_GENERATION;
            erosionSimulation->terrainGeneration.requested = true;
        }

        if (erosionSimulation->terrainGeneration.requested) {
            AVD_CHECK(PRIV_avdSceneErosionSimulationGenerateTerrain(appState, erosionSimulation));
        }
    }

    AVD_CHECK(PRIV_avdSceneErosionSimulationUpdateStatusText(appState, erosionSimulation));

    avdFpsCameraUpdate(
        &erosionSimulation->camera,
        &appState->input,
        (AVD_Float)appState->framerate.deltaTime);

    return true;
}

bool avdSceneErosionSimulationRender(struct AVD_AppState *appState, union AVD_Scene *scene)
{
    AVD_ASSERT(appState != NULL);
    AVD_ASSERT(scene != NULL);

    AVD_SceneErosionSimulation *erosionSimulation = PRIV_avdSceneErosionSimulationGetTypePtr(scene);
    AVD_VulkanRenderer *renderer                  = &appState->renderer;
    VkCommandBuffer commandBuffer                 = avdVulkanRendererGetCurrentCmdBuffer(renderer);

    AVD_CHECK(avdBeginSceneRenderPass(commandBuffer, renderer));

    float frameWidth               = (float)renderer->sceneFramebuffer.width;
    float frameHeight              = (float)renderer->sceneFramebuffer.height;
    AVD_Matrix4x4 projectionMatrix = avdMatPerspective(
        avdDeg2Rad(55.0f),
        frameWidth / frameHeight,
        0.1f,
        100.0f);
    projectionMatrix.m[5] = -projectionMatrix.m[5];
    if (erosionSimulation->terrainGeneration.state != AVD_EROSION_TERRAIN_STATE_COPYING &&
        erosionSimulation->terrainGeneration.renderState == AVD_EROSION_TERRAIN_RENDER_STATE_READY) {
        uint32_t textureResolution = erosionSimulation->terrainHeightmap.info.width;
        uint32_t gridResolution    = PRIV_avdSceneErosionSimulationGetRenderGridResolution(
            erosionSimulation,
            textureResolution,
            renderer->sceneFramebuffer.height);
        uint32_t verticesPerRow                           = gridResolution * 6u;
        AVD_ErosionTerrainDrawPushConstants pushConstants = {
            .viewProjectionMatrix     = avdMat4x4Multiply(projectionMatrix, erosionSimulation->camera.matrix),
            .gridResolution           = gridResolution,
            .textureResolution        = textureResolution,
            .terrainSize              = AVD_EROSION_TERRAIN_SIZE,
            .heightScale              = AVD_EROSION_TERRAIN_HEIGHT_SCALE,
            .heightmapDescriptorIndex = AVD_EROSION_TERRAIN_BINDLESS_DESCRIPTOR_INDEX,
        };

        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, erosionSimulation->graphicsPipeline);
        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            erosionSimulation->graphicsPipelineLayout,
            0,
            1,
            &appState->vulkan.bindlessDescriptorSet,
            0,
            NULL);
        vkCmdPushConstants(
            commandBuffer,
            erosionSimulation->graphicsPipelineLayout,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            sizeof(pushConstants),
            &pushConstants);
        vkCmdDraw(
            commandBuffer,
            verticesPerRow,
            gridResolution,
            0,
            0);
    }

    float titleWidth   = 0.0f;
    float titleHeight  = 0.0f;
    float statusWidth  = 0.0f;
    float statusHeight = 0.0f;
    avdRenderableTextGetSize(&erosionSimulation->title, &titleWidth, &titleHeight);
    avdRenderableTextGetSize(&erosionSimulation->status, &statusWidth, &statusHeight);
    (void)titleWidth;
    (void)statusWidth;

    avdRenderText(
        &appState->vulkan,
        &appState->fontRenderer,
        &erosionSimulation->title,
        commandBuffer,
        30.0f,
        frameHeight - titleHeight - 24.0f,
        1.0f,
        0.98f, 0.98f, 0.94f, 1.0f,
        renderer->sceneFramebuffer.width,
        renderer->sceneFramebuffer.height);
    avdRenderText(
        &appState->vulkan,
        &appState->fontRenderer,
        &erosionSimulation->status,
        commandBuffer,
        30.0f,
        statusHeight + 20.0f,
        1.0f,
        0.92f, 0.91f, 0.82f, 0.95f,
        renderer->sceneFramebuffer.width,
        renderer->sceneFramebuffer.height);

    AVD_CHECK(avdEndSceneRenderPass(commandBuffer));
    return true;
}
