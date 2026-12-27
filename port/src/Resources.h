// Direct3D objects in memory. The renderer without a picture uses them as they are, the others copy them to the graphics card.
#ifndef PORT_RESOURCES_H
#define PORT_RESOURCES_H

#include <vector>
#include <d3d9.h>

template <class T> struct Counted : T
{
	ULONG AddRef() { return ++m_users; }
	ULONG Release()
	{
		ULONG users = --m_users;
		if (!users)
			delete this;
		return users;
	}
	virtual ~Counted() {}
	ULONG m_users = 1;
};

template <class T> void SetReference(T *&current, T *object)
{
	if (object)
		object->AddRef();
	if (current)
		current->Release();
	current = object;
}

// The PSP has little memory. When it only compares with a recording, buffers and textures share a piece that nobody looks at. NULL: they need their own
void *GetUnusedMemory(size_t size);

template <class T> struct MemoryBuffer : Counted<T>
{
	explicit MemoryBuffer(UINT size) : m_memory(GetUnusedMemory(size) ? 0 : size) {}
	HRESULT Lock(UINT offset, UINT size, void **data, DWORD flags)
	{
#ifdef __PSP__
		if ((*data = GetUnusedMemory(offset + size)))
			return D3D_OK;
#endif
		if (!size)
			size = m_memory.size() - min(offset, (UINT)m_memory.size());	// up to the end
		if (offset + size > m_memory.size())
			return D3DERR_INVALIDCALL;
		*data = m_memory.data() + offset;
		if (!(flags & D3DLOCK_READONLY))
		{
			m_changedFrom = min(m_changedFrom, offset);
			m_changedTo = max(m_changedTo, offset + size);
			m_discarded |= (flags & D3DLOCK_DISCARD) != 0;
			m_overwritten |= !(flags & (D3DLOCK_DISCARD | D3DLOCK_NOOVERWRITE));
		}
		return D3D_OK;
	}
	HRESULT Unlock() { return D3D_OK; }

	std::vector<char> m_memory;
	UINT m_changedFrom = ~0u, m_changedTo = 0;	// what the graphics card does not have yet
	bool m_discarded = false;					// the old content is not needed any more
	bool m_overwritten = false;					// a part may have changed that the graphics card still reads
};

bool IsCompressed(D3DFORMAT format);
UINT GetPixelSize(D3DFORMAT format);	// in bytes, for a compressed format a block of 4 by 4 pixels

struct MemorySurface : Counted<IDirect3DSurface9>
{
	MemorySurface(UINT width, UINT height, D3DFORMAT format, DWORD usage = 0, D3DPOOL pool = D3DPOOL_DEFAULT);
	HRESULT GetDesc(D3DSURFACE_DESC *desc) { *desc = m_desc; return D3D_OK; }
	HRESULT LockRect(D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags);
	HRESULT UnlockRect()
	{
		if (m_isUnused)
			std::vector<char>().swap(m_memory);
		return D3D_OK;
	}
	UINT GetNumRows() const { return m_compressed ? (m_desc.Height + 3) / 4 : m_desc.Height; }

	D3DSURFACE_DESC m_desc;
	bool m_compressed;
	UINT m_unitSize, m_pitch;
	std::vector<char> m_memory;		// empty until someone needs it
	bool m_isUnused = false;		// nobody looks at it, so it needs memory only while it is filled
	bool m_changed = false;			// the graphics card does not have the memory yet
	void *m_owner = NULL;			// the texture of the renderer that it is a level of
};

// All levels of a texture, for a cube of all faces
struct SurfaceLevels
{
	SurfaceLevels(UINT width, UINT height, UINT count, UINT faces, DWORD usage, D3DFORMAT format, D3DPOOL pool);
	~SurfaceLevels();
	MemorySurface *Get(UINT level, UINT face = 0) { return level < m_count ? m_surfaces[face * m_count + level] : NULL; }
	HRESULT GetDesc(UINT level, D3DSURFACE_DESC *desc, D3DRESOURCETYPE type);
	HRESULT GetSurface(UINT level, UINT face, IDirect3DSurface9 **surface);
	HRESULT Lock(UINT level, UINT face, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags);
	bool IsChanged() const;
	void CopyFrom(const SurfaceLevels &source);	// the levels that both have

	UINT m_count = 0;
	std::vector<MemorySurface *> m_surfaces;
};

struct MemoryTexture : Counted<IDirect3DTexture9>
{
	MemoryTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : m_levels(width, height, levels, 1, usage, format, pool) {}
	D3DRESOURCETYPE GetType() { return D3DRTYPE_TEXTURE; }
	DWORD GetLevelCount() { return m_levels.m_count; }
	HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) { return m_levels.GetDesc(level, desc, D3DRTYPE_TEXTURE); }
	HRESULT GetSurfaceLevel(UINT level, IDirect3DSurface9 **surface) { return m_levels.GetSurface(level, 0, surface); }
	HRESULT LockRect(UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags) { return m_levels.Lock(level, 0, locked, rect, flags); }
	HRESULT UnlockRect(UINT) { return D3D_OK; }
	SurfaceLevels m_levels;
};
struct MemoryCubeTexture : Counted<IDirect3DCubeTexture9>
{
	MemoryCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : m_levels(edge, edge, levels, 6, usage, format, pool) {}
	D3DRESOURCETYPE GetType() { return D3DRTYPE_CUBETEXTURE; }
	DWORD GetLevelCount() { return m_levels.m_count; }
	HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) { return m_levels.GetDesc(level, desc, D3DRTYPE_CUBETEXTURE); }
	HRESULT GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT level, IDirect3DSurface9 **surface) { return m_levels.GetSurface(level, face, surface); }
	HRESULT LockRect(D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags) { return m_levels.Lock(level, face, locked, rect, flags); }
	HRESULT UnlockRect(D3DCUBEMAP_FACES face, UINT level)
	{
		MemorySurface *surface = m_levels.Get(level, face);
		return surface ? surface->UnlockRect() : D3DERR_INVALIDCALL;
	}
	SurfaceLevels m_levels;
};

struct VertexDeclaration : Counted<IDirect3DVertexDeclaration9>
{
	explicit VertexDeclaration(const D3DVERTEXELEMENT9 *elements)
	{
		while (elements->Stream != 0xFF)
			m_elements.push_back(*elements++);
	}
	std::vector<D3DVERTEXELEMENT9> m_elements;
};

// How much larger than the game knows the screen is drawn (OPTION_SCALE), and how many of the wanted samples fit into 512 MB then
int GetScreenScale();
int LimitSamples(int samples, UINT width, UINT height);

// The adapter with what all renderers have in common: display modes, abilities of the card and formats
struct Adapter : Counted<IDirect3D9>
{
	Adapter(const char *name, IDirect3DDevice9 *(*createDevice)(HWND window, const D3DPRESENT_PARAMETERS &)) : m_name(name), m_createDevice(createDevice) {}
	UINT GetAdapterCount() { return 1; }
	HRESULT GetAdapterIdentifier(UINT adapter, DWORD flags, D3DADAPTER_IDENTIFIER9 *identifier);
	UINT GetAdapterModeCount(UINT adapter, D3DFORMAT format);
	HRESULT EnumAdapterModes(UINT adapter, D3DFORMAT format, UINT mode, D3DDISPLAYMODE *displayMode);
	HRESULT GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *mode) { return EnumAdapterModes(adapter, D3DFMT_X8R8G8B8, 2, mode); }
	HRESULT CheckDeviceType(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, BOOL) { return D3D_OK; }
	HRESULT CheckDeviceFormat(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat, DWORD usage, D3DRESOURCETYPE resource, D3DFORMAT format);
	HRESULT CheckDeviceMultiSampleType(UINT, D3DDEVTYPE, D3DFORMAT, BOOL, D3DMULTISAMPLE_TYPE samples, DWORD *) { return samples == 2 || samples == 4 || samples == 8 ? D3D_OK : D3DERR_NOTAVAILABLE; }
	HRESULT CheckDepthStencilMatch(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, D3DFORMAT) { return D3D_OK; }
	HRESULT GetDeviceCaps(UINT, D3DDEVTYPE, D3DCAPS9 *caps) { GetCaps(caps); return D3D_OK; }
	HRESULT CreateDevice(UINT adapter, D3DDEVTYPE type, HWND window, DWORD flags, D3DPRESENT_PARAMETERS *parameters, IDirect3DDevice9 **device);
	static void GetCaps(D3DCAPS9 *caps);

	const char *m_name;
	IDirect3DDevice9 *(*m_createDevice)(HWND window, const D3DPRESENT_PARAMETERS &);
};

IDirect3DDevice9 *CreateNullDevice(HWND window, const D3DPRESENT_PARAMETERS &parameters);
IDirect3DDevice9 *CreateGlDevice(HWND window, const D3DPRESENT_PARAMETERS &parameters);
IDirect3DDevice9 *CreateGpuDevice(const D3DPRESENT_PARAMETERS &parameters);
IDirect3DDevice9 *CreatePictureDevice(HWND window, const D3DPRESENT_PARAMETERS &parameters);	// the one of these two for which the window was made
extern IDirect3DDevice9 *g_pictureDevice;	// NULL without a picture

#endif
