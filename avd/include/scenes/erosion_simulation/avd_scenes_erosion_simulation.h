#ifndef AVD_SCENES_EROSION_SIMULATION_H
#define AVD_SCENES_EROSION_SIMULATION_H

#include "common/avd_fps_camera.h"
#include "scenes/avd_scenes_base.h"
#include "vulkan/avd_vulkan_image.h"

typedef enum {
    AVD_EROSION_TERRAIN_STATE_NEEDS_GENERATION,
    AVD_EROSION_TERRAIN_STATE_GENERATING,
    AVD_EROSION_TERRAIN_STATE_COPYING,
    AVD_EROSION_TERRAIN_STATE_READY,
} AVD_ErosionTerrainState;

typedef enum {
    AVD_EROSION_TERRAIN_RENDER_STATE_EMPTY,
    AVD_EROSION_TERRAIN_RENDER_STATE_READY,
} AVD_ErosionTerrainRenderState;

typedef struct {
    uint32_t resolutionIndex;
    uint32_t seed;
    AVD_ErosionTerrainState state;
    AVD_ErosionTerrainRenderState renderState;
    bool requested;
} AVD_ErosionTerrainGeneration;

typedef struct AVD_SceneErosionSimulation {
    AVD_SceneType type;

    AVD_RenderableText title;
    AVD_RenderableText status;
    AVD_FpsCamera camera;
    bool terrainLodEnabled;

    AVD_VulkanImage terrainGenerationHeightmap;
    AVD_VulkanImage terrainHeightmap;
    VkCommandBuffer terrainComputeCommandBuffer;
    VkFence terrainWorkFence;

    VkPipelineLayout computePipelineLayout;
    VkPipeline computePipeline;
    VkPipelineLayout graphicsPipelineLayout;
    VkPipeline graphicsPipeline;

    AVD_ErosionTerrainGeneration terrainGeneration;
} AVD_SceneErosionSimulation;

bool avdSceneErosionSimulationInit(struct AVD_AppState *appState, union AVD_Scene *scene);
bool avdSceneErosionSimulationRender(struct AVD_AppState *appState, union AVD_Scene *scene);
bool avdSceneErosionSimulationUpdate(struct AVD_AppState *appState, union AVD_Scene *scene);
void avdSceneErosionSimulationDestroy(struct AVD_AppState *appState, union AVD_Scene *scene);
bool avdSceneErosionSimulationLoad(struct AVD_AppState *appState, union AVD_Scene *scene, const char **statusMessage, float *progress);
void avdSceneErosionSimulationInputEvent(struct AVD_AppState *appState, union AVD_Scene *scene, AVD_InputEvent *event);

bool avdSceneErosionSimulationCheckIntegrity(struct AVD_AppState *appState, const char **statusMessage);
bool avdSceneErosionSimulationRegisterApi(AVD_SceneAPI *api);

#endif // AVD_SCENES_EROSION_SIMULATION_H
