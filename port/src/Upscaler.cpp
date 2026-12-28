#include <algorithm>
#include <cmath>
#include <cstring>
#include "Fsr4.h"
#include "Upscaler.h"
#include "FsrShaders.h"

namespace
{
const float SHORTEST = 0.1f;		// as in upscale.glsl
const uint32_t FIRST_SAMPLER = 1000;
const VkDeviceSize PLACE = 256;		// for each part of the settings, no card wants them further apart

// In ffx_fsr3upscaler_callbacks_glsl.h it is cbFSR3UPSCALER_t
struct Settings
{
	int32_t m_size[2], m_sizeBefore[2], m_wholeSize[2], m_wholeSizeBefore[2], m_largest[2], m_largestWhole[2];
	float m_toDistance[4];		// from what is in the picture of the depths
	float m_jitter[2], m_jitterBefore[2], m_motionScale[2], m_smaller[2], m_jitterInMotion[2];
	float m_width;				// of the view, half of it at a distance of 1
	float m_numJitters, m_seconds, m_exposureChange, m_metres, m_number, m_speedFactor, m_reactiveFactor, m_changeFactor, m_added, m_least;
};
// And this cbSPD_t
struct Sizes
{
	uint32_t m_numLevels, m_numGroups, m_first[2], m_size[2];
};
// Constants of upscale.glsl
struct Constants
{
	int32_t m_first[2], m_size[2];
	float m_exposure;
};
static_assert(sizeof(Settings) <= PLACE && sizeof(Sizes) <= PLACE, "PLACE");

const Use LOST = { VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, 0 };
const Use CLEARED = { VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };

void Wait(VkCommandBuffer commands)
{
	VkMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT;
	barrier.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
	VkDependencyInfo info = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	info.memoryBarrierCount = 1;
	info.pMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(commands, &info);
}
void Clear(VkCommandBuffer commands, const Image &image, float red = 0.0f, float green = 0.0f)
{
	const VkClearColorValue color = { { red, green, 0.0f, 0.0f } };
	const VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1 };
	vk.CmdClearColorImage(commands, image.m_image, VK_IMAGE_LAYOUT_GENERAL, &color, 1, &all);
}
uint32_t GetGroups(uint32_t size, uint32_t group = 8) { return (size + group - 1) / group; }
}

// In the order of the numbers in third_party/fsr3/passes and upscale.glsl
const Upscaler::Binding Upscaler::s_bindings[NUM_PASSES][MAX_BINDINGS] =
{
	{ { WRITE, LIGHT }, { WRITE, DISTANCE }, { WRITE, MOTION_OF_ALL }, { WRITE, GLOW }, { WRITE, COLOR }, { WRITE, DEPTH }, { WRITE, MOTION }, { WRITE, REACTIVE } },
	{ { READ, MOTION }, { READ, DEPTH }, { READ, COLOR }, { WRITE, WIDE_MOTION }, { WRITE, WIDE_DEPTH }, { WRITE, NEAREST_BEFORE }, { WRITE, FARTHEST }, { WRITE, BRIGHT_NOW }, { SETTINGS } },
	{ { READ, BRIGHT_NOW }, { READ, FARTHEST }, { WRITE, COUNTER }, { WRITE, FRAME }, { WRITE, LEVEL_0 }, { WRITE, LEVEL_1 }, { WRITE, LEVEL_2 }, { WRITE, LEVEL_3 }, { WRITE, LEVEL_4 }, { WRITE, LEVEL_5 },
		{ WRITE, FARTHEST_SMALL }, { SETTINGS }, { SIZES } },
	{ { READ, BRIGHT_NOW }, { READ, BRIGHT_BEFORE }, { READ, WIDE_MOTION }, { READ, EXPOSURE }, { WRITE, COUNTER }, { WRITE, LEVEL_0 }, { WRITE, LEVEL_1 }, { WRITE, LEVEL_2 }, { WRITE, LEVEL_3 }, { WRITE, LEVEL_4 },
		{ WRITE, LEVEL_5 }, { SETTINGS }, { SIZES } },
	{ { READ, LEVELS }, { WRITE, CHANGED }, { SETTINGS } },
	{ { READ, NEAREST_BEFORE }, { READ, WIDE_MOTION }, { READ, WIDE_DEPTH }, { READ, REACTIVE }, { READ, NO_MASK }, { READ, NUMBER_BEFORE }, { READ, CHANGED }, { READ, BRIGHT_NOW }, { READ, EXPOSURE },
		{ WRITE, REACTIVITIES }, { WRITE, LOCKS }, { WRITE, NUMBER_NOW }, { SETTINGS } },
	{ { READ, EXPOSURE }, { READ, REACTIVITIES }, { READ, WIDE_MOTION }, { READ, FRAME }, { READ, HISTORY_BEFORE }, { READ, FARTHEST_SMALL }, { READ, BRIGHT_NOW }, { WRITE, HISTORY_NOW }, { WRITE, FARTHEST }, { SETTINGS } },
	{ { READ, EXPOSURE }, { READ, REACTIVITIES }, { READ, WIDE_MOTION }, { READ, MIXED_BEFORE }, { READ, WAVES }, { READ, FARTHEST_SMALL }, { READ, BRIGHT_NOW }, { READ, FARTHEST }, { READ, COLOR },
		{ WRITE, MIXED_NOW }, { WRITE, MADE }, { WRITE, LOCKS }, { SETTINGS } },
	{ { WRITE, MADE }, { WRITE, COLLECTED } },
};

bool Upscaler::Open()
{
	static const struct { const unsigned int *m_words; size_t m_size; } codes[NUM_PASSES] = { { s_fsrBeginCode, sizeof(s_fsrBeginCode) }, { s_fsrInputsCode, sizeof(s_fsrInputsCode) }, { s_fsrBrightnessCode, sizeof(s_fsrBrightnessCode) },
		{ s_fsrChangesCode, sizeof(s_fsrChangesCode) }, { s_fsrChangeCode, sizeof(s_fsrChangeCode) }, { s_fsrReactivityCode, sizeof(s_fsrReactivityCode) }, { s_fsrFlickerCode, sizeof(s_fsrFlickerCode) }, { s_fsrMixCode, sizeof(s_fsrMixCode) },
		{ s_fsrEndCode, sizeof(s_fsrEndCode) } };
	m_isOpen = true;
	for (int i = 0; i < 2; i++)
	{
		VkSamplerCreateInfo sampler = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
		sampler.magFilter = sampler.minFilter = i ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
		sampler.mipmapMode = i ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
		sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		sampler.maxLod = VK_LOD_CLAMP_NONE;
		m_isOpen &= CheckVulkan(vk.CreateSampler(g_card.m_device, &sampler, NULL, &m_samplers[i]), "vkCreateSampler");
	}
	for (int i = 0; i < NUM_PASSES && m_isOpen; i++)
	{
		VkDescriptorSetLayoutBinding bindings[MAX_BINDINGS + 2];
		uint32_t count = 0;
		for (; count < MAX_BINDINGS && s_bindings[i][count].m_kind != NONE; count++)
		{
			const Kind kind = s_bindings[i][count].m_kind;
			bindings[count] = { count, kind == READ ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : kind == WRITE ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL };
		}
		for (uint32_t j = 0; j < 2; j++)
			bindings[count++] = { FIRST_SAMPLER + j, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, &m_samplers[j] };
		VkDescriptorSetLayoutCreateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
		set.bindingCount = count;
		set.pBindings = bindings;
		m_isOpen &= CheckVulkan(vk.CreateDescriptorSetLayout(g_card.m_device, &set, NULL, &m_setLayouts[i]), "vkCreateDescriptorSetLayout");
		const VkPushConstantRange constants = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Constants) };
		VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
		layout.setLayoutCount = 1;
		layout.pSetLayouts = &m_setLayouts[i];
		layout.pushConstantRangeCount = 1;
		layout.pPushConstantRanges = &constants;
		VkShaderModule module = VK_NULL_HANDLE;
		VkShaderModuleCreateInfo code = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		code.codeSize = codes[i].m_size;
		code.pCode = codes[i].m_words;
		m_isOpen = m_isOpen && CheckVulkan(vk.CreatePipelineLayout(g_card.m_device, &layout, NULL, &m_layouts[i]), "vkCreatePipelineLayout")
			&& CheckVulkan(vk.CreateShaderModule(g_card.m_device, &code, NULL, &module), "vkCreateShaderModule");
		if (!m_isOpen)
			break;
		VkComputePipelineCreateInfo pass = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
		pass.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
		pass.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		pass.stage.module = module;
		pass.stage.pName = "main";
		pass.layout = m_layouts[i];
		m_isOpen = CheckVulkan(vk.CreateComputePipelines(g_card.m_device, VK_NULL_HANDLE, 1, &pass, NULL, &m_passes[i]), "vkCreateComputePipelines");
		vk.DestroyShaderModule(g_card.m_device, module, NULL);
	}
	return m_isOpen;
}

void Upscaler::Close()
{
	Forget();
	for (int i = 0; i < NUM_PASSES; i++)
	{
		vk.DestroyPipeline(g_card.m_device, m_passes[i], NULL);
		vk.DestroyPipelineLayout(g_card.m_device, m_layouts[i], NULL);
		vk.DestroyDescriptorSetLayout(g_card.m_device, m_setLayouts[i], NULL);
	}
	for (VkSampler sampler : m_samplers)
		vk.DestroySampler(g_card.m_device, sampler, NULL);
	CloseFsr4();
	*this = Upscaler();
}

void Upscaler::Forget()
{
	for (Memory &memory : m_memory)
	{
		for (Image &picture : memory.m_pictures)
			picture.Destroy();
		for (VkImageView level : memory.m_levels)
			vk.DestroyImageView(g_card.m_device, level, NULL);
		memory.m_settings.Destroy();
		DestroyFsr4(memory.m_fsr4);
		memory = Memory();
	}
	vk.DestroyDescriptorPool(g_card.m_device, m_pool, NULL);
	m_pool = VK_NULL_HANDLE;
	m_numViews = 0;
	m_hasFailed = false;
}

bool Upscaler::Fit(const View *views, uint32_t numViews, float largest, const Inputs &inputs)
{
	if (!m_isOpen || !numViews || numViews > MAX_VIEWS)
		return false;
	bool fits = numViews == m_numViews;
	for (uint32_t i = 0; i < numViews; i++)
	{
		for (int j = 0; j < 2; j++)
			fits = fits && views[i].m_area[j + 2] == m_memory[i].m_size[j] && views[i].m_drawn[j + 2] <= m_memory[i].m_largest[j];
		if (std::min(views[i].m_drawn[2], views[i].m_drawn[3]) < 64)		// nothing that anybody plays in
			return false;
	}
	if (fits)
		return !m_hasFailed;
	vk.DeviceWaitIdle(g_card.m_device);
	Forget();
	m_numViews = numViews;
	const VkDescriptorPoolSize sizes[] = { { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, numViews * 2 * 64 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, numViews * 2 * 64 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, numViews * 2 * 16 },
		{ VK_DESCRIPTOR_TYPE_SAMPLER, numViews * 2 * 2 * NUM_PASSES } };
	VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
	pool.maxSets = numViews * 2 * NUM_PASSES;
	pool.poolSizeCount = 4;
	pool.pPoolSizes = sizes;
	m_hasFailed = !CheckVulkan(vk.CreateDescriptorPool(g_card.m_device, &pool, NULL, &m_pool), "vkCreateDescriptorPool");
	for (uint32_t i = 0; i < numViews; i++)
	{
		for (int j = 0; j < 2; j++)
		{
			m_memory[i].m_size[j] = views[i].m_area[j + 2];
			m_memory[i].m_largest[j] = std::max(views[i].m_drawn[j + 2], (uint32_t)ceilf(views[i].m_area[j + 2] * largest));
		}
		m_hasFailed = m_hasFailed || !Make(m_memory[i], inputs);
		if (!m_hasFailed && WantsFsr4())
			m_memory[i].m_fsr4 = MakeFsr4(m_memory[i].m_largest, m_memory[i].m_size);
	}
	return !m_hasFailed;
}

bool Upscaler::Make(Memory &memory, const Inputs &inputs)
{
	enum Size { ONE, HALF, SMALL, WHOLE };
	const VkFormat COLORS = VK_FORMAT_R16G16B16A16_SFLOAT, TWO = VK_FORMAT_R16G16_SFLOAT, HALF_FLOAT = VK_FORMAT_R16_SFLOAT, FLOAT = VK_FORMAT_R32_SFLOAT, BYTE = VK_FORMAT_R8_UNORM;
	static const struct { Picture m_picture; Size m_size; VkFormat m_format; } descriptions[] =
	{
		{ COLOR, SMALL, COLORS }, { DEPTH, SMALL, FLOAT }, { MOTION, SMALL, TWO }, { REACTIVE, SMALL, BYTE }, { NO_MASK, SMALL, BYTE }, { MIXED_NOW, WHOLE, COLORS }, { MIXED_BEFORE, WHOLE, COLORS }, { BRIGHT_NOW, SMALL, HALF_FLOAT },
		{ BRIGHT_BEFORE, SMALL, HALF_FLOAT }, { HISTORY_NOW, SMALL, COLORS }, { HISTORY_BEFORE, SMALL, COLORS }, { NUMBER_NOW, SMALL, BYTE }, { NUMBER_BEFORE, SMALL, BYTE }, { FARTHEST, SMALL, HALF_FLOAT }, { CHANGED, HALF, BYTE },
		{ LOCKS, WHOLE, BYTE }, { LEVELS, HALF, TWO }, { FARTHEST_SMALL, HALF, HALF_FLOAT }, { COUNTER, ONE, VK_FORMAT_R32_UINT }, { REACTIVITIES, SMALL, VK_FORMAT_R8G8B8A8_UNORM }, { EXPOSURE, ONE, VK_FORMAT_R32G32_SFLOAT },
		{ FRAME, ONE, VK_FORMAT_R32G32B32A32_SFLOAT }, { WIDE_DEPTH, SMALL, FLOAT }, { WIDE_MOTION, SMALL, TWO }, { NEAREST_BEFORE, SMALL, VK_FORMAT_R32_UINT }, { MADE, WHOLE, COLORS }, { WAVES, ONE, HALF_FLOAT },
	};
	static_assert(sizeof(descriptions) / sizeof(descriptions[0]) == NUM_PICTURES, "a picture is missing");
	for (const auto &description : descriptions)
	{
		uint32_t size[2] = { 1, 1 }, levels = 1;
		for (int i = 0; i < 2 && description.m_size != ONE; i++)
			size[i] = description.m_size == WHOLE ? memory.m_size[i] : description.m_size == HALF ? memory.m_largest[i] / 2 : memory.m_largest[i];
		while (description.m_picture == LEVELS && std::max(size[0], size[1]) >> levels)
			levels++;
		if (!memory.m_pictures[description.m_picture].Create(size[0], size[1], description.m_format, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, levels))
			return false;
	}
	for (uint32_t i = 0; i < NUM_LEVELS; i++)		// 64 pixels are the least, so they are there
	{
		VkImageViewCreateInfo view = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		view.image = memory.m_pictures[LEVELS].m_image;
		view.viewType = VK_IMAGE_VIEW_TYPE_2D;
		view.format = TWO;
		view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, i, 1, 0, 1 };
		if (!CheckVulkan(vk.CreateImageView(g_card.m_device, &view, NULL, &memory.m_levels[i]), "vkCreateImageView"))
			return false;
	}
	if (!memory.m_settings.Create(4 * PLACE, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::UPLOAD))
		return false;
	for (int side = 0; side < 2; side++)
	{
		VkDescriptorSetAllocateInfo sets = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		sets.descriptorPool = m_pool;
		sets.descriptorSetCount = NUM_PASSES;
		sets.pSetLayouts = m_setLayouts;
		if (!CheckVulkan(vk.AllocateDescriptorSets(g_card.m_device, &sets, memory.m_sets[side]), "vkAllocateDescriptorSets"))
			return false;
		for (int pass = 0; pass < NUM_PASSES; pass++)
		{
			for (uint32_t i = 0; i < MAX_BINDINGS && s_bindings[pass][i].m_kind != NONE; i++)
			{
				const Kind kind = s_bindings[pass][i].m_kind;
				int picture = s_bindings[pass][i].m_picture;
				if (side && picture >= MIXED_NOW && picture <= NUMBER_BEFORE)
					picture = MIXED_NOW + ((picture - MIXED_NOW) ^ 1);
				VkDescriptorImageInfo image = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL };
				image.imageView = picture < NUM_PICTURES ? memory.m_pictures[picture].m_view : picture <= LEVEL_5 && picture >= LEVEL_0 ? memory.m_levels[picture - LEVEL_0] : picture == LIGHT ? inputs.m_light
					: picture == DISTANCE ? inputs.m_far[side] : picture == MOTION_OF_ALL ? inputs.m_motion : picture == GLOW ? inputs.m_glow : inputs.m_collected;
				const VkDescriptorBufferInfo buffer = { memory.m_settings.m_buffer, PLACE * (side * 2 + (kind == SIZES)), kind == SIZES ? sizeof(Sizes) : sizeof(Settings) };
				VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
				write.dstSet = memory.m_sets[side][pass];
				write.dstBinding = i;
				write.descriptorCount = 1;
				write.descriptorType = kind == READ ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : kind == WRITE ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
				write.pImageInfo = &image;
				write.pBufferInfo = &buffer;
				vk.UpdateDescriptorSets(g_card.m_device, 1, &write, 0, NULL);
			}
		}
	}
	return true;
}

void Upscaler::Run(VkCommandBuffer commands, const Memory &memory, int side, Pass pass, uint32_t width, uint32_t height)
{
	Wait(commands);
	vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_passes[pass]);
	vk.CmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, m_layouts[pass], 0, 1, &memory.m_sets[side][pass], 0, NULL);
	vk.CmdDispatch(commands, width, height, 1);
}

void Upscaler::Draw(VkCommandBuffer commands, const View *views, int side, float exposure, float seconds, bool isNew)
{
	for (uint32_t i = 0; i < m_numViews; i++)
	{
		const View &view = views[i];
		Memory &memory = m_memory[i];
		const uint32_t *size = view.m_drawn + 2, *whole = view.m_area + 2;
		if (memory.m_isNew)
		{
			for (const Image &picture : memory.m_pictures)
				ChangeUse(commands, picture.m_image, LOST, CLEARED);
		}
		const bool isFirst = memory.m_isNew || isNew;
		Settings settings = {};
		// The size of the view at a distance of 1
		float middle = 0.0f, sides[2] = {};
		for (int j = 0; j < 3; j++)
		{
			const float ahead = view.m_view->m_corner[j] + (view.m_view->m_right[j] + view.m_view->m_down[j]) * 0.5f;
			middle += ahead * ahead;
			sides[0] += view.m_view->m_right[j] * view.m_view->m_right[j];
			sides[1] += view.m_view->m_down[j] * view.m_view->m_down[j];
		}
		settings.m_toDistance[0] = -1.0e-6f;		// the sky is not without end
		settings.m_toDistance[1] = SHORTEST;
		for (int j = 0; j < 2; j++)
		{
			settings.m_toDistance[j + 2] = sqrtf(sides[j] / std::max(middle, 1.0e-9f)) * 0.5f;
			settings.m_size[j] = size[j];
			settings.m_sizeBefore[j] = isFirst ? size[j] : memory.m_sizeBefore[j];
			settings.m_wholeSize[j] = settings.m_wholeSizeBefore[j] = settings.m_largestWhole[j] = whole[j];
			settings.m_largest[j] = memory.m_largest[j];
			settings.m_motionScale[j] = 1.0f / size[j];
			settings.m_smaller[j] = (float)size[j] / whole[j];
			// For path.glsl the number of a pixel is its middle, for FSR its corner. And it counts the other way
			settings.m_jitter[j] = 0.5f - 0.5f * settings.m_smaller[j] - view.m_jitter[j];
			settings.m_jitterBefore[j] = isFirst ? settings.m_jitter[j] : memory.m_jitterBefore[j];
			memory.m_sizeBefore[j] = size[j];
			memory.m_jitterBefore[j] = settings.m_jitter[j];
		}
		settings.m_width = settings.m_toDistance[2];
		const float numJitters = (float)GetNumJitters(settings.m_smaller[0]);
		memory.m_numJitters = isFirst ? numJitters : memory.m_numJitters + std::clamp(numJitters - memory.m_numJitters, -1.0f, 1.0f);
		memory.m_number = isFirst ? 0.0f : memory.m_number + 1.0f;
		memory.m_isNew = false;
		settings.m_numJitters = memory.m_numJitters;
		settings.m_number = memory.m_number;
		settings.m_seconds = std::clamp(seconds, 0.0f, 1.0f);
		settings.m_exposureChange = settings.m_metres = settings.m_speedFactor = settings.m_reactiveFactor = settings.m_changeFactor = 1.0f;
		settings.m_added = 1.0f / 3.0f;
		settings.m_least = -1.0f / 3.0f;
		const uint32_t across = GetGroups(size[0], 64), down = GetGroups(size[1], 64);
		Sizes sizes = { 0, across * down, {}, { size[0], size[1] } };
		while (sizes.m_numLevels < 12 && std::max(size[0], size[1]) >> (sizes.m_numLevels + 1))
			sizes.m_numLevels++;
		char *data = (char *)memory.m_settings.m_data + PLACE * side * 2;		// the card is done with the picture before the last one
		memcpy(data, &settings, sizeof(settings));
		memcpy(data + PLACE, &sizes, sizeof(sizes));

		Wait(commands);
		if (isFirst)
		{
			for (int picture = MIXED_NOW; picture <= NUMBER_BEFORE; picture++)
				Clear(commands, memory.m_pictures[picture]);
			for (Picture picture : { NO_MASK, LOCKS, EXPOSURE, WAVES })
				Clear(commands, memory.m_pictures[picture]);
			Clear(commands, memory.m_pictures[FRAME], -1.0f, 1.0f);
		}
		for (Picture picture : { NEAREST_BEFORE, COUNTER, LEVELS })
			Clear(commands, memory.m_pictures[picture]);
		Constants constants = { { (int)view.m_drawn[0], (int)view.m_drawn[1] }, { (int)size[0], (int)size[1] }, exposure };
		vk.CmdPushConstants(commands, m_layouts[BEGIN], VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants), &constants);
		Run(commands, memory, side, BEGIN, GetGroups(size[0]), GetGroups(size[1]));
		const Image *pictures = memory.m_pictures;
		const Fsr4Picture picture = { &pictures[COLOR], &pictures[DEPTH], &pictures[MOTION], &pictures[REACTIVE], &pictures[MADE], { size[0], size[1] }, { whole[0], whole[1] },
			{ settings.m_jitter[0], settings.m_jitter[1] }, SHORTEST, 2.0f * atanf(settings.m_toDistance[3]), settings.m_seconds, isFirst };
		if (memory.m_fsr4)
			Wait(commands);
		if (!memory.m_fsr4 || !DrawFsr4(commands, memory.m_fsr4, picture))
		{
			Run(commands, memory, side, INPUTS, GetGroups(size[0]), GetGroups(size[1]));
			Run(commands, memory, side, BRIGHTNESS, across, down);
			Run(commands, memory, side, CHANGES, across, down);
			Run(commands, memory, side, CHANGE, GetGroups(size[0] / 2), GetGroups(size[1] / 2));
			Run(commands, memory, side, REACTIVITY, GetGroups(size[0]), GetGroups(size[1]));
			Run(commands, memory, side, FLICKER, GetGroups(size[0]), GetGroups(size[1]));
			Run(commands, memory, side, MIX, GetGroups(whole[0]), GetGroups(whole[1]));
		}
		constants = { { (int)view.m_area[0], (int)view.m_area[1] }, { (int)whole[0], (int)whole[1] }, exposure };
		vk.CmdPushConstants(commands, m_layouts[END], VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants), &constants);
		Run(commands, memory, side, END, GetGroups(whole[0]), GetGroups(whole[1]));
	}
	Wait(commands);
}
