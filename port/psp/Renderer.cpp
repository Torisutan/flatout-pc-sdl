// The picture on the PSP. Not there yet, the game runs without one.
#include "../src/Resources.h"
#include "../src/Window.h"

IDirect3DDevice9 *CreateGlDevice(HWND window, const D3DPRESENT_PARAMETERS &parameters) { return CreateNullDevice(window, parameters); }
IDirect3DDevice9 *CreateGpuDevice(const D3DPRESENT_PARAMETERS &parameters) { return CreateNullDevice(NULL, parameters); }
bool OpenGpuWindow(SDL_Window *) { return false; }
bool SetGpuVsync(bool) { return false; }
void CloseGpuWindow() {}
