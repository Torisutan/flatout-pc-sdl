#include "PathPanels.h"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include "PanelShaders.h"

namespace
{
struct PanelValues
{
	VkDeviceAddress m_corners;
	uint32_t m_slots[2], m_numTextures, m_sampler;
	float m_leastAlpha;
};
const VkShaderStageFlags BOTH = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

VkBlendFactor GetFactor(DWORD blend)
{
	static const VkBlendFactor factors[] = { VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, VK_BLEND_FACTOR_SRC_ALPHA,
		VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR };
	return factors[blend < std::size(factors) ? blend : 0];
}
}

PathVertexShader::PathVertexShader(const ShaderCode &code)
{
	for (const ShaderInstruction &instruction : code.m_instructions)
	{
		if (instruction.m_file == FILE_COLOR && !instruction.m_index && instruction.m_op == OP_MOV && instruction.m_sources[0].m_file == FILE_CONSTANT)
			m_color = instruction.m_sources[0].m_index;
	}
}
PathPixelShader::PathPixelShader(const ShaderCode &code)
{
	for (const ShaderInstruction &instruction : code.m_instructions)
		m_numTextures += instruction.m_op == OP_TEX;
}

PanelStates::PanelStates()
{
	m_states[D3DRS_ZENABLE] = 1;
	m_states[D3DRS_COLORWRITEENABLE] = 15;
	m_states[D3DRS_ZWRITEENABLE] = 1;
	m_states[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
	m_states[D3DRS_CULLMODE] = D3DCULL_CCW;
	m_states[D3DRS_SRCBLEND] = D3DBLEND_ONE;
	m_states[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
	m_states[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
	for (DWORD (&sampler)[NUM_SAMPLER_STATES] : m_samplers)
	{
		sampler[D3DSAMP_ADDRESSU] = sampler[D3DSAMP_ADDRESSV] = sampler[D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
		sampler[D3DSAMP_MAGFILTER] = sampler[D3DSAMP_MINFILTER] = D3DTEXF_POINT;
		sampler[D3DSAMP_MAXANISOTROPY] = 1;
	}
}
bool PanelStates::IsFlat() const
{
	const float (&last)[4] = m_constants[3];
	return last[0] == 0.0f && last[1] == 0.0f && last[2] == 0.0f && last[3] == 1.0f;
}

bool Panels::Batch::Fits(const Batch &other) const
{
	return !memcmp(&m_viewport, &other.m_viewport, sizeof(m_viewport)) && m_textures[0] == other.m_textures[0] && m_textures[1] == other.m_textures[1] && m_source == other.m_source
		&& m_destination == other.m_destination && m_cull == other.m_cull && m_numTextures == other.m_numTextures && m_sampler == other.m_sampler && m_leastAlpha == other.m_leastAlpha;
}

void Panels::Add(const PanelStates &states, D3DPRIMITIVETYPE type, INT base, const unsigned short *indices, UINT count)
{
	if (!states.m_vertices || !states.m_declaration || !states.m_vertexShader || !states.m_pixelShader || type < D3DPT_TRIANGLELIST || !states.m_viewport.Width || !states.m_viewport.Height)
		return;
	int positionAt = -1, colorAt = -1, placeAt = -1;
	for (const D3DVERTEXELEMENT9 &element : static_cast<VertexDeclaration *>(states.m_declaration)->m_elements)
	{
		if (element.Usage == D3DDECLUSAGE_POSITION)
			positionAt = element.Offset;
		else if (element.Usage == D3DDECLUSAGE_COLOR && !element.UsageIndex)
			colorAt = element.Offset;
		else if (element.Usage == D3DDECLUSAGE_TEXCOORD && !element.UsageIndex)
			placeAt = element.Offset;
	}
	if (positionAt < 0)
		return;
	Batch batch = {};
	batch.m_viewport = states.m_viewport;
	batch.m_numTextures = min(static_cast<PathPixelShader *>(states.m_pixelShader)->m_numTextures, 2);
	for (uint32_t i = 0; i < batch.m_numTextures; i++)
	{
		if (states.m_textures[i] && states.m_textures[i]->GetType() == D3DRTYPE_TEXTURE)
			batch.m_textures[i] = static_cast<PathTexture *>(states.m_textures[i]);
	}
	if (states.m_states[D3DRS_ALPHABLENDENABLE])
	{
		batch.m_source = states.m_states[D3DRS_SRCBLEND];
		batch.m_destination = states.m_states[D3DRS_DESTBLEND];
	}
	batch.m_cull = states.m_states[D3DRS_CULLMODE];
	const DWORD function = states.m_states[D3DRS_ALPHAFUNC];
	if (states.m_states[D3DRS_ALPHATESTENABLE] && (function == D3DCMP_GREATER || function == D3DCMP_GREATEREQUAL))
		batch.m_leastAlpha = (states.m_states[D3DRS_ALPHAREF] & 255) + (function == D3DCMP_GREATER);
	const DWORD (&sampler)[PanelStates::NUM_SAMPLER_STATES] = states.m_samplers[0];
	batch.m_sampler = (sampler[D3DSAMP_ADDRESSU] == D3DTADDRESS_CLAMP ? 1 : 0) | (sampler[D3DSAMP_ADDRESSV] == D3DTADDRESS_CLAMP ? 2 : 0) | (sampler[D3DSAMP_MINFILTER] == D3DTEXF_ANISOTROPIC ? 4 : 0);

	const std::vector<char> &memory = static_cast<MemoryBuffer<IDirect3DVertexBuffer9> *>(states.m_vertices)->m_memory;
	const int color = static_cast<PathVertexShader *>(states.m_vertexShader)->m_color;
	const uint32_t first = (uint32_t)m_corners.size();
	const bool isList = type == D3DPT_TRIANGLELIST;
	for (UINT i = 0; i < count * 3; i++)
	{
		// Every second triangle of a strip turns the other way
		const UINT triangle = i / 3, corner = i % 3;
		const UINT number = isList ? i : type == D3DPT_TRIANGLESTRIP ? triangle + (triangle & 1 && corner ? 3 - corner : corner) : corner ? triangle + corner : 0;
		const size_t start = (size_t)states.m_offset + (size_t)(base + (INT)(indices ? indices[number] : number)) * states.m_stride;
		if (start + states.m_stride > memory.size())
		{
			m_corners.resize(first);
			return;
		}
		const char *vertex = memory.data() + start;
		float position[3];
		memcpy(position, vertex + positionAt, sizeof(position));
		Corner result = {};
		for (int k = 0; k < 2; k++)
		{
			const float (&row)[4] = states.m_constants[k];
			result.m_position[k] = row[0] * position[0] + row[1] * position[1] + row[2] * position[2] + row[3];
		}
		// The middle of a pixel is at a whole number in Direct3D 9. And y goes up there
		result.m_position[0] += 1.0f / states.m_viewport.Width;
		result.m_position[1] = 1.0f / states.m_viewport.Height - result.m_position[1];
		if (placeAt >= 0)
			memcpy(result.m_place, vertex + placeAt, sizeof(result.m_place));
		if (color >= 0 && color < PanelStates::NUM_CONSTANTS)
		{
			for (int k = 0; k < 4; k++)
				result.m_color[k] = max(0.0f, min(1.0f, states.m_constants[color][k]));
		}
		else if (colorAt >= 0)
		{
			D3DCOLOR value;
			memcpy(&value, vertex + colorAt, sizeof(value));
			for (int k = 0; k < 4; k++)
				result.m_color[k] = (value >> (k < 3 ? 16 - k * 8 : 24) & 255) / 255.0f;
		}
		else
			result.m_color[3] = 1.0f;
		m_corners.push_back(result);
	}
	if (!m_batches.empty() && m_batches.back().Fits(batch))
	{
		m_batches.back().m_count += count * 3;
		return;
	}
	batch.m_first = first;
	batch.m_count = count * 3;
	for (PathTexture *texture : batch.m_textures)
	{
		if (texture)
			texture->AddRef();		// the game may free it before the picture is drawn
	}
	m_batches.push_back(batch);
}

void Panels::Clear()
{
	for (const Batch &batch : m_batches)
	{
		for (PathTexture *texture : batch.m_textures)
		{
			if (texture)
				texture->Release();
		}
	}
	m_batches.clear();
	m_corners.clear();
}

bool Panels::Open()
{
	const VkPushConstantRange values = { BOTH, 0, sizeof(PanelValues) };
	const VkDescriptorSetLayout textures = GetTextureLayout();
	VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	layout.setLayoutCount = 1;
	layout.pSetLayouts = &textures;
	layout.pushConstantRangeCount = 1;
	layout.pPushConstantRanges = &values;
	if (!CheckVulkan(vk.CreatePipelineLayout(g_card.m_device, &layout, NULL, &m_layout), "vkCreatePipelineLayout"))
		return false;
	for (int i = 0; i < 2; i++)
	{
		VkShaderModuleCreateInfo code = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		code.codeSize = i ? sizeof(s_panelPixelCode) : sizeof(s_panelVertexCode);
		code.pCode = i ? s_panelPixelCode : s_panelVertexCode;
		if (!CheckVulkan(vk.CreateShaderModule(g_card.m_device, &code, NULL, &m_shaders[i]), "vkCreateShaderModule"))
			return false;
	}
	return true;
}
void Panels::Close()
{
	Clear();
	for (const auto &entry : m_pipelines)
		vk.DestroyPipeline(g_card.m_device, entry.second, NULL);
	m_pipelines.clear();
	for (VkShaderModule &shader : m_shaders)
	{
		vk.DestroyShaderModule(g_card.m_device, shader, NULL);
		shader = VK_NULL_HANDLE;
	}
	vk.DestroyPipelineLayout(g_card.m_device, m_layout, NULL);
	m_layout = VK_NULL_HANDLE;
}

VkPipeline Panels::GetPipeline(DWORD source, DWORD destination)
{
	const auto found = m_pipelines.find({ source, destination });
	if (found != m_pipelines.end())
		return found->second;
	VkPipelineShaderStageCreateInfo stages[2] = {};
	for (int i = 0; i < 2; i++)
	{
		stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
		stages[i].module = m_shaders[i];
		stages[i].pName = "main";
	}
	const VkPipelineVertexInputStateCreateInfo input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };		// the shader reads the corners itself
	VkPipelineInputAssemblyStateCreateInfo assembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
	assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
	viewport.viewportCount = viewport.scissorCount = 1;
	VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
	raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
	raster.lineWidth = 1.0f;
	VkPipelineMultisampleStateCreateInfo samples = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
	samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
	VkPipelineColorBlendAttachmentState mixing = {};
	mixing.blendEnable = source != 0;
	mixing.srcColorBlendFactor = mixing.srcAlphaBlendFactor = GetFactor(source);
	mixing.dstColorBlendFactor = mixing.dstAlphaBlendFactor = GetFactor(destination);
	mixing.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
	VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
	blend.attachmentCount = 1;
	blend.pAttachments = &mixing;
	const VkDynamicState states[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE };
	VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
	dynamic.dynamicStateCount = 3;
	dynamic.pDynamicStates = states;
	const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
	VkPipelineRenderingCreateInfo target = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
	target.colorAttachmentCount = 1;
	target.pColorAttachmentFormats = &format;
	VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
	info.pNext = &target;
	info.stageCount = 2;
	info.pStages = stages;
	info.pVertexInputState = &input;
	info.pInputAssemblyState = &assembly;
	info.pViewportState = &viewport;
	info.pRasterizationState = &raster;
	info.pMultisampleState = &samples;
	info.pColorBlendState = &blend;
	info.pDynamicState = &dynamic;
	info.layout = m_layout;
	VkPipeline pipeline = VK_NULL_HANDLE;
	CheckVulkan(vk.CreateGraphicsPipelines(g_card.m_device, VK_NULL_HANDLE, 1, &info, NULL, &pipeline), "vkCreateGraphicsPipelines");
	return m_pipelines[{ source, destination }] = pipeline;
}

void Panels::Draw(VkCommandBuffer commands, const Image &picture)
{
	if (m_batches.empty())
		return;
	const Room room = TakeRoom(m_corners.size() * sizeof(Corner));
	if (!room.m_data)
		return;
	memcpy(room.m_data, m_corners.data(), m_corners.size() * sizeof(Corner));
	VkRenderingAttachmentInfo target = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
	target.imageView = picture.m_view;
	target.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	target.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	target.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	VkRenderingInfo info = { VK_STRUCTURE_TYPE_RENDERING_INFO };
	info.renderArea.extent = { picture.m_width, picture.m_height };
	info.layerCount = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments = &target;
	const VkDescriptorSet textures = GetTextureSet();
	vk.CmdBeginRendering(commands, &info);
	vk.CmdSetScissor(commands, 0, 1, &info.renderArea);
	vk.CmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1, &textures, 0, NULL);
	for (const Batch &batch : m_batches)
	{
		const VkPipeline pipeline = GetPipeline(batch.m_source, batch.m_destination);
		if (!pipeline)
			continue;
		const VkViewport viewport = { (float)batch.m_viewport.X, (float)batch.m_viewport.Y, (float)batch.m_viewport.Width, (float)batch.m_viewport.Height, 0.0f, 1.0f };
		PanelValues values = { room.m_address, {}, batch.m_numTextures, batch.m_sampler, (float)batch.m_leastAlpha };
		for (int i = 0; i < 2; i++)
			values.m_slots[i] = batch.m_textures[i] ? batch.m_textures[i]->m_slot : 0;
		vk.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		vk.CmdSetViewport(commands, 0, 1, &viewport);
		vk.CmdSetCullMode(commands, batch.m_cull == D3DCULL_CCW ? VK_CULL_MODE_BACK_BIT : batch.m_cull == D3DCULL_CW ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE);
		vk.CmdPushConstants(commands, m_layout, BOTH, 0, offsetof(PanelValues, m_leastAlpha) + sizeof(float), &values);
		vk.CmdDraw(commands, batch.m_count, 1, batch.m_first, 0);
	}
	vk.CmdEndRendering(commands);
}
