// A renderer that draws nothing. It keeps the memory of buffers and textures, because the game reads some of them back.
#include "Resources.h"

struct NullDevice : Counted<IDirect3DDevice9>
{
	explicit NullDevice(const D3DPRESENT_PARAMETERS &parameters)
	{
		m_parameters = parameters;
		m_target = new MemorySurface(parameters.BackBufferWidth, parameters.BackBufferHeight, parameters.BackBufferFormat, D3DUSAGE_RENDERTARGET);
		m_depth = new MemorySurface(parameters.BackBufferWidth, parameters.BackBufferHeight, parameters.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL);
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
	HRESULT GetDeviceCaps(D3DCAPS9 *caps) { Adapter::GetCaps(caps); return D3D_OK; }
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
		*texture = new MemoryTexture(width, height, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DCubeTexture9 **texture, HANDLE *)
	{
		*texture = new MemoryCubeTexture(edge, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateVertexBuffer(UINT size, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9 **buffer, HANDLE *)
	{
		*buffer = new MemoryBuffer<IDirect3DVertexBuffer9>(size);
		return D3D_OK;
	}
	HRESULT CreateIndexBuffer(UINT size, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9 **buffer, HANDLE *)
	{
		*buffer = new MemoryBuffer<IDirect3DIndexBuffer9>(size);
		return D3D_OK;
	}
	HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9 **surface, HANDLE *)
	{
		*surface = new MemorySurface(width, height, format, D3DUSAGE_DEPTHSTENCIL);
		return D3D_OK;
	}
	HRESULT CreateOffscreenPlainSurface(UINT width, UINT height, D3DFORMAT format, D3DPOOL pool, IDirect3DSurface9 **surface, HANDLE *)
	{
		*surface = new MemorySurface(width, height, format, 0, pool);
		return D3D_OK;
	}
	HRESULT UpdateTexture(IDirect3DBaseTexture9 *, IDirect3DBaseTexture9 *) { return D3D_OK; }
	HRESULT GetFrontBufferData(UINT, IDirect3DSurface9 *) { return D3D_OK; }
	HRESULT SetRenderTarget(DWORD, IDirect3DSurface9 *surface) { SetReference(m_target, surface); return D3D_OK; }
	HRESULT GetRenderTarget(DWORD, IDirect3DSurface9 **surface) { m_target->AddRef(); *surface = m_target; return D3D_OK; }
	HRESULT SetDepthStencilSurface(IDirect3DSurface9 *surface) { SetReference(m_depth, surface); return D3D_OK; }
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
	HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9 *elements, IDirect3DVertexDeclaration9 **declaration) { *declaration = new VertexDeclaration(elements); return D3D_OK; }
	HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9 *) { return D3D_OK; }
	HRESULT SetFVF(DWORD) { return D3D_OK; }
	HRESULT CreateVertexShader(const ShaderCode &, IDirect3DVertexShader9 **shader) { *shader = new Counted<IDirect3DVertexShader9>; return D3D_OK; }
	HRESULT CreatePixelShader(const ShaderCode &, IDirect3DPixelShader9 **shader) { *shader = new Counted<IDirect3DPixelShader9>; return D3D_OK; }
	HRESULT SetVertexShader(IDirect3DVertexShader9 *) { return D3D_OK; }
	HRESULT SetPixelShader(IDirect3DPixelShader9 *) { return D3D_OK; }
	HRESULT GetRenderState(D3DRENDERSTATETYPE, DWORD *value) { *value = 0; return D3D_OK; }
	HRESULT GetSamplerState(DWORD, D3DSAMPLERSTATETYPE, DWORD *value) { *value = 0; return D3D_OK; }
	HRESULT SetVertexShaderConstantF(UINT, const float *, UINT) { return D3D_OK; }
	HRESULT SetPixelShaderConstantF(UINT, const float *, UINT) { return D3D_OK; }
	HRESULT SetStreamSource(UINT, IDirect3DVertexBuffer9 *, UINT, UINT) { return D3D_OK; }
	HRESULT SetIndices(IDirect3DIndexBuffer9 *) { return D3D_OK; }

	D3DPRESENT_PARAMETERS m_parameters;
	D3DVIEWPORT9 m_viewport = {};
	IDirect3DSurface9 *m_target, *m_depth;
};

IDirect3DDevice9 *CreateNullDevice(HWND, const D3DPRESENT_PARAMETERS &parameters) { return new NullDevice(parameters); }
