#include "Vulkan.h"
#include "Fsr4.h"
#include "Port.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

VulkanFunctions vk;
VulkanCard g_card;

namespace
{
SDL_SharedObject *s_library;
VkDebugUtilsMessengerEXT s_messenger;		// only with the validation layers
PFN_vkDestroyDebugUtilsMessengerEXT s_destroyMessenger;

const char *const s_extensions[] = { VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME };

// All that the renderer needs of a card, chained for the question whether it is there and then for the wish to have it
struct Features
{
	Features()
	{
		m_all.pNext = &m_12;
		m_12.pNext = &m_13;
		m_13.pNext = &m_trees;
		m_trees.pNext = &m_rays;
	}
	Features(const Features &) = delete;
	// The switches as a list. All of them have to be there
	std::vector<VkBool32 *> GetNeeded()
	{
		return { &m_all.features.shaderInt64, &m_all.features.samplerAnisotropy, &m_all.features.textureCompressionBC, &m_12.bufferDeviceAddress, &m_12.scalarBlockLayout, &m_12.descriptorIndexing,
			&m_12.runtimeDescriptorArray, &m_12.descriptorBindingPartiallyBound, &m_12.descriptorBindingSampledImageUpdateAfterBind, &m_12.descriptorBindingUpdateUnusedWhilePending, &m_12.shaderSampledImageArrayNonUniformIndexing,
			&m_13.synchronization2, &m_13.dynamicRendering, &m_13.maintenance4, &m_13.shaderDemoteToHelperInvocation, &m_trees.accelerationStructure, &m_rays.rayQuery };
	}

	VkPhysicalDeviceFeatures2 m_all = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	VkPhysicalDeviceVulkan12Features m_12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
	VkPhysicalDeviceVulkan13Features m_13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
	VkPhysicalDeviceAccelerationStructureFeaturesKHR m_trees = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
	VkPhysicalDeviceRayQueryFeaturesKHR m_rays = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
};

// What FSR 4 takes when the card has it. Its library does not say what it needs, so it is given all that the card can do, as in AMD's example
struct AllFeatures
{
	AllFeatures()
	{
		m_all.pNext = &m_11;
		m_11.pNext = &m_12;
		m_12.pNext = &m_13;
		m_13.pNext = &m_trees;
		m_trees.pNext = &m_rays;
		m_rays.pNext = &m_matrices;
		m_matrices.pNext = &m_bytes;
	}
	AllFeatures(const AllFeatures &) = delete;

	VkPhysicalDeviceFeatures2 m_all = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	VkPhysicalDeviceVulkan11Features m_11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
	VkPhysicalDeviceVulkan12Features m_12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
	VkPhysicalDeviceVulkan13Features m_13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
	VkPhysicalDeviceAccelerationStructureFeaturesKHR m_trees = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
	VkPhysicalDeviceRayQueryFeaturesKHR m_rays = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
	VkPhysicalDeviceCooperativeMatrixFeaturesKHR m_matrices = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR };
	VkPhysicalDeviceShaderFloat8FeaturesEXT m_bytes = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT8_FEATURES_EXT };
};

bool s_isAsking;		// only whether there is a card, so without a word

bool Refuse(const char *reason)
{
	if (!s_isAsking)
		fprintf(stderr, "no path tracing: %s\n", reason);
	CloseVulkan();
	return false;
}

VKAPI_ATTR VkBool32 VKAPI_CALL TellFault(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT *data, void *)
{
	fprintf(stderr, "Vulkan: %s\n", data->pMessage);
	return VK_FALSE;
}

bool HasLayer(const char *name)
{
	uint32_t count = 0;
	vk.EnumerateInstanceLayerProperties(&count, NULL);
	std::vector<VkLayerProperties> layers(count);
	vk.EnumerateInstanceLayerProperties(&count, layers.data());
	return std::any_of(layers.begin(), layers.end(), [&](const VkLayerProperties &layer) { return !strcmp(layer.layerName, name); });
}

std::set<std::string> GetExtensions(VkPhysicalDevice card)
{
	uint32_t count = 0;
	vk.EnumerateDeviceExtensionProperties(card, NULL, &count, NULL);
	std::vector<VkExtensionProperties> found(count);
	vk.EnumerateDeviceExtensionProperties(card, NULL, &count, found.data());
	std::set<std::string> names;
	for (const VkExtensionProperties &extension : found)
		names.insert(extension.extensionName);
	return names;
}

bool HasExtensions(VkPhysicalDevice card, bool shows)
{
	const std::set<std::string> names = GetExtensions(card);
	for (const char *name : s_extensions)
	{
		if (!names.count(name))
			return false;
	}
	return !shows || names.count(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
}

// One queue for all, which every card has. -1: none, or it cannot show pictures in the window
int FindFamily(VkPhysicalDevice card)
{
	uint32_t count = 0;
	vk.GetPhysicalDeviceQueueFamilyProperties(card, &count, NULL);
	std::vector<VkQueueFamilyProperties> families(count);
	vk.GetPhysicalDeviceQueueFamilyProperties(card, &count, families.data());
	const VkQueueFlags needed = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
	for (uint32_t i = 0; i < count; i++)
	{
		VkBool32 shows = VK_TRUE;
		if (g_card.m_surface)
			vk.GetPhysicalDeviceSurfaceSupportKHR(card, i, g_card.m_surface, &shows);
		if ((families[i].queueFlags & needed) == needed && shows)
			return i;
	}
	return -1;
}

bool FitsCard(VkPhysicalDevice card)
{
	VkPhysicalDeviceProperties properties;
	vk.GetPhysicalDeviceProperties(card, &properties);
	if (properties.apiVersion < VK_API_VERSION_1_3 || !HasExtensions(card, g_card.m_surface != VK_NULL_HANDLE) || FindFamily(card) < 0)
		return false;
	Features features;
	vk.GetPhysicalDeviceFeatures2(card, &features.m_all);
	for (const VkBool32 *needed : features.GetNeeded())
	{
		if (!*needed)
			return false;
	}
	return true;
}

// The first half of OpenVulkan: all but the device
bool FindCard(SDL_Window *window)
{
	g_card = VulkanCard();
	g_card.m_window = window;
	bool shows = SDL_GetWindowFlags(window) & SDL_WINDOW_VULKAN;
#ifdef _WIN32
	// Without a screen, for tests: the drivers there have no surface for that (VK_EXT_headless_surface), and the picture is made without one as well
	const char *driver = SDL_GetCurrentVideoDriver();
	if (driver && !strcmp(driver, "offscreen"))
		shows = false;
#endif
	PFN_vkGetInstanceProcAddr get = shows ? (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr() : NULL;
	if (!get)
	{
#ifdef _WIN32
		s_library = SDL_LoadObject("vulkan-1.dll");
#else
		s_library = SDL_LoadObject("libvulkan.so.1");
#endif
		get = s_library ? (PFN_vkGetInstanceProcAddr)SDL_LoadFunction(s_library, "vkGetInstanceProcAddr") : NULL;
	}
	if (!get)
		return Refuse("there is no Vulkan");
#define VULKAN_FIND_GLOBAL(name) vk.name = (PFN_vk##name)get(NULL, "vk" #name);
	VULKAN_GLOBAL_FUNCTIONS(VULKAN_FIND_GLOBAL)
	uint32_t version = 0;
	if (!vk.CreateInstance || !vk.EnumerateInstanceVersion || vk.EnumerateInstanceVersion(&version) || version < VK_API_VERSION_1_3)
		return Refuse("it needs Vulkan 1.3");

	std::vector<const char *> extensions, layers;
	if (shows)
	{
		Uint32 count = 0;
		const char *const *names = SDL_Vulkan_GetInstanceExtensions(&count);
		extensions.assign(names, names + (names ? count : 0));
	}
	VkDebugUtilsMessengerCreateInfoEXT messenger = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
	messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
	messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
	messenger.pfnUserCallback = TellFault;
	const bool wantsChecks = !s_isAsking && getenv("FLATOUT_GPU_DEBUG") != NULL, isChecked = wantsChecks && HasLayer("VK_LAYER_KHRONOS_validation");
	if (isChecked)
	{
		layers.push_back("VK_LAYER_KHRONOS_validation");
		extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	}
	if (wantsChecks)
		fprintf(stderr, "Vulkan: %s\n", isChecked ? "checked by the validation layers" : "there are no validation layers");
	VkApplicationInfo application = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
	application.apiVersion = VK_API_VERSION_1_3;
	VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	info.pApplicationInfo = &application;
	info.enabledLayerCount = layers.size();
	info.ppEnabledLayerNames = layers.data();
	info.enabledExtensionCount = extensions.size();
	info.ppEnabledExtensionNames = extensions.data();
	if (!CheckVulkan(vk.CreateInstance(&info, NULL, &g_card.m_instance), "vkCreateInstance"))
		return Refuse("no instance");
#define VULKAN_FIND_INSTANCE(name) vk.name = (PFN_vk##name)get(g_card.m_instance, "vk" #name);
	VULKAN_INSTANCE_FUNCTIONS(VULKAN_FIND_INSTANCE)
	VULKAN_WINDOW_FUNCTIONS(VULKAN_FIND_INSTANCE)
	if (isChecked)
	{
		PFN_vkCreateDebugUtilsMessengerEXT create = (PFN_vkCreateDebugUtilsMessengerEXT)get(g_card.m_instance, "vkCreateDebugUtilsMessengerEXT");
		s_destroyMessenger = (PFN_vkDestroyDebugUtilsMessengerEXT)get(g_card.m_instance, "vkDestroyDebugUtilsMessengerEXT");
		if (create && s_destroyMessenger)
			create(g_card.m_instance, &messenger, NULL, &s_messenger);
	}
	if (shows && !SDL_Vulkan_CreateSurface(window, g_card.m_instance, NULL, &g_card.m_surface))
		return Refuse(SDL_GetError());

	// A graphics card before one that is built in
	uint32_t count = 0;
	vk.EnumeratePhysicalDevices(g_card.m_instance, &count, NULL);
	std::vector<VkPhysicalDevice> cards(count);
	vk.EnumeratePhysicalDevices(g_card.m_instance, &count, cards.data());
	for (VkPhysicalDevice card : cards)
	{
		if (!FitsCard(card))
			continue;
		VkPhysicalDeviceProperties properties;
		vk.GetPhysicalDeviceProperties(card, &properties);
		if (g_card.m_physical && (properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU || g_card.m_properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU))
			continue;
		g_card.m_physical = card;
		g_card.m_properties = properties;
	}
	if (!g_card.m_physical)
		return Refuse("no graphics card that can follow rays (VK_KHR_ray_query)");
	vk.GetPhysicalDeviceMemoryProperties(g_card.m_physical, &g_card.m_memory);
	g_card.m_family = FindFamily(g_card.m_physical);
	return true;
}
}

bool CheckVulkan(VkResult result, const char *what)
{
	static std::set<std::string> told;
	if (result != VK_SUCCESS && !s_isAsking && told.insert(what).second)
		fprintf(stderr, "Vulkan: %s: %d\n", what, result);
	return result >= 0;
}

bool OpenVulkan(SDL_Window *window)
{
	if (!FindCard(window))
		return false;
	Features features;
	for (VkBool32 *needed : features.GetNeeded())
		*needed = VK_TRUE;
	std::vector<const char *> extensions(std::begin(s_extensions), std::end(s_extensions));
	if (g_card.m_surface)
		extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	AllFeatures all;
	const bool givesAll = WantsFsr4();
	if (givesAll)
	{
		const std::set<std::string> names = GetExtensions(g_card.m_physical);
		const bool hasMatrices = names.count(VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME), hasBytes = hasMatrices && names.count(VK_EXT_SHADER_FLOAT8_EXTENSION_NAME);
		all.m_rays.pNext = hasMatrices ? &all.m_matrices : NULL;
		all.m_matrices.pNext = hasBytes ? &all.m_bytes : NULL;
		if (hasMatrices)
			extensions.push_back(VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME);
		if (hasBytes)
			extensions.push_back(VK_EXT_SHADER_FLOAT8_EXTENSION_NAME);
		vk.GetPhysicalDeviceFeatures2(g_card.m_physical, &all.m_all);
		all.m_all.features.robustBufferAccess = all.m_13.robustImageAccess = VK_FALSE;		// they cost time
		all.m_trees.accelerationStructureCaptureReplay = all.m_12.bufferDeviceAddressCaptureReplay = VK_FALSE;		// for tools
	}
	const float priority = 1.0f;
	VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	queue.queueFamilyIndex = g_card.m_family;
	queue.queueCount = 1;
	queue.pQueuePriorities = &priority;
	VkDeviceCreateInfo device = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
	device.pNext = givesAll ? &all.m_all : &features.m_all;
	device.queueCreateInfoCount = 1;
	device.pQueueCreateInfos = &queue;
	device.enabledExtensionCount = extensions.size();
	device.ppEnabledExtensionNames = extensions.data();
	if (!CheckVulkan(vk.CreateDevice(g_card.m_physical, &device, NULL, &g_card.m_device), "vkCreateDevice"))
		return Refuse("no device");
	bool isComplete = true;
#define VULKAN_FIND_DEVICE(name) vk.name = (PFN_vk##name)vk.GetDeviceProcAddr(g_card.m_device, "vk" #name); isComplete &= vk.name != NULL;
	VULKAN_DEVICE_FUNCTIONS(VULKAN_FIND_DEVICE)
	if (g_card.m_surface)
	{
		VULKAN_SWAPCHAIN_FUNCTIONS(VULKAN_FIND_DEVICE)
	}
	if (!isComplete)
		return Refuse("the driver is not complete");
	vk.GetDeviceQueue(g_card.m_device, g_card.m_family, 0, &g_card.m_queue);
	fprintf(stderr, "Vulkan %u.%u with path tracing, %s\n", VK_API_VERSION_MAJOR(g_card.m_properties.apiVersion), VK_API_VERSION_MINOR(g_card.m_properties.apiVersion), g_card.m_properties.deviceName);
	return true;
}

void CloseVulkan()
{
	if (g_card.m_device && vk.DestroyDevice)
		vk.DestroyDevice(g_card.m_device, NULL);
	if (g_card.m_surface)
		vk.DestroySurfaceKHR(g_card.m_instance, g_card.m_surface, NULL);
	if (s_messenger)
		s_destroyMessenger(g_card.m_instance, s_messenger, NULL);
	s_messenger = VK_NULL_HANDLE;
	if (g_card.m_instance && vk.DestroyInstance)
		vk.DestroyInstance(g_card.m_instance, NULL);
	g_card = VulkanCard();
	if (s_library)
		SDL_UnloadObject(s_library);
	s_library = NULL;
}

bool PortCanFollowRays()
{
	if (g_card.m_instance)
		return true;		// it does so already
	s_isAsking = true;
	const bool isThere = FindCard(NULL) && g_card.m_properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU;		// a processor can, but takes seconds for a picture
	CloseVulkan();
	s_isAsking = false;
	return isThere;
}
