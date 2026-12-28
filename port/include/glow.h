#ifndef PORT_INCLUDE_GLOW_H
#define PORT_INCLUDE_GLOW_H

// Bright light that glows (OPTION_GLOW). The picture of the screen has 16 bits a colour then and keeps light that is brighter than white. At the end of a view, before what is
// written on it, that spreads around and the picture comes back between black and white. The numbers for the shaders, in their order (glow.glsl):
struct GlowValues
{
	float m_area[4];	// set by the renderer, as m_texel
	float m_texel[4];
	float m_look[4];	// brightness from which it glows, how strong, brightness from which the picture gets softer towards white. The last one is how much of the colours is gone (rain), from the renderer on with 1 added for OPTION_LIGHT, and 0 without that
};
enum { NUM_GLOW_LEVELS = 5 };

#endif
