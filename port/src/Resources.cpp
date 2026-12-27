#include <stdio.h>
#include "Resources.h"
#include "Port.h"

void *GetUnusedMemory(size_t size)
{
#ifdef __PSP__
	static size_t s_size;
	static char *s_memory;
	if (HasPicture())
		return NULL;
	if (size > s_size || !s_memory)
	{
		s_size = max(size, (size_t)(1 << 20));
		s_memory = (char *)malloc(s_size);		// the one before may still be in use
	}
	return s_memory;
#else
	return NULL;
#endif
}

bool IsCompressed(D3DFORMAT format)
{
	return format == D3DFMT_DXT1 || format == D3DFMT_DXT2 || format == D3DFMT_DXT3 || format == D3DFMT_DXT4 || format == D3DFMT_DXT5;
}

UINT GetPixelSize(D3DFORMAT format)
{
	switch (format)
	{
	case D3DFMT_DXT1: return 8;
	case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: return 16;
	case D3DFMT_R8G8B8: return 3;
	case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: case D3DFMT_V8U8: case D3DFMT_L6V5U5: case D3DFMT_D16: return 2;
	case D3DFMT_R3G3B2: case D3DFMT_A8: case D3DFMT_P8: return 1;
	default: return 4;
	}
}

MemorySurface::MemorySurface(UINT width, UINT height, D3DFORMAT format, DWORD usage, D3DPOOL pool)
{
	memset(&m_desc, 0, sizeof(m_desc));
	m_desc.Format = format;
	m_desc.Type = D3DRTYPE_SURFACE;
	m_desc.Usage = usage;
	m_desc.Pool = pool;
	m_desc.Width = width;
	m_desc.Height = height;
	m_compressed = IsCompressed(format);
	m_unitSize = GetPixelSize(format);
	m_pitch = m_compressed ? (width + 3) / 4 * m_unitSize : (width * m_unitSize + 3) & ~3u;
}

HRESULT MemorySurface::LockRect(D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
{
	if (m_memory.empty())
		m_memory.resize(m_pitch * GetNumRows());
	locked->Pitch = m_pitch;
	locked->pBits = m_memory.data();
	if (rect)
		locked->pBits = m_memory.data() + (m_compressed ? rect->top / 4 * m_pitch + rect->left / 4 * m_unitSize : rect->top * m_pitch + rect->left * m_unitSize);
	if (!(flags & D3DLOCK_READONLY))
		m_changed = true;
	return D3D_OK;
}

SurfaceLevels::SurfaceLevels(UINT width, UINT height, UINT count, UINT faces, DWORD usage, D3DFORMAT format, D3DPOOL pool)
{
	for (UINT face = 0; face < faces; face++)
	{
		UINT w = width, h = height;
		for (UINT level = 0; !count || level < count; level++)
		{
			m_surfaces.push_back(new MemorySurface(w, h, format, usage, pool));
#ifdef __PSP__
			m_surfaces.back()->m_isUnused = faces == 6 && width > 16;		// its renderer only looks at a small sky, see Mirror
#endif
			if (!face)
				m_count = level + 1;
			if (w == 1 && h == 1)
				break;
			w = max(w / 2, 1u);
			h = max(h / 2, 1u);
		}
	}
}

SurfaceLevels::~SurfaceLevels()
{
	for (MemorySurface *surface : m_surfaces)
		surface->Release();
}

HRESULT SurfaceLevels::GetDesc(UINT level, D3DSURFACE_DESC *desc, D3DRESOURCETYPE type)
{
	if (level >= m_count)
		return D3DERR_INVALIDCALL;
	*desc = Get(level)->m_desc;
	desc->Type = type;
	return D3D_OK;
}

HRESULT SurfaceLevels::GetSurface(UINT level, UINT face, IDirect3DSurface9 **surface)
{
	MemorySurface *found = Get(level, face);
	if (!found)
		return D3DERR_INVALIDCALL;
	found->AddRef();
	*surface = found;
	return D3D_OK;
}

HRESULT SurfaceLevels::Lock(UINT level, UINT face, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
{
	MemorySurface *surface = Get(level, face);
#ifdef __PSP__
	if (surface && !HasPicture())
	{
		locked->Pitch = surface->m_pitch;
		locked->pBits = GetUnusedMemory(surface->m_pitch * surface->GetNumRows());
		return D3D_OK;
	}
#endif
	return surface ? surface->LockRect(locked, rect, flags) : D3DERR_INVALIDCALL;
}

bool SurfaceLevels::IsChanged() const
{
	for (const MemorySurface *surface : m_surfaces)
	{
		if (surface->m_changed)
			return true;
	}
	return false;
}

void SurfaceLevels::CopyFrom(const SurfaceLevels &source)
{
	for (MemorySurface *surface : m_surfaces)
	{
		for (const MemorySurface *other : source.m_surfaces)
		{
			if (other->m_desc.Width == surface->m_desc.Width && other->m_desc.Height == surface->m_desc.Height && other->m_desc.Format == surface->m_desc.Format
				&& !other->m_memory.empty())
			{
				surface->m_memory = other->m_memory;
				surface->m_changed = true;
				break;
			}
		}
	}
}

HRESULT Adapter::GetAdapterIdentifier(UINT, DWORD, D3DADAPTER_IDENTIFIER9 *identifier)
{
	memset(identifier, 0, sizeof(*identifier));
	snprintf(identifier->Description, sizeof(identifier->Description), "%s", m_name);
	return D3D_OK;
}

// The picture is scaled to the window, so every size is possible
UINT Adapter::GetAdapterModeCount(UINT, D3DFORMAT format) { return format == D3DFMT_X8R8G8B8 ? GetScreenSizes().size() : 0; }

HRESULT Adapter::EnumAdapterModes(UINT adapter, D3DFORMAT format, UINT mode, D3DDISPLAYMODE *displayMode)
{
	if (mode >= GetAdapterModeCount(adapter, format))
		return D3DERR_INVALIDCALL;
	displayMode->Width = GetScreenSizes()[mode].m_width;
	displayMode->Height = GetScreenSizes()[mode].m_height;
	displayMode->RefreshRate = 60;
	displayMode->Format = format;
	return D3D_OK;
}

HRESULT Adapter::CheckDeviceFormat(UINT, D3DDEVTYPE, D3DFORMAT, DWORD usage, D3DRESOURCETYPE resource, D3DFORMAT format)
{
	if (resource == D3DRTYPE_VOLUMETEXTURE || resource == D3DRTYPE_VOLUME)
		return D3DERR_NOTAVAILABLE;
	switch (format)
	{
	case D3DFMT_D24S8: case D3DFMT_D24X8: case D3DFMT_D16:
		return usage & D3DUSAGE_DEPTHSTENCIL ? D3D_OK : D3DERR_NOTAVAILABLE;
	case D3DFMT_X8R8G8B8: case D3DFMT_A8R8G8B8:
		return usage & D3DUSAGE_DEPTHSTENCIL ? D3DERR_NOTAVAILABLE : D3D_OK;
	case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: case D3DFMT_A8:
	case D3DFMT_DXT1: case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5:
		return usage & (D3DUSAGE_DEPTHSTENCIL | D3DUSAGE_RENDERTARGET) ? D3DERR_NOTAVAILABLE : D3D_OK;
	default:
		return D3DERR_NOTAVAILABLE;
	}
}

HRESULT Adapter::CreateDevice(UINT, D3DDEVTYPE, HWND window, DWORD, D3DPRESENT_PARAMETERS *parameters, IDirect3DDevice9 **device)
{
	*device = m_createDevice(window, *parameters);
	return *device ? D3D_OK : D3DERR_NOTAVAILABLE;
}

int GetScreenScale() { return GetPortOption(OPTION_SCALE) >= 2.0f ? 2 : 1; }

int LimitSamples(int samples, UINT width, UINT height)
{
	if (GetScreenScale() == 1)
		return samples;
	// 4 bytes for the colour and 4 for the depth. Four samples in each of four pixels are plenty
	while (samples > 1 && (double)width * height * samples * 8 > 512.0 * 1024 * 1024)
		samples /= 2;
	return samples;
}

// A card with shaders 2.0, for which the game takes its effects of the best quality
void Adapter::GetCaps(D3DCAPS9 *caps)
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

IDirect3DDevice9 *g_pictureDevice;

void ShowPictureAgain()
{
	if (g_pictureDevice)
		g_pictureDevice->Present(NULL, NULL, NULL, NULL);
}

extern "C" IDirect3D9 *Direct3DCreate9(UINT)
{
	return HasPicture() ? new Adapter("SDL", CreatePictureDevice) : new Adapter("No renderer", CreateNullDevice);
}
