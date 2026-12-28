// Sunbeams (air.h)
#include <math.h>
#include <string.h>
#include "Camera.h"
#include "RenderDevice.h"
#include "SceneRenderer.h"
#include "air.h"
#include "occlusion.h"
#include "options.h"
#include "shadows.h"
#include "temporal.h"
#include "weather.h"

namespace
{

const float STRENGTH = 0.8f, REACH = 100.0f;
const float FULL_SUN = 1.5f;		// ShadowValues::m_sun of a clear day. Under clouds there is less

}

void PortDrawAir(SceneRenderer *renderer, CameraView **views, int numViews)
{
	if (GetPortOption(OPTION_AIR) <= 0.0f || !PortHasDepth())
		return;
	for (int i = 0; i < numViews; i++)
	{
		const ShadowValues *shadows = PortGetShadowValues(i);
		if (!shadows)
			return;
		AirValues values;
		memset(&values, 0, sizeof(values));
		memcpy(values.m_camera, shadows->m_camera, sizeof(values.m_camera));
		memcpy(values.m_toMap, shadows->m_toLight, sizeof(values.m_toMap));
		const OcclusionValues depth = PortGetDepthValues(views[i]->m_volume);
		memcpy(values.m_volume, depth.m_volume, sizeof(values.m_volume));
		values.m_look[1] = PortHasMotion() ? 1.0f : 0.0f;
		values.m_look[2] = (float)PortGetPictureNumber();
		values.m_look[3] = REACH;
		float length = 0.0f, sun = 0.0f;
		int j;
		for (j = 0; j < 3; j++)
		{
			values.m_sun[j] = shadows->m_light[j];
			values.m_toSun[j] = -shadows->m_toLight[0][j][2];
			length += values.m_toSun[j] * values.m_toSun[j];
			sun += shadows->m_sun[j] / 3.0f;
		}
		for (j = 0; j < 3; j++)
			values.m_toSun[j] /= sqrtf(length);
		values.m_sun[3] = STRENGTH * min(sun / FULL_SUN, 1.0f) * PortGetSunInRain();
		renderer->SetViewport(i, views[i]);
		g_direct3DDevice->DrawAir(values, (int)shadows->m_sun[3]);
	}
}
