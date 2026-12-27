// Pictures between two steps of the simulation. The simulation knows nothing of them: what moved is put to a place between the last two steps for the picture and
// back to the very same bits after it.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <vector>
#include "Camera.h"
#include "Car.h"
#include "CarShadow.h"
#include "DynamicObject.h"
#include "Smooth.h"
#include "TrackNodes.h"
#include "../src/Port.h"

bool g_smoothing;
bool g_isBetweenSteps;

namespace
{

struct Movement
{
	Movement() : m_step(0), m_seen(0), m_hasBefore(false), m_exactPlace(NULL), m_exactBones(NULL) {}

	unsigned int m_step;		// in which it moved
	unsigned int m_seen;		// for which its places were taken
	bool m_hasBefore;
	Matrix m_before;
	Matrix m_now;
	std::vector<Matrix> m_bonesBefore;
	std::vector<Matrix> m_bonesNow;
	// while a picture is drawn
	const Matrix *m_exactPlace;
	Matrix *m_exactBones;
	Matrix m_drawn;
	std::vector<Matrix> m_drawnBones;
};

struct ViewMovement
{
	CameraView *m_view;
	bool m_isCut;
	Matrix m_before;
	Matrix m_now;
	Matrix m_exactMatrix;
	Matrix m_exactWorldMatrix;
};

// never freed: nodes of the game may end after them
std::map<SceneNode *, Movement> &s_nodes = *new std::map<SceneNode *, Movement>;
std::vector<SceneNode *> &s_moved = *new std::vector<SceneNode *>;	// in the last step
ViewMovement s_views[4];
int s_numViews;
unsigned int s_step;
unsigned int s_duration;
unsigned int s_raceTime;
float s_back;		// 0: the last step, 1: the one before
float s_rest;		// milliseconds since the last step
bool s_isMoved;

const int TRACK_MODEL = 6;

const Matrix &GetPlace(const SceneNode *node)
{
	return node->m_unk4 == TRACK_MODEL ? *((const TrackModel *)node)->m_matrix : ((const Dummy *)node)->m_worldMatrix;
}

BoneMatrices *GetBones(SceneNode *node)
{
	if (node->m_unk4 != 1)
		return NULL;
	BoneMatrices &bones = ((ObjectNode *)node)->m_bones;
	return bones.m_matrices && bones.m_count > 0 ? &bones : NULL;
}

float Dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// Turns the axes around a fixed line, places on a straight one
void Interpolate(Matrix &result, const Matrix &before, const Matrix &now, float back)
{
	for (int i = 0; i < 4; i++)
	{
		for (int j = 0; j < 4; j++)
			result.m[i][j] = now.m[i][j] + (before.m[i][j] - now.m[i][j]) * back;
	}
	float turn[3][3];		// from before to now
	for (int i = 0; i < 3; i++)
	{
		if (fabsf(Dot(before.m[i], before.m[i]) - 1.0f) > 0.01f || fabsf(Dot(now.m[i], now.m[i]) - 1.0f) > 0.01f)
			return;
		for (int j = 0; j < 3; j++)
			turn[i][j] = before.m[0][i] * now.m[0][j] + before.m[1][i] * now.m[1][j] + before.m[2][i] * now.m[2][j];
	}
	float cosine = (turn[0][0] + turn[1][1] + turn[2][2] - 1.0f) * 0.5f;
	if (cosine > 0.9998f)	// one degree, there a straight line is as good
		return;
	if (cosine < -1.0f)
		cosine = -1.0f;
	float axis[3] = { turn[1][2] - turn[2][1], turn[2][0] - turn[0][2], turn[0][1] - turn[1][0] };
	if (cosine < -0.9f)
	{
		// Close to half a turn, as wheels do it between two pictures, these differences vanish. The sums still hold the axis, the differences only its sign
		int k = turn[0][0] > turn[1][1] ? 0 : 1;
		if (turn[2][2] > turn[k][k])
			k = 2;
		float sums[3];
		for (int j = 0; j < 3; j++)
			sums[j] = (turn[k][j] + turn[j][k]) * 0.5f - (j == k ? cosine : 0.0f);
		float sign = Dot(sums, axis) < 0.0f ? -1.0f : 1.0f;
		for (int j = 0; j < 3; j++)
			axis[j] = sums[j] * sign;
	}
	float length = sqrtf(Dot(axis, axis));
	if (length < 1e-6f)
		return;
	float angle = acosf(cosine) * (1.0f - back);
	float s = sinf(angle), c = cosf(angle);
	for (int j = 0; j < 3; j++)
		axis[j] /= length;
	for (int i = 0; i < 3; i++)
	{
		const float *v = before.m[i];
		float along = Dot(axis, v) * (1.0f - c);
		result.m[i][0] = v[0] * c + (axis[1] * v[2] - axis[2] * v[1]) * s + axis[0] * along;
		result.m[i][1] = v[1] * c + (axis[2] * v[0] - axis[0] * v[2]) * s + axis[1] * along;
		result.m[i][2] = v[2] * c + (axis[0] * v[1] - axis[1] * v[0]) * s + axis[2] * along;
	}
}

// No: it was put somewhere else, or the camera is another one
bool IsMovement(const Matrix &before, const Matrix &now)
{
	float way[3] = { now.m[3][0] - before.m[3][0], now.m[3][1] - before.m[3][1], now.m[3][2] - before.m[3][2] };
	float limit = 3.0f * (s_raceTime > 10 ? s_raceTime * 0.1f : 1.0f);
	return Dot(way, way) < limit * limit;
}

}

void StartSmoothing()
{
	g_smoothing = GetPortOption(OPTION_SMOOTH) != 0.0f;
	s_nodes.clear();
	s_moved.clear();
	s_numViews = 0;
	s_step = 1;
	s_duration = 0;
	s_back = 0.0f;
}

void StopSmoothing()
{
	g_smoothing = false;
	s_nodes.clear();
	s_moved.clear();
	s_numViews = 0;
}

void SmoothNodeMoved(SceneNode *node)
{
	Movement &movement = s_nodes[node];
	if (movement.m_step != s_step)
	{
		movement.m_step = s_step;
		s_moved.push_back(node);
	}
}

void SmoothNodeGone(SceneNode *node)
{
	if (s_nodes.erase(node))
	{
		size_t count = 0;
		for (size_t i = 0; i < s_moved.size(); i++)
		{
			if (s_moved[i] != node)
				s_moved[count++] = s_moved[i];
		}
		s_moved.resize(count);
	}
}

void SmoothNodeJumps(SceneNode *node)
{
	std::map<SceneNode *, Movement>::iterator found = s_nodes.find(node);
	if (found == s_nodes.end())
		return;
	found->second.m_hasBefore = false;
	found->second.m_bonesNow.clear();
}

void SmoothViewJumps(const CameraView *view)
{
	for (int i = 0; i < s_numViews; i++)
	{
		if (s_views[i].m_view == view)
			s_views[i].m_isCut = true;
	}
}

// s_moved still holds the nodes of the step before until this is called: Race::Update adds the new ones behind them
void SmoothStep(CameraView **views, int numViews, unsigned int duration, unsigned int raceTime)
{
	if (!g_smoothing)
		return;
	s_duration = duration;
	s_raceTime = raceTime;
	// the cameras are nodes too, but have a place of their own below
	for (int i = 0; i < numViews; i++)
		SmoothNodeGone(views[i]);
	size_t count = 0;
	for (size_t i = 0; i < s_moved.size(); i++)
	{
		SceneNode *node = s_moved[i];
		Movement &movement = s_nodes[node];
		if (movement.m_step != s_step || movement.m_seen == s_step)
			continue;		// moved in the step before only, or is there twice because of it
		movement.m_seen = s_step;
		const Matrix &place = GetPlace(node);
		movement.m_before = movement.m_now;
		movement.m_now = place;
		bool isKnown = movement.m_hasBefore;
		movement.m_hasBefore = true;
		if (!isKnown || !IsMovement(movement.m_before, movement.m_now))
			movement.m_before = movement.m_now;
		if (const BoneMatrices *bones = GetBones(node))
		{
			movement.m_bonesBefore.swap(movement.m_bonesNow);
			movement.m_bonesNow.assign(bones->m_matrices, bones->m_matrices + bones->m_count);
			bool isSame = movement.m_bonesBefore.size() == movement.m_bonesNow.size();
			for (size_t j = 0; isSame && j < movement.m_bonesNow.size(); j++)
				isSame = IsMovement(movement.m_bonesBefore[j], movement.m_bonesNow[j]);
			if (!isSame)
				movement.m_bonesBefore = movement.m_bonesNow;
		}
		else
			movement.m_bonesNow.clear();
		s_moved[count++] = node;
	}
	s_moved.resize(count);
	s_step++;

	for (int i = 0; i < numViews; i++)
	{
		ViewMovement &movement = s_views[i];
		bool isKnown = i < s_numViews && movement.m_view == views[i];
		movement.m_view = views[i];
		movement.m_before = movement.m_now;
		movement.m_now = views[i]->m_worldMatrix;
		if (!isKnown || movement.m_isCut || !IsMovement(movement.m_before, movement.m_now) || Dot(movement.m_before.m[2], movement.m_now.m[2]) < 0.7f)
			movement.m_before = movement.m_now;
		movement.m_isCut = false;
	}
	s_numViews = numViews;
}

void SetSmoothTime(float rest, unsigned int step)
{
	s_rest = rest;
	if (!g_smoothing)
		return;
	s_back = s_duration ? (step - rest) / s_duration : 0.0f;
	if (s_back < 0.0f)
		s_back = 0.0f;
	else if (s_back > 1.0f)
		s_back = 1.0f;
}

void SetSmoothStill()
{
	s_duration = 0;
	s_back = 0.0f;
}

float GetSmoothDelay() { return g_smoothing ? s_back * s_raceTime * 0.001f : 0.0f; }

void BeginSmoothPicture()
{
	s_isMoved = g_smoothing && s_back > 0.0f;
	if (!s_isMoved)
		return;
	for (size_t n = 0; n < s_moved.size(); n++)
	{
		SceneNode *node = s_moved[n];
		Movement &movement = s_nodes[node];
		Interpolate(movement.m_drawn, movement.m_before, movement.m_now, s_back);
		if (node->m_unk4 == TRACK_MODEL)
		{
			TrackModel *model = (TrackModel *)node;
			movement.m_exactPlace = model->m_matrix;
			model->m_matrix = &movement.m_drawn;
		}
		else
			((Dummy *)node)->m_worldMatrix = movement.m_drawn;
		BoneMatrices *bones = GetBones(node);
		movement.m_exactBones = NULL;
		if (bones && movement.m_bonesNow.size() == (size_t)bones->m_count)
		{
			movement.m_drawnBones.resize(movement.m_bonesNow.size());
			for (size_t i = 0; i < movement.m_bonesNow.size(); i++)
				Interpolate(movement.m_drawnBones[i], movement.m_bonesBefore[i], movement.m_bonesNow[i], s_back);
			movement.m_exactBones = bones->m_matrices;
			bones->m_matrices = &movement.m_drawnBones[0];
		}
	}
	for (int i = 0; i < s_numViews; i++)
	{
		ViewMovement &movement = s_views[i];
		movement.m_exactMatrix = movement.m_view->m_matrix;
		movement.m_exactWorldMatrix = movement.m_view->m_worldMatrix;
		Interpolate(movement.m_view->m_worldMatrix, movement.m_before, movement.m_now, s_back);
		movement.m_view->m_matrix = movement.m_view->m_worldMatrix;
	}
	for (CarShadow **shadow = g_carShadows.Begin(); shadow != g_carShadows.End(); shadow++)
		(*shadow)->Update();
}

void EndSmoothPicture()
{
	if (!s_isMoved)
		return;
	s_isMoved = false;
	for (size_t n = 0; n < s_moved.size(); n++)
	{
		SceneNode *node = s_moved[n];
		Movement &movement = s_nodes[node];
		if (node->m_unk4 == TRACK_MODEL)
			((TrackModel *)node)->m_matrix = movement.m_exactPlace;
		else
			((Dummy *)node)->m_worldMatrix = movement.m_now;
		if (movement.m_exactBones)
			((ObjectNode *)node)->m_bones.m_matrices = movement.m_exactBones;
	}
	for (int i = 0; i < s_numViews; i++)
	{
		s_views[i].m_view->m_matrix = s_views[i].m_exactMatrix;
		s_views[i].m_view->m_worldMatrix = s_views[i].m_exactWorldMatrix;
	}
}

// What the simulation would see: its place, and the picture of 4 to 3
const CameraView *GetExactView(const CameraView *view)
{
	static CameraView exact;
	exact.m_matrix = view->m_matrix;
	exact.m_worldMatrix = view->m_worldMatrix;
	for (int i = 0; s_isMoved && i < s_numViews; i++)
	{
		if (s_views[i].m_view == view)
		{
			exact.m_matrix = s_views[i].m_exactMatrix;
			exact.m_worldMatrix = s_views[i].m_exactWorldMatrix;
		}
	}
	exact.m_nearClipping = view->m_nearClipping;
	exact.m_farClipping = view->m_farClipping;
	exact.m_fov = view->m_fov;
	exact.m_aspectRatio = view->m_aspectRatio;
	exact.m_volume.SetPerspective(view->m_fov, 1.0f / view->m_aspectRatio, view->m_nearClipping, view->m_farClipping);
	return &exact;
}

void WaitForScreen()
{
	WaitForNextPicture(s_rest + s_back * s_duration);
}

int GetNumTestPictures()
{
	static const char *text = getenv("FO_BETWEEN");
	return text && IsReplay() ? atoi(text) : 0;
}
