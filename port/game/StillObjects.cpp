// Only for the PSP: fences are single planks, and there are heaps of tires, signs and barrels. Each was a draw, 60 to 80 in a picture, with a few triangles. Here all that
// stand in the same square of the track are one strip for each material, already in their places and lit. Before a square is drawn, all in it are looked at: when
// one has moved, they are drawn one by one for a few pictures, and then joined again without it until it has come to rest.
#ifdef __PSP__
#include <map>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "Camera.h"
#include "DeviceBuffers.h"
#include "DynamicObject.h"
#include "Light.h"
#include "Material.h"
#include "Model.h"
#include "Race.h"
#include "RenderDevice.h"
#include "Setup.h"
#include "Shader.h"
#include "TrackNodes.h"
#include "TrackObject.h"
#include "pspvertices.h"
#include "stillobjects.h"

namespace
{
enum { MOST_PARTS = 256, QUIET = 15, SOON = 6, LATER = 20, FAR_LATER = 90 };		// pictures: that one has to stand still to be taken in, from a movement to the next strips, from strips to better ones, to those for another distance
const float SQUARE = 32.0f, REACH = 48.0f;		// meters

struct Member
{
	TrackModel *m_node;
	Model *m_model;			// that is joined, NULL: it is drawn on its own
	Matrix m_matrix;
	unsigned int m_light;
	unsigned int m_stillSince;	// picture
};
struct Group
{
	Material m_material;	// the one of the parts with the shader for colors in the vertices
	VertexBuffer *m_buffer;
	DrawCall m_call;
};
struct Square
{
	Vector3 m_middle;
	std::vector<Member> m_members;
	std::vector<Group *> m_groups;
	bool m_isJoined;
	unsigned int m_checked, m_next;		// pictures. The second: not joined before
	bool m_wants;			// one stands still again
	bool m_isFar;			// one is at another distance now
};
struct Taken { Member *m_member; DrawCall *m_call; };
std::vector<Square *> s_squares;
unsigned int s_picture, s_lastMade;

// What has come to rest may still tremble a little
bool IsNear(const Matrix &a, const Matrix &b)
{
	for (int i = 0; i < 4; i++)
		for (int k = 0; k < 3; k++)
			if (fabsf(a.m[i][k] - b.m[i][k]) > 0.004f)
				return false;
	return true;
}

bool CanBeJoined(const Model *model)
{
	if (!model || model->m_updater || model->m_parts.m_begin == model->m_parts.m_end)
		return false;
	for (DrawCall **part = model->m_parts.m_begin; part != model->m_parts.m_end; part++)
	{
		const DrawCall &call = **part;
		if (!call.m_vertexBuffer || !call.m_indexBuffer || call.m_numIndices < 3 || call.m_layer != 1 || call.m_material->m_shader != g_renderDevice->GetShader(32)
			|| (call.m_primitiveType != D3DPT_TRIANGLELIST && call.m_primitiveType != D3DPT_TRIANGLESTRIP) || !CanJoinStill(call.m_vertexBuffer->m_buffer, call.m_format))
			return false;
	}
	return true;
}

Model *Choose(const TrackModel &node, const CameraView *view)
{
	const Vector3 way = *(const Vector3 *)node.m_matrix->m[3] - *(const Vector3 *)view->m_worldMatrix.m[3];
	return node.m_lods.Select(way.LengthSquared() / (g_drawDistance * g_drawDistance));
}

void FreeGroups(Square &square)
{
	for (size_t i = 0; i < square.m_groups.size(); i++)
	{
		square.m_groups[i]->m_buffer->Release();
		delete square.m_groups[i];
	}
	square.m_groups.clear();
	square.m_isJoined = false;
}

// See Shader::SetLight and UseColor in port/psp/Renderer.cpp
void FindLight(unsigned int color, StillLight &light)
{
	const float mix = (color >> 16 & 0xFF) * (1.0f / 255.0f), brightness = (color >> 24) * (0.8f / 255.0f) + 0.2f;
	const float *first = &g_light[0].x, *second = &g_light[1].x, *sun = &g_unk6C49A0.x;
	for (int i = 0; i < 3; i++)
	{
		const float half = (first[i] - second[i]) * mix * 0.5f;
		light.m_colors[0][i] = max(0.0f, min(1.0f, half + second[i]));
		light.m_colors[1][i] = max(0.0f, min(1.0f, half));
		light.m_colors[2][i] = max(0.0f, min(1.0f, sun[i] * brightness));
	}
}

void Join(Square &square, const CameraView *view)
{
	std::vector<Taken> taken;
	FreeGroups(square);
	square.m_wants = square.m_isFar = false;
	square.m_next = s_picture + LATER;
	for (size_t i = 0; i < square.m_members.size(); i++)
	{
		Member &member = square.m_members[i];
		member.m_model = NULL;
		const Matrix &matrix = *member.m_node->m_matrix;
		const Vector3 way = *(const Vector3 *)matrix.m[3] - square.m_middle;
		if (!member.m_node->m_place || max(fabsf(way.x), max(fabsf(way.y), fabsf(way.z))) > REACH - 10.0f)
			continue;
		if (s_picture - member.m_stillSince < QUIET)
		{
			square.m_wants = true;
			continue;
		}
		Model *model = Choose(*member.m_node, view);
		if (!CanBeJoined(model))
			continue;
		// SceneRenderer::DrawRace only does this for those that are seen
		ObjectState *state = member.m_node->m_state;
		if (state)
		{
			if (state->m_unk0 && g_scene->m_shadowMap)
				state->FindShadow(g_scene->m_collision, g_scene->m_shadowMap);
			member.m_node->m_unkC = (state->m_unk2 << 8 | state->m_unk1) << 16 | 1;
		}
		member.m_light = member.m_node->m_unkC;
		member.m_model = model;
		member.m_matrix = matrix;
		for (DrawCall **part = model->m_parts.m_begin; part != model->m_parts.m_end; part++)
		{
			const Taken one = { &member, *part };
			taken.push_back(one);
		}
	}
	const float sun[3] = { -g_lightDirection.x, -g_lightDirection.y, -g_lightDirection.z };
	for (size_t i = 0; i < taken.size(); i++)
	{
		if (!taken[i].m_call)
			continue;
		const DrawCall &first = *taken[i].m_call;
		static JoinedPart parts[MOST_PARTS];
		static StillLight lights[MOST_PARTS];
		int numParts = 0;
		for (size_t k = i; k < taken.size() && numParts < MOST_PARTS; k++)
		{
			const DrawCall *call = taken[k].m_call;
			if (!call || call->m_material != first.m_material || call->m_vertexBuffer != first.m_vertexBuffer)
				continue;
			FindLight(taken[k].m_member->m_light, lights[numParts]);
			JoinedPart &part = parts[numParts++];
			part.m_vertices = call->m_vertexBuffer->m_buffer;
			part.m_indices = call->m_indexBuffer->m_buffer;
			part.m_type = call->m_primitiveType;
			part.m_firstVertex = call->m_firstVertex;
			part.m_firstIndex = call->m_firstIndex;
			part.m_numIndices = call->m_numIndices;
			part.m_matrix = &taken[k].m_member->m_matrix.m[0][0];
			taken[k].m_call = NULL;
		}
		Group *group = new Group;
		group->m_buffer = g_renderDevice->CreateVertexBuffer(STILL_FORMAT, 24, 4, D3DUSAGE_WRITEONLY, D3DPOOL_MANAGED);
		square.m_groups.push_back(group);
		const unsigned int count = JoinStill(group->m_buffer->m_buffer, parts, lights, numParts, &square.m_middle.x, REACH, sun);
		if (count < 3)
		{
			// Something was not to be had: later once more
			FreeGroups(square);
			for (size_t k = 0; k < square.m_members.size(); k++)
				square.m_members[k].m_model = NULL;
			return;
		}
		group->m_material = *first.m_material;
		group->m_material.m_sortKey = 0;
		group->m_material.m_shader = g_renderDevice->GetShader(15);
		group->m_call.Copy(first);
		group->m_call.m_material = &group->m_material;
		group->m_call.m_format = STILL_FORMAT;
		group->m_call.m_vertexSize = 24;
		group->m_call.m_vertexBuffer = group->m_buffer;
		group->m_call.m_indexBuffer = NULL;
		group->m_call.m_memory = NULL;
		group->m_call.m_indices = NULL;
		group->m_call.m_unk8 &= ~0x4000;
		group->m_call.m_primitiveType = D3DPT_TRIANGLESTRIP;
		group->m_call.m_numVertices = (unsigned short)count;
		group->m_call.m_numPrimitives = (unsigned short)(count - 2);
		group->m_call.m_numIndices = 0;
		group->m_call.m_firstVertex = group->m_call.m_firstIndex = group->m_call.m_unk20 = 0;
	}
	square.m_isJoined = !square.m_groups.empty();
}

// Once in a picture, when the first one of a square is seen
void Check(Square &square, const CameraView *view, DrawList *lists)
{
	bool hasMoved = false;
	for (size_t i = 0; i < square.m_members.size(); i++)
	{
		Member &member = square.m_members[i];
		const Matrix &matrix = *member.m_node->m_matrix;
		if (!IsNear(member.m_matrix, matrix))
		{
			hasMoved |= member.m_model != NULL;
			member.m_matrix = matrix;
			member.m_stillSince = s_picture;
			square.m_wants = true;
		}
		else if (member.m_model && (!member.m_node->m_place || (unsigned int)member.m_node->m_unkC != member.m_light))
			hasMoved = square.m_wants = true;
		else if (member.m_model && member.m_node->m_lods.m_numLods > 1 && Choose(*member.m_node, view) != member.m_model)
			square.m_isFar = true;
	}
	if (hasMoved)
	{
		FreeGroups(square);
		for (size_t i = 0; i < square.m_members.size(); i++)
			square.m_members[i].m_model = NULL;
		square.m_next = s_picture + SOON;
	}
	if (((square.m_wants && s_picture >= square.m_next) || (square.m_isFar && s_picture >= square.m_next + FAR_LATER)) && s_lastMade != s_picture)
	{
		s_lastMade = s_picture;
		Join(square, view);
	}
	const Vector3 way = square.m_middle - *(const Vector3 *)view->m_worldMatrix.m[3];
	DrawEntry entry;
	entry.m_place = NULL;
	entry.m_distance = way.Dot(*(const Vector3 *)view->m_worldMatrix.m[2]);
	entry.m_unkC = 0;
	for (size_t i = 0; i < square.m_groups.size(); i++)
	{
		entry.m_call = &square.m_groups[i]->m_call;
		lists[1].Add(entry);
	}
}
}

void BeginStillObjects(const CameraView *view, DrawList *lists) { s_picture++; }

bool DrawStillObject(TrackModel *node, const CameraView *view, DrawList *lists)
{
	if (node->m_square < 0)
		return false;
	Square &square = *s_squares[node->m_square];
	if (square.m_checked != s_picture)
	{
		square.m_checked = s_picture;
		Check(square, view, lists);
	}
	return square.m_isJoined && square.m_members[node->m_member].m_model;
}

void ListStillObjects(TrackObjects *objects)
{
	ForgetStillObjects();
	// Off: on the real PSP it saves 26 of 261 draws on track 1 and no time, as whole squares are more triangles. FLATOUT_STILL=1 turns it on
	if (!getenv("FLATOUT_STILL"))
		return;
	std::map<std::pair<int, int>, int> numbers;
	for (TrackObject **p = objects->m_objects.Begin(); p != objects->m_objects.End(); p++)
	{
		TrackModel *node = (*p)->m_node;
		if (!node || !CanBeJoined(node->m_lods.m_lods[0].m_model))
			continue;
		const Vector3 &place = *(const Vector3 *)node->m_matrix->m[3];
		const std::pair<int, int> key((int)floorf(place.x / SQUARE), (int)floorf(place.z / SQUARE));
		const std::pair<std::map<std::pair<int, int>, int>::iterator, bool> found = numbers.insert(std::make_pair(key, (int)s_squares.size()));
		if (found.second)
		{
			Square *square = new Square;
			square->m_middle = Vector3((key.first + 0.5f) * SQUARE, place.y, (key.second + 0.5f) * SQUARE);
			square->m_isJoined = false;
			square->m_wants = true;
			square->m_isFar = false;
			square->m_checked = 0;
			square->m_next = s_picture;
			s_squares.push_back(square);
		}
		Square &square = *s_squares[found.first->second];
		node->m_square = (short)found.first->second;
		node->m_member = (short)square.m_members.size();
		Member member;
		member.m_node = node;
		member.m_model = NULL;
		member.m_matrix = *node->m_matrix;
		member.m_light = 0;
		member.m_stillSince = s_picture - QUIET;
		square.m_members.push_back(member);
	}
}

void ForgetStillObjects()
{
	for (size_t i = 0; i < s_squares.size(); i++)
	{
		for (size_t k = 0; k < s_squares[i]->m_members.size(); k++)
			s_squares[i]->m_members[k].m_node->m_square = -1;
		FreeGroups(*s_squares[i]);
		delete s_squares[i];
	}
	s_squares.clear();
}
#endif
