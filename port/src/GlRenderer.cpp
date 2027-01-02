// The renderer with OpenGL 3.3, or 3.1 with samplers. With 4.6 it draws the same in fewer calls (Collector). The game draws into a picture of its own size, which is then scaled to the window.
//
// Only what OpenGL ES 3.0 has as well is used, but for the anisotropic filter and the compressed textures, which are extensions there.
#include <algorithm>
#include <map>
#include <stdio.h>
#include <string>
#include <type_traits>
#include <vector>
#include "DrawnSize.h"
#include "GlShader.h"
#include "Pictures.h"
#include "Resources.h"
#include "shadows.h"
#include "ruts.h"
#include "Surfaces.h"
#include "air.h"
#include "occlusion.h"
#include "OcclusionShaders.h"
#include "glow.h"
#include "GlowShaders.h"
#include "temporal.h"
#include "AirShaders.h"
#include "TemporalShaders.h"
#undef APIENTRY
#include <SDL3/SDL_opengl.h>

#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif

#define GL_FUNCTIONS(F) \
	F(PFNGLACTIVETEXTUREPROC, ActiveTexture) F(PFNGLCOMPRESSEDTEXIMAGE2DPROC, CompressedTexImage2D) F(PFNGLGENBUFFERSPROC, GenBuffers) \
	F(PFNGLDELETEBUFFERSPROC, DeleteBuffers) F(PFNGLBINDBUFFERPROC, BindBuffer) F(PFNGLBUFFERDATAPROC, BufferData) F(PFNGLBUFFERSUBDATAPROC, BufferSubData) \
	F(PFNGLMAPBUFFERRANGEPROC, MapBufferRange) F(PFNGLUNMAPBUFFERPROC, UnmapBuffer) \
	F(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) F(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) F(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) \
	F(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) F(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) \
	F(PFNGLDISABLEVERTEXATTRIBARRAYPROC, DisableVertexAttribArray) F(PFNGLVERTEXATTRIB4FPROC, VertexAttrib4f) \
	F(PFNGLCREATESHADERPROC, CreateShader) F(PFNGLSHADERSOURCEPROC, ShaderSource) F(PFNGLCOMPILESHADERPROC, CompileShader) F(PFNGLGETSHADERIVPROC, GetShaderiv) \
	F(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) F(PFNGLDELETESHADERPROC, DeleteShader) F(PFNGLCREATEPROGRAMPROC, CreateProgram) \
	F(PFNGLATTACHSHADERPROC, AttachShader) F(PFNGLBINDATTRIBLOCATIONPROC, BindAttribLocation) F(PFNGLLINKPROGRAMPROC, LinkProgram) \
	F(PFNGLGETPROGRAMIVPROC, GetProgramiv) F(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) F(PFNGLUSEPROGRAMPROC, UseProgram) \
	F(PFNGLDELETEPROGRAMPROC, DeleteProgram) F(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) F(PFNGLUNIFORM1IPROC, Uniform1i) \
	F(PFNGLUNIFORM1FPROC, Uniform1f) F(PFNGLUNIFORM2FPROC, Uniform2f) F(PFNGLUNIFORM4FVPROC, Uniform4fv) \
	F(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) F(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) F(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
	F(PFNGLGENERATEMIPMAPPROC, GenerateMipmap) F(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) F(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) \
	F(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) F(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) F(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) \
	F(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers) F(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) F(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, RenderbufferStorageMultisample) \
	F(PFNGLGENSAMPLERSPROC, GenSamplers) F(PFNGLDELETESAMPLERSPROC, DeleteSamplers) F(PFNGLBINDSAMPLERPROC, BindSampler) \
	F(PFNGLSAMPLERPARAMETERIPROC, SamplerParameteri) F(PFNGLSAMPLERPARAMETERFPROC, SamplerParameterf) F(PFNGLCLEARDEPTHFPROC, ClearDepthf) \
	F(PFNGLTEXIMAGE3DPROC, TexImage3D) F(PFNGLFRAMEBUFFERTEXTURELAYERPROC, FramebufferTextureLayer) F(PFNGLDRAWBUFFERSPROC, DrawBuffers) \
	F(PFNGLBINDBUFFERBASEPROC, BindBufferBase) F(PFNGLGETUNIFORMBLOCKINDEXPROC, GetUniformBlockIndex) F(PFNGLUNIFORMBLOCKBINDINGPROC, UniformBlockBinding) \
	/* of OpenGL 1.1 */ \
	F(decltype(&glEnable), Enable) F(decltype(&glDisable), Disable) F(decltype(&glBlendFunc), BlendFunc) F(decltype(&glDepthFunc), DepthFunc) \
	F(decltype(&glDepthMask), DepthMask) F(decltype(&glColorMask), ColorMask) F(decltype(&glCullFace), CullFace) F(decltype(&glFrontFace), FrontFace) \
	F(decltype(&glPolygonOffset), PolygonOffset) F(decltype(&glViewport), Viewport) \
	F(decltype(&glScissor), Scissor) F(decltype(&glClear), Clear) \
	F(decltype(&glClearColor), ClearColor) F(decltype(&glClearStencil), ClearStencil) \
	F(decltype(&glGenTextures), GenTextures) F(decltype(&glDeleteTextures), DeleteTextures) F(decltype(&glBindTexture), BindTexture) \
	F(decltype(&glTexParameteri), TexParameteri) F(decltype(&glPixelStorei), PixelStorei) \
	F(decltype(&glTexImage2D), TexImage2D) F(decltype(&glTexSubImage2D), TexSubImage2D) \
	F(decltype(&glReadPixels), ReadPixels) \
	F(decltype(&glDrawElements), DrawElements) F(decltype(&glDrawArrays), DrawArrays) \
	F(decltype(&glFinish), Finish) F(decltype(&glGetError), GetError) F(decltype(&glGetString), GetString) F(decltype(&glGetFloatv), GetFloatv) F(decltype(&glGetIntegerv), GetIntegerv)

namespace
{
#define DECLARE(type, name) type name;
struct Functions { GL_FUNCTIONS(DECLARE) } gl;
#undef DECLARE
bool s_open;		// there is a context, objects can still go after its end
int s_maxAnisotropy;

struct Counts { unsigned m_pictures, m_draws, m_calls, m_programs, m_constants, m_targets, m_textures, m_layouts, m_overwritten, m_uploads; } s_counts;	// for FLATOUT_STATS

// With OpenGL 4.6 the calls that draw are collected and handed over together as long as nothing changes but the constants, the place in the buffers and the size.
// The constants of a draw stand in memory that the card reads by itself, gl_BaseInstance says where: NUM_PIXEL_CONSTANTS for the pixels, then one with the size
// of a pixel and the alpha test, then those for the vertices. Whoever changes a state of OpenGL that a collected draw needs has to call FlushDraws before.
struct Collector
{
	enum { NUM_PARTS = 4, MAX_DRAWS = 1024 };
	static const size_t PART = 8 << 20;		// of one the card is done before it is written again
	struct Command { GLuint m_count, m_numInstances, m_first, m_vertex, m_constants; };		// in the order of OpenGL, without indices the last is in m_vertex

	bool m_on = false, m_indexed;
	GLenum m_type;
	GLuint m_buffer = 0;
	char *m_memory;
	size_t m_place;
	GLsync m_fences[NUM_PARTS];
	std::vector<Command> m_commands;
	PFNGLBUFFERSTORAGEPROC m_bufferStorage;
	PFNGLBINDBUFFERBASEPROC m_bindBufferBase;
	PFNGLMULTIDRAWELEMENTSINDIRECTPROC m_multiDrawElements;
	PFNGLMULTIDRAWARRAYSINDIRECTPROC m_multiDrawArrays;
	PFNGLFENCESYNCPROC m_fenceSync;
	PFNGLCLIENTWAITSYNCPROC m_clientWaitSync;
	PFNGLDELETESYNCPROC m_deleteSync;

	void Open();
	void Close();
	void *Allocate(size_t size, size_t &place);
	void Add(GLenum type, bool indexed, const Command &command);
	void Flush();
} s_collector;
inline void FlushDraws()
{
	if (!s_collector.m_commands.empty())
		s_collector.Flush();
}

// What is bound, so that OpenGL only hears of what changes. The Raspberry Pi spends most of a picture on these calls
int s_unit;
GLuint s_textures[16][2];		// flat and cube. Of the units behind those of the game only MAPS_UNIT is bound with it
GLuint s_buffers[2];			// vertices and indices

void SelectUnit(int unit)
{
	if (s_unit != unit)
		gl.ActiveTexture(GL_TEXTURE0 + unit);
	s_unit = unit;
}
void BindTexture(GLenum target, GLuint texture)
{
	GLuint &bound = s_textures[s_unit][target == GL_TEXTURE_CUBE_MAP];
	if (bound != texture)
	{
		FlushDraws();
		gl.BindTexture(target, texture);
		s_counts.m_textures++;
	}
	bound = texture;
}
void BindBuffer(GLenum target, GLuint buffer)
{
	GLuint &bound = s_buffers[target == GL_ELEMENT_ARRAY_BUFFER];
	if (bound != buffer)
	{
		if (target == GL_ELEMENT_ARRAY_BUFFER)
			FlushDraws();
		gl.BindBuffer(target, buffer);
	}
	bound = buffer;
}

// With FLATOUT_STATS: how long the card works on each part of a picture. The card writes down the time whenever another part begins, and the times are read some pictures
// later. When the card has to wait for the processor in the middle of a part, that counts as well
enum Part { PART_SHADOWS, PART_DEPTH, PART_OCCLUSION, PART_MAPS, PART_SCENE, PART_MIXED, PART_GLOW, PART_REST, PART_SHOWN, NUM_PARTS, NO_PART = NUM_PARTS };
struct PartTimer
{
	enum { NUM_PICTURES = 4, MAX_MARKS = 64 };
	struct Picture { GLuint m_queries[MAX_MARKS]; Part m_parts[MAX_MARKS]; int m_count; } m_pictures[NUM_PICTURES];
	bool m_on = false;
	int m_picture;
	Part m_part, m_screenPart;		// the second one is what a draw into the screen belongs to
	std::vector<float> m_times[NUM_PARTS + 1];	// milliseconds of each picture, the last ones are the sums
	PFNGLGENQUERIESPROC m_genQueries;
	PFNGLDELETEQUERIESPROC m_deleteQueries;
	PFNGLQUERYCOUNTERPROC m_queryCounter;
	PFNGLGETQUERYOBJECTUI64VPROC m_getResult;

	void Open()
	{
		m_genQueries = (PFNGLGENQUERIESPROC)FindGlFunction("glGenQueries");
		m_deleteQueries = (PFNGLDELETEQUERIESPROC)FindGlFunction("glDeleteQueries");
		m_queryCounter = (PFNGLQUERYCOUNTERPROC)FindGlFunction("glQueryCounter");
		m_getResult = (PFNGLGETQUERYOBJECTUI64VPROC)FindGlFunction("glGetQueryObjectui64v");
		m_on = getenv("FLATOUT_STATS") && HasGlExtension("GL_ARB_timer_query") && m_genQueries && m_deleteQueries && m_queryCounter && m_getResult;
		if (!m_on)
			return;
		for (Picture &picture : m_pictures)
		{
			m_genQueries(MAX_MARKS, picture.m_queries);
			picture.m_count = 0;
		}
		for (std::vector<float> &times : m_times)
			times.clear();
		m_picture = 0;
		m_part = NO_PART;
		m_screenPart = PART_SCENE;
	}
	void Close()
	{
		for (int i = 0; m_on && i < NUM_PICTURES; i++)
			m_deleteQueries(MAX_MARKS, m_pictures[i].m_queries);
		m_on = false;
	}
	void Begin(Part part)
	{
		if (!m_on || part == m_part)
			return;
		Picture &picture = m_pictures[m_picture];
		if (picture.m_count == MAX_MARKS - (part != NO_PART))		// the last one is for the end
			return;
		FlushDraws();
		m_queryCounter(picture.m_queries[picture.m_count], GL_TIMESTAMP);
		picture.m_parts[picture.m_count++] = part;
		m_part = part;
	}
	void EndPicture()
	{
		if (!m_on)
			return;
		Begin(NO_PART);
		m_screenPart = PART_SCENE;
		m_picture = (m_picture + 1) % NUM_PICTURES;
		Picture &picture = m_pictures[m_picture];
		if (!picture.m_count)
			return;
		float times[NUM_PARTS + 1] = {};
		GLuint64 before = 0, now;
		for (int i = 0; i < picture.m_count; i++, before = now)
		{
			m_getResult(picture.m_queries[i], GL_QUERY_RESULT, &now);
			if (i && picture.m_parts[i - 1] != NO_PART)
				times[picture.m_parts[i - 1]] += (now - before) * 1e-6f;
		}
		picture.m_count = 0;
		for (int i = 0; i < NUM_PARTS; i++)
			times[NUM_PARTS] += times[i];
		for (int i = 0; i <= NUM_PARTS; i++)
			m_times[i].push_back(times[i]);
		if (m_times[0].size() == 100)
			Show();
	}
	// The one in the middle, as the pictures in which something is loaded or saved say nothing
	void Show()
	{
		static const char *const names[] = { "shadows", "depth", "occlusion", "maps", "scene", "mixed", "glow", "rest", "shown", "all" };
		fprintf(stderr, "card, ms:");
		for (int i = 0; i <= NUM_PARTS; i++)
		{
			std::nth_element(m_times[i].begin(), m_times[i].begin() + 50, m_times[i].end());
			fprintf(stderr, " %s %.3f", names[i], m_times[i][50]);
			m_times[i].clear();
		}
		fprintf(stderr, "\n");
	}
} s_timer;

// How long the card works on each picture, for DrawnSize.h
struct CardClock
{
	enum { NUM_PICTURES = 4 };
	struct Picture { GLuint m_queries[2]; float m_size; bool m_isUsed; } m_pictures[NUM_PICTURES];
	bool m_on = false;
	int m_picture = 0;
	float m_size = 0.0f;		// of the race in this picture, 0 without one
	PFNGLQUERYCOUNTERPROC m_queryCounter;
	PFNGLGETQUERYOBJECTUI64VPROC m_getResult;

	void Open()
	{
		PFNGLGENQUERIESPROC make = (PFNGLGENQUERIESPROC)FindGlFunction("glGenQueries");
		m_queryCounter = (PFNGLQUERYCOUNTERPROC)FindGlFunction("glQueryCounter");
		m_getResult = (PFNGLGETQUERYOBJECTUI64VPROC)FindGlFunction("glGetQueryObjectui64v");
		m_on = (!IsReplay() || getenv("FLATOUT_STATS")) && HasAutomaticSize() && HasGlExtension("GL_ARB_timer_query") && make && m_queryCounter && m_getResult;
		m_picture = 0;
		m_size = 0.0f;
		for (Picture &picture : m_pictures)
		{
			if (m_on)
				make(2, picture.m_queries);
			picture.m_isUsed = false;
		}
		Begin();
	}
	void Close()
	{
		PFNGLDELETEQUERIESPROC remove = (PFNGLDELETEQUERIESPROC)FindGlFunction("glDeleteQueries");
		for (int i = 0; m_on && i < NUM_PICTURES; i++)
			remove(2, m_pictures[i].m_queries);
		m_on = false;
	}
	void Begin()
	{
		if (m_on)
			m_queryCounter(m_pictures[m_picture].m_queries[0], GL_TIMESTAMP);
	}
	void End()
	{
		if (!m_on)
			return;
		Picture &now = m_pictures[m_picture];
		m_queryCounter(now.m_queries[1], GL_TIMESTAMP);
		now.m_size = m_size;
		now.m_isUsed = true;
		m_size = 0.0f;
		m_picture = (m_picture + 1) % NUM_PICTURES;
		const Picture &old = m_pictures[m_picture];		// three pictures ago, so it is done
		if (!old.m_isUsed || old.m_size <= 0.0f)
			return;
		GLuint64 times[2];
		for (int i = 0; i < 2; i++)
			m_getResult(old.m_queries[i], GL_QUERY_RESULT, &times[i]);
		TakeCardTime((times[1] - times[0]) * 1e-6f, old.m_size);
	}
} s_cardClock;

bool LoadFunctions()
{
	bool found = true;
#define LOAD(type, name) if (!(gl.name = (decltype(gl.name))FindGlFunction("gl" #name))) { fprintf(stderr, "OpenGL: no function gl" #name "\n"); found = false; }
	GL_FUNCTIONS(LOAD)
#undef LOAD
	return found;
}

void Collector::Open()
{
	bool found = true;
	auto load = [&found](auto &function, const char *name)
	{
		function = (typename std::remove_reference<decltype(function)>::type)FindGlFunction(name);
		found &= function != NULL;
	};
	load(m_bufferStorage, "glBufferStorage");
	load(m_bindBufferBase, "glBindBufferBase");
	load(m_multiDrawElements, "glMultiDrawElementsIndirect");
	load(m_multiDrawArrays, "glMultiDrawArraysIndirect");
	load(m_fenceSync, "glFenceSync");
	load(m_clientWaitSync, "glClientWaitSync");
	load(m_deleteSync, "glDeleteSync");
	if (!found)
		return;
	const GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
	gl.GenBuffers(1, &m_buffer);
	gl.BindBuffer(GL_SHADER_STORAGE_BUFFER, m_buffer);
	m_bufferStorage(GL_SHADER_STORAGE_BUFFER, PART * NUM_PARTS, NULL, flags);
	m_memory = (char *)gl.MapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, PART * NUM_PARTS, flags);
	if (!m_memory)
	{
		gl.DeleteBuffers(1, &m_buffer);
		return;
	}
	m_bindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_buffer);
	gl.BindBuffer(GL_DRAW_INDIRECT_BUFFER, m_buffer);
	m_place = 0;
	memset(m_fences, 0, sizeof(m_fences));
	m_commands.reserve(MAX_DRAWS);
	m_on = true;
}
void Collector::Close()
{
	FlushDraws();
	if (!m_on)
		return;
	for (GLsync fence : m_fences)
	{
		if (fence)
			m_deleteSync(fence);
	}
	gl.DeleteBuffers(1, &m_buffer);
	m_on = false;
}
// The next part of the memory in whole constants
void *Collector::Allocate(size_t size, size_t &place)
{
	size = (size + 15) & ~(size_t)15;
	size_t part = m_place / PART;
	if (m_place % PART + size + MAX_DRAWS * sizeof(Command) >= PART)	// Flush needs room for the commands, and m_place has to stay in this part
	{
		Flush();
		m_fences[part] = m_fenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		part = (part + 1) % NUM_PARTS;
		if (m_fences[part])
		{
			m_clientWaitSync(m_fences[part], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000);
			m_deleteSync(m_fences[part]);
			m_fences[part] = NULL;
		}
		m_place = part * PART;
	}
	place = m_place;
	m_place += size;
	return m_memory + place;
}
void Collector::Add(GLenum type, bool indexed, const Command &command)
{
	if (!m_commands.empty() && (type != m_type || indexed != m_indexed || m_commands.size() == MAX_DRAWS))
		Flush();
	m_type = type;
	m_indexed = indexed;
	m_commands.push_back(command);
}
void Collector::Flush()
{
	if (m_commands.empty())
		return;
	size_t size = m_commands.size() * sizeof(Command);
	const void *place = (const void *)m_place;
	memcpy(m_memory + m_place, m_commands.data(), size);	// Allocate has left the room
	m_place += (size + 15) & ~(size_t)15;
	// Without indices the command has only four numbers, the fifth is skipped
	if (m_indexed)
		m_multiDrawElements(m_type, GL_UNSIGNED_SHORT, place, m_commands.size(), sizeof(Command));
	else
		m_multiDrawArrays(m_type, place, m_commands.size(), sizeof(Command));
	s_counts.m_calls++;
	m_commands.clear();
}

template <class T> struct GlBuffer : MemoryBuffer<T>
{
	GlBuffer(UINT size, GLenum target, DWORD usage) : MemoryBuffer<T>(size), m_target(target), m_usage(usage & D3DUSAGE_DYNAMIC ? GL_STREAM_DRAW : GL_STATIC_DRAW) {}
	~GlBuffer()
	{
		if (!m_buffer || !s_open)
			return;
		FlushDraws();
		gl.DeleteBuffers(1, &m_buffer);
		for (GLuint &bound : s_buffers)
			bound = bound == m_buffer ? 0 : bound;
	}
	// Binds it and gives it what the game has written since
	void Use()
	{
		UINT size = this->m_memory.size();
		bool made = !m_buffer;
		if (made)
			gl.GenBuffers(1, &m_buffer);
		BindBuffer(m_target, m_buffer);
		if (made)
			gl.BufferData(m_target, size, this->m_memory.data(), m_usage);
		else if (this->m_changedFrom < this->m_changedTo)
		{
			// BufferSubData and a map that is not UNSYNCHRONIZED wait for the card, on the Raspberry Pi for all that was drawn before. So a part that nothing reads yet
			// is written at once, and when the card may still read what is there, everything moves to new memory
			if (this->m_overwritten && !this->m_discarded)
			{
				this->m_changedFrom = 0;
				this->m_changedTo = size;
				s_counts.m_overwritten++;
			}
			if (this->m_discarded || this->m_overwritten)
			{
				FlushDraws();
				gl.BufferData(m_target, size, NULL, m_usage);
			}
			UINT changed = this->m_changedTo - this->m_changedFrom;
			void *memory = gl.MapBufferRange(m_target, this->m_changedFrom, changed, GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
			if (memory)
				memcpy(memory, this->m_memory.data() + this->m_changedFrom, changed);
			if (!memory || !gl.UnmapBuffer(m_target))
				gl.BufferSubData(m_target, this->m_changedFrom, changed, this->m_memory.data() + this->m_changedFrom);
		}
		this->m_changedFrom = ~0u;
		this->m_changedTo = 0;
		this->m_discarded = this->m_overwritten = false;
	}
	GLenum m_target, m_usage;
	GLuint m_buffer = 0;
};
typedef GlBuffer<IDirect3DVertexBuffer9> GlVertexBuffer;
typedef GlBuffer<IDirect3DIndexBuffer9> GlIndexBuffer;

struct GlTexture
{
	explicit GlTexture(SurfaceLevels &levels, bool cube) : m_levels(levels), m_target(cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D)
	{
		for (MemorySurface *surface : levels.m_surfaces)
			surface->m_owner = this;
	}
	~GlTexture()
	{
		if (!m_texture || !s_open)
			return;
		FlushDraws();
		gl.DeleteTextures(1, &m_texture);
		for (auto &unit : s_textures)
		{
			for (GLuint &bound : unit)
				bound = bound == m_texture ? 0 : bound;
		}
	}
	void Use()
	{
		bool made = !m_texture;
		if (made)
			gl.GenTextures(1, &m_texture);
		BindTexture(m_target, m_texture);
		if (!made && !m_levels.IsChanged())
			return;
		if (made)
		{
			gl.TexParameteri(m_target, GL_TEXTURE_MAX_LEVEL, m_levels.m_count - 1);
			gl.TexParameteri(m_target, GL_TEXTURE_MIN_FILTER, m_levels.m_count > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
		}
		for (size_t i = 0; i < m_levels.m_surfaces.size(); i++)
		{
			MemorySurface &surface = *m_levels.m_surfaces[i];
			if (made || surface.m_changed)
				Upload(surface, m_target == GL_TEXTURE_2D ? GL_TEXTURE_2D : GL_TEXTURE_CUBE_MAP_POSITIVE_X + i / m_levels.m_count, i % m_levels.m_count);
			surface.m_changed = false;
		}
	}
	void Upload(MemorySurface &surface, GLenum target, int level)
	{
		FlushDraws();
		s_counts.m_uploads++;
		const D3DSURFACE_DESC &desc = surface.m_desc;
		if (surface.m_compressed)
		{
			GLenum format = desc.Format == D3DFMT_DXT1 ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT : desc.Format == D3DFMT_DXT2 || desc.Format == D3DFMT_DXT3
				? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
			surface.m_memory.resize(surface.m_pitch * surface.GetNumRows());
			gl.CompressedTexImage2D(target, level, format, desc.Width, desc.Height, 0, surface.m_memory.size(), surface.m_memory.data());
			return;
		}
		std::vector<unsigned char> pixels;
		if (!surface.m_memory.empty())
			DecodePicture(surface.m_memory.data(), desc.Format, surface.m_pitch, desc.Width, desc.Height, NULL, pixels);
		gl.TexImage2D(target, level, desc.Format == D3DFMT_X8R8G8B8 ? GL_RGB8 : GL_RGBA8, desc.Width, desc.Height, 0,
			GL_RGBA, GL_UNSIGNED_BYTE, pixels.empty() ? NULL : pixels.data());
	}
	SurfaceLevels &m_levels;
	GLenum m_target;
	GLuint m_texture = 0;
};
struct GlFlatTexture : MemoryTexture, GlTexture
{
	GlFlatTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : MemoryTexture(width, height, levels, usage, format, pool), GlTexture(m_levels, false) {}
	using MemoryTexture::m_levels;
};
struct GlCubeTexture : MemoryCubeTexture, GlTexture
{
	GlCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : MemoryCubeTexture(edge, levels, usage, format, pool), GlTexture(m_levels, true) {}
	using MemoryCubeTexture::m_levels;
};
GlTexture *GetGlTexture(IDirect3DBaseTexture9 *texture)
{
	if (!texture)
		return NULL;
	if (texture->GetType() == D3DRTYPE_CUBETEXTURE)
		return static_cast<GlCubeTexture *>(texture);
	return static_cast<GlFlatTexture *>(texture);
}

// A picture or a depth buffer that is no texture
struct GlSurface : MemorySurface
{
	GlSurface(UINT width, UINT height, D3DFORMAT format, DWORD usage, int samples = 0, int scale = 1, bool wide = false) : MemorySurface(width, height, format, usage)
	{
		gl.GenRenderbuffers(1, &m_buffer);
		gl.BindRenderbuffer(GL_RENDERBUFFER, m_buffer);
		gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, samples, usage & D3DUSAGE_DEPTHSTENCIL ? GL_DEPTH24_STENCIL8 : wide ? GL_RGBA16F : GL_RGBA8, width * scale, height * scale);
	}
	~GlSurface()
	{
		if (s_open)
			gl.DeleteRenderbuffers(1, &m_buffer);
	}
	GLuint m_buffer;
};

struct GlVertexShader : Counted<IDirect3DVertexShader9>
{
	explicit GlVertexShader(const ShaderCode &code) : m_text(WriteVertexShader(code)), m_numConstants(CountConstants(code)) {}
	std::string m_text;
	int m_numConstants;
};
struct GlPixelShader : Counted<IDirect3DPixelShader9>
{
	explicit GlPixelShader(const ShaderCode &code) : m_code(code) {}
	ShaderCode m_code;
};

struct Program
{
	GLuint m_program = 0;
	GLint m_vertexConstants, m_pixelConstants, m_pixel, m_alphaFunction, m_alphaReference;
	int m_numVertexConstants;
	unsigned int m_vertexVersion = 0, m_pixelVersion = 0;	// the constants that it has
	int m_lastAlphaFunction = -1, m_lastAlphaReference = -1;
	float m_lastPixel[2] = { 0, 0 };
};
struct ProgramKey
{
	const void *m_vertex, *m_pixel;
	unsigned int m_cubes;	// and ALPHA_TEST and the ShadowReceiver
	bool operator<(const ProgramKey &other) const
	{
		return m_vertex != other.m_vertex ? m_vertex < other.m_vertex : m_pixel != other.m_pixel ? m_pixel < other.m_pixel : m_cubes < other.m_cubes;
	}
};

GLuint Compile(GLenum type, const std::string &text)
{
	std::string complete = (s_collector.m_on ? "#version 460\n" : "#version 140\n") + text;
	const char *source = complete.c_str();
	GLuint shader = gl.CreateShader(type);
	gl.ShaderSource(shader, 1, &source, NULL);
	gl.CompileShader(shader);
	GLint compiled;
	gl.GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
	if (!compiled)
	{
		char log[2048] = "";
		gl.GetShaderInfoLog(shader, sizeof(log), NULL, log);
		fprintf(stderr, "OpenGL: %s\n%s\n", log, source);
	}
	return shader;
}

// The same shader with the constants in the memory of the collector
std::string UseCollectedConstants(std::string text, bool pixel)
{
	const std::string start = pixel ? "firstConstant" : "gl_BaseInstance", others = "constants[" + start + " + " + std::to_string(NUM_PIXEL_CONSTANTS) + "]";
	auto replace = [&text](const std::string &from, const std::string &to)
	{
		for (size_t i = 0; (i = text.find(from, i)) != std::string::npos; i += to.size())
			text.replace(i, from.size(), to);
	};
	auto removeLine = [&text](const char *begin)
	{
		size_t i = text.find(begin);
		if (i != std::string::npos)
			text.erase(i, text.find('\n', i) + 1 - i);
	};
	removeLine("uniform vec2 pixel");
	removeLine("uniform vec4 vc[");
	removeLine("uniform vec4 pc[");
	removeLine("uniform int alphaFunction");
	removeLine("uniform float alphaReference");
	if (pixel)
		replace("pc[", "constants[firstConstant + ");
	else
	{
		replace("vc[", "constants[gl_BaseInstance + " + std::to_string(NUM_PIXEL_CONSTANTS + 1) + " + ");
		replace("void main()\n{\n", "void main()\n{\n	firstConstant = gl_BaseInstance;\n");
	}
	return "layout(std430, binding = 0) readonly buffer Constants { vec4 constants[]; };\n" + std::string(pixel ? "flat in" : "flat out") + " int firstConstant;\n#define pixel " + others
		+ ".xy\n#define alphaFunction int(" + others + ".z)\n#define alphaReference " + others + ".w\n" + text;
}

struct GlDevice : Counted<IDirect3DDevice9>
{
	explicit GlDevice(const D3DPRESENT_PARAMETERS &parameters) : m_parameters(parameters)
	{
		GLfloat anisotropy = 1;
		fprintf(stderr, "OpenGL %s, %s\n", (const char *)gl.GetString(GL_VERSION), (const char *)gl.GetString(GL_RENDERER));
		gl.GetFloatv(0x84FF, &anisotropy);
		gl.GetError();	// without the extension the last call is one
		s_maxAnisotropy = (int)anisotropy;
		memset(s_textures, 0, sizeof(s_textures));
		memset(s_buffers, 0, sizeof(s_buffers));
		gl.ActiveTexture(GL_TEXTURE0);
		s_unit = 0;
		m_drawFromVertex = HasGlExtension("GL_ARB_draw_elements_base_vertex") ? (PFNGLDRAWELEMENTSBASEVERTEXPROC)FindGlFunction("glDrawElementsBaseVertex") : NULL;
		gl.GenVertexArrays(1, &m_vertexArray);
		gl.BindVertexArray(m_vertexArray);
		gl.GenFramebuffers(1, &m_drawFrame);
		gl.GenFramebuffers(1, &m_screenFrame);
		gl.GenFramebuffers(1, &m_mixedFrame);
		gl.GenSamplers(NUM_SAMPLERS, m_samplers);
		for (int i = 0; i < NUM_SAMPLERS; i++)
			gl.BindSampler(i, m_samplers[i]);
		gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
		gl.Enable(GL_SCISSOR_TEST);
		gl.FrontFace(GL_CW);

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
		MakeScreen();
		GLint version[2] = { 0, 0 };
		gl.GetIntegerv(GL_MAJOR_VERSION, &version[0]);
		gl.GetIntegerv(GL_MINOR_VERSION, &version[1]);
		m_canCrossSides = HasGlExtension("GL_ARB_seamless_cube_map");
		if (GetPortOption(OPTION_RENDERER) != 3.3f && version[0] * 10 + version[1] >= 46)
			s_collector.Open();
		s_timer.Open();
		s_cardClock.Open();
	}
	~GlDevice()
	{
		s_collector.Close();
		s_timer.Close();
		s_cardClock.Close();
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
		if (m_small)
			m_small->Release();
		for (auto &entry : m_programs)
			gl.DeleteProgram(entry.second.m_program);
		gl.DeleteSamplers(NUM_SAMPLERS, m_samplers);
		gl.DeleteFramebuffers(1, &m_drawFrame);
		gl.DeleteFramebuffers(1, &m_screenFrame);
		gl.DeleteFramebuffers(1, &m_mixedFrame);
		if (m_shadowFrame)
		{
			gl.DeleteFramebuffers(1, &m_shadowFrame);
			gl.DeleteTextures(1, &m_shadowMaps);
			gl.DeleteTextures(1, &m_sunMap);
			gl.DeleteBuffers(1, &m_shadowBuffer);
		}
		gl.DeleteTextures(MAX_RUT_MAPS, m_ruts);
		if (m_depthFrame)
		{
			gl.DeleteFramebuffers(1, &m_depthFrame);
			gl.DeleteFramebuffers(1, &m_hiddenFrame);
			gl.DeleteTextures(1, &m_depthMap);
			gl.DeleteTextures(1, &m_hiddenMap);
			gl.DeleteBuffers(1, &m_occlusionBuffer);
			for (GLuint program : m_occlusionPrograms)
				gl.DeleteProgram(program);
		}
		if (m_glowBuffer)
		{
			FreeGlowMaps();
			gl.DeleteBuffers(1, &m_glowBuffer);
			for (GLuint program : m_glowPrograms)
				gl.DeleteProgram(program);
		}
		if (m_airBuffer)
		{
			gl.DeleteBuffers(1, &m_airBuffer);
			for (GLuint program : m_airPrograms)
				gl.DeleteProgram(program);
		}
		if (m_temporalBuffer)
		{
			FreeTemporalMaps();
			gl.DeleteBuffers(1, &m_temporalBuffer);
			for (GLuint program : m_temporalPrograms)
				gl.DeleteProgram(program);
		}
		if (m_noVertices)
			gl.DeleteVertexArrays(1, &m_noVertices);
		gl.DeleteVertexArrays(1, &m_vertexArray);
		s_open = false;
		g_pictureDevice = NULL;
	}
	// With antialiasing the card has to mix the samples of every pixel before the picture can be scaled or read
	void Resolve()
	{
		FlushDraws();
		if (!m_mixed)
			return;
		gl.Disable(GL_SCISSOR_TEST);
		gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, m_mixedFrame);
		gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_screenFrame);
		int width = m_parameters.BackBufferWidth * m_scale, height = m_parameters.BackBufferHeight * m_scale;
		gl.BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		gl.Enable(GL_SCISSOR_TEST);
	}
	int GetSamples(D3DMULTISAMPLE_TYPE wanted)
	{
		GLint most = 0;
		gl.GetIntegerv(GL_MAX_SAMPLES, &most);
		return min((int)wanted, most);
	}
	// Of the textures, for the size that is drawn
	void SetLevels()
	{
		const float size = GetDrawnSize();
		if (size == m_levelsFor)
			return;
		m_levelsFor = size;
		for (GLuint sampler : m_samplers)
			gl.SamplerParameterf(sampler, GL_TEXTURE_LOD_BIAS, GetPortOption(OPTION_CALM) > 0.0f || size < 1.0f ? GetCalmLevels(size) : 0.0f);
	}
	void MakeScreen()
	{
		UINT width = m_parameters.BackBufferWidth, height = m_parameters.BackBufferHeight;
		GLint largest = 0;
		gl.GetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &largest);
		m_scale = (GLint)max(width, height) * GetScreenScale() <= largest ? GetScreenScale() : 1;
		g_linearLight = GetPortOption(OPTION_LIGHT) > 0.0f;
		m_wide = g_linearLight || GetPortOption(OPTION_GLOW) > 0.0f || GetPortOption(OPTION_CALM) > 0.0f || GetDrawnSize() < 1.0f;
		m_relief = GetPortOption(OPTION_RELIEF) > 0.0f;
		g_deepGround = GetPortOption(OPTION_RELIEF) > 1.0f;
		g_hasRuts = GetPortOption(OPTION_RELIEF) > 2.0f;
		g_dirtyCars = GetPortOption(OPTION_DIRT) > 0.0f;
		g_wetGround = GetPortOption(OPTION_WEATHER) > 1.0f;
		m_levelsFor = 0.0f;
		SetLevels();
		m_materials = GetPortOption(OPTION_MATERIALS) > 0.0f;
		int samples = LimitSamples(GetSamples(m_parameters.MultiSampleType), width * m_scale, height * m_scale);
		m_screen = new GlSurface(width, height, m_parameters.BackBufferFormat, D3DUSAGE_RENDERTARGET, samples, m_scale, m_wide);
		GlSurface *depth = new GlSurface(width, height, m_parameters.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, samples, m_scale);
		SetReference(m_target, (IDirect3DSurface9 *)m_screen);
		SetReference(m_depth, (IDirect3DSurface9 *)depth);
		depth->Release();
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_screenFrame);
		gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_screen->m_buffer);
		if (m_mixed)
			m_mixed->Release();
		m_mixed = samples > 1 ? new GlSurface(width, height, m_parameters.BackBufferFormat, D3DUSAGE_RENDERTARGET, 0, m_scale, m_wide) : NULL;
		if (m_mixed)
		{
			gl.BindFramebuffer(GL_FRAMEBUFFER, m_mixedFrame);
			gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_mixed->m_buffer);
		}
		if (m_small)
			m_small->Release();
		m_small = m_scale > 1 ? new GlSurface(width, height, m_parameters.BackBufferFormat, D3DUSAGE_RENDERTARGET) : NULL;
		if (m_small)
		{
			if (!m_smallFrame)
				gl.GenFramebuffers(1, &m_smallFrame);
			gl.BindFramebuffer(GL_FRAMEBUFFER, m_smallFrame);
			gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_small->m_buffer);
		}
		m_viewport.X = m_viewport.Y = 0;
		m_viewport.Width = m_parameters.BackBufferWidth;
		m_viewport.Height = m_parameters.BackBufferHeight;
		m_viewport.MaxZ = 1.0f;
		m_wantedViewport = m_viewport;
		m_targetChanged = m_viewportChanged = true;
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
		m_parameters = *parameters;
		m_screen->Release();
		MakeScreen();
		return D3D_OK;
	}
	static void ShowCounts()
	{
		static const bool on = getenv("FLATOUT_STATS") != NULL;
		Counts &c = s_counts;
		if (++c.m_pictures < 100)
			return;
		if (on)
			fprintf(stderr, "a picture: %.1f draws in %.1f calls, %.1f programs, %.0f constants, %.1f targets, %.1f textures, %.1f layouts, %.2f buffers overwritten, %.2f pictures sent\n", c.m_draws * 0.01, (s_collector.m_on ? c.m_calls : c.m_draws) * 0.01, c.m_programs * 0.01,
				c.m_constants * 0.01, c.m_targets * 0.01, c.m_textures * 0.01, c.m_layouts * 0.01, c.m_overwritten * 0.01, c.m_uploads * 0.01);
		c = Counts();
	}
	// The driver may keep pictures for later, and each one shows the input a picture later. Here the card is at most one behind
	void LimitQueue()
	{
		static const auto fenceSync = (PFNGLFENCESYNCPROC)FindGlFunction("glFenceSync");
		static const auto clientWaitSync = (PFNGLCLIENTWAITSYNCPROC)FindGlFunction("glClientWaitSync");
		static const auto deleteSync = (PFNGLDELETESYNCPROC)FindGlFunction("glDeleteSync");
		static const bool exists = HasGlExtension("GL_ARB_sync") && fenceSync && clientWaitSync && deleteSync;
		if (!exists || IsReplay())
			return;
		GLsync before = m_shown;
		m_shown = fenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		if (before)
		{
			clientWaitSync(before, GL_SYNC_FLUSH_COMMANDS_BIT, 100000000);
			deleteSync(before);
		}
	}
	HRESULT Present(const RECT *, const RECT *, HWND, const RGNDATA *)
	{
		int width, height;
		GetWindowPixels(width, height);
		int from[2] = { (int)m_parameters.BackBufferWidth, (int)m_parameters.BackBufferHeight };
		// The game draws for a screen of 4 to 3, a mode of 5 to 4 has pixels that are not square. Wider modes are shown as they are
		int shape[2] = { 4, 3 };
		if (from[0] * 3 > from[1] * 4)
			shape[0] = from[0], shape[1] = from[1];
		int shownWidth = min(width, height * shape[0] / shape[1]), shownHeight = min(height, width * shape[1] / shape[0]);
		int left = (width - shownWidth) / 2, bottom = (height - shownHeight) / 2;
		s_timer.Begin(PART_SHOWN);
		Resolve();
		// Before the window is touched: its next buffer may only be free when the screen has shown the last one
		if (IsPictureFinishedFirst())
			gl.Finish();
		PictureDrawn();
		gl.Disable(GL_SCISSOR_TEST);
		gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
		gl.ClearColor(0, 0, 0, 1);
		gl.Clear(GL_COLOR_BUFFER_BIT);
		gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_mixed ? m_mixedFrame : m_screenFrame);
		gl.BlitFramebuffer(0, 0, from[0] * m_scale, from[1] * m_scale, left, bottom + shownHeight, left + shownWidth, bottom, GL_COLOR_BUFFER_BIT, GL_LINEAR);
		gl.Enable(GL_SCISSOR_TEST);
		s_timer.EndPicture();
		s_cardClock.End();
		SwapWindow();
		LimitQueue();
		s_cardClock.Begin();
		SetLevels();
		ShowCounts();
		m_targetChanged = true;
		static bool shown;
		GLenum error = gl.GetError();
		if (error && !shown)
		{
			fprintf(stderr, "OpenGL: error 0x%x\n", error);
			shown = true;
		}
		return D3D_OK;
	}
	HRESULT GetFrontBufferData(UINT, IDirect3DSurface9 *surface)
	{
		D3DSURFACE_DESC desc;
		D3DLOCKED_RECT locked;
		surface->GetDesc(&desc);
		if (desc.Width != m_parameters.BackBufferWidth || desc.Height != m_parameters.BackBufferHeight || desc.Format != D3DFMT_A8R8G8B8 || FAILED(surface->LockRect(&locked, NULL, 0)))
			return D3DERR_INVALIDCALL;
		Resolve();
		gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_mixed ? m_mixedFrame : m_screenFrame);
		if (m_small)
		{
			gl.Disable(GL_SCISSOR_TEST);
			gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, m_smallFrame);
			gl.BlitFramebuffer(0, 0, desc.Width * m_scale, desc.Height * m_scale, 0, 0, desc.Width, desc.Height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
			gl.Enable(GL_SCISSOR_TEST);
			gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_smallFrame);
		}
		gl.PixelStorei(GL_PACK_ALIGNMENT, 1);
		gl.ReadPixels(0, 0, desc.Width, desc.Height, GL_RGBA, GL_UNSIGNED_BYTE, locked.pBits);
		unsigned char *pixel = (unsigned char *)locked.pBits;
		for (UINT i = 0; i < desc.Width * desc.Height; i++, pixel += 4)
			std::swap(pixel[0], pixel[2]);
		m_targetChanged = true;
		return surface->UnlockRect();
	}

	HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9 **texture, HANDLE *)
	{
		*texture = new GlFlatTexture(width, height, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DCubeTexture9 **texture, HANDLE *)
	{
		*texture = new GlCubeTexture(edge, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateVertexBuffer(UINT size, DWORD usage, DWORD, D3DPOOL, IDirect3DVertexBuffer9 **buffer, HANDLE *)
	{
		*buffer = new GlVertexBuffer(size, GL_ARRAY_BUFFER, usage);
		return D3D_OK;
	}
	HRESULT CreateIndexBuffer(UINT size, DWORD usage, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9 **buffer, HANDLE *)
	{
		*buffer = new GlIndexBuffer(size, GL_ELEMENT_ARRAY_BUFFER, usage);
		return D3D_OK;
	}
	HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples, DWORD, BOOL, IDirect3DSurface9 **surface, HANDLE *)
	{
		*surface = new GlSurface(width, height, format, D3DUSAGE_DEPTHSTENCIL, GetSamples(samples));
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
		GetGlTexture(destination)->m_levels.CopyFrom(GetGlTexture(source)->m_levels);
		return D3D_OK;
	}

	HRESULT SetRenderTarget(DWORD, IDirect3DSurface9 *surface)
	{
		if (!surface)
			return D3DERR_INVALIDCALL;
		SetReference(m_target, surface);
		D3DSURFACE_DESC desc;
		surface->GetDesc(&desc);
		m_viewport.X = m_viewport.Y = 0;	// Direct3D does this as well
		m_viewport.Width = desc.Width;
		m_viewport.Height = desc.Height;
		m_viewport.MinZ = 0.0f;
		m_viewport.MaxZ = 1.0f;
		m_wantedViewport = m_viewport;
		m_targetChanged = m_viewportChanged = true;
		return D3D_OK;
	}
	HRESULT GetRenderTarget(DWORD, IDirect3DSurface9 **surface) { m_target->AddRef(); *surface = m_target; return D3D_OK; }
	HRESULT SetDepthStencilSurface(IDirect3DSurface9 *surface) { SetReference(m_depth, surface); m_targetChanged = true; return D3D_OK; }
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
	HRESULT Clear(DWORD, const RECT *, DWORD flags, D3DCOLOR color, float z, DWORD stencil)
	{
		UseTarget();
		FlushDraws();
		GLbitfield bits = 0;
		if (flags & D3DCLEAR_TARGET)
		{
			gl.ClearColor((color >> 16 & 255) / 255.0f, (color >> 8 & 255) / 255.0f, (color & 255) / 255.0f, (color >> 24) / 255.0f);
			bits |= GL_COLOR_BUFFER_BIT;
		}
		if (flags & D3DCLEAR_ZBUFFER && m_depth)
		{
			gl.ClearDepthf(z);
			gl.DepthMask(GL_TRUE);
			m_statesChanged = true;
			m_usedStates[0] = ~0u;
			bits |= GL_DEPTH_BUFFER_BIT;
		}
		if (flags & D3DCLEAR_TARGET)
			UseColorMask();
		if (flags & D3DCLEAR_STENCIL && m_depth)
		{
			gl.ClearStencil(stencil);
			bits |= GL_STENCIL_BUFFER_BIT;
		}
		gl.Clear(bits);
		return D3D_OK;
	}

	void SetSurroundings(IDirect3DBaseTexture9 *texture)
	{
		FlushDraws();
		m_statesChanged = true;
		m_surroundings = texture != NULL;
		if (!texture)
			return;
		SelectUnit(0);
		GetGlTexture(texture)->Use();
		gl.ActiveTexture(GL_TEXTURE0 + SURROUNDINGS_UNIT);
		gl.BindTexture(GL_TEXTURE_CUBE_MAP, GetGlTexture(texture)->m_texture);
		gl.ActiveTexture(GL_TEXTURE0 + s_unit);
	}
	void MakeSmallerLevels(IDirect3DBaseTexture9 *texture)
	{
		FlushDraws();
		SelectUnit(0);
		GetGlTexture(texture)->Use();
		gl.GenerateMipmap(GetGlTexture(texture)->m_target);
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
			m_statesChanged = true;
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
			m_samplersChanged |= 1 << sampler;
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
	HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9 *declaration) { m_layoutChanged |= m_declaration != declaration; SetReference(m_declaration, declaration); return D3D_OK; }
	HRESULT CreateVertexShader(const ShaderCode &code, IDirect3DVertexShader9 **shader) { *shader = new GlVertexShader(code); return D3D_OK; }
	HRESULT CreatePixelShader(const ShaderCode &code, IDirect3DPixelShader9 **shader) { *shader = new GlPixelShader(code); return D3D_OK; }
	// An effect that goes takes its shaders with it. The game frees effects only together with the device
	HRESULT SetVertexShader(IDirect3DVertexShader9 *shader) { m_vertexShader = static_cast<GlVertexShader *>(shader); return D3D_OK; }
	HRESULT SetPixelShader(IDirect3DPixelShader9 *shader) { m_pixelShader = static_cast<GlPixelShader *>(shader); return D3D_OK; }
	HRESULT SetVertexShaderConstantF(UINT start, const float *data, UINT count)
	{
		if (start + count > NUM_VERTEX_CONSTANTS)
			return D3DERR_INVALIDCALL;
		memcpy(m_vertexConstants[start], data, count * sizeof(m_vertexConstants[0]));
		m_vertexVersion++;
		return D3D_OK;
	}
	HRESULT SetPixelShaderConstantF(UINT start, const float *data, UINT count)
	{
		if (start + count > NUM_PIXEL_CONSTANTS)
			return D3DERR_INVALIDCALL;
		// The versions 1.x only have numbers from -1 to 1
		for (UINT i = 0; i < count * 4; i++)
			m_pixelConstants[start + i / 4][i % 4] = max(-1.0f, min(1.0f, data[i]));
		m_pixelVersion++;
		return D3D_OK;
	}
	HRESULT SetStreamSource(UINT, IDirect3DVertexBuffer9 *buffer, UINT offset, UINT stride) 
	{
		m_layoutChanged |= m_vertices != buffer || m_streamOffset != offset || m_stride != stride;
		SetReference(m_vertices, buffer);
		m_streamOffset = offset;
		m_stride = stride;
		return D3D_OK;
	}
	HRESULT SetIndices(IDirect3DIndexBuffer9 *buffer) { SetReference(m_indices, buffer); return D3D_OK; }

	HRESULT DrawPrimitive(D3DPRIMITIVETYPE type, UINT start, UINT count)
	{
		if (!count || !Prepare(0))
			return D3DERR_INVALIDCALL;
		if (s_collector.m_on)
			Collect(type, false, start, 0, count);
		else
			gl.DrawArrays(GetPrimitive(type), start, GetNumVertices(type, count));
		return D3D_OK;
	}
	HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, INT base, UINT, UINT, UINT start, UINT count)
	{
		if (!count || !m_indices || !Prepare(m_drawFromVertex ? 0 : base))
			return D3DERR_INVALIDCALL;
		static_cast<GlIndexBuffer *>(m_indices)->Use();
		const void *from = (const void *)(size_t)(start * 2);
		if (s_collector.m_on)
			Collect(type, true, start, base, count);
		else if (m_drawFromVertex)
			m_drawFromVertex(GetPrimitive(type), GetNumVertices(type, count), GL_UNSIGNED_SHORT, from, base);
		else
			gl.DrawElements(GetPrimitive(type), GetNumVertices(type, count), GL_UNSIGNED_SHORT, from);
		return D3D_OK;
	}

	enum { SHADOW_UNIT = NUM_SAMPLERS, SUN_UNIT, SHADOW_BLOCK = 1 };		// behind those of the game
	void SetSunMap(const float *values)
	{
		FlushDraws();
		if (!m_sunMap)
			gl.GenTextures(1, &m_sunMap);
		gl.ActiveTexture(GL_TEXTURE0 + SUN_UNIT);
		gl.BindTexture(GL_TEXTURE_2D, m_sunMap);
		gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, SUN_MAP_SIZE, SUN_MAP_SIZE, 0, GL_RGBA, GL_FLOAT, values);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		gl.ActiveTexture(GL_TEXTURE0 + s_unit);
	}
	enum { RUTS_UNIT = 15 };		// the last one that every card has
	bool HasRuts(UINT map) const { return m_ruts[map] != 0; }
	void SetRuts(UINT map, const RutTile *tiles, int count)
	{
		if (!count && m_ruts[map])
			return;
		FlushDraws();
		gl.ActiveTexture(GL_TEXTURE0 + RUTS_UNIT);
		if (!m_ruts[map])
		{
			gl.GenTextures(1, &m_ruts[map]);
			gl.BindTexture(GL_TEXTURE_2D, m_ruts[map]);
			const std::vector<unsigned char> nothing(RUT_MAP * RUT_MAP, RUT_GROUND);
			for (int i = 0; i < RUT_LEVELS; i++)
				gl.TexImage2D(GL_TEXTURE_2D, i, GL_R8, RUT_MAP >> i, RUT_MAP >> i, 0, GL_RED, GL_UNSIGNED_BYTE, nothing.data());
			gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, RUT_LEVELS - 1);
			gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		}
		gl.BindTexture(GL_TEXTURE_2D, m_ruts[map]);
		for (int i = 0; i < count; i++)
			for (int level = 0, size = RUT_TILE; level < RUT_LEVELS; level++, size /= 2)
				gl.TexSubImage2D(GL_TEXTURE_2D, level, tiles[i].m_x * size, tiles[i].m_y * size, size, size, GL_RED, GL_UNSIGNED_BYTE, tiles[i].m_levels[level]);
		gl.ActiveTexture(GL_TEXTURE0 + s_unit);
	}
	void UseRuts(UINT map)
	{
		if (map >= MAX_RUT_MAPS || !m_ruts[map])
			return;
		FlushDraws();
		gl.ActiveTexture(GL_TEXTURE0 + RUTS_UNIT);
		gl.BindTexture(GL_TEXTURE_2D, m_ruts[map]);
		gl.ActiveTexture(GL_TEXTURE0 + s_unit);
	}
	bool HasShadowMaps() const { return true; }
	bool HasShadowMap(UINT map) const { return (m_drawnMaps & 1u << map) != 0; }
	HRESULT BeginShadowMap(UINT map, UINT size, UINT count)
	{
		FlushDraws();
		s_timer.Begin(PART_SHADOWS);
		if (!m_shadowFrame)
		{
			gl.GenFramebuffers(1, &m_shadowFrame);
			gl.GenTextures(1, &m_shadowMaps);
			gl.GenBuffers(1, &m_shadowBuffer);
		}
		if (m_mapSize != size || m_numMaps != count)
		{
			m_mapSize = size;
			m_numMaps = count;
			m_drawnMaps = 0;
			gl.ActiveTexture(GL_TEXTURE0 + SHADOW_UNIT);
			gl.BindTexture(GL_TEXTURE_2D_ARRAY, m_shadowMaps);
			gl.TexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT32F, size, size, count, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
			gl.TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			gl.TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			gl.TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			gl.TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			gl.TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
			gl.TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
			gl.ActiveTexture(GL_TEXTURE0 + s_unit);
		}
		if (!m_inShadowMap)
			m_viewportBefore = m_viewport;
		m_inShadowMap = true;
		m_drawnMaps |= 1u << map;
		m_viewport.X = m_viewport.Y = 0;
		m_viewport.Width = m_viewport.Height = size;
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_shadowFrame);
		gl.FramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, m_shadowMaps, 0, map);
		const GLenum none = GL_NONE;
		gl.DrawBuffers(1, &none);
		gl.Viewport(0, 0, size, size);
		gl.Scissor(0, 0, size, size);
		gl.Enable(GL_DEPTH_TEST);
		gl.DepthFunc(GL_LEQUAL);
		gl.DepthMask(GL_TRUE);
		gl.Disable(GL_BLEND);
		gl.Disable(GL_CULL_FACE);
		gl.Enable(GL_POLYGON_OFFSET_FILL);
		gl.PolygonOffset(2.0f, 0.0f);
		gl.ClearDepthf(1.0f);
		gl.Clear(GL_DEPTH_BUFFER_BIT);
		return D3D_OK;
	}
	void EndShadowMaps()
	{
		if (!m_inShadowMap)
			return;
		FlushDraws();
		m_inShadowMap = false;
		m_viewport = m_viewportBefore;
		m_targetChanged = m_viewportChanged = m_statesChanged = true;
		m_usedStates[0] = ~0u;
	}
	void SetShadowValues(const ShadowValues &wanted)
	{
		if (!m_shadowBuffer)
			return;
		FlushDraws();
		ShadowValues values = wanted;
		int scale = m_target == m_screen ? m_scale : 1;
		values.m_volume[2] = 1.0f / (m_viewport.Width * scale);
		values.m_volume[3] = 1.0f / (m_viewport.Height * scale);
		values.m_viewport[0] = (float)(m_viewport.X * scale);
		values.m_viewport[1] = (float)(m_viewport.Y * scale);
		SetArea(values.m_motionArea, m_viewport, 1);
		SetArea(values.m_beforeArea, m_wantedViewport, 1);
		if (!m_temporalWidth || !m_hasHistory || m_target != m_screen)
			values.m_screen[0] = 0.0f;
		for (int i = 0; i < 4 && m_temporalWidth; i++)
			values.m_beforeArea[i] /= i & 1 ? m_temporalHeight : m_temporalWidth;
		gl.BindBufferBase(GL_UNIFORM_BUFFER, SHADOW_BLOCK, m_shadowBuffer);
		gl.BufferData(GL_UNIFORM_BUFFER, sizeof(values), &values, GL_STREAM_DRAW);
	}
	// ---- Occlusion (occlusion.h) ----
	enum { DEPTH_UNIT = SUN_UNIT + 1, HIDDEN_UNIT, OCCLUSION_BLOCK = 2 };
	static void MakeMap(GLuint &map, GLuint &frame, int unit, int width, int height, GLenum format)
	{
		bool depth = format == GL_DEPTH_COMPONENT32F;
		GLenum filter = format == GL_RGBA16F ? GL_LINEAR : GL_NEAREST;
		gl.GenTextures(1, &map);
		gl.GenFramebuffers(1, &frame);
		gl.ActiveTexture(GL_TEXTURE0 + unit);
		gl.BindTexture(GL_TEXTURE_2D, map);
		gl.TexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, depth ? GL_DEPTH_COMPONENT : GL_RGBA, depth ? GL_FLOAT : GL_UNSIGNED_BYTE, NULL);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		gl.ActiveTexture(GL_TEXTURE0 + s_unit);
		gl.BindFramebuffer(GL_FRAMEBUFFER, frame);
		gl.FramebufferTexture2D(GL_FRAMEBUFFER, depth ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, map, 0);
		const GLenum none = GL_NONE;
		if (depth)
			gl.DrawBuffers(1, &none);
	}
	static std::string GetScreenText(const char *source, const char *name)
	{
		std::string text = std::string("#define ") + name + "\n" + source;
		// Places of textures and results need newer versions than this shader is for
		static const char *const removed[] = { "layout(FIRST_PLACE) ", "layout(SECOND_PLACE) ", "layout(THIRD_PLACE) ", "layout(PICTURE_PLACE) ", "layout(COORDINATES_PLACE) ", "layout(location = 0) ", " BLOCK_PLACE" };
		for (const char *part : removed)
		{
			for (size_t place; (place = text.find(part)) != std::string::npos;)
				text.erase(place, strlen(part));
		}
		return text;
	}
	// A shader for the whole viewport, from a .glsl file
	static GLuint MakeScreenProgram(const char *source, const char *name, const char *first, int firstUnit, const char *second, int secondUnit, const char *block, int place)
	{
		std::string text = GetScreenText(source, name);
		GLuint vertex = Compile(GL_VERTEX_SHADER, "void main()\n{\n	gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0);\n}\n");
		GLuint pixel = Compile(GL_FRAGMENT_SHADER, text), program = gl.CreateProgram();
		gl.AttachShader(program, vertex);
		gl.AttachShader(program, pixel);
		gl.LinkProgram(program);
		gl.DeleteShader(vertex);
		gl.DeleteShader(pixel);
		GLint linked;
		gl.GetProgramiv(program, GL_LINK_STATUS, &linked);
		if (!linked)
			fprintf(stderr, "OpenGL: the shader %s cannot be linked\n", name);
		gl.UseProgram(program);
		gl.Uniform1i(gl.GetUniformLocation(program, first), firstUnit);
		gl.Uniform1i(gl.GetUniformLocation(program, second), secondUnit);
		gl.UniformBlockBinding(program, gl.GetUniformBlockIndex(program, block), place);
		return program;
	}
	void StartScreenDraws()
	{
		if (!m_noVertices)
			gl.GenVertexArrays(1, &m_noVertices);
		gl.BindVertexArray(m_noVertices);
		gl.Disable(GL_DEPTH_TEST);
		gl.Disable(GL_CULL_FACE);
		gl.Disable(GL_BLEND);
		gl.Disable(GL_POLYGON_OFFSET_FILL);
		gl.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	}
	void EndScreenDraws()
	{
		gl.BindVertexArray(m_vertexArray);
		m_program = NULL;
		m_statesChanged = true;
		m_usedStates[0] = ~0u;
	}
	// ---- Pictures over time (temporal.h) ----
	enum { MOTION_UNIT = 12, HISTORY_UNIT, NEW_UNIT, TEMPORAL_BLOCK = 4 };		// behind MAPS_UNIT
	enum { MAP_MOTION, MAP_NEW, MAP_HISTORY, NUM_TEMPORAL_MAPS = MAP_HISTORY + 2 };
	enum { TEMPORAL_CAMERA, TEMPORAL_MIX, TEMPORAL_COPY, NUM_TEMPORAL_PROGRAMS };
	void FreeTemporalMaps()
	{
		if (!m_temporalWidth)
			return;
		gl.DeleteFramebuffers(NUM_TEMPORAL_MAPS, m_temporalFrames);
		gl.DeleteTextures(NUM_TEMPORAL_MAPS, m_temporalMaps);
		gl.DeleteRenderbuffers(1, &m_motionDepth);
		m_temporalWidth = 0;
	}
	bool BeginMotion()
	{
		if (!m_wide || !m_depthMap)
			return false;
		FlushDraws();
		s_timer.Begin(PART_DEPTH);
		int width = m_depthWidth, height = m_depthHeight;
		if (!m_temporalBuffer)
		{
			gl.GenBuffers(1, &m_temporalBuffer);
			m_temporalPrograms[TEMPORAL_CAMERA] = MakeScreenProgram(s_temporalText, "CAMERA", "first", DEPTH_UNIT, "second", HISTORY_UNIT, "Temporal", TEMPORAL_BLOCK);
			m_temporalPrograms[TEMPORAL_MIX] = MakeScreenProgram(s_temporalText, "MIX", "first", NEW_UNIT, "second", HISTORY_UNIT, "Temporal", TEMPORAL_BLOCK);
			gl.Uniform1i(gl.GetUniformLocation(m_temporalPrograms[TEMPORAL_MIX], "third"), MOTION_UNIT);
			m_temporalPrograms[TEMPORAL_COPY] = MakeScreenProgram(s_temporalText, "COPY", "first", HISTORY_UNIT, "second", NEW_UNIT, "Temporal", TEMPORAL_BLOCK);
			m_program = NULL;
		}
		if (m_temporalWidth != width || m_temporalHeight != height)
		{
			FreeTemporalMaps();
			m_temporalWidth = width;
			m_temporalHeight = height;
			for (int i = 0; i < NUM_TEMPORAL_MAPS; i++)
			{
				int scale = i == MAP_MOTION ? 1 : m_scale;
				MakeMap(m_temporalMaps[i], m_temporalFrames[i], i == MAP_MOTION ? MOTION_UNIT : i == MAP_NEW ? NEW_UNIT : HISTORY_UNIT, width * scale, height * scale, GL_RGBA16F);
			}
			// Leaves are not in the depth, and the closest one has to win
			gl.GenRenderbuffers(1, &m_motionDepth);
			gl.BindRenderbuffer(GL_RENDERBUFFER, m_motionDepth);
			gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, 0, GL_DEPTH_COMPONENT32F, width, height);
			gl.BindFramebuffer(GL_FRAMEBUFFER, m_temporalFrames[MAP_MOTION]);
			gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_motionDepth);
			m_hasHistory = false;
		}
		m_viewportBefore = m_viewport;
		m_inShadowMap = m_inDepthMap = m_inMotion = m_viewportChanged = true;
		m_depthCull = ~0u;
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_temporalFrames[MAP_MOTION]);
		gl.Scissor(0, 0, width, height);
		gl.DepthMask(GL_TRUE);
		gl.ClearDepthf(1.0f);
		gl.Clear(GL_DEPTH_BUFFER_BIT);
		return true;
	}
	static void SetArea(float *area, const D3DVIEWPORT9 &view, int scale)
	{
		area[0] = (float)view.X * scale;
		area[1] = (float)view.Y * scale;
		area[2] = (float)view.Width * scale;
		area[3] = (float)view.Height * scale;
	}
	void SetTemporalValues(TemporalValues values, const D3DVIEWPORT9 &view, int scale)
	{
		FlushDraws();
		SetArea(values.m_area, view, scale);
		values.m_look[1] = 1.0f / (m_temporalWidth * m_scale);
		values.m_look[2] = 1.0f / (m_temporalHeight * m_scale);
		values.m_look[3] = (float)m_scale;
		gl.BindBufferBase(GL_UNIFORM_BUFFER, TEMPORAL_BLOCK, m_temporalBuffer);
		gl.BufferData(GL_UNIFORM_BUFFER, sizeof(values), &values, GL_STREAM_DRAW);
	}
	void DrawCameraMotion(const TemporalValues &values)
	{
		SetTemporalValues(values, m_viewport, 1);
		m_viewportChanged = true;
		UseDepthStates();
		StartScreenDraws();
		gl.UseProgram(m_temporalPrograms[TEMPORAL_CAMERA]);
		gl.DrawArrays(GL_TRIANGLES, 0, 3);
		EndScreenDraws();
		gl.Enable(GL_DEPTH_TEST);
		gl.DepthFunc(GL_LEQUAL);
		m_depthCull = ~0u;
	}
	void SetMotion(const TemporalValues &values, bool holes)
	{
		SetTemporalValues(values, m_viewport, 1);
		m_motionHoles = holes;
	}
	void EndMotion()
	{
		m_inDepthMap = m_inMotion = false;
		EndShadowMaps();
	}
	void MixPictures(const TemporalValues &wanted, bool isFirst)
	{
		if (!m_temporalWidth || m_target != m_screen)
			return;
		FlushDraws();
		s_timer.Begin(PART_MIXED);
		if (isFirst)
			m_history ^= 1;
		s_cardClock.m_size = GetDrawnSize();
		TemporalValues values = wanted;
		if (!m_hasHistory)
			values.m_look[0] = 1.0f;
		m_hasHistory = true;
		SetArea(values.m_before, m_viewport, m_scale);
		SetTemporalValues(values, m_wantedViewport, m_scale);
		const int before = MAP_HISTORY + (m_history ^ 1), now = MAP_HISTORY + m_history;
		const D3DVIEWPORT9 &view = m_wantedViewport;
		const int left = view.X * m_scale, top = view.Y * m_scale, width = view.Width * m_scale, height = view.Height * m_scale;
		StartScreenDraws();
		if (isFirst)	// all views at once: a large one covers small ones that are not done yet
		{
			const int right = m_temporalWidth * m_scale, bottom = m_temporalHeight * m_scale;
			gl.Disable(GL_SCISSOR_TEST);
			gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_screenFrame);
			gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, m_temporalFrames[MAP_NEW]);
			gl.BlitFramebuffer(0, 0, right, bottom, 0, 0, right, bottom, GL_COLOR_BUFFER_BIT, GL_NEAREST);
			gl.Enable(GL_SCISSOR_TEST);
		}
		gl.Viewport(left, top, width, height);
		gl.Scissor(left, top, width, height);
		gl.ActiveTexture(GL_TEXTURE0 + HISTORY_UNIT);
		gl.BindTexture(GL_TEXTURE_2D, m_temporalMaps[before]);
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_temporalFrames[now]);
		gl.UseProgram(m_temporalPrograms[TEMPORAL_MIX]);
		gl.DrawArrays(GL_TRIANGLES, 0, 3);
		gl.BindTexture(GL_TEXTURE_2D, m_temporalMaps[now]);
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_screenFrame);
		gl.UseProgram(m_temporalPrograms[TEMPORAL_COPY]);
		gl.DrawArrays(GL_TRIANGLES, 0, 3);
		gl.ActiveTexture(GL_TEXTURE0 + s_unit);
		m_targetChanged = m_viewportChanged = true;
		EndScreenDraws();
	}
	// ---- Glow (glow.h) ----
	enum { GLOW_SOURCE_UNIT = HIDDEN_UNIT + 1, GLOW_UNIT, GLOW_BLOCK = 3 };
	void FreeGlowMaps()
	{
		if (!m_glowWidth)
			return;
		gl.DeleteFramebuffers(1 + NUM_GLOW_LEVELS, m_glowFrames);
		gl.DeleteTextures(1 + NUM_GLOW_LEVELS, m_glowMaps);
		m_glowWidth = 0;
	}
	void PassGlow(int program, int from, int to, const D3DVIEWPORT9 &view, GlowValues &values)
	{
		int width = m_glowWidth, height = m_glowHeight;
		// Each map is half as large as the one before
		const float target[2] = { (float)max(1, width >> to), (float)max(1, height >> to) };
		values.m_texel[0] = 1.0f / max(1, width >> from);
		values.m_texel[1] = 1.0f / max(1, height >> from);
		values.m_texel[2] = 1.0f / target[0];
		values.m_texel[3] = 1.0f / target[1];
		gl.BufferData(GL_UNIFORM_BUFFER, sizeof(values), &values, GL_STREAM_DRAW);
		gl.ActiveTexture(GL_TEXTURE0 + GLOW_SOURCE_UNIT);
		gl.BindTexture(GL_TEXTURE_2D, m_glowMaps[from]);
		gl.UseProgram(m_glowPrograms[program]);
		int left = view.X >> to, top = view.Y >> to, right = min((int)target[0], (int)((view.X + view.Width - 1) >> to) + 1), bottom = min((int)target[1], (int)((view.Y + view.Height - 1) >> to) + 1);
		gl.Viewport(left, top, right - left, bottom - top);
		gl.Scissor(left, top, right - left, bottom - top);
		gl.DrawArrays(GL_TRIANGLES, 0, 3);
	}
	void DrawGlow(const GlowValues &wanted)
	{
		if (!m_wide || m_target != m_screen)
			return;
		FlushDraws();
		s_timer.Begin(PART_GLOW);
		s_timer.m_screenPart = PART_REST;
		int width = m_parameters.BackBufferWidth * m_scale, height = m_parameters.BackBufferHeight * m_scale;
		if (!m_glowBuffer)
		{
			gl.GenBuffers(1, &m_glowBuffer);
			static const char *const names[] = { "FIRST", "DOWN", "UP", "LAST" };
			for (int i = 0; i < 4; i++)
				m_glowPrograms[i] = MakeScreenProgram(s_glowText, names[i], "source", GLOW_SOURCE_UNIT, "glow", GLOW_UNIT, "Glow", GLOW_BLOCK);
		}
		if (m_glowWidth != width || m_glowHeight != height)
		{
			FreeGlowMaps();
			m_glowWidth = width;
			m_glowHeight = height;
			for (int i = 0; i <= NUM_GLOW_LEVELS; i++)
				MakeMap(m_glowMaps[i], m_glowFrames[i], GLOW_UNIT, max(1, width >> i), max(1, height >> i), GL_RGBA16F);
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
		StartScreenDraws();
		gl.Disable(GL_SCISSOR_TEST);
		gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_screenFrame);
		gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, m_glowFrames[0]);
		int right = view.X + view.Width, bottom = view.Y + view.Height;
		gl.BlitFramebuffer(view.X, view.Y, right, bottom, view.X, view.Y, right, bottom, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		gl.Enable(GL_SCISSOR_TEST);
		gl.BindBufferBase(GL_UNIFORM_BUFFER, GLOW_BLOCK, m_glowBuffer);
		int i;
		for (i = 1; i <= NUM_GLOW_LEVELS; i++)
		{
			gl.BindFramebuffer(GL_FRAMEBUFFER, m_glowFrames[i]);
			PassGlow(i > 1, i - 1, i, view, values);
		}
		gl.Enable(GL_BLEND);
		gl.BlendFunc(GL_ONE, GL_ONE);
		for (i = NUM_GLOW_LEVELS - 1; i > 0; i--)
		{
			gl.BindFramebuffer(GL_FRAMEBUFFER, m_glowFrames[i]);
			PassGlow(2, i + 1, i, view, values);
		}
		gl.Disable(GL_BLEND);
		gl.ActiveTexture(GL_TEXTURE0 + GLOW_UNIT);
		gl.BindTexture(GL_TEXTURE_2D, m_glowMaps[1]);
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_screenFrame);
		PassGlow(3, 0, 0, view, values);
		gl.ActiveTexture(GL_TEXTURE0 + s_unit);
		m_targetChanged = m_viewportChanged = true;
		EndScreenDraws();
	}
	bool BeginDepthMap()
	{
		FlushDraws();
		s_timer.Begin(PART_DEPTH);
		UINT width = m_parameters.BackBufferWidth, height = m_parameters.BackBufferHeight;
		if (!m_occlusionBuffer)
		{
			gl.GenBuffers(1, &m_occlusionBuffer);
			static const char *const names[] = { "FIND", "USE" };
			for (int i = 0; i < 2; i++)
				m_occlusionPrograms[i] = MakeScreenProgram(s_occlusionText, names[i], "depths", DEPTH_UNIT, "hidden", HIDDEN_UNIT, "Occlusion", OCCLUSION_BLOCK);
			m_program = NULL;
		}
		if (m_depthWidth != width || m_depthHeight != height)
		{
			if (m_depthFrame)
			{
				gl.DeleteFramebuffers(1, &m_depthFrame);
				gl.DeleteFramebuffers(1, &m_hiddenFrame);
				gl.DeleteTextures(1, &m_depthMap);
				gl.DeleteTextures(1, &m_hiddenMap);
			}
			m_depthWidth = width;
			m_depthHeight = height;
			MakeMap(m_depthMap, m_depthFrame, DEPTH_UNIT, width, height, GL_DEPTH_COMPONENT32F);
			MakeMap(m_hiddenMap, m_hiddenFrame, HIDDEN_UNIT, (width + 1) / 2, (height + 1) / 2, GL_RGBA8);
		}
		m_viewportBefore = m_viewport;
		m_inShadowMap = m_inDepthMap = m_viewportChanged = true;
		m_depthCull = ~0u;
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_depthFrame);
		gl.Viewport(0, 0, width, height);
		gl.Scissor(0, 0, width, height);
		gl.Enable(GL_DEPTH_TEST);
		gl.DepthFunc(GL_LEQUAL);
		gl.DepthMask(GL_TRUE);
		gl.Disable(GL_BLEND);
		gl.Disable(GL_POLYGON_OFFSET_FILL);
		gl.ClearDepthf(1.0f);
		gl.Clear(GL_DEPTH_BUFFER_BIT);
		return true;
	}
	void EndDepthMap()
	{
		m_inDepthMap = false;
		EndShadowMaps();
	}
	void UseDepthStates()
	{
		if (m_viewportChanged)
		{
			FlushDraws();
			gl.Viewport(m_viewport.X, m_viewport.Y, m_viewport.Width, m_viewport.Height);
			gl.Scissor(m_viewport.X, m_viewport.Y, m_viewport.Width, m_viewport.Height);
			m_viewportChanged = false;
		}
		if (m_depthCull != m_states[D3DRS_CULLMODE])
		{
			FlushDraws();
			m_depthCull = m_states[D3DRS_CULLMODE];
			UseCull();
		}
	}
	void SetDepthValues(const OcclusionValues &wanted)
	{
		if (!m_occlusionBuffer)
			return;
		FlushDraws();
		OcclusionValues values = wanted;
		const float area[4] = { (float)m_viewport.X, (float)m_viewport.Y, (float)m_viewport.Width, (float)m_viewport.Height };
		memcpy(values.m_area, area, sizeof(area));
		values.m_scale[0] = (float)(m_target == m_screen ? m_scale : 1);
		values.m_scale[2] = 1.0f / (values.m_scale[0] * m_depthWidth);
		values.m_scale[3] = 1.0f / (values.m_scale[0] * m_depthHeight);
		gl.BindBufferBase(GL_UNIFORM_BUFFER, OCCLUSION_BLOCK, m_occlusionBuffer);
		gl.BufferData(GL_UNIFORM_BUFFER, sizeof(values), &values, GL_STREAM_DRAW);
	}
	void DrawOcclusion(const OcclusionValues &wanted)
	{
		SetDepthValues(wanted);
		s_timer.Begin(PART_OCCLUSION);
		StartScreenDraws();
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_hiddenFrame);
		int left = m_viewport.X / 2, top = m_viewport.Y / 2, width = (m_viewport.X + m_viewport.Width + 1) / 2 - left, height = (m_viewport.Y + m_viewport.Height + 1) / 2 - top;
		gl.Viewport(left, top, width, height);
		gl.Scissor(left, top, width, height);
		gl.UseProgram(m_occlusionPrograms[0]);
		gl.DrawArrays(GL_TRIANGLES, 0, 3);
		m_targetChanged = m_viewportChanged = true;
		UseTarget();
		gl.Enable(GL_BLEND);
		gl.BlendFunc(GL_ZERO, GL_SRC_COLOR);
		gl.UseProgram(m_occlusionPrograms[1]);
		gl.DrawArrays(GL_TRIANGLES, 0, 3);
		s_timer.Begin(s_timer.m_screenPart);
		EndScreenDraws();
	}
	// ---- Sunbeams (air.h) ----
	enum { AIR_BLOCK = 5 };
	void DrawAir(const AirValues &wanted, int firstMap)
	{
		if (!m_shadowMaps || !m_hiddenMap || m_target != m_screen)
			return;
		FlushDraws();
		if (!m_airBuffer)
		{
			gl.GenBuffers(1, &m_airBuffer);
			m_airPrograms[0] = MakeScreenProgram(s_airText, "FIND", "third", SHADOW_UNIT, "second", HIDDEN_UNIT, "Air", AIR_BLOCK);
			m_airPrograms[1] = MakeScreenProgram(s_airText, "USE", "first", DEPTH_UNIT, "second", HIDDEN_UNIT, "Air", AIR_BLOCK);
		}
		s_timer.Begin(PART_OCCLUSION);
		AirValues values = wanted;
		SetArea(values.m_area, m_viewport, 1);
		values.m_look[0] = (float)m_scale;
		for (int i = 0; i < NUM_AIR_MAPS; i++)
			values.m_tiles[i][0] = (float)(firstMap + i);
		gl.BindBufferBase(GL_UNIFORM_BUFFER, AIR_BLOCK, m_airBuffer);
		gl.BufferData(GL_UNIFORM_BUFFER, sizeof(values), &values, GL_STREAM_DRAW);
		StartScreenDraws();
		gl.BindFramebuffer(GL_FRAMEBUFFER, m_hiddenFrame);
		int left = m_viewport.X / 2, top = m_viewport.Y / 2, width = (m_viewport.X + m_viewport.Width + 1) / 2 - left, height = (m_viewport.Y + m_viewport.Height + 1) / 2 - top;
		gl.Viewport(left, top, width, height);
		gl.Scissor(left, top, width, height);
		for (int i = 0; i < 2; i++)
		{
			if (i)
			{
				m_targetChanged = m_viewportChanged = true;
				UseTarget();
				gl.Enable(GL_BLEND);
				gl.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
			}
			gl.UseProgram(m_airPrograms[i]);
			gl.Uniform1i(gl.GetUniformLocation(m_airPrograms[i], "first"), values.m_look[1] > 0.0f ? (int)MOTION_UNIT : (int)DEPTH_UNIT);
			gl.DrawArrays(GL_TRIANGLES, 0, 3);
		}
		s_timer.Begin(s_timer.m_screenPart);
		EndScreenDraws();
	}
	// In a map everything with holes or edges in its texture has them where it is less than half there
	bool HasHoles() const { return m_states[D3DRS_ALPHABLENDENABLE] || (m_states[D3DRS_ALPHATESTENABLE] && m_states[D3DRS_ALPHAFUNC] != D3DCMP_ALWAYS); }
	int GetAlphaFunction() const
	{
		if (m_inShadowMap)
			return HasHoles() ? D3DCMP_GREATEREQUAL : D3DCMP_ALWAYS;
		return m_states[D3DRS_ALPHATESTENABLE] ? m_states[D3DRS_ALPHAFUNC] : D3DCMP_ALWAYS;
	}
	int GetAlphaReference() const { return m_inShadowMap ? 128 : m_states[D3DRS_ALPHAREF] & 255; }

	void Collect(D3DPRIMITIVETYPE type, bool indexed, UINT start, INT base, UINT count)
	{
		size_t size = (NUM_PIXEL_CONSTANTS + 1 + m_program->m_numVertexConstants) * 16, place;
		float (*constants)[4] = (float (*)[4])s_collector.Allocate(size, place);
		memcpy(constants, m_pixelConstants, sizeof(m_pixelConstants));
		float *others = constants[NUM_PIXEL_CONSTANTS];
		others[0] = 1.0f / GetPixels().Width;
		others[1] = 1.0f / GetPixels().Height;
		others[2] = (float)GetAlphaFunction();
		others[3] = (float)GetAlphaReference();
		memcpy(constants + NUM_PIXEL_CONSTANTS + 1, m_vertexConstants, m_program->m_numVertexConstants * 16);
		s_counts.m_constants += m_program->m_numVertexConstants;
		Collector::Command command = { GetNumVertices(type, count), 1, start, (GLuint)base, (GLuint)(place / 16) };
		if (!indexed)
			command.m_vertex = command.m_constants;
		s_collector.Add(GetPrimitive(type), indexed, command);
	}

	static GLenum GetPrimitive(D3DPRIMITIVETYPE type)
	{
		static const GLenum types[] = { GL_POINTS, GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN };
		return types[type];
	}
	static UINT GetNumVertices(D3DPRIMITIVETYPE type, UINT count)
	{
		switch (type)
		{
		case D3DPT_LINELIST: return count * 2;
		case D3DPT_LINESTRIP: return count + 1;
		case D3DPT_TRIANGLELIST: return count * 3;
		case D3DPT_TRIANGLESTRIP: case D3DPT_TRIANGLEFAN: return count + 2;
		default: return count;
		}
	}

	// Binds the picture that is drawn into
	void UseTarget()
	{
		if (m_targetChanged)
		{
			FlushDraws();
			if (s_timer.m_part != PART_OCCLUSION)
				s_timer.Begin(m_target == m_screen ? s_timer.m_screenPart : PART_MAPS);
			gl.BindFramebuffer(GL_FRAMEBUFFER, m_drawFrame);
			s_counts.m_targets++;
			if (GlSurface *surface = dynamic_cast<GlSurface *>(m_target))
				gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, surface->m_buffer);
			else if (GlTexture *texture = (GlTexture *)static_cast<MemorySurface *>(m_target)->m_owner)
			{
				SelectUnit(0);
				texture->Use();
				GLenum target = GL_TEXTURE_2D;
				for (size_t i = 0; texture->m_target == GL_TEXTURE_CUBE_MAP && i < texture->m_levels.m_surfaces.size(); i++)
				{
					if (texture->m_levels.m_surfaces[i] == m_target)
						target = GL_TEXTURE_CUBE_MAP_POSITIVE_X + i / texture->m_levels.m_count;
				}
				gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, texture->m_texture, 0);
			}
			GlSurface *depth = dynamic_cast<GlSurface *>(m_depth);
			gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth ? depth->m_buffer : 0);
			static bool shown;
			GLenum status = gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
			if (status != GL_FRAMEBUFFER_COMPLETE && !shown)
			{
				fprintf(stderr, "OpenGL: cannot draw into this picture, 0x%x\n", status);
				shown = true;
			}
			m_targetChanged = false;
			m_statesChanged = true;
			m_usedStates[0] = ~0u;
		}
		if (m_viewportChanged)
		{
			FlushDraws();
			int scale = m_target == m_screen ? m_scale : 1;
			gl.Viewport(m_viewport.X * scale, m_viewport.Y * scale, m_viewport.Width * scale, m_viewport.Height * scale);
			gl.Scissor(m_viewport.X * scale, m_viewport.Y * scale, m_viewport.Width * scale, m_viewport.Height * scale);
			m_viewportChanged = false;
		}
	}
	static GLenum GetFunction(DWORD function) { return GL_NEVER + function - D3DCMP_NEVER; }
	static GLenum GetBlend(DWORD blend)
	{
		static const GLenum blends[] = { GL_ONE, GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA,
			GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR };
		return blends[blend < 11 ? blend : 0];
	}
	static void Enable(GLenum what, bool enable) { enable ? gl.Enable(what) : gl.Disable(what); }
	void UseColorMask()
	{
		DWORD mask = m_states[D3DRS_COLORWRITEENABLE];
		gl.ColorMask((mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0, (mask & 8) != 0);
	}
	void UseCull()
	{
		// The picture stands upside down, so what turns clockwise in Direct3D turns the other way here, and with GL_CW that is the back
		Enable(GL_CULL_FACE, m_states[D3DRS_CULLMODE] != D3DCULL_NONE);
		gl.CullFace(m_states[D3DRS_CULLMODE] == D3DCULL_CW ? GL_BACK : GL_FRONT);
	}
	void UseStates()
	{
		if (!m_statesChanged)
			return;
		m_statesChanged = false;
		// The game often sets a state and takes it back before it draws
		const DWORD states[NUM_USED_STATES] = { m_states[D3DRS_ZENABLE] && m_depth, m_states[D3DRS_ZWRITEENABLE], m_states[D3DRS_ZFUNC], m_states[D3DRS_ALPHABLENDENABLE], m_states[D3DRS_SRCBLEND],
			m_states[D3DRS_DESTBLEND], m_states[D3DRS_CULLMODE], m_states[D3DRS_DEPTHBIAS], m_states[D3DRS_SLOPESCALEDEPTHBIAS], m_states[D3DRS_COLORWRITEENABLE] };
		if (!memcmp(states, m_usedStates, sizeof(states)))
			return;
		memcpy(m_usedStates, states, sizeof(states));
		FlushDraws();
		Enable(GL_DEPTH_TEST, m_states[D3DRS_ZENABLE] && m_depth);
		gl.DepthMask(m_states[D3DRS_ZWRITEENABLE] != 0);
		UseColorMask();
		gl.DepthFunc(GetFunction(m_states[D3DRS_ZFUNC]));
		Enable(GL_BLEND, m_states[D3DRS_ALPHABLENDENABLE]);
		gl.BlendFunc(GetBlend(m_states[D3DRS_SRCBLEND]), GetBlend(m_states[D3DRS_DESTBLEND]));
		UseCull();
		float bias, slope;
		memcpy(&bias, &m_states[D3DRS_DEPTHBIAS], 4);
		memcpy(&slope, &m_states[D3DRS_SLOPESCALEDEPTHBIAS], 4);
		Enable(GL_POLYGON_OFFSET_FILL, bias != 0.0f || slope != 0.0f);
		gl.PolygonOffset(slope, bias * 16777216.0f);
	}
	void UseSampler(int i, bool cube)
	{
		DWORD states[NUM_SAMPLER_STATES];
		memcpy(states, m_samplerStates[i], sizeof(states));
		// Direct3D 9 never repeats the side of a cube, whatever the game has set for flat textures: at its edges the opposite one would shine through
		if (cube)
			states[D3DSAMP_ADDRESSU] = states[D3DSAMP_ADDRESSV] = states[D3DSAMP_ADDRESSW] = D3DTADDRESS_CLAMP;
		if (!memcmp(states, m_usedSamplerStates[i], sizeof(m_usedSamplerStates[i])))
			return;
		memcpy(m_usedSamplerStates[i], states, sizeof(m_usedSamplerStates[i]));
		FlushDraws();
		static const GLenum addresses[] = { GL_REPEAT, GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE };
		GLuint sampler = m_samplers[i];
		gl.SamplerParameteri(sampler, GL_TEXTURE_WRAP_S, addresses[states[D3DSAMP_ADDRESSU] & 3]);
		gl.SamplerParameteri(sampler, GL_TEXTURE_WRAP_T, addresses[states[D3DSAMP_ADDRESSV] & 3]);
		gl.SamplerParameteri(sampler, GL_TEXTURE_WRAP_R, addresses[states[D3DSAMP_ADDRESSW] & 3]);
		bool linear = states[D3DSAMP_MINFILTER] >= D3DTEXF_LINEAR;
		static const GLenum filters[2][3] = { { GL_NEAREST, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST_MIPMAP_LINEAR }, { GL_LINEAR, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR_MIPMAP_LINEAR } };
		gl.SamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, filters[linear][min(states[D3DSAMP_MIPFILTER], (DWORD)2)]);
		gl.SamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, states[D3DSAMP_MAGFILTER] >= D3DTEXF_LINEAR ? GL_LINEAR : GL_NEAREST);
		if (s_maxAnisotropy > 1)
			gl.SamplerParameteri(sampler, GL_TEXTURE_MAX_ANISOTROPY_EXT, states[D3DSAMP_MINFILTER] == D3DTEXF_ANISOTROPIC ? min((int)states[D3DSAMP_MAXANISOTROPY], s_maxAnisotropy) : 1);
	}

	enum { ALPHA_TEST = 1 << NUM_SAMPLERS, RECEIVER = ALPHA_TEST << 1, MATERIAL = RECEIVER << 4, MIRROR = MATERIAL << 9, MOTION = MIRROR << 1, MOTION_HOLES = MOTION << 1, SURROUNDINGS_UNIT = GLOW_UNIT + 1, MAPS_UNIT };
	static int GetReceiver(unsigned int cubes) { return cubes / RECEIVER & 15; }
	Program &FindProgram(bool onScreen, unsigned int cubes)
	{
		ProgramKey key = { onScreen ? NULL : m_vertexShader, m_pixelShader, cubes };
		Program &program = m_programs[key];
		if (program.m_program)
			return program;
		std::string vertexText = onScreen ? WriteScreenVertexShader() : m_vertexShader->m_text, pixelText = WritePixelShader(m_pixelShader->m_code, cubes, (cubes & ALPHA_TEST) != 0, GetReceiver(cubes), m_relief, cubes / MATERIAL & 511, (cubes & MIRROR) != 0);
		if (cubes & MOTION)
			pixelText = GetScreenText(s_temporalText, cubes & MOTION_HOLES ? "HOLES" : "OBJECT");
		if (s_collector.m_on)
		{
			vertexText = UseCollectedConstants(vertexText, false);
			pixelText = UseCollectedConstants(pixelText, true);
		}
		GLuint vertex = Compile(GL_VERTEX_SHADER, vertexText), pixel = Compile(GL_FRAGMENT_SHADER, pixelText);
		GLuint made = program.m_program = gl.CreateProgram();
		gl.AttachShader(made, vertex);
		gl.AttachShader(made, pixel);
		static const char *inputs[NUM_INPUTS] = { "v0", "v1", "v2bgra", "v3", "v4" };
		for (int i = 0; i < NUM_INPUTS; i++)
			gl.BindAttribLocation(made, i, inputs[i]);
		gl.LinkProgram(made);
		GLint linked;
		gl.GetProgramiv(made, GL_LINK_STATUS, &linked);
		if (!linked)
		{
			char log[2048] = "";
			gl.GetProgramInfoLog(made, sizeof(log), NULL, log);
			fprintf(stderr, "OpenGL: %s\n", log);
		}
		gl.DeleteShader(vertex);
		gl.DeleteShader(pixel);
		FlushDraws();
		gl.UseProgram(made);
		m_program = NULL;
		program.m_vertexConstants = gl.GetUniformLocation(made, "vc");
		program.m_pixelConstants = gl.GetUniformLocation(made, "pc");
		program.m_pixel = gl.GetUniformLocation(made, "pixel");
		program.m_alphaFunction = gl.GetUniformLocation(made, "alphaFunction");
		program.m_alphaReference = gl.GetUniformLocation(made, "alphaReference");
		program.m_numVertexConstants = onScreen ? 0 : m_vertexShader->m_numConstants;
		for (int i = 0; i < NUM_SAMPLERS; i++)
		{
			char name[3] = { 's', (char)('0' + i), 0 };
			gl.Uniform1i(gl.GetUniformLocation(made, name), i);
		}
		if (cubes & MOTION)
		{
			gl.Uniform1i(gl.GetUniformLocation(made, "first"), DEPTH_UNIT);
			gl.UniformBlockBinding(made, gl.GetUniformBlockIndex(made, "Temporal"), TEMPORAL_BLOCK);
		}
		else if (HasSoftEdges(GetReceiver(cubes)))
		{
			gl.Uniform1i(gl.GetUniformLocation(made, "depths"), DEPTH_UNIT);
			gl.UniformBlockBinding(made, gl.GetUniformBlockIndex(made, "Occlusion"), OCCLUSION_BLOCK);
		}
		else if (GetReceiver(cubes) && GetReceiver(cubes) < SHADOWS_EDGES)
		{
			gl.Uniform1i(gl.GetUniformLocation(made, "surroundings"), SURROUNDINGS_UNIT);
			gl.Uniform1i(gl.GetUniformLocation(made, "maps"), MAPS_UNIT);
			gl.Uniform1i(gl.GetUniformLocation(made, "motion"), MOTION_UNIT);
			gl.Uniform1i(gl.GetUniformLocation(made, "depths"), DEPTH_UNIT);
			gl.Uniform1i(gl.GetUniformLocation(made, "pictureBefore"), HISTORY_UNIT);		// where MixPictures leaves the last one
			gl.Uniform1i(gl.GetUniformLocation(made, "shadowMaps"), SHADOW_UNIT);
			gl.Uniform1i(gl.GetUniformLocation(made, "sunMap"), SUN_UNIT);
			gl.Uniform1i(gl.GetUniformLocation(made, "ruts"), RUTS_UNIT);
			GLuint block = gl.GetUniformBlockIndex(made, "Shadows");
			if (block != GL_INVALID_INDEX)		// a surface without light in its shader has none
				gl.UniformBlockBinding(made, block, SHADOW_BLOCK);
		}
		return program;
	}

	// Where the inputs of the vertex shader are in the bound buffer
	void UseLayout(const VertexDeclaration &declaration, int firstVertex)
	{
		FlushDraws();
		m_layoutChanged = false;
		m_firstVertex = firstVertex;
		s_counts.m_layouts++;
		unsigned int inputs = 0;
		m_onScreen = false;
		for (const D3DVERTEXELEMENT9 &element : declaration.m_elements)
		{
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
			if (input >= NUM_INPUTS)
				continue;
			bool color = element.Type == D3DDECLTYPE_D3DCOLOR;
			inputs |= 1 << input;
			gl.VertexAttribPointer(input, color ? 4 : element.Type + 1, color ? GL_UNSIGNED_BYTE : GL_FLOAT, color, m_stride,
				(const void *)(size_t)(m_streamOffset + firstVertex * (int)m_stride + element.Offset));
		}
		UINT normals = static_cast<GlVertexBuffer *>(m_vertices)->m_normals;		// that no declaration tells of, see normals.h
		if (normals && !(inputs & 1 << INPUT_NORMAL))
		{
			inputs |= 1 << INPUT_NORMAL;
			gl.VertexAttribPointer(INPUT_NORMAL, 3, GL_FLOAT, false, m_stride, (const void *)(size_t)(m_streamOffset + firstVertex * (int)m_stride + normals));
		}
		for (int i = 0; i < NUM_INPUTS; i++)
		{
			if ((inputs ^ m_inputs) & 1 << i)
				inputs & 1 << i ? gl.EnableVertexAttribArray(i) : gl.DisableVertexAttribArray(i);
		}
		m_inputs = inputs;
	}

	// Everything that has to be there before a call that draws
	bool Prepare(int firstVertex)
	{
		VertexDeclaration *declaration = static_cast<VertexDeclaration *>(m_declaration);
		if (!m_vertices || !declaration || !m_vertexShader || !m_pixelShader)
			return false;
		s_counts.m_draws++;
		if (!m_inShadowMap)
		{
			UseTarget();
			UseStates();
		}
		else if (m_inDepthMap)
			UseDepthStates();
		unsigned int cubes = 0;
		for (int i = 0; i < NUM_SAMPLERS; i++)
		{
			GlTexture *texture = GetGlTexture(m_textures[i]);
			SelectUnit(i);
			if (texture)
			{
				texture->Use();
				if (texture->m_target == GL_TEXTURE_CUBE_MAP)
					cubes |= 1 << i;
			}
			else
				BindTexture(GL_TEXTURE_2D, 0);
			if ((m_samplersChanged | (cubes ^ m_boundCubes)) & 1 << i)
				UseSampler(i, (cubes & 1 << i) != 0);
		}
		m_samplersChanged = 0;
		m_boundCubes = cubes;
		if (GetAlphaFunction() != D3DCMP_ALWAYS)
			cubes |= ALPHA_TEST;
		if (!m_inShadowMap && (HasSoftEdges(m_states[D3DRS_PORT_SHADOWS]) ? m_occlusionBuffer : m_shadowBuffer))
		{
			cubes |= m_states[D3DRS_PORT_SHADOWS] * RECEIVER;
			if (m_states[D3DRS_PORT_SHADOWS] < SHADOWS_EDGES && m_states[D3DRS_PORT_SHADOWS])
			{
				const int stage = GetMaterialTexture(m_states[D3DRS_PORT_SHADOWS]);
				const IDirect3DBaseTexture9 *surface = m_textures[stage];
				cubes |= (m_materials ? 1 + (surface ? surface->m_material : 0) : 0) * MATERIAL | (m_surroundings ? MIRROR : 0);
				if (surface && surface->m_maps)
				{
					SelectUnit(MAPS_UNIT);
					GetGlTexture(surface->m_maps)->Use();
					if (m_mapsStage != stage)		// repeats and is filtered as the texture that it belongs to
					{
						FlushDraws();
						gl.BindSampler(MAPS_UNIT, m_samplers[stage]);
						m_mapsStage = stage;
					}
				}
			}
		}
		else if (m_inShadowMap && m_states[D3DRS_PORT_SHADOWS] == SHADOWS_SOFT)
			cubes = (cubes & ~ALPHA_TEST) | SHADOWS_SOFT * RECEIVER;
		if (m_inMotion)
			cubes = (cubes & (ALPHA_TEST - 1)) | MOTION | (m_motionHoles ? MOTION_HOLES : 0);

		static_cast<GlVertexBuffer *>(m_vertices)->Use();
		if (m_layoutChanged || m_firstVertex != firstVertex)
			UseLayout(*declaration, firstVertex);

		Program &program = FindProgram(m_onScreen, cubes);
		if (m_program != &program)
		{
			FlushDraws();
			gl.UseProgram(program.m_program);
			s_counts.m_programs++;
			m_program = &program;
			// The sides of a cube are mixed at their edges only where the surroundings are read: Direct3D 9 does not do that, and it would change the original
			if (m_crossesSides != (m_canCrossSides && (cubes & MIRROR)))
			{
				m_crossesSides = !m_crossesSides;
				m_crossesSides ? gl.Enable(GL_TEXTURE_CUBE_MAP_SEAMLESS) : gl.Disable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
			}
		}
		if (s_collector.m_on)
			return true;
		if (program.m_vertexVersion != m_vertexVersion && program.m_numVertexConstants)
		{
			gl.Uniform4fv(program.m_vertexConstants, program.m_numVertexConstants, m_vertexConstants[0]);
			program.m_vertexVersion = m_vertexVersion;
			s_counts.m_constants += program.m_numVertexConstants;
		}
		if (program.m_pixelVersion != m_pixelVersion)
		{
			gl.Uniform4fv(program.m_pixelConstants, NUM_PIXEL_CONSTANTS, m_pixelConstants[0]);
			program.m_pixelVersion = m_pixelVersion;
		}
		int function = GetAlphaFunction(), reference = GetAlphaReference();
		if (program.m_lastAlphaFunction != function)
			gl.Uniform1i(program.m_alphaFunction, program.m_lastAlphaFunction = function);
		if (program.m_lastAlphaReference != reference)
			gl.Uniform1f(program.m_alphaReference, program.m_lastAlphaReference = reference);
		float pixel[2] = { 1.0f / GetPixels().Width, 1.0f / GetPixels().Height };
		if (memcmp(pixel, program.m_lastPixel, sizeof(pixel)))
		{
			gl.Uniform2f(program.m_pixel, pixel[0], pixel[1]);
			memcpy(program.m_lastPixel, pixel, sizeof(pixel));
		}
		return true;
	}

	static const int NUM_RENDER_STATES = 210, NUM_SAMPLER_STATES = 14;
	D3DPRESENT_PARAMETERS m_parameters;
	GlSurface *m_screen = NULL, *m_mixed = NULL, *m_small = NULL;	// the last one to read a picture that was drawn larger
	GLuint m_smallFrame = 0;
	int m_scale = 1;
	float m_sceneSize = 1.0f;
	D3DVIEWPORT9 m_wantedViewport = {};
	float m_levelsFor = 0.0f;
	GLuint m_vertexArray = 0, m_drawFrame = 0, m_screenFrame = 0, m_mixedFrame = 0, m_samplers[NUM_SAMPLERS];
	IDirect3DSurface9 *m_target = NULL, *m_depth = NULL;
	D3DVIEWPORT9 m_viewport = {};
	GLsync m_shown = NULL;
	bool m_targetChanged = true, m_viewportChanged = true, m_statesChanged = true;
	bool m_layoutChanged = true, m_onScreen = false;	// the declaration has positions on the screen
	int m_firstVertex = 0;
	PFNGLDRAWELEMENTSBASEVERTEXPROC m_drawFromVertex = NULL;
	unsigned int m_samplersChanged = ~0u, m_inputs = 0;
	DWORD m_states[NUM_RENDER_STATES] = {}, m_samplerStates[NUM_SAMPLERS][NUM_SAMPLER_STATES] = {};
	enum { NUM_USED_STATES = 10 };
	unsigned int m_boundCubes = 0;
	DWORD m_usedStates[NUM_USED_STATES] = { ~0u }, m_usedSamplerStates[NUM_SAMPLERS][NUM_SAMPLER_STATES] = { { ~0u }, { ~0u }, { ~0u }, { ~0u } };	// what OpenGL has
	IDirect3DBaseTexture9 *m_textures[NUM_SAMPLERS] = {};
	IDirect3DVertexBuffer9 *m_vertices = NULL;
	IDirect3DIndexBuffer9 *m_indices = NULL;
	IDirect3DVertexDeclaration9 *m_declaration = NULL;
	UINT m_streamOffset = 0, m_stride = 0;
	GlVertexShader *m_vertexShader = NULL;
	GlPixelShader *m_pixelShader = NULL;
	float m_vertexConstants[NUM_VERTEX_CONSTANTS][4] = {}, m_pixelConstants[NUM_PIXEL_CONSTANTS][4] = {};
	unsigned int m_vertexVersion = 1, m_pixelVersion = 1;
	std::map<ProgramKey, Program> m_programs;
	Program *m_program = NULL;
	GLuint m_shadowFrame = 0, m_shadowMaps = 0, m_shadowBuffer = 0, m_sunMap = 0, m_ruts[MAX_RUT_MAPS] = {};
	bool m_inShadowMap = false;
	unsigned int m_drawnMaps = 0, m_mapSize = 0, m_numMaps = 0;
	GLuint m_depthFrame = 0, m_depthMap = 0, m_hiddenFrame = 0, m_hiddenMap = 0, m_occlusionBuffer = 0, m_noVertices = 0, m_occlusionPrograms[2] = {};
	UINT m_depthWidth = 0, m_depthHeight = 0;
	bool m_inDepthMap = false, m_inMotion = false, m_motionHoles = false;
	GLuint m_temporalBuffer = 0, m_motionDepth = 0, m_temporalMaps[NUM_TEMPORAL_MAPS] = {}, m_temporalFrames[NUM_TEMPORAL_MAPS] = {}, m_temporalPrograms[NUM_TEMPORAL_PROGRAMS] = {};
	GLuint m_airBuffer = 0, m_airPrograms[2] = {};
	int m_temporalWidth = 0, m_temporalHeight = 0, m_history = 0;		// the last one says which of the two is new
	bool m_hasHistory = false;
	bool m_wide = false;		// the screen has 16 bits a colour
	bool m_relief = false, m_materials = false;		// options
	bool m_surroundings = false;
	int m_mapsStage = -1;
	bool m_canCrossSides = false, m_crossesSides = false;
	GLuint m_glowBuffer = 0, m_glowMaps[1 + NUM_GLOW_LEVELS] = {}, m_glowFrames[1 + NUM_GLOW_LEVELS] = {}, m_glowPrograms[4] = {};
	int m_glowWidth = 0, m_glowHeight = 0;
	DWORD m_depthCull = 0;
	D3DVIEWPORT9 m_viewportBefore = {};
};
}

IDirect3DDevice9 *CreateGlDevice(HWND window, const D3DPRESENT_PARAMETERS &parameters)
{
	if (!OpenGlWindow(window) || !LoadFunctions())
		return NULL;
	s_open = true;
	return new GlDevice(parameters);
}
