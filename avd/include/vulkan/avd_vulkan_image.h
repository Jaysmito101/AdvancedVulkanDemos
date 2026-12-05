#ifndef AVD_VULKAN_IMAGE_H
#define AVD_VULKAN_IMAGE_H

#include "vulkan/avd_vulkan_base.h"

typedef struct {
    VkFormat format;
    VkImageUsageFlags usage;
    VkImageCreateFlags flags;
    VkSharingMode sharingMode;
    uint32_t queueFamilyIndexCount;
    const uint32_t *pQueueFamilyIndices;

    VkSamplerAddressMode samplerAddressMode;
    VkFilter samplerFilter;

    AVD_Bool skipDefaultSubresourceCreation;

    char label[128];

    uint32_t width;
    uint32_t height;
    uint32_t depth;
    uint32_t arrayLayers;
    uint32_t mipLevels;
} AVD_VulkanImageCreateInfo;

typedef struct {
    AVD_Bool initialized;

    VkImageView imageView;
    VkSampler sampler;
    VkImageSubresourceRange subresourceRange;
} AVD_VulkanImageSubresource;

typedef struct {
    AVD_Bool initialized;

    bool usingConversionExtension;
    VkImageSubresourceRange subresourceRange;

    struct {
        AVD_VulkanImageSubresource rgb;
        VkSamplerYcbcrConversion conversion;
        VkSampler sampler;
    } conv;

    struct {
        AVD_VulkanImageSubresource luma;
        AVD_VulkanImageSubresource chroma;
    } raw;
} AVD_VulkanImageYCbCrSubresource;

typedef struct {
    AVD_Bool initialized;

    VkImage image;
    VkSampler sampler;
    VkDeviceMemory memory;

    AVD_VulkanImageSubresource defaultSubresource;

    AVD_VulkanImageCreateInfo info;
} AVD_VulkanImage;

AVD_VulkanImageCreateInfo avdVulkanImageGetDefaultCreateInfo(uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage, const char *label);
// Checks the required flags in the format's optimal-tiling feature set.
bool avdVulkanImageSupportsFormatFeatures(AVD_Vulkan *vulkan, VkFormat format, VkFormatFeatureFlags requiredFeatures);
AVD_Bool avdVulkanImageIsFormatBiplanar(VkFormat format);
AVD_Bool avdVulkanImageIsFormatTriplanar(VkFormat format);
AVD_Bool avdVulkanImageGetPlaneFormats(VkFormat format, AVD_Size planeIndex, VkFormat *outFormatPlane0);

bool avdVulkanFramebufferCreateSampler(
    AVD_Vulkan *vulkan,
    VkFilter filter,
    VkSamplerAddressMode addressMode,
    void *pNext,
    const char *label,
    VkSampler *outSampler);
bool avdVulkanImageCreate(AVD_Vulkan *vulkan, AVD_VulkanImage *image, AVD_VulkanImageCreateInfo createInfo);
bool avdVulkanImageTransitionLayout(
    AVD_VulkanImage *image,
    VkCommandBuffer commandBuffer,
    VkImageLayout oldLayout,
    VkImageLayout newLayout,
    VkPipelineStageFlags srcStageMask,
    VkPipelineStageFlags dstStageMask,
    AVD_VulkanImageSubresource *subresourceRange);
bool avdVulkanImageTransitionLayoutWithoutCommandBuffer(
    AVD_Vulkan *vulkan,
    AVD_VulkanImage *image,
    VkImageLayout oldLayout,
    VkImageLayout newLayout,
    VkPipelineStageFlags srcStageMask,
    VkPipelineStageFlags dstStageMask,
    AVD_VulkanImageSubresource *subresourceRange);
void avdVulkanImageDestroy(AVD_Vulkan *vulkan, AVD_VulkanImage *image);
bool avdVulkanImageUploadSimple(
    AVD_Vulkan *vulkan,
    AVD_VulkanImage *image,
    const void *srcData,
    AVD_VulkanImageSubresource *subresourceRange);
bool avdVulkanImageLoadFromFile(AVD_Vulkan *vulkan, const char *filename, AVD_VulkanImage *image, const char *label);
bool avdVulkanImageLoadFromMemory(AVD_Vulkan *vulkan, const void *data, size_t dataSize, AVD_VulkanImage *image, const char *label);
bool avdVulkanImageLoadFromAsset(AVD_Vulkan *vulkan, const char *asset, AVD_VulkanImage *image, const char *label);
bool avdVulkanImageSubresourceCreate(
    AVD_Vulkan *vulkan,
    AVD_VulkanImage *image,
    VkImageSubresourceRange subresourceRange,
    void *viewPNext,
    const char *label,
    AVD_VulkanImageSubresource *outSubresource);
VkDescriptorImageInfo avdVulkanImageSubresourceGetDescriptorInfo(
    const AVD_VulkanImageSubresource *subresource,
    VkImageLayout imageLayout);
void avdVulkanImageSubresourceDestroy(AVD_Vulkan *vulkan, AVD_VulkanImageSubresource *subresource);

bool avdVulkanImageYCbCrSubresourceCreate(AVD_Vulkan *vulkan, AVD_VulkanImage *image, VkImageSubresourceRange subresourceRange, bool useConversionIfAvailable, AVD_VulkanImageYCbCrSubresource *outSubresource);
void avdVulkanImageYCbCrSubresourceDestroy(AVD_Vulkan *vulkan, AVD_VulkanImageYCbCrSubresource *subresource);

#endif // AVD_VULKAN_IMAGE_H
