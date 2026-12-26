// The decoder for VP3 films. Not there yet, so no film opens.
#include "../../include/VideoPlayer.h"

static_assert(alignof(Matrix) == 16 && alignof(Vector4) == 16, "the matrices of the game have to be aligned");

extern "C"
{
void InitColorConversion(int) {}
int InitVideoDecoder(int, int) { return 0; }
int RegisterVp3Decoder() { return 0; }
void CloseDecoder(void *) {}
void CloseScreen(void *) {}
void *CreateDecoder(const char *, unsigned int) { return NULL; }
void *SetDecoderFormat(void *decoder, const char *, unsigned int, int, int, int) { return decoder; }
void SetDecoderData(void *, const char *) {}
void SetDecoderSize(void *, int) {}
void SetDecoderParameter(void *, int, int) {}
void *CreateScreen(char *, int, int, int) { return NULL; }
void SetScreen(void *, char *, int, int, int) {}
void SetScreenView(void *, int, int, int, int) {}
void SetScreenMode(void *, int) {}
void SetScreenQuality(void *, int) {}
void DecodeToScreen(void *, void *) {}
void CloseVideoDecoder() {}
int CloseVp3Decoder() { return 0; }
void CloseColorConversion() {}
}
