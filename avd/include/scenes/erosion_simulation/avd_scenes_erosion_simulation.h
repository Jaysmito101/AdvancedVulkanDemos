#ifndef AVD_SCENES_EROSION_SIMULATION_H
#define AVD_SCENES_EROSION_SIMULATION_H

#include "common/avd_fps_camera.h"
#include "scenes/avd_scenes_base.h"
#include "vulkan/avd_vulkan_buffer.h"
#include "vulkan/avd_vulkan_image.h"

#define AVD_EROSION_RENDER_BUFFER_COUNT 2

typedef enum {
    AVD_EROSION_TERRAIN_IDLE,
    AVD_EROSION_TERRAIN_GENERATING,
    AVD_EROSION_TERRAIN_ERODING,
} AVD_ErosionTerrainState;

typedef enum {
    AVD_EROSION_WATERSHED,
    AVD_EROSION_BEDLOAD,
    AVD_EROSION_RUNOFF,
    AVD_EROSION_THERMAL,
    AVD_EROSION_WIND,
    AVD_EROSION_CREEP,
    AVD_EROSION_COAST,
    AVD_EROSION_TROUGH,
    AVD_EROSION_FLUTES,
    AVD_EROSION_TERRACES,
    AVD_EROSION_DEBRIS,
    AVD_EROSION_GLACIER,
    AVD_EROSION_KARST,
    AVD_EROSION_CANYON,
    AVD_EROSION_SPIRES,
    AVD_EROSION_FINS,
    AVD_EROSION_MODEL_COUNT
} AVD_ErosionModel;

typedef struct {
    AVD_ErosionModel type;
    union {
        struct { int incisionRateLevel; } watershed;
        struct { int mobilityLevel; } bedload;
        struct { int rainfallLevel; bool raining; } runoff;
        struct { int reposeSlopeLevel; } thermal;
        struct { int windSpeedLevel; } wind;
        struct { int diffusivityLevel; } creep;
        struct { int seaLevelAdjustmentLevel; } coast;
        struct { int valleyWidthLevel; } trough;
        struct { int grooveSpacingLevel; } flutes;
        struct { int layerSpacingLevel; } terraces;
        struct { int stormStrengthLevel; } debris;
        struct { int snowlineLevel; } glacier;
        struct { int rechargeLevel; } karst;
        struct { int cutDepthLevel; } canyon;
        struct { int capSpacingLevel; } spires;
        struct { int finSpacingLevel; } fins;
    } value;
} AVD_ErosionParameter;

typedef struct {
    uint32_t seed;
    bool requested;
    AVD_ErosionTerrainState state;
} AVD_ErosionTerrainGeneration;

typedef struct {
    uint32_t operation;
    uint32_t seed;
    AVD_ErosionParameter parameter; 
    uint32_t iteration;
} AVD_ErosionJob;

typedef struct {
    AVD_ErosionJob runningJob; 
    AVD_ErosionParameter parameter; 
    uint32_t completedSteps;
    bool playing;
} AVD_ErosionSimulation;

typedef struct {
    AVD_VulkanImage originalHeightmap;
    AVD_VulkanImage bed;
    AVD_VulkanImage water;
    AVD_VulkanImage sediment;
    AVD_VulkanImage discharge;
    AVD_VulkanImage sedimentFlux;
} AVD_ErosionWorkBuffer;

typedef struct {
    AVD_ErosionWorkBuffer work;
    AVD_VulkanImage renderHeightmaps[AVD_EROSION_RENDER_BUFFER_COUNT];
    int frontIndex;
} AVD_ErosionTerrain;

typedef struct AVD_SceneErosionSimulation {
    AVD_SceneType type;

    AVD_RenderableText title;
    AVD_RenderableText status;
    AVD_FpsCamera camera;
    bool terrainLodEnabled;
    bool statusNeedsUpdate;
    uint32_t statusGridResolution;

    AVD_ErosionTerrainGeneration terrainGeneration;
    AVD_ErosionSimulation simulation;
    AVD_ErosionTerrain terrain;
    AVD_VulkanBuffer tileIndices;
    VkCommandBuffer terrainComputeCommandBuffer;
    VkFence terrainWorkFence;
    VkFence backBufferFence; 

    VkPipelineLayout computePipelineLayout;
    VkPipeline computePipeline;
    VkPipelineLayout graphicsPipelineLayout;
    VkPipeline graphicsPipeline;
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
