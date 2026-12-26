// The header of a .dds file.
#ifndef PORT_DDRAW_H
#define PORT_DDRAW_H

#include <windows.h>

#define DDPF_ALPHAPIXELS 0x1
#define DDPF_FOURCC 0x4
#define DDSCAPS2_CUBEMAP 0x200

struct DDCOLORKEY { DWORD dwColorSpaceLowValue, dwColorSpaceHighValue; };
struct DDPIXELFORMAT
{
	DWORD dwSize, dwFlags, dwFourCC;
	union { DWORD dwRGBBitCount; };
	union { DWORD dwRBitMask; };
	union { DWORD dwGBitMask; };
	union { DWORD dwBBitMask; };
	union { DWORD dwRGBAlphaBitMask; };
};
struct DDSCAPS2 { DWORD dwCaps, dwCaps2, dwCaps3, dwCaps4; };
struct DDSURFACEDESC2
{
	DWORD dwSize, dwFlags, dwHeight, dwWidth;
	union { LONG lPitch; DWORD dwLinearSize; };
	union { DWORD dwBackBufferCount; DWORD dwDepth; };
	DWORD dwMipMapCount, dwAlphaBitDepth, dwReserved;
	DWORD lpSurface;	// a pointer with 32 bits in the file
	DDCOLORKEY ddckCKDestOverlay, ddckCKDestBlt, ddckCKSrcOverlay, ddckCKSrcBlt;
	DDPIXELFORMAT ddpfPixelFormat;
	DDSCAPS2 ddsCaps;
	DWORD dwTextureStage;
};

#endif
