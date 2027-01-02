// The part of Direct3D 9 that the game draws with. This is the lowest layer of the renderer: a backend implements IDirect3D9 and
// IDirect3DDevice9 (port/src/GlRenderer.cpp with OpenGL, port/src/NullRenderer.cpp draws nothing). Names and values are those of the public interface.
#ifndef PORT_D3D9_H
#define PORT_D3D9_H

#include <windows.h>

struct ShaderCode;	// port/src/ShaderCode.h
struct PathMesh;
struct PathThing;
struct PathLamp;
struct PathGlow;
struct PathView;
struct PathSky;
struct PathGround;

enum D3DFORMAT
{
	D3DFMT_UNKNOWN = 0,
	D3DFMT_R8G8B8 = 20,
	D3DFMT_A8R8G8B8 = 21,
	D3DFMT_X8R8G8B8 = 22,
	D3DFMT_R5G6B5 = 23,
	D3DFMT_X1R5G5B5 = 24,
	D3DFMT_A1R5G5B5 = 25,
	D3DFMT_A4R4G4B4 = 26,
	D3DFMT_R3G3B2 = 27,
	D3DFMT_A8 = 28,
	D3DFMT_A8B8G8R8 = 32,
	D3DFMT_P8 = 41,
	D3DFMT_V8U8 = 60,
	D3DFMT_L6V5U5 = 61,
	D3DFMT_X8L8V8U8 = 62,
	D3DFMT_Q8W8V8U8 = 63,
	D3DFMT_D32 = 71,
	D3DFMT_D15S1 = 73,
	D3DFMT_D24S8 = 75,
	D3DFMT_D24X8 = 77,
	D3DFMT_D24X4S4 = 79,
	D3DFMT_D16 = 80,
	D3DFMT_VERTEXDATA = 100,
	D3DFMT_INDEX16 = 101,
	D3DFMT_INDEX32 = 102,
	D3DFMT_DXT1 = 0x31545844,
	D3DFMT_DXT2 = 0x32545844,
	D3DFMT_DXT3 = 0x33545844,
	D3DFMT_DXT4 = 0x34545844,
	D3DFMT_DXT5 = 0x35545844,
	D3DFORMAT_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DBLEND
{
	D3DBLEND_ZERO = 1,
	D3DBLEND_ONE = 2,
	D3DBLEND_SRCCOLOR = 3,
	D3DBLEND_INVSRCCOLOR = 4,
	D3DBLEND_SRCALPHA = 5,
	D3DBLEND_INVSRCALPHA = 6,
	D3DBLEND_DESTALPHA = 7,
	D3DBLEND_INVDESTALPHA = 8,
	D3DBLEND_DESTCOLOR = 9,
	D3DBLEND_INVDESTCOLOR = 10,
	D3DBLEND_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DCMPFUNC
{
	D3DCMP_NEVER = 1,
	D3DCMP_LESS = 2,
	D3DCMP_EQUAL = 3,
	D3DCMP_LESSEQUAL = 4,
	D3DCMP_GREATER = 5,
	D3DCMP_NOTEQUAL = 6,
	D3DCMP_GREATEREQUAL = 7,
	D3DCMP_ALWAYS = 8,
	D3DCMPFUNC_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DPOOL
{
	D3DPOOL_DEFAULT = 0,
	D3DPOOL_MANAGED = 1,
	D3DPOOL_SYSTEMMEM = 2,
	D3DPOOL_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DRENDERSTATETYPE
{
	D3DRS_ZENABLE = 7,
	D3DRS_FILLMODE = 8,
	D3DRS_SHADEMODE = 9,
	D3DRS_ZWRITEENABLE = 14,
	D3DRS_ALPHATESTENABLE = 15,
	D3DRS_SRCBLEND = 19,
	D3DRS_DESTBLEND = 20,
	D3DRS_CULLMODE = 22,
	D3DRS_ZFUNC = 23,
	D3DRS_ALPHAREF = 24,
	D3DRS_ALPHAFUNC = 25,
	D3DRS_DITHERENABLE = 26,
	D3DRS_ALPHABLENDENABLE = 27,
	D3DRS_SPECULARENABLE = 29,
	D3DRS_TEXTUREFACTOR = 60,
	D3DRS_CLIPPING = 136,
	D3DRS_LIGHTING = 137,
	D3DRS_AMBIENT = 139,
	D3DRS_LOCALVIEWER = 142,
	D3DRS_NORMALIZENORMALS = 143,
	D3DRS_DIFFUSEMATERIALSOURCE = 145,
	D3DRS_SPECULARMATERIALSOURCE = 146,
	D3DRS_AMBIENTMATERIALSOURCE = 147,
	D3DRS_EMISSIVEMATERIALSOURCE = 148,
	D3DRS_COLORWRITEENABLE = 168,
	D3DRS_SLOPESCALEDEPTHBIAS = 175,
	D3DRS_DEPTHBIAS = 195,
	D3DRS_PORT_SHADOWS = 209,	// not of Direct3D, see shadows.h
	D3DRENDERSTATETYPE_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DPRIMITIVETYPE
{
	D3DPT_POINTLIST = 1,
	D3DPT_LINELIST = 2,
	D3DPT_LINESTRIP = 3,
	D3DPT_TRIANGLELIST = 4,
	D3DPT_TRIANGLESTRIP = 5,
	D3DPT_TRIANGLEFAN = 6,
	D3DPRIMITIVETYPE_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DRESOURCETYPE
{
	D3DRTYPE_SURFACE = 1,
	D3DRTYPE_VOLUME = 2,
	D3DRTYPE_TEXTURE = 3,
	D3DRTYPE_VOLUMETEXTURE = 4,
	D3DRTYPE_CUBETEXTURE = 5,
	D3DRESOURCETYPE_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DSAMPLERSTATETYPE
{
	D3DSAMP_ADDRESSU = 1,
	D3DSAMP_ADDRESSV = 2,
	D3DSAMP_ADDRESSW = 3,
	D3DSAMP_MAGFILTER = 5,
	D3DSAMP_MINFILTER = 6,
	D3DSAMP_MIPFILTER = 7,
	D3DSAMP_MAXANISOTROPY = 10,
	D3DSAMPLERSTATETYPE_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DTEXTURESTAGESTATETYPE
{
	D3DTSS_COLOROP = 1,
	D3DTSS_COLORARG1 = 2,
	D3DTSS_COLORARG2 = 3,
	D3DTSS_ALPHAOP = 4,
	D3DTSS_ALPHAARG1 = 5,
	D3DTSS_ALPHAARG2 = 6,
	D3DTSS_TEXCOORDINDEX = 11,
	D3DTEXTURESTAGESTATETYPE_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DMULTISAMPLE_TYPE
{
	D3DMULTISAMPLE_NONE = 0,
	D3DMULTISAMPLE_2_SAMPLES = 2,
	D3DMULTISAMPLE_16_SAMPLES = 16,
	D3DMULTISAMPLE_TYPE_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DSWAPEFFECT
{
	D3DSWAPEFFECT_DISCARD = 1,
	D3DSWAPEFFECT_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DTRANSFORMSTATETYPE
{
	D3DTS_VIEW = 2,
	D3DTS_PROJECTION = 3,
	D3DTS_TEXTURE0 = 16,
	D3DTS_TEXTURE1 = 17,
	D3DTRANSFORMSTATETYPE_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DDEVTYPE
{
	D3DDEVTYPE_HAL = 1,
	D3DDEVTYPE_FORCE_DWORD = 0x7FFFFFFF
};

enum D3DCUBEMAP_FACES
{
	D3DCUBEMAP_FACE_POSITIVE_X = 0,
	D3DCUBEMAP_FACES_FORCE_DWORD = 0x7FFFFFFF
};

#define D3DCAPS2_DYNAMICTEXTURES 0x20000000
#define D3DCLEAR_STENCIL 4
#define D3DCLEAR_TARGET 1
#define D3DCLEAR_ZBUFFER 2
#define D3DCREATE_HARDWARE_VERTEXPROCESSING 0x40
#define D3DCREATE_PUREDEVICE 0x10
#define D3DCREATE_SOFTWARE_VERTEXPROCESSING 0x20
#define D3DCULL_CCW 3
#define D3DCULL_CW 2
#define D3DCULL_NONE 1
#define D3DDECLMETHOD_DEFAULT 0
#define D3DDECLTYPE_D3DCOLOR 4
#define D3DDECLTYPE_FLOAT1 0
#define D3DDECLTYPE_FLOAT2 1
#define D3DDECLTYPE_FLOAT3 2
#define D3DDECLTYPE_FLOAT4 3
#define D3DDECLTYPE_SHORT2 6
#define D3DDECLTYPE_UNUSED 0x11
#define D3DDECLUSAGE_BINORMAL 7
#define D3DDECLUSAGE_BLENDINDICES 2
#define D3DDECLUSAGE_BLENDWEIGHT 1
#define D3DDECLUSAGE_COLOR 0xA
#define D3DDECLUSAGE_NORMAL 3
#define D3DDECLUSAGE_POSITION 0
#define D3DDECLUSAGE_POSITIONT 9
#define D3DDECLUSAGE_TANGENT 6
#define D3DDECLUSAGE_TEXCOORD 5
#define D3DDEVCAPS_HWTRANSFORMANDLIGHT 0x10000
#define D3DDEVCAPS_PUREDEVICE 0x100000
#define D3DERR_DEVICELOST ((HRESULT)0x88760868)
#define D3DERR_DEVICENOTRESET ((HRESULT)0x88760869)
#define D3DERR_INVALIDCALL ((HRESULT)0x8876086C)
#define D3DERR_NOTAVAILABLE ((HRESULT)0x8876086A)
#define D3DERR_NOTFOUND ((HRESULT)0x88760866)
#define D3DFILL_SOLID 3
#define D3DFVF_DIFFUSE 0x40
#define D3DFVF_NORMAL 0x10
#define D3DFVF_POSITION_MASK 0x400E
#define D3DFVF_SPECULAR 0x80
#define D3DFVF_TEX1 0x100
#define D3DFVF_TEX2 0x200
#define D3DFVF_TEXCOUNT_MASK 0xF00
#define D3DFVF_TEXCOUNT_SHIFT 8
#define D3DFVF_XYZ 2
#define D3DFVF_XYZRHW 4
#define D3DLOCK_DISCARD 0x2000
#define D3DLOCK_NOOVERWRITE 0x1000
#define D3DLOCK_NOSYSLOCK 0x800
#define D3DLOCK_READONLY 0x10
#define D3DMCS_COLOR1 1
#define D3DMCS_MATERIAL 0
#define D3DPRESENT_INTERVAL_DEFAULT 0
#define D3DPRESENT_RATE_DEFAULT 0
#define D3DPTEXTURECAPS_POW2 2
#define D3DPTEXTURECAPS_SQUAREONLY 0x20
#define D3DSHADE_GOURAUD 2
#define D3DTADDRESS_CLAMP 3
#define D3DTADDRESS_MIRROR 2
#define D3DTADDRESS_WRAP 1
#define D3DTA_CURRENT 1
#define D3DTA_DIFFUSE 0
#define D3DTA_TEXTURE 2
#define D3DTEXF_ANISOTROPIC 3
#define D3DTEXF_LINEAR 2
#define D3DTEXF_NONE 0
#define D3DTEXF_POINT 1
#define D3DTOP_DISABLE 1
#define D3DTOP_MODULATE 4
#define D3DTS_WORLD (D3DTRANSFORMSTATETYPE)256
#define D3DUSAGE_DEPTHSTENCIL 2
#define D3DUSAGE_DYNAMIC 0x200
#define D3DUSAGE_RENDERTARGET 1
#define D3DUSAGE_SOFTWAREPROCESSING 0x10
#define D3DUSAGE_WRITEONLY 8
#define D3DZB_TRUE 1
#define D3D_OK 0
#define D3D_SDK_VERSION 0x20
#define D3DDECL_END() {0xFF, 0, 17, 0, 0, 0}
#define D3DCOLOR_ARGB(a, r, g, b) ((D3DCOLOR)((((a) & 0xFF) << 24) | (((r) & 0xFF) << 16) | (((g) & 0xFF) << 8) | ((b) & 0xFF)))
#define D3DCOLOR_COLORVALUE(r, g, b, a) D3DCOLOR_ARGB((DWORD)(Rounded)((a) * 255.f), (DWORD)(Rounded)((r) * 255.f), (DWORD)(Rounded)((g) * 255.f), (DWORD)(Rounded)((b) * 255.f))
#define D3DPS_VERSION(major, minor) (0xFFFF0000 | ((major) << 8) | (minor))
#define D3DVS_VERSION(major, minor) (0xFFFE0000 | ((major) << 8) | (minor))

typedef DWORD D3DCOLOR;
struct D3DCOLORVALUE { float r, g, b, a; };
struct D3DVECTOR { float x, y, z; };
struct D3DMATRIX
{
	union
	{
		struct { float _11, _12, _13, _14, _21, _22, _23, _24, _31, _32, _33, _34, _41, _42, _43, _44; };
		float m[4][4];
	};
};
struct D3DVIEWPORT9 { DWORD X, Y, Width, Height; float MinZ, MaxZ; };
struct D3DLOCKED_RECT { int Pitch; void *pBits; };
struct D3DDISPLAYMODE { UINT Width, Height, RefreshRate; D3DFORMAT Format; };
struct D3DMATERIAL9 { D3DCOLORVALUE Diffuse, Ambient, Specular, Emissive; float Power; };
struct D3DLIGHT9 { DWORD Type; D3DCOLORVALUE Diffuse, Specular, Ambient; D3DVECTOR Position, Direction; float Range, Falloff, Attenuation0, Attenuation1, Attenuation2, Theta, Phi; };
struct D3DSURFACE_DESC { D3DFORMAT Format; D3DRESOURCETYPE Type; DWORD Usage; D3DPOOL Pool; D3DMULTISAMPLE_TYPE MultiSampleType; DWORD MultiSampleQuality; UINT Width, Height; };
struct D3DVERTEXELEMENT9 { WORD Stream, Offset; BYTE Type, Method, Usage, UsageIndex; };
struct D3DPRESENT_PARAMETERS
{
	UINT BackBufferWidth, BackBufferHeight;
	D3DFORMAT BackBufferFormat;
	UINT BackBufferCount;
	D3DMULTISAMPLE_TYPE MultiSampleType;
	DWORD MultiSampleQuality;
	D3DSWAPEFFECT SwapEffect;
	HWND hDeviceWindow;
	BOOL Windowed, EnableAutoDepthStencil;
	D3DFORMAT AutoDepthStencilFormat;
	DWORD Flags;
	UINT FullScreen_RefreshRateInHz, PresentationInterval;
};
struct D3DADAPTER_IDENTIFIER9 { char Driver[512], Description[512], DeviceName[32]; LARGE_INTEGER DriverVersion; DWORD VendorId, DeviceId, SubSysId, Revision; GUID DeviceIdentifier; DWORD WHQLLevel; };
// only what the game asks for, so the layout is not that of the original
struct D3DCAPS9 { DWORD Caps2, DevCaps, TextureCaps, MaxTextureWidth, MaxTextureHeight, MaxTextureAspectRatio, MaxAnisotropy, VertexShaderVersion, PixelShaderVersion; };

struct IDirect3DResource9 : IUnknown {};
struct IDirect3DVertexBuffer9 : IDirect3DResource9
{
	virtual HRESULT Lock(UINT offset, UINT size, void **data, DWORD flags) = 0;
	virtual HRESULT Unlock() = 0;
	virtual void SetNormals(UINT offset) = 0;	// not of Direct3D: where in each vertex a normal is that no declaration tells of, see normals.h
};
struct IDirect3DIndexBuffer9 : IDirect3DResource9
{
	virtual HRESULT Lock(UINT offset, UINT size, void **data, DWORD flags) = 0;
	virtual HRESULT Unlock() = 0;
};
struct IDirect3DVertexDeclaration9 : IUnknown {};
struct IDirect3DVertexShader9 : IUnknown {};
struct IDirect3DPixelShader9 : IUnknown {};
struct IDirect3DSurface9 : IDirect3DResource9
{
	virtual HRESULT GetDesc(D3DSURFACE_DESC *desc) = 0;
	virtual HRESULT LockRect(D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags) = 0;
	virtual HRESULT UnlockRect() = 0;
};
struct IDirect3DBaseTexture9 : IDirect3DResource9
{
	virtual D3DRESOURCETYPE GetType() = 0;
	virtual DWORD GetLevelCount() = 0;
	IDirect3DBaseTexture9() : m_material(0), m_maps(0) {}
	~IDirect3DBaseTexture9()
	{
		if (m_maps)
			m_maps->Release();
	}
	int m_material;					// not of Direct3D: a SurfaceMaterial, with a bit for each of its maps and a SurfaceRelief
	IDirect3DBaseTexture9 *m_maps;	// nor this: normals and roughness from the player (textures.h), belongs to this texture
};
struct IDirect3DTexture9 : IDirect3DBaseTexture9
{
	virtual HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) = 0;
	virtual HRESULT GetSurfaceLevel(UINT level, IDirect3DSurface9 **surface) = 0;
	virtual HRESULT LockRect(UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags) = 0;
	virtual HRESULT UnlockRect(UINT level) = 0;
};
struct IDirect3DCubeTexture9 : IDirect3DBaseTexture9
{
	virtual HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) = 0;
	virtual HRESULT GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT level, IDirect3DSurface9 **surface) = 0;
	virtual HRESULT LockRect(D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags) = 0;
	virtual HRESULT UnlockRect(D3DCUBEMAP_FACES face, UINT level) = 0;
};

struct ShadowValues;
struct RutTile;
struct OcclusionValues;
struct AirValues;
struct GlowValues;
struct TemporalValues;
struct IDirect3DDevice9 : IUnknown
{
	virtual HRESULT TestCooperativeLevel() = 0;
	virtual UINT GetAvailableTextureMem() = 0;
	virtual HRESULT EvictManagedResources() = 0;
	virtual HRESULT GetDeviceCaps(D3DCAPS9 *caps) = 0;
	virtual HRESULT GetDisplayMode(UINT chain, D3DDISPLAYMODE *mode) = 0;
	virtual HRESULT Reset(D3DPRESENT_PARAMETERS *parameters) = 0;
	virtual HRESULT Present(const RECT *source, const RECT *destination, HWND window, const RGNDATA *dirty) = 0;
	virtual HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9 **texture, HANDLE *shared) = 0;
	virtual HRESULT CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DCubeTexture9 **texture, HANDLE *shared) = 0;
	virtual HRESULT CreateVertexBuffer(UINT size, DWORD usage, DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer9 **buffer, HANDLE *shared) = 0;
	virtual HRESULT CreateIndexBuffer(UINT size, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DIndexBuffer9 **buffer, HANDLE *shared) = 0;
	virtual HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE type, DWORD quality, BOOL discard, IDirect3DSurface9 **surface, HANDLE *shared) = 0;
	virtual HRESULT CreateOffscreenPlainSurface(UINT width, UINT height, D3DFORMAT format, D3DPOOL pool, IDirect3DSurface9 **surface, HANDLE *shared) = 0;
	virtual HRESULT UpdateTexture(IDirect3DBaseTexture9 *source, IDirect3DBaseTexture9 *destination) = 0;
	virtual HRESULT GetFrontBufferData(UINT chain, IDirect3DSurface9 *surface) = 0;
	virtual HRESULT SetRenderTarget(DWORD index, IDirect3DSurface9 *surface) = 0;
	virtual HRESULT GetRenderTarget(DWORD index, IDirect3DSurface9 **surface) = 0;
	virtual HRESULT SetDepthStencilSurface(IDirect3DSurface9 *surface) = 0;
	virtual HRESULT GetDepthStencilSurface(IDirect3DSurface9 **surface) = 0;
	virtual HRESULT BeginScene() = 0;
	virtual HRESULT EndScene() = 0;
	virtual HRESULT Clear(DWORD count, const RECT *rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil) = 0;
	virtual HRESULT SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX *matrix) = 0;
	virtual HRESULT SetViewport(const D3DVIEWPORT9 *viewport) = 0;
	virtual HRESULT GetViewport(D3DVIEWPORT9 *viewport) = 0;
	virtual HRESULT SetMaterial(const D3DMATERIAL9 *material) = 0;
	virtual HRESULT SetLight(DWORD index, const D3DLIGHT9 *light) = 0;
	virtual HRESULT LightEnable(DWORD index, BOOL enable) = 0;
	virtual HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value) = 0;
	virtual HRESULT SetTexture(DWORD stage, IDirect3DBaseTexture9 *texture) = 0;
	virtual HRESULT SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) = 0;
	virtual HRESULT SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) = 0;
	virtual HRESULT DrawPrimitive(D3DPRIMITIVETYPE type, UINT start, UINT count) = 0;
	virtual HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, INT base, UINT minIndex, UINT numVertices, UINT start, UINT count) = 0;
	virtual HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9 *elements, IDirect3DVertexDeclaration9 **declaration) = 0;
	virtual HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9 *declaration) = 0;
	virtual HRESULT SetFVF(DWORD fvf) = 0;
	// Only the effects (port/src/Effect.cpp) use these. Not as in Direct3D: the code is not compiled
	virtual HRESULT CreateVertexShader(const ShaderCode &code, IDirect3DVertexShader9 **shader) = 0;
	virtual HRESULT CreatePixelShader(const ShaderCode &code, IDirect3DPixelShader9 **shader) = 0;
	virtual HRESULT SetVertexShader(IDirect3DVertexShader9 *shader) = 0;
	virtual HRESULT SetPixelShader(IDirect3DPixelShader9 *shader) = 0;
	virtual HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value) = 0;
	// Not of Direct3D, see shadows.h. Everything between both goes into the depth of a map, without colours and with holes where textures have them
	virtual bool HasOwnWorld() const { return false; }							// it draws the world itself, and only takes menus and gauges from the game
	virtual void SetTrack(PathMesh *) {}										// see pathscene.h. It takes the triangles away. NULL: there is no track
	virtual void SetTrackTextures(IDirect3DBaseTexture9 *const *, int) {}		// one for each of its materials, NULL is white
	virtual int AddModel(PathMesh *) { return 0; }								// the shape of things that move, takes the triangles away. The result is never 0
	virtual void ChangeModel(int, PathMesh *) {}								// its vertices are somewhere else now
	virtual void RemoveModel(int) {}
	virtual void AddThing(const PathThing &) {}									// until the picture is shown
	virtual void SetLamps(const PathLamp *, int) {}								// all of them, once for each picture
	virtual void SetGlows(const PathGlow *, int) {}								// the same
	virtual void SetGround(const PathGround &) {}								// once for each track
	virtual void SetSky(const PathSky &) {}										// with each view
	virtual void AddView(const PathView &) {}									// for the viewport that is set, until the picture is shown
	virtual bool HasShadowMaps() const { return false; }
	virtual bool HasShadowMap(UINT) const { return false; }						// drawn before, and still there
	virtual HRESULT BeginShadowMap(UINT, UINT, UINT) { return D3DERR_INVALIDCALL; }	// map, width and height, number of maps. All are gone when one of the last two changes
	virtual void EndShadowMaps() {}
	virtual void SetShadowValues(const ShadowValues &) {}
	virtual void SetSunMap(const float *) {}
	virtual bool HasRuts(UINT) const { return false; }						// see ruts.h: a map for each view
	virtual void SetRuts(UINT, const RutTile *, int) {}						// what has changed in it. A new map has none
	virtual void UseRuts(UINT) {}
	// See occlusion.h. What is drawn between the first two goes into a depth as large as the screen. The last one darkens the viewport with it
	virtual bool BeginDepthMap() { return false; }
	virtual void EndDepthMap() {}
	virtual void DrawOcclusion(const OcclusionValues &) {}
	virtual void DrawAir(const AirValues &, int) {}			// for the viewport, with the first shadow map of the view
	virtual void SetSceneSize(float) {}						// less than 1: viewports of the screen are that much smaller, until MixPictures has made the picture large
	virtual bool BeginMotion() { return false; }				// see temporal.h: after EndDepthMap, then for each viewport the camera and with SetMotion what is drawn next
	virtual void DrawCameraMotion(const TemporalValues &) {}
	virtual void SetMotion(const TemporalValues &, bool) {}	// true: with holes where the texture has them, and not in the depth
	virtual void EndMotion() {}
	virtual void MixPictures(const TemporalValues &, bool) {}	// for the viewport, true for the first one of a picture
	virtual void DrawGlow(const GlowValues &) {}				// see glow.h, for the viewport
	virtual void SetDepthValues(const OcclusionValues &) {}		// for SHADOWS_EDGES
	virtual void SetSurroundings(IDirect3DBaseTexture9 *) {}	// a cube with smaller levels that materials mirror, NULL for none
	virtual void MakeSmallerLevels(IDirect3DBaseTexture9 *) {}		// from the largest one, after something was drawn into it
	virtual HRESULT GetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD *value) = 0;
	virtual HRESULT SetVertexShaderConstantF(UINT start, const float *data, UINT count) = 0;
	virtual HRESULT SetPixelShaderConstantF(UINT start, const float *data, UINT count) = 0;
	virtual HRESULT SetStreamSource(UINT stream, IDirect3DVertexBuffer9 *buffer, UINT offset, UINT stride) = 0;
	virtual HRESULT SetIndices(IDirect3DIndexBuffer9 *buffer) = 0;
};

struct IDirect3D9 : IUnknown
{
	virtual UINT GetAdapterCount() = 0;
	virtual HRESULT GetAdapterIdentifier(UINT adapter, DWORD flags, D3DADAPTER_IDENTIFIER9 *identifier) = 0;
	virtual UINT GetAdapterModeCount(UINT adapter, D3DFORMAT format) = 0;
	virtual HRESULT EnumAdapterModes(UINT adapter, D3DFORMAT format, UINT mode, D3DDISPLAYMODE *displayMode) = 0;
	virtual HRESULT GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *mode) = 0;
	virtual HRESULT CheckDeviceType(UINT adapter, D3DDEVTYPE type, D3DFORMAT display, D3DFORMAT backBuffer, BOOL windowed) = 0;
	virtual HRESULT CheckDeviceFormat(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat, DWORD usage, D3DRESOURCETYPE resource, D3DFORMAT format) = 0;
	virtual HRESULT CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE type, D3DFORMAT format, BOOL windowed, D3DMULTISAMPLE_TYPE samples, DWORD *quality) = 0;
	virtual HRESULT CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat, D3DFORMAT target, D3DFORMAT depth) = 0;
	virtual HRESULT GetDeviceCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS9 *caps) = 0;
	virtual HRESULT CreateDevice(UINT adapter, D3DDEVTYPE type, HWND window, DWORD flags, D3DPRESENT_PARAMETERS *parameters, IDirect3DDevice9 **device) = 0;
};
typedef IDirect3D9 *LPDIRECT3D9;
typedef IDirect3DDevice9 *LPDIRECT3DDEVICE9;

extern "C" IDirect3D9 *Direct3DCreate9(UINT version);

#endif
