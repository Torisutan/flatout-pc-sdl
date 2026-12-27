// The surroundings of a car as a cube, for its paint and windows (reflections.h).
//
// The shaders of the original stay: they take the colour of the reflection and, from its alpha, the highlight of the sun, which only depends on the direction. So the alpha is
// written once for a track and what is drawn into the cube leaves it alone.
#include <math.h>
#include <string.h>
#include "Application.h"
#include "Camera.h"
#include "Car.h"
#include "DeviceTexture.h"
#include "DynamicObject.h"
#include "Race.h"
#include "RenderDevice.h"
#include "SceneRenderer.h"
#include "TrackObject.h"
#include "VectorTools.h"
#include "options.h"
#include "reflections.h"

namespace
{

const int MAX_VIEWS = 4, SIZE = 256;
const float DISTANCE = 128.0f;		// as the detail of the original for two players
const float HEIGHT = 0.5f;			// above the place of the car, meters
enum { NUM_SIDES = 6, SIDES_AT_ONCE = 2 };

struct Reflection
{
	Texture *m_texture;
	int m_next;				// side
	bool m_complete;
	Vector3 m_center;
};
Reflection s_reflections[MAX_VIEWS];
IDirect3DSurface9 *s_depth;
Scene *s_scene;		// that they are made for

// What lies to the right, above and ahead when one looks at a side
const float s_axes[NUM_SIDES][3][3] =
{
	{ { 0, 0, -1 }, { 0, 1, 0 }, { 1, 0, 0 } }, { { 0, 0, 1 }, { 0, 1, 0 }, { -1, 0, 0 } }, { { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } },
	{ { 1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 } }, { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, { { -1, 0, 0 }, { 0, 1, 0 }, { 0, 0, -1 } }
};

// As in Scene::Unk4bb7f0
void WriteHighlight(IDirect3DCubeTexture9 *cube, const Scene *scene)
{
	const Vector3 &sun = *(const Vector3 *)scene->m_lightMatrix.m[2];
	for (int side = 0; side < NUM_SIDES; side++)
	{
		D3DLOCKED_RECT locked;
		if (FAILED(cube->LockRect((D3DCUBEMAP_FACES)side, 0, &locked, NULL, 0)))
			continue;
		const float (*axes)[3] = s_axes[side];
		for (int y = 0; y < SIZE; y++)
		{
			unsigned char *pixel = (unsigned char *)locked.pBits + y * locked.Pitch;
			float v = 1.0f - (y + 0.5f) * 2.0f / SIZE;
			for (int x = 0; x < SIZE; x++, pixel += 4)
			{
				float u = (x + 0.5f) * 2.0f / SIZE - 1.0f;
				Vector3 direction(axes[0][0] * u + axes[1][0] * v + axes[2][0], axes[0][1] * u + axes[1][1] * v + axes[2][1], axes[0][2] * u + axes[1][2] * v + axes[2][2]);
				Normalize(direction);
				float shine = max(0.0f, -direction.Dot(sun));
				pixel[0] = pixel[1] = pixel[2] = 0;
				pixel[3] = (unsigned char)(powf(min(shine, 1.0f), 8.0f) * 255.0f + 0.5f);
			}
		}
		cube->UnlockRect((D3DCUBEMAP_FACES)side, 0);
	}
}

bool Make(Reflection &reflection)
{
	if (!s_depth && FAILED(g_direct3DDevice->CreateDepthStencilSurface(SIZE, SIZE, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &s_depth, NULL)))
		return false;
	Texture *texture = g_renderDevice->CreateCubeTexture(NULL, SIZE, 0, 0, 0, 0);
	if (FAILED(((DeviceTexture *)texture)->CreateCube(FORMAT_A8R8G8B8, SIZE, 0, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT)))
	{
		texture->Release();
		return false;
	}
	WriteHighlight((IDirect3DCubeTexture9 *)((DeviceTexture *)texture)->m_texture, g_scene);
	reflection.m_texture = texture;
	reflection.m_next = 0;
	reflection.m_complete = false;
	return true;
}

void SetTexture(Car *car, Texture *texture)
{
	for (unsigned int i = 0; i < car->m_reflecting.GetCount(); i++)
		car->m_reflecting[i]->m_unk4 = texture;
}

void DrawSide(SceneRenderer *renderer, const CameraView *view, Reflection &reflection, int side)
{
	RenderDevice *device = g_renderDevice;
	Scene *scene = g_scene;
	static CameraView eye;
	eye.m_matrix = view->m_worldMatrix;
	for (int i = 0; i < 3; i++)
	{
		for (int j = 0; j < 3; j++)
			eye.m_matrix.m[i][j] = s_axes[side][i][j];
	}
	eye.m_matrix.SetPosition(reflection.m_center);
	eye.m_worldMatrix = eye.m_matrix;
	eye.m_nearClipping = 0.3f;
	eye.m_farClipping = view->m_farClipping;
	eye.m_fov = 1.5707964f;
	eye.m_aspectRatio = 1.0f;
	eye.m_unk11C = view->m_unk11C;
	eye.m_volume.SetPerspective(eye.m_fov, 1.0f, eye.m_nearClipping, eye.m_farClipping);

	device->SetRenderTarget(reflection.m_texture, NULL, side, 1, 0);
	g_direct3DDevice->SetDepthStencilSurface(s_depth);
	g_direct3DDevice->SetRenderState(D3DRS_ZENABLE, TRUE);
	g_direct3DDevice->SetRenderState(D3DRS_COLORWRITEENABLE, 7);
	device->SetViewport(0, 0, SIZE, SIZE, -1);
	device->Clear(0, 1.0f, CLEAR_DEPTH);
	device->SetState(2, 1);
	device->SetState(3, 4);
	device->ResetWorldMatrix();
	device->SetCameraMatrix(eye.m_worldMatrix);
	scene->m_sky.Draw(&eye, g_race->GetTime(), 1.0f, 0xFFFF);
	device->SetState(2, 1);
	device->SetState(3, 4);
	device->SetProjection(eye.m_volume);

	renderer->m_visible.Clear();
	scene->m_nodes.FindAllVisible(&eye, (VisibleSector **)&renderer->m_visible.m_end, DISTANCE);
	DrawLists *lists = renderer->m_drawLists;
	lists->Clear();
	VisibleSector *visible = (VisibleSector *)renderer->m_visible.m_begin;
	for (int count = renderer->m_visible.GetCount(); count > 0; count--, visible++)
		visible->m_node->Draw(&eye, visible->m_planes, lists->m_lists);
	const TrackObjects *objects = scene->m_objects;
	lists->DrawLayer(3);
	lists->DrawLayer(0);
	if (objects)
		lists->DrawWithMaterial(10, objects->m_trunkMaterials[0]);
	lists->DrawLayer(2);
	lists->DrawLayer(1);
	device->ResetWorldMatrix();
	lists->DrawTransparent(19);
	if (objects)
	{
		lists->DrawFarTrees(16, objects->m_farTreeMaterials[1]);
		lists->DrawFarTrees(15, objects->m_farTreeMaterials[0]);
		lists->DrawTransparentWithMaterial(objects->m_branchMaterials[1], 12);
		lists->DrawTransparentWithMaterial(objects->m_branchMaterials[0], 11);
		lists->DrawLeaves(14, objects->m_leafMaterials[1]);
		lists->DrawLeaves(13, objects->m_leafMaterials[0]);
	}
	lists->DrawLayer2(6);
	lists->DrawFarToNear(7);
	lists->Clear();
	device->ResetWorldMatrix();
	g_direct3DDevice->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
}

}

void PortDrawReflections(SceneRenderer *renderer, CameraView **views, Car **cars, int numViews)
{
#ifdef __PSP__
	return;		// nothing draws them there
#endif
	if (GetPortOption(OPTION_REFLECTIONS) <= 0.0f || !((GameApplication *)g_application)->m_unk38 || !g_race || numViews > MAX_VIEWS)
		return;
	if (s_scene != g_scene)
		PortFreeReflections(s_scene);
	s_scene = g_scene;
	int i, player;
	// The cube that is drawn cannot be read at the same time, so in reflections the cars have the picture of the track
	for (player = 0; player < g_race->GetNumPlayers(); player++)
	{
		if (g_race->GetPlayer(player)->m_car)
			SetTexture(g_race->GetPlayer(player)->m_car, g_scene->m_unk0);
	}
	Texture *first = NULL;
	for (i = 0; i < numViews; i++)
	{
		Reflection &reflection = s_reflections[i];
		if (!cars[i] || (!reflection.m_texture && !Make(reflection)))
			continue;
		if (!first)
			first = reflection.m_texture;
		Vector3 center = *(const Vector3 *)cars[i]->m_rootNode->m_worldMatrix.m[3];
		center.y += HEIGHT;
		if ((center - reflection.m_center).LengthSquared() > 100.0f)	// a new race, or put back on the track
			reflection.m_complete = false;
		reflection.m_center = center;
		for (player = 0; player < g_race->GetNumPlayers(); player++)
		{
			Car *car = g_race->GetPlayer(player)->m_car;
			if (car)
				car->SetViewMode(car == cars[i] ? 2 : 1);
		}
		for (int count = reflection.m_complete ? SIDES_AT_ONCE : NUM_SIDES; count > 0; count--)
		{
			DrawSide(renderer, views[i], reflection, reflection.m_next);
			reflection.m_next = (reflection.m_next + 1) % NUM_SIDES;
		}
		reflection.m_complete = true;
		g_direct3DDevice->MakeSmallerLevels(((DeviceTexture *)reflection.m_texture)->m_texture);
	}
	if (first)
	{
		for (player = 0; player < g_race->GetNumPlayers(); player++)
		{
			Car *car = g_race->GetPlayer(player)->m_car;
			if (!car)
				continue;
			Texture *texture = first;
			for (i = 0; i < numViews; i++)
			{
				if (car == cars[i] && s_reflections[i].m_texture)
					texture = s_reflections[i].m_texture;
			}
			SetTexture(car, texture);
		}
	}
	g_renderDevice->SetState(2, 0);
	g_renderDevice->SetState(3, 8);
}

IDirect3DBaseTexture9 *PortGetSurroundings(int view)
{
	const Texture *texture = view < MAX_VIEWS && s_reflections[view].m_complete ? s_reflections[view].m_texture : NULL;
	return texture && s_scene == g_scene && GetPortOption(OPTION_REFLECTIONS) > 0.0f ? ((const DeviceTexture *)texture)->m_texture : NULL;
}

void PortFreeReflections(Scene *scene)
{
	if (scene != s_scene)
		return;
	for (int i = 0; i < MAX_VIEWS; i++)
	{
		if (s_reflections[i].m_texture)
			s_reflections[i].m_texture->Release();
		s_reflections[i].m_texture = NULL;
	}
	if (s_depth)
		s_depth->Release();
	s_depth = NULL;
	s_scene = NULL;
}
