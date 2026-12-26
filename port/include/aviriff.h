#ifndef PORT_AVIRIFF_H
#define PORT_AVIRIFF_H

#include <windows.h>

// 'abcd' of Visual C++ has its first letter on top like that of gcc, the file has it the other way round
#define FCC(letters) ((DWORD)((((letters) & 0xFF) << 24) | (((letters) & 0xFF00) << 8) | (((letters) >> 8) & 0xFF00) | (((DWORD)(letters) >> 24) & 0xFF)))
#define FOURCC_RIFF FCC('RIFF')
#define FOURCC_LIST FCC('LIST')
#define ckidMAINAVIHEADER FCC('avih')
#define ckidSTREAMLIST FCC('strl')
#define ckidSTREAMHEADER FCC('strh')
#define ckidSTREAMFORMAT FCC('strf')
#define streamtypeVIDEO FCC('vids')
#define streamtypeAUDIO FCC('auds')

struct AVIMAINHEADER
{
	DWORD fcc, cb, dwMicroSecPerFrame, dwMaxBytesPerSec, dwPaddingGranularity, dwFlags, dwTotalFrames, dwInitialFrames, dwStreams, dwSuggestedBufferSize, dwWidth, dwHeight;
	DWORD dwReserved[4];
};
struct AVISTREAMHEADER
{
	DWORD fcc, cb, fccType, fccHandler, dwFlags;
	WORD wPriority, wLanguage;
	DWORD dwInitialFrames, dwScale, dwRate, dwStart, dwLength, dwSuggestedBufferSize, dwQuality, dwSampleSize;
	struct { SHORT left, top, right, bottom; } rcFrame;
};

#endif
