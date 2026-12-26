// A renderer that draws nothing. It keeps the memory of buffers and textures, because the game reads some of them back.
#include <string>
#include <vector>
#include <d3d9.h>
#include <d3dx9.h>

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
	ULONG m_users = 1;
};

template <class T> struct NullBuffer : Counted<T>
{
	explicit NullBuffer(UINT size) : m_memory(size) {}
	HRESULT Lock(UINT offset, UINT size, void **data, DWORD)
	{
		if (offset + size > m_memory.size())
			return D3DERR_INVALIDCALL;
		*data = m_memory.data() + offset;
		return D3D_OK;
	}
	HRESULT Unlock() { return D3D_OK; }
	std::vector<char> m_memory;
};

static bool IsCompressed(D3DFORMAT format)
{
	return format == D3DFMT_DXT1 || format == D3DFMT_DXT2 || format == D3DFMT_DXT3 || format == D3DFMT_DXT4 || format == D3DFMT_DXT5;
}
static UINT GetPixelSize(D3DFORMAT format)
{
	switch (format)
	{
	case D3DFMT_R8G8B8: return 3;
	case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: case D3DFMT_V8U8: case D3DFMT_L6V5U5: case D3DFMT_D16: return 2;
	case D3DFMT_R3G3B2: case D3DFMT_A8: case D3DFMT_P8: return 1;
	default: return 4;
	}
}

struct NullSurface : Counted<IDirect3DSurface9>
{
	NullSurface(UINT width, UINT height, D3DFORMAT format, DWORD usage = 0, D3DPOOL pool = D3DPOOL_DEFAULT)
	{
		memset(&m_desc, 0, sizeof(m_desc));
		m_desc.Format = format;
		m_desc.Type = D3DRTYPE_SURFACE;
		m_desc.Usage = usage;
		m_desc.Pool = pool;
		m_desc.Width = width;
		m_desc.Height = height;
		m_compressed = IsCompressed(format);
		m_unitSize = m_compressed ? (format == D3DFMT_DXT1 ? 8 : 16) : GetPixelSize(format);
		m_pitch = m_compressed ? (width + 3) / 4 * m_unitSize : (width * m_unitSize + 3) & ~3u;
	}
	HRESULT GetDesc(D3DSURFACE_DESC *desc) { *desc = m_desc; return D3D_OK; }
	HRESULT LockRect(D3DLOCKED_RECT *locked, const RECT *rect, DWORD)
	{
		if (m_memory.empty())
			m_memory.resize(m_pitch * (m_compressed ? (m_desc.Height + 3) / 4 : m_desc.Height));
		locked->Pitch = m_pitch;
		locked->pBits = m_memory.data();
		if (rect)
			locked->pBits = m_memory.data() + (m_compressed ? rect->top / 4 * m_pitch + rect->left / 4 * m_unitSize : rect->top * m_pitch + rect->left * m_unitSize);
		return D3D_OK;
	}
	HRESULT UnlockRect() { return D3D_OK; }

	D3DSURFACE_DESC m_desc;
	bool m_compressed;
	UINT m_unitSize, m_pitch;
	std::vector<char> m_memory;
};

struct Levels
{
	Levels(UINT width, UINT height, UINT count, UINT faces, DWORD usage, D3DFORMAT format, D3DPOOL pool)
	{
		for (UINT face = 0; face < faces; face++)
		{
			UINT w = width, h = height;
			for (UINT level = 0; !count || level < count; level++)
			{
				m_surfaces.push_back(new NullSurface(w, h, format, usage, pool));
				if (!face)
					m_count = level + 1;
				if (w == 1 && h == 1)
					break;
				w = max(w / 2, 1u);
				h = max(h / 2, 1u);
			}
		}
	}
	~Levels()
	{
		for (NullSurface *surface : m_surfaces)
			surface->Release();
	}
	NullSurface *Get(UINT level, UINT face = 0) { return level < m_count ? m_surfaces[face * m_count + level] : NULL; }
	HRESULT GetDesc(UINT level, D3DSURFACE_DESC *desc, D3DRESOURCETYPE type)
	{
		if (level >= m_count)
			return D3DERR_INVALIDCALL;
		*desc = Get(level)->m_desc;
		desc->Type = type;
		return D3D_OK;
	}
	HRESULT GetSurface(UINT level, UINT face, IDirect3DSurface9 **surface)
	{
		NullSurface *found = Get(level, face);
		if (!found)
			return D3DERR_INVALIDCALL;
		found->AddRef();
		*surface = found;
		return D3D_OK;
	}
	HRESULT Lock(UINT level, UINT face, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
	{
		NullSurface *surface = Get(level, face);
		return surface ? surface->LockRect(locked, rect, flags) : D3DERR_INVALIDCALL;
	}
	UINT m_count = 0;
	std::vector<NullSurface *> m_surfaces;
};

struct NullTexture : Counted<IDirect3DTexture9>
{
	NullTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : m_levels(width, height, levels, 1, usage, format, pool) {}
	D3DRESOURCETYPE GetType() { return D3DRTYPE_TEXTURE; }
	DWORD GetLevelCount() { return m_levels.m_count; }
	HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) { return m_levels.GetDesc(level, desc, D3DRTYPE_TEXTURE); }
	HRESULT GetSurfaceLevel(UINT level, IDirect3DSurface9 **surface) { return m_levels.GetSurface(level, 0, surface); }
	HRESULT LockRect(UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags) { return m_levels.Lock(level, 0, locked, rect, flags); }
	HRESULT UnlockRect(UINT) { return D3D_OK; }
	Levels m_levels;
};
struct NullCubeTexture : Counted<IDirect3DCubeTexture9>
{
	NullCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : m_levels(edge, edge, levels, 6, usage, format, pool) {}
	D3DRESOURCETYPE GetType() { return D3DRTYPE_CUBETEXTURE; }
	DWORD GetLevelCount() { return m_levels.m_count; }
	HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) { return m_levels.GetDesc(level, desc, D3DRTYPE_CUBETEXTURE); }
	HRESULT GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT level, IDirect3DSurface9 **surface) { return m_levels.GetSurface(level, face, surface); }
	HRESULT LockRect(D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags) { return m_levels.Lock(level, face, locked, rect, flags); }
	HRESULT UnlockRect(D3DCUBEMAP_FACES, UINT) { return D3D_OK; }
	Levels m_levels;
};
struct NullDeclaration : Counted<IDirect3DVertexDeclaration9> {};

// A card with shaders 2.0, for which the game takes its effects of the best quality
static void GetCaps(D3DCAPS9 *caps)
{
	caps->Caps2 = D3DCAPS2_DYNAMICTEXTURES;
	caps->DevCaps = D3DDEVCAPS_HWTRANSFORMANDLIGHT;
	caps->TextureCaps = 0;
	caps->MaxTextureWidth = caps->MaxTextureHeight = 4096;
	caps->MaxTextureAspectRatio = 4096;
	caps->MaxAnisotropy = 16;
	caps->VertexShaderVersion = D3DVS_VERSION(2, 0);
	caps->PixelShaderVersion = D3DPS_VERSION(2, 0);
}

struct NullDevice : Counted<IDirect3DDevice9>
{
	explicit NullDevice(const D3DPRESENT_PARAMETERS &parameters)
	{
		m_parameters = parameters;
		m_target = new NullSurface(parameters.BackBufferWidth, parameters.BackBufferHeight, parameters.BackBufferFormat, D3DUSAGE_RENDERTARGET);
		m_depth = new NullSurface(parameters.BackBufferWidth, parameters.BackBufferHeight, parameters.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL);
	}
	~NullDevice()
	{
		m_target->Release();
		if (m_depth)
			m_depth->Release();
	}
	HRESULT TestCooperativeLevel() { return D3D_OK; }
	UINT GetAvailableTextureMem() { return 256u << 20; }
	HRESULT EvictManagedResources() { return D3D_OK; }
	HRESULT GetDeviceCaps(D3DCAPS9 *caps) { GetCaps(caps); return D3D_OK; }
	HRESULT GetDisplayMode(UINT, D3DDISPLAYMODE *mode)
	{
		mode->Width = m_parameters.BackBufferWidth;
		mode->Height = m_parameters.BackBufferHeight;
		mode->RefreshRate = 60;
		mode->Format = m_parameters.BackBufferFormat;
		return D3D_OK;
	}
	HRESULT Reset(D3DPRESENT_PARAMETERS *) { return D3D_OK; }
	HRESULT Present(const RECT *, const RECT *, HWND, const RGNDATA *) { return D3D_OK; }
	HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9 **texture, HANDLE *)
	{
		*texture = new NullTexture(width, height, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DCubeTexture9 **texture, HANDLE *)
	{
		*texture = new NullCubeTexture(edge, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateVertexBuffer(UINT size, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9 **buffer, HANDLE *)
	{
		*buffer = new NullBuffer<IDirect3DVertexBuffer9>(size);
		return D3D_OK;
	}
	HRESULT CreateIndexBuffer(UINT size, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9 **buffer, HANDLE *)
	{
		*buffer = new NullBuffer<IDirect3DIndexBuffer9>(size);
		return D3D_OK;
	}
	HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9 **surface, HANDLE *)
	{
		*surface = new NullSurface(width, height, format, D3DUSAGE_DEPTHSTENCIL);
		return D3D_OK;
	}
	HRESULT CreateOffscreenPlainSurface(UINT width, UINT height, D3DFORMAT format, D3DPOOL pool, IDirect3DSurface9 **surface, HANDLE *)
	{
		*surface = new NullSurface(width, height, format, 0, pool);
		return D3D_OK;
	}
	HRESULT UpdateTexture(IDirect3DBaseTexture9 *, IDirect3DBaseTexture9 *) { return D3D_OK; }
	HRESULT GetFrontBufferData(UINT, IDirect3DSurface9 *) { return D3D_OK; }
	HRESULT SetRenderTarget(DWORD, IDirect3DSurface9 *surface) { Set(m_target, surface); return D3D_OK; }
	HRESULT GetRenderTarget(DWORD, IDirect3DSurface9 **surface) { m_target->AddRef(); *surface = m_target; return D3D_OK; }
	HRESULT SetDepthStencilSurface(IDirect3DSurface9 *surface) { Set(m_depth, surface); return D3D_OK; }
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
	HRESULT Clear(DWORD, const RECT *, DWORD, D3DCOLOR, float, DWORD) { return D3D_OK; }
	HRESULT SetTransform(D3DTRANSFORMSTATETYPE, const D3DMATRIX *) { return D3D_OK; }
	HRESULT SetViewport(const D3DVIEWPORT9 *viewport) { m_viewport = *viewport; return D3D_OK; }
	HRESULT GetViewport(D3DVIEWPORT9 *viewport) { *viewport = m_viewport; return D3D_OK; }
	HRESULT SetMaterial(const D3DMATERIAL9 *) { return D3D_OK; }
	HRESULT SetLight(DWORD, const D3DLIGHT9 *) { return D3D_OK; }
	HRESULT LightEnable(DWORD, BOOL) { return D3D_OK; }
	HRESULT SetRenderState(D3DRENDERSTATETYPE, DWORD) { return D3D_OK; }
	HRESULT SetTexture(DWORD, IDirect3DBaseTexture9 *) { return D3D_OK; }
	HRESULT SetTextureStageState(DWORD, D3DTEXTURESTAGESTATETYPE, DWORD) { return D3D_OK; }
	HRESULT SetSamplerState(DWORD, D3DSAMPLERSTATETYPE, DWORD) { return D3D_OK; }
	HRESULT DrawPrimitive(D3DPRIMITIVETYPE, UINT, UINT) { return D3D_OK; }
	HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT) { return D3D_OK; }
	HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9 *, IDirect3DVertexDeclaration9 **declaration) { *declaration = new NullDeclaration; return D3D_OK; }
	HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9 *) { return D3D_OK; }
	HRESULT SetFVF(DWORD) { return D3D_OK; }
	HRESULT SetVertexShaderConstantF(UINT, const float *, UINT) { return D3D_OK; }
	HRESULT SetPixelShaderConstantF(UINT, const float *, UINT) { return D3D_OK; }
	HRESULT SetStreamSource(UINT, IDirect3DVertexBuffer9 *, UINT, UINT) { return D3D_OK; }
	HRESULT SetIndices(IDirect3DIndexBuffer9 *) { return D3D_OK; }

	static void Set(IDirect3DSurface9 *&current, IDirect3DSurface9 *surface)
	{
		if (surface)
			surface->AddRef();
		if (current)
			current->Release();
		current = surface;
	}
	D3DPRESENT_PARAMETERS m_parameters;
	D3DVIEWPORT9 m_viewport = {};
	IDirect3DSurface9 *m_target, *m_depth;
};

struct NullDirect3D : Counted<IDirect3D9>
{
	static const int NUM_MODES = 4;
	UINT GetAdapterCount() { return 1; }
	HRESULT GetAdapterIdentifier(UINT, DWORD, D3DADAPTER_IDENTIFIER9 *identifier)
	{
		memset(identifier, 0, sizeof(*identifier));
		strcpy(identifier->Description, "No renderer");
		return D3D_OK;
	}
	UINT GetAdapterModeCount(UINT, D3DFORMAT format) { return format == D3DFMT_X8R8G8B8 ? NUM_MODES : 0; }
	HRESULT EnumAdapterModes(UINT, D3DFORMAT format, UINT mode, D3DDISPLAYMODE *displayMode)
	{
		static const UINT sizes[NUM_MODES][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 1024 } };
		if (mode >= NUM_MODES)
			return D3DERR_INVALIDCALL;
		displayMode->Width = sizes[mode][0];
		displayMode->Height = sizes[mode][1];
		displayMode->RefreshRate = 60;
		displayMode->Format = format;
		return D3D_OK;
	}
	HRESULT GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *mode) { return EnumAdapterModes(adapter, D3DFMT_X8R8G8B8, 2, mode); }
	HRESULT CheckDeviceType(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, BOOL) { return D3D_OK; }
	HRESULT CheckDeviceFormat(UINT, D3DDEVTYPE, D3DFORMAT, DWORD, D3DRESOURCETYPE, D3DFORMAT) { return D3D_OK; }
	HRESULT CheckDeviceMultiSampleType(UINT, D3DDEVTYPE, D3DFORMAT, BOOL, D3DMULTISAMPLE_TYPE, DWORD *) { return D3DERR_NOTAVAILABLE; }
	HRESULT CheckDepthStencilMatch(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, D3DFORMAT) { return D3D_OK; }
	HRESULT GetDeviceCaps(UINT, D3DDEVTYPE, D3DCAPS9 *caps) { GetCaps(caps); return D3D_OK; }
	HRESULT CreateDevice(UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS *parameters, IDirect3DDevice9 **device) { *device = new NullDevice(*parameters); return D3D_OK; }
};

extern "C" IDirect3D9 *Direct3DCreate9(UINT) { return new NullDirect3D; }

// An effect without shaders that still knows the names in its text, the game asks which textures and which vertices it takes
struct NullEffect : Counted<ID3DXEffect>
{
	explicit NullEffect(const std::string &text) : m_text(text) {}
	D3DXHANDLE GetParameterByName(D3DXHANDLE, LPCSTR name)
	{
		size_t length = strlen(name);
		for (size_t i = m_text.find(name); i != std::string::npos; i = m_text.find(name, i + 1))
		{
			if ((i == 0 || !IsNamePart(m_text[i - 1])) && !IsNamePart(m_text[i + length]))
				return (D3DXHANDLE)name;
		}
		return NULL;
	}
	HRESULT GetTechniqueDesc(D3DXHANDLE, D3DXTECHNIQUE_DESC *desc) { desc->Name = "Null"; desc->Passes = 1; desc->Annotations = 0; return D3D_OK; }
	HRESULT FindNextValidTechnique(D3DXHANDLE, D3DXHANDLE *next) { *next = (D3DXHANDLE)"Null"; return D3D_OK; }
	HRESULT SetTechnique(D3DXHANDLE) { return D3D_OK; }
	HRESULT SetInt(D3DXHANDLE, INT) { return D3D_OK; }
	HRESULT GetInt(D3DXHANDLE, INT *) { return D3DERR_INVALIDCALL; }
	HRESULT SetFloat(D3DXHANDLE, FLOAT) { return D3D_OK; }
	HRESULT SetVector(D3DXHANDLE, const D3DXVECTOR4 *) { return D3D_OK; }
	HRESULT SetMatrix(D3DXHANDLE, const D3DXMATRIX *) { return D3D_OK; }
	HRESULT GetString(D3DXHANDLE name, LPCSTR *value)
	{
		size_t i = m_text.find((const char *)name);
		size_t start = i == std::string::npos ? i : m_text.find('"', i);
		size_t end = start == std::string::npos ? start : m_text.find('"', start + 1);
		if (end == std::string::npos)
			return D3DERR_INVALIDCALL;
		m_string = m_text.substr(start + 1, end - start - 1);
		*value = m_string.c_str();
		return D3D_OK;
	}
	HRESULT SetTexture(D3DXHANDLE, IDirect3DBaseTexture9 *) { return D3D_OK; }
	HRESULT Begin(UINT *passes, DWORD) { *passes = 1; return D3D_OK; }
	HRESULT BeginPass(UINT) { return D3D_OK; }
	HRESULT EndPass() { return D3D_OK; }
	HRESULT End() { return D3D_OK; }
	HRESULT OnLostDevice() { return D3D_OK; }
	HRESULT OnResetDevice() { return D3D_OK; }

	static bool IsNamePart(char c) { return isalnum((unsigned char)c) || c == '_'; }
	std::string m_text, m_string;
};

extern "C"
{
HRESULT D3DXCreateEffect(IDirect3DDevice9 *, LPCVOID data, UINT size, const D3DXMACRO *, ID3DXInclude *, DWORD, ID3DXEffectPool *, ID3DXEffect **effect, ID3DXBuffer **errors)
{
	*errors = NULL;
	*effect = new NullEffect(std::string((const char *)data, size));
	return D3D_OK;
}
HRESULT D3DXLoadSurfaceFromMemory(IDirect3DSurface9 *, const PALETTEENTRY *, const RECT *, LPCVOID, D3DFORMAT, UINT, const PALETTEENTRY *, const RECT *, DWORD, D3DCOLOR) { return D3D_OK; }
HRESULT D3DXSaveSurfaceToFileA(LPCSTR, D3DXIMAGE_FILEFORMAT, IDirect3DSurface9 *, const PALETTEENTRY *, const RECT *) { return E_NOTIMPL; }
}
