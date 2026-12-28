// The path tracer, a renderer of its own beside those that draw what the game draws. It will take the scene of the game itself and follow the light through it; of the calls of the game only
// those for menus and gauges are to be drawn. So far it shows pictures of its own (path.glsl), without the game. FLATOUT_RENDERER=2 starts it, the settings do not offer it yet.
#include "Vulkan.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include <SDL3/SDL.h>
#include "NullRenderer.h"
#include "PathShaders.h"
#include "Port.h"
#include "Window.h"

namespace
{
const int NUM_FRAMES = 2;		// the card is at most one picture behind
const uint64_t FOREVER = ~0ull, A_MOMENT = 100000000;		// nanoseconds

bool s_isOpen, s_waits;

int FindMemory(uint32_t types, VkMemoryPropertyFlags wanted)
{
	for (uint32_t i = 0; i < g_card.m_memory.memoryTypeCount; i++)
	{
		if ((types >> i & 1) && (g_card.m_memory.memoryTypes[i].propertyFlags & wanted) == wanted)
			return i;
	}
	return -1;
}

VkDeviceMemory Allocate(const VkMemoryRequirements &needed, VkMemoryPropertyFlags wanted)
{
	VkDeviceMemory memory = VK_NULL_HANDLE;
	int type = FindMemory(needed.memoryTypeBits, wanted);
	if (type < 0)
		type = FindMemory(needed.memoryTypeBits, wanted & ~VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
	VkMemoryAllocateInfo info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	info.allocationSize = needed.size;
	info.memoryTypeIndex = max(type, 0);
	CheckVulkan(vk.AllocateMemory(g_card.m_device, &info, NULL, &memory), "vkAllocateMemory");
	return memory;
}

const VkImageSubresourceRange WHOLE = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
const VkImageSubresourceLayers FIRST_LEVEL = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };

struct Image
{
	void Create(uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage)
	{
		m_width = width;
		m_height = height;
		VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
		info.imageType = VK_IMAGE_TYPE_2D;
		info.format = format;
		info.extent = { width, height, 1 };
		info.mipLevels = info.arrayLayers = 1;
		info.samples = VK_SAMPLE_COUNT_1_BIT;
		info.usage = usage;
		if (!CheckVulkan(vk.CreateImage(g_card.m_device, &info, NULL, &m_image), "vkCreateImage"))
			return;
		VkMemoryRequirements needed;
		vk.GetImageMemoryRequirements(g_card.m_device, m_image, &needed);
		m_memory = Allocate(needed, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		CheckVulkan(vk.BindImageMemory(g_card.m_device, m_image, m_memory, 0), "vkBindImageMemory");
		if (!(usage & (VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)))
			return;
		VkImageViewCreateInfo view = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		view.image = m_image;
		view.viewType = VK_IMAGE_VIEW_TYPE_2D;
		view.format = format;
		view.subresourceRange = WHOLE;
		CheckVulkan(vk.CreateImageView(g_card.m_device, &view, NULL, &m_view), "vkCreateImageView");
	}
	void Destroy()
	{
		vk.DestroyImageView(g_card.m_device, m_view, NULL);
		vk.DestroyImage(g_card.m_device, m_image, NULL);
		vk.FreeMemory(g_card.m_device, m_memory, NULL);
		*this = Image();
	}

	VkImage m_image = VK_NULL_HANDLE;
	VkImageView m_view = VK_NULL_HANDLE;
	VkDeviceMemory m_memory = VK_NULL_HANDLE;
	uint32_t m_width = 0, m_height = 0;
};

// How an image is used, one after the other
struct Use
{
	VkImageLayout m_layout;
	VkPipelineStageFlags2 m_stage;
	VkAccessFlags2 m_access;
};
const Use NOTHING = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, 0 };		// what was in it is lost
const Use AFTER_PICTURE = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_BLIT_BIT, 0 };		// the last picture may still be read
const Use WRITTEN = { VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT };
const Use READ = { VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_READ_BIT };
const Use ACQUIRED = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0 };	// the stage that waits for the window
const Use FILLED = { VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };
const Use COPIED = { VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT };
const Use SHOWN = { VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_NONE, 0 };

void ChangeUse(VkCommandBuffer commands, VkImage image, const Use &from, const Use &to)
{
	VkImageMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	barrier.srcStageMask = from.m_stage;
	barrier.srcAccessMask = from.m_access;
	barrier.dstStageMask = to.m_stage;
	barrier.dstAccessMask = to.m_access;
	barrier.oldLayout = from.m_layout;
	barrier.newLayout = to.m_layout;
	barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange = WHOLE;
	VkDependencyInfo info = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	info.imageMemoryBarrierCount = 1;
	info.pImageMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(commands, &info);
}

struct Place { int x, y, w, h; };
void Blit(VkCommandBuffer commands, const Image &from, VkImage to, const Place &place)
{
	VkImageBlit2 region = { VK_STRUCTURE_TYPE_IMAGE_BLIT_2 };
	region.srcSubresource = region.dstSubresource = FIRST_LEVEL;
	region.srcOffsets[1] = { (int)from.m_width, (int)from.m_height, 1 };
	region.dstOffsets[0] = { place.x, place.y, 0 };
	region.dstOffsets[1] = { place.x + place.w, place.y + place.h, 1 };
	VkBlitImageInfo2 info = { VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2 };
	info.srcImage = from.m_image;
	info.srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	info.dstImage = to;
	info.dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	info.regionCount = 1;
	info.pRegions = &region;
	info.filter = VK_FILTER_LINEAR;
	vk.CmdBlitImage2(commands, &info);
}

VkSemaphore MakeSemaphore()
{
	VkSemaphore semaphore = VK_NULL_HANDLE;
	VkSemaphoreCreateInfo info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
	CheckVulkan(vk.CreateSemaphore(g_card.m_device, &info, NULL, &semaphore), "vkCreateSemaphore");
	return semaphore;
}

// The pictures of the window. They are made anew when it has another size
struct Swapchain
{
	bool Create()
	{
		Destroy();
		VkSurfaceCapabilitiesKHR can;
		int width = 0, height = 0;
		SDL_GetWindowSizeInPixels(g_card.m_window, &width, &height);
		if (!g_card.m_surface || !CheckVulkan(vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(g_card.m_physical, g_card.m_surface, &can), "surface"))
			return false;
		m_size = can.currentExtent;
		if (m_size.width == ~0u)		// the window follows the picture
		{
			m_size.width = std::clamp((uint32_t)width, can.minImageExtent.width, can.maxImageExtent.width);
			m_size.height = std::clamp((uint32_t)height, can.minImageExtent.height, can.maxImageExtent.height);
		}
		m_window[0] = width;
		m_window[1] = height;
		if (!m_size.width || !m_size.height)		// minimized
			return false;
		uint32_t count = 0;
		vk.GetPhysicalDeviceSurfaceFormatsKHR(g_card.m_physical, g_card.m_surface, &count, NULL);
		std::vector<VkSurfaceFormatKHR> formats(count);
		vk.GetPhysicalDeviceSurfaceFormatsKHR(g_card.m_physical, g_card.m_surface, &count, formats.data());
		if (formats.empty())
			return false;
		VkSurfaceFormatKHR format = formats[0];
		for (const VkSurfaceFormatKHR &other : formats)		// the picture has the numbers for the screen already
		{
			if ((other.format == VK_FORMAT_B8G8R8A8_UNORM || other.format == VK_FORMAT_R8G8B8A8_UNORM) && other.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
			{
				format = other;
				break;
			}
		}
		vk.GetPhysicalDeviceSurfacePresentModesKHR(g_card.m_physical, g_card.m_surface, &count, NULL);
		std::vector<VkPresentModeKHR> modes(count);
		vk.GetPhysicalDeviceSurfacePresentModesKHR(g_card.m_physical, g_card.m_surface, &count, modes.data());
		VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
		for (VkPresentModeKHR other : { VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR })
		{
			if (!s_waits && std::count(modes.begin(), modes.end(), other))
				mode = other;
		}
		VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
		info.surface = g_card.m_surface;
		info.minImageCount = max(can.minImageCount, mode == VK_PRESENT_MODE_MAILBOX_KHR ? 3u : 2u);
		if (can.maxImageCount)
			info.minImageCount = min(info.minImageCount, can.maxImageCount);
		info.imageFormat = format.format;
		info.imageColorSpace = format.colorSpace;
		info.imageExtent = m_size;
		info.imageArrayLayers = 1;
		info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		info.preTransform = can.currentTransform;
		info.compositeAlpha = can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
		info.presentMode = mode;
		info.clipped = VK_TRUE;
		if (!CheckVulkan(vk.CreateSwapchainKHR(g_card.m_device, &info, NULL, &m_swapchain), "vkCreateSwapchainKHR"))
			return false;
		vk.GetSwapchainImagesKHR(g_card.m_device, m_swapchain, &count, NULL);
		m_images.resize(count);
		vk.GetSwapchainImagesKHR(g_card.m_device, m_swapchain, &count, m_images.data());
		for (uint32_t i = 0; i < count; i++)
			m_drawn.push_back(MakeSemaphore());
		m_isOld = false;
		return true;
	}
	void Destroy()
	{
		if (!m_swapchain)
			return;
		vk.DeviceWaitIdle(g_card.m_device);
		for (VkSemaphore semaphore : m_drawn)
			vk.DestroySemaphore(g_card.m_device, semaphore, NULL);
		vk.DestroySwapchainKHR(g_card.m_device, m_swapchain, NULL);
		m_drawn.clear();
		m_images.clear();
		m_swapchain = VK_NULL_HANDLE;
	}
	// The number of the picture to fill, -1: none now
	int Acquire(VkSemaphore isThere)
	{
		int width, height;
		SDL_GetWindowSizeInPixels(g_card.m_window, &width, &height);
		for (int i = 0; i < 2; i++)
		{
			if ((!m_swapchain || m_isOld || width != m_window[0] || height != m_window[1]) && !Create())
				return -1;
			uint32_t image = 0;
			const VkResult result = vk.AcquireNextImageKHR(g_card.m_device, m_swapchain, A_MOMENT, isThere, VK_NULL_HANDLE, &image);
			if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
				return image;
			if (result != VK_ERROR_OUT_OF_DATE_KHR)
			{
				if (result != VK_TIMEOUT && result != VK_NOT_READY)
					CheckVulkan(result, "vkAcquireNextImageKHR");
				return -1;
			}
			m_isOld = true;
		}
		return -1;
	}
	void Show(uint32_t image)
	{
		VkPresentInfoKHR info = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
		info.waitSemaphoreCount = 1;
		info.pWaitSemaphores = &m_drawn[image];
		info.swapchainCount = 1;
		info.pSwapchains = &m_swapchain;
		info.pImageIndices = &image;
		const VkResult result = vk.QueuePresentKHR(g_card.m_queue, &info);
		if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
			m_isOld = true;
		else
			CheckVulkan(result, "vkQueuePresentKHR");
	}

	VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
	VkExtent2D m_size = {};
	int m_window[2] = {};
	bool m_isOld = false;
	std::vector<VkImage> m_images;
	std::vector<VkSemaphore> m_drawn;		// one for each picture, as the window may wait longer than the next frame
};

struct Frame
{
	VkCommandPool m_pool;
	VkCommandBuffer m_commands[2];		// the picture, then what goes into the window
	VkSemaphore m_isThere;				// the picture of the window
	VkFence m_done;
};

void Begin(VkCommandBuffer commands)
{
	VkCommandBufferBeginInfo info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vk.BeginCommandBuffer(commands, &info);
}

void Submit(VkCommandBuffer commands, VkSemaphore before, VkSemaphore after, VkFence done)
{
	CheckVulkan(vk.EndCommandBuffer(commands), "vkEndCommandBuffer");
	VkCommandBufferSubmitInfo list = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	list.commandBuffer = commands;
	VkSemaphoreSubmitInfo wait = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO }, signal = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	wait.semaphore = before;
	wait.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
	signal.semaphore = after;
	signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	VkSubmitInfo2 info = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	info.waitSemaphoreInfoCount = before ? 1 : 0;
	info.pWaitSemaphoreInfos = &wait;
	info.commandBufferInfoCount = 1;
	info.pCommandBufferInfos = &list;
	info.signalSemaphoreInfoCount = after ? 1 : 0;
	info.pSignalSemaphoreInfos = &signal;
	CheckVulkan(vk.QueueSubmit2(g_card.m_queue, 1, &info, done), "vkQueueSubmit2");
}

// What a pass gets
struct PathValues
{
	uint32_t m_size[2];
	float m_time;
};

struct PathDevice : NullDevice
{
	explicit PathDevice(const D3DPRESENT_PARAMETERS &parameters) : NullDevice(parameters)
	{
		for (Frame &frame : m_frames)
		{
			VkCommandPoolCreateInfo pool = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
			pool.queueFamilyIndex = g_card.m_family;
			CheckVulkan(vk.CreateCommandPool(g_card.m_device, &pool, NULL, &frame.m_pool), "vkCreateCommandPool");
			VkCommandBufferAllocateInfo buffers = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
			buffers.commandPool = frame.m_pool;
			buffers.commandBufferCount = 2;
			CheckVulkan(vk.AllocateCommandBuffers(g_card.m_device, &buffers, frame.m_commands), "vkAllocateCommandBuffers");
			VkFenceCreateInfo fence = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
			fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
			CheckVulkan(vk.CreateFence(g_card.m_device, &fence, NULL, &frame.m_done), "vkCreateFence");
			frame.m_isThere = MakeSemaphore();
		}
		MakePass();
		MakePicture();
	}
	~PathDevice()
	{
		vk.DeviceWaitIdle(g_card.m_device);
		m_swapchain.Destroy();
		vk.DestroyPipeline(g_card.m_device, m_pass, NULL);
		vk.DestroyPipelineLayout(g_card.m_device, m_layout, NULL);
		vk.DestroyDescriptorPool(g_card.m_device, m_sets, NULL);
		vk.DestroyDescriptorSetLayout(g_card.m_device, m_setLayout, NULL);
		m_picture.Destroy();
		for (Frame &frame : m_frames)
		{
			vk.DestroySemaphore(g_card.m_device, frame.m_isThere, NULL);
			vk.DestroyFence(g_card.m_device, frame.m_done, NULL);
			vk.DestroyCommandPool(g_card.m_device, frame.m_pool, NULL);
		}
		s_isOpen = false;
	}

	HRESULT Reset(D3DPRESENT_PARAMETERS *parameters)
	{
		vk.DeviceWaitIdle(g_card.m_device);
		m_parameters = *parameters;
		m_picture.Destroy();
		MakePicture();
		return D3D_OK;
	}

	HRESULT Present(const RECT *, const RECT *, HWND, const RGNDATA *)
	{
		Frame &frame = BeginFrame();
		DrawPicture(frame.m_commands[0]);
		ChangeUse(frame.m_commands[0], m_picture.m_image, WRITTEN, READ);
		Submit(frame.m_commands[0], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
		// Before the window is touched: its next picture may only be free when the screen has shown the last one
		if (IsPictureFinishedFirst())
			vk.QueueWaitIdle(g_card.m_queue);
		PictureDrawn();
		const int image = g_card.m_surface ? m_swapchain.Acquire(frame.m_isThere) : -1;
		VkCommandBuffer commands = frame.m_commands[1];
		Begin(commands);
		if (image >= 0)
			FillWindow(commands, m_swapchain.m_images[image]);
		vk.ResetFences(g_card.m_device, 1, &frame.m_done);
		Submit(commands, image >= 0 ? frame.m_isThere : VK_NULL_HANDLE, image >= 0 ? m_swapchain.m_drawn[image] : VK_NULL_HANDLE, frame.m_done);
		if (image >= 0)
			m_swapchain.Show(image);
		m_frame = (m_frame + 1) % NUM_FRAMES;
		return D3D_OK;
	}

	HRESULT GetFrontBufferData(UINT, IDirect3DSurface9 *surface)
	{
		D3DSURFACE_DESC desc;
		D3DLOCKED_RECT locked;
		surface->GetDesc(&desc);
		if (desc.Width != m_picture.m_width || desc.Height != m_picture.m_height || desc.Format != D3DFMT_A8R8G8B8 || FAILED(surface->LockRect(&locked, NULL, 0)))
			return D3DERR_INVALIDCALL;
		Image small;
		small.Create(desc.Width, desc.Height, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
		VkBuffer buffer = VK_NULL_HANDLE;
		VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
		info.size = desc.Width * desc.Height * 4;
		info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		CheckVulkan(vk.CreateBuffer(g_card.m_device, &info, NULL, &buffer), "vkCreateBuffer");
		VkMemoryRequirements needed;
		vk.GetBufferMemoryRequirements(g_card.m_device, buffer, &needed);
		VkDeviceMemory memory = Allocate(needed, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
		vk.BindBufferMemory(g_card.m_device, buffer, memory, 0);

		Frame &frame = BeginFrame();
		VkCommandBuffer commands = frame.m_commands[0];
		DrawPicture(commands);
		ChangeUse(commands, m_picture.m_image, WRITTEN, READ);
		ChangeUse(commands, small.m_image, NOTHING, FILLED);
		Blit(commands, m_picture, small.m_image, { 0, 0, (int)desc.Width, (int)desc.Height });
		ChangeUse(commands, small.m_image, FILLED, COPIED);
		VkBufferImageCopy2 region = { VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2 };
		region.imageSubresource = FIRST_LEVEL;
		region.imageExtent = { desc.Width, desc.Height, 1 };
		VkCopyImageToBufferInfo2 copy = { VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2 };
		copy.srcImage = small.m_image;
		copy.srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		copy.dstBuffer = buffer;
		copy.regionCount = 1;
		copy.pRegions = &region;
		vk.CmdCopyImageToBuffer2(commands, &copy);
		VkMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
		barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
		barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
		VkDependencyInfo dependency = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
		dependency.memoryBarrierCount = 1;
		dependency.pMemoryBarriers = &barrier;
		vk.CmdPipelineBarrier2(commands, &dependency);
		Submit(commands, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
		vk.QueueWaitIdle(g_card.m_queue);
		void *pixels = NULL;
		const bool isRead = CheckVulkan(vk.MapMemory(g_card.m_device, memory, 0, VK_WHOLE_SIZE, 0, &pixels), "vkMapMemory") && pixels;
		for (UINT y = 0; isRead && y < desc.Height; y++)
			memcpy((char *)locked.pBits + y * locked.Pitch, (const char *)pixels + y * desc.Width * 4, desc.Width * 4);
		surface->UnlockRect();
		vk.DestroyBuffer(g_card.m_device, buffer, NULL);
		vk.FreeMemory(g_card.m_device, memory, NULL);
		small.Destroy();
		return isRead ? D3D_OK : D3DERR_INVALIDCALL;
	}

	Frame &BeginFrame()
	{
		Frame &frame = m_frames[m_frame];
		CheckVulkan(vk.WaitForFences(g_card.m_device, 1, &frame.m_done, VK_TRUE, FOREVER), "vkWaitForFences");
		vk.ResetCommandPool(g_card.m_device, frame.m_pool, 0);
		Begin(frame.m_commands[0]);
		return frame;
	}

	void DrawPicture(VkCommandBuffer commands)
	{
		ChangeUse(commands, m_picture.m_image, AFTER_PICTURE, WRITTEN);
		const PathValues values = { { m_picture.m_width, m_picture.m_height }, (GetClock() % 1000000) * 0.001f };
		vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_pass);
		vk.CmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_layout, 0, 1, &m_set, 0, NULL);
		vk.CmdPushConstants(commands, m_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(values), &values);
		vk.CmdDispatch(commands, (m_picture.m_width + 7) / 8, (m_picture.m_height + 7) / 8, 1);
	}

	void FillWindow(VkCommandBuffer commands, VkImage window)
	{
		// As in GlRenderer: the game draws for a screen of 4 to 3, wider modes are shown as they are
		int shape[2] = { 4, 3 }, width = m_swapchain.m_size.width, height = m_swapchain.m_size.height;
		if (m_picture.m_width * 3 > m_picture.m_height * 4)
			shape[0] = m_picture.m_width, shape[1] = m_picture.m_height;
		const int shownWidth = min(width, height * shape[0] / shape[1]), shownHeight = min(height, width * shape[1] / shape[0]);
		ChangeUse(commands, window, ACQUIRED, FILLED);
		const VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
		vk.CmdClearColorImage(commands, window, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &WHOLE);
		ChangeUse(commands, window, FILLED, FILLED);
		Blit(commands, m_picture, window, { (width - shownWidth) / 2, (height - shownHeight) / 2, shownWidth, shownHeight });
		ChangeUse(commands, window, FILLED, SHOWN);
	}

	void MakePicture()
	{
		m_picture.Create(m_parameters.BackBufferWidth, m_parameters.BackBufferHeight, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
		const VkDescriptorImageInfo picture = { VK_NULL_HANDLE, m_picture.m_view, VK_IMAGE_LAYOUT_GENERAL };
		VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
		write.dstSet = m_set;
		write.descriptorCount = 1;
		write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		write.pImageInfo = &picture;
		vk.UpdateDescriptorSets(g_card.m_device, 1, &write, 0, NULL);
	}

	void MakePass()
	{
		VkDescriptorSetLayoutBinding binding = {};
		binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		binding.descriptorCount = 1;
		binding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
		VkDescriptorSetLayoutCreateInfo setLayout = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
		setLayout.bindingCount = 1;
		setLayout.pBindings = &binding;
		CheckVulkan(vk.CreateDescriptorSetLayout(g_card.m_device, &setLayout, NULL, &m_setLayout), "vkCreateDescriptorSetLayout");
		const VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 };
		VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		pool.maxSets = 1;
		pool.poolSizeCount = 1;
		pool.pPoolSizes = &size;
		CheckVulkan(vk.CreateDescriptorPool(g_card.m_device, &pool, NULL, &m_sets), "vkCreateDescriptorPool");
		VkDescriptorSetAllocateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		set.descriptorPool = m_sets;
		set.descriptorSetCount = 1;
		set.pSetLayouts = &m_setLayout;
		CheckVulkan(vk.AllocateDescriptorSets(g_card.m_device, &set, &m_set), "vkAllocateDescriptorSets");

		const VkPushConstantRange values = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(PathValues) };
		VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
		layout.setLayoutCount = 1;
		layout.pSetLayouts = &m_setLayout;
		layout.pushConstantRangeCount = 1;
		layout.pPushConstantRanges = &values;
		CheckVulkan(vk.CreatePipelineLayout(g_card.m_device, &layout, NULL, &m_layout), "vkCreatePipelineLayout");
		VkShaderModule module = VK_NULL_HANDLE;
		VkShaderModuleCreateInfo code = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		code.codeSize = sizeof(s_pathCode);
		code.pCode = s_pathCode;
		CheckVulkan(vk.CreateShaderModule(g_card.m_device, &code, NULL, &module), "vkCreateShaderModule");
		VkComputePipelineCreateInfo pass = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
		pass.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
		pass.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		pass.stage.module = module;
		pass.stage.pName = "main";
		pass.layout = m_layout;
		CheckVulkan(vk.CreateComputePipelines(g_card.m_device, VK_NULL_HANDLE, 1, &pass, NULL, &m_pass), "vkCreateComputePipelines");
		vk.DestroyShaderModule(g_card.m_device, module, NULL);
	}

	Frame m_frames[NUM_FRAMES] = {};
	int m_frame = 0;
	Swapchain m_swapchain;
	Image m_picture;
	VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
	VkDescriptorPool m_sets = VK_NULL_HANDLE;
	VkDescriptorSet m_set = VK_NULL_HANDLE;
	VkPipelineLayout m_layout = VK_NULL_HANDLE;
	VkPipeline m_pass = VK_NULL_HANDLE;
};
}

bool OpenPathWindow(SDL_Window *window) { return OpenVulkan(window); }
void ClosePathWindow() { CloseVulkan(); }
IDirect3DDevice9 *CreatePathDevice(const D3DPRESENT_PARAMETERS &parameters, bool waits)
{
	if (s_isOpen)
		return NULL;
	s_isOpen = true;
	s_waits = waits;
	return new PathDevice(parameters);
}
