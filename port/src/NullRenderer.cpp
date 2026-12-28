#include "NullRenderer.h"

IDirect3DDevice9 *CreateNullDevice(HWND, const D3DPRESENT_PARAMETERS &parameters) { return new NullDevice(parameters); }
