// The renderer with the GPU interface of SDL, which draws with Vulkan.
//
// What draws is collected and handed over at the end of the picture, so that everything that is copied to the card can stand before it in the same list of commands.
// In a list of its own it came too late for the first stage of the Raspberry Pi 4 (V3DV of Mesa 26.2), which then missed the newest vertices. When something is
// overwritten that a draw of the same picture still reads, it gets new memory.
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <stdio.h>
#include <string.h>
#include "DrawnSize.h"
#include "Pictures.h"
#include "Resources.h"
#include "ruts.h"
#include "SpirvShader.h"
#include "Surfaces.h"
#include "air.h"
#include "occlusion.h"
#include "OcclusionShaders.h"
#include "glow.h"
#include "GlowShaders.h"
#include "temporal.h"
#include "AirShaders.h"
#include "TemporalShaders.h"
#include "Window.h"

namespace
{
SDL_GPUDevice *s_gpu;			// as long as the window
SDL_Window *s_gpuWindow;		// NULL without a screen, where only the pictures that are saved can be seen
unsigned int s_lastVersion;		// everything that can be bound has another number whenever it has other memory
bool s_opened;					// there is a device, so that something can be copied and drawn

struct Counts { unsigned int m_pictures, m_draws, m_pipelines, m_passes, m_uploads, m_overwritten; } s_counts;

void ShowError(const char *what)
{
	static int shown;
	if (shown++ < 10)
		fprintf(stderr, "Vulkan: %s: %s\n", what, SDL_GetError());
}

// Copies to the card
struct Uploader
{
	enum { SIZE = 8 << 20, ROOM = 128 << 10 };
	struct Copy { SDL_GPUTransferBuffer *m_from; SDL_GPUBuffer *m_to; Uint32 m_place, m_offset, m_size, m_room; bool m_isNew; };

	SDL_GPUCopyPass *GetPass()
	{
		if (!m_commands)
		{
			m_commands = SDL_AcquireGPUCommandBuffer(s_gpu);
			m_pass = SDL_BeginGPUCopyPass(m_commands);
		}
		return m_pass;
	}
	static SDL_GPUTransferBuffer *Make(Uint32 size, SDL_GPUTransferBufferUsage usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD)
	{
		SDL_GPUTransferBufferCreateInfo info = {};
		info.usage = usage;
		info.size = size;
		return SDL_CreateGPUTransferBuffer(s_gpu, &info);
	}
	// The list of the picture, with everything copied
	SDL_GPUCommandBuffer *Finish()
	{
		for (const Copy &copy : m_copies)
		{
			SDL_GPUTransferBufferLocation from = { copy.m_from, copy.m_place };
			SDL_GPUBufferRegion to = { copy.m_to, copy.m_offset, copy.m_size };
			SDL_UploadToGPUBuffer(GetPass(), &from, &to, copy.m_isNew);
			Release(copy.m_from);
		}
		m_copies.clear();
		if (m_memory)
			SDL_UnmapGPUTransferBuffer(s_gpu, m_buffer);
		m_memory = NULL;
		if (!m_commands)
			m_commands = SDL_AcquireGPUCommandBuffer(s_gpu);
		else if (m_pass)
			SDL_EndGPUCopyPass(m_pass);
		SDL_GPUCommandBuffer *commands = m_commands;
		m_commands = NULL;
		m_pass = NULL;
		m_place = 0;
		m_picture++;
		return commands;
	}
	// Memory that the card can copy from, with these bytes. Release has to follow after the copy. room: how much of it is kept for later
	SDL_GPUTransferBuffer *Put(const void *data, Uint32 size, Uint32 &place, Uint32 room = 0)
	{
		if (max(size, room) > SIZE - m_place)
		{
			SDL_GPUTransferBuffer *own = Make(size);
			place = 0;
			if (void *memory = SDL_MapGPUTransferBuffer(s_gpu, own, false))
				memcpy(memory, data, size);
			else
				ShowError("no memory for a copy");
			SDL_UnmapGPUTransferBuffer(s_gpu, own);
			return own;
		}
		if (!m_buffer)
			m_buffer = Make(SIZE);
		if (!m_memory)
			m_memory = (char *)SDL_MapGPUTransferBuffer(s_gpu, m_buffer, true);
		place = m_place;
		if (m_memory)
			memcpy(m_memory + place, data, size);
		else
			ShowError("no memory for copies");
		m_place = min((m_place + max(size, room) + 255) & ~255u, (Uint32)SIZE);
		return m_buffer;
	}
	// A part of a buffer. The game fills some of them bit by bit, and as every copy is a job of its own on some cards, what follows on the last part joins it.
	// last: the number of the last copy for the same buffer, valid in picture. isNew: nothing of what it had is needed, but the card may still read it for the picture before
	void PutBuffer(SDL_GPUBuffer *buffer, const char *memory, Uint32 from, Uint32 to, Uint32 &last, unsigned int &picture, bool isNew)
	{
		if (picture == m_picture && last < m_copies.size() && m_copies[last].m_to == buffer)
		{
			Copy &copy = m_copies[last];
			Uint32 end = copy.m_offset + copy.m_size;
			if (from >= end && from - end < 256 && to - copy.m_offset <= copy.m_room && m_memory)
			{
				memcpy(m_memory + copy.m_place + copy.m_size, memory + end, to - end);
				copy.m_size = to - copy.m_offset;
				return;
			}
		}
		Copy copy = { NULL, buffer, 0, from, to - from, ROOM, isNew };
		copy.m_from = Put(memory + from, copy.m_size, copy.m_place, ROOM);
		if (copy.m_from != m_buffer)
			copy.m_room = 0;
		last = (Uint32)m_copies.size();
		picture = m_picture;
		m_copies.push_back(copy);
	}
	void Release(SDL_GPUTransferBuffer *buffer)
	{
		if (buffer != m_buffer)
			SDL_ReleaseGPUTransferBuffer(s_gpu, buffer);
	}
	void Close()
	{
		SDL_ReleaseGPUTransferBuffer(s_gpu, m_buffer);
		m_buffer = NULL;
	}

	SDL_GPUCommandBuffer *m_commands = NULL;
	SDL_GPUCopyPass *m_pass = NULL;
	SDL_GPUTransferBuffer *m_buffer = NULL;
	char *m_memory = NULL;		// of it, while a picture is made
	Uint32 m_place = 0;
	std::vector<Copy> m_copies;	// to buffers, until the end of the picture
	unsigned int m_picture = 1;
} s_uploader;

// What the draws of this picture may still use
std::vector<SDL_GPUBuffer *> s_oldBuffers;
std::vector<SDL_GPUTexture *> s_oldTextures;
void Free(SDL_GPUBuffer *buffer)
{
	if (s_gpu && buffer)
		s_opened ? s_oldBuffers.push_back(buffer) : SDL_ReleaseGPUBuffer(s_gpu, buffer);
}
void Free(SDL_GPUTexture *texture)
{
	if (s_gpu && texture)
		s_opened ? s_oldTextures.push_back(texture) : SDL_ReleaseGPUTexture(s_gpu, texture);
}
void FreeOld()
{
	for (SDL_GPUBuffer *buffer : s_oldBuffers)
		SDL_ReleaseGPUBuffer(s_gpu, buffer);
	for (SDL_GPUTexture *texture : s_oldTextures)
		SDL_ReleaseGPUTexture(s_gpu, texture);
	s_oldBuffers.clear();
	s_oldTextures.clear();
}

// Buffers that the game has discarded, for the next of the same size: it discards two in every picture. SDL takes memory of 16 or 64 MB at once when the last one is full
// and then moves what is there together, which takes up to 100 ms on a Raspberry Pi 4
class BufferPool
{
public:
	// For the draws of this picture it stays as it is, only the next ones may have it
	void Put(SDL_GPUBuffer *buffer, SDL_GPUBufferUsageFlags usage, Uint32 size)
	{
		if (buffer)
			m_buffers.push_back({ buffer, usage, size, m_picture });
	}
	SDL_GPUBuffer *Take(SDL_GPUBufferUsageFlags usage, Uint32 size)
	{
		for (size_t i = 0; i < m_buffers.size(); i++)
		{
			Entry entry = m_buffers[i];
			if (entry.m_usage != usage || entry.m_size != size || entry.m_picture == m_picture)
				continue;
			m_buffers.erase(m_buffers.begin() + i);
			return entry.m_buffer;
		}
		return NULL;
	}
	void EndPicture()
	{
		m_picture++;
		size_t kept = 0;
		for (const Entry &entry : m_buffers)
		{
			if (m_picture - entry.m_picture < LONGEST)
				m_buffers[kept++] = entry;
			else
				SDL_ReleaseGPUBuffer(s_gpu, entry.m_buffer);
		}
		m_buffers.resize(kept);
	}
	void Close()
	{
		for (const Entry &entry : m_buffers)
			SDL_ReleaseGPUBuffer(s_gpu, entry.m_buffer);
		m_buffers.clear();
	}

private:
	enum { LONGEST = 120 };		// pictures without use
	struct Entry { SDL_GPUBuffer *m_buffer; SDL_GPUBufferUsageFlags m_usage; Uint32 m_size; unsigned int m_picture; };
	std::vector<Entry> m_buffers;
	unsigned int m_picture = 0;
} s_bufferPool;

template <class T> struct GpuBuffer : MemoryBuffer<T>
{
	GpuBuffer(UINT size, SDL_GPUBufferUsageFlags usage) : MemoryBuffer<T>(size), m_usage(usage) {}
	~GpuBuffer() { Free(m_buffer); }
	// Gives it what the game has written since
	void Use()
	{
		Uint32 size = (Uint32)this->m_memory.size();
		bool made = !m_buffer, isNew = false;
		if (!made && this->m_changedFrom >= this->m_changedTo)
			return;
		// As in GlRenderer: a part that nothing reads yet is written at once, else everything moves to new memory
		if (made || this->m_discarded || this->m_overwritten)
		{
			SDL_GPUBufferCreateInfo info = {};
			info.usage = m_usage;
			info.size = max(size, (Uint32)4);
			s_bufferPool.Put(m_buffer, m_usage, info.size);
			m_buffer = s_bufferPool.Take(m_usage, info.size);
			isNew = m_buffer != NULL;
			if (!m_buffer)
				m_buffer = SDL_CreateGPUBuffer(s_gpu, &info);
			if (!m_buffer)
				ShowError("no buffer");
			m_version = ++s_lastVersion;
		}
		if (made || (this->m_overwritten && !this->m_discarded))
		{
			this->m_changedFrom = 0;
			this->m_changedTo = size;
			s_counts.m_overwritten += !made;
		}
		if (this->m_changedFrom < this->m_changedTo && m_buffer)
			s_uploader.PutBuffer(m_buffer, this->m_memory.data(), this->m_changedFrom, this->m_changedTo, m_lastCopy, m_copyPicture, isNew);
		this->m_changedFrom = ~0u;
		this->m_changedTo = 0;
		this->m_discarded = this->m_overwritten = false;
	}
	SDL_GPUBufferUsageFlags m_usage;
	SDL_GPUBuffer *m_buffer = NULL;
	unsigned int m_version = 0, m_copyPicture = 0;
	Uint32 m_lastCopy = 0;
};
typedef GpuBuffer<IDirect3DVertexBuffer9> GpuVertexBuffer;
typedef GpuBuffer<IDirect3DIndexBuffer9> GpuIndexBuffer;

struct GpuTexture;
std::set<GpuTexture *> &s_textures = *new std::set<GpuTexture *>;	// also there when the last one goes at the end of the program
struct GpuTexture
{
	GpuTexture(SurfaceLevels &levels, bool cube) : m_levels(levels), m_cube(cube)
	{
		for (MemorySurface *surface : levels.m_surfaces)
			surface->m_owner = this;
		s_textures.insert(this);
	}
	~GpuTexture()
	{
		s_textures.erase(this);
		Free(m_texture);
	}
	// While something is loaded anyway: what was not drawn yet would else hold up the race when it is first seen, like the dust
	static void UseAll()
	{
		for (GpuTexture *texture : s_textures)
		{
			const D3DSURFACE_DESC &desc = texture->m_levels.m_surfaces[0]->m_desc;
			if (!texture->m_texture && !(desc.Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DYNAMIC)) && desc.Pool != D3DPOOL_SYSTEMMEM)
				texture->Use();
		}
	}
	void Use()
	{
		bool made = !m_texture;
		if (!made && !m_levels.IsChanged())
			return;
		// New memory has nothing of the old levels, so all of them are copied again. One that is drawn into keeps its memory
		const D3DSURFACE_DESC &desc = m_levels.m_surfaces[0]->m_desc;
		if (made || !(desc.Usage & D3DUSAGE_RENDERTARGET))
		{
			Free(m_texture);
			SDL_GPUTextureCreateInfo info = {};
			info.type = m_cube ? SDL_GPU_TEXTURETYPE_CUBE : SDL_GPU_TEXTURETYPE_2D;
			info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
			info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
			if (desc.Usage & D3DUSAGE_RENDERTARGET)
				info.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
			else if (m_levels.m_surfaces[0]->m_compressed)
			{
				SDL_GPUTextureFormat format = desc.Format == D3DFMT_DXT1 ? SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM : desc.Format == D3DFMT_DXT2 || desc.Format == D3DFMT_DXT3
					? SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM : SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
				m_compressed = SDL_GPUTextureSupportsFormat(s_gpu, format, info.type, info.usage);
				if (m_compressed)
					info.format = format;
			}
			info.width = desc.Width;
			info.height = desc.Height;
			info.layer_count_or_depth = m_cube ? 6 : 1;
			info.num_levels = m_levels.m_count;
			m_texture = SDL_CreateGPUTexture(s_gpu, &info);
			if (!m_texture)
				return ShowError("no texture");
			m_version = ++s_lastVersion;
		}
		for (size_t i = 0; i < m_levels.m_surfaces.size(); i++)
		{
			MemorySurface &surface = *m_levels.m_surfaces[i];
			surface.m_changed = false;
			if (surface.m_memory.empty())
				continue;
			Upload(surface, (Uint32)i / m_levels.m_count, (Uint32)i % m_levels.m_count);
		}
	}
	void Upload(MemorySurface &surface, Uint32 face, Uint32 level)
	{
		s_counts.m_uploads++;
		const D3DSURFACE_DESC &desc = surface.m_desc;
		std::vector<unsigned char> pixels;
		const void *data = surface.m_memory.data();
		Uint32 size = surface.m_pitch * surface.GetNumRows();
		if (m_compressed)
			surface.m_memory.resize(size), data = surface.m_memory.data();
		else
		{
			DecodePicture(data, desc.Format, surface.m_pitch, desc.Width, desc.Height, NULL, pixels);
			for (size_t i = 3; desc.Format == D3DFMT_X8R8G8B8 && i < pixels.size(); i += 4)
				pixels[i] = 255;
			data = pixels.data();
			size = (Uint32)pixels.size();
		}
		SDL_GPUTextureTransferInfo from = {};
		SDL_GPUTextureRegion to = {};
		from.transfer_buffer = s_uploader.Put(data, size, from.offset);
		to.texture = m_texture;
		to.mip_level = level;
		to.layer = face;
		to.w = desc.Width;
		to.h = desc.Height;
		to.d = 1;
		SDL_UploadToGPUTexture(s_uploader.GetPass(), &from, &to, false);
		s_uploader.Release(from.transfer_buffer);
	}
	SurfaceLevels &m_levels;
	bool m_cube, m_compressed = false;
	SDL_GPUTexture *m_texture = NULL;
	unsigned int m_version = 0;
};
struct GpuFlatTexture : MemoryTexture, GpuTexture
{
	GpuFlatTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : MemoryTexture(width, height, levels, usage, format, pool), GpuTexture(m_levels, false) {}
	using MemoryTexture::m_levels;
};
struct GpuCubeTexture : MemoryCubeTexture, GpuTexture
{
	GpuCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : MemoryCubeTexture(edge, levels, usage, format, pool), GpuTexture(m_levels, true) {}
	using MemoryCubeTexture::m_levels;
};
GpuTexture *GetGpuTexture(IDirect3DBaseTexture9 *texture)
{
	if (!texture)
		return NULL;
	if (texture->GetType() == D3DRTYPE_CUBETEXTURE)
		return static_cast<GpuCubeTexture *>(texture);
	return static_cast<GpuFlatTexture *>(texture);
}

SDL_GPUTextureFormat GetDepthFormat()
{
	static const SDL_GPUTextureFormat format = SDL_GPUTextureSupportsFormat(s_gpu, SDL_GPU_TEXTUREFORMAT_D24_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
		? SDL_GPU_TEXTUREFORMAT_D24_UNORM : SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
	return format;
}

// A picture or a depth buffer that is no texture
SDL_GPUTextureFormat GetColorFormat(bool wide) { return wide ? SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM; }
struct GpuSurface : MemorySurface
{
	GpuSurface(UINT width, UINT height, D3DFORMAT format, DWORD usage, SDL_GPUSampleCount samples = SDL_GPU_SAMPLECOUNT_1, int scale = 1, bool wide = false) : MemorySurface(width, height, format, usage),
		m_samples(samples), m_wide(wide)
	{
		bool depth = (usage & D3DUSAGE_DEPTHSTENCIL) != 0;
		SDL_GPUTextureCreateInfo info = {};
		info.type = SDL_GPU_TEXTURETYPE_2D;
		info.format = depth ? GetDepthFormat() : GetColorFormat(wide);
		info.usage = depth ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET : SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
		if (!depth && samples == SDL_GPU_SAMPLECOUNT_1)
			info.usage |= SDL_GPU_TEXTUREUSAGE_SAMPLER;		// to scale it to the window
		info.width = width * scale;
		info.height = height * scale;
		info.layer_count_or_depth = 1;
		info.num_levels = 1;
		info.sample_count = samples;
		m_texture = SDL_CreateGPUTexture(s_gpu, &info);
		if (!m_texture)
			ShowError("no picture to draw into");
	}
	~GpuSurface() { Free(m_texture); }
	SDL_GPUSampleCount m_samples;
	bool m_wide;		// 16 bits a colour
	SDL_GPUTexture *m_texture;
};

SDL_GPUShader *MakeShader(const SpirvShader &code, bool pixel)
{
	SDL_GPUShaderCreateInfo info = {};
	info.code = (const Uint8 *)code.m_words.data();
	info.code_size = code.m_words.size() * 4;
	info.entrypoint = "main";
	info.format = SDL_GPU_SHADERFORMAT_SPIRV;
	info.stage = pixel ? SDL_GPU_SHADERSTAGE_FRAGMENT : SDL_GPU_SHADERSTAGE_VERTEX;
	info.num_samplers = code.m_numSamplers;
	info.num_uniform_buffers = code.m_numBlocks;
	SDL_GPUShader *shader = SDL_CreateGPUShader(s_gpu, &info);
	if (!shader)
		ShowError("shader");
	return shader;
}
// Pipelines that are made beside the drawing
struct PipelineMaker
{
	typedef std::function<SDL_GPUGraphicsPipeline *()> Make;
	typedef std::function<void(SDL_GPUGraphicsPipeline *)> Use;
	void Add(Make make, Use use)
	{
		if (!m_thread.joinable())
		{
			m_ends = false;
			m_thread = std::thread([this] { Run(); });
		}
		std::lock_guard<std::mutex> lock(m_mutex);
		m_wanted.push_back({ std::move(make), std::move(use), NULL });
		m_numOpen++;
		m_changed.notify_all();
	}
	// On the thread that draws
	void Take()
	{
		std::deque<Job> made;
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			made.swap(m_made);
		}
		for (Job &job : made)
			job.m_use(job.m_pipeline);
	}
	void Finish()		// before a shader goes that one may be made of
	{
		{
			std::unique_lock<std::mutex> lock(m_mutex);
			m_changed.wait(lock, [this] { return !m_numOpen; });
		}
		Take();
	}
	void Close()
	{
		if (!m_thread.joinable())
			return;
		Finish();
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_ends = true;
			m_changed.notify_all();
		}
		m_thread.join();
	}
private:
	struct Job { Make m_make; Use m_use; SDL_GPUGraphicsPipeline *m_pipeline; };
	void Run()
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		for (;;)
		{
			m_changed.wait(lock, [this] { return m_ends || !m_wanted.empty(); });
			if (m_wanted.empty())
				return;
			Job job = std::move(m_wanted.front());
			m_wanted.pop_front();
			lock.unlock();
			job.m_pipeline = job.m_make();
			lock.lock();
			m_made.push_back(std::move(job));
			m_numOpen--;
			m_changed.notify_all();
		}
	}
	std::mutex m_mutex;
	std::condition_variable m_changed;
	std::deque<Job> m_wanted, m_made;
	std::thread m_thread;
	unsigned int m_numOpen = 0;
	bool m_ends = false;
} s_maker;

void FreeShader(SDL_GPUShader *shader)
{
	if (s_gpu && shader)
		s_maker.Finish();
	if (s_gpu && shader)
		SDL_ReleaseGPUShader(s_gpu, shader);
}
struct GpuVertexShader : Counted<IDirect3DVertexShader9>
{
	explicit GpuVertexShader(const SpirvShader &code) : m_inputs(code.m_inputs), m_numConstants(code.m_numConstants), m_shader(MakeShader(code, false)) {}
	~GpuVertexShader() { FreeShader(m_shader); }
	unsigned int m_inputs;
	int m_numConstants;
	SDL_GPUShader *m_shader;
};
static bool s_relief, s_materials;		// options when the window opened
struct GpuPixelShader : Counted<IDirect3DPixelShader9>
{
	explicit GpuPixelShader(const ShaderCode &code) : m_code(code) {}
	~GpuPixelShader()
	{
		for (auto &entry : m_variants)
			FreeShader(entry.second.m_shader);
	}
	struct Variant { SDL_GPUShader *m_shader; int m_numSamplers; };
	const Variant &Get(unsigned int cubes, int function = D3DCMP_ALWAYS, int reference = 0, int receiver = 0, int material = 0, bool mirror = false)
	{
		unsigned int key = cubes | (unsigned int)receiver << 4 | (unsigned int)function << 8 | (unsigned int)reference << 16 | (unsigned int)material << 24 | (mirror ? 1u << 31 : 0);
		auto found = m_variants.find(key);
		if (found != m_variants.end())
			return found->second;
		SpirvShader code = WriteSpirvPixelShader(m_code, cubes, function, reference, receiver, s_relief, material, mirror);
		Variant variant = { MakeShader(code, true), code.m_numSamplers };
		return m_variants[key] = variant;
	}
	ShaderCode m_code;
	std::map<unsigned int, Variant> m_variants;		// by the textures that are cubes and the alpha test
};

// Everything that Vulkan has in one object. Only numbers, so that it can be compared as memory
struct PipelineKey
{
	Uint64 m_vertex, m_pixel;
	DWORD m_type, m_stride, m_inputs[NUM_INPUTS];	// type and offset of each, 0 when there is none
	DWORD m_cull, m_bias, m_slope, m_depthTest, m_depthWrite, m_depthFunction, m_blend, m_source, m_destination;
	DWORD m_samples, m_hasDepth, m_mask, m_isShadowMap, m_wide;
	bool operator<(const PipelineKey &other) const { return memcmp(this, &other, sizeof(*this)) < 0; }
};

// The draws of a picture until it is handed over
struct Command
{
	enum Type { PASS, END, PIPELINE, VIEWPORT, VERTICES, INDICES, TEXTURE, VERTEX_DATA, PIXEL_DATA, SHADOW_DATA, SMALLER_LEVELS, COPY, DRAW, DRAW_INDEXED } m_type;
	Uint32 m_a, m_b;
	Sint32 m_c;
	const void *m_object, *m_other;
};
struct Pass
{
	SDL_GPUColorTargetInfo m_color;
	SDL_GPUDepthStencilTargetInfo m_depth;
	bool m_hasDepth, m_hasColor;
};
struct CommandList
{
	void Add(Command::Type type, const void *object = NULL, Uint32 a = 0, Uint32 b = 0, Sint32 c = 0, const void *other = NULL) { m_commands.push_back({ type, a, b, c, object, other }); }
	void AddData(Command::Type type, const void *data, Uint32 size)
	{
		Add(type, NULL, (Uint32)m_data.size(), size);
		m_data.insert(m_data.end(), (const char *)data, (const char *)data + size);
	}
	void Run(SDL_GPUCommandBuffer *commands)
	{
		SDL_GPURenderPass *pass = NULL;
		for (const Command &command : m_commands)
		{
			switch (command.m_type)
			{
			case Command::PASS:
			{
				const Pass &start = m_passes[command.m_a];
				pass = SDL_BeginGPURenderPass(commands, &start.m_color, start.m_hasColor, start.m_hasDepth ? &start.m_depth : NULL);
				if (!pass)
					return ShowError("cannot draw into this picture");
				break;
			}
			case Command::END: SDL_EndGPURenderPass(pass); break;
			case Command::PIPELINE: SDL_BindGPUGraphicsPipeline(pass, (SDL_GPUGraphicsPipeline *)command.m_object); break;
			case Command::VIEWPORT:
			{
				D3DVIEWPORT9 place;
				memcpy(&place, &m_data[command.m_a], sizeof(place));
				SDL_GPUViewport viewport = { (float)place.X, (float)place.Y, (float)place.Width, (float)place.Height, 0, 1 };
				SDL_Rect scissor = { (int)place.X, (int)place.Y, (int)place.Width, (int)place.Height };
				SDL_SetGPUViewport(pass, &viewport);
				SDL_SetGPUScissor(pass, &scissor);
				break;
			}
			case Command::VERTICES:
			{
				SDL_GPUBufferBinding bindings[2] = { { (SDL_GPUBuffer *)command.m_object, command.m_a }, { (SDL_GPUBuffer *)command.m_other, 0 } };
				SDL_BindGPUVertexBuffers(pass, 0, bindings, 2);
				break;
			}
			case Command::INDICES:
			{
				SDL_GPUBufferBinding binding = { (SDL_GPUBuffer *)command.m_object, 0 };
				SDL_BindGPUIndexBuffer(pass, &binding, SDL_GPU_INDEXELEMENTSIZE_16BIT);
				break;
			}
			case Command::TEXTURE:
			{
				SDL_GPUTextureSamplerBinding binding = { (SDL_GPUTexture *)command.m_object, (SDL_GPUSampler *)command.m_other };
				SDL_BindGPUFragmentSamplers(pass, command.m_a, &binding, 1);
				break;
			}
			case Command::VERTEX_DATA: SDL_PushGPUVertexUniformData(commands, 0, &m_data[command.m_a], command.m_b); break;
			case Command::PIXEL_DATA: SDL_PushGPUFragmentUniformData(commands, 0, &m_data[command.m_a], command.m_b); break;
			case Command::SMALLER_LEVELS: SDL_GenerateMipmapsForGPUTexture(commands, (SDL_GPUTexture *)command.m_object); break;
			case Command::COPY:
			{
				SDL_GPUBlitInfo blit = {};
				blit.source.texture = (SDL_GPUTexture *)command.m_object;
				blit.destination.texture = (SDL_GPUTexture *)command.m_other;
				blit.source.w = blit.destination.w = command.m_a;
				blit.source.h = blit.destination.h = command.m_b;
				blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
				SDL_BlitGPUTexture(commands, &blit);
				break;
			}
			case Command::SHADOW_DATA: SDL_PushGPUFragmentUniformData(commands, 1, &m_data[command.m_a], command.m_b); break;
			case Command::DRAW: SDL_DrawGPUPrimitives(pass, command.m_b, 1, command.m_a, 0); break;
			case Command::DRAW_INDEXED: SDL_DrawGPUIndexedPrimitives(pass, command.m_b, 1, command.m_a, command.m_c, 0); break;
			}
		}
	}
	void Clear()
	{
		m_commands.clear();
		m_passes.clear();
		m_data.clear();
	}
	std::vector<Command> m_commands;
	std::vector<Pass> m_passes;
	std::vector<char> m_data;
};

// How long the card works on each picture. The interface of SDL has no clock of the card, so a thread waits for the end of each
struct CardClock
{
	struct Picture { SDL_GPUFence *m_fence; Uint64 m_begun; float m_size, m_ms; };
	void Add(SDL_GPUFence *fence, Uint64 begun, float size)
	{
		if (!m_thread.joinable())
		{
			m_ends = false;
			m_thread = std::thread([this] { Run(); });
		}
		std::lock_guard<std::mutex> lock(m_mutex);
		m_waiting.push_back({ fence, begun, size, 0.0f });
		m_added.notify_one();
	}
	void Take()
	{
		std::deque<Picture> done;
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			done.swap(m_done);
		}
		for (const Picture &picture : done)
			TakeCardTime(picture.m_ms, picture.m_size);
	}
	void Close()
	{
		if (!m_thread.joinable())
			return;
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_ends = true;
			m_added.notify_one();
		}
		m_thread.join();
		m_done.clear();
	}
private:
	void Run()
	{
		Uint64 before = 0;
		for (;;)
		{
			Picture picture;
			{
				std::unique_lock<std::mutex> lock(m_mutex);
				m_added.wait(lock, [this] { return m_ends || !m_waiting.empty(); });
				if (m_waiting.empty())
					return;
				picture = m_waiting.front();
				m_waiting.pop_front();
			}
			SDL_WaitForGPUFences(s_gpu, true, &picture.m_fence, 1);
			SDL_ReleaseGPUFence(s_gpu, picture.m_fence);
			const Uint64 now = SDL_GetTicksNS();
			picture.m_ms = (now - max(picture.m_begun, before)) * 1e-6f;		// it begins when the one before is done
			before = now;
			std::lock_guard<std::mutex> lock(m_mutex);
			m_done.push_back(picture);
		}
	}
	std::mutex m_mutex;
	std::condition_variable m_added;
	std::deque<Picture> m_waiting, m_done;
	std::thread m_thread;
	bool m_ends = false;
} s_cardClock;

struct GpuDevice : Counted<IDirect3DDevice9>
{
	static const int NUM_RENDER_STATES = 210, NUM_SAMPLER_STATES = 14, CLEAR_STRIDE = 20;

	explicit GpuDevice(const D3DPRESENT_PARAMETERS &parameters) : m_parameters(parameters)
	{
		const char *card = "unknown card";
#if SDL_VERSION_ATLEAST(3, 4, 0)
		card = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(s_gpu), SDL_PROP_GPU_DEVICE_NAME_STRING, card);
#endif
		fprintf(stderr, "SDL GPU with %s, %s\n", SDL_GetGPUDeviceDriver(s_gpu), card);
		s_opened = true;
		m_states[D3DRS_ZENABLE] = 1;
		m_states[D3DRS_COLORWRITEENABLE] = 15;
		m_states[D3DRS_ZWRITEENABLE] = 1;
		m_states[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
		m_states[D3DRS_CULLMODE] = D3DCULL_CCW;
		m_states[D3DRS_SRCBLEND] = D3DBLEND_ONE;
		m_states[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
		m_states[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
		for (DWORD (&sampler)[NUM_SAMPLER_STATES] : m_samplerStates)
		{
			sampler[D3DSAMP_ADDRESSU] = sampler[D3DSAMP_ADDRESSV] = sampler[D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
			sampler[D3DSAMP_MAGFILTER] = sampler[D3DSAMP_MINFILTER] = D3DTEXF_POINT;
			sampler[D3DSAMP_MAXANISOTROPY] = 1;
		}
		m_screenShader = new GpuVertexShader(WriteSpirvScreenVertexShader());
		// What a vertex has when its buffer does not say: 0, 0, 0, 1. And a black texture where there is none
		static const float nothing[4] = { 0, 0, 0, 1 };
		m_noInput = new GpuVertexBuffer(sizeof(nothing), SDL_GPU_BUFFERUSAGE_VERTEX);
		memcpy(m_noInput->m_memory.data(), nothing, sizeof(nothing));
		m_noInput->Use();
		m_noTexture = new GpuFlatTexture(1, 1, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED);
		D3DLOCKED_RECT locked;
		m_noTexture->LockRect(0, &locked, NULL, 0);
		memset(locked.pBits, 0, 4);
		m_noTexture->Use();
		// For parts of a picture that are cleared
		ShaderCode color;
		color.m_pixel = true;
		color.m_instructions.resize(1);
		color.m_instructions[0].m_numSources = 1;
		color.m_instructions[0].m_sources[0].m_file = FILE_INPUT;
		m_clearShader = new GpuPixelShader(color);
		m_clearVertices = new GpuVertexBuffer(3 * CLEAR_STRIDE, SDL_GPU_BUFFERUSAGE_VERTEX);
		MakeScreen();
		if (!s_gpuWindow)
		{
			int width, height;
			GetWindowPixels(width, height);
			m_noWindow = new GpuSurface(width, height, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET);
		}
	}
	~GpuDevice()
	{
		Submit();
		for (IDirect3DBaseTexture9 *&texture : m_textures)
			SetReference(texture, (IDirect3DBaseTexture9 *)NULL);
		SetReference(m_target, (IDirect3DSurface9 *)NULL);
		SetReference(m_depth, (IDirect3DSurface9 *)NULL);
		SetReference(m_vertices, (IDirect3DVertexBuffer9 *)NULL);
		SetReference(m_indices, (IDirect3DIndexBuffer9 *)NULL);
		SetReference(m_declaration, (IDirect3DVertexDeclaration9 *)NULL);
		m_screen->Release();
		if (m_mixed)
			m_mixed->Release();
		if (m_noWindow)
			m_noWindow->Release();
		if (m_shown)
			SDL_ReleaseGPUFence(s_gpu, m_shown);
		m_screenShader->Release();
		m_clearShader->Release();
		m_clearVertices->Release();
		m_noInput->Release();
		m_noTexture->Release();
		s_maker.Close();
		for (auto &entry : m_pipelines)
			SDL_ReleaseGPUGraphicsPipeline(s_gpu, entry.second);
		Free(m_shadowMaps);
		Free(m_sunMap);
		for (SDL_GPUTexture *map : m_ruts)
			Free(map);
		if (m_rutSampler)
			SDL_ReleaseGPUSampler(s_gpu, m_rutSampler);
		Free(m_depthMap);
		Free(m_hiddenMap);
		for (SDL_GPUShader *shader : m_occlusionShaders)
			FreeShader(shader);
		for (SDL_GPUShader *shader : m_glowShaders)
			FreeShader(shader);
		for (SDL_GPUTexture *map : m_glowMaps)
			Free(map);
		for (SDL_GPUShader *shader : m_airShaders)
			FreeShader(shader);
		for (SDL_GPUShader *shader : m_temporalShaders)
			FreeShader(shader);
		for (SDL_GPUTexture *map : m_temporalMaps)
			Free(map);
		Free(m_motionDepth);
		if (m_pointSampler)
			SDL_ReleaseGPUSampler(s_gpu, m_pointSampler);
		if (m_glowSampler)
			SDL_ReleaseGPUSampler(s_gpu, m_glowSampler);
		FreeOld();
		if (m_cubeSampler)
			SDL_ReleaseGPUSampler(s_gpu, m_cubeSampler);
		if (m_mapSampler)
		{
			SDL_ReleaseGPUSampler(s_gpu, m_mapSampler);
			SDL_ReleaseGPUSampler(s_gpu, m_sunSampler);
		}
		for (auto &entry : m_samplers)
			SDL_ReleaseGPUSampler(s_gpu, entry.second);
		s_cardClock.Close();
		s_uploader.Close();
		s_bufferPool.Close();
		s_opened = false;
		g_pictureDevice = NULL;
	}
	SDL_GPUSampleCount GetSamples(D3DMULTISAMPLE_TYPE wanted) const
	{
		SDL_GPUSampleCount samples = (int)wanted >= 8 ? SDL_GPU_SAMPLECOUNT_8 : (int)wanted >= 4 ? SDL_GPU_SAMPLECOUNT_4 : (int)wanted >= 2 ? SDL_GPU_SAMPLECOUNT_2 : SDL_GPU_SAMPLECOUNT_1;
		while (samples != SDL_GPU_SAMPLECOUNT_1 && (!SDL_GPUTextureSupportsSampleCount(s_gpu, GetColorFormat(m_wide), samples)
			|| !SDL_GPUTextureSupportsSampleCount(s_gpu, GetDepthFormat(), samples)))
			samples = (SDL_GPUSampleCount)(samples - 1);
		return samples;
	}
	void MakeScreen()
	{
		UINT width = m_parameters.BackBufferWidth, height = m_parameters.BackBufferHeight;
		m_scale = max(width, height) * GetScreenScale() <= 16384 ? GetScreenScale() : 1;		// every card with Vulkan of today has that size
		s_relief = GetPortOption(OPTION_RELIEF) > 0.0f;
		g_deepGround = GetPortOption(OPTION_RELIEF) > 1.0f;
		g_hasRuts = GetPortOption(OPTION_RELIEF) > 2.0f;
		g_dirtyCars = GetPortOption(OPTION_DIRT) > 0.0f;
		g_wetGround = GetPortOption(OPTION_WEATHER) > 1.0f;
		s_materials = GetPortOption(OPTION_MATERIALS) > 0.0f;
		m_wide = (GetPortOption(OPTION_LIGHT) > 0.0f || GetPortOption(OPTION_GLOW) > 0.0f || GetPortOption(OPTION_CALM) > 0.0f || GetDrawnSize() < 1.0f) && SDL_GPUTextureSupportsFormat(s_gpu, GetColorFormat(true), SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
		g_linearLight = m_wide && GetPortOption(OPTION_LIGHT) > 0.0f;
		SDL_GPUSampleCount samples = GetSamples((D3DMULTISAMPLE_TYPE)LimitSamples(m_parameters.MultiSampleType, width * m_scale, height * m_scale));
		m_screen = new GpuSurface(width, height, m_parameters.BackBufferFormat, D3DUSAGE_RENDERTARGET, samples, m_scale, m_wide);
		GpuSurface *depth = new GpuSurface(width, height, m_parameters.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, samples, m_scale);
		SetReference(m_target, (IDirect3DSurface9 *)m_screen);
		SetReference(m_depth, (IDirect3DSurface9 *)depth);
		depth->Release();
		if (m_mixed)
			m_mixed->Release();
		// The glow reads the picture while it draws into it, so that needs a second one without antialiasing too
		m_mixed = m_wide || samples != SDL_GPU_SAMPLECOUNT_1 ? new GpuSurface(width, height, m_parameters.BackBufferFormat, D3DUSAGE_RENDERTARGET, SDL_GPU_SAMPLECOUNT_1, m_scale, m_wide) : NULL;
		m_viewport.X = m_viewport.Y = 0;
		m_viewport.Width = width;
		m_viewport.Height = height;
		m_viewport.MaxZ = 1.0f;
		m_wantedViewport = m_viewport;
	}

	HRESULT TestCooperativeLevel() { return D3D_OK; }
	UINT GetAvailableTextureMem() { return 256u << 20; }
	HRESULT EvictManagedResources() { return D3D_OK; }
	HRESULT GetDeviceCaps(D3DCAPS9 *caps) { Adapter::GetCaps(caps); return D3D_OK; }
	HRESULT GetDisplayMode(UINT, D3DDISPLAYMODE *mode)
	{
		mode->Width = m_parameters.BackBufferWidth;
		mode->Height = m_parameters.BackBufferHeight;
		mode->RefreshRate = 60;
		mode->Format = m_parameters.BackBufferFormat;
		return D3D_OK;
	}
	HRESULT Reset(D3DPRESENT_PARAMETERS *parameters)
	{
		EndPass();
		m_parameters = *parameters;
		m_screen->Release();
		MakeScreen();
		return D3D_OK;
	}

	// ---- The commands of a picture ----
	void EndPass()
	{
		if (m_inPass)
			m_list.Add(Command::END);
		m_inPass = false;
	}
	// Everything so far as commands of the card, which the caller hands over before Done
	SDL_GPUCommandBuffer *Finish()
	{
		EndPass();
		SDL_GPUCommandBuffer *commands = s_uploader.Finish();
		m_list.Run(commands);
		m_list.Clear();
		m_vertexPushed = m_pixelPushed = false;
		return commands;
	}
	// The interface of SDL has no clock of the card. So with FLATOUT_STATS a replay waits until the card is done with a picture
	void Submit(bool isMeasured = false)
	{
		SDL_GPUCommandBuffer *commands = Finish();
		if (isMeasured)
			SDL_WaitForGPUIdle(s_gpu);
		Uint64 begun = SDL_GetTicksNS();	// GetPreciseClock stands still in a replay
		if (m_hasRace && !IsReplay())
		{
			if (SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands))
				s_cardClock.Add(fence, begun, m_shownSize);
			else
				ShowError("draw");
		}
		else if (!SDL_SubmitGPUCommandBuffer(commands))
			ShowError("draw");
		if (isMeasured)
		{
			SDL_WaitForGPUIdle(s_gpu);
			CountTime((SDL_GetTicksNS() - begun) * 1e-6f);
			if (m_hasRace)
				TakeCardTime((SDL_GetTicksNS() - begun) * 1e-6f, m_shownSize);
		}
		m_numRacePictures = m_hasRace ? m_numRacePictures + 1 : 0;
		m_hasRace = false;
		s_maker.Take();
		FreeOld();
		s_bufferPool.EndPicture();
	}
	// The picture that is drawn into, bound until something else is. clear: D3DCLEAR_ flags
	bool BeginPass(DWORD clear = 0, D3DCOLOR color = 0, float z = 1)
	{
		m_key.m_isShadowMap = m_inShadowMap;
		m_key.m_wide = 0;
		if (m_inShadowMap)
		{
			SDL_GPUDepthStencilTargetInfo maps = {};
			maps.texture = m_inDepthMap ? m_depthMap : m_shadowMaps;
			maps.load_op = m_drawnMaps && !m_inDepthMap ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
			maps.clear_depth = 1;
			maps.store_op = SDL_GPU_STOREOP_STORE;
			maps.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
			maps.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
			m_key.m_mask = 0;
			m_key.m_samples = SDL_GPU_SAMPLECOUNT_1;
			m_key.m_hasDepth = 1;
			m_list.Add(Command::PASS, NULL, (Uint32)m_list.m_passes.size());
			m_list.m_passes.push_back({ {}, maps, true, false });
			StartPass();
			return true;
		}
		SDL_GPUColorTargetInfo target = {};
		GpuSurface *surface = dynamic_cast<GpuSurface *>(m_target);
		MemorySurface *memory = static_cast<MemorySurface *>(m_target);
		if (surface)
			target.texture = surface->m_texture;
		else if (GpuTexture *texture = (GpuTexture *)memory->m_owner)
		{
			texture->Use();
			target.texture = texture->m_texture;
			for (size_t i = 0; i < texture->m_levels.m_surfaces.size(); i++)
			{
				if (texture->m_levels.m_surfaces[i] == memory)
				{
					target.layer_or_depth_plane = (Uint32)i / texture->m_levels.m_count;
					target.mip_level = (Uint32)i % texture->m_levels.m_count;
				}
			}
		}
		if (!target.texture)
			return false;
		// A texture without alpha reads as if it were 1
		m_key.m_mask = !surface && memory->m_desc.Format == D3DFMT_X8R8G8B8 ? 7 : 15;
		m_key.m_samples = surface ? surface->m_samples : SDL_GPU_SAMPLECOUNT_1;
		m_key.m_wide = surface && surface->m_wide;
		target.load_op = clear & D3DCLEAR_TARGET ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
		target.store_op = SDL_GPU_STOREOP_STORE;
		target.clear_color.r = (color >> 16 & 255) / 255.0f;
		target.clear_color.g = (color >> 8 & 255) / 255.0f;
		target.clear_color.b = (color & 255) / 255.0f;
		target.clear_color.a = m_key.m_mask == 15 ? (color >> 24) / 255.0f : 1.0f;

		GpuSurface *depthSurface = dynamic_cast<GpuSurface *>(m_depth);
		SDL_GPUDepthStencilTargetInfo depth = {};
		if (depthSurface)
		{
			depth.texture = depthSurface->m_texture;
			depth.load_op = clear & D3DCLEAR_ZBUFFER ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
			depth.store_op = SDL_GPU_STOREOP_STORE;
			depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
			depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
			depth.clear_depth = z;
		}
		m_key.m_hasDepth = depthSurface != NULL;
		m_list.Add(Command::PASS, NULL, (Uint32)m_list.m_passes.size());
		m_list.m_passes.push_back({ target, depth, depthSurface != NULL, true });
		StartPass();
		return true;
	}
	void StartPass()
	{
		m_inPass = true;
		s_counts.m_passes++;
		m_pipelineChanged = m_viewportChanged = true;
		m_pipeline = NULL;
		m_boundVertices = m_boundIndices = 0;
		memset(m_boundTextures, 0, sizeof(m_boundTextures));
	}

	// ---- Shadows (shadows.h). All maps are parts of one picture: SDL can only draw into a layer of a depth buffer since 3.4 ----
	enum { TILES_IN_ROW = 3 };
	static SDL_GPUTextureFormat GetMapFormat()
	{
		static const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
		static const SDL_GPUTextureFormat format = SDL_GPUTextureSupportsFormat(s_gpu, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D, usage) ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT
			: SDL_GPUTextureSupportsFormat(s_gpu, SDL_GPU_TEXTUREFORMAT_D24_UNORM, SDL_GPU_TEXTURETYPE_2D, usage) ? SDL_GPU_TEXTUREFORMAT_D24_UNORM : SDL_GPU_TEXTUREFORMAT_INVALID;
		return format;
	}
	// ---- Occlusion (occlusion.h) ----
	static SDL_GPUTexture *MakeMap(SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, UINT width, UINT height, bool isRead = true)
	{
		SDL_GPUTextureCreateInfo info = {};
		info.type = SDL_GPU_TEXTURETYPE_2D;
		info.format = format;
		info.usage = isRead ? usage | SDL_GPU_TEXTUREUSAGE_SAMPLER : usage;
		info.width = width;
		info.height = height;
		info.layer_count_or_depth = info.num_levels = 1;
		return SDL_CreateGPUTexture(s_gpu, &info);
	}
	template<size_t SIZE> static SDL_GPUShader *MakeOcclusionShader(const unsigned int (&words)[SIZE], bool pixel, int numSamplers = 2, int numBlocks = 1)
	{
		SpirvShader code;
		code.m_words.assign(words, words + SIZE);
		code.m_numSamplers = pixel ? numSamplers : 0;
		code.m_numBlocks = pixel ? numBlocks : 0;
		return MakeShader(code, pixel);
	}
	bool BeginDepthMap()
	{
		UINT width = m_parameters.BackBufferWidth, height = m_parameters.BackBufferHeight;
		if (GetMapFormat() == SDL_GPU_TEXTUREFORMAT_INVALID || m_noDepthMap)
			return false;
		EndPass();
		MakeScreenShaders();
		if (m_depthWidth != width || m_depthHeight != height)
		{
			Free(m_depthMap);
			Free(m_hiddenMap);
			m_depthWidth = width;
			m_depthHeight = height;
			m_depthMap = MakeMap(GetMapFormat(), SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, width, height);
			m_hiddenMap = MakeMap(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, (width + 1) / 2, (height + 1) / 2);
		}
		if (!m_depthMap || !m_hiddenMap || !m_pointSampler)
		{
			ShowError("no depth for the occlusion");
			m_noDepthMap = true;
			return false;
		}
		m_viewportBefore = m_viewport;
		m_inShadowMap = m_inDepthMap = m_pipelineChanged = m_viewportChanged = true;
		return BeginPass();
	}
	void EndDepthMap()
	{
		EndShadowMaps();
		m_inDepthMap = false;
	}
	enum Mixing { REPLACE, MULTIPLY, ADD, OVER };
	// For the whole viewport, in the pass that is open. With MULTIPLY and onScreen into the picture of the game
	template<class VALUES> bool DrawOnScreen(SDL_GPUShader *shader, const VALUES &values, const D3DVIEWPORT9 &place, SDL_GPUTexture *first, SDL_GPUTexture *second, SDL_GPUSampler *sampler,
		Mixing mixing, bool onScreen, bool wide, SDL_GPUTexture *third = NULL)
	{
		PipelineKey key = {};
		key.m_vertex = (size_t)m_occlusionShaders[0];
		key.m_pixel = (size_t)shader;
		key.m_type = D3DPT_TRIANGLELIST;
		key.m_cull = D3DCULL_NONE;
		key.m_depthFunction = D3DCMP_ALWAYS;
		key.m_blend = mixing != REPLACE;
		key.m_source = mixing == MULTIPLY ? D3DBLEND_ZERO : D3DBLEND_ONE;
		key.m_destination = mixing == MULTIPLY ? D3DBLEND_SRCCOLOR : mixing == ADD ? D3DBLEND_ONE : mixing == OVER ? D3DBLEND_INVSRCALPHA : D3DBLEND_ZERO;
		key.m_samples = onScreen ? m_key.m_samples : (DWORD)SDL_GPU_SAMPLECOUNT_1;
		key.m_hasDepth = onScreen && m_key.m_hasDepth;
		key.m_mask = onScreen ? m_key.m_mask : 15;
		key.m_wide = wide;
		SDL_GPUGraphicsPipeline *pipeline = GetPipeline(key, 0);
		if (!pipeline)
			return false;
		m_list.Add(Command::PIPELINE, pipeline);
		m_list.AddData(Command::VIEWPORT, &place, sizeof(place));
		m_list.Add(Command::TEXTURE, first, 0, 0, 0, sampler);
		m_list.Add(Command::TEXTURE, second, 1, 0, 0, sampler);
		if (third)
			m_list.Add(Command::TEXTURE, third, 2, 0, 0, sampler);
		m_list.AddData(Command::PIXEL_DATA, &values, sizeof(values));
		m_list.Add(Command::DRAW, NULL, 0, 3);
		return true;
	}
	void StartMapPass(SDL_GPUTexture *map, SDL_GPULoadOp load)
	{
		EndPass();
		SDL_GPUColorTargetInfo target = {};
		target.texture = map;
		target.load_op = load;
		target.store_op = SDL_GPU_STOREOP_STORE;
		m_list.Add(Command::PASS, NULL, (Uint32)m_list.m_passes.size());
		m_list.m_passes.push_back({ target, {}, false, true });
	}
	void ForgetBound()
	{
		m_vertexPushed = m_pixelPushed = false;
		m_pipelineChanged = m_viewportChanged = true;
		m_pipeline = NULL;
		StartPass();
	}
	void MakeScreenShaders()
	{
		if (m_occlusionShaders[0])
			return;
		m_occlusionShaders[0] = MakeOcclusionShader(s_screenVertexCode, false);
		m_occlusionShaders[1] = MakeOcclusionShader(s_findCode, true);
		m_occlusionShaders[2] = MakeOcclusionShader(s_useCode, true);
		m_airShaders[0] = MakeOcclusionShader(s_airFindCode, true, 3);
		m_airShaders[1] = MakeOcclusionShader(s_airUseCode, true);
		m_glowShaders[0] = MakeOcclusionShader(s_glowFirstCode, true);
		m_glowShaders[1] = MakeOcclusionShader(s_glowDownCode, true);
		m_glowShaders[2] = MakeOcclusionShader(s_glowUpCode, true);
		m_glowShaders[3] = MakeOcclusionShader(s_glowLastCode, true);
		m_temporalShaders[TEMPORAL_CAMERA] = MakeOcclusionShader(s_temporalCameraCode, true);
		m_temporalShaders[TEMPORAL_OBJECT] = MakeOcclusionShader(s_temporalObjectCode, true, SHADOW_SAMPLER + 1, 2);
		m_temporalShaders[TEMPORAL_HOLES] = MakeOcclusionShader(s_temporalHolesCode, true, SHADOW_SAMPLER + 1, 2);
		m_temporalShaders[TEMPORAL_MIX] = MakeOcclusionShader(s_temporalMixCode, true, 3);
		m_temporalShaders[TEMPORAL_COPY] = MakeOcclusionShader(s_temporalCopyCode, true);
		SDL_GPUSamplerCreateInfo info = {};
		info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
		m_pointSampler = SDL_CreateGPUSampler(s_gpu, &info);
		info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
		m_glowSampler = SDL_CreateGPUSampler(s_gpu, &info);
	}
	// ---- Pictures over time (temporal.h) ----
	enum { MAP_MOTION, MAP_HISTORY, NUM_TEMPORAL_MAPS = MAP_HISTORY + 2 };
	enum { TEMPORAL_CAMERA, TEMPORAL_OBJECT, TEMPORAL_HOLES, TEMPORAL_MIX, TEMPORAL_COPY, NUM_TEMPORAL_SHADERS };
	bool BeginMotion()
	{
		if (!m_wide || !m_depthMap || m_noTemporal)
			return false;
		MakeScreenShaders();
		if (m_temporalWidth != m_depthWidth || m_temporalHeight != m_depthHeight)
		{
			m_temporalWidth = m_depthWidth;
			m_temporalHeight = m_depthHeight;
			m_hasHistory = false;
			for (int i = 0; i < NUM_TEMPORAL_MAPS; i++)
			{
				int scale = i == MAP_MOTION ? 1 : m_scale;
				Free(m_temporalMaps[i]);
				m_temporalMaps[i] = MakeMap(GetColorFormat(true), SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, m_temporalWidth * scale, m_temporalHeight * scale);
				m_noTemporal |= !m_temporalMaps[i];
			}
			Free(m_motionDepth);
			m_motionDepth = MakeMap(GetDepthFormat(), SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, m_temporalWidth, m_temporalHeight, false);		// leaves are not in the depth, and the closest one has to win
			m_noTemporal |= !m_motionDepth;
			if (m_noTemporal)
			{
				ShowError("no memory for the pictures before");
				return false;
			}
		}
		m_viewportBefore = m_viewport;
		StartMapPass(m_temporalMaps[MAP_MOTION], SDL_GPU_LOADOP_CLEAR);
		Pass &pass = m_list.m_passes.back();
		pass.m_hasDepth = true;
		pass.m_depth.texture = m_motionDepth;
		pass.m_depth.clear_depth = 1;
		pass.m_depth.load_op = SDL_GPU_LOADOP_CLEAR;
		pass.m_depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
		pass.m_depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
		pass.m_depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
		m_inShadowMap = m_inDepthMap = m_inMotion = true;
		ForgetBound();
		m_key.m_isShadowMap = 0;
		m_key.m_hasDepth = m_key.m_wide = 1;
		m_key.m_mask = 15;
		m_key.m_samples = SDL_GPU_SAMPLECOUNT_1;
		return true;
	}
	static void SetArea(float *area, const D3DVIEWPORT9 &view, int scale)
	{
		area[0] = (float)view.X * scale;
		area[1] = (float)view.Y * scale;
		area[2] = (float)view.Width * scale;
		area[3] = (float)view.Height * scale;
	}
	TemporalValues FillTemporal(TemporalValues values, const D3DVIEWPORT9 &view, int scale) const
	{
		SetArea(values.m_area, view, scale);
		values.m_look[1] = 1.0f / (m_temporalWidth * m_scale);
		values.m_look[2] = 1.0f / (m_temporalHeight * m_scale);
		values.m_look[3] = (float)m_scale;
		return values;
	}
	void DrawCameraMotion(const TemporalValues &values)
	{
		DrawOnScreen(m_temporalShaders[TEMPORAL_CAMERA], FillTemporal(values, m_viewport, 1), m_viewport, m_depthMap, m_noTexture->m_texture, m_pointSampler, REPLACE, true, true);
		ForgetBound();
	}
	void SetMotion(const TemporalValues &wanted, bool holes)
	{
		m_pipelineChanged |= holes != m_motionHoles;
		m_motionHoles = holes;
		TemporalValues values = FillTemporal(wanted, m_viewport, 1);
		m_list.AddData(Command::SHADOW_DATA, &values, sizeof(values));
	}
	void EndMotion()
	{
		EndShadowMaps();
		m_inDepthMap = m_inMotion = false;
	}
	void MixPictures(const TemporalValues &wanted, bool isFirst)
	{
		if (!m_temporalWidth || m_noTemporal || m_target != m_screen)
			return;
		if (isFirst)
			m_history ^= 1;
		m_hasRace = true;
		m_shownSize = GetDrawnSize();
		TemporalValues values = FillTemporal(wanted, m_wantedViewport, m_scale);
		SetArea(values.m_before, m_viewport, m_scale);
		if (!m_hasHistory)
			values.m_look[0] = 1.0f;
		m_hasHistory = true;
		D3DVIEWPORT9 place = m_wantedViewport;
		place.X *= m_scale;
		place.Y *= m_scale;
		place.Width *= m_scale;
		place.Height *= m_scale;
		SDL_GPUTexture *before = m_temporalMaps[MAP_HISTORY + (m_history ^ 1)], *now = m_temporalMaps[MAP_HISTORY + m_history];
		if (isFirst)	// all views at once: a large one covers small ones that are not done yet
			Resolve();
		StartMapPass(now, SDL_GPU_LOADOP_LOAD);
		DrawOnScreen(m_temporalShaders[TEMPORAL_MIX], values, place, m_mixed->m_texture, before, m_glowSampler, REPLACE, false, true, m_temporalMaps[MAP_MOTION]);
		m_list.Add(Command::END);
		if (BeginPass())
			DrawOnScreen(m_temporalShaders[TEMPORAL_COPY], values, place, now, m_noTexture->m_texture, m_pointSampler, REPLACE, true, true);
		ForgetBound();
	}
	// ---- Glow (glow.h) ----
	void PassGlow(int shader, int from, int to, const D3DVIEWPORT9 &view, GlowValues &values)
	{
		int width = m_glowWidth, height = m_glowHeight;
		const float target[2] = { (float)max(1, width >> to), (float)max(1, height >> to) };
		values.m_texel[0] = 1.0f / max(1, width >> from);
		values.m_texel[1] = 1.0f / max(1, height >> from);
		values.m_texel[2] = 1.0f / target[0];
		values.m_texel[3] = 1.0f / target[1];
		D3DVIEWPORT9 place = view;
		place.X = view.X >> to;
		place.Y = view.Y >> to;
		place.Width = min((DWORD)target[0], ((view.X + view.Width - 1) >> to) + 1) - place.X;
		place.Height = min((DWORD)target[1], ((view.Y + view.Height - 1) >> to) + 1) - place.Y;
		SDL_GPUTexture *source = from ? m_glowMaps[from - 1] : m_mixed->m_texture;
		if (shader < 3)
			StartMapPass(m_glowMaps[to - 1], SDL_GPU_LOADOP_LOAD);
		DrawOnScreen(m_glowShaders[shader], values, place, source, shader == 3 ? m_glowMaps[0] : m_noTexture->m_texture, m_glowSampler, shader == 2 ? ADD : REPLACE, shader == 3, true);
		if (shader < 3)
			m_list.Add(Command::END);
	}
	void DrawGlow(const GlowValues &wanted)
	{
		if (!m_wide || m_target != m_screen)
			return;
		MakeScreenShaders();
		int width = m_parameters.BackBufferWidth * m_scale, height = m_parameters.BackBufferHeight * m_scale, i;
		if (m_glowWidth != width || m_glowHeight != height)
		{
			m_glowWidth = width;
			m_glowHeight = height;
			for (i = 0; i < NUM_GLOW_LEVELS; i++)
			{
				Free(m_glowMaps[i]);
				m_glowMaps[i] = MakeMap(GetColorFormat(true), SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, max(1, width >> (i + 1)), max(1, height >> (i + 1)));
			}
		}
		if (!m_glowSampler)
			return;
		for (SDL_GPUTexture *map : m_glowMaps)
		{
			if (!map)
				return;
		}
		D3DVIEWPORT9 view = m_viewport;
		view.X *= m_scale;
		view.Y *= m_scale;
		view.Width *= m_scale;
		view.Height *= m_scale;
		GlowValues values = wanted;
		values.m_look[3] = g_linearLight ? 1.0f + wanted.m_look[3] : 0.0f;
		values.m_area[0] = (float)view.X / width;
		values.m_area[1] = (float)view.Y / height;
		values.m_area[2] = (float)(view.X + view.Width) / width;
		values.m_area[3] = (float)(view.Y + view.Height) / height;
		Resolve();
		for (i = 1; i <= NUM_GLOW_LEVELS; i++)
			PassGlow(i > 1, i - 1, i, view, values);
		for (i = NUM_GLOW_LEVELS - 1; i > 0; i--)
			PassGlow(2, i + 1, i, view, values);
		if (BeginPass())
			PassGlow(3, 0, 0, view, values);
		ForgetBound();
	}
	OcclusionValues FillValues(OcclusionValues values) const
	{
		const float area[4] = { (float)m_viewport.X, (float)m_viewport.Y, (float)m_viewport.Width, (float)m_viewport.Height };
		memcpy(values.m_area, area, sizeof(area));
		values.m_scale[0] = m_target == m_screen ? (float)m_scale : 1.0f;
		values.m_scale[2] = 1.0f / (values.m_scale[0] * m_depthWidth);
		values.m_scale[3] = 1.0f / (values.m_scale[0] * m_depthHeight);
		return values;
	}
	void SetDepthValues(const OcclusionValues &wanted)
	{
		OcclusionValues values = FillValues(wanted);
		m_list.AddData(Command::SHADOW_DATA, &values, sizeof(values));
	}
	void DrawOcclusion(const OcclusionValues &wanted)
	{
		OcclusionValues values = FillValues(wanted);
		DWORD scale = (DWORD)values.m_scale[0];
		StartMapPass(m_hiddenMap, SDL_GPU_LOADOP_LOAD);
		D3DVIEWPORT9 place = m_viewport;
		place.X = m_viewport.X / 2;
		place.Y = m_viewport.Y / 2;
		place.Width = (m_viewport.X + m_viewport.Width + 1) / 2 - place.X;
		place.Height = (m_viewport.Y + m_viewport.Height + 1) / 2 - place.Y;
		bool found = DrawOnScreen(m_occlusionShaders[1], values, place, m_depthMap, m_noTexture->m_texture, m_pointSampler, REPLACE, false, false);
		m_list.Add(Command::END);
		place = m_viewport;
		place.X *= scale;
		place.Y *= scale;
		place.Width *= scale;
		place.Height *= scale;
		if (BeginPass() && found)
			DrawOnScreen(m_occlusionShaders[2], values, place, m_depthMap, m_hiddenMap, m_pointSampler, MULTIPLY, true, m_key.m_wide != 0);
		ForgetBound();
	}
	// ---- Sunbeams (air.h) ----
	void DrawAir(const AirValues &wanted, int firstMap)
	{
		if (!m_shadowMaps || !m_hiddenMap || m_target != m_screen)
			return;
		AirValues values = wanted;
		const DWORD scale = m_scale;
		SetArea(values.m_area, m_viewport, 1);
		values.m_look[0] = (float)scale;
		for (int i = 0; i < NUM_AIR_MAPS; i++)
			FillTile(values.m_tiles[i], firstMap + i);
		D3DVIEWPORT9 place = m_viewport;
		place.X = m_viewport.X / 2;
		place.Y = m_viewport.Y / 2;
		place.Width = (m_viewport.X + m_viewport.Width + 1) / 2 - place.X;
		place.Height = (m_viewport.Y + m_viewport.Height + 1) / 2 - place.Y;
		SDL_GPUTexture *distances = values.m_look[1] > 0.0f ? m_temporalMaps[MAP_MOTION] : m_depthMap;
		StartMapPass(m_hiddenMap, SDL_GPU_LOADOP_LOAD);
		bool found = DrawOnScreen(m_airShaders[0], values, place, distances, m_noTexture->m_texture, m_pointSampler, REPLACE, false, false, m_shadowMaps);
		m_list.Add(Command::END);
		place = m_viewport;
		place.X *= scale;
		place.Y *= scale;
		place.Width *= scale;
		place.Height *= scale;
		if (BeginPass() && found)
			DrawOnScreen(m_airShaders[1], values, place, distances, m_hiddenMap, m_pointSampler, OVER, true, m_key.m_wide != 0);
		ForgetBound();
	}
	void FillTile(float *tile, int map) const
	{
		float columns = (float)min(m_numMaps, (UINT)TILES_IN_ROW), rows = (float)((m_numMaps + TILES_IN_ROW - 1) / TILES_IN_ROW);
		tile[0] = map % TILES_IN_ROW / columns;
		tile[1] = map / TILES_IN_ROW / rows;
		tile[2] = 1 / columns;
		tile[3] = 1 / rows;
	}
	bool HasShadowMaps() const { return GetMapFormat() != SDL_GPU_TEXTUREFORMAT_INVALID && !m_noMaps; }
	bool HasShadowMap(UINT map) const { return (m_drawnMaps & 1u << map) != 0; }
	HRESULT BeginShadowMap(UINT map, UINT size, UINT count)
	{
		if (!m_shadowMaps || m_mapSize != size || m_numMaps != count)
		{
			EndPass();
			Free(m_shadowMaps);
			m_mapSize = size;
			m_numMaps = count;
			m_drawnMaps = 0;
			SDL_GPUTextureCreateInfo info = {};
			info.type = SDL_GPU_TEXTURETYPE_2D;
			info.format = GetMapFormat();
			info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
			info.width = min(count, (UINT)TILES_IN_ROW) * size;
			info.height = (count + TILES_IN_ROW - 1) / TILES_IN_ROW * size;
			info.layer_count_or_depth = info.num_levels = 1;
			m_shadowMaps = SDL_CreateGPUTexture(s_gpu, &info);
			if (!m_shadowMaps)
			{
				ShowError("no shadow maps");
				m_noMaps = true;
				return D3DERR_INVALIDCALL;
			}
			m_shadowVersion = ++s_lastVersion;
		}
		if (!m_mapSampler)
		{
			SDL_GPUSamplerCreateInfo info = {};
			info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
			info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
			m_sunSampler = SDL_CreateGPUSampler(s_gpu, &info);
			info.enable_compare = true;
			info.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
			m_mapSampler = SDL_CreateGPUSampler(s_gpu, &info);
		}
		if (!m_inShadowMap)
		{
			EndPass();
			m_viewportBefore = m_viewport;
		}
		m_inShadowMap = true;
		m_pipelineChanged = m_viewportChanged = true;
		m_viewport.X = map % TILES_IN_ROW * size;
		m_viewport.Y = map / TILES_IN_ROW * size;
		m_viewport.Width = m_viewport.Height = size;
		HRESULT result = ClearPart(D3DCLEAR_ZBUFFER, 0, 1);
		m_drawnMaps |= 1u << map;
		return result;
	}
	void EndShadowMaps()
	{
		if (!m_inShadowMap)
			return;
		EndPass();
		m_inShadowMap = false;
		m_viewport = m_viewportBefore;
		m_pipelineChanged = m_viewportChanged = true;
	}
	void SetShadowValues(const ShadowValues &wanted)
	{
		if (!m_shadowMaps)
			return;
		GpuShadowValues all = {};
		all.m_values = wanted;
		int scale = m_target == m_screen ? m_scale : 1, first = (int)wanted.m_sun[3];
		all.m_values.m_volume[2] = 1.0f / (m_viewport.Width * scale);
		all.m_values.m_volume[3] = 1.0f / (m_viewport.Height * scale);
		all.m_values.m_viewport[0] = (float)(m_viewport.X * scale);
		all.m_values.m_viewport[1] = (float)(m_viewport.Y * scale);
		SetArea(all.m_values.m_motionArea, m_viewport, 1);
		SetArea(all.m_values.m_beforeArea, m_wantedViewport, 1);
		if (!m_temporalWidth || m_noTemporal || !m_hasHistory || m_target != m_screen)
			all.m_values.m_screen[0] = 0.0f;
		for (int i = 0; i < 4 && m_temporalWidth; i++)
			all.m_values.m_beforeArea[i] /= i & 1 ? m_temporalHeight : m_temporalWidth;
		float columns = (float)min(m_numMaps, (UINT)TILES_IN_ROW), rows = (float)((m_numMaps + TILES_IN_ROW - 1) / TILES_IN_ROW);
		for (int i = 0; i < NUM_SHADOW_MAPS; i++)
			FillTile(all.m_tiles[i], first + i);
		all.m_point[0] = 1 / (columns * m_mapSize);
		all.m_point[1] = 1 / (rows * m_mapSize);
		m_list.AddData(Command::SHADOW_DATA, &all, sizeof(all));
	}
	// 16 bit numbers can be filtered on every card. These are never negative and at most 6
	static Uint16 GetHalf(float value)
	{
		Uint32 bits;
		memcpy(&bits, &value, 4);
		int exponent = (int)(bits >> 23 & 255) - 112;
		return exponent <= 0 ? 0 : (Uint16)(exponent << 10 | (bits >> 13 & 1023));
	}
	void SetSunMap(const float *values)
	{
		SDL_GPUTextureCreateInfo info = {};
		info.type = SDL_GPU_TEXTURETYPE_2D;
		info.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
		info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
		info.width = info.height = SUN_MAP_SIZE;
		info.layer_count_or_depth = info.num_levels = 1;
		Free(m_sunMap);
		m_sunMap = SDL_CreateGPUTexture(s_gpu, &info);
		if (!m_sunMap)
			return ShowError("no map of the sun");
		m_sunVersion = ++s_lastVersion;
		std::vector<Uint16> halves(SUN_MAP_SIZE * SUN_MAP_SIZE * 4);
		for (size_t i = 0; i < halves.size(); i++)
			halves[i] = GetHalf(values[i]);
		SDL_GPUTextureTransferInfo from = {};
		SDL_GPUTextureRegion to = {};
		from.transfer_buffer = s_uploader.Put(halves.data(), (Uint32)halves.size() * 2, from.offset);
		to.texture = m_sunMap;
		to.w = to.h = SUN_MAP_SIZE;
		to.d = 1;
		SDL_UploadToGPUTexture(s_uploader.GetPass(), &from, &to, false);
		s_uploader.Release(from.transfer_buffer);
	}

	static void CountTime(float time)
	{
		static std::vector<float> times;
		times.push_back(time);
		if (times.size() < 100)
			return;
		std::nth_element(times.begin(), times.begin() + 50, times.end());	// as in GlRenderer
		fprintf(stderr, "card, ms: all %.3f\n", times[50]);
		times.clear();
	}
	HRESULT Present(const RECT *, const RECT *, HWND, const RGNDATA *)
	{
		static Uint64 last;
		if (SDL_GetTicks() - last > 150)
			GpuTexture::UseAll();
		Resolve();
		static const bool isMeasured = IsReplay() && getenv("FLATOUT_STATS");
		Submit(isMeasured);
		s_cardClock.Take();
		// Before the window is touched: its next buffer may only be free when the screen has shown the last one
		if (IsPictureFinishedFirst())
			SDL_WaitForGPUIdle(s_gpu);
		PictureDrawn();
		SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(s_gpu);
		SDL_GPUTexture *window = NULL;
		Uint32 width, height;
		if (!s_gpuWindow)
		{
			width = m_noWindow->m_desc.Width;
			height = m_noWindow->m_desc.Height;
			window = m_noWindow->m_texture;
		}
		else if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, s_gpuWindow, &window, &width, &height))
			ShowError("window");
		if (window)
		{
			// As in GlRenderer: the game draws for a screen of 4 to 3, wider modes are shown as they are
			Uint32 from[2] = { m_parameters.BackBufferWidth, m_parameters.BackBufferHeight }, shape[2] = { 4, 3 };
			if (from[0] * 3 > from[1] * 4)
				shape[0] = from[0], shape[1] = from[1];
			SDL_GPUBlitInfo blit = {};
			blit.source.texture = (m_mixed ? m_mixed : m_screen)->m_texture;
			blit.source.w = from[0] * m_scale;
			blit.source.h = from[1] * m_scale;
			blit.destination.texture = window;
			blit.destination.w = min(width, height * shape[0] / shape[1]);
			blit.destination.h = min(height, width * shape[1] / shape[0]);
			blit.destination.x = (width - blit.destination.w) / 2;
			blit.destination.y = (height - blit.destination.h) / 2;
			blit.load_op = SDL_GPU_LOADOP_CLEAR;
			blit.clear_color.a = 1;
			blit.filter = SDL_GPU_FILTER_LINEAR;
			SDL_BlitGPUTexture(commands, &blit);
		}
		if (!s_gpuWindow)
		{
			// Also at most one picture behind
			SDL_GPUFence *shown = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
			if (m_shown)
			{
				SDL_WaitForGPUFences(s_gpu, true, &m_shown, 1);
				SDL_ReleaseGPUFence(s_gpu, m_shown);
			}
			m_shown = shown;
		}
		else if (!SDL_SubmitGPUCommandBuffer(commands))
			ShowError("picture");
		last = SDL_GetTicks();
		static const bool on = getenv("FLATOUT_STATS") != NULL;
		Counts &c = s_counts;
		if (++c.m_pictures == 100)
		{
			if (on)
				fprintf(stderr, "a picture: %.1f draws, %.1f pipelines, %.1f targets, %.2f buffers overwritten, %.2f pictures sent\n", c.m_draws * 0.01, c.m_pipelines * 0.01, c.m_passes * 0.01,
					c.m_overwritten * 0.01, c.m_uploads * 0.01);
			c = Counts();
		}
		return D3D_OK;
	}
	// With antialiasing the card has to mix the samples of every pixel before the picture can be scaled or read
	void Resolve()
	{
		EndPass();
		if (!m_mixed)
			return;
		if (m_screen->m_samples == SDL_GPU_SAMPLECOUNT_1)
			return m_list.Add(Command::COPY, m_screen->m_texture, m_parameters.BackBufferWidth * m_scale, m_parameters.BackBufferHeight * m_scale, 0, m_mixed->m_texture);
		SDL_GPUColorTargetInfo target = {};
		target.texture = m_screen->m_texture;
		target.load_op = SDL_GPU_LOADOP_LOAD;
		target.store_op = SDL_GPU_STOREOP_RESOLVE_AND_STORE;
		target.resolve_texture = m_mixed->m_texture;
		m_list.Add(Command::PASS, NULL, (Uint32)m_list.m_passes.size());
		m_list.m_passes.push_back({ target, {}, false, true });
		m_list.Add(Command::END);
	}
	HRESULT GetFrontBufferData(UINT, IDirect3DSurface9 *surface)
	{
		D3DSURFACE_DESC desc;
		D3DLOCKED_RECT locked;
		surface->GetDesc(&desc);
		if (desc.Width != m_parameters.BackBufferWidth || desc.Height != m_parameters.BackBufferHeight || desc.Format != D3DFMT_A8R8G8B8 || FAILED(surface->LockRect(&locked, NULL, 0)))
			return D3DERR_INVALIDCALL;
		Resolve();
		SDL_GPUCommandBuffer *commands = Finish();
		Uint32 size = desc.Width * desc.Height * 4;
		SDL_GPUTextureRegion from = {};
		SDL_GPUTextureTransferInfo to = {};
		from.texture = (m_mixed ? m_mixed : m_screen)->m_texture;
		GpuSurface *small = NULL;
		if (m_scale > 1 || m_wide)
		{
			small = new GpuSurface(desc.Width, desc.Height, m_parameters.BackBufferFormat, D3DUSAGE_RENDERTARGET);
			SDL_GPUBlitInfo blit = {};
			blit.source.texture = from.texture;
			blit.source.w = desc.Width * m_scale;
			blit.source.h = desc.Height * m_scale;
			blit.destination.texture = small->m_texture;
			blit.destination.w = desc.Width;
			blit.destination.h = desc.Height;
			blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
			blit.filter = SDL_GPU_FILTER_LINEAR;
			SDL_BlitGPUTexture(commands, &blit);
			from.texture = small->m_texture;
		}
		from.w = desc.Width;
		from.h = desc.Height;
		from.d = 1;
		to.transfer_buffer = Uploader::Make(size, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD);
		SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(commands);
		SDL_DownloadFromGPUTexture(pass, &from, &to);
		SDL_EndGPUCopyPass(pass);
		SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
		FreeOld();
		SDL_WaitForGPUFences(s_gpu, true, &fence, 1);
		SDL_ReleaseGPUFence(s_gpu, fence);
		const unsigned char *pixels = (const unsigned char *)SDL_MapGPUTransferBuffer(s_gpu, to.transfer_buffer, false);
		for (Uint32 i = 0; pixels && i < size; i++)
			((unsigned char *)locked.pBits)[i] = pixels[(i & 1) ? i : i ^ 2];	// red and blue change places
		SDL_UnmapGPUTransferBuffer(s_gpu, to.transfer_buffer);
		SDL_ReleaseGPUTransferBuffer(s_gpu, to.transfer_buffer);
		if (small)
			small->Release();
		surface->UnlockRect();
		return pixels ? D3D_OK : D3DERR_INVALIDCALL;
	}

	HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9 **texture, HANDLE *)
	{
		*texture = new GpuFlatTexture(width, height, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DCubeTexture9 **texture, HANDLE *)
	{
		*texture = new GpuCubeTexture(edge, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateVertexBuffer(UINT size, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9 **buffer, HANDLE *)
	{
		*buffer = new GpuVertexBuffer(size, SDL_GPU_BUFFERUSAGE_VERTEX);
		return D3D_OK;
	}
	HRESULT CreateIndexBuffer(UINT size, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9 **buffer, HANDLE *)
	{
		*buffer = new GpuIndexBuffer(size, SDL_GPU_BUFFERUSAGE_INDEX);
		return D3D_OK;
	}
	HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples, DWORD, BOOL, IDirect3DSurface9 **surface, HANDLE *)
	{
		*surface = new GpuSurface(width, height, format, D3DUSAGE_DEPTHSTENCIL, GetSamples(samples));
		return D3D_OK;
	}
	HRESULT CreateOffscreenPlainSurface(UINT width, UINT height, D3DFORMAT format, D3DPOOL pool, IDirect3DSurface9 **surface, HANDLE *)
	{
		*surface = new MemorySurface(width, height, format, 0, pool);
		return D3D_OK;
	}
	HRESULT UpdateTexture(IDirect3DBaseTexture9 *source, IDirect3DBaseTexture9 *destination)
	{
		if (!source || !destination || source->GetType() != destination->GetType())
			return D3DERR_INVALIDCALL;
		GetGpuTexture(destination)->m_levels.CopyFrom(GetGpuTexture(source)->m_levels);
		return D3D_OK;
	}

	HRESULT SetRenderTarget(DWORD, IDirect3DSurface9 *surface)
	{
		if (!surface)
			return D3DERR_INVALIDCALL;
		if (surface != m_target)
			EndPass();
		SetReference(m_target, surface);
		D3DSURFACE_DESC desc;
		surface->GetDesc(&desc);
		m_viewport.X = m_viewport.Y = 0;	// Direct3D does this as well
		m_viewport.Width = desc.Width;
		m_viewport.Height = desc.Height;
		m_viewport.MinZ = 0.0f;
		m_viewport.MaxZ = 1.0f;
		m_wantedViewport = m_viewport;
		m_viewportChanged = true;
		return D3D_OK;
	}
	HRESULT GetRenderTarget(DWORD, IDirect3DSurface9 **surface) { m_target->AddRef(); *surface = m_target; return D3D_OK; }
	HRESULT SetDepthStencilSurface(IDirect3DSurface9 *surface)
	{
		if (surface != m_depth)
			EndPass();
		SetReference(m_depth, surface);
		m_pipelineChanged = true;
		return D3D_OK;
	}
	HRESULT GetDepthStencilSurface(IDirect3DSurface9 **surface)
	{
		*surface = m_depth;
		if (!m_depth)
			return D3DERR_NOTFOUND;
		m_depth->AddRef();
		return D3D_OK;
	}
	HRESULT BeginScene() { return D3D_OK; }
	HRESULT EndScene() { return D3D_OK; }
	// Nothing in the game reads the stencil
	HRESULT Clear(DWORD, const RECT *, DWORD flags, D3DCOLOR color, float z, DWORD)
	{
		if (!m_depth)
			flags &= ~D3DCLEAR_ZBUFFER;
		if (!(flags & (D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER)))
			return D3D_OK;
		D3DSURFACE_DESC desc;
		m_target->GetDesc(&desc);
		if (!m_viewport.X && !m_viewport.Y && m_viewport.Width >= desc.Width && m_viewport.Height >= desc.Height)
		{
			EndPass();
			return BeginPass(flags, color, z) ? D3D_OK : D3DERR_INVALIDCALL;
		}
		return ClearPart(flags, color, z);
	}
	// Only the viewport, with a triangle around it
	HRESULT ClearPart(DWORD flags, D3DCOLOR color, float z)
	{
		if (!m_inPass && !BeginPass())
			return D3DERR_INVALIDCALL;
		float width = (float)m_viewport.Width * 2 + 2, height = (float)m_viewport.Height * 2 + 2;
		const float corners[3][4] = { { -1, -1, z, 1 }, { width, -1, z, 1 }, { -1, height, z, 1 } };
		void *data;
		m_clearVertices->Lock(0, 0, &data, D3DLOCK_DISCARD);
		for (int i = 0; i < 3; i++)
		{
			memcpy((char *)data + i * CLEAR_STRIDE, corners[i], 16);
			memcpy((char *)data + i * CLEAR_STRIDE + 16, &color, 4);
		}
		m_clearVertices->Use();
		PipelineKey key = {};
		const GpuPixelShader::Variant &pixel = m_clearShader->Get(0);
		key.m_vertex = (size_t)m_screenShader->m_shader;
		key.m_pixel = (size_t)pixel.m_shader;
		key.m_type = D3DPT_TRIANGLELIST;
		key.m_stride = CLEAR_STRIDE;
		key.m_inputs[INPUT_POSITION] = PackInput(D3DDECLTYPE_FLOAT4, 0);
		key.m_inputs[INPUT_COLOR] = PackInput(D3DDECLTYPE_D3DCOLOR, 16);
		key.m_cull = D3DCULL_NONE;
		key.m_depthTest = key.m_depthWrite = (flags & D3DCLEAR_ZBUFFER) != 0;
		key.m_depthFunction = D3DCMP_ALWAYS;
		key.m_samples = m_key.m_samples;
		key.m_hasDepth = m_key.m_hasDepth;
		key.m_mask = flags & D3DCLEAR_TARGET ? m_key.m_mask : 0;
		key.m_isShadowMap = m_key.m_isShadowMap;
		key.m_wide = m_key.m_wide;
		SDL_GPUGraphicsPipeline *pipeline = GetPipeline(key, m_screenShader->m_inputs);
		if (!pipeline)
			return D3DERR_INVALIDCALL;
		m_list.Add(Command::PIPELINE, pipeline);
		UseViewport();
		m_list.Add(Command::VERTICES, m_clearVertices->m_buffer, 0, 0, 0, m_noInput->m_buffer);
		const float vertexData[8] = { 1.0f / m_viewport.Width, 1.0f / m_viewport.Height };
		const float pixelData[1 + NUM_PIXEL_CONSTANTS][4] = {};
		m_list.AddData(Command::VERTEX_DATA, vertexData, sizeof(vertexData));
		m_list.AddData(Command::PIXEL_DATA, pixelData, sizeof(pixelData));
		m_list.Add(Command::DRAW, NULL, 0, 3);
		m_vertexPushed = m_pixelPushed = false;
		m_pipelineChanged = true;
		m_pipeline = NULL;
		m_boundVertices = 0;
		return D3D_OK;
	}

	bool HasRuts(UINT map) const { return m_ruts[map] != NULL; }
	void PutRuts(UINT map, int level, int x, int y, int size, const unsigned char *points)
	{
		SDL_GPUTextureTransferInfo from = {};
		SDL_GPUTextureRegion to = {};
		from.transfer_buffer = s_uploader.Put(points, size * size, from.offset);
		to.texture = m_ruts[map];
		to.mip_level = level;
		to.x = x;
		to.y = y;
		to.w = to.h = size;
		to.d = 1;
		SDL_UploadToGPUTexture(s_uploader.GetPass(), &from, &to, false);
		s_uploader.Release(from.transfer_buffer);
	}
	void SetRuts(UINT map, const RutTile *tiles, int count)
	{
		if (!m_rutSampler)
		{
			SDL_GPUSamplerCreateInfo info = {};		// repeats
			info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
			info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
			info.max_lod = 1000.0f;
			m_rutSampler = SDL_CreateGPUSampler(s_gpu, &info);
		}
		if (!m_ruts[map])
		{
			SDL_GPUTextureCreateInfo info = {};
			info.type = SDL_GPU_TEXTURETYPE_2D;
			info.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
			info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
			info.width = info.height = RUT_MAP;
			info.layer_count_or_depth = 1;
			info.num_levels = RUT_LEVELS;
			m_ruts[map] = SDL_CreateGPUTexture(s_gpu, &info);
			if (!m_ruts[map])
				return ShowError("no map of the ruts");
			const std::vector<unsigned char> nothing(RUT_MAP * RUT_MAP, RUT_GROUND);
			for (int i = 0; i < RUT_LEVELS; i++)
				PutRuts(map, i, 0, 0, RUT_MAP >> i, nothing.data());
		}
		for (int i = 0; i < count; i++)
			for (int level = 0, size = RUT_TILE; level < RUT_LEVELS; level++, size /= 2)
				PutRuts(map, level, tiles[i].m_x * size, tiles[i].m_y * size, size, tiles[i].m_levels[level]);
	}
	void UseRuts(UINT map) { m_usedRuts = map < MAX_RUT_MAPS && m_rutSampler ? m_ruts[map] : NULL; }
	void SetSurroundings(IDirect3DBaseTexture9 *texture)
	{
		m_surroundings = texture ? GetGpuTexture(texture) : NULL;
		m_pipelineChanged = true;
		if (!texture)
			return;
		m_surroundings->Use();
		if (!m_cubeSampler)
		{
			SDL_GPUSamplerCreateInfo info = {};
			info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
			info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
			info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
			info.max_lod = 1000.0f;
			m_cubeSampler = SDL_CreateGPUSampler(s_gpu, &info);
		}
		if (!m_cubeSampler || !m_surroundings->m_texture)
			m_surroundings = NULL;
	}
	void MakeSmallerLevels(IDirect3DBaseTexture9 *texture)
	{
		EndPass();
		GetGpuTexture(texture)->Use();
		m_list.Add(Command::SMALLER_LEVELS, GetGpuTexture(texture)->m_texture);
	}
	// m_viewport is where it really goes on the screen: with SetSceneSize a smaller part of what the game wants
	HRESULT SetViewport(const D3DVIEWPORT9 *viewport)
	{
		m_wantedViewport = m_viewport = *viewport;
		m_viewportChanged = true;
		if (m_sceneSize < 1.0f && m_target == m_screen)
		{
			m_viewport.X = (DWORD)(viewport->X * m_sceneSize + 0.5f);
			m_viewport.Y = (DWORD)(viewport->Y * m_sceneSize + 0.5f);
			m_viewport.Width = (DWORD)((viewport->X + viewport->Width) * m_sceneSize + 0.5f) - m_viewport.X;
			m_viewport.Height = (DWORD)((viewport->Y + viewport->Height) * m_sceneSize + 0.5f) - m_viewport.Y;
		}
		return D3D_OK;
	}
	HRESULT GetViewport(D3DVIEWPORT9 *viewport) { *viewport = m_wantedViewport; return D3D_OK; }
	void SetSceneSize(float size) { m_sceneSize = size; }
	// Vertices in pixels of the screen know nothing of the smaller part
	const D3DVIEWPORT9 &GetPixels() const { return m_onScreen && m_sceneSize < 1.0f ? m_wantedViewport : m_viewport; }
	HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value)
	{
		if (state >= NUM_RENDER_STATES)
			return D3DERR_INVALIDCALL;
		if (m_states[state] != value)
		{
			m_states[state] = value;
			m_pipelineChanged = true;
		}
		return D3D_OK;
	}
	HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value)
	{
		if (state >= NUM_RENDER_STATES)
			return D3DERR_INVALIDCALL;
		*value = m_states[state];
		return D3D_OK;
	}
	HRESULT SetTexture(DWORD stage, IDirect3DBaseTexture9 *texture)
	{
		if (stage >= NUM_SAMPLERS)
			return D3DERR_INVALIDCALL;
		SetReference(m_textures[stage], texture);
		return D3D_OK;
	}
	HRESULT SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value)
	{
		if (sampler >= NUM_SAMPLERS || type >= NUM_SAMPLER_STATES)
			return D3DERR_INVALIDCALL;
		if (m_samplerStates[sampler][type] != value)
		{
			m_samplerStates[sampler][type] = value;
			m_usedSamplers[sampler] = NULL;
		}
		return D3D_OK;
	}
	HRESULT GetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD *value)
	{
		if (sampler >= NUM_SAMPLERS || type >= NUM_SAMPLER_STATES)
			return D3DERR_INVALIDCALL;
		*value = m_samplerStates[sampler][type];
		return D3D_OK;
	}
	// The shaders do all of this
	HRESULT SetTransform(D3DTRANSFORMSTATETYPE, const D3DMATRIX *) { return D3D_OK; }
	HRESULT SetMaterial(const D3DMATERIAL9 *) { return D3D_OK; }
	HRESULT SetLight(DWORD, const D3DLIGHT9 *) { return D3D_OK; }
	HRESULT LightEnable(DWORD, BOOL) { return D3D_OK; }
	HRESULT SetTextureStageState(DWORD, D3DTEXTURESTAGESTATETYPE, DWORD) { return D3D_OK; }
	HRESULT SetFVF(DWORD) { return D3DERR_INVALIDCALL; }

	HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9 *elements, IDirect3DVertexDeclaration9 **declaration) { *declaration = new VertexDeclaration(elements); return D3D_OK; }
	HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9 *declaration)
	{
		if (m_declaration == declaration)
			return D3D_OK;
		SetReference(m_declaration, declaration);
		m_onScreen = false;
		memset(m_key.m_inputs, 0, sizeof(m_key.m_inputs));
		for (size_t i = 0; declaration && i < static_cast<VertexDeclaration *>(declaration)->m_elements.size(); i++)
		{
			const D3DVERTEXELEMENT9 &element = static_cast<VertexDeclaration *>(declaration)->m_elements[i];
			int input;
			switch (element.Usage)
			{
			case D3DDECLUSAGE_POSITIONT: m_onScreen = true;	// falls through
			case D3DDECLUSAGE_POSITION: input = INPUT_POSITION; break;
			case D3DDECLUSAGE_NORMAL: input = INPUT_NORMAL; break;
			case D3DDECLUSAGE_COLOR: input = INPUT_COLOR; break;
			case D3DDECLUSAGE_TEXCOORD: input = INPUT_TEXCOORD0 + element.UsageIndex; break;
			default: continue;
			}
			if (input < NUM_INPUTS)
				m_key.m_inputs[input] = PackInput(element.Type, element.Offset);
		}
		m_hasNormals = m_key.m_inputs[INPUT_NORMAL] != 0;
		FindNormals();
		m_pipelineChanged = true;
		return D3D_OK;
	}
	HRESULT CreateVertexShader(const ShaderCode &code, IDirect3DVertexShader9 **shader) { *shader = new GpuVertexShader(WriteSpirvVertexShader(code)); return D3D_OK; }
	HRESULT CreatePixelShader(const ShaderCode &code, IDirect3DPixelShader9 **shader) { *shader = new GpuPixelShader(code); return D3D_OK; }
	// An effect that goes takes its shaders with it. The game frees effects only together with the device
	HRESULT SetVertexShader(IDirect3DVertexShader9 *shader)
	{
		m_pipelineChanged |= m_vertexShader != shader;
		m_vertexShader = static_cast<GpuVertexShader *>(shader);
		return D3D_OK;
	}
	HRESULT SetPixelShader(IDirect3DPixelShader9 *shader)
	{
		m_pipelineChanged |= m_pixelShader != shader;
		m_pixelShader = static_cast<GpuPixelShader *>(shader);
		return D3D_OK;
	}
	HRESULT SetVertexShaderConstantF(UINT start, const float *data, UINT count)
	{
		if (start + count > NUM_VERTEX_CONSTANTS)
			return D3DERR_INVALIDCALL;
		memcpy(m_vertexData[1 + start], data, count * sizeof(m_vertexData[0]));
		m_vertexPushed = false;
		return D3D_OK;
	}
	HRESULT SetPixelShaderConstantF(UINT start, const float *data, UINT count)
	{
		if (start + count > NUM_PIXEL_CONSTANTS)
			return D3DERR_INVALIDCALL;
		// The versions 1.x only have numbers from -1 to 1
		for (UINT i = 0; i < count * 4; i++)
			m_pixelData[1 + start + i / 4][i % 4] = max(-1.0f, min(1.0f, data[i]));
		m_pixelPushed = false;
		return D3D_OK;
	}
	HRESULT SetStreamSource(UINT, IDirect3DVertexBuffer9 *buffer, UINT offset, UINT stride)
	{
		m_pipelineChanged |= m_key.m_stride != stride;
		if (m_streamOffset != offset)
			m_boundVertices = 0;
		SetReference(m_vertices, buffer);
		m_streamOffset = offset;
		m_key.m_stride = stride;
		FindNormals();
		return D3D_OK;
	}
	// Those that no declaration tells of, see normals.h
	void FindNormals()
	{
		if (m_hasNormals)
			return;
		UINT normals = m_vertices ? static_cast<GpuVertexBuffer *>(m_vertices)->m_normals : 0;
		DWORD input = normals ? PackInput(D3DDECLTYPE_FLOAT3, normals) : 0;
		m_pipelineChanged |= m_key.m_inputs[INPUT_NORMAL] != input;
		m_key.m_inputs[INPUT_NORMAL] = input;
	}
	HRESULT SetIndices(IDirect3DIndexBuffer9 *buffer) { SetReference(m_indices, buffer); return D3D_OK; }

	HRESULT DrawPrimitive(D3DPRIMITIVETYPE type, UINT start, UINT count)
	{
		if (!count || !Prepare(type))
			return D3DERR_INVALIDCALL;
		m_list.Add(Command::DRAW, NULL, start, GetNumVertices(type, count));
		return D3D_OK;
	}
	HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, INT base, UINT, UINT, UINT start, UINT count)
	{
		if (!count || !m_indices)
			return D3DERR_INVALIDCALL;
		GpuIndexBuffer *indices = static_cast<GpuIndexBuffer *>(m_indices);
		indices->Use();
		if (!Prepare(type))
			return D3DERR_INVALIDCALL;
		if (m_boundIndices != indices->m_version)
		{
			m_list.Add(Command::INDICES, indices->m_buffer);
			m_boundIndices = indices->m_version;
		}
		m_list.Add(Command::DRAW_INDEXED, NULL, start, GetNumVertices(type, count), base);
		return D3D_OK;
	}
	static UINT GetNumVertices(D3DPRIMITIVETYPE type, UINT count)
	{
		switch (type)
		{
		case D3DPT_LINELIST: return count * 2;
		case D3DPT_LINESTRIP: return count + 1;
		case D3DPT_TRIANGLELIST: return count * 3;
		case D3DPT_TRIANGLESTRIP: return count + 2;
		default: return count;
		}
	}

	static DWORD PackInput(DWORD type, DWORD offset) { return 1u << 31 | type << 16 | offset; }
	// inputs: a bit for each that the shader reads
	// NULL: a thread makes it. That takes 3 to 50 ms the first time, and in the middle of a race a thing that is missing in a few pictures is better than a stop
	SDL_GPUGraphicsPipeline *GetPipeline(const PipelineKey &key, unsigned int inputs, bool canWait = false)
	{
		auto found = m_pipelines.find(key);
		if (found != m_pipelines.end())
			return found->second;
		if (canWait && m_numRacePictures > CALM_START && !IsReplay())
		{
			m_pipelines[key] = NULL;
			s_maker.Add([this, key, inputs] { return MakePipeline(key, inputs); }, [this, key](SDL_GPUGraphicsPipeline *made) { m_pipelines[key] = made; });
			return NULL;
		}
		return m_pipelines[key] = MakePipeline(key, inputs);
	}
	static SDL_GPUGraphicsPipeline *MakePipeline(const PipelineKey &key, unsigned int inputs)
	{
		static const SDL_GPUCompareOp functions[] = { SDL_GPU_COMPAREOP_ALWAYS, SDL_GPU_COMPAREOP_NEVER, SDL_GPU_COMPAREOP_LESS, SDL_GPU_COMPAREOP_EQUAL, SDL_GPU_COMPAREOP_LESS_OR_EQUAL,
			SDL_GPU_COMPAREOP_GREATER, SDL_GPU_COMPAREOP_NOT_EQUAL, SDL_GPU_COMPAREOP_GREATER_OR_EQUAL, SDL_GPU_COMPAREOP_ALWAYS };
		static const SDL_GPUBlendFactor blends[] = { SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ZERO, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_SRC_COLOR,
			SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR, SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_GPU_BLENDFACTOR_DST_ALPHA,
			SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA, SDL_GPU_BLENDFACTOR_DST_COLOR, SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR };
		static const SDL_GPUPrimitiveType types[] = { SDL_GPU_PRIMITIVETYPE_POINTLIST, SDL_GPU_PRIMITIVETYPE_POINTLIST, SDL_GPU_PRIMITIVETYPE_LINELIST, SDL_GPU_PRIMITIVETYPE_LINESTRIP,
			SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP };
		static const SDL_GPUVertexElementFormat formats[] = { SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
			SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM };
		SDL_GPUGraphicsPipeline *pipeline = NULL;
		if (!key.m_type || key.m_type >= SDL_arraysize(types))	// a fan, which the game does not have
			return NULL;

		SDL_GPUGraphicsPipelineCreateInfo info = {};
		info.vertex_shader = (SDL_GPUShader *)(size_t)key.m_vertex;
		info.fragment_shader = (SDL_GPUShader *)(size_t)key.m_pixel;
		info.primitive_type = types[key.m_type];
		SDL_GPUVertexBufferDescription buffers[2] = { { 0, key.m_stride, SDL_GPU_VERTEXINPUTRATE_VERTEX, 0 }, { 1, 16, SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0 } };
		SDL_GPUVertexAttribute attributes[NUM_INPUTS];
		Uint32 numAttributes = 0;
		for (Uint32 i = 0; i < NUM_INPUTS; i++)
		{
			if (!(inputs & 1u << i))
				continue;
			DWORD input = key.m_inputs[i], type = input >> 16 & 255;
			SDL_GPUVertexAttribute &attribute = attributes[numAttributes++];
			attribute.location = i;
			attribute.buffer_slot = !input;
			attribute.format = input && type < SDL_arraysize(formats) ? formats[type] : SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
			attribute.offset = input & 0xFFFF;
		}
		info.vertex_input_state.vertex_buffer_descriptions = buffers;
		info.vertex_input_state.num_vertex_buffers = inputs ? 2 : 0;
		info.vertex_input_state.vertex_attributes = attributes;
		info.vertex_input_state.num_vertex_attributes = numAttributes;

		float bias, slope;
		memcpy(&bias, &key.m_bias, 4);
		memcpy(&slope, &key.m_slope, 4);
		info.rasterizer_state.cull_mode = key.m_cull == D3DCULL_NONE ? SDL_GPU_CULLMODE_NONE : key.m_cull == D3DCULL_CW ? SDL_GPU_CULLMODE_FRONT : SDL_GPU_CULLMODE_BACK;
		info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_CLOCKWISE;
		info.rasterizer_state.enable_depth_bias = bias != 0.0f || slope != 0.0f;
		info.rasterizer_state.depth_bias_constant_factor = bias * 16777216.0f;
		info.rasterizer_state.depth_bias_slope_factor = slope;
		info.rasterizer_state.enable_depth_clip = true;
		info.multisample_state.sample_count = (SDL_GPUSampleCount)key.m_samples;
		info.depth_stencil_state.enable_depth_test = key.m_depthTest != 0;
		info.depth_stencil_state.enable_depth_write = key.m_depthTest && key.m_depthWrite;
		info.depth_stencil_state.compare_op = functions[key.m_depthFunction <= 8 ? key.m_depthFunction : 0];

		SDL_GPUColorTargetDescription target = {};
		target.format = GetColorFormat(key.m_wide != 0);
		SDL_GPUColorTargetBlendState &blend = target.blend_state;
		blend.enable_blend = key.m_blend != 0;
		blend.src_color_blendfactor = blend.src_alpha_blendfactor = blends[key.m_source < SDL_arraysize(blends) ? key.m_source : 0];
		blend.dst_color_blendfactor = blend.dst_alpha_blendfactor = blends[key.m_destination < SDL_arraysize(blends) ? key.m_destination : 0];
		blend.color_blend_op = blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
		blend.enable_color_write_mask = true;
		blend.color_write_mask = (SDL_GPUColorComponentFlags)key.m_mask;
		info.target_info.color_target_descriptions = &target;
		info.target_info.num_color_targets = !key.m_isShadowMap;
		info.target_info.has_depth_stencil_target = key.m_hasDepth != 0;
		info.target_info.depth_stencil_format = key.m_isShadowMap ? GetMapFormat() : GetDepthFormat();
		const Uint64 begun = SDL_GetTicksNS();
		pipeline = info.vertex_shader && info.fragment_shader ? SDL_CreateGPUGraphicsPipeline(s_gpu, &info) : NULL;
		static const bool isWritten = getenv("FLATOUT_STATS") != NULL;
		if (isWritten && SDL_GetTicksNS() - begun > 2000000)
			fprintf(stderr, "pipeline made in %.1f ms, clock %u\n", (SDL_GetTicksNS() - begun) * 1e-6, GetClock());
		if (!pipeline)
			ShowError("pipeline");
		return pipeline;
	}
	SDL_GPUSampler *GetSampler(const DWORD (&states)[NUM_SAMPLER_STATES])
	{
		std::vector<DWORD> key = { states[D3DSAMP_ADDRESSU], states[D3DSAMP_ADDRESSV], states[D3DSAMP_ADDRESSW], states[D3DSAMP_MINFILTER], states[D3DSAMP_MAGFILTER],
			states[D3DSAMP_MIPFILTER], states[D3DSAMP_MAXANISOTROPY],
			(DWORD)(int)(GetDrawnSize() * 256.0f) };
		SDL_GPUSampler *&sampler = m_samplers[key];
		if (sampler)
			return sampler;
		static const SDL_GPUSamplerAddressMode addresses[] = { SDL_GPU_SAMPLERADDRESSMODE_REPEAT, SDL_GPU_SAMPLERADDRESSMODE_REPEAT, SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT,
			SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE };
		SDL_GPUSamplerCreateInfo info = {};
		info.address_mode_u = addresses[states[D3DSAMP_ADDRESSU] & 3];
		info.address_mode_v = addresses[states[D3DSAMP_ADDRESSV] & 3];
		info.address_mode_w = addresses[states[D3DSAMP_ADDRESSW] & 3];
		info.min_filter = states[D3DSAMP_MINFILTER] >= D3DTEXF_LINEAR ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
		info.mag_filter = states[D3DSAMP_MAGFILTER] >= D3DTEXF_LINEAR ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
		info.mipmap_mode = states[D3DSAMP_MIPFILTER] >= D3DTEXF_LINEAR ? SDL_GPU_SAMPLERMIPMAPMODE_LINEAR : SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
		info.max_lod = states[D3DSAMP_MIPFILTER] == D3DTEXF_NONE ? 0.25f : 1000.0f;	// the largest level alone, but still with both filters
		info.enable_anisotropy = states[D3DSAMP_MINFILTER] == D3DTEXF_ANISOTROPIC && states[D3DSAMP_MAXANISOTROPY] > 1;
		info.mip_lod_bias = m_wide && (GetPortOption(OPTION_CALM) > 0.0f || GetDrawnSize() < 1.0f) ? GetCalmLevels(GetDrawnSize()) : 0.0f;
		info.max_anisotropy = (float)min(states[D3DSAMP_MAXANISOTROPY], (DWORD)16);
		sampler = SDL_CreateGPUSampler(s_gpu, &info);
		if (!sampler)
			ShowError("sampler");
		return sampler;
	}

	void UseViewport()
	{
		D3DVIEWPORT9 place = m_viewport;
		if (m_target == m_screen && !m_inShadowMap)
		{
			place.X *= m_scale;
			place.Y *= m_scale;
			place.Width *= m_scale;
			place.Height *= m_scale;
		}
		m_list.AddData(Command::VIEWPORT, &place, sizeof(place));
		m_viewportChanged = false;
	}

	// Everything that has to be there before a call that draws
	bool Prepare(D3DPRIMITIVETYPE type)
	{
		if (!m_vertices || !m_declaration || !m_vertexShader || !m_pixelShader)
			return false;
		s_counts.m_draws++;
		unsigned int cubes = 0;
		GpuTexture *textures[NUM_SAMPLERS];
		for (int i = 0; i < NUM_SAMPLERS; i++)
		{
			textures[i] = GetGpuTexture(m_textures[i]);
			if (!textures[i])
				textures[i] = m_noTexture;
			textures[i]->Use();
			if (!textures[i]->m_texture)
				textures[i] = m_noTexture;
			cubes |= textures[i]->m_cube ? 1u << i : 0;
		}
		GpuVertexBuffer *vertices = static_cast<GpuVertexBuffer *>(m_vertices);
		vertices->Use();
		if (!m_inPass && !BeginPass())
			return false;

		GpuVertexShader *vertexShader = m_onScreen ? m_screenShader : m_vertexShader;
		const DWORD shadows = m_states[D3DRS_PORT_SHADOWS];
		int material = 0;
		GpuTexture *maps = m_noTexture;
		if (s_materials && !m_inShadowMap && shadows && shadows < SHADOWS_EDGES)
		{
			const IDirect3DBaseTexture9 *surface = m_textures[GetMaterialTexture((int)shadows)];
			material = 1 + (surface ? surface->m_material : 0);
			if (surface && surface->m_maps)
			{
				maps = GetGpuTexture(surface->m_maps);
				maps->Use();
				if (!maps->m_texture)
					maps = m_noTexture;
			}
		}
		if (m_pipelineChanged || m_key.m_type != (DWORD)type || m_cubes != cubes || m_material != material)
		{
			int function = m_states[D3DRS_ALPHATESTENABLE] ? min(m_states[D3DRS_ALPHAFUNC], (DWORD)D3DCMP_ALWAYS) : (int)D3DCMP_ALWAYS;
			int reference = m_states[D3DRS_ALPHAREF] & 255, receiver = m_shadowMaps && m_sunMap ? (int)m_states[D3DRS_PORT_SHADOWS] : (int)SHADOWS_NONE;
			if (HasSoftEdges(m_states[D3DRS_PORT_SHADOWS]))
				receiver = m_depthMap ? (int)m_states[D3DRS_PORT_SHADOWS] : (int)SHADOWS_NONE;
			if (m_inShadowMap)
			{
				// As in GlRenderer: with holes where the texture has them
				bool holes = m_states[D3DRS_ALPHABLENDENABLE] || function != D3DCMP_ALWAYS;
				receiver = m_states[D3DRS_PORT_SHADOWS] == SHADOWS_SOFT ? SHADOWS_SOFT : SHADOWS_NONE;
				function = holes && !receiver ? D3DCMP_GREATEREQUAL : D3DCMP_ALWAYS;
				reference = 128;
			}
			const GpuPixelShader::Variant &pixel = m_pixelShader->Get(cubes, function, function == D3DCMP_ALWAYS ? 0 : reference, receiver, material, m_surroundings != NULL);
			m_cubes = cubes;
			m_material = material;
			m_numSamplers = pixel.m_numSamplers;
			m_key.m_vertex = (size_t)vertexShader->m_shader;
			m_key.m_pixel = (size_t)pixel.m_shader;
			m_key.m_type = type;
			m_key.m_cull = m_states[D3DRS_CULLMODE];
			m_key.m_bias = m_states[D3DRS_DEPTHBIAS];
			m_key.m_slope = m_states[D3DRS_SLOPESCALEDEPTHBIAS];
			m_key.m_depthTest = m_states[D3DRS_ZENABLE] && m_depth;
			m_key.m_depthWrite = m_states[D3DRS_ZWRITEENABLE] != 0;
			m_key.m_depthFunction = m_states[D3DRS_ZFUNC];
			m_key.m_blend = m_states[D3DRS_ALPHABLENDENABLE] != 0;
			m_key.m_source = m_key.m_blend ? m_states[D3DRS_SRCBLEND] : (DWORD)D3DBLEND_ONE;
			m_key.m_destination = m_key.m_blend ? m_states[D3DRS_DESTBLEND] : (DWORD)D3DBLEND_ZERO;
			if (m_inShadowMap)
			{
				const float slope = m_inDepthMap ? 0.0f : 2.0f;
				if (!m_inDepthMap)
					m_key.m_cull = D3DCULL_NONE;
				m_key.m_bias = m_key.m_blend = 0;
				memcpy(&m_key.m_slope, &slope, 4);
				m_key.m_depthTest = m_key.m_depthWrite = 1;
				m_key.m_depthFunction = D3DCMP_LESSEQUAL;
				m_key.m_source = D3DBLEND_ONE;
				m_key.m_destination = D3DBLEND_ZERO;
			}
			if (m_inMotion)
			{
				m_key.m_pixel = (size_t)m_temporalShaders[m_motionHoles ? TEMPORAL_HOLES : TEMPORAL_OBJECT];
				m_numSamplers = SHADOW_SAMPLER + 1;
			}
			PipelineKey key = m_key;
			if (!m_inMotion)
				key.m_mask &= m_states[D3DRS_COLORWRITEENABLE];
			SDL_GPUGraphicsPipeline *pipeline = GetPipeline(key, vertexShader->m_inputs, !m_inShadowMap);
			if (!pipeline)
				return false;
			if (m_pipeline != pipeline)
			{
				m_list.Add(Command::PIPELINE, pipeline);
				s_counts.m_pipelines++;
			}
			m_pipeline = pipeline;
			m_pipelineChanged = false;
		}
		if (m_viewportChanged)
			UseViewport();
		const float pixel[2] = { 1.0f / GetPixels().Width, 1.0f / GetPixels().Height };
		if (memcmp(m_vertexData[0], pixel, sizeof(pixel)))
		{
			memcpy(m_vertexData[0], pixel, sizeof(pixel));
			m_vertexPushed = false;
		}
		if (m_boundVertices != vertices->m_version)
		{
			m_list.Add(Command::VERTICES, vertices->m_buffer, m_streamOffset, 0, 0, m_noInput->m_buffer);
			m_boundVertices = vertices->m_version;
		}
		if (m_numSamplers == SHADOW_SAMPLER + 1)		// SHADOWS_EDGES
		{
			m_list.Add(Command::TEXTURE, m_depthMap, SHADOW_SAMPLER, 0, 0, m_pointSampler);
			m_boundTextures[SHADOW_SAMPLER] = 0;
		}
		else if (m_numSamplers > SHADOW_SAMPLER && (m_boundTextures[SHADOW_SAMPLER] != m_shadowVersion || m_boundTextures[SHADOW_SAMPLER + 1] != m_sunVersion))
		{
			m_list.Add(Command::TEXTURE, m_shadowMaps, SHADOW_SAMPLER, 0, 0, m_mapSampler);
			m_list.Add(Command::TEXTURE, m_sunMap, SHADOW_SAMPLER + 1, 0, 0, m_sunSampler);
			m_boundTextures[SHADOW_SAMPLER] = m_shadowVersion;
			m_boundTextures[SHADOW_SAMPLER + 1] = m_sunVersion;
		}
		if (m_numSamplers > SURROUNDINGS_SAMPLER && m_boundTextures[SURROUNDINGS_SAMPLER] != m_surroundings->m_version)
		{
			m_list.Add(Command::TEXTURE, m_surroundings->m_texture, SURROUNDINGS_SAMPLER, 0, 0, m_cubeSampler);
			m_boundTextures[SURROUNDINGS_SAMPLER] = m_surroundings->m_version;
		}
		if (m_numSamplers > SCREEN_SAMPLER && !m_boundTextures[SCREEN_SAMPLER])
		{
			const bool isThere = m_temporalWidth && !m_noTemporal;
			m_list.Add(Command::TEXTURE, isThere ? m_temporalMaps[MAP_MOTION] : m_noTexture->m_texture, SCREEN_SAMPLER, 0, 0, isThere ? m_glowSampler : m_sunSampler);
			m_list.Add(Command::TEXTURE, isThere ? m_temporalMaps[MAP_HISTORY + m_history] : m_noTexture->m_texture, SCREEN_SAMPLER + 1, 0, 0, isThere ? m_glowSampler : m_sunSampler);
			m_boundTextures[SCREEN_SAMPLER] = 1;
		}
		if (m_numSamplers > DEPTH_SAMPLER && shadows == SHADOWS_GROUND)
			m_list.Add(Command::TEXTURE, m_usedRuts ? m_usedRuts : m_noTexture->m_texture, DEPTH_SAMPLER, 0, 0, m_usedRuts ? m_rutSampler : m_sunSampler);
		else if (m_numSamplers > DEPTH_SAMPLER)
			m_list.Add(Command::TEXTURE, m_depthMap ? m_depthMap : m_noTexture->m_texture, DEPTH_SAMPLER, 0, 0, m_depthMap ? m_pointSampler : m_sunSampler);
		for (int i = 0; i < min(m_numSamplers, (int)NUM_SAMPLERS); i++)
		{
			SDL_GPUSampler *&sampler = m_usedSamplers[i];
			if (sampler && m_boundTextures[i] == textures[i]->m_version && m_boundSamplers[i] == sampler)
				continue;
			if (!sampler)
				sampler = GetSampler(m_samplerStates[i]);
			m_list.Add(Command::TEXTURE, textures[i]->m_texture, i, 0, 0, sampler);
			m_boundTextures[i] = textures[i]->m_version;
			m_boundSamplers[i] = sampler;
		}
		if (m_numSamplers > MAPS_SAMPLER)
		{
			SDL_GPUSampler *sampler = m_usedSamplers[GetMaterialTexture((int)shadows)];		// repeats and is filtered as the texture that it belongs to
			if (m_boundTextures[MAPS_SAMPLER] != maps->m_version || (maps != m_noTexture && m_mapsSampler != sampler))
			{
				m_list.Add(Command::TEXTURE, maps->m_texture, MAPS_SAMPLER, 0, 0, sampler);
				m_boundTextures[MAPS_SAMPLER] = maps->m_version;
				m_mapsSampler = sampler;
			}
		}
		int numConstants = vertexShader->m_numConstants;
		if (!m_vertexPushed || m_numPushed < numConstants)
		{
			m_list.AddData(Command::VERTEX_DATA, m_vertexData, (1 + numConstants) * 16);
			m_vertexPushed = true;
			m_numPushed = numConstants;
		}
		if (!m_pixelPushed)
		{
			m_list.AddData(Command::PIXEL_DATA, m_pixelData, sizeof(m_pixelData));
			m_pixelPushed = true;
		}
		return true;
	}

	D3DPRESENT_PARAMETERS m_parameters;
	CommandList m_list;
	bool m_inPass = false;
	SDL_GPUFence *m_shown = NULL;		// only without a window
	GpuSurface *m_screen = NULL, *m_mixed = NULL, *m_noWindow = NULL;
	int m_scale = 1;
	float m_sceneSize = 1.0f;
	D3DVIEWPORT9 m_wantedViewport = {};
	IDirect3DSurface9 *m_target = NULL, *m_depth = NULL;
	D3DVIEWPORT9 m_viewport = {};
	DWORD m_states[NUM_RENDER_STATES] = {}, m_samplerStates[NUM_SAMPLERS][NUM_SAMPLER_STATES] = {};
	IDirect3DBaseTexture9 *m_textures[NUM_SAMPLERS] = {};
	IDirect3DVertexBuffer9 *m_vertices = NULL;
	IDirect3DIndexBuffer9 *m_indices = NULL;
	IDirect3DVertexDeclaration9 *m_declaration = NULL;
	UINT m_streamOffset = 0;
	GpuVertexShader *m_vertexShader = NULL, *m_screenShader;	// the second for positions that are on the screen already
	GpuPixelShader *m_pixelShader = NULL, *m_clearShader;
	GpuVertexBuffer *m_noInput, *m_clearVertices;
	GpuFlatTexture *m_noTexture;
	float m_vertexData[1 + NUM_VERTEX_CONSTANTS][4] = {}, m_pixelData[1 + NUM_PIXEL_CONSTANTS][4] = {};		// the first line is for SpirvShader
	std::map<PipelineKey, SDL_GPUGraphicsPipeline *> m_pipelines;
	std::map<std::vector<DWORD>, SDL_GPUSampler *> m_samplers;

	SDL_GPUTexture *m_shadowMaps = NULL, *m_sunMap = NULL, *m_ruts[MAX_RUT_MAPS] = {}, *m_usedRuts = NULL;
	SDL_GPUSampler *m_rutSampler = NULL;
	SDL_GPUSampler *m_mapSampler = NULL, *m_sunSampler = NULL, *m_cubeSampler = NULL;
	unsigned int m_shadowVersion = 0, m_sunVersion = 0, m_drawnMaps = 0, m_mapSize = 0, m_numMaps = 0;
	bool m_inShadowMap = false, m_noMaps = false;
	SDL_GPUTexture *m_depthMap = NULL, *m_hiddenMap = NULL;
	SDL_GPUSampler *m_pointSampler = NULL;
	SDL_GPUShader *m_occlusionShaders[3] = {};		// of the vertices, then what finds it and what uses it
	UINT m_depthWidth = 0, m_depthHeight = 0;
	bool m_inDepthMap = false, m_noDepthMap = false, m_wide = false;
	SDL_GPUTexture *m_glowMaps[NUM_GLOW_LEVELS] = {};
	SDL_GPUSampler *m_glowSampler = NULL;
	SDL_GPUShader *m_glowShaders[4] = {}, *m_airShaders[2] = {}, *m_temporalShaders[NUM_TEMPORAL_SHADERS] = {};
	SDL_GPUTexture *m_temporalMaps[NUM_TEMPORAL_MAPS] = {}, *m_motionDepth = NULL;
	UINT m_temporalWidth = 0, m_temporalHeight = 0;
	enum { CALM_START = 30 };
	bool m_hasRace = false;		// in this picture
	int m_numRacePictures = 0;	// one after the other
	float m_shownSize = 1.0f;
	int m_history = 0;		// which of the two is new
	bool m_hasHistory = false, m_inMotion = false, m_motionHoles = false, m_noTemporal = false;
	int m_glowWidth = 0, m_glowHeight = 0;
	D3DVIEWPORT9 m_viewportBefore = {};

	// What is bound
	PipelineKey m_key = {};
	SDL_GPUGraphicsPipeline *m_pipeline = NULL;
	bool m_pipelineChanged = true, m_viewportChanged = true, m_vertexPushed = false, m_pixelPushed = false;
	bool m_onScreen = false;
	int m_numPushed = 0, m_numSamplers = 0;
	bool m_hasNormals = false;		// the declaration tells of them
	unsigned int m_cubes = 0, m_boundVertices = 0, m_boundIndices = 0, m_boundTextures[SCREEN_SAMPLER + 1] = {};
	int m_material = 0;
	GpuTexture *m_surroundings = NULL;
	SDL_GPUSampler *m_mapsSampler = NULL;
	SDL_GPUSampler *m_usedSamplers[NUM_SAMPLERS] = {}, *m_boundSamplers[NUM_SAMPLERS] = {};		// for the states of the game, and what is bound
};
}

bool OpenGpuWindow(SDL_Window *window)
{
	SDL_PropertiesID wanted = SDL_CreateProperties();
	SDL_SetBooleanProperty(wanted, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
	SDL_SetBooleanProperty(wanted, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, getenv("FLATOUT_GPU_DEBUG") != NULL);
	SDL_SetStringProperty(wanted, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "vulkan");
#ifdef SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN
	// Not on every card, and not needed
	SDL_SetBooleanProperty(wanted, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN, false);
	SDL_SetBooleanProperty(wanted, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
	SDL_SetBooleanProperty(wanted, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN, false);
#endif
	s_gpu = SDL_CreateGPUDeviceWithProperties(wanted);
	SDL_DestroyProperties(wanted);
	const char *driver = SDL_GetCurrentVideoDriver();
	bool claimed = s_gpu && SDL_ClaimWindowForGPUDevice(s_gpu, window);
	if (!claimed && (!s_gpu || !driver || strcmp(driver, "offscreen")))
	{
		fprintf(stderr, "no Vulkan, so OpenGL: %s\n", SDL_GetError());
		if (s_gpu)
			SDL_DestroyGPUDevice(s_gpu);
		s_gpu = NULL;
		return false;
	}
	s_gpuWindow = claimed ? window : NULL;
	return true;
}
bool SetGpuVsync(bool wanted)
{
	if (!s_gpuWindow)
		return false;
	SDL_SetGPUAllowedFramesInFlight(s_gpu, 1);	// the card is at most one picture behind
	if (!wanted)
	{
		static const SDL_GPUPresentMode modes[] = { SDL_GPU_PRESENTMODE_IMMEDIATE, SDL_GPU_PRESENTMODE_MAILBOX };
		for (SDL_GPUPresentMode mode : modes)
		{
			if (SDL_WindowSupportsGPUPresentMode(s_gpu, s_gpuWindow, mode) && SDL_SetGPUSwapchainParameters(s_gpu, s_gpuWindow, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode))
				return false;
		}
	}
	return true;
}
void CloseGpuWindow()
{
	if (!s_gpu)
		return;
	SDL_WaitForGPUIdle(s_gpu);
	if (s_gpuWindow)
		SDL_ReleaseWindowFromGPUDevice(s_gpu, s_gpuWindow);
	SDL_DestroyGPUDevice(s_gpu);
	s_gpu = NULL;
	s_gpuWindow = NULL;
}
IDirect3DDevice9 *CreateGpuDevice(const D3DPRESENT_PARAMETERS &parameters)
{
	return s_opened ? NULL : new GpuDevice(parameters);
}
