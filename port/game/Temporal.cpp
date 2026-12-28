// The movement of everything since the last picture, to mix pictures over time (temporal.h)
#include <string.h>
#include <map>
#include "Camera.h"
#include "Light.h"
#include "Race.h"
#include "RenderDevice.h"
#include "SceneRenderer.h"
#include "TrackObject.h"
#include "occlusion.h"
#include "options.h"
#include "temporal.h"
#include "weather.h"

namespace
{

const float SHIFT = 0.6f;				// of a pixel. The samples of antialiasing are spread over the whole pixel already
const float FARTHEST = 5.0f;			// meters, a longer way is a jump
const float CAMERA_FARTHEST = 12.0f;	// the same for the camera
const int NUM_SHIFTS = 8 /* more when it is made larger */, MAX_VIEWS = 4;

struct Square { double m[4][4]; };
struct View
{
	ViewVolume m_volume;		// before it was moved by a part of a pixel
	Matrix m_place;
	Square m_toScreen;
	bool m_isKnown;
	float m_shift[2];
	float m_snow[4];
};
View s_views[MAX_VIEWS], s_viewsBefore[MAX_VIEWS];
int s_numViewsBefore;
unsigned int s_picture;
bool s_isDrawn;
bool s_works;		// the picture is only moved when the last one could be mixed
typedef std::map<const void *, Matrix> Places;		// by the address of the matrix, only of the last picture, as things end
Places &s_places = *new Places, &s_placesBefore = *new Places;
DrawLists *s_lists;

bool IsWanted() { return GetPortOption(OPTION_CALM) > 0.0f || PortGetSceneSize() < 1.0f; }

Square Multiply(const Square &a, const Square &b)
{
	Square result;
	for (int i = 0; i < 4; i++)
	{
		for (int j = 0; j < 4; j++)
			result.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
	}
	return result;
}
Square Widen(const Matrix &matrix)
{
	Square result;
	for (int i = 0; i < 4; i++)
	{
		for (int j = 0; j < 4; j++)
			result.m[i][j] = matrix.m[i][j];
		result.m[i][3] = i == 3;		// not used by the game everywhere
	}
	return result;
}
bool Invert(Square a, Square &result)
{
	memset(&result, 0, sizeof(result));
	int i, j, k;
	for (i = 0; i < 4; i++)
		result.m[i][i] = 1.0;
	for (i = 0; i < 4; i++)
	{
		int best = i;
		for (j = i + 1; j < 4; j++)
		{
			if (fabs(a.m[j][i]) > fabs(a.m[best][i]))
				best = j;
		}
		if (fabs(a.m[best][i]) < 1e-12)
			return false;
		for (k = 0; k < 4; k++)
		{
			std::swap(a.m[i][k], a.m[best][k]);
			std::swap(result.m[i][k], result.m[best][k]);
		}
		double scale = 1.0 / a.m[i][i];
		for (k = 0; k < 4; k++)
		{
			a.m[i][k] *= scale;
			result.m[i][k] *= scale;
		}
		for (j = 0; j < 4; j++)
		{
			double part = j == i ? 0.0 : a.m[j][i];
			for (k = 0; k < 4; k++)
			{
				a.m[j][k] -= a.m[i][k] * part;
				result.m[j][k] -= result.m[i][k] * part;
			}
		}
	}
	return true;
}
// From the world to the screen
Square GetToScreen(const Matrix &camera, const ViewVolume &volume)
{
	Matrix projection;
	volume.GetProjection(projection);
	Square toView, last;
	Invert(Widen(camera), toView);
	for (int i = 0; i < 4; i++)
	{
		for (int j = 0; j < 4; j++)
			last.m[i][j] = projection.m[i][j];
	}
	return Multiply(toView, last);
}
bool IsClose(const Matrix &a, const Matrix &b, float farthest)
{
	float x = a.m[3][0] - b.m[3][0], y = a.m[3][1] - b.m[3][1], z = a.m[3][2] - b.m[3][2];
	return x * x + y * y + z * z < farthest * farthest;
}
// 0 to 1, evenly spread (Halton)
float GetPart(unsigned int number, unsigned int base)
{
	float result = 0.0f, part = 1.0f;
	for (; number; number /= base)
	{
		part /= base;
		result += part * (number % base);
	}
	return result;
}

// Drawing empties a list and may sort it, so with another one
void CopyList(const DrawLists &from, int layer)
{
	DrawList &list = s_lists->m_lists[layer];
	list.Clear();
	for (const DrawEntry *entry = from.m_lists[layer].m_begin; entry != from.m_lists[layer].m_end; entry++)
		list.Add(*entry);
}

void DrawMoving(DrawList &from, int layer, const TemporalValues &camera, const Square &fromScreen, const Square &toScreenBefore)
{
	typedef std::multimap<const void *, const DrawEntry *> Moving;
	Moving moving;
	for (const DrawEntry *entry = from.m_begin; entry != from.m_end; entry++)
	{
		const Matrix *place = (const Matrix *)entry->m_place;
		if (layer == SKIN_LAYER)
			place = entry->m_place ? ((const BoneMatrices *)entry->m_place)->m_matrices : NULL;		// the first bone stands for all
		if (!place)
			continue;
		s_places[entry->m_place] = *place;
		Places::const_iterator before = s_placesBefore.find(entry->m_place);
		if (before != s_placesBefore.end() && memcmp(&before->second, place, sizeof(Matrix)) && IsClose(before->second, *place, FARTHEST))
			moving.insert(std::make_pair(entry->m_place, entry));
	}
	for (Moving::const_iterator next = moving.begin(); next != moving.end();)
	{
		const void *place = next->first;
		DrawList &list = s_lists->m_lists[layer];
		for (; next != moving.end() && next->first == place; ++next)
			list.Add(*next->second);
		Square toThing;
		if (!Invert(Widen(s_places[place]), toThing))
		{
			list.Clear();
			continue;
		}
		Square all = Multiply(Multiply(fromScreen, Multiply(toThing, Widen(s_placesBefore[place]))), toScreenBefore);
		TemporalValues values = camera;
		for (int i = 0; i < 16; i++)
			values.m_before[i] = (float)all.m[i / 4][i % 4];
		g_direct3DDevice->SetMotion(values, false);
		if (layer == SKIN_LAYER)
			s_lists->DrawSkins(layer);
		else
			s_lists->DrawLayer(layer);
	}
}

}

float PortGetSceneSize() { return min(max(GetPortOption(OPTION_SCALE), 0.25f), 1.0f); }

void PortBeginScene()
{
	if (s_works && PortGetSceneSize() < 1.0f)
		g_direct3DDevice->SetSceneSize(PortGetSceneSize());
}

void PortShiftPicture(CameraView **views, int numViews)
{
	s_isDrawn = false;
	const float shift = s_works ? SHIFT : 0.0f;
	if (!IsWanted())
	{
		s_numViewsBefore = 0;
		return;
	}
	s_picture++;
	const float wider = (float)g_presentParameters.BackBufferWidth / g_renderDevice->m_width;		// the game counts in 4 to 3
	for (int i = 0; i < numViews && i < MAX_VIEWS; i++)
	{
		View &view = s_views[i];
		ViewVolume &volume = views[i]->m_volume;
		view.m_volume = volume;
		view.m_place = views[i]->m_worldMatrix;
		view.m_toScreen = GetToScreen(view.m_place, volume);
		PortGetWeather(view.m_snow);
		const float scale = GetPortOption(OPTION_SCALE) > 1.0f ? 2.0f : PortGetSceneSize();
		const unsigned int number = s_picture % (unsigned int)(NUM_SHIFTS / min(scale * scale, 1.0f)) + 1;
		const RaceViewport &place = g_race->m_viewports[i];
		view.m_shift[0] = (GetPart(number, 2) - 0.5f) * shift / (place.m_width * wider * scale);
		view.m_shift[1] = (GetPart(number, 3) - 0.5f) * shift / (place.m_height * scale);
		float right = (volume.m_right - volume.m_left) * view.m_shift[0], down = (volume.m_top - volume.m_bottom) * view.m_shift[1];
		volume.m_left += right;
		volume.m_right += right;
		volume.m_top -= down;
		volume.m_bottom -= down;
	}
}

void PortTakeShiftBack(CameraView *view, int number)
{
	if (s_isDrawn && number < MAX_VIEWS)
		view->m_volume = s_views[number].m_volume;
}

void PortDrawMotion(SceneRenderer *renderer, CameraView **views, int numViews)
{
	s_works = IsWanted() && g_direct3DDevice->BeginMotion();
	if (!s_works)
	{
		s_numViewsBefore = 0;
		return;
	}
	if (!s_lists)
		s_lists = new DrawLists;
	s_isDrawn = true;
	s_places.swap(s_placesBefore);
	s_places.clear();
	static const int layers[] = { 3, 0, 2, 1, SKIN_LAYER };
	for (int i = 0; i < numViews && i < MAX_VIEWS; i++)
	{
		View &view = s_views[i];
		const View &before = s_viewsBefore[i];
		view.m_isKnown = i < s_numViewsBefore && IsClose(before.m_place, view.m_place, CAMERA_FARTHEST)
			&& before.m_place.m[2][0] * view.m_place.m[2][0] + before.m_place.m[2][1] * view.m_place.m[2][1] + before.m_place.m[2][2] * view.m_place.m[2][2] > 0.7f;
		const View &last = view.m_isKnown ? before : view;
		const ViewVolume &volume = views[i]->m_volume;
		Square fromScreen;
		renderer->SetViewport(i, views[i]);
		if (!Invert(GetToScreen(view.m_place, volume), fromScreen))
			continue;
		TemporalValues values;
		memset(&values, 0, sizeof(values));
		Square all = Multiply(fromScreen, last.m_toScreen);
		for (int j = 0; j < 16; j++)
			values.m_before[j] = (float)all.m[j / 4][j % 4];
		values.m_shift[0] = view.m_shift[0];
		values.m_shift[1] = view.m_shift[1];
		values.m_shift[2] = volume.m_far / (volume.m_far - volume.m_near);
		values.m_shift[3] = volume.m_far * volume.m_near / (volume.m_near - volume.m_far);
		g_direct3DDevice->DrawCameraMotion(values);
		for (int j = 0; j < 5; j++)
			DrawMoving(renderer->m_drawLists[i].m_lists[layers[j]], layers[j], values, fromScreen, last.m_toScreen);
		if (!PortIsWeatherLate() && view.m_snow[3] == WEATHER_SNOW && last.m_snow[3] == WEATHER_SNOW)
		{
			float way[3];
			PortGetSnowWay(last.m_snow, view.m_snow, way);
			Matrix back;
			back.SetIdentity();
			for (int j = 0; j < 3; j++)
				back.m[3][j] = -way[j];
			TemporalValues snow = values;
			all = Multiply(Multiply(fromScreen, Widen(back)), last.m_toScreen);
			for (int j = 0; j < 16; j++)
				snow.m_before[j] = (float)all.m[j / 4][j % 4];
			snow.m_look[0] = 1.0f;
			g_direct3DDevice->SetMotion(snow, true);
			PortDrawWeather(views[i], i, true);
		}
		g_direct3DDevice->SetMotion(values, true);
		static const int holes[] = { 4, 5, 19, 6 };
		for (int j = 0; j < 4; j++)
		{
			CopyList(renderer->m_drawLists[i], holes[j]);
			s_lists->DrawLayer(holes[j]);
		}
		TrackObjects *objects = g_scene->m_objects;
		if (!objects)
			continue;
		for (int j = 11; j <= 16; j++)
			CopyList(renderer->m_drawLists[i], j);
		s_lists->DrawFarTrees(16, objects->m_farTreeMaterials[1]);
		s_lists->DrawFarTrees(15, objects->m_farTreeMaterials[0]);
		s_lists->DrawWithMaterial(12, objects->m_branchMaterials[1]);
		s_lists->DrawWithMaterial(11, objects->m_branchMaterials[0]);
		s_lists->DrawLeaves(14, objects->m_leafMaterials[1]);
		s_lists->DrawLeaves(13, objects->m_leafMaterials[0]);
	}
	g_direct3DDevice->EndMotion();
}

bool PortHasMotion() { return s_isDrawn; }
unsigned int PortGetPictureNumber() { return s_picture % 64; }		// stays the same when nothing mixes the pictures

bool PortGetLastPicture(int view, float *values)
{
	values[0] = values[1] = values[2] = values[3] = 0.0f;
	if (!s_isDrawn || view >= MAX_VIEWS || !s_views[view].m_isKnown || GetPortOption(OPTION_REFLECTIONS) < 2.0f)
		return false;
	values[0] = 1.0f;
	values[1] = (float)(s_picture % 64);
	values[2] = s_views[view].m_volume.m_far * 0.98f;
	return true;
}

void PortMixPictures(SceneRenderer *renderer, CameraView **views, int numViews)
{
	if (!s_isDrawn)
		return;
	for (int i = 0; i < numViews && i < MAX_VIEWS; i++)
	{
		TemporalValues values;
		memset(&values, 0, sizeof(values));
		values.m_look[0] = s_views[i].m_isKnown ? 0.0f : 1.0f;
		values.m_shift[0] = s_views[i].m_shift[0];
		values.m_shift[1] = s_views[i].m_shift[1];
		renderer->SetViewport(i, views[i]);
		g_direct3DDevice->MixPictures(values, i == 0);
		s_viewsBefore[i] = s_views[i];
	}
	s_numViewsBefore = numViews;
	if (PortGetSceneSize() >= 1.0f)
		return;
	g_direct3DDevice->SetSceneSize(1.0f);
	renderer->m_viewport = -1;
	// The depth belongs to the small picture
	for (int i = 0; i < numViews && i < MAX_VIEWS; i++)
	{
		renderer->SetViewport(i, views[i]);
		g_direct3DDevice->Clear(0, NULL, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
	}
}
