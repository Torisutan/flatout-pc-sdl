// Darker corners and contacts (occlusion.h)
#include "Camera.h"
#include "Light.h"
#include "RenderDevice.h"
#include "SceneRenderer.h"
#include "TrackObject.h"
#include "occlusion.h"
#include "options.h"
#include "shadows.h"

namespace
{

const float REACH = 0.9f, STRENGTH = 0.8f, FADE_START = 60.0f, FADE = 40.0f;		// meters but the second
const float SMOKE_FADE = 0.5f;
bool s_drawn, s_fades;

// Drawing empties a list, but its entries are still there
struct KeptList
{
	KeptList(DrawLists &lists, int layer) : m_list(lists.m_lists[layer]), m_end(m_list.m_end) {}
	~KeptList() { m_list.m_end = m_end; }
	DrawList &m_list;
	DrawEntry *m_end;
private:
	KeptList &operator=(const KeptList &);
};

}

OcclusionValues PortGetDepthValues(const ViewVolume &volume)
{
	OcclusionValues values = {
		{ volume.m_right / volume.m_near, volume.m_top / volume.m_near, volume.m_far / (volume.m_far - volume.m_near), volume.m_far * volume.m_near / (volume.m_near - volume.m_far) },
		{ 0.0f, 0.0f, 0.0f, 0.0f }, { REACH, STRENGTH, FADE_START, 1.0f / FADE }, { 0.0f, 1.0f / SMOKE_FADE, 0.0f, 0.0f } };
	return values;
}
bool PortHasDepth() { return s_drawn; }

void PortDrawDepth(SceneRenderer *renderer, CameraView **views, int numViews)
{
	s_drawn = (GetPortOption(OPTION_OCCLUSION) > 0.0f || GetPortOption(OPTION_EDGES) > 0.0f || GetPortOption(OPTION_CALM) > 0.0f || GetPortOption(OPTION_AIR) > 0.0f) && g_direct3DDevice->BeginDepthMap();
	if (!s_drawn)
		return;
	static const int layers[] = { 3, 0, 2, 1 };
	for (int i = 0; i < numViews; i++)
	{
		DrawLists &lists = renderer->m_drawLists[i];
		renderer->SetViewport(i, views[i]);
		for (int j = 0; j < 4; j++)
		{
			KeptList kept(lists, layers[j]);
			lists.DrawLayer(layers[j]);
		}
		if (g_scene->m_objects)
		{
			KeptList kept(lists, 10);
			lists.DrawWithMaterial(10, g_scene->m_objects->m_trunkMaterials[0]);
		}
		KeptList kept(lists, SKIN_LAYER);
		lists.DrawSkins(SKIN_LAYER);
	}
	g_direct3DDevice->EndDepthMap();
}

void PortDrawOcclusion(SceneRenderer *renderer, CameraView **views, int numViews)
{
	if (!s_drawn || GetPortOption(OPTION_OCCLUSION) <= 0.0f)
		return;
	for (int i = 0; i < numViews; i++)
	{
		renderer->SetViewport(i, views[i]);
		g_direct3DDevice->DrawOcclusion(PortGetDepthValues(views[i]->m_volume));
	}
}

void PortSetDepthView(SceneRenderer *renderer, CameraView *view, int index)
{
	s_fades = s_drawn && view && GetPortOption(OPTION_EDGES) > 0.0f;
	if (!s_fades)
		return;
	renderer->SetViewport(index, view);
	g_direct3DDevice->SetDepthValues(PortGetDepthValues(view->m_volume));
}

void PortFadeParticles(bool on)
{
	if (s_fades)
		g_direct3DDevice->SetRenderState(D3DRS_PORT_SHADOWS, on ? SHADOWS_EDGES : SHADOWS_NONE);
}

void PortSetShining(bool on, bool fades)
{
	if (GetPortOption(OPTION_LAMPS) <= 0.0f || GetPortOption(OPTION_DYNAMIC) <= 0.0f || (GetPortOption(OPTION_GLOW) <= 0.0f && GetPortOption(OPTION_LIGHT) <= 0.0f))
		return;		// a picture that ends at white would only lose colour
	g_direct3DDevice->SetRenderState(D3DRS_PORT_SHADOWS, !on ? SHADOWS_NONE : fades && s_fades ? SHADOWS_SHINES_EDGES : SHADOWS_SHINES);
}
