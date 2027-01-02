// The path tracer, a renderer of its own beside those that draw what the game draws. It will take the scene of the game itself and follow the light through it; of the calls of the game only
// those for menus and gauges are drawn (PathPanels.cpp). So far there is no light but that of the sun and the sky. FLATOUT_RENDERER=2 or "Path tracing" in the settings starts it
#include "DrawnSize.h"
#include "Vulkan.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
#include <SDL3/SDL.h>
#include "NullRenderer.h"
#include "PathMemory.h"
#include "PathPanels.h"
#include "PathShaders.h"
#include "PathWorld.h"
#include "Port.h"
#include "Upscaler.h"
#include "Window.h"

namespace
{
const uint64_t FOREVER = ~0ull, A_MOMENT = 100000000;		// nanoseconds

bool s_isOpen, s_waits;

const VkImageSubresourceRange WHOLE = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
const VkImageSubresourceLayers FIRST_LEVEL = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };

const Use NOTHING = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, 0 };		// what was in it is lost
const Use LOST = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, 0 };
const Use AFTER_PICTURE = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_BLIT_BIT, 0 };		// the last picture may still be read
const Use WRITTEN = { VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT };
const Use KEPT = { VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT };
const Use DRAWN = { VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT };
const Use READ = { VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_READ_BIT };
const Use ACQUIRED = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0 };	// the stage that waits for the window
const Use FILLED = { VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };
const Use COPIED = { VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT };
const Use SHOWN = { VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_NONE, 0 };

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
	enum { COPIES, PICTURE, WINDOW, NUM_LISTS };		// one after the other
	VkCommandPool m_pool;
	VkCommandBuffer m_commands[NUM_LISTS];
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

// In path.glsl it is View
struct ViewValues
{
	PathView m_view;
	uint32_t m_area[4];			// left, top, width and height in the picture
	uint32_t m_drawn[4];		// in the smaller one that is drawn first
};
const uint32_t MAX_VIEWS = 4;
const uint32_t NUM_FILTERS = 5;			// FILTERS in path.glsl
const float STRIP_TIME = 12.0f;			// ms of the card for a picture in which nothing moves
const uint32_t MAX_PASSES = 1024;		// then a picture in which nothing moves is clean
// What the passes get. In path.glsl it is Values
struct PathValues
{
	WorldValues m_world;
	SkyValues m_sky;
	uint32_t m_size[2], m_drawnSize[2];
	float m_time;
	uint32_t m_numViews;
	ViewValues m_views[MAX_VIEWS];
	ViewValues m_viewsBefore[MAX_VIEWS];	// of the last picture
	uint32_t m_hasBefore;					// 0: there was none, or with other views
	float m_jitter[2], m_jitterBefore[2];	// where in the pixels the rays go through
};

// In path.glsl it is Constants
struct PassConstants
{
	VkDeviceAddress m_values, m_eyes;
	uint32_t m_pass;
	float m_share;
	uint32_t m_show, m_chance;
};

// From -0.5 to 0.5, and any few pictures after each other lie well apart (Halton). count: pictures until it begins again, base: 2 or 3
float GetJitter(uint32_t picture, uint32_t count, uint32_t base)
{
	float value = 0.0f, part = 1.0f;
	for (uint32_t i = picture % count + 1; i; i /= base)
	{
		part /= base;
		value += part * (i % base);
	}
	return value - 0.5f;
}

// What one pass wrote, for the next one
void WaitForPass(VkCommandBuffer commands)
{
	VkMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	barrier.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
	VkDependencyInfo info = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	info.memoryBarrierCount = 1;
	info.pMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(commands, &info);
}

struct PathDevice : NullDevice
{
	explicit PathDevice(const D3DPRESENT_PARAMETERS &parameters) : NullDevice(parameters)
	{
		for (Frame &frame : m_frames)
		{
			VkCommandPoolCreateInfo pool = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
			pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;		// the copies
			pool.queueFamilyIndex = g_card.m_family;
			CheckVulkan(vk.CreateCommandPool(g_card.m_device, &pool, NULL, &frame.m_pool), "vkCreateCommandPool");
			VkCommandBufferAllocateInfo buffers = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
			buffers.commandPool = frame.m_pool;
			buffers.commandBufferCount = Frame::NUM_LISTS;
			CheckVulkan(vk.AllocateCommandBuffers(g_card.m_device, &buffers, frame.m_commands), "vkAllocateCommandBuffers");
			VkFenceCreateInfo fence = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
			fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
			CheckVulkan(vk.CreateFence(g_card.m_device, &fence, NULL, &frame.m_done), "vkCreateFence");
			frame.m_isThere = MakeSemaphore();
		}
		OpenPathMemory();
		m_timer.Open();
		if (const char *show = getenv("FLATOUT_SEE"))
			m_show = atoi(show);
		MakePass();
		m_upscaler.Open();
		MakePicture();
		m_panels.Open();
		m_screen = m_target;
	}
	~PathDevice()
	{
		WaitForPasses();
		vk.DeviceWaitIdle(g_card.m_device);
		m_swapchain.Destroy();
		m_panels.Close();
		for (IDirect3DBaseTexture9 *&texture : m_states.m_textures)
			SetReference(texture, (IDirect3DBaseTexture9 *)NULL);
		SetReference(m_states.m_vertices, (IDirect3DVertexBuffer9 *)NULL);
		SetReference(m_states.m_indices, (IDirect3DIndexBuffer9 *)NULL);
		SetReference(m_states.m_declaration, (IDirect3DVertexDeclaration9 *)NULL);
		for (VkPipeline pass : m_passes)
			vk.DestroyPipeline(g_card.m_device, pass, NULL);
		vk.DestroyPipelineLayout(g_card.m_device, m_layout, NULL);
		vk.DestroyDescriptorPool(g_card.m_device, m_sets, NULL);
		vk.DestroyDescriptorSetLayout(g_card.m_device, m_setLayout, NULL);
		m_world.Close();
		m_upscaler.Close();
		m_picture.Destroy();
		m_collected.Destroy();
		for (Image &image : m_seen)
			image.Destroy();
		m_eyes.Destroy();
		m_timer.Close();
		ClosePathMemory();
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
		m_panels.Clear();
		m_target->Release();
		if (m_depth)
			m_depth->Release();
		m_screen = m_target = new MemorySurface(parameters->BackBufferWidth, parameters->BackBufferHeight, parameters->BackBufferFormat, D3DUSAGE_RENDERTARGET);
		m_depth = new MemorySurface(parameters->BackBufferWidth, parameters->BackBufferHeight, parameters->AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL);
		m_upscaler.Forget();
		m_picture.Destroy();
		m_collected.Destroy();
		for (Image &image : m_seen)
			image.Destroy();
		MakePicture();
		return D3D_OK;
	}

	HRESULT Present(const RECT *, const RECT *, HWND, const RGNDATA *)
	{
		Frame &frame = BeginFrame();
		DrawPicture(frame.m_commands[Frame::PICTURE]);
		ChangeUse(frame.m_commands[Frame::PICTURE], m_picture.m_image, DRAWN, READ);
		Submit(frame.m_commands[Frame::COPIES], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
		Submit(frame.m_commands[Frame::PICTURE], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
		// Before the window is touched: its next picture may only be free when the screen has shown the last one
		if (IsPictureFinishedFirst())
			vk.QueueWaitIdle(g_card.m_queue);
		PictureDrawn();
		const int image = g_card.m_surface ? m_swapchain.Acquire(frame.m_isThere) : -1;
		VkCommandBuffer commands = frame.m_commands[Frame::WINDOW];
		Begin(commands);
		if (image >= 0)
			FillWindow(commands, m_swapchain.m_images[image]);
		vk.ResetFences(g_card.m_device, 1, &frame.m_done);
		Submit(commands, image >= 0 ? frame.m_isThere : VK_NULL_HANDLE, image >= 0 ? m_swapchain.m_drawn[image] : VK_NULL_HANDLE, frame.m_done);
		if (image >= 0)
			m_swapchain.Show(image);
		m_frame = (m_frame + 1) % NUM_FRAMES;
		m_isShown = true;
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
		Buffer buffer;
		if (!small.m_image || !buffer.Create(desc.Width * desc.Height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::READBACK))
		{
			small.Destroy();
			surface->UnlockRect();
			return D3DERR_INVALIDCALL;
		}

		// For pictures without noise: how many passes go into one, without the light of the pictures before
		const char *still = getenv("FLATOUT_STILL");
		m_isClean = still != NULL;
		if (still)
			m_numPasses = 0;
		for (int i = still ? min(atoi(still), (int)MAX_PASSES) : 0; i > 1; i--)
		{
			Frame &before = BeginFrame();
			DrawPicture(before.m_commands[Frame::PICTURE]);
			Submit(before.m_commands[Frame::COPIES], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
			Submit(before.m_commands[Frame::PICTURE], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
			vk.QueueWaitIdle(g_card.m_queue);
		}
		Frame &frame = BeginFrame();
		VkCommandBuffer commands = frame.m_commands[Frame::PICTURE];
		DrawPicture(commands);
		ChangeUse(commands, m_picture.m_image, DRAWN, READ);
		ChangeUse(commands, small.m_image, NOTHING, FILLED);
		Blit(commands, m_picture, small.m_image, { 0, 0, (int)desc.Width, (int)desc.Height });
		ChangeUse(commands, small.m_image, FILLED, COPIED);
		VkBufferImageCopy2 region = { VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2 };
		region.imageSubresource = FIRST_LEVEL;
		region.imageExtent = { desc.Width, desc.Height, 1 };
		VkCopyImageToBufferInfo2 copy = { VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2 };
		copy.srcImage = small.m_image;
		copy.srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		copy.dstBuffer = buffer.m_buffer;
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
		Submit(frame.m_commands[Frame::COPIES], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
		Submit(commands, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
		vk.QueueWaitIdle(g_card.m_queue);
		for (UINT y = 0; y < desc.Height; y++)
			memcpy((char *)locked.pBits + y * locked.Pitch, (const char *)buffer.m_data + y * desc.Width * 4, desc.Width * 4);
		surface->UnlockRect();
		buffer.Destroy();
		small.Destroy();
		return D3D_OK;
	}

	HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9 **texture, HANDLE *)
	{
		*texture = new PathTexture(width, height, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT UpdateTexture(IDirect3DBaseTexture9 *source, IDirect3DBaseTexture9 *destination)
	{
		if (source->GetType() == D3DRTYPE_TEXTURE && destination->GetType() == D3DRTYPE_TEXTURE)
			static_cast<PathTexture *>(destination)->m_levels.CopyFrom(static_cast<PathTexture *>(source)->m_levels);
		return D3D_OK;
	}

	bool HasOwnWorld() const { return true; }
	void SetTrack(PathMesh *mesh) { m_world.Take(mesh); }
	void SetTrackTextures(IDirect3DBaseTexture9 *const *textures, int count) { m_world.SetTextures(textures, count); }
	int AddModel(PathMesh *mesh) { return m_world.AddModel(mesh); }
	void ChangeModel(int model, PathMesh *mesh) { m_world.ChangeModel(model, mesh); }
	void RemoveModel(int model) { m_world.RemoveModel(model); }
	void AddThing(const PathThing &thing) { m_world.AddThing(thing); }
	void SetLamps(const PathLamp *lamps, int count) { m_world.SetLamps(lamps, count); }
	void SetGlows(const PathGlow *glows, int count) { m_world.SetGlows(glows, count); }
	void SetGround(const PathGround &ground) { m_world.SetGround(ground); }
	void SetSky(const PathSky &sky) { m_world.SetSky(sky); }
	void AddView(const PathView &view)
	{
		const D3DVIEWPORT9 &area = m_states.m_viewport;
		if (m_views.size() < MAX_VIEWS)
			m_views.push_back({ view, { area.X, area.Y, area.Width, area.Height } });
	}
	// The panels stay until the next picture begins, as the last one may be wanted again
	HRESULT BeginScene()
	{
		if (m_isShown)
		{
			m_panels.Clear();
			m_views.clear();
			m_world.ClearThings();
		}
		m_isShown = false;
		return D3D_OK;
	}
	HRESULT SetViewport(const D3DVIEWPORT9 *viewport)
	{
		m_states.m_viewport = *viewport;
		return NullDevice::SetViewport(viewport);
	}
	HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value)
	{
		if (state >= PanelStates::NUM_STATES)
			return D3DERR_INVALIDCALL;
		m_states.m_states[state] = value;
		return D3D_OK;
	}
	HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value)
	{
		if (state >= PanelStates::NUM_STATES)
			return D3DERR_INVALIDCALL;
		*value = m_states.m_states[state];
		return D3D_OK;
	}
	HRESULT SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value)
	{
		if (sampler >= PanelStates::NUM_SAMPLERS || type >= PanelStates::NUM_SAMPLER_STATES)
			return D3DERR_INVALIDCALL;
		m_states.m_samplers[sampler][type] = value;
		return D3D_OK;
	}
	HRESULT GetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD *value)
	{
		if (sampler >= PanelStates::NUM_SAMPLERS || type >= PanelStates::NUM_SAMPLER_STATES)
			return D3DERR_INVALIDCALL;
		*value = m_states.m_samplers[sampler][type];
		return D3D_OK;
	}
	HRESULT SetTexture(DWORD stage, IDirect3DBaseTexture9 *texture)
	{
		if (stage >= PanelStates::NUM_SAMPLERS)
			return D3DERR_INVALIDCALL;
		SetReference(m_states.m_textures[stage], texture);
		return D3D_OK;
	}
	HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9 *declaration) { SetReference(m_states.m_declaration, declaration); return D3D_OK; }
	HRESULT CreateVertexShader(const ShaderCode &code, IDirect3DVertexShader9 **shader) { *shader = new PathVertexShader(code); return D3D_OK; }
	HRESULT CreatePixelShader(const ShaderCode &code, IDirect3DPixelShader9 **shader) { *shader = new PathPixelShader(code); return D3D_OK; }
	// An effect that goes takes its shaders with it. The game frees effects only together with the device
	HRESULT SetVertexShader(IDirect3DVertexShader9 *shader) { m_states.m_vertexShader = shader; return D3D_OK; }
	HRESULT SetPixelShader(IDirect3DPixelShader9 *shader) { m_states.m_pixelShader = shader; return D3D_OK; }
	HRESULT SetVertexShaderConstantF(UINT start, const float *data, UINT count)
	{
		if (start + count > PanelStates::NUM_CONSTANTS)
			return D3DERR_INVALIDCALL;
		memcpy(m_states.m_constants[start], data, count * sizeof(m_states.m_constants[0]));
		return D3D_OK;
	}
	HRESULT SetStreamSource(UINT, IDirect3DVertexBuffer9 *buffer, UINT offset, UINT stride)
	{
		SetReference(m_states.m_vertices, buffer);
		m_states.m_offset = offset;
		m_states.m_stride = stride;
		return D3D_OK;
	}
	HRESULT SetIndices(IDirect3DIndexBuffer9 *buffer) { SetReference(m_states.m_indices, buffer); return D3D_OK; }
	HRESULT DrawPrimitive(D3DPRIMITIVETYPE type, UINT start, UINT count)
	{
		if (m_target == m_screen && m_states.IsFlat())
			m_panels.Add(m_states, type, start, NULL, count);
		return D3D_OK;
	}
	HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, INT base, UINT, UINT, UINT start, UINT count)
	{
		if (m_target != m_screen || !m_states.IsFlat() || !m_states.m_indices)
			return D3D_OK;
		const std::vector<char> &indices = static_cast<MemoryBuffer<IDirect3DIndexBuffer9> *>(m_states.m_indices)->m_memory;
		if (((size_t)start + (type == D3DPT_TRIANGLELIST ? count * 3 : count + 2)) * 2 <= indices.size())
			m_panels.Add(m_states, type, base, (const unsigned short *)indices.data() + start, count);
		return D3D_OK;
	}

	Frame &BeginFrame()
	{
		Frame &frame = m_frames[m_frame];
		CheckVulkan(vk.WaitForFences(g_card.m_device, 1, &frame.m_done, VK_TRUE, FOREVER), "vkWaitForFences");
		vk.ResetCommandPool(g_card.m_device, frame.m_pool, 0);
		Begin(frame.m_commands[Frame::PICTURE]);
		m_timer.BeginFrame(m_frame, frame.m_commands[Frame::PICTURE]);
		m_drawnSize.Take(m_timer.m_last, m_sizeOfFrame[m_frame]);
		if (m_rowsOfFrame[m_frame] && m_timer.m_last > 0.0f)
		{
			const uint32_t rows = m_rowsOfFrame[m_frame];
			m_rows = m_timer.m_last < STRIP_TIME ? min(rows + rows / 4 + 1, 4096u) : max((uint32_t)(rows * max(STRIP_TIME / m_timer.m_last, 0.25f)), 2u);
		}
		BeginPathFrame(m_frame, frame.m_commands[Frame::COPIES]);
		CopyTextures();
		return frame;
	}

	void DrawPicture(VkCommandBuffer commands)
	{
		ChangeUse(commands, m_picture.m_image, AFTER_PICTURE, WRITTEN);
		const Room room = TakeRoom(sizeof(PathValues));
		if (!room.m_data)
			return;
		m_timer.Begin("trees");
		const bool isRepeated = m_isShown && m_hasSeen;		// the same once more, as for a screenshot: what was before it stays
		bool hasChanged;
		std::vector<std::array<float, 3>> cameras;
		for (const ViewValues &view : m_views)
			cameras.push_back({ view.m_view.m_place[0], view.m_view.m_place[1], view.m_view.m_place[2] });
		m_world.SetCameras(std::move(cameras));
		PathValues values = { m_world.Update(commands, hasChanged), m_world.GetSky(), { m_picture.m_width, m_picture.m_height }, {}, (GetClock() % 1000000) * 0.001f, (uint32_t)m_views.size(), {}, {}, 0, {}, {} };
		// OPTION_SCALE: fewer rays, and m_upscaler makes the whole size of several pictures
		const float size = GetPortOption(OPTION_SCALE), drawn = size > 0.0f ? std::clamp(size, 0.25f, 1.0f) : m_drawnSize.m_size;
		for (int i = 0; i < 2; i++)
			values.m_drawnSize[i] = max(1, (int)(values.m_size[i] * drawn + 0.5f));
		for (ViewValues &view : m_views)
		{
			for (int i = 0; i < 2; i++)
			{
				view.m_drawn[i] = (uint32_t)(view.m_area[i] * drawn + 0.5f);
				view.m_drawn[i + 2] = max(1, (int)((view.m_area[i] + view.m_area[i + 2]) * drawn + 0.5f) - (int)view.m_drawn[i]);
			}
		}
		Upscaler::View upscaled[MAX_VIEWS];
		for (int i = 0; i < 2; i++)		// if it gets live. FSR wants its places around the middle of its own pixels
		{
			values.m_jitter[i] = GetJitter(m_numPictures + 1, Upscaler::GetNumJitters(drawn), i + 2) + 0.5f - 0.5f * drawn;
			values.m_jitterBefore[i] = m_jitterBefore[i];
		}
		for (size_t i = 0; i < m_views.size(); i++)
			upscaled[i] = { &m_views[i].m_view, m_views[i].m_area, m_views[i].m_drawn, { values.m_jitter[0], values.m_jitter[1] } };
		std::copy(m_views.begin(), m_views.end(), values.m_views);
		values.m_hasBefore = m_hasSeen && m_viewsBefore.size() == m_views.size();
		for (size_t i = 0; i < m_views.size() && values.m_hasBefore; i++)
		{
			values.m_viewsBefore[i] = m_viewsBefore[i];
			values.m_hasBefore = !memcmp(m_viewsBefore[i].m_area, m_views[i].m_area, sizeof(m_views[i].m_area));
		}
		memcpy(room.m_data, &values, sizeof(values));
		const uint32_t numGlows = values.m_world.m_numGlows;
		const bool hasWorld = values.m_world.m_tree != 0;
		if (!hasWorld && m_numMade < NUM_PASSES)		// the notice at the start
		{
			const VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
			ChangeUse(commands, m_picture.m_image, WRITTEN, FILLED);
			vk.CmdClearColorImage(commands, m_picture.m_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &WHOLE);
			ChangeUse(commands, m_picture.m_image, FILLED, DRAWN);
			m_sizeOfFrame[m_frame] = 0.0f;
			m_rowsOfFrame[m_frame] = 0;
			m_timer.Begin("panels");
			m_panels.Draw(commands, m_picture);
			m_timer.Begin(NULL);
			return;
		}
		WaitForPasses();
		// As long as nothing moves, as in a pause, the rays of all pictures are put together. Only the clock goes on
		values.m_time = m_last.m_time;
		values.m_world = m_last.m_world;
		hasChanged = hasChanged || memcmp(&values, &m_last, offsetof(PathValues, m_views));
		for (uint32_t i = 0; i < values.m_numViews && !hasChanged; i++)
		{
			const ViewValues &now = values.m_views[i], &before = m_last.m_views[i];
			hasChanged = memcmp(now.m_area, before.m_area, sizeof(now.m_area)) || !IsStill(now.m_view.m_place, before.m_view.m_place, sizeof(PathView) / sizeof(float));
		}
		if (hasChanged)
			m_last = values;
		const bool isLive = !isRepeated && (hasChanged || !m_hasSeen);
		m_sizeOfFrame[m_frame] = isLive && hasWorld ? drawn : 0.0f;		// a loading screen says nothing
		if (isLive)
		{
			m_numPasses = 0;
			m_firstRow = 0;
			m_numPictures++;
			m_side = !m_side;
			std::copy(values.m_jitter, values.m_jitter + 2, m_jitterBefore);
			m_viewsBefore = m_views;
		}
		m_rowsOfFrame[m_frame] = 0;
		ChangeUse(commands, m_collected.m_image, m_hasSeen && !isLive ? KEPT : LOST, KEPT);
		// The eyes start anew with a race, and take about a second for a forest
		const float EYES = 0.7f, time = (GetClock() % 1000000) * 0.001f, passed = time - m_eyesTime;
		const bool isStart = m_numEyes != values.m_numViews;
		PassConstants constants = { room.m_address, m_eyes.m_address, m_numPasses, isStart ? 1.0f : passed > 0.0f ? 1.0f - expf(-passed / EYES) : 0.0f, m_show, isLive ? m_numPictures : m_numPasses };
		m_numEyes = values.m_numViews;
		m_eyesTime = time;
		const VkDescriptorSet sets[] = { GetTextureSet(), m_set[m_side] };
		// With the first picture the pictures of the upscaler are made, as large as they can get
		const Upscaler::Inputs inputs = { m_seen[MATTE_ONE].m_view, { m_seen[0].m_view, m_seen[1].m_view }, m_seen[SEEN_MOTION].m_view, m_seen[GLOW_LIGHT].m_view, m_collected.m_view };
		const bool isUpscaled = isLive && hasWorld && m_upscaler.Fit(upscaled, values.m_numViews, size > 0.0f ? drawn : 1.0f, inputs);
		m_timer.Begin("world");
		vk.CmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_layout, 0, 2, sets, 0, NULL);
		vk.CmdPushConstants(commands, m_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants), &constants);
		const uint32_t width = (m_picture.m_width + 7) / 8, height = (m_picture.m_height + 7) / 8, drawnWidth = (values.m_drawnSize[0] + 7) / 8, drawnHeight = (values.m_drawnSize[1] + 7) / 8;
		if (numGlows)
		{
			WaitForPass(commands);		// for the picture before
			vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[SMOKE]);
			vk.CmdDispatch(commands, (numGlows + 63) / 64, 1, 1);
			WaitForPass(commands);
		}
		if (isLive)
		{
			for (const Image &image : m_seen)
				ChangeUse(commands, image.m_image, m_hasSeen ? KEPT : LOST, KEPT);
			m_hasSeen = true;
			vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[LIVE]);
			vk.CmdDispatch(commands, drawnWidth, drawnHeight, 1);
			if (m_world.HasHaze())
			{
				WaitForPass(commands);
				vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[AIR]);
				vk.CmdDispatch(commands, (drawnWidth + 1) / 2, (drawnHeight + 1) / 2, 1);
			}
			m_numPasses = 1;
			m_timer.Begin("filter");
			vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[FILTER]);
			for (constants.m_pass = 0; constants.m_pass < NUM_FILTERS; constants.m_pass++)
			{
				WaitForPass(commands);
				vk.CmdPushConstants(commands, m_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants), &constants);
				vk.CmdDispatch(commands, drawnWidth, drawnHeight, 1);
			}
			WaitForPass(commands);
			m_timer.Begin("upscale");
			if (isUpscaled)
			{
				m_upscaler.Draw(commands, upscaled, m_side, m_world.GetSky().m_exposure * 0.3f, passed, !values.m_hasBefore);		// the same brightness as in SMOOTH
				vk.CmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_layout, 0, 2, sets, 0, NULL);
				vk.CmdPushConstants(commands, m_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants), &constants);
			}
			else
			{
				vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[SMOOTH]);
				vk.CmdDispatch(commands, width, height, 1);
			}
			if (hasWorld)
			{
				WaitForPass(commands);
				vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[FENCES]);
				vk.CmdDispatch(commands, width, height, 1);
			}
		}
		else if (m_numPasses < MAX_PASSES && (!isRepeated || m_isClean))		// else it is without noise, or only wanted once more
		{
			vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[TRACE]);
			// In strips, else a pause would have few pictures a second, and the race would go on with the clock of those
			const uint32_t rows = m_isClean ? height : min(m_rows, height - min(m_firstRow, height - 1)), first = m_isClean ? 0 : min(m_firstRow, height - 1);
			vk.CmdDispatchBase(commands, 0, first, 0, width, rows, 1);
			m_firstRow = first + rows;
			m_rowsOfFrame[m_frame] = rows;
			if (m_firstRow >= height)
			{
				m_firstRow = 0;
				m_numPasses++;
			}
		}
		m_timer.Begin("develop");
		WaitForPass(commands);
		if (values.m_numViews)
		{
			vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[MEASURE]);
			vk.CmdDispatch(commands, values.m_numViews, 1, 1);
			WaitForPass(commands);
		}
		vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[m_show ? SHOW : DEVELOP]);
		vk.CmdDispatch(commands, width, height, 1);
		ChangeUse(commands, m_picture.m_image, WRITTEN, DRAWN);
		m_timer.Begin("panels");
		m_panels.Draw(commands, m_picture);
		m_timer.Begin(NULL);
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
		m_picture.Create(m_parameters.BackBufferWidth, m_parameters.BackBufferHeight, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
		m_collected.Create(m_parameters.BackBufferWidth, m_parameters.BackBufferHeight, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT);
		m_numPasses = 0;
		static const VkFormat formats[NUM_SEEN] = { VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT,
			VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT,
			VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM,
			VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R32G32B32A32_UINT };
		for (int i = 0; i < NUM_SEEN; i++)
			m_seen[i].Create(m_parameters.BackBufferWidth, m_parameters.BackBufferHeight, formats[i], VK_IMAGE_USAGE_STORAGE_BIT);
		m_hasSeen = false;
		for (int side = 0; side < 2; side++)
		{
			// The bindings of path.glsl, one after the other. The first ones of m_seen are pairs: this picture and the last one
			VkDescriptorImageInfo pictures[NUM_PICTURES] = { { VK_NULL_HANDLE, m_picture.m_view, VK_IMAGE_LAYOUT_GENERAL }, { VK_NULL_HANDLE, m_collected.m_view, VK_IMAGE_LAYOUT_GENERAL } };
			for (int i = 0; i < NUM_SEEN; i++)
				pictures[2 + i] = { VK_NULL_HANDLE, m_seen[i < NUM_PAIRS * 2 ? i ^ side : i].m_view, VK_IMAGE_LAYOUT_GENERAL };
			VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
			write.dstSet = m_set[side];
			write.descriptorCount = NUM_PICTURES;
			write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			write.pImageInfo = pictures;
			vk.UpdateDescriptorSets(g_card.m_device, 1, &write, 0, NULL);
		}
	}

	// The driver translates the passes when a version of the program runs for the first time, which takes seconds. Meanwhile there are only panels
	void WaitForPasses()
	{
		for (std::thread &maker : m_makers)
		{
			if (maker.joinable())
				maker.join();
		}
	}

	void MakePass()
	{
		VkDescriptorSetLayoutBinding bindings[NUM_PICTURES] = {};
		for (uint32_t i = 0; i < NUM_PICTURES; i++)
		{
			bindings[i].binding = i;
			bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			bindings[i].descriptorCount = 1;
			bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
		}
		VkDescriptorSetLayoutCreateInfo setLayout = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
		setLayout.bindingCount = NUM_PICTURES;
		setLayout.pBindings = bindings;
		CheckVulkan(vk.CreateDescriptorSetLayout(g_card.m_device, &setLayout, NULL, &m_setLayout), "vkCreateDescriptorSetLayout");
		const VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, NUM_PICTURES * 2 };
		VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		pool.maxSets = 2;
		pool.poolSizeCount = 1;
		pool.pPoolSizes = &size;
		CheckVulkan(vk.CreateDescriptorPool(g_card.m_device, &pool, NULL, &m_sets), "vkCreateDescriptorPool");
		VkDescriptorSetAllocateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		set.descriptorPool = m_sets;
		const VkDescriptorSetLayout both[] = { m_setLayout, m_setLayout };
		set.descriptorSetCount = 2;
		set.pSetLayouts = both;
		CheckVulkan(vk.AllocateDescriptorSets(g_card.m_device, &set, m_set), "vkAllocateDescriptorSets");

		const VkPushConstantRange values = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(PassConstants) };
		VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
		const VkDescriptorSetLayout layouts[] = { GetTextureLayout(), m_setLayout };
		layout.setLayoutCount = 2;
		layout.pSetLayouts = layouts;
		layout.pushConstantRangeCount = 1;
		layout.pPushConstantRanges = &values;
		CheckVulkan(vk.CreatePipelineLayout(g_card.m_device, &layout, NULL, &m_layout), "vkCreatePipelineLayout");
		static const struct { const unsigned int *m_words; size_t m_size; } codes[NUM_PASSES] = { { s_pathCode, sizeof(s_pathCode) }, { s_smokeCode, sizeof(s_smokeCode) }, { s_liveCode, sizeof(s_liveCode) }, { s_airCode, sizeof(s_airCode) }, { s_filterCode, sizeof(s_filterCode) }, { s_smoothCode, sizeof(s_smoothCode) }, { s_fencesCode, sizeof(s_fencesCode) },
			{ s_measureCode, sizeof(s_measureCode) }, { s_developCode, sizeof(s_developCode) }, { s_showCode, sizeof(s_showCode) } };
		for (int i = 0; i < NUM_PASSES; i++)
		{
			m_makers[i] = std::thread([this, i] {
				VkShaderModule module = VK_NULL_HANDLE;
				VkShaderModuleCreateInfo code = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
				code.codeSize = codes[i].m_size;
				code.pCode = codes[i].m_words;
				CheckVulkan(vk.CreateShaderModule(g_card.m_device, &code, NULL, &module), "vkCreateShaderModule");
				VkComputePipelineCreateInfo pass = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
				pass.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
				pass.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
				pass.stage.module = module;
				pass.stage.pName = "main";
				pass.flags = VK_PIPELINE_CREATE_DISPATCH_BASE_BIT;		// for the strips of TRACE
				pass.layout = m_layout;
				CheckVulkan(vk.CreateComputePipelines(g_card.m_device, VK_NULL_HANDLE, 1, &pass, NULL, &m_passes[i]), "vkCreateComputePipelines");
				vk.DestroyShaderModule(g_card.m_device, module, NULL);
				m_numMade++;
			});
		}
		m_eyes.Create(MAX_VIEWS * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::CARD);
	}

	Frame m_frames[NUM_FRAMES] = {};
	int m_frame = 0;
	Swapchain m_swapchain;
	enum { NUM_PAIRS = 5, SEEN_MOTION = NUM_PAIRS * 2 + 1, MATTE_ONE = NUM_PAIRS * 2 + 4, GLOW_LIGHT = NUM_PAIRS * 2 + 8, WIRES, NUM_SEEN, NUM_PICTURES = 2 + NUM_SEEN };
	Image m_picture, m_collected, m_seen[NUM_SEEN];
	bool m_side = false, m_hasSeen = false;		// which half of the pairs in m_seen is that of this picture, and whether there is a last one
	std::vector<ViewValues> m_viewsBefore;
	uint32_t m_show = 0;			// FLATOUT_SEE: what the camera sees as colours, see SHOW in path.glsl
	uint32_t m_numPasses = 0;		// in m_collected
	uint32_t m_firstRow = 0, m_rows = 8, m_rowsOfFrame[NUM_FRAMES] = {};		// the next strip for m_collected in groups of 8 lines, how many at once, and how many a picture had
	uint32_t m_numPictures = 0;		// that were live
	bool m_isClean = false;			// a picture for a comparison: only from passes of its own
	PathValues m_last = {};			// of the last picture
	PassTimer m_timer;
	DrawnSize m_drawnSize { 0.6875f, 0.4f, 0.92f };
	float m_sizeOfFrame[NUM_FRAMES] = {};		// 0: it had no picture of its own
	Upscaler m_upscaler;
	float m_jitterBefore[2] = {};
	PanelStates m_states;
	Panels m_panels;
	PathWorld m_world;
	std::vector<ViewValues> m_views;
	IDirect3DSurface9 *m_screen = NULL;		// what the game draws into, when it is not a texture
	bool m_isShown = false;
	VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
	VkDescriptorPool m_sets = VK_NULL_HANDLE;
	VkDescriptorSet m_set[2] = {};		// in turns
	VkPipelineLayout m_layout = VK_NULL_HANDLE;
	enum { TRACE, SMOKE, LIVE, AIR, FILTER, SMOOTH, FENCES, MEASURE, DEVELOP, SHOW, NUM_PASSES };
	VkPipeline m_passes[NUM_PASSES] = {};
	std::thread m_makers[NUM_PASSES];
	std::atomic<int> m_numMade { 0 };
	Buffer m_eyes;					// a number for each view, that of the last picture
	uint32_t m_numEyes = 0;
	float m_eyesTime = 0.0f;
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
