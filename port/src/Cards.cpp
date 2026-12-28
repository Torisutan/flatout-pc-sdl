// How strong the computer is, for the options that nobody has chosen yet. Vulkan tells which graphics chips there are without a window, with a few declarations of its interface here
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "Port.h"

#if !defined(__APPLE__) && !(defined(__linux__) && (defined(__arm__) || defined(__aarch64__)))
#if defined(_WIN32) && !defined(_WIN64)
#define VULKAN_CALL __stdcall
#else
#define VULKAN_CALL
#endif

namespace
{
enum { CHIP_BUILT_IN = 1, CHIP_CARD = 2, CHIP_VIRTUAL = 3, CHIP_PROCESSOR = 4 };		// VkPhysicalDeviceType
struct Chip
{
	int m_type;
	std::string m_name;
};
struct InstanceInfo		// VkInstanceCreateInfo
{
	int m_type;
	const void *m_next;
	Uint32 m_flags;
	const void *m_application;
	Uint32 m_numLayers;
	const char *const *m_layers;
	Uint32 m_numExtensions;
	const char *const *m_extensions;
};
struct ChipInfo			// VkPhysicalDeviceProperties, which has 824 bytes
{
	Uint32 m_versions[4];
	int m_type;
	char m_name[256];
	Uint64 m_rest[256];
};
typedef void (VULKAN_CALL *Function)();
typedef Function (VULKAN_CALL *GetFunction)(void *instance, const char *name);
typedef int (VULKAN_CALL *CreateInstance)(const InstanceInfo *info, const void *allocator, void **instance);
typedef void (VULKAN_CALL *DestroyInstance)(void *instance, const void *allocator);
typedef int (VULKAN_CALL *GetChips)(void *instance, Uint32 *count, void **chips);
typedef void (VULKAN_CALL *GetChipInfo)(void *chip, ChipInfo *info);

std::vector<Chip> FindChips()
{
	std::vector<Chip> found;
#ifdef _WIN32
	SDL_SharedObject *library = SDL_LoadObject("vulkan-1.dll");
#else
	SDL_SharedObject *library = SDL_LoadObject("libvulkan.so.1");
#endif
	if (!library)
		return found;
	GetFunction get = (GetFunction)SDL_LoadFunction(library, "vkGetInstanceProcAddr");
	CreateInstance create = get ? (CreateInstance)get(NULL, "vkCreateInstance") : NULL;
	InstanceInfo info = {};
	info.m_type = 1;
	void *instance = NULL;
	if (create && create(&info, NULL, &instance) == 0 && instance)
	{
		GetChips getChips = (GetChips)get(instance, "vkEnumeratePhysicalDevices");
		GetChipInfo getInfo = (GetChipInfo)get(instance, "vkGetPhysicalDeviceProperties");
		DestroyInstance destroy = (DestroyInstance)get(instance, "vkDestroyInstance");
		void *chips[16];
		Uint32 count = 16;
		if (getChips && getInfo && getChips(instance, &count, chips) >= 0)		// more than 16 are no error
		{
			for (Uint32 i = 0; i < count && i < 16; i++)
			{
				ChipInfo chip = {};
				getInfo(chips[i], &chip);
				chip.m_name[sizeof(chip.m_name) - 1] = 0;
				found.push_back({ chip.m_type, chip.m_name });
			}
		}
		if (destroy)
			destroy(instance, NULL);
	}
	SDL_UnloadObject(library);
	return found;
}

// The one that OpenGL draws with: in a laptop with two it is often the one that is built in
std::string FindDrawingChip()
{
	std::string name;
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
		return name;
	// The first question about an option can come while the game opens its own window
	SDL_Window *windowBefore = SDL_GL_GetCurrentWindow();
	SDL_GLContext contextBefore = SDL_GL_GetCurrentContext();
	SDL_Window *window = SDL_CreateWindow("FlatOut", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
	SDL_GLContext context = window ? SDL_GL_CreateContext(window) : NULL;
	typedef const unsigned char *(VULKAN_CALL *GetString)(unsigned int name);		// APIENTRY is the same
	GetString getString = context ? (GetString)SDL_GL_GetProcAddress("glGetString") : NULL;
	const unsigned char *text = getString ? getString(0x1F01) : NULL;		// GL_RENDERER
	if (text)
		name = (const char *)text;
	if (context)
		SDL_GL_DestroyContext(context);
	if (window)
		SDL_DestroyWindow(window);
	if (contextBefore)
		SDL_GL_MakeCurrent(windowBefore, contextBefore);
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	return name;
}

size_t CountEqual(const std::string &a, const std::string &b)
{
	size_t count = 0;
	while (count < a.size() && count < b.size() && a[count] == b[count])
		count++;
	return count;
}

int FindStrength()
{
	std::vector<Chip> chips = FindChips();
	bool hasCard = false, hasBuiltIn = false, hasProcessor = false;
	for (const Chip &chip : chips)
	{
		hasCard |= chip.m_type == CHIP_CARD || chip.m_type == CHIP_VIRTUAL;
		hasBuiltIn |= chip.m_type == CHIP_BUILT_IN;
		hasProcessor |= chip.m_type == CHIP_PROCESSOR;
	}
	if (hasCard && hasBuiltIn)
	{
		std::string name = FindDrawingChip();
		if (!name.compare(0, 5, "Mesa "))
			name.erase(0, 5);
		size_t best = 0;
		for (const Chip &chip : chips)
		{
			// "AMD Radeon RX 9060 XT (radeonsi, ..." and "AMD Radeon RX 9060 XT (RADV ...", and the names of two chips can begin alike
			const size_t equal = CountEqual(name, chip.m_name);
			if (equal <= best)
				continue;
			best = equal;
			hasCard = chip.m_type == CHIP_CARD || chip.m_type == CHIP_VIRTUAL;
		}
	}
	if (hasCard)
		return COMPUTER_STRONG;
	return hasProcessor && !hasBuiltIn ? COMPUTER_WEAK : COMPUTER_MIDDLE;		// without Vulkan it is an old one
}
}
#endif

int PortGetStrength()
{
#if defined(__APPLE__)
	return COMPUTER_STRONG;
#elif defined(__linux__) && (defined(__arm__) || defined(__aarch64__))
	return COMPUTER_WEAK;
#else
	static const int strength = FindStrength();
	return strength;
#endif
}
