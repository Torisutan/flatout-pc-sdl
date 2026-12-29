// Drawing of a scene with its light and shadows.
// File name: inferred, see SceneRenderer.h.
#include "options.h"	// port
#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include "Smooth.h"
#include "SceneRenderer.h"
#include "Application.h"
#include "DeviceBuffers.h"
#include "Setup.h"
#include "Game.h"
#include "Race.h"
#include "RaceLoop.h"
#include "RadixSort.h"
#include "RenderDevice.h"
#include "Flares.h"
#include "CarLights.h"
#include "ParticleSystem.h"
#include "SkidMarks.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "Tree.h"
#include "Settings.h"
#include "stillobjects.h"	// port
#include "carbatches.h"	// port
#include "pieces.h"	// port
#include "glow.h"	// port
#include "occlusion.h"	// port
#include "reflections.h"	// port
#include "shadows.h"	// port

int SceneRenderer::s_count;
float SceneRenderer::s_plantEnd = 60.0f;
float SceneRenderer::s_plantStart = 30.0f;
float SceneRenderer::s_plantScale = 1.0f / 30.0f;
int SceneRenderer::s_unk68BDB8 = 255;
int SceneRenderer::s_unk68BDBC = 1;
Vector2 SceneRenderer::s_circle[256];
DrawCall SceneRenderer::s_plantCall;
PlantSettings *SceneRenderer::s_plants;
float SceneRenderer::s_plantHeights[NUM_PLANT_KINDS][NUM_PLANT_SIZES];
float SceneRenderer::s_plantWidths[NUM_PLANT_KINDS][NUM_PLANT_SIZES];
float SceneRenderer::s_plantMaxWidth = 0.5f;
PlantRange SceneRenderer::s_plantX;
PlantRange SceneRenderer::s_plantY;
PlantRange SceneRenderer::s_plantZ;
Vector3 SceneRenderer::s_plantSways[16];
float SceneRenderer::s_plantCorners[5] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };

// port: the end of the list when the option turns the shadows off or others take their place
static CarShadow **GetFirstShadow(bool canBeDynamic)
{
	return GetPortOption(OPTION_SHADOWS) > 0.0f && !(canBeDynamic && PortHasDynamicShadows()) ? g_carShadows.Begin() : g_carShadows.End();
}

// port: draws the cars into the textures of their shadows. The PSP has no room for all in the same size: the nearest ones come first, without those that cannot be seen
static void DrawShadowTextures(const CameraView *view, bool canBeDynamic)
{
#ifdef __PSP__
	enum { MOST = 12 };
	const float farthest = 80.0f;
	CarShadow *shadows[MOST];
	float distances[MOST];
	int count = 0;
	for (CarShadow **shadow = GetFirstShadow(canBeDynamic); shadow != g_carShadows.End(); shadow++)
	{
		(*shadow)->Collect(view);
		if (!(*shadow)->m_textureCall.m_numVertices)
			continue;
		Vector3 way = ((*shadow)->m_bounds.m_min + (*shadow)->m_bounds.m_max) * 0.5f - *(const Vector3 *)view->m_worldMatrix.m[3];
		const float distance = way.Length();
		if (distance > farthest || way.Dot(*(const Vector3 *)view->m_worldMatrix.m[2]) < -5.0f)
			continue;
		int place = count < MOST ? count++ : MOST;
		for (; place > 0 && distances[place - 1] > distance; place--)
		{
			if (place == MOST)
				continue;
			shadows[place] = shadows[place - 1];
			distances[place] = distances[place - 1];
		}
		if (place == MOST)
			continue;
		shadows[place] = *shadow;
		distances[place] = distance;
	}
	for (int i = 0; i < count; i++)
		shadows[i]->DrawTexture();
#else
	for (CarShadow **shadow = GetFirstShadow(canBeDynamic); shadow != g_carShadows.End(); shadow++)
		(*shadow)->DrawTexture();
#endif
}

// FUNCTION: FLATOUT 0x0047bf60
// name: inferred - constructor
SceneRenderer::SceneRenderer()
{
	Tree::SetDetail(g_settings.m_trackDetail);
	m_nodes = NULL;
	m_unk198 = 1;
	InitPlants();
	m_numViewports = 1;
	m_drawLists = NULL;
	m_maxVisible = 0;
}

// FUNCTION: FLATOUT 0x0047bff0
// name: inferred - destructor
SceneRenderer::~SceneRenderer()
{
	s_count--;
	delete[] m_drawLists;
}

// FUNCTION: FLATOUT 0x0047c0b0
// name: inferred - makes the buffers for the shadows
void SceneRenderer::SetNumViewports(int count)
{
	m_numViewports = count;
	m_drawLists = new DrawLists[count];
}

// FUNCTION: FLATOUT 0x0047c120
// name: inferred - gives the device the viewport and the camera, but an angle of view of its own, nearly 83 degrees
void SceneRenderer::SetFixedView(int index, const CameraView *view)
{
	RenderDevice *device = g_renderDevice;
	float ratio = GetAspectRatio(device, m_numViewports);
	ViewVolume volume;
	volume.SetPerspective(1.4486198f, 1.0f / ratio, view->m_nearClipping, view->m_farClipping);
	volume.Widen(g_widening);	// port
	const RaceViewport &viewport = g_race->m_viewports[index];
	device->SetViewport(viewport.m_x, viewport.m_y, viewport.m_width, viewport.m_height, index);
	device->SetCameraMatrix(view->m_worldMatrix);
	device->SetProjection(volume);
}

// FUNCTION: FLATOUT 0x0047c200
// name: inferred - takes the light, the colors, the nodes and the plants of the scene
void SceneRenderer::SetScene(Scene *scene)
{
	m_unk150[2] = scene->m_sunColor;
	m_unk150[0] = scene->m_ambientColor;
	m_unk150[1] = scene->m_ambientBlack;
	m_unk150[3] = scene->m_specularColor;
	m_light.m_diffuse.Set(m_unk150[2].x, m_unk150[2].y, m_unk150[2].z, 1.0f);
	m_light.m_ambient = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
	m_light.m_specular = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
	m_light.m_falloff = 1.0f;
	m_light.m_attenuation0 = 0.0f;
	m_light.m_attenuation1 = 1.0f;
	m_light.m_attenuation2 = 0.0f;
	m_light.m_unk14C = scene->m_sunIntensity;
	m_light.m_matrix = scene->m_lightMatrix;
	m_light.m_worldMatrix = scene->m_lightMatrix;
	m_light.m_range = 1000.0f;
	m_nodes = &scene->m_nodes;
	SetPlants(&scene->m_plants);
}

// FUNCTION: FLATOUT 0x0047c390
// name: inferred - lists what the camera sees and tells the cars whether it looks at them from the inside
void SceneRenderer::FindVisible(int index, const CameraView *view)
{
	Race *race = g_race;
	if (race)
	{
		RaceScreen *screen = g_raceScreens->m_screens[index];
		ViewSelection *selection = screen->m_unk340;
		Car *car = NULL;
		if (selection->m_player)
			car = selection->m_player->m_unk33C ? NULL : selection->m_player->m_car;
		int type = -1;
		if (selection == screen->m_unk344 || selection == screen->m_unk348)
			type = selection->GetCamera()->m_position->GetType();
		m_insideCars[index] = type == 3 ? car : NULL;
		int i;
		for (i = 0; i < race->GetNumPlayers(); i++)
			m_unk1BC[index][i] = 0;
		for (i = 0; i < race->GetNumPlayers(); i++)
		{
			Car *other = race->GetPlayer(i)->m_car;
			if (other)
			{
				int mode = 1;
				if (other == car && type == 3)
					mode = 2;
				other->SetViewMode(mode);
#ifdef __PSP__
				if (mode == 1)
					other->HideDetails(view);	// port
#endif
			}
		}
	}
	m_visible.Clear();
	float scale = 256.0f;
	if (m_numViewports > 1)
		scale = 128.0f;
	m_nodes->FindAllVisible(view, (VisibleSector **)&m_visible.m_end, scale * g_drawDistance / (float)tan(view->m_fov * 0.5f));	// port: g_drawDistance
	if (m_visible.GetCount() > m_maxVisible)
		m_maxVisible = m_visible.GetCount();
}

// FUNCTION: FLATOUT 0x0047c570
// name: inferred - draws a race, every layer for each viewport before the next layer
void SceneRenderer::DrawRace(CameraView **views, int drawArrows, const float *fovScales)
{
	int numViewports = m_numViewports;
	RenderDevice *device = g_renderDevice;
	m_viewport = -1;
	float ratio = GetAspectRatio(device, numViewports);
	float fovs[4];
	int i;
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		if (fovScales)
		{
			fovs[i] = view->m_fov;
			view->m_fov *= fovScales[i];
			view->m_aspectRatio = ((fovScales[i] - 1.0f) * 0.5f + 1.0f) * ratio;
		}
		else
			view->m_aspectRatio = ratio;
		view->m_unk11C = atanf(view->m_fov * 0.5f) * 1.2820513f;
		// port: m_farClipping stays as it is, the particles take it and influence the random numbers
#ifdef __PSP__
		// 400 instead of 1000 m, unless a longer view is chosen: a picture takes 7 % less time, and only the farthest trees are missing in front of the hills of the sky
		view->m_volume.SetPerspective(view->m_fov, 1.0f / view->m_aspectRatio, view->m_nearClipping, view->m_farClipping * (g_drawDistance < 0.5f ? 0.4f : max(g_drawDistance, 1.0f)));
#else
		view->m_volume.SetPerspective(view->m_fov, 1.0f / view->m_aspectRatio, view->m_nearClipping, view->m_farClipping * max(g_drawDistance, 1.0f));
#endif
		view->m_volume.Widen(g_widening);	// port
	}
	device->Unk80();
	device->SetSun(&m_light, 0);
	device->SetLight(m_unk150[1], m_unk150[0]);
	device->SetUnk6C4B40(m_unk150[3]);
	device->SetState(8, 0);
	device->SaveRenderTarget();
	device->SetState(2, 0);
	device->SetState(3, 8);
	DrawShadowTextures(views[0], true);	// port
	PortDrawShadowMaps(this, views, numViewports);	// port
	Car *followed[4];	// port
	for (i = 0; i < numViewports; i++)
	{
		Player *player = g_raceScreens->m_screens[i]->m_unk340->m_player;
		followed[i] = player && !player->m_unk33C ? player->m_car : NULL;
	}
	PortDrawReflections(this, views, followed, numViewports);
	if (g_scene->m_flares)
		g_scene->m_flares->Unk4c7500(views[0], m_drawLists, &m_visible);
	device->RestoreRenderTarget();
	g_displayAdapter->Clear(0, 1.0f, numViewports == 3 ? CLEAR_COLOR | CLEAR_DEPTH : CLEAR_DEPTH);	// port: nothing is drawn in the last quarter
	device->SetState(2, 1);
	device->SetState(3, 4);
	device->ResetWorldMatrix();
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		g_scene->DrawSky(views[i], g_race->GetTime());
	}

	Scene *scene = g_scene;
	Image *shadowMap = scene->m_shadowMap;
	TrackCollision *collision = scene->m_collision;
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		FindVisible(i, view);
		DrawLists *lists = &m_drawLists[i];
		lists->Clear();
#ifdef __PSP__
		DrawCarBatches(view, lists->m_lists);	// port
		BeginStillObjects(view, lists->m_lists);
#endif
		VisibleSector *visible = (VisibleSector *)m_visible.m_begin;
		int count = m_visible.GetCount();
		for (int j = 0; j < count; j++)
		{
			SceneNode *node = visible->m_node;
			if (node->m_unk4 == 1)
			{
				ObjectNode *object = (ObjectNode *)node;
				ObjectState *state = object->m_state;
				if (state)
				{
					if (state->m_unk0 && shadowMap)
						state->FindShadow(collision, shadowMap);
					object->m_unkC = (state->m_unk2 << 8 | state->m_unk1) << 16 | 1;
				}
			}
			else if (node->m_unk4 == 6)
			{
				TrackModel *drawn = (TrackModel *)node;
				ObjectState *state = drawn->m_state;
				if (state)
				{
					if (state->m_unk0 && shadowMap)
						state->FindShadow(collision, shadowMap);
					drawn->m_unkC = (state->m_unk2 << 8 | state->m_unk1) << 16 | 1;
				}
			}
			node->Draw(view, visible->m_planes, lists->m_lists);
			visible++;
		}
	}
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		for (CarShadow **shadow = GetFirstShadow(true); shadow != g_carShadows.End(); shadow++)
			(*shadow)->Draw(view, 63, m_drawLists[i].m_lists);
	}
	device->SetState(2, 1);
	device->SetState(3, 4);
	PortDrawDepth(this, views, numViewports);	// port
#ifndef __PSP__
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		PortSetShadows(SHADOWS_GROUND, i);	// port
		m_drawLists[i].DrawLayer(3);
		PortSetShadows(SHADOWS_NONE);	// port
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		PortSetShadows(SHADOWS_PAINTED, i);	// port
		m_drawLists[i].DrawLayer(0);
		PortSetShadows(SHADOWS_NONE);	// port
	}
#endif
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		PortSetShadows(SHADOWS_PAINTED, i);	// port
		m_drawLists[i].DrawWithMaterial(10, scene->m_objects->m_trunkMaterials[0]);
		PortSetShadows(SHADOWS_NONE);	// port
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		PortSetShadows(SHADOWS_LIT, i);	// port
		m_drawLists[i].DrawLayer(2);
		PortSetShadows(SHADOWS_NONE);	// port
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		PortSetShadows(SHADOWS_LIT, i);	// port
		m_drawLists[i].DrawLayer(1);
		PortSetShadows(SHADOWS_NONE);	// port
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		PortSetShadows(SHADOWS_LIT, i);	// port
		m_drawLists[i].DrawSkins(SKIN_LAYER);
		PortSetShadows(SHADOWS_NONE);	// port
	}
#ifdef __PSP__
	// port: the ground comes last of all that is solid. Its new parts are still being read, and what stands on it covers a part of it
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawLayer(3);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawLayer(0);
	}
#endif
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		DrawSkidMarks(&scene->m_unkDE0, views[i]);
	}
	PortDrawOcclusion(this, views, numViewports);	// port
	device->ResetWorldMatrix();
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawLayer(4);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		DrawList &list = m_drawLists[i].m_lists[18];
		if (list.m_begin != list.m_end)
			list.Clear();
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawLayer(5);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawTransparent(19);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawFarTrees(16, scene->m_objects->m_farTreeMaterials[1]);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawFarTrees(15, scene->m_objects->m_farTreeMaterials[0]);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawTransparentWithMaterial(scene->m_objects->m_branchMaterials[1], 12);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawTransparentWithMaterial(scene->m_objects->m_branchMaterials[0], 11);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawLeaves(14, scene->m_objects->m_leafMaterials[1]);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawLeaves(13, scene->m_objects->m_leafMaterials[0]);
	}
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		if (m_unk198)
			m_drawLists[i].DrawTransparent(6);
		else
			m_drawLists[i].DrawLayer2(6);
	}
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		TrackObjects *objects = scene->m_objects;
		if (objects && !objects->m_wires.IsEmpty())
			DrawWires(objects->m_wires, view, &scene->m_unkF20);
	}
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		PortSetShadows(SHADOWS_LIT, i);	// port
		m_drawLists[i].DrawFarToNear(7);
		PortSetShadows(SHADOWS_NONE);	// port
	}
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		DrawLamps(view);
	}
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		DrawPlants(view, device, view->m_nearClipping);
	}
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawLayer(8);
	}
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		PortSetDepthView(this, view, i);	// port
#ifdef __PSP__
		if (!g_isBetweenSteps)		// port: need not be counted a second time for the original's view
			g_particleRenderer.Draw(view, &scene->m_unkE80, view->m_nearClipping, m_insideCars[i]);
		else
#endif
		if (g_smoothing || g_sideWidth || PortMovesParticles())	// port
		{
			g_particleRenderer.DrawUncounted(view, &scene->m_unkE80, view->m_nearClipping, m_insideCars[i]);
			if (!g_isBetweenSteps)
				g_particleRenderer.CountVisible(GetExactView(view), view->m_nearClipping, m_insideCars[i]);
		}
		else
			g_particleRenderer.Draw(view, &scene->m_unkE80, view->m_nearClipping, m_insideCars[i]);
	}
	PortSetDepthView(this, NULL, 0);	// port
	if (!g_isBetweenSteps)	// port
		g_particleRenderer.ChooseDetail();
	for (i = 0; i < numViewports; i++)
	{
		SetViewport(i, views[i]);
		m_drawLists[i].DrawLayer(9);
	}
	device->DrawLines();
	device->SetState(2, 0);
	device->SetState(3, 8);
	device->SetState(8, 0);
	for (i = 0; i < numViewports; i++)
	{
		CameraView *view = views[i];
		SetViewport(i, view);
		if (scene->m_flares)
			scene->m_flares->Draw(view);
	}
	device->Flush(3);
	device->ResetWorldMatrix();
	for (i = 0; i < numViewports; i++)	// port
	{
		static const GlowValues glow = { { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.9f, 0.6f, 0.9f, 0.0f } };
		SetViewport(i, views[i]);
		g_direct3DDevice->DrawGlow(glow);
	}
	if (drawArrows)
	{
		for (i = 0; i < numViewports; i++)
		{
			SetFixedView(i, views[i]);
			g_race->m_viewports[i].m_player->DrawArrow();
		}
	}
	if (fovScales)
	{
		for (i = 0; i < numViewports; i++)
		{
			views[i]->m_fov = fovs[i];
			views[i]->m_aspectRatio = ratio;
		}
	}
	device->SetViewport(0, 0, device->m_width, device->m_height, -1);
}

// FUNCTION: FLATOUT 0x0047e080
// name: inferred - draws the scene for the menu: the first camera looks, every viewport gets its lists
void SceneRenderer::Draw(CameraView **views)
{
	int time = g_application->m_timer.m_time;
	int numViewports = m_numViewports;
	m_viewport = -1;
	RenderDevice *device = g_renderDevice;
	float ratio = GetAspectRatio(device, numViewports);
	CameraView *view = views[0];
	view->m_aspectRatio = ratio;
	view->m_unk11C = atanf(view->m_fov * 0.5f) * 1.2820513f;
	view->m_volume.SetPerspective(view->m_fov, 1.0f / view->m_aspectRatio, view->m_nearClipping, view->m_farClipping);
	view->m_volume.Widen(g_widening);	// port
	device->Unk80();
	device->SetSun(&m_light, 0);
	device->SetLight(m_unk150[1], m_unk150[0]);
	device->SetUnk6C4B40(m_unk150[3]);
	device->SetState(8, 0);
	device->SaveRenderTarget();
	device->SetState(2, 0);
	device->SetState(3, 8);
	DrawShadowTextures(view, false);	// port
	device->RestoreRenderTarget();
	g_displayAdapter->Clear(0, 1.0f, CLEAR_COLOR | CLEAR_DEPTH);
	device->SetState(2, 1);
	device->SetState(3, 4);
	device->ResetWorldMatrix();
	m_viewport = 0;
	device->SetViewport(0, 0, device->m_width, device->m_height, -1);
	device->SetCameraMatrix(view->m_worldMatrix);
	device->SetProjection(view->m_volume);
	g_scene->DrawSky(view, time);

	Scene *scene = g_scene;
	Image *shadowMap = scene->m_shadowMap;
	TrackCollision *collision = scene->m_collision;
	for (int i = 0; i < numViewports; i++)
	{
		FindVisible(i, view);
		DrawLists *lists = &m_drawLists[i];
		lists->Clear();
		VisibleSector *visible = (VisibleSector *)m_visible.m_begin;
		int count = m_visible.GetCount();
		for (int j = 0; j < count; j++)
		{
			SceneNode *node = visible->m_node;
			if (node->m_unk4 == 1)
			{
				ObjectNode *object = (ObjectNode *)node;
				ObjectState *state = object->m_state;
				if (state)
				{
					if (state->m_unk0 && shadowMap)
						state->FindShadow(collision, shadowMap);
					object->m_unkC = (state->m_unk2 << 8 | state->m_unk1) << 16 | 1;
				}
			}
			else if (node->m_unk4 == 6)
			{
				TrackModel *drawn = (TrackModel *)node;
				ObjectState *state = drawn->m_state;
				if (state)
				{
					if (state->m_unk0 && shadowMap)
						state->FindShadow(collision, shadowMap);
					drawn->m_unkC = (state->m_unk2 << 8 | state->m_unk1) << 16 | 1;
				}
			}
			node->Draw(view, visible->m_planes, lists->m_lists);
			visible++;
		}
	}

	DrawLists *lists = m_drawLists;
	for (CarShadow **next = g_carShadows.Begin(); next != g_carShadows.End(); next++)
		(*next)->Draw(view, 63, lists->m_lists);
	device->SetState(2, 1);
	device->SetState(3, 4);
	lists->DrawLayer(3);
	lists->DrawLayer(0);
	lists->DrawWithMaterial(10, scene->m_objects->m_trunkMaterials[0]);
	lists->DrawLayer(2);
	lists->DrawLayer(1);
	lists->DrawSkins(SKIN_LAYER);
	DrawSkidMarks(&scene->m_unkDE0, view);
	device->ResetWorldMatrix();
	lists->DrawLayer(4);
	lists->DrawLayer(5);
	lists->DrawTransparent(19);
	lists->DrawFarTrees(16, scene->m_objects->m_farTreeMaterials[1]);
	lists->DrawFarTrees(15, scene->m_objects->m_farTreeMaterials[0]);
	lists->DrawTransparentWithMaterial(scene->m_objects->m_branchMaterials[1], 12);
	lists->DrawTransparentWithMaterial(scene->m_objects->m_branchMaterials[0], 11);
	lists->DrawLeaves(14, scene->m_objects->m_leafMaterials[1]);
	lists->DrawLeaves(13, scene->m_objects->m_leafMaterials[0]);
	if (m_unk198)
		lists->DrawTransparent(6);
	else
		lists->DrawLayer2(6);
	if (scene->m_objects && !scene->m_objects->m_wires.IsEmpty())
		DrawWires(scene->m_objects->m_wires, view, &scene->m_unkF20);
	lists->DrawFarToNear(7);
	DrawPlants(view, device, view->m_nearClipping);
	lists = m_drawLists;
	lists->DrawLayer(8);
	g_particleRenderer.Draw(view, &scene->m_unkE80, view->m_nearClipping, NULL);
	g_particleRenderer.ChooseDetail();
	lists->DrawLayer(9);
	device->DrawLines();
	device->SetState(2, 0);
	device->SetState(3, 8);
	device->SetState(8, 0);
	device->Flush(3);
	device->SetViewport(0, 0, device->m_width, device->m_height, -1);
}

// FUNCTION: FLATOUT 0x0047e5f0
// name: inferred - distances of the plants by the track detail; the first object also fills the tables
void SceneRenderer::InitPlants()
{
	if (s_count == 0)
	{
		if (g_settings.m_trackDetail >= 0 && g_settings.m_trackDetail <= 1)
		{
			m_plantEnd = 80.0f;
			m_plantStart = 50.0f;
		}
		else
		{
			m_plantEnd = 150.0f;
			m_plantStart = 100.0f;
		}
		m_plantEnd *= g_drawDistance;	// port
		m_plantStart *= g_drawDistance;
		s_plantEnd = m_plantEnd;
		s_plantStart = m_plantStart;
		s_unk68BDB8 = 255;
		s_plantScale = 1.0f / (s_plantEnd - s_plantStart);
		s_unk68BDBC = 1;
		for (int i = 0; i < 256; i++)
		{
			float angle = i * (6.2831855f / 256.0f);
			s_circle[i].x = cosf(angle);
			s_circle[i].y = sinf(angle);
		}
		s_plantCall.m_format = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
		s_plantCall.m_vertexSize = sizeof(SpriteVertex);
		s_plantCall.m_primitiveType = D3DPT_TRIANGLELIST;
	}
	s_count++;
}

// FUNCTION: FLATOUT 0x0047e6d0
// name: inferred - sizes and steps for the plants of a scene
void SceneRenderer::SetPlants(PlantSettings *plants)
{
	s_plantMaxWidth = 0.0f;
	s_plants = plants;
	s_plantCall.m_material = &plants->m_material;
	for (int kind = 0; kind < NUM_PLANT_KINDS; kind++)
	{
		if (s_plantMaxWidth < plants->m_maxSizes[kind].x)
			s_plantMaxWidth = plants->m_maxSizes[kind].x;
		float rangeX = plants->m_maxSizes[kind].x - plants->m_minSizes[kind].x;
		float rangeY = plants->m_maxSizes[kind].y - plants->m_minSizes[kind].y;
		float minX = plants->m_minSizes[kind].x;
		float minY = plants->m_minSizes[kind].y;
		for (int size = 0; size < NUM_PLANT_SIZES; size++)
		{
			float part = size * (1.0f / 255.0f);
			s_plantWidths[kind][size] = part * rangeX + minX;
			s_plantHeights[kind][size] = part * rangeY + minY;
		}
	}
	s_plantX.m_min = plants->m_x.m_min;
	s_plantX.m_max = (plants->m_x.m_max - plants->m_x.m_min) * (1.0f / 4095.0f);
	s_plantY.m_min = plants->m_y.m_min;
	s_plantY.m_max = (plants->m_y.m_max - plants->m_y.m_min) * (1.0f / 65535.0f);
	s_plantZ.m_min = plants->m_z.m_min;
	s_plantZ.m_max = (plants->m_z.m_max - plants->m_z.m_min) * (1.0f / 4095.0f);
}

#ifdef __PSP__
// port: the vector unit makes the place and the opacity of a plant from its packed numbers and the corners from that. Beside the registers of
// Frustum::LoadPlanes: M600 the rows for x, y, z and the opacity, C700 the place, C710 to C730 what is worked on
static void LoadPlantRows(const float (*rows)[4])
{
	__asm__ volatile (
		"lv.q	C600, 0(%0)\n"
		"lv.q	C610, 16(%0)\n"
		"lv.q	C620, 32(%0)\n"
		"lv.q	C630, 48(%0)\n"
		: : "r"(rows), "m"(*(const float (*)[4][4])rows));
}
static __forceinline int PlacePlant(int x, int y, int z)
{
	int alpha;
	__asm__ volatile (
		"mtv	%1, S710\n"
		"mtv	%2, S711\n"
		"mtv	%3, S712\n"
		"vi2f.t	C710, C710, 0\n"
		"vone.s	S713\n"
		"vtfm4.q	C700, M600, C710\n"
		"vf2in.s	S710, S703, 0\n"
		"vone.s	S703\n"
		"mfv	%0, S710\n"
		: "=r"(alpha) : "r"(x), "r"(y), "r"(z));
	return alpha;
}
// Whether it reaches into the picture, distance is that from the first plane. Leaves width and height in C720
static __forceinline bool TestPlant(const float &width, const float &height, float &distance)
{
	float least;
	__asm__ volatile (
		"lv.s	S720, %2\n"
		"lv.s	S721, %3\n"
		"vfim.s	S722, 1.2\n"
		"vtfm4.q	C420, M000, C700\n"
		"vmul.s	S722, S722, S720\n"
		"vdot.q	S500, C100, C700\n"
		"vdot.q	S501, C110, C700\n"
		"vadd.s	S722, S722, S721\n"
		"vmin.p	C510, C420, C422\n"
		"vmin.p	C510, C510, C500\n"
		"vmin.s	S510, S510, S511\n"
		"vadd.s	S510, S510, S722\n"
		"mfv	%1, S420\n"
		"mfv	%0, S510\n"
		: "=r"(least), "=r"(distance) : "m"(width), "m"(height));
	return !(least < 0.0f);
}
static __forceinline void WritePlant(SpriteVertex *corners, const Vector2 &direction, const Vector3 &sway)
{
	__asm__ volatile (
		"lv.s	S710, %4\n"			// the way along the picture of the plant
		"lv.s	S712, %5\n"
		"lv.s	S730, %6\n"
		"lv.s	S731, %7\n"
		"lv.s	S732, %8\n"
		"vzero.s	S711\n"
		"vscl.p	C730, C730, S721\n"	// bend and height of the top
		"vmul.s	S510, S712, S730\n"
		"vmul.s	S512, S710, S730\n"
		"vscl.t	C710, C710, S720\n"	// half of the width
		"vscl.t	C500, C710, S732\n"
		"vadd.s	S500, S500, S510\n"
		"vmov.s	S501, S731\n"
		"vsub.s	S502, S502, S512\n"
		"vadd.t	C510, C700, C710\n"
		"vsub.t	C520, C700, C710\n"
		"sv.s	S510, 0+%0\n"
		"sv.s	S511, 4+%0\n"
		"sv.s	S512, 8+%0\n"
		"vadd.t	C510, C510, C500\n"
		"sv.s	S520, 0+%1\n"
		"sv.s	S521, 4+%1\n"
		"sv.s	S522, 8+%1\n"
		"vadd.t	C520, C520, C500\n"
		"sv.s	S510, 0+%3\n"
		"sv.s	S511, 4+%3\n"
		"sv.s	S512, 8+%3\n"
		"sv.s	S520, 0+%2\n"
		"sv.s	S521, 4+%2\n"
		"sv.s	S522, 8+%2\n"
		: "=o"(corners[0].m_position), "=o"(corners[1].m_position), "=o"(corners[2].m_position), "=o"(corners[3].m_position)
		: "m"(direction.x), "m"(direction.y), "m"(sway.x), "m"(sway.y), "m"(sway.z));
}
#endif

// FUNCTION: FLATOUT 0x0047e7d0
// name: inferred - draws the plants of the visible sectors, from far to near; they sway and fade with the distance
void SceneRenderer::DrawPlants(CameraView *view, RenderDevice *device, float nearDistance)
{
	if (!g_settings.m_trackDetail)
		return;
	m_visible.Clear();
	m_nodes->FindVisibleInTree(view, (VisibleSector **)&m_visible.m_end, m_plantEnd);
	int numSectors = m_visible.GetCount();
	if (numSectors == 0)
		return;
	float *distances = (float *)_alloca(numSectors * sizeof(float));	// port: 1024 in the original
	Sector **sectors = (Sector **)_alloca(numSectors * sizeof(Sector *));
	int i;
	for (i = 0; i < numSectors; i++)
	{
		sectors[i] = ((VisibleSector *)m_visible.m_begin)[i].m_sector;
		distances[i] = sectors[i]->m_distance;
	}
	RadixSort(distances, (void **)sectors, numSectors, 1);

	float turn;
	if (g_race)
		turn = (g_race->GetTime() & 4095) * (6.2831855f / 4096.0f);
	else
		turn = (g_application->m_timer.m_time & 4095) * (6.2831855f / 4096.0f);
	for (i = 0; i < 16; i++)
	{
		float angle = i * (6.2831855f / 16.0f) + turn;
		float sway = sinf(angle) * 0.27925268f;
		s_plantSways[i].x = sinf(sway);
		s_plantSways[i].y = cosf(sway);
		s_plantSways[i].z = cosf(angle) * 0.1f;
	}

	const Matrix &matrix = view->m_worldMatrix;
	const Vector3 &front = *(const Vector3 *)matrix.m[2];
	Vector4 plane;
	plane.x = front.x;
	plane.y = front.y;
	plane.z = front.z;
	plane.w = -front.Dot(*(const Vector3 *)matrix.m[3]) - m_plantStart;
	float scale = 255.0f / (m_plantEnd - m_plantStart);
	Vector4 fade;
	fade.x = -(scale * plane.x);
	fade.y = -(scale * plane.y);
	fade.z = -(scale * plane.z);
	fade.w = 255.0f - scale * plane.w;
	int maxAlpha = (int)(Rounded)((m_plantEnd - nearDistance) * scale);

	VertexBuffer *vertexBuffer = device->GetDynamicVertexBuffer(s_plantCall.m_format, s_plantCall.m_vertexSize);
	IndexBuffer *indexBuffer = device->GetQuadIndices();
	s_plantCall.m_indexBuffer = indexBuffer;
	s_plantCall.m_vertexBuffer = vertexBuffer;
	if (!vertexBuffer || !indexBuffer)
		return;
	device->ResetWorldMatrix();
	device->BeginMaterial(&s_plants->m_material);
	device->BeginPass(0);
#ifdef __PSP__
	SpriteVertex *vertices;		// port: written where they stay, and only those that reach into the picture
	m_nodes->m_frustum.LoadPlanes();
	const float __attribute__((aligned(16))) rows[4][4] = {
		{ s_plantX.m_max, 0.0f, 0.0f, s_plantX.m_min },
		{ 0.0f, s_plantY.m_max, 0.0f, s_plantY.m_min },
		{ 0.0f, 0.0f, s_plantZ.m_max, s_plantZ.m_min },
		{ s_plantX.m_max * fade.x, s_plantY.m_max * fade.y, s_plantZ.m_max * fade.z, s_plantX.m_min * fade.x + s_plantY.m_min * fade.y + s_plantZ.m_min * fade.z + fade.w }
	};
	LoadPlantRows(rows);
	static const bool isOld = getenv("FLATOUT_NEARPLANTS") != NULL;
#else
	char memory[64 + 4 * sizeof(SpriteVertex)];
	SpriteVertex *corners = (SpriteVertex *)(((uintptr_t)memory + 63) & ~(uintptr_t)63);
	SpriteVertex *vertices;
#endif
	int numFree = 0;
	int capacity = 0;
	for (i = 0; i < numSectors; i++)
	{
		int numPlants = sectors[i]->m_numPlants;
		if (numPlants > numFree)
		{
			if (numFree < capacity)
			{
				int count = capacity - numFree;
				s_plantCall.m_numVertices = count * 4;
				s_plantCall.m_numPrimitives = count * 2;
				s_plantCall.m_numIndices = count * 6;
				s_plantCall.m_firstVertex = vertexBuffer->m_firstVertex;
				s_plantCall.m_unk20 = 0;
				vertexBuffer->Unlock();
				device->Draw(&s_plantCall, 0);
#ifdef __PSP__
				m_nodes->m_frustum.LoadPlanes();	// port: the drawing uses the vector unit too
				LoadPlantRows(rows);
#endif
			}
#ifdef __PSP__
			capacity = numPlants > 1024 ? numPlants : 1024;		// port: little memory
#else
			capacity = 2048;
#endif
			vertices = (SpriteVertex *)vertexBuffer->Lock(capacity * 4 * sizeof(SpriteVertex));
			numFree = capacity;
		}
		const Plant *plant = sectors[i]->m_plants;
#ifdef __PSP__
		SpriteVertex *corners = vertices;
		for (const Plant *const end = plant + numPlants; plant != end; plant++)
		{
			const int place = plant->m_place;
			int alpha = PlacePlant(place & 4095, plant->m_y, place >> 12 & 4095);
			if (alpha < 0 || alpha > maxAlpha)
				continue;
			if (alpha > 255)
				alpha = 255;
			const int bits = (unsigned int)place >> 24, kind = bits >> 2 & 3, size = plant->m_size;
			float distance;
			if (!TestPlant(s_plantWidths[kind][size], s_plantHeights[kind][size], distance))
				continue;
			WritePlant(corners, s_circle[plant->m_angle], s_plantSways[bits >> 4]);
			if (distance < 4.0f && !isOld)
			{
				// the chip leaves out a triangle with a corner far beside the picture, so half of a plant next to the camera came and went. Such a plant fades
				// out before that
				const Vector3 &eye = *(const Vector3 *)matrix.m[3];
				float nearest = 1.0f;
				for (int k = 0; k < 4; k++)
					nearest = min(nearest, front.Dot(corners[k].m_position - eye));
				if (nearest <= 0.25f)
					continue;
				alpha = (int)(alpha * (nearest - 0.25f) * (1.0f / 0.75f));
			}
			const DWORD color = (plant->m_color & 0xFFFFFF) | (alpha << 24);
			const float *const u = &s_plantCorners[bits & 3], *const v = &s_plantCorners[kind];
			corners[0].m_u = corners[3].m_u = u[1];
			corners[1].m_u = corners[2].m_u = u[0];
			corners[0].m_v = corners[1].m_v = v[1];
			corners[2].m_v = corners[3].m_v = v[0];
			corners[0].m_color = corners[1].m_color = corners[2].m_color = corners[3].m_color = color;
			corners += 4;
		}
		numFree -= (corners - vertices) >> 2;
		vertices = corners;
#else
		for (int j = 0; j < numPlants; j++)
		{
			int place = plant->m_place & 0xFFFFFF;
			Vector3 position;
			position.x = (place & 4095) * s_plantX.m_max + s_plantX.m_min;
			position.z = (place >> 12) * s_plantZ.m_max + s_plantZ.m_min;
			position.y = plant->m_y * s_plantY.m_max + s_plantY.m_min;
			int alpha = (int)(Rounded)(position.x * fade.x + position.y * fade.y + position.z * fade.z + fade.w);
			if (alpha >= 0 && alpha <= maxAlpha)
			{
				if (alpha >= 255)
					alpha = 255;
				int kind = (plant->m_bits & 12) >> 2;
				int size = plant->m_size;
				unsigned char angle = plant->m_angle;
				int sway = plant->m_bits >> 4;
				float width = s_circle[angle].x * s_plantWidths[kind][size];
				float depth = s_circle[angle].y * s_plantWidths[kind][size];
				corners[0].m_position = Vector3(position.x + width, position.y, position.z + depth);
				corners[1].m_position = Vector3(position.x - width, position.y, position.z - depth);
				float bend = s_plantSways[sway].x * s_plantHeights[kind][size];
				float topX = bend * s_circle[angle].y + width * s_plantSways[sway].z;
				float topZ = depth * s_plantSways[sway].z - bend * s_circle[angle].x;
				DWORD color = (plant->m_color & 0xFFFFFF) | (alpha << 24);
				corners[0].m_color = corners[1].m_color = corners[2].m_color = corners[3].m_color = color;
				corners[2].m_position.y = corners[3].m_position.y = position.y + s_plantSways[sway].y * s_plantHeights[kind][size];
				corners[2].m_position.x = corners[1].m_position.x + topX;
				corners[2].m_position.z = corners[1].m_position.z + topZ;
				corners[3].m_position.x = corners[0].m_position.x + topX;
				corners[3].m_position.z = corners[0].m_position.z + topZ;
				int column = plant->m_bits & 3;
				int row = (plant->m_bits >> 2) & 3;
				corners[0].m_u = s_plantCorners[column + 1];
				corners[0].m_v = s_plantCorners[row + 1];
				corners[1].m_u = s_plantCorners[column];
				corners[1].m_v = s_plantCorners[row + 1];
				corners[2].m_u = s_plantCorners[column];
				corners[2].m_v = s_plantCorners[row];
				corners[3].m_u = s_plantCorners[column + 1];
				corners[3].m_v = s_plantCorners[row];
				memcpy(vertices, corners, 4 * sizeof(SpriteVertex));
				vertices += 4;
				numFree--;
			}
			plant++;
		}
#endif
	}
	if (numFree < capacity)
	{
		int count = capacity - numFree;
		s_plantCall.m_numVertices = count * 4;
		s_plantCall.m_numPrimitives = count * 2;
		s_plantCall.m_numIndices = count * 6;
		s_plantCall.m_firstVertex = vertexBuffer->m_firstVertex;
		s_plantCall.m_unk20 = 0;
		vertexBuffer->Unlock();
		device->Draw(&s_plantCall, 0);
	}
	else
		vertexBuffer->Unlock();
	device->EndMaterial();
}
