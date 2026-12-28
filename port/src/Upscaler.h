#ifndef PORT_UPSCALER_H
#define PORT_UPSCALER_H

#include "PathMemory.h"
#include "pathscene.h"

// FSR 3.1 by AMD (third_party/fsr3): makes a sharp picture of the whole size from small ones, each of which has its rays in other places of the pixels. AMD's own program around the shaders
// needs a layer for Vulkan that is larger than all of this, so the shaders are run from here, as ffx_fsr3upscaler.cpp of its SDK does it
struct Upscaler
{
	// What path.glsl has. The last two are written and read in turns
	struct Inputs
	{
		VkImageView m_light, m_far[2], m_motion, m_glow, m_collected;
	};
	struct View
	{
		const PathView *m_view;
		const uint32_t *m_area, *m_drawn;		// left, top, width and height, in the whole picture and in the small one
		float m_jitter[2];						// where in the pixels the rays go through, from the middle
	};

	bool Open();
	void Close();		// the card has to be idle
	void Forget();		// the pictures, as their size changes. The card has to be idle
	// Makes the pictures for this number of views when they are not there yet. largest: of the small picture, as a part of the whole one
	bool Fit(const View *views, uint32_t numViews, float largest, const Inputs &inputs);
	// side: which of m_far is that of this picture. seconds: since the last one. isNew: nothing of the last one can be used
	void Draw(VkCommandBuffer commands, const View *views, int side, float exposure, float seconds, bool isNew);
	static uint32_t GetNumJitters(float drawn) { return (uint32_t)(8.0f / (drawn * drawn)); }		// so many pictures until a place in the pixels comes again

private:
	enum Pass { BEGIN, INPUTS, BRIGHTNESS, CHANGES, CHANGE, REACTIVITY, FLICKER, MIX, END, NUM_PASSES };
	enum { MAX_BINDINGS = 13, MAX_VIEWS = 4, NUM_LEVELS = 6 };
	// NOW and BEFORE are pairs that change places with each picture
	enum Picture
	{
		COLOR, DEPTH, MOTION, REACTIVE, NO_MASK, MIXED_NOW, MIXED_BEFORE, BRIGHT_NOW, BRIGHT_BEFORE, HISTORY_NOW, HISTORY_BEFORE, NUMBER_NOW, NUMBER_BEFORE, FARTHEST, CHANGED, LOCKS, LEVELS, FARTHEST_SMALL,
		COUNTER, REACTIVITIES, EXPOSURE, FRAME, WIDE_DEPTH, WIDE_MOTION, NEAREST_BEFORE, MADE, WAVES, NUM_PICTURES,
		LEVEL_0, LEVEL_1, LEVEL_2, LEVEL_3, LEVEL_4, LEVEL_5, LIGHT, DISTANCE, MOTION_OF_ALL, GLOW, COLLECTED
	};
	enum Kind : unsigned char { NONE, READ, WRITE, SETTINGS, SIZES };
	struct Binding { Kind m_kind; Picture m_picture; };
	static const Binding s_bindings[NUM_PASSES][MAX_BINDINGS];
	struct Memory
	{
		Image m_pictures[NUM_PICTURES];
		VkImageView m_levels[NUM_LEVELS] = {};
		VkDescriptorSet m_sets[2][NUM_PASSES] = {};
		Buffer m_settings;				// one after the other: Settings and sizes, for each side
		uint32_t m_size[2] = {}, m_largest[2] = {}, m_sizeBefore[2] = {};
		float m_jitterBefore[2] = {}, m_numJitters = 0.0f, m_number = 0.0f;
		void *m_fsr4 = NULL;
		bool m_isNew = true;
	};
	bool Make(Memory &memory, const Inputs &inputs);
	void Run(VkCommandBuffer commands, const Memory &memory, int side, Pass pass, uint32_t width, uint32_t height);

	VkSampler m_samplers[2] = {};
	VkDescriptorSetLayout m_setLayouts[NUM_PASSES] = {};
	VkPipelineLayout m_layouts[NUM_PASSES] = {};
	VkPipeline m_passes[NUM_PASSES] = {};
	VkDescriptorPool m_pool = VK_NULL_HANDLE;
	Memory m_memory[MAX_VIEWS];
	uint32_t m_numViews = 0;
	bool m_isOpen = false, m_hasFailed = false;
};

#endif
