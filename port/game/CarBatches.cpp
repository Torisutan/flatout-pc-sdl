// Only for the PSP: a car is up to 48 nodes with a draw or two for each, and eight cars were half of all draws and two thirds of all triangles of a picture. Here what
// sits still on a car is put together: one strip for each material, in the place of the car's root. It is made again when something is dented, moves, gets loose or
// when the car is at another distance, but never more than one car for a picture: until then the old one is drawn, and nobody sees that.
#ifdef __PSP__
#include <math.h>
#include <string.h>
#include <vector>
#include "Camera.h"
#include "Car.h"
#include "DeviceBuffers.h"
#include "Light.h"
#include "Material.h"
#include "Model.h"
#include "Player.h"
#include "Race.h"
#include "RenderDevice.h"
#include "DynamicObject.h"
#include "SceneRenderer.h"
#include "Setup.h"
#include "carbatches.h"
#include "pspvertices.h"

unsigned int g_numDents;

namespace
{
enum { MOST_CARS = 8, MOST_NODES = 64, MOST_GROUPS = 12, MOST_PARTS = 48, WAIT = 5, NEVER = 1 << 30, LOOKS = 4, PAUSE = 20 };

struct BatchNode
{
	ObjectNode *m_node;
	Model *m_model;			// that is in the batch, NULL: none
	Matrix m_matrix;		// from the node to the root
	int m_wait;				// looks without a movement that are left before it is taken in
	int m_moves;
	bool m_isUsed;			// see Collect
	Model *m_wanted;
};
struct Group
{
	Material *m_material;
	int m_layer;
	VertexBuffer *m_buffer;
	DrawCall m_call;
};
struct SinglePart
{
	DrawCall *m_call;
	ObjectNode *m_node;
};
struct CarBatch
{
	CarBatch() : m_car(NULL), m_numNodes(0), m_numGroups(0), m_numSingles(0), m_lod(0), m_numDents(0), m_age(0), m_isUrgent(false), m_wasSeen(false) { memset(m_groups, 0, sizeof(m_groups)); }
	Car *m_car;
	BatchNode m_nodes[MOST_NODES];
	int m_numNodes;
	Group m_groups[MOST_GROUPS];
	int m_numGroups;
	SinglePart m_singles[MOST_NODES];
	int m_numSingles;
	int m_lod;
	unsigned int m_numDents;
	int m_age;				// looks since it does not fit any more, 0: it does
	bool m_isUrgent;		// something has come off
	bool m_wasSeen;			// in the last picture
};
CarBatch *s_batches[MOST_CARS];

bool IsLayer(int layer) { return layer <= 3 || layer == 8; }

bool CanBeJoined(const DrawCall &call)
{
	return call.m_vertexBuffer && call.m_indexBuffer && call.m_numIndices && !call.m_shape && IsLayer(call.m_layer) && (call.m_format & D3DFVF_NORMAL)
		&& (call.m_primitiveType == D3DPT_TRIANGLELIST || call.m_primitiveType == D3DPT_TRIANGLESTRIP) && CanJoinVertices(call.m_vertexBuffer->m_buffer);
}
// Some parts of the body are lamps, which are drawn on their own
bool CanBeJoined(const Model *model)
{
	for (DrawCall **part = model->m_parts.m_begin; !model->m_updater && part != model->m_parts.m_end; part++)
		if (CanBeJoined(**part))
			return true;
	return false;
}

// The models for a distance are the second and the third. Behind them, or instead of them, there may be an empty one
Model *Choose(const ObjectNode &node, int lod, float distance)
{
	Model *model = node.m_lods.m_lods[0].m_model;
	for (int i = 1; i < node.m_lods.m_numLods; i++)
	{
		const Lod &other = node.m_lods.m_lods[i];
		if (other.m_model ? i <= lod : distance > other.m_distance)
			model = other.m_model;
	}
	return model;
}

bool IsSame(const Matrix &a, const Matrix &b)
{
	for (int i = 0; i < 4; i++)
		for (int k = 0; k < 3; k++)
			if (fabsf(a.m[i][k] - b.m[i][k]) > 0.002f)
				return false;
	return true;
}

// All nodes that hang on the root, with what is wanted of them. Returns whether the batch has to be made again
bool Collect(CarBatch &batch, Dummy *parent, const Matrix *before, float distance)
{
	bool isChanged = false;
	for (Dummy *child = parent->m_firstChild; child; child = child->m_next)
	{
		Matrix product;
		const Matrix *matrix = &child->m_matrix;
		if (before)
		{
			product.SetProduct(child->m_matrix, *before);
			matrix = &product;
		}
		if (child->m_firstChild)
			isChanged |= Collect(batch, child, matrix, distance);
		if (child->m_unk4 != 1)
			continue;
		ObjectNode *node = (ObjectNode *)child;
		int i = 0;
		while (i < batch.m_numNodes && batch.m_nodes[i].m_node != node)
			i++;
		if (i == batch.m_numNodes)
		{
			if (i == MOST_NODES)
				continue;
			BatchNode &added = batch.m_nodes[batch.m_numNodes++];
			added.m_node = node;
			added.m_model = NULL;
			added.m_matrix = *matrix;
			const char *name = node->m_name.c_str();
			// These turn or move with the wheels
			const bool isLoose = !strncmp(name, "tire", 4) || !strncmp(name, "wheelhub", 8) || !strncmp(name, "susp", 4) || !strncmp(name, "shock", 5) || !strncmp(name, "cooling", 7);
			added.m_wait = isLoose ? NEVER : 0;
			added.m_moves = 0;
		}
		BatchNode &entry = batch.m_nodes[i];
		entry.m_isUsed = true;
		if (!IsSame(entry.m_matrix, *matrix))
		{
			entry.m_matrix = *matrix;
			if (entry.m_wait != NEVER)
				entry.m_wait = ++entry.m_moves > 2 ? NEVER : WAIT;
			isChanged |= entry.m_model != NULL;
		}
		else if (entry.m_wait && entry.m_wait != NEVER)
			entry.m_wait--;
		entry.m_wanted = NULL;
		if (!(node->m_flags & 2) && (node->m_place || (node->m_flags & NODE_IS_LISTED)) && !node->m_bones.m_matrices && !entry.m_wait)
		{
			Model *model = Choose(*node, batch.m_lod, distance);
			if (model && model->m_parts.m_begin != model->m_parts.m_end && CanBeJoined(model))
				entry.m_wanted = model;
		}
		isChanged |= entry.m_wanted != entry.m_model;
	}
	return isChanged;
}

// A node in a batch is not in the tree of what can be seen, which would have to move it and look for it in each picture
void TakeIn(ObjectNode *node)
{
	if (node->m_flags & NODE_IN_BATCH)
		return;
	g_scene->m_nodes.Remove(node);
	node->m_flags |= NODE_IN_BATCH | NODE_IS_LISTED;
}
void GiveBack(ObjectNode *node)
{
	if (!(node->m_flags & NODE_IN_BATCH))
		return;
	const bool isListed = (node->m_flags & NODE_IS_LISTED) != 0;
	node->m_flags &= ~(NODE_IN_BATCH | NODE_IS_LISTED);
	if (isListed)
		g_scene->m_nodes.m_list.Add(node, -1.0f);
}

void Leave(CarBatch &batch)
{
	for (int i = 0; i < batch.m_numNodes; i++)
	{
		if (batch.m_nodes[i].m_model && !batch.m_nodes[i].m_wanted)
			GiveBack(batch.m_nodes[i].m_node);
		batch.m_nodes[i].m_model = NULL;
	}
	batch.m_numGroups = batch.m_numSingles = 0;
}

void Make(CarBatch &batch)
{
	Leave(batch);
	struct Taken { BatchNode *m_node; DrawCall *m_call; };
	Taken taken[MOST_NODES * 3];
	int numTaken = 0, i;
	for (i = 0; i < batch.m_numNodes; i++)
	{
		BatchNode &node = batch.m_nodes[i];
		if (!node.m_wanted)
			continue;
		if (numTaken + node.m_wanted->m_parts.GetCount() > MOST_NODES * 3)
		{
			GiveBack(node.m_node);
			continue;
		}
		for (DrawCall **part = node.m_wanted->m_parts.m_begin; part != node.m_wanted->m_parts.m_end; part++)
		{
			if (CanBeJoined(**part))
			{
				taken[numTaken].m_node = &node;
				taken[numTaken++].m_call = *part;
			}
			else if (batch.m_numSingles < MOST_NODES)
			{
				batch.m_singles[batch.m_numSingles].m_node = node.m_node;
				batch.m_singles[batch.m_numSingles++].m_call = *part;
			}
		}
		node.m_model = node.m_wanted;
		TakeIn(node.m_node);
	}
	for (i = 0; i < numTaken; i++)
	{
		if (!taken[i].m_call)
			continue;
		const DrawCall &first = *taken[i].m_call;
		if (batch.m_numGroups == MOST_GROUPS)
		{
			// Too many materials: the nodes of the rest are drawn on their own. Those with a part in a group as well are drawn twice, which only takes time
			for (int k = i; k < numTaken; k++)
				if (taken[k].m_call)
					GiveBack(taken[k].m_node->m_node);
			break;
		}
		JoinedPart parts[MOST_PARTS];
		int numParts = 0;
		for (int k = i; k < numTaken && numParts < MOST_PARTS; k++)
		{
			const DrawCall *call = taken[k].m_call;
			if (!call || call->m_material != first.m_material || call->m_layer != first.m_layer || call->m_format != first.m_format || call->m_vertexBuffer != first.m_vertexBuffer)
				continue;
			JoinedPart &part = parts[numParts++];
			part.m_vertices = call->m_vertexBuffer->m_buffer;
			part.m_indices = call->m_indexBuffer->m_buffer;
			part.m_type = call->m_primitiveType;
			part.m_firstVertex = call->m_firstVertex;
			part.m_firstIndex = call->m_firstIndex;
			part.m_numIndices = call->m_numIndices;
			part.m_matrix = &taken[k].m_node->m_matrix.m[0][0];
			taken[k].m_call = NULL;
		}
		Group &group = batch.m_groups[batch.m_numGroups];
		if (group.m_buffer && group.m_buffer->m_format != first.m_format)
		{
			group.m_buffer->Release();
			group.m_buffer = NULL;
		}
		if (!group.m_buffer)
			group.m_buffer = g_renderDevice->CreateVertexBuffer(first.m_format, first.m_vertexSize, 4, D3DUSAGE_WRITEONLY, D3DPOOL_MANAGED);
		const unsigned int count = JoinVertices(group.m_buffer->m_buffer, first.m_format, parts, numParts);
		if (count < 3)
			continue;
		group.m_material = first.m_material;
		group.m_layer = first.m_layer;
		group.m_call.Copy(first);
		group.m_call.m_vertexBuffer = group.m_buffer;
		group.m_call.m_indexBuffer = NULL;
		group.m_call.m_memory = NULL;
		group.m_call.m_indices = NULL;
		group.m_call.m_unk8 &= ~0x4000;
		group.m_call.m_primitiveType = D3DPT_TRIANGLESTRIP;
		group.m_call.m_numVertices = (unsigned short)count;
		group.m_call.m_numPrimitives = (unsigned short)(count - 2);
		group.m_call.m_numIndices = 0;
		group.m_call.m_firstVertex = group.m_call.m_firstIndex = group.m_call.m_unk20 = 0;
		batch.m_numGroups++;
	}
	batch.m_numDents = g_numDents;
	batch.m_age = 0;
	batch.m_isUrgent = false;
}
}

void ForgetCarBatch(Car *car)
{
	for (int i = 0; i < MOST_CARS; i++)
	{
		CarBatch *batch = s_batches[i];
		if (!batch || batch->m_car != car)
			continue;
		for (int k = 0; k < batch->m_numNodes; k++)
			GiveBack(batch->m_nodes[k].m_node);
		for (int k = 0; k < MOST_GROUPS; k++)
			if (batch->m_groups[k].m_buffer)
				batch->m_groups[k].m_buffer->Release();
		delete batch;
		s_batches[i] = NULL;
	}
}

void DrawCarBatches(const CameraView *view, DrawList *lists)
{
	static const bool isOff = getenv("FLATOUT_NOBATCH") != NULL;
	if (isOff)
		return;
	static unsigned int s_picture, s_lastMade;
	s_picture++;
	CarBatch *oldest = NULL;
	const Vector3 &eye = *(const Vector3 *)view->m_worldMatrix.m[3], &ahead = *(const Vector3 *)view->m_worldMatrix.m[2];
	const int numCars = min(g_race->GetNumPlayers(), (int)MOST_CARS);
	float distances[MOST_CARS];
	bool isSeen[MOST_CARS] = {};
	Matrix matrix, projection;
	matrix.SetInverseColumn(0, view->m_worldMatrix);
	matrix.SetInverseColumn(1, view->m_worldMatrix);
	matrix.SetInverseColumn(2, view->m_worldMatrix);
	matrix.SetLastColumn();
	view->m_volume.GetProjection(projection);
	matrix *= projection;
	Frustum frustum;
	frustum.SetPlanes(matrix);
	const float CAR_RADIUS = 3.5f;		// a car is up to 5 m long, and parts hang off it
	int i;
	for (i = 0; i < numCars; i++)
	{
		Car *car = g_race->GetPlayer(i)->m_car;
		if (!car || !car->m_rootNode)
			continue;
		if (s_batches[i] && s_batches[i]->m_car != car)
			ForgetCarBatch(s_batches[i]->m_car);
		const Vector3 way = *(const Vector3 *)car->m_rootNode->m_matrix.m[3] - eye;
		distances[i] = way.Dot(ahead);
		unsigned int crossed;
		if (distances[i] < -5.0f || !frustum.TestSphere(*(const Vector3 *)car->m_rootNode->m_matrix.m[3], CAR_RADIUS, ALL_PLANES, crossed))
		{
			if (s_batches[i])
				s_batches[i]->m_wasSeen = false;
			continue;
		}
		if (!s_batches[i])
		{
			s_batches[i] = new CarBatch;
			s_batches[i]->m_car = car;
			s_batches[i]->m_lod = 1;
		}
		isSeen[i] = true;
		CarBatch &batch = *s_batches[i];
		// The cars take turns. One that comes into view may have lost something meanwhile
		const bool wasSeen = batch.m_wasSeen;
		batch.m_wasSeen = true;
		if (batch.m_numNodes && wasSeen && (s_picture + i) % LOOKS)
			continue;
		const float distance = way.Length();
		// Not back and forth at the limit
		if (distance > (batch.m_lod > 0 ? 2.0f : 2.5f))
			batch.m_lod = distance > (batch.m_lod > 1 ? 9.0f : 10.5f) ? 2 : 1;
		else
			batch.m_lod = 0;
		for (int k = 0; k < batch.m_numNodes; k++)
			batch.m_nodes[k].m_isUsed = false;
		const bool isChanged = Collect(batch, car->m_rootNode, NULL, distance);
		for (int k = batch.m_numNodes; k-- > 0; )
		{
			// What came off is drawn on its own from now on
			BatchNode &node = batch.m_nodes[k];
			if (node.m_isUsed)
				continue;
			if (node.m_model)
			{
				GiveBack(node.m_node);
				batch.m_isUrgent = true;
			}
			// The batch has pointers to the matrices of its single parts
			for (int n = batch.m_numSingles; n-- > 0; )
				if (batch.m_singles[n].m_node == node.m_node)
					batch.m_singles[n] = batch.m_singles[--batch.m_numSingles];
			node = batch.m_nodes[--batch.m_numNodes];
		}
		if (isChanged || batch.m_isUrgent || batch.m_numDents != g_numDents)
			batch.m_age += batch.m_isUrgent ? 100 : isChanged ? 3 : 1;
	}
	for (i = 0; i < numCars; i++)
		if (isSeen[i] && s_batches[i]->m_age && (!oldest || s_batches[i]->m_age > oldest->m_age))
			oldest = s_batches[i];
	if (oldest && (oldest->m_isUrgent || !oldest->m_numGroups || s_picture - s_lastMade >= PAUSE))
	{
		Make(*oldest);
		s_lastMade = s_picture;
	}
	for (i = 0; i < numCars; i++)
	{
		if (!isSeen[i])
			continue;
		CarBatch &batch = *s_batches[i];
		Car *car = batch.m_car;
		ObjectState &state = car->m_state;
		if (state.m_unk0 && g_scene->m_shadowMap)
			state.FindShadow(g_scene->m_collision, g_scene->m_shadowMap);
		DrawEntry entry;
		entry.m_place = &car->m_rootNode->m_worldMatrix;
		entry.m_distance = distances[i];
		entry.m_unkC = (state.m_unk2 << 8 | state.m_unk1) << 16 | 1;
		for (int k = 0; k < batch.m_numGroups; k++)
		{
			entry.m_call = &batch.m_groups[k].m_call;
			lists[batch.m_groups[k].m_layer].Add(entry);
		}
		for (int k = 0; k < batch.m_numSingles; k++)
		{
			entry.m_place = &batch.m_singles[k].m_node->m_worldMatrix;
			entry.m_call = batch.m_singles[k].m_call;
			lists[entry.m_call->m_layer].Add(entry);
		}
	}
}
#endif
