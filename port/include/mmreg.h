#ifndef PORT_MMREG_H
#define PORT_MMREG_H

#include <windows.h>

#define WAVE_FORMAT_PCM 1
struct __attribute__((packed)) WAVEFORMATEX { WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign, wBitsPerSample, cbSize; };

#endif
