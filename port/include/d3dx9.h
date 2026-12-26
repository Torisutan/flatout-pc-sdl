// The part of D3DX that the game uses: effects (shaders with states, see data/shaders) and copies between picture formats.
#ifndef PORT_D3DX9_H
#define PORT_D3DX9_H

#include <d3d9.h>

#define D3DXFX_DONOTSAVESHADERSTATE 0x2
#define D3DX_FILTER_BOX 0x5
#define D3DX_FILTER_DITHER 0x80000
#define D3DX_FILTER_TRIANGLE 0x4

enum D3DXIMAGE_FILEFORMAT { D3DXIFF_BMP = 0 };
typedef const char *D3DXHANDLE;
struct D3DXTECHNIQUE_DESC { LPCSTR Name; UINT Passes, Annotations; };
struct D3DXMATRIX : public D3DMATRIX
{
	D3DXMATRIX() {}
	operator float *() { return &m[0][0]; }
	operator const float *() const { return &m[0][0]; }
	float &operator()(UINT row, UINT column) { return m[row][column]; }
};
struct D3DXVECTOR4
{
	D3DXVECTOR4() {}
	D3DXVECTOR4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
	float x, y, z, w;
};

struct ID3DXBuffer : IUnknown
{
	virtual LPVOID GetBufferPointer() = 0;
	virtual DWORD GetBufferSize() = 0;
};
typedef ID3DXBuffer *LPD3DXBUFFER;

struct ID3DXEffect : IUnknown
{
	virtual D3DXHANDLE GetParameterByName(D3DXHANDLE parent, LPCSTR name) = 0;
	virtual HRESULT GetTechniqueDesc(D3DXHANDLE technique, D3DXTECHNIQUE_DESC *desc) = 0;
	virtual HRESULT FindNextValidTechnique(D3DXHANDLE technique, D3DXHANDLE *next) = 0;
	virtual HRESULT SetTechnique(D3DXHANDLE technique) = 0;
	virtual HRESULT SetInt(D3DXHANDLE parameter, INT value) = 0;
	virtual HRESULT GetInt(D3DXHANDLE parameter, INT *value) = 0;
	virtual HRESULT SetFloat(D3DXHANDLE parameter, FLOAT value) = 0;
	virtual HRESULT SetVector(D3DXHANDLE parameter, const D3DXVECTOR4 *value) = 0;
	virtual HRESULT SetMatrix(D3DXHANDLE parameter, const D3DXMATRIX *value) = 0;
	virtual HRESULT GetString(D3DXHANDLE parameter, LPCSTR *value) = 0;
	virtual HRESULT SetTexture(D3DXHANDLE parameter, IDirect3DBaseTexture9 *value) = 0;
	virtual HRESULT Begin(UINT *passes, DWORD flags) = 0;
	virtual HRESULT BeginPass(UINT pass) = 0;
	virtual HRESULT EndPass() = 0;
	virtual HRESULT End() = 0;
	virtual HRESULT OnLostDevice() = 0;
	virtual HRESULT OnResetDevice() = 0;
};
typedef ID3DXEffect *LPD3DXEFFECT;
struct D3DXMACRO;
struct ID3DXInclude;
struct ID3DXEffectPool;

extern "C"
{
HRESULT D3DXCreateEffect(IDirect3DDevice9 *device, LPCVOID data, UINT size, const D3DXMACRO *defines, ID3DXInclude *include, DWORD flags, ID3DXEffectPool *pool,
	ID3DXEffect **effect, ID3DXBuffer **errors);
HRESULT D3DXLoadSurfaceFromMemory(IDirect3DSurface9 *surface, const PALETTEENTRY *palette, const RECT *destination, LPCVOID source, D3DFORMAT format, UINT pitch,
	const PALETTEENTRY *sourcePalette, const RECT *sourceRect, DWORD filter, D3DCOLOR colorKey);
HRESULT D3DXSaveSurfaceToFileA(LPCSTR name, D3DXIMAGE_FILEFORMAT format, IDirect3DSurface9 *surface, const PALETTEENTRY *palette, const RECT *rect);
D3DXMATRIX *D3DXMatrixOrthoOffCenterLH(D3DXMATRIX *out, FLOAT l, FLOAT r, FLOAT b, FLOAT t, FLOAT zn, FLOAT zf);
D3DXMATRIX *D3DXMatrixPerspectiveOffCenterLH(D3DXMATRIX *out, FLOAT l, FLOAT r, FLOAT b, FLOAT t, FLOAT zn, FLOAT zf);
}
#define D3DXSaveSurfaceToFile D3DXSaveSurfaceToFileA

#endif
