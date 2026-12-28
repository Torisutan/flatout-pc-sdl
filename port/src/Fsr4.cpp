#include "Fsr4.h"
#include "Port.h"

#ifdef _WIN32
#include <cfloat>
#include <cstdio>
#include <string>
#include <SDL3/SDL.h>
#include "../../third_party/fsr4/upscalers/include/ffx_upscale.h"

namespace
{
// From vk/ffx_api_vk.h of the SDK, which wants the headers of a whole Vulkan SDK
struct CardDescription
{
	ffxCreateContextDescHeader m_header;
	VkDevice m_device;
	VkPhysicalDevice m_physical;
	PFN_vkGetDeviceProcAddr m_find;
};
const ffxStructType_t CARD_DESCRIPTION = FFX_API_MAKE_BACKEND_SUB_ID(FFX_API_BACKEND_ID_VK, 0x03);

SDL_SharedObject *s_library;
PfnFfxCreateContext s_create;
PfnFfxDestroyContext s_destroy;
PfnFfxDispatch s_dispatch;
PfnFfxQuery s_query;

std::string GetLibraryName(const char *name)
{
	const char *folder = SDL_GetBasePath();
	return (folder ? folder : "") + std::string(name);
}

bool Load()
{
	if (s_library)
		return true;
	s_library = SDL_LoadObject(GetLibraryName("amd_fidelityfx_loader_vk.dll").c_str());
	if (!s_library)
		return false;
	s_create = (PfnFfxCreateContext)SDL_LoadFunction(s_library, "ffxCreateContext");
	s_destroy = (PfnFfxDestroyContext)SDL_LoadFunction(s_library, "ffxDestroyContext");
	s_dispatch = (PfnFfxDispatch)SDL_LoadFunction(s_library, "ffxDispatch");
	s_query = (PfnFfxQuery)SDL_LoadFunction(s_library, "ffxQuery");
	if (s_create && s_destroy && s_dispatch && s_query)
		return true;
	CloseFsr4();
	return false;
}

void Tell(uint32_t, const wchar_t *text) { fprintf(stderr, "FSR 4: %ls\n", text); }

FfxApiResource GetPicture(const Image *image, uint32_t format)
{
	FfxApiResource resource = {};
	resource.resource = (void *)image->m_image;
	resource.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
	resource.description.format = format;
	resource.description.width = image->m_width;
	resource.description.height = image->m_height;
	resource.description.depth = resource.description.mipCount = 1;
	resource.description.usage = FFX_API_RESOURCE_USAGE_UAV;
	resource.state = FFX_API_RESOURCE_STATE_UNORDERED_ACCESS;
	return resource;
}
}

bool PortHasFsr4()
{
	return SDL_GetPathInfo(GetLibraryName("amd_fidelityfx_loader_vk.dll").c_str(), NULL) && SDL_GetPathInfo(GetLibraryName("amd_fidelityfx_upscaler_vk.dll").c_str(), NULL);
}

bool WantsFsr4() { return GetPortOption(OPTION_UPSCALER) == 4.0f && PortHasFsr4(); }

void *MakeFsr4(const uint32_t *largest, const uint32_t *wholeSize)
{
	if (!Load())
		return NULL;
	ffxCreateContextDescUpscaleVersion version = {};
	version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
	version.version = FFX_UPSCALER_VERSION;
	CardDescription card = { { CARD_DESCRIPTION, &version.header }, g_card.m_device, g_card.m_physical, vk.GetDeviceProcAddr };
	ffxCreateContextDescUpscale upscaler = {};
	upscaler.header = { FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &card.m_header };
	upscaler.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_DEPTH_INFINITE | FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
	if (SDL_getenv("FLATOUT_GPU_DEBUG"))
	{
		upscaler.flags |= FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
		upscaler.fpMessage = Tell;
	}
	upscaler.maxRenderSize = { largest[0], largest[1] };
	upscaler.maxUpscaleSize = { wholeSize[0], wholeSize[1] };
	ffxContext context = NULL;
	const ffxReturnCode_t result = s_create(&context, &upscaler.header, NULL);
	if (result != FFX_API_RETURN_OK)
	{
		fprintf(stderr, "no FSR 4 on this graphics card (%u), FSR 3.1 instead\n", result);
		return NULL;
	}
	// The library also has older versions, and takes one of them for a card that is too slow
	ffxQueryGetProviderVersion provider = {};
	provider.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
	s_query(&context, &provider.header);
	fprintf(stderr, "upscaled by AMD's library, version %s\n", provider.versionName ? provider.versionName : "unknown");
	return context;
}

void DestroyFsr4(void *upscaler)
{
	if (upscaler)
		s_destroy(&upscaler, NULL);
}

bool DrawFsr4(VkCommandBuffer commands, void *upscaler, const Fsr4Picture &picture)
{
	ffxDispatchDescUpscale draw = {};
	draw.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
	draw.commandList = commands;
	draw.color = GetPicture(picture.m_color, FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT);
	draw.depth = GetPicture(picture.m_depth, FFX_API_SURFACE_FORMAT_R32_FLOAT);
	draw.motionVectors = GetPicture(picture.m_motion, FFX_API_SURFACE_FORMAT_R16G16_FLOAT);
	draw.reactive = GetPicture(picture.m_reactive, FFX_API_SURFACE_FORMAT_R8_UNORM);
	draw.output = GetPicture(picture.m_made, FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT);
	draw.jitterOffset = { picture.m_jitter[0], picture.m_jitter[1] };
	draw.motionVectorScale = { 1.0f, 1.0f };		// they are in pixels
	draw.renderSize = { picture.m_size[0], picture.m_size[1] };
	draw.upscaleSize = { picture.m_wholeSize[0], picture.m_wholeSize[1] };
	draw.frameTimeDelta = picture.m_seconds * 1000.0f;
	draw.preExposure = 1.0f;
	draw.reset = picture.m_isNew;
	draw.cameraNear = picture.m_nearest;
	draw.cameraFar = FLT_MAX;
	draw.cameraFovAngleVertical = picture.m_angle;
	draw.viewSpaceToMetersFactor = 1.0f;
	const ffxReturnCode_t result = s_dispatch(&upscaler, &draw.header);
	static bool isTold;
	if (result != FFX_API_RETURN_OK && !isTold)
	{
		isTold = true;
		fprintf(stderr, "FSR 4 does not draw (%u), FSR 3.1 instead\n", result);
	}
	return result == FFX_API_RETURN_OK;
}

void CloseFsr4()
{
	if (s_library)
		SDL_UnloadObject(s_library);
	s_library = NULL;
}
#else
bool PortHasFsr4() { return false; }
bool WantsFsr4() { return false; }
void *MakeFsr4(const uint32_t *, const uint32_t *) { return NULL; }
void DestroyFsr4(void *) {}
bool DrawFsr4(VkCommandBuffer, void *, const Fsr4Picture &) { return false; }
void CloseFsr4() {}
#endif
