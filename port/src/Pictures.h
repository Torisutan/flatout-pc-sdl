#ifndef PORT_PICTURES_H
#define PORT_PICTURES_H

#include <vector>
#include "Port.h"
#include "Resources.h"

// To red, green, blue and alpha with 8 bits each. The palette is only for D3DFMT_P8
void DecodePicture(const void *source, D3DFORMAT format, int pitch, UINT width, UINT height, const PALETTEENTRY *palette, std::vector<unsigned char> &pixels);

#endif
