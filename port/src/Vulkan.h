// Vulkan straight on the driver, for PathRenderer.cpp. All functions are looked up at the start, so the port also starts without Vulkan
#ifndef PORT_VULKAN_H
#define PORT_VULKAN_H

#define VK_NO_PROTOTYPES
#include "../../third_party/vulkan/vulkan_core.h"

#define VULKAN_GLOBAL_FUNCTIONS(F) \
	F(CreateInstance) F(EnumerateInstanceVersion) F(EnumerateInstanceLayerProperties)
#define VULKAN_INSTANCE_FUNCTIONS(F) \
	F(DestroyInstance) F(EnumeratePhysicalDevices) F(GetPhysicalDeviceProperties) F(GetPhysicalDeviceFeatures2) F(GetPhysicalDeviceQueueFamilyProperties) \
	F(GetPhysicalDeviceMemoryProperties) F(EnumerateDeviceExtensionProperties) F(CreateDevice) F(GetDeviceProcAddr)
// Only when there is a window, and for the checks
#define VULKAN_WINDOW_FUNCTIONS(F) \
	F(DestroySurfaceKHR) F(GetPhysicalDeviceSurfaceSupportKHR) F(GetPhysicalDeviceSurfaceCapabilitiesKHR) F(GetPhysicalDeviceSurfaceFormatsKHR) F(GetPhysicalDeviceSurfacePresentModesKHR)
#define VULKAN_DEVICE_FUNCTIONS(F) \
	F(DestroyDevice) F(GetDeviceQueue) F(DeviceWaitIdle) F(QueueWaitIdle) F(QueueSubmit2) \
	F(CreateSemaphore) F(DestroySemaphore) F(CreateFence) F(DestroyFence) F(WaitForFences) F(ResetFences) \
	F(CreateCommandPool) F(DestroyCommandPool) F(ResetCommandPool) F(AllocateCommandBuffers) F(BeginCommandBuffer) F(EndCommandBuffer) \
	F(CreateImage) F(DestroyImage) F(GetImageMemoryRequirements) F(BindImageMemory) F(CreateImageView) F(DestroyImageView) \
	F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(BindBufferMemory) F(AllocateMemory) F(FreeMemory) F(MapMemory) F(GetBufferDeviceAddress) \
	F(CreateSampler) F(DestroySampler) F(CreateQueryPool) F(DestroyQueryPool) F(GetQueryPoolResults) F(CmdResetQueryPool) F(CmdWriteTimestamp2) F(CmdCopyBufferToImage2) \
	F(CreateDescriptorSetLayout) F(DestroyDescriptorSetLayout) F(CreateDescriptorPool) F(DestroyDescriptorPool) F(AllocateDescriptorSets) F(UpdateDescriptorSets) \
	F(CreatePipelineLayout) F(DestroyPipelineLayout) F(CreateShaderModule) F(DestroyShaderModule) F(CreateComputePipelines) F(DestroyPipeline) \
	F(CreateGraphicsPipelines) F(CmdBeginRendering) F(CmdEndRendering) F(CmdSetViewport) F(CmdSetScissor) F(CmdSetCullMode) F(CmdDraw) \
	F(CreateAccelerationStructureKHR) F(DestroyAccelerationStructureKHR) F(GetAccelerationStructureBuildSizesKHR) F(GetAccelerationStructureDeviceAddressKHR) F(CmdBuildAccelerationStructuresKHR) F(CmdCopyBuffer2) \
	F(CmdBindPipeline) F(CmdBindDescriptorSets) F(CmdPushConstants) F(CmdDispatch) F(CmdDispatchBase) F(CmdPipelineBarrier2) F(CmdBlitImage2) F(CmdClearColorImage) F(CmdCopyImageToBuffer2)
#define VULKAN_SWAPCHAIN_FUNCTIONS(F) \
	F(CreateSwapchainKHR) F(DestroySwapchainKHR) F(GetSwapchainImagesKHR) F(AcquireNextImageKHR) F(QueuePresentKHR)

struct VulkanFunctions
{
#define VULKAN_MEMBER(name) PFN_vk##name name;
	VULKAN_GLOBAL_FUNCTIONS(VULKAN_MEMBER)
	VULKAN_INSTANCE_FUNCTIONS(VULKAN_MEMBER)
	VULKAN_WINDOW_FUNCTIONS(VULKAN_MEMBER)
	VULKAN_DEVICE_FUNCTIONS(VULKAN_MEMBER)
	VULKAN_SWAPCHAIN_FUNCTIONS(VULKAN_MEMBER)
#undef VULKAN_MEMBER
};
extern VulkanFunctions vk;

struct SDL_Window;
// The graphics card and what is there once for the whole program
struct VulkanCard
{
	VkInstance m_instance;
	VkPhysicalDevice m_physical;
	VkDevice m_device;
	VkQueue m_queue;				// for everything
	uint32_t m_family;
	VkSurfaceKHR m_surface;			// none: nothing is shown
	SDL_Window *m_window;
	VkPhysicalDeviceMemoryProperties m_memory;
	VkPhysicalDeviceProperties m_properties;
};
extern VulkanCard g_card;

// False, with the reason on the console: there is no card that can follow rays
bool OpenVulkan(SDL_Window *window);
void CloseVulkan();
// A result that is no success is told once for each place. False for an error
bool CheckVulkan(VkResult result, const char *what);

#endif
