// Menus, gauges and all else that the game draws in pixels of the screen, over the picture of the path tracer. The only draw calls of the game that it follows.
#ifndef PORT_PATHPANELS_H
#define PORT_PATHPANELS_H

#include "PathMemory.h"
#include "ShaderCode.h"

struct PathVertexShader : Counted<IDirect3DVertexShader9>
{
	explicit PathVertexShader(const ShaderCode &code);
	int m_color = -1;		// the constant that is the colour of all corners, -1: each has its own
};
struct PathPixelShader : Counted<IDirect3DPixelShader9>
{
	explicit PathPixelShader(const ShaderCode &code);
	int m_numTextures = 0;
};

// What the game has set for its next draw
struct PanelStates
{
	static constexpr int NUM_STATES = 256, NUM_SAMPLERS = 4, NUM_SAMPLER_STATES = 16, NUM_CONSTANTS = 128;
	PanelStates();
	bool IsFlat() const;		// the projection has no perspective: a panel, all else belongs to the world

	DWORD m_states[NUM_STATES] = {}, m_samplers[NUM_SAMPLERS][NUM_SAMPLER_STATES] = {};
	float m_constants[NUM_CONSTANTS][4] = {};
	IDirect3DBaseTexture9 *m_textures[NUM_SAMPLERS] = {};		// all of these are held by the device
	IDirect3DVertexDeclaration9 *m_declaration = NULL;
	IDirect3DVertexBuffer9 *m_vertices = NULL;
	IDirect3DIndexBuffer9 *m_indices = NULL;
	UINT m_offset = 0, m_stride = 0;
	IDirect3DVertexShader9 *m_vertexShader = NULL;
	IDirect3DPixelShader9 *m_pixelShader = NULL;
	D3DVIEWPORT9 m_viewport = {};
};

struct Panels
{
	bool Open();
	void Close();
	// Copies the corners, as the game writes over them for its next draw. No indices: one after the other from base on
	void Add(const PanelStates &states, D3DPRIMITIVETYPE type, INT base, const unsigned short *indices, UINT count);
	void Clear();
	void Draw(VkCommandBuffer commands, const Image &picture);		// which is a target for colours now

	struct Corner { float m_position[2], m_place[2], m_color[4]; };
	struct Batch
	{
		D3DVIEWPORT9 m_viewport;
		PathTexture *m_textures[2];
		DWORD m_source, m_destination, m_cull;		// of Direct3D, 0 as source: no mixing
		uint32_t m_numTextures, m_sampler;
		int m_leastAlpha;
		uint32_t m_first, m_count;
		bool Fits(const Batch &other) const;
	};
	VkPipeline GetPipeline(DWORD source, DWORD destination);

	std::vector<Corner> m_corners;
	std::vector<Batch> m_batches;
	VkPipelineLayout m_layout = VK_NULL_HANDLE;
	VkShaderModule m_shaders[2] = {};
	std::map<std::pair<DWORD, DWORD>, VkPipeline> m_pipelines;
};

#endif
