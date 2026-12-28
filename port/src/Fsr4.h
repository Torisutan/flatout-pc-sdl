// FSR 4 by AMD, only for Windows: a trained network makes the large picture. AMD gives it away as a finished library (amd_fidelityfx_upscaler_vk.dll beside the program, with its loader),
// so it can be missing, and it only runs on a Radeon RX 7000 or newer. Upscaler.cpp has FSR 3.1 for everything else
#ifndef PORT_FSR4_H
#define PORT_FSR4_H

#include "PathMemory.h"

struct Fsr4Picture
{
	const Image *m_color, *m_depth, *m_motion, *m_reactive, *m_made;	// all are in VK_IMAGE_LAYOUT_GENERAL and stay so
	uint32_t m_size[2], m_wholeSize[2];
	float m_jitter[2];
	float m_nearest, m_angle;		// of what is in the picture of the depths, and from the top of the view to its bottom
	float m_seconds;
	bool m_isNew;
};

bool WantsFsr4();			// chosen, and the library is there
void *MakeFsr4(const uint32_t *largest, const uint32_t *wholeSize);		// NULL: it does not run here
void DestroyFsr4(void *upscaler);	// the card has to be idle
bool DrawFsr4(VkCommandBuffer commands, void *upscaler, const Fsr4Picture &picture);
void CloseFsr4();

#endif
