// Clouds with depth (OPTION_AIR 2, air.h): both layers of the game are flat pictures, now the upper one says where there are clouds and how thick they are (CLOUDS in surfaces.glsl)
#include "RenderDevice.h"
#include "SkyDome.h"
#include "air.h"
#include "options.h"
#include "shadows.h"
#include "temporal.h"

namespace
{

int s_view = -1;

}

void PortSetCloudView(int view)
{
	s_view = view >= 0 && GetPortOption(OPTION_AIR) > 1.0f && PortGetShadowValues(view) ? view : -1;
}

bool PortBeginClouds(const SkyDome &sky)
{
	if (s_view < 0)
		return false;
	// These constants only go from -1 to 1
	float shift = PortHasMotion() ? fmodf(PortGetPictureNumber() * 0.407383f, 1.0f) : -1.0f;
	float values[4] = { sky.m_cloudTiling / (sky.m_cloudSize * 2.0f), sky.m_cloudCurvature / sky.m_cloudSize, shift, 0.0f };
	g_direct3DDevice->SetPixelShaderConstantF(4, values, 1);
	PortSetShadows(SHADOWS_CLOUDS, s_view);
	return true;
}

void PortEndClouds()
{
	PortSetShadows(SHADOWS_NONE);
}
