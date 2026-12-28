#include "PathMemory.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include "Pictures.h"

struct MemoryBlock
{
	VkDeviceMemory m_memory;
	VkDeviceSize m_size;
	uint32_t m_type;
	bool m_forImages, m_isShared;		// shared: more than one thing fits
	char *m_data;
	std::map<VkDeviceSize, VkDeviceSize> m_holes;		// where, and how large
};

namespace
{
const VkDeviceSize BLOCK_SIZE = 64 << 20, LARGE = 16 << 20, ROOM_SIZE = 8 << 20, MOST_ROOM = 64 << 20;
const int NUM_SAMPLERS = 8;

const Use NOTHING = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, 0 };
const Use COPIED_TO = { VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };
const Use READ_BY_PASSES = { VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT };

struct Trash
{
	uint64_t m_picture;		// the last one that may use it
	VkBuffer m_buffer;
	VkImage m_image;
	VkImageView m_views[2];
	Memory m_memory;
	uint32_t m_slot;
	VkAccelerationStructureKHR m_tree = VK_NULL_HANDLE;
};

bool s_isOpen;
uint64_t s_picture;		// counts them
int s_frame;
VkCommandBuffer s_copies;
std::vector<MemoryBlock *> s_blocks;
std::vector<Trash> s_trash;
std::vector<Buffer> s_rooms[NUM_FRAMES];
VkDeviceSize s_used;		// of the last one in the list
// In the order in which they were made, not that of their addresses, or every start would be another one
struct IsOlder { bool operator()(const PathTexture *a, const PathTexture *b) const { return a->m_number < b->m_number; } };
std::set<PathTexture *, IsOlder> &s_textures = *new std::set<PathTexture *, IsOlder>;		// also there when the last one goes at the end of the program
std::vector<uint32_t> s_freeSlots;
Image s_white;
VkSampler s_samplers[NUM_SAMPLERS];
VkDescriptorSetLayout s_layout;
VkDescriptorPool s_pool;
VkDescriptorSet s_set;

int FindType(uint32_t types, VkMemoryPropertyFlags wanted)
{
	for (uint32_t i = 0; i < g_card.m_memory.memoryTypeCount; i++)
	{
		if ((types >> i & 1) && (g_card.m_memory.memoryTypes[i].propertyFlags & wanted) == wanted)
			return i;
	}
	return -1;
}

// Built-in chips often have one kind of memory for everything, so a block that began with things of the card may get some of the processor too
bool Map(MemoryBlock *block)
{
	void *data = NULL;
	if (!block->m_data && CheckVulkan(vk.MapMemory(g_card.m_device, block->m_memory, 0, VK_WHOLE_SIZE, 0, &data), "vkMapMemory"))
		block->m_data = (char *)data;
	return block->m_data != NULL;
}

Memory TakeMemory(const VkMemoryRequirements &needed, Buffer::Place place, bool forImages)
{
	const VkMemoryPropertyFlags shared = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	int type = FindType(needed.memoryTypeBits, place == Buffer::CARD ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT : place == Buffer::UPLOAD ? shared : shared | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
	if (type < 0)
		type = FindType(needed.memoryTypeBits, place == Buffer::CARD ? 0 : shared);
	if (type < 0)
		return Memory();
	Memory memory;
	memory.m_size = needed.size;
	const bool isShared = needed.size <= LARGE;
	for (MemoryBlock *block : s_blocks)
	{
		// Images and buffers side by side would have to keep a distance
		if (!isShared || !block->m_isShared || block->m_type != (uint32_t)type || block->m_forImages != forImages || (place != Buffer::CARD && !Map(block)))
			continue;
		for (const auto &[from, size] : block->m_holes)
		{
			const VkDeviceSize start = (from + needed.alignment - 1) / needed.alignment * needed.alignment, end = from + size, stop = start + needed.size;
			if (stop > end)
				continue;
			const VkDeviceSize first = from;
			block->m_holes.erase(first);
			if (start > first)
				block->m_holes[first] = start - first;
			if (end > stop)
				block->m_holes[stop] = end - stop;
			memory.m_block = block;
			memory.m_offset = start;
			return memory;
		}
	}
	VkMemoryAllocateFlagsInfo flags = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO };
	flags.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
	VkMemoryAllocateInfo info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	info.pNext = forImages ? NULL : &flags;
	info.allocationSize = isShared ? BLOCK_SIZE : needed.size;
	info.memoryTypeIndex = type;
	VkDeviceMemory given = VK_NULL_HANDLE;
	if (!CheckVulkan(vk.AllocateMemory(g_card.m_device, &info, NULL, &given), "vkAllocateMemory"))
		return Memory();
	MemoryBlock *block = new MemoryBlock{ given, info.allocationSize, (uint32_t)type, forImages, isShared, NULL, {} };
	if (place != Buffer::CARD)
		Map(block);
	if (needed.size < block->m_size)
		block->m_holes[needed.size] = block->m_size - needed.size;
	s_blocks.push_back(block);
	memory.m_block = block;
	return memory;
}

void GiveBack(const Memory &memory)
{
	MemoryBlock *block = memory.m_block;
	if (!block)
		return;
	if (!block->m_isShared)
	{
		vk.FreeMemory(g_card.m_device, block->m_memory, NULL);
		s_blocks.erase(std::find(s_blocks.begin(), s_blocks.end(), block));
		delete block;
		return;
	}
	auto hole = block->m_holes.emplace(memory.m_offset, memory.m_size).first;
	auto next = std::next(hole);
	if (next != block->m_holes.end() && hole->first + hole->second == next->first)
	{
		hole->second += next->second;
		block->m_holes.erase(next);
	}
	if (hole != block->m_holes.begin())
	{
		auto last = std::prev(hole);
		if (last->first + last->second == hole->first)
		{
			last->second += hole->second;
			block->m_holes.erase(hole);
		}
	}
}

void ThrowAway(const Trash &trash)
{
	vk.DestroyAccelerationStructureKHR(g_card.m_device, trash.m_tree, NULL);
	vk.DestroyBuffer(g_card.m_device, trash.m_buffer, NULL);
	for (VkImageView view : trash.m_views)
		vk.DestroyImageView(g_card.m_device, view, NULL);
	vk.DestroyImage(g_card.m_device, trash.m_image, NULL);
	GiveBack(trash.m_memory);
	if (trash.m_slot)
		s_freeSlots.push_back(trash.m_slot);
}

void EmptyTrash(uint64_t finished)
{
	size_t kept = 0;
	for (const Trash &trash : s_trash)
	{
		if (trash.m_picture > finished)
			s_trash[kept++] = trash;
		else
			ThrowAway(trash);
	}
	s_trash.resize(kept);
}

void BeginCopies()
{
	VkCommandBufferBeginInfo info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vk.BeginCommandBuffer(s_copies, &info);
}

// A track has more textures than should lie in memory twice at once
void SendCopies()
{
	CheckVulkan(vk.EndCommandBuffer(s_copies), "vkEndCommandBuffer");
	VkCommandBufferSubmitInfo list = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	list.commandBuffer = s_copies;
	VkSubmitInfo2 info = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	info.commandBufferInfoCount = 1;
	info.pCommandBufferInfos = &list;
	CheckVulkan(vk.QueueSubmit2(g_card.m_queue, 1, &info, VK_NULL_HANDLE), "vkQueueSubmit2");
	vk.QueueWaitIdle(g_card.m_queue);
	BeginCopies();
	for (size_t i = 1; i < s_rooms[s_frame].size(); i++)
		s_rooms[s_frame][i].Destroy();
	s_rooms[s_frame].resize(std::min<size_t>(s_rooms[s_frame].size(), 1));
	s_used = 0;
}

void WriteSlot(uint32_t slot, VkImageView view)
{
	const VkDescriptorImageInfo image = { VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
	VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	write.dstSet = s_set;
	write.dstBinding = 1;
	write.dstArrayElement = slot;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
	write.pImageInfo = &image;
	vk.UpdateDescriptorSets(g_card.m_device, 1, &write, 0, NULL);
}

void CopyLevel(const Image &image, uint32_t level, uint32_t width, uint32_t height, const void *data, size_t size)
{
	const Room room = TakeRoom(size);
	if (!room.m_data)
		return;
	memcpy(room.m_data, data, size);
	VkBufferImageCopy2 region = { VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2 };
	region.bufferOffset = room.m_offset;
	region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1 };
	region.imageExtent = { width, height, 1 };
	VkCopyBufferToImageInfo2 copy = { VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2 };
	copy.srcBuffer = room.m_buffer;
	copy.dstImage = image.m_image;
	copy.dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	copy.regionCount = 1;
	copy.pRegions = &region;
	vk.CmdCopyBufferToImage2(s_copies, &copy);
}

bool MakeTable()
{
	for (int i = 0; i < NUM_SAMPLERS; i++)
	{
		VkSamplerCreateInfo info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
		info.magFilter = info.minFilter = VK_FILTER_LINEAR;
		info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
		info.addressModeU = i & 1 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
		info.addressModeV = info.addressModeW = i & 2 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
		info.anisotropyEnable = (i & 4) != 0;
		info.maxAnisotropy = std::min(16.0f, g_card.m_properties.limits.maxSamplerAnisotropy);
		info.maxLod = VK_LOD_CLAMP_NONE;
		CheckVulkan(vk.CreateSampler(g_card.m_device, &info, NULL, &s_samplers[i]), "vkCreateSampler");
	}
	VkDescriptorSetLayoutBinding bindings[2] = {};
	bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
	bindings[0].descriptorCount = NUM_SAMPLERS;
	bindings[0].pImmutableSamplers = s_samplers;
	bindings[1].binding = 1;
	bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
	bindings[1].descriptorCount = MAX_SLOTS;
	bindings[0].stageFlags = bindings[1].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	const VkDescriptorBindingFlags flags[2] = { 0, VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT };
	VkDescriptorSetLayoutBindingFlagsCreateInfo more = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO };
	more.bindingCount = 2;
	more.pBindingFlags = flags;
	VkDescriptorSetLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	layout.pNext = &more;
	layout.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
	layout.bindingCount = 2;
	layout.pBindings = bindings;
	CheckVulkan(vk.CreateDescriptorSetLayout(g_card.m_device, &layout, NULL, &s_layout), "vkCreateDescriptorSetLayout");
	const VkDescriptorPoolSize sizes[2] = { { VK_DESCRIPTOR_TYPE_SAMPLER, NUM_SAMPLERS }, { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, MAX_SLOTS } };
	VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
	pool.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
	pool.maxSets = 1;
	pool.poolSizeCount = 2;
	pool.pPoolSizes = sizes;
	CheckVulkan(vk.CreateDescriptorPool(g_card.m_device, &pool, NULL, &s_pool), "vkCreateDescriptorPool");
	VkDescriptorSetAllocateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
	set.descriptorPool = s_pool;
	set.descriptorSetCount = 1;
	set.pSetLayouts = &s_layout;
	if (!CheckVulkan(vk.AllocateDescriptorSets(g_card.m_device, &set, &s_set), "vkAllocateDescriptorSets"))
		return false;
	s_freeSlots.clear();
	for (uint32_t slot = MAX_SLOTS - 2; slot; slot -= 2)		// the first ones are taken first
		s_freeSlots.push_back(slot);
	return true;
}
}

bool Buffer::Create(VkDeviceSize size, VkBufferUsageFlags usage, Place place)
{
	VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	info.size = size;
	info.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	if (!CheckVulkan(vk.CreateBuffer(g_card.m_device, &info, NULL, &m_buffer), "vkCreateBuffer"))
		return false;
	VkMemoryRequirements needed;
	vk.GetBufferMemoryRequirements(g_card.m_device, m_buffer, &needed);
	m_memory = TakeMemory(needed, place, false);
	if (!m_memory.m_block || !CheckVulkan(vk.BindBufferMemory(g_card.m_device, m_buffer, m_memory.m_block->m_memory, m_memory.m_offset), "vkBindBufferMemory"))
	{
		Destroy();
		return false;
	}
	m_size = size;
	m_data = m_memory.m_block->m_data ? m_memory.m_block->m_data + m_memory.m_offset : NULL;
	VkBufferDeviceAddressInfo address = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
	address.buffer = m_buffer;
	m_address = vk.GetBufferDeviceAddress(g_card.m_device, &address);
	return true;
}
void Buffer::Destroy()
{
	if (m_buffer && s_isOpen)
		s_trash.push_back({ s_picture, m_buffer, VK_NULL_HANDLE, {}, m_memory, 0 });
	*this = Buffer();
}

bool Image::Create(uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage, uint32_t levels, VkFormat light)
{
	const VkFormat formats[2] = { format, light };
	VkImageFormatListCreateInfo list = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO };
	list.viewFormatCount = 2;
	list.pViewFormats = formats;
	VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	if (light)
	{
		info.pNext = &list;
		info.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
	}
	info.imageType = VK_IMAGE_TYPE_2D;
	info.format = format;
	info.extent = { width, height, 1 };
	info.mipLevels = levels;
	info.arrayLayers = 1;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	info.usage = usage;
	if (!CheckVulkan(vk.CreateImage(g_card.m_device, &info, NULL, &m_image), "vkCreateImage"))
		return false;
	VkMemoryRequirements needed;
	vk.GetImageMemoryRequirements(g_card.m_device, m_image, &needed);
	m_memory = TakeMemory(needed, Buffer::CARD, true);
	if (!m_memory.m_block || !CheckVulkan(vk.BindImageMemory(g_card.m_device, m_image, m_memory.m_block->m_memory, m_memory.m_offset), "vkBindImageMemory"))
	{
		Destroy();
		return false;
	}
	m_width = width;
	m_height = height;
	if (!(usage & (VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)))
		return true;
	VkImageViewCreateInfo view = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	view.image = m_image;
	view.viewType = VK_IMAGE_VIEW_TYPE_2D;
	view.format = format;
	view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1 };
	CheckVulkan(vk.CreateImageView(g_card.m_device, &view, NULL, &m_view), "vkCreateImageView");
	view.format = light;
	if (light)
		CheckVulkan(vk.CreateImageView(g_card.m_device, &view, NULL, &m_lightView), "vkCreateImageView");
	return true;
}
void Image::Destroy()
{
	if (m_image && s_isOpen)
		s_trash.push_back({ s_picture, VK_NULL_HANDLE, m_image, { m_view, m_lightView }, m_memory, 0 });
	*this = Image();
}

void DestroyTree(VkAccelerationStructureKHR tree)
{
	if (tree && s_isOpen)
		s_trash.push_back({ s_picture, VK_NULL_HANDLE, VK_NULL_HANDLE, {}, Memory(), 0, tree });
}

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
	barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1 };
	VkDependencyInfo info = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	info.imageMemoryBarrierCount = 1;
	info.pImageMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(commands, &info);
}

bool OpenPathMemory()
{
	s_isOpen = true;
	s_picture = 0;
	return MakeTable();
}

void ClosePathMemory()
{
	// The game may keep textures longer than the device
	for (PathTexture *texture : s_textures)
	{
		texture->m_image.Destroy();
		texture->m_slot = 0;
	}
	s_white.Destroy();
	for (std::vector<Buffer> &rooms : s_rooms)
	{
		for (Buffer &room : rooms)
			room.Destroy();
		rooms.clear();
	}
	EmptyTrash(~0ull);
	vk.DestroyDescriptorPool(g_card.m_device, s_pool, NULL);
	vk.DestroyDescriptorSetLayout(g_card.m_device, s_layout, NULL);
	for (VkSampler &sampler : s_samplers)
		vk.DestroySampler(g_card.m_device, sampler, NULL);
	for (MemoryBlock *block : s_blocks)
	{
		vk.FreeMemory(g_card.m_device, block->m_memory, NULL);
		delete block;
	}
	s_blocks.clear();
	s_isOpen = false;
}

void BeginPathFrame(int frame, VkCommandBuffer copies)
{
	s_picture++;
	EmptyTrash(s_picture > NUM_FRAMES ? s_picture - NUM_FRAMES : 0);
	s_frame = frame;
	s_copies = copies;
	std::vector<Buffer> &rooms = s_rooms[frame];
	for (size_t i = 1; i < rooms.size(); i++)
		rooms[i].Destroy();
	rooms.resize(std::min<size_t>(rooms.size(), 1));
	s_used = 0;
	BeginCopies();
}

Room TakeRoom(VkDeviceSize size, VkDeviceSize alignment)
{
	std::vector<Buffer> &rooms = s_rooms[s_frame];
	s_used = (s_used + alignment - 1) / alignment * alignment;
	if (rooms.empty() || s_used + size > rooms.back().m_size)
	{
		Buffer buffer;
		if (!buffer.Create(max(size, ROOM_SIZE), VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, Buffer::UPLOAD))
			return Room();
		rooms.push_back(buffer);
		s_used = 0;
	}
	const Buffer &buffer = rooms.back();
	const Room room = { buffer.m_buffer, s_used, buffer.m_address + s_used, (char *)buffer.m_data + s_used };
	s_used += size;
	return room;
}

PathTexture::PathTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : MemoryTexture(width, height, levels, usage, format, pool)
{
	static uint64_t s_last;
	m_number = ++s_last;
	s_textures.insert(this);
}
PathTexture::~PathTexture()
{
	s_textures.erase(this);
	m_image.Destroy();
	if (m_slot && s_isOpen)
		s_trash.push_back({ s_picture, VK_NULL_HANDLE, VK_NULL_HANDLE, {}, Memory(), m_slot });
}
void PathTexture::Copy()
{
	const D3DSURFACE_DESC &desc = m_levels.Get(0)->m_desc;
	const bool isCompressed = m_levels.Get(0)->m_compressed, isNew = !m_image.m_image;
	if (isNew)
	{
		VkFormat format = VK_FORMAT_R8G8B8A8_UNORM, light = VK_FORMAT_R8G8B8A8_SRGB;
		if (desc.Format == D3DFMT_DXT1)
			format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, light = VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
		else if (desc.Format == D3DFMT_DXT2 || desc.Format == D3DFMT_DXT3)
			format = VK_FORMAT_BC2_UNORM_BLOCK, light = VK_FORMAT_BC2_SRGB_BLOCK;
		else if (isCompressed)
			format = VK_FORMAT_BC3_UNORM_BLOCK, light = VK_FORMAT_BC3_SRGB_BLOCK;
		if (s_freeSlots.empty() || !m_image.Create(desc.Width, desc.Height, format, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, m_levels.m_count, light))
			return;
		m_slot = s_freeSlots.back();
		s_freeSlots.pop_back();
		WriteSlot(m_slot, m_image.m_view);
		WriteSlot(m_slot + 1, m_image.m_lightView);
	}
	ChangeUse(s_copies, m_image.m_image, isNew ? NOTHING : READ_BY_PASSES, COPIED_TO);
	for (UINT level = 0; level < m_levels.m_count; level++)
	{
		MemorySurface &surface = *m_levels.Get(level);
		// A level that the game has not written yet is black, not what was in the memory before
		if (!surface.m_changed && !(isNew && surface.m_memory.empty()))
			continue;
		surface.m_changed = false;
		const bool isEmpty = surface.m_memory.empty();
		surface.m_memory.resize(surface.m_pitch * surface.GetNumRows());
		if (isCompressed)
			CopyLevel(m_image, level, surface.m_desc.Width, surface.m_desc.Height, surface.m_memory.data(), surface.m_memory.size());
		else
		{
			std::vector<unsigned char> pixels;
			DecodePicture(surface.m_memory.data(), desc.Format, surface.m_pitch, surface.m_desc.Width, surface.m_desc.Height, NULL, pixels);
			for (size_t i = 3; desc.Format == D3DFMT_X8R8G8B8 && i < pixels.size(); i += 4)
				pixels[i] = 255;
			CopyLevel(m_image, level, surface.m_desc.Width, surface.m_desc.Height, pixels.data(), pixels.size());
		}
		if (isEmpty)
			std::vector<char>().swap(surface.m_memory);
	}
	ChangeUse(s_copies, m_image.m_image, COPIED_TO, READ_BY_PASSES);
}

void CopyTextures()
{
	if (!s_white.m_image && s_white.Create(1, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT))
	{
		const uint32_t white = ~0u;
		ChangeUse(s_copies, s_white.m_image, NOTHING, COPIED_TO);
		CopyLevel(s_white, 0, 1, 1, &white, sizeof(white));
		ChangeUse(s_copies, s_white.m_image, COPIED_TO, READ_BY_PASSES);
		WriteSlot(0, s_white.m_view);
		WriteSlot(1, s_white.m_view);
	}
	for (PathTexture *texture : s_textures)
	{
		if (texture->m_numLocks || !texture->m_levels.IsChanged())
			continue;
		texture->Copy();
		if (s_rooms[s_frame].size() * ROOM_SIZE >= MOST_ROOM)
			SendCopies();
	}
}

VkDescriptorSetLayout GetTextureLayout() { return s_layout; }
VkDescriptorSet GetTextureSet() { return s_set; }
std::vector<uint32_t> GetTextureSlots()
{
	std::vector<uint32_t> slots;
	for (const PathTexture *texture : s_textures)
	{
		if (texture->m_slot)
			slots.push_back(texture->m_slot);
	}
	return slots;
}

void ShowMemory()
{
	VkDeviceSize taken = 0, holes = 0;
	for (const MemoryBlock *block : s_blocks)
	{
		taken += block->m_size;
		for (const auto &hole : block->m_holes)
			holes += hole.second;
	}
	fprintf(stderr, "memory: %u textures, %.1f MB used of %.1f in %u blocks\n", (unsigned)GetTextureSlots().size(), (taken - holes) / 1048576.0, taken / 1048576.0, (unsigned)s_blocks.size());
}

void PassTimer::Open()
{
	uint32_t count = 0;
	vk.GetPhysicalDeviceQueueFamilyProperties(g_card.m_physical, &count, NULL);
	std::vector<VkQueueFamilyProperties> families(count);
	vk.GetPhysicalDeviceQueueFamilyProperties(g_card.m_physical, &count, families.data());
	m_isWritten = getenv("FLATOUT_STATS") != NULL;
	if (!families[g_card.m_family].timestampValidBits)
		return;
	for (VkQueryPool &pool : m_pools)
	{
		VkQueryPoolCreateInfo info = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
		info.queryType = VK_QUERY_TYPE_TIMESTAMP;
		info.queryCount = MAX_MARKS;
		CheckVulkan(vk.CreateQueryPool(g_card.m_device, &info, NULL, &pool), "vkCreateQueryPool");
	}
}
void PassTimer::Close()
{
	for (VkQueryPool &pool : m_pools)
	{
		vk.DestroyQueryPool(g_card.m_device, pool, NULL);
		pool = VK_NULL_HANDLE;
	}
}
void PassTimer::Begin(const char *name)
{
	std::vector<const char *> &names = m_names[m_frame];
	if (!m_pools[m_frame] || names.size() == MAX_MARKS)
		return;
	vk.CmdWriteTimestamp2(m_commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_pools[m_frame], (uint32_t)names.size());
	names.push_back(name);
}
void PassTimer::BeginFrame(int frame, VkCommandBuffer commands)
{
	m_frame = frame;
	m_commands = commands;
	m_last = 0.0f;
	if (!m_pools[frame])
		return;
	std::vector<const char *> &names = m_names[frame];
	std::vector<uint64_t> marks(names.size());
	if (names.size() > 1 && vk.GetQueryPoolResults(g_card.m_device, m_pools[frame], 0, (uint32_t)names.size(), marks.size() * 8, marks.data(), 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
	{
		float sum = 0.0f;
		for (size_t i = 0; i + 1 < names.size(); i++)
		{
			if (!names[i])
				continue;
			auto pass = std::find_if(m_times.begin(), m_times.end(), [&](const auto &other) { return !strcmp(other.first, names[i]); });
			if (pass == m_times.end())
				pass = m_times.insert(pass, { names[i], {} });
			const float time = (marks[i + 1] - marks[i]) * g_card.m_properties.limits.timestampPeriod * 1e-6f;
			if (m_isWritten)
				pass->second.push_back(time);
			sum += time;
		}
		m_last = sum;
		if (m_isWritten)
			m_sums.push_back(sum);
	}
	names.clear();
	vk.CmdResetQueryPool(commands, m_pools[frame], 0, MAX_MARKS);
	if (m_sums.size() < 100)
		return;
	fprintf(stderr, "card, ms:");
	m_times.push_back({ "all", m_sums });
	for (auto &[name, times] : m_times)
	{
		std::nth_element(times.begin(), times.begin() + times.size() / 2, times.end());
		fprintf(stderr, " %s %.3f", name, times[times.size() / 2]);
	}
	fprintf(stderr, "\n");
	m_times.clear();
	m_sums.clear();
	ShowMemory();
}
