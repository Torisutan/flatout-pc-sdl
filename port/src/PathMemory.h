// What the path tracer keeps on the card: memory, buffers, images, the copies to them, the table of all textures of the game, and the time that each pass takes.
#ifndef PORT_PATHMEMORY_H
#define PORT_PATHMEMORY_H

#include "Vulkan.h"
#include <map>
#include <vector>
#include "Resources.h"

const int NUM_FRAMES = 2;		// the card is at most one picture behind
const uint32_t MAX_SLOTS = 8192;		// two for each texture

// A part of a larger block, as a card only gives a limited number of blocks and each takes long
struct MemoryBlock;
struct Memory
{
	MemoryBlock *m_block = NULL;
	VkDeviceSize m_offset = 0, m_size = 0;
};

// Destroyed things are kept until the card has finished the pictures that may use them
struct Buffer
{
	enum Place { CARD, UPLOAD, READBACK };		// the last two are also there for the processor
	bool Create(VkDeviceSize size, VkBufferUsageFlags usage, Place place);
	void Destroy();

	VkBuffer m_buffer = VK_NULL_HANDLE;
	VkDeviceAddress m_address = 0;		// shaders read a buffer through it
	VkDeviceSize m_size = 0;
	void *m_data = NULL;
	Memory m_memory;
};

struct Image
{
	// light: a second view that gives the numbers of a picture as light, so that they can be added up
	bool Create(uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage, uint32_t levels = 1, VkFormat light = VK_FORMAT_UNDEFINED);
	void Destroy();

	VkImage m_image = VK_NULL_HANDLE;
	VkImageView m_view = VK_NULL_HANDLE, m_lightView = VK_NULL_HANDLE;
	uint32_t m_width = 0, m_height = 0;
	Memory m_memory;
};

void DestroyTree(VkAccelerationStructureKHR tree);		// when the card is done with it, as above

// How an image is used, one after the other
struct Use
{
	VkImageLayout m_layout;
	VkPipelineStageFlags2 m_stage;
	VkAccessFlags2 m_access;
};
void ChangeUse(VkCommandBuffer commands, VkImage image, const Use &from, const Use &to);

// Memory for one picture, that the processor writes and the card reads: as a source of copies, or through its address
struct Room
{
	VkBuffer m_buffer;
	VkDeviceSize m_offset;
	VkDeviceAddress m_address;
	void *m_data;
};

// Everything here belongs to the picture between BeginPathFrame and the next one. The card is done with the last picture of the same frame then
bool OpenPathMemory();
void ClosePathMemory();		// the card has to be idle
void BeginPathFrame(int frame, VkCommandBuffer copies);
Room TakeRoom(VkDeviceSize size, VkDeviceSize alignment = 16);

struct PathTexture : MemoryTexture
{
	PathTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool);
	~PathTexture();
	void Copy();
	HRESULT LockRect(UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
	{
		const HRESULT result = MemoryTexture::LockRect(level, locked, rect, flags);
		m_numLocks += SUCCEEDED(result);
		return result;
	}
	HRESULT UnlockRect(UINT level)
	{
		m_numLocks -= m_numLocks > 0;
		return MemoryTexture::UnlockRect(level);
	}

	int m_numLocks = 0;			// the loading screen draws while the game reads a file into a texture
	uint64_t m_number;		// counts all
	Image m_image;
	uint32_t m_slot = 0;		// the numbers of the picture, the next one is the same as light. 0: it has nothing yet, that slot is white
};
// Copies all that has changed. Before anything else takes room, as it may wait for the card in between
void CopyTextures();
VkDescriptorSetLayout GetTextureLayout();
VkDescriptorSet GetTextureSet();		// binding 0: the samplers (+ 1: u is not repeated, + 2: v, + 4: sharp for flat views), 1: the slots
std::vector<uint32_t> GetTextureSlots();
void ShowMemory();		// for FLATOUT_STATS

// The milliseconds of the card for each pass. With FLATOUT_STATS the middle one of 100 pictures is written as GlRenderer does
struct PassTimer
{
	enum { MAX_MARKS = 64 };
	void Open();
	void Close();
	void BeginFrame(int frame, VkCommandBuffer commands);
	void Begin(const char *name);		// a constant text. NULL: nothing is measured from here on

	VkQueryPool m_pools[NUM_FRAMES] = {};
	std::vector<const char *> m_names[NUM_FRAMES];
	std::vector<std::pair<const char *, std::vector<float>>> m_times;		// in the order in which they came
	std::vector<float> m_sums;
	float m_last = 0.0f;		// of the picture before with the same frame, all passes. 0: not known
	bool m_isWritten = false;
	int m_frame = 0;
	VkCommandBuffer m_commands = VK_NULL_HANDLE;
};

#endif
