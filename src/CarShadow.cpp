// Shadow of a car on the ground.
// File name: inferred (0x473670..0x475d00 work on the object that 0x4737d0 constructs).
#include "options.h"	// port
#include "CarShadow.h"
#include "Camera.h"
#include "CollisionQuery.h"
#include "DynamicObject.h"
#include "FloatToInt.h"
#include "Ragdoll.h"
#include "RenderDevice.h"
#include "Setup.h"
#include "VectorTools.h"
#ifdef __PSP__	// port
#include <stdlib.h>
#include "DeviceBuffers.h"
#include "DeviceTexture.h"
#include "pspvertices.h"
#endif

Vector3 g_shadowScaleU;
Vector3 g_shadowScaleV;
Vector3 g_shadowCenter;
float g_shadowFadeScale;
float g_shadowFadeHeight;
#ifdef __PSP__
static const unsigned int FLAT_COLOR = 0x62000000;	// port: how dark the flat shadow is
#endif

// FUNCTION: FLATOUT 0x00473670
// name: inferred - a point of the ground, a little above it, with its place in the texture
void MakeShadowVertex(ShadowVertex &vertex, const Vector3 &position)
{
	vertex.m_position = position;
	vertex.m_position.y += 0.005f;
	vertex.m_color.m_value = 0xFFFFFFFF;
	Vector3 delta;
	delta.x = position.x - g_shadowCenter.x;
	delta.y = position.y - g_shadowCenter.y;
	delta.z = position.z - g_shadowCenter.z;
	vertex.m_u = delta.Dot(g_shadowScaleU) + 0.5f;
	vertex.m_v = delta.Dot(g_shadowScaleV) + 0.5f;
}

// FUNCTION: FLATOUT 0x00473700
// name: inferred - the same, weaker the lower the point is
void MakeFadedShadowVertex(ShadowVertex &vertex, const Vector3 &position)
{
	vertex.m_position = position;
	vertex.m_position.y += 0.005f;
	vertex.m_color.m_value = 0x80000000;
	Vector3 delta;
	delta.x = position.x - g_shadowCenter.x;
	delta.y = position.y - g_shadowCenter.y;
	delta.z = position.z - g_shadowCenter.z;
	vertex.m_u = delta.Dot(g_shadowScaleU) + 0.5f;
	vertex.m_v = delta.Dot(g_shadowScaleV) + 0.5f;
	float fade = (position.y - g_shadowFadeHeight) * g_shadowFadeScale;
	ClampToOne(fade);
	vertex.m_color.m_alpha = (unsigned int)(Rounded)(fade * 128.0f);
}

// FUNCTION: FLATOUT 0x004737d0
// name: inferred - constructor, stores the vtable
CarShadow::CarShadow()
{
	m_bounds.m_min.Clear();
	m_bounds.m_max.Clear();
	m_bounds.m_center.Clear();
	m_bounds.m_radius = 8.0f;
	m_ragdoll = NULL;
#ifdef __PSP__	// port
	m_isOld = false;
	m_hasGround = false;
	m_numHullPoints = -1;
#endif
	for (int i = 0; i < 4; i++)
		m_wheelNodes[i] = NULL;
	m_node = NULL;
	m_unk38 = 8;
}

// FUNCTION: FLATOUT 0x00473910
// name: inferred - destructor, stores the vtable
CarShadow::~CarShadow()
{
	delete[] m_simpleCall.m_memory;
	delete[] m_simpleCall.m_indices;
	delete[] m_textureCall.m_memory;
	delete[] m_textureCall.m_indices;
	if (m_material.m_texture)
	{
		m_material.m_texture->Release();
		m_material.m_texture = NULL;
	}
}

// FUNCTION: FLATOUT 0x004739d0
// name: inferred - makes the texture and the triangles
void CarShadow::Init(int flags, int size)
{
	m_flags = flags;
	int wanted = (int)GetPortOption(OPTION_SHADOWS);	// port: the original always has 256
	if (wanted > 0)
		size = max(64, min(2048, wanted));
	if (!(g_displayAdapter->GetCaps()->m_flags & ADAPTER_UNK4))
		m_flags &= ~SHADOW_TEXTURE;
	if (m_flags & SHADOW_TEXTURE)
	{
		m_material.m_unk14 = 5;
		m_material.m_flags = 0xE;
		m_material.m_shader = g_renderDevice->GetShader(17);
		m_textureMaterial.m_flags = 2;
		if (m_flags & SHADOW_SKIN)
			m_textureMaterial.m_shader = g_renderDevice->GetShader(33);
		else
			m_textureMaterial.m_shader = g_renderDevice->GetShader(13);
		int format = g_displayAdapter->FindTextureFormat(4, 2, 1, 10);
		m_material.m_texture = g_displayAdapter->CreateTargetTexture(NULL, size, size, 1, format);
		if (!m_material.m_texture)
		{
			m_material.m_texture = g_displayAdapter->CreateTargetTexture(NULL, size, size, 1, 1);
			if (!m_material.m_texture)
				m_flags &= ~SHADOW_TEXTURE;
		}
		m_textureCall.Allocate(&m_material, MAX_SHADOW_VERTICES, sizeof(ShadowVertex), MAX_SHADOW_VERTICES, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
		m_textureCall.m_unk11 = 0;
		m_textureCall.m_layer = SHADOW_LAYER;
		m_textureCall.NumberIndices(MAX_SHADOW_VERTICES);
	}
	if (m_flags & SHADOW_SIMPLE)
	{
		m_simpleCall.Allocate(&m_material, MAX_SHADOW_VERTICES, sizeof(ShadowVertex), MAX_SHADOW_VERTICES, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
		m_simpleCall.m_unk11 = 0;
		m_simpleCall.m_layer = SHADOW_LAYER;
		m_simpleCall.NumberIndices(MAX_SHADOW_VERTICES);
	}
}

// FUNCTION: FLATOUT 0x00473bb0
// name: inferred - see DrawnObject::Draw
void CarShadow::Draw(const CameraView *view, int a, DrawList *lists)
{
	const Vector3 &low = m_bounds.m_min;
	const Vector3 &high = m_bounds.m_max;
	Vector3 center = low + high;
	center *= 0.5f;
	center -= *(const Vector3 *)view->m_worldMatrix.m[3];
	float distance = center.Dot(*(const Vector3 *)view->m_worldMatrix.m[2]);
	if (distance < 0.0f)
		distance = 0.0f;
	DrawEntry entry;
	entry.m_place = NULL;
	entry.m_distance = distance;
	entry.m_unkC = a << 8;
	if (m_textureCall.m_numVertices > 0)
	{
		entry.m_call = &m_textureCall;
		lists[SHADOW_LAYER].Add(entry);
	}
	if (m_simpleCall.m_numVertices > 0)
	{
		entry.m_call = &m_simpleCall;
		lists[SHADOW_LAYER].Add(entry);
	}
}

// FUNCTION: FLATOUT 0x00473cb0
// name: inferred - collects the triangles of the ground again
void CarShadow::Update()
{
	m_bounds.m_min.Clear();
	m_bounds.m_max.Clear();
	m_bounds.m_center.Clear();
	m_textureCall.m_numVertices = 0;
	m_textureCall.m_numIndices = 0;
	m_textureCall.m_numPrimitives = 0;
	m_simpleCall.m_numVertices = 0;
	m_simpleCall.m_numIndices = 0;
	m_simpleCall.m_numPrimitives = 0;
#ifdef __PSP__	// port: see Collect
	m_isOld = true;
	return;
#endif
	if (!m_ragdoll || m_ragdoll->m_isSimulated)
	{
		if (m_flags & SHADOW_SIMPLE)
			UpdateSimple();
		if (m_flags & SHADOW_TEXTURE)
			UpdateTexture();
	}
	UpdateBounds();
}

#ifdef __PSP__
void CarShadow::SetGround(const Vector3 *points, const Vector3 *normals, int count)
{
	m_hasGround = count >= 3;
	if (!m_hasGround)
		return;
	m_groundPoint = points[0];
	m_groundNormal = normals[0];
	for (int i = 1; i < count; i++)
	{
		m_groundPoint += points[i];
		m_groundNormal += normals[i];
	}
	m_groundPoint *= 1.0f / count;
	Normalize(m_groundNormal);
}

// The outermost points of the shape that the game has for the shadow, in 26 directions
bool CarShadow::FindHullPoints()
{
	m_numHullPoints = 0;
	const Model *model = m_node->m_lods.m_lods[0].m_model;
	float directions[MAX_HULL][3], points[MAX_HULL][3], most[MAX_HULL];
	int i = 0;
	for (int x = -1; x <= 1; x++)
		for (int y = -1; y <= 1; y++)
			for (int z = -1; z <= 1; z++)
				if (x || y || z)
				{
					const float scale = 1.0f / sqrtf((float)(x * x + y * y + z * z));
					directions[i][0] = x * scale;
					directions[i][1] = y * scale;
					directions[i][2] = z * scale;
					most[i++] = -1000.0f;
				}
	for (DrawCall **part = model->m_parts.m_begin; part != model->m_parts.m_end; part++)
		if (!(*part)->m_vertexBuffer || !FindOutermost((*part)->m_vertexBuffer->m_buffer, (*part)->m_firstVertex, (*part)->m_numVertices, directions, points, most, MAX_HULL))
			return false;
	for (i = 0; i < MAX_HULL; i++)
	{
		if (most[i] == -1000.0f)
			return false;
		const Vector3 point(points[i][0], points[i][1], points[i][2]);
		int k = 0;
		while (k < m_numHullPoints && (m_hullPoints[k] - point).LengthSquared() > 0.0025f)
			k++;
		if (k == m_numHullPoints)
			m_hullPoints[m_numHullPoints++] = point;
	}
	return m_numHullPoints > 3;
}

struct PlanePoint { float m_x, m_y; };
static int ComparePlanePoints(const void *a, const void *b)
{
	const PlanePoint &first = *(const PlanePoint *)a, &second = *(const PlanePoint *)b;
	const float difference = first.m_x != second.m_x ? first.m_x - second.m_x : first.m_y - second.m_y;
	return difference < 0.0f ? -1 : difference > 0.0f;
}
static float GetTurn(const PlanePoint &a, const PlanePoint &b, const PlanePoint &c) { return (b.m_x - a.m_x) * (c.m_y - a.m_y) - (b.m_y - a.m_y) * (c.m_x - a.m_x); }

// False: this car needs the shadow of the original
bool CarShadow::UpdateFlat()
{
	static const bool isOff = getenv("FLATOUT_OLDSHADOW") != NULL;
	if (isOff || !m_hasGround || !(m_flags & SHADOW_SIMPLE) || (m_flags & SHADOW_SKIN) || m_node->m_worldMatrix.m[1][1] < 0.5f)
		return false;
	if (m_numHullPoints < 0 && !FindHullPoints())
		m_numHullPoints = 0;
	if (m_numHullPoints < 4)
		return false;
	const Vector3 &normal = m_groundNormal;
	Vector3 direction(m_light.m[2]);
	float slope = direction.Dot(normal);
	if (slope > -0.25f)
	{
		direction = normal * -1.0f;		// a sun that low would make it endless
		slope = -1.0f;
	}
	Vector3 across, along;
	SetCross(across, normal, *(const Vector3 *)m_node->m_worldMatrix.m[2]);
	Normalize(across);
	SetCross(along, normal, across);		// this way round, or the triangles would be seen from below

	// onto the ground, and around it
	PlanePoint points[MAX_HULL], outline[MAX_HULL + 1];
	int i, count = 0;
	for (i = 0; i < m_numHullPoints; i++)
	{
		Vector3 point;
		TransformPoint(point, m_hullPoints[i], m_node->m_worldMatrix);
		point -= m_groundPoint;
		point -= direction * (point.Dot(normal) / slope);
		points[i].m_x = point.Dot(across);
		points[i].m_y = point.Dot(along);
	}
	qsort(points, m_numHullPoints, sizeof(points[0]), ComparePlanePoints);
	for (i = 0; i < m_numHullPoints; i++)
	{
		while (count > 1 && GetTurn(outline[count - 2], outline[count - 1], points[i]) <= 0.0001f)
			count--;
		outline[count++] = points[i];
	}
	const int half = count + 1;
	for (i = m_numHullPoints - 2; i >= 0; i--)
	{
		while (count >= half && GetTurn(outline[count - 2], outline[count - 1], points[i]) <= 0.0001f)
			count--;
		outline[count++] = points[i];
	}
	count--;		// the first one again
	if (count < 3)
		return false;

	const float height = 0.02f, soft = 0.12f;
	const Vector3 origin = m_groundPoint + normal * height;
	PlanePoint middle = { 0.0f, 0.0f };
	for (i = 0; i < count; i++)
	{
		middle.m_x += outline[i].m_x / count;
		middle.m_y += outline[i].m_y / count;
	}
	ShadowVertex inner[MAX_HULL], outer[MAX_HULL];
	Vector3 low = origin, high = origin;
	for (i = 0; i < count; i++)
	{
		const float x = outline[i].m_x - middle.m_x, y = outline[i].m_y - middle.m_y, part = soft / sqrtf(x * x + y * y + 0.01f);
		inner[i].m_position = origin + across * (outline[i].m_x - x * part) + along * (outline[i].m_y - y * part);
		outer[i].m_position = origin + across * (outline[i].m_x + x * part) + along * (outline[i].m_y + y * part);
		// the middle of the picture for the simple shadow is dark everywhere
		inner[i].m_u = inner[i].m_v = outer[i].m_u = outer[i].m_v = 0.5f;
		inner[i].m_color.m_value = FLAT_COLOR;
		outer[i].m_color.m_value = 0;
		const Vector3 &point = outer[i].m_position;
		low = Vector3(min(low.x, point.x), min(low.y, point.y), min(low.z, point.z));
		high = Vector3(max(high.x, point.x), max(high.y, point.y), max(high.z, point.z));
	}
	ShadowVertex *vertex = (ShadowVertex *)m_simpleCall.m_memory;
	for (i = 1; i < count - 1; i++)
	{
		*vertex++ = inner[0];
		*vertex++ = inner[i];
		*vertex++ = inner[i + 1];
	}
	for (i = 0; i < count; i++)
	{
		const int next = i + 1 < count ? i + 1 : 0;
		*vertex++ = inner[i];
		*vertex++ = outer[i];
		*vertex++ = outer[next];
		*vertex++ = inner[i];
		*vertex++ = outer[next];
		*vertex++ = inner[next];
	}
	// the simple shadow below the car
	const Vector3 center = (m_node->m_boxMin + m_node->m_boxMax) * 0.5f, size = (m_node->m_boxMax - m_node->m_boxMin) * 0.5f;
	Vector3 below;
	TransformPoint(below, center, m_node->m_worldMatrix);
	below -= normal * ((below - m_groundPoint).Dot(normal) - height);
	static const signed char corners[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
	for (i = 0; i < 6; i++, vertex++)
	{
		vertex->m_position = below + across * (size.x * corners[i][0]) + along * (size.z * corners[i][1]);
		vertex->m_u = corners[i][0] * 0.5f + 0.5f;
		vertex->m_v = corners[i][1] * 0.5f + 0.5f;
		vertex->m_color.m_value = 0x80000000;
	}
	// The texture is only there when it is drawn for the first time
	const DeviceTexture *texture = (const DeviceTexture *)m_simpleCall.m_material->m_texture;
	if (texture && texture->m_texture)
		PortRaise((IDirect3DTexture9 *)texture->m_texture);
	const int numVertices = vertex - (ShadowVertex *)m_simpleCall.m_memory;
	m_simpleCall.m_numVertices = m_simpleCall.m_numIndices = numVertices;
	m_simpleCall.m_numPrimitives = numVertices / 3;
	m_bounds.m_min = low;
	m_bounds.m_max = high;
	return true;
}

// port: the rest of Update, as soon as the camera is known
void CarShadow::Collect(const CameraView *view)
{
	if (!m_isOld || !m_node || m_ragdoll && !m_ragdoll->m_isSimulated)
		return;
	const float radius = 7.0f, farthestPicture = 40.0f;		// a car with its shadow; behind that the car is 15 pixels wide, and the simple shadow is enough
	const Vector3 way = *(const Vector3 *)m_node->m_worldMatrix.m[3] - *(const Vector3 *)view->m_worldMatrix.m[3];
	const float depth = way.Dot(*(const Vector3 *)view->m_worldMatrix.m[2]);
	const float slope = view->m_volume.m_right / view->m_volume.m_near;
	if (depth < -radius || fabsf(way.Dot(*(const Vector3 *)view->m_worldMatrix.m[0])) > max(depth, 0.0f) * slope + radius * sqrtf(1.0f + slope * slope))
		return;
	m_isOld = false;
	if (UpdateFlat())
		return;
	if (m_flags & SHADOW_SIMPLE)
		UpdateSimple();
	if ((m_flags & SHADOW_TEXTURE) && depth < farthestPicture)
		UpdateTexture();
	UpdateBounds();
}
#endif

// FUNCTION: FLATOUT 0x00473d20
// name: inferred - lays the picture of the car on the ground: fits it to the box of the car as the light sees it and cuts the triangles of the ground at the
// three sides of the box that are turned away from the light.
void CarShadow::UpdateTexture()
{
	int i;
	float ground = 1000.0f;
	for (i = 0; i < 4; i++)
	{
		if (m_wheelNodes[i] && m_wheelNodes[i]->m_matrix.m[3][1] < ground)
			ground = m_wheelNodes[i]->m_matrix.m[3][1];
	}
	ground -= 0.35f;

	const ObjectNode *node = m_node;
	const Vector3 &direction = *(const Vector3 *)m_light.m[2];
	Plane planes[3];
	const Vector3 &axisZ = *(const Vector3 *)node->m_worldMatrix.m[2];
	if (direction.Dot(axisZ) <= 0.0f)
	{
		planes[0].m_normal = axisZ;
		planes[0].m_distance = planes[0].m_normal.Dot(axisZ * (node->m_boxMax.z - 0.01f) + Vector3(node->m_worldMatrix.m[3]));
	}
	else
	{
		planes[0].m_normal = Vector3(-axisZ.x, -axisZ.y, -axisZ.z);
		planes[0].m_distance = planes[0].m_normal.Dot(axisZ * (node->m_boxMin.z + 0.01f) + Vector3(node->m_worldMatrix.m[3]));
	}
	const Vector3 &axisY = *(const Vector3 *)node->m_worldMatrix.m[1];
	if (direction.Dot(axisY) <= 0.0f)
	{
		planes[1].m_normal = axisY;
		planes[1].m_distance = planes[1].m_normal.Dot(axisY * (node->m_boxMax.y - 0.01f) + Vector3(node->m_worldMatrix.m[3]));
	}
	else
	{
		float low = node->m_boxMin.y;
		if (ground < low)
			low = ground;
		planes[1].m_normal = Vector3(-axisY.x, -axisY.y, -axisY.z);
		planes[1].m_distance = planes[1].m_normal.Dot(axisY * (low + 0.01f) + Vector3(node->m_worldMatrix.m[3]));
	}
	const Vector3 &axisX = *(const Vector3 *)node->m_worldMatrix.m[0];
	if (direction.Dot(axisX) <= 0.0f)
	{
		planes[2].m_normal = axisX;
		planes[2].m_distance = planes[2].m_normal.Dot(axisX * (node->m_boxMax.x - 0.01f) + Vector3(node->m_worldMatrix.m[3]));
	}
	else
	{
		planes[2].m_normal = Vector3(-axisX.x, -axisX.y, -axisX.z);
		planes[2].m_distance = planes[2].m_normal.Dot(axisX * (node->m_boxMin.x + 0.01f) + Vector3(node->m_worldMatrix.m[3]));
	}

	Vector3 min = node->m_boxMin;
	Vector3 max = node->m_boxMax;
	if (ground < min.y)
		min.y = ground;
	min.x -= 0.1f;
	max.x += 0.1f;
	Vector3 center = (max + min) * 0.5f;
	TransformPoint(g_shadowCenter, center, node->m_worldMatrix);

	Matrix light = m_light;
	light.SetPosition(g_shadowCenter);
	Matrix view;
	view.SetInverseColumn(0, light);
	view.SetInverseColumn(1, light);
	view.SetInverseColumn(2, light);
	view.SetLastColumn();
	Matrix toLight;
	toLight.SetProduct(m_node->m_worldMatrix, view);
	Vector3 corners[8];
	corners[0] = Vector3(min.x, min.y, min.z);
	corners[1] = Vector3(min.x, min.y, max.z);
	corners[2] = Vector3(max.x, min.y, max.z);
	corners[3] = Vector3(max.x, min.y, min.z);
	corners[4] = Vector3(min.x, max.y, min.z);
	corners[5] = Vector3(min.x, max.y, max.z);
	corners[6] = Vector3(max.x, max.y, max.z);
	corners[7] = Vector3(max.x, max.y, min.z);
	float halfWidth = 0.0f;
	float halfHeight = 0.0f;
	float nearest = 0.0f;
	for (i = 0; i < 8; i++)
	{
		Vector3 point;
		TransformPoint(point, corners[i], toLight);
		float width = fabsf(point.x);
		if (width > halfWidth)
			halfWidth = width;
		float height = fabsf(point.y);
		if (height > halfHeight)
			halfHeight = height;
		if (point.z < nearest)
			nearest = point.z;
	}
	m_halfWidth = halfWidth * 1.01f;
	m_halfHeight = halfHeight * 1.01f;
	Vector3 side(m_light.m[0]);
	Vector3 forward(-m_light.m[1][0], -m_light.m[1][1], -m_light.m[1][2]);
	g_shadowScaleU = side * (1.0f / (m_halfWidth * 2.0f));
	g_shadowScaleV = forward * (1.0f / (m_halfHeight * 2.0f));

	Matrix place = m_light;
	place.SetPosition(direction * (nearest + 10.0f) + g_shadowCenter);
	const Scene *scene = g_scene;
	const TrackCollision *track = scene->m_collision;
	CenterBox box;
	box.m_center = Vector3(0.0f, 0.0f, 0.0f);
	box.m_halfSize = Vector3(m_halfWidth, m_halfHeight, 10.0f);
	CollisionQuery query;
	const TrackTriangle *triangles[MAX_SHADOW_VERTICES / 3];
	int count = query.FindTriangles(track, NULL, box, place, triangles, scene->m_surfaces, m_unk38, MAX_SHADOW_VERTICES / 3);
	if (!count)
		return;
	ShadowVertex *vertex = (ShadowVertex *)m_textureCall.m_memory;
	int numTriangles = 0;
	Vector3 firstPoints[8];
	Vector3 secondPoints[8];
	Vector3 *polygon = firstPoints;
	Vector3 *clipped = secondPoints;
	for (i = 0; i < count; i++)
	{
		const TrackVertex *points[3];
		triangles[i]->GetPoints(track->m_vertices, points);
		polygon[0] = points[0]->m_position;
		polygon[1] = points[1]->m_position;
		polygon[2] = points[2]->m_position;
		int numPoints = 3;
		int j;
		for (j = 0; j < 3; j++)
		{
			const Plane &plane = planes[j];
			int numClipped = 0;
			float limit = plane.m_distance;
			float distance = plane.m_normal.Dot(polygon[0]);
			int isInside = distance < limit;
			for (int k = 0; k < numPoints; k++)
			{
				if (isInside)
					clipped[numClipped++] = polygon[k];
				int nextPoint = k + 1;
				if (nextPoint == numPoints)
					nextPoint = 0;
				const Vector3 &next = polygon[nextPoint];
				float nextDistance = plane.m_normal.Dot(next);
				int isNextInside = nextDistance < limit;
				if (isInside != isNextInside)
				{
					float part = (limit - distance) / (nextDistance - distance);
					clipped[numClipped++] = (next - polygon[k]) * part + polygon[k];
				}
				distance = nextDistance;
				isInside = isNextInside;
			}
			numPoints = numClipped;
			if (numPoints < 3)
			{
				numPoints = 0;
				break;
			}
			Vector3 *swap = clipped;
			clipped = polygon;
			polygon = swap;
		}
		for (j = 0; j < numPoints - 2; j++)
		{
			MakeShadowVertex(*vertex++, polygon[0]);
			MakeShadowVertex(*vertex++, polygon[j + 1]);
			MakeShadowVertex(*vertex++, polygon[j + 2]);
			numTriangles++;
			if (numTriangles >= MAX_SHADOW_VERTICES / 3)
			{
				count = 0;
				break;
			}
		}
	}
	if (numTriangles)
	{
		m_textureCall.m_numPrimitives = numTriangles;
		m_textureCall.m_numVertices = numTriangles * 3;
		m_textureCall.m_numIndices = numTriangles * 3;
		m_lightMatrix.SetIdentity();
		*(Vector3 *)m_lightMatrix.m[0] = side;
		*(Vector3 *)m_lightMatrix.m[1] = Vector3(-forward.x, -forward.y, -forward.z);
		SetCross(*(Vector3 *)m_lightMatrix.m[2], *(Vector3 *)m_lightMatrix.m[0], *(Vector3 *)m_lightMatrix.m[1]);
		m_lightMatrix.SetPosition(g_shadowCenter);
		*(Vector3 *)m_lightMatrix.m[3] -= *(Vector3 *)m_lightMatrix.m[2] * 10.0f;
	}
}

// FUNCTION: FLATOUT 0x00474ea0
// name: inferred - the ground below the car without a picture of it: finds the size of its box seen from above and the triangles in it
void CarShadow::UpdateSimple()
{
	Vector3 up(0.0f, 1.0f, 0.0f);
	Vector3 side;
	Vector3 forward;
	float x = m_node->m_worldMatrix.m[0][0];
	float z = m_node->m_worldMatrix.m[0][2];
	Vector3 back(m_node->m_worldMatrix.m[2][0], 0.0f, m_node->m_worldMatrix.m[2][2]);
	float square = x * x + z * z;
	if (square > back.x * back.x + back.z * back.z)
	{
		side = Vector3(x, 0.0f, z);
		side *= 1.0f / sqrtf(square);
		SetCross(forward, up, side);
	}
	else
	{
		forward = Vector3(Negate(back.x), Negate(back.y), Negate(back.z));
		Normalize(forward);
		SetCross(side, forward, up);
	}

	Vector3 halfSize;
	halfSize.SetDifference(m_node->m_boxMax, m_node->m_boxMin);
	halfSize *= 0.5f;
	m_halfWidth = fabsf(side.Dot(*(const Vector3 *)m_node->m_worldMatrix.m[0]) * halfSize.x);
	m_halfHeight = fabsf(forward.Dot(*(const Vector3 *)m_node->m_worldMatrix.m[0]) * halfSize.x);
	float width = fabsf(side.Dot(*(const Vector3 *)m_node->m_worldMatrix.m[1]) * halfSize.y);
	if (width > m_halfWidth)
		m_halfWidth = width;
	float height = fabsf(forward.Dot(*(const Vector3 *)m_node->m_worldMatrix.m[1]) * halfSize.y);
	if (height > m_halfHeight)
		m_halfHeight = height;
	width = fabsf(side.Dot(*(const Vector3 *)m_node->m_worldMatrix.m[2]) * halfSize.z);
	if (width > m_halfWidth)
		m_halfWidth = width;
	height = fabsf(forward.Dot(*(const Vector3 *)m_node->m_worldMatrix.m[2]) * halfSize.z);
	if (height > m_halfHeight)
		m_halfHeight = height;

	g_shadowScaleU = side * (1.0f / (m_halfWidth * 2.0f));
	g_shadowScaleV = forward * (1.0f / (m_halfHeight * 2.0f));
	Vector3 center;
	center.SetSum(m_node->m_boxMin, m_node->m_boxMax);
	center *= 0.5f;
	TransformPoint(g_shadowCenter, center, m_node->m_worldMatrix);
	g_shadowFadeScale = 1.0f / 3.0f;
	g_shadowFadeHeight = g_shadowCenter.y - (fabsf(m_node->m_worldMatrix.m[0][1]) * halfSize.x + fabsf(m_node->m_worldMatrix.m[1][1]) * halfSize.y + fabsf(m_node->m_worldMatrix.m[2][1]) * halfSize.z) - 3.0f;

	const Scene *scene = g_scene;
	const TrackCollision *track = scene->m_collision;
	CenterBox box;
	box.m_center.x = g_shadowCenter.x;
	box.m_center.y = g_shadowCenter.y - 5.0f;
	box.m_center.z = g_shadowCenter.z;
	Vector3 size;
	size.x = (fabsf(side.x) + fabsf(forward.x)) * m_halfWidth;
	size.y = 5.0f;
	size.z = (fabsf(side.z) + fabsf(forward.z)) * m_halfHeight;
	size.x += 2.5f;
	size.z += 2.5f;
	box.m_halfSize = size;
	CollisionQuery query;
	const TrackTriangle *triangles[MAX_SHADOW_VERTICES / 3];
	int count = query.FindTriangles(track, NULL, box, triangles, scene->m_surfaces, m_unk38, MAX_SHADOW_VERTICES / 3);
	if (count)
	{
		ShadowVertex *vertex = (ShadowVertex *)m_simpleCall.m_memory;
		int numTriangles = 0;
		for (int i = 0; i < count; i++)
		{
			const TrackVertex *points[3];
			triangles[i]->GetPoints(track->m_vertices, points);
			MakeFadedShadowVertex(*vertex++, points[0]->m_position);
			MakeFadedShadowVertex(*vertex++, points[1]->m_position);
			MakeFadedShadowVertex(*vertex++, points[2]->m_position);
			numTriangles++;
			if (numTriangles >= MAX_SHADOW_VERTICES / 3)
				break;
		}
		if (numTriangles)
		{
			m_simpleCall.m_numPrimitives = numTriangles;
			m_simpleCall.m_numVertices = numTriangles * 3;
			m_simpleCall.m_numIndices = numTriangles * 3;
		}
	}
}

// FUNCTION: FLATOUT 0x00475500
// name: inferred - box around all vertices
void CarShadow::UpdateBounds()
{
	Vector3 low;
	Vector3 high;
	low.Clear();
	high.Clear();
	int i;
	if (m_textureCall.m_numVertices)
	{
		const ShadowVertex *vertex = (const ShadowVertex *)m_textureCall.m_memory;
		low = vertex->m_position;
		high = vertex->m_position;
		vertex++;
		for (i = 1; i < m_textureCall.m_numVertices; i++, vertex++)
		{
			if (vertex->m_position.x < low.x)
				low.x = vertex->m_position.x;
			else if (vertex->m_position.x > high.x)
				high.x = vertex->m_position.x;
			if (vertex->m_position.y < low.y)
				low.y = vertex->m_position.y;
			else if (vertex->m_position.y > high.y)
				high.y = vertex->m_position.y;
			if (vertex->m_position.z < low.z)
				low.z = vertex->m_position.z;
			else if (vertex->m_position.z > high.z)
				high.z = vertex->m_position.z;
		}
	}
	if (m_simpleCall.m_numVertices)
	{
		const ShadowVertex *vertex = (const ShadowVertex *)m_simpleCall.m_memory;
		if (!m_textureCall.m_numVertices)
		{
			low = vertex->m_position;
			high = vertex->m_position;
		}
		for (i = 0; i < m_simpleCall.m_numVertices; i++, vertex++)
		{
			if (vertex->m_position.x < low.x)
				low.x = vertex->m_position.x;
			else if (vertex->m_position.x > high.x)
				high.x = vertex->m_position.x;
			if (vertex->m_position.y < low.y)
				low.y = vertex->m_position.y;
			else if (vertex->m_position.y > high.y)
				high.y = vertex->m_position.y;
			if (vertex->m_position.z < low.z)
				low.z = vertex->m_position.z;
			else if (vertex->m_position.z > high.z)
				high.z = vertex->m_position.z;
		}
	}
	m_bounds.m_min = low;
	m_bounds.m_max = high;
}

// FUNCTION: FLATOUT 0x00475c90
// name: inferred - all parts of a node with the material of the shadow
void DrawShadowNode(ObjectNode *node)
{
	g_displayAdapter->SetWorldMatrix(node->m_worldMatrix);
	Model *model = node->m_lods.m_lods[0].m_model;
	const BoneMatrices &bones = node->m_bones;
	for (unsigned int i = 0; i < model->m_parts.GetCount(); i++)
	{
		DrawCall *part = model->m_parts[i];
		if (bones.m_matrices)
			part->m_bones = &bones;
		g_displayAdapter->Draw(part, 0);
	}
}

// FUNCTION: FLATOUT 0x00475b40
// name: inferred - draws the car and its wheels, seen from the light, into the texture
void CarShadow::DrawTexture()
{
	if (!m_textureCall.m_numVertices)
		return;
	int width = m_material.m_texture->m_width;
	int height = m_material.m_texture->m_height;
	ViewVolume volume;
	volume.m_left = -m_halfWidth;
	volume.m_right = m_halfWidth;
	volume.m_bottom = -m_halfHeight;
	volume.m_top = m_halfHeight;
	volume.m_near = 1.0f;
	volume.m_far = 20.0f;
	volume.m_orthographic = 1;
	g_displayAdapter->Unk84(0);
	g_displayAdapter->SetRenderTarget(m_material.m_texture, NULL, 0, 0, 0);
	Color color;
	color.m_value = 0xFFFFFFFF;
	g_displayAdapter->Clear(color, 1.0f, CLEAR_COLOR);
	g_displayAdapter->SetViewport(1, 1, width - 2, height - 2, -1);
	g_displayAdapter->SetCameraMatrix(m_lightMatrix);
	g_displayAdapter->SetProjection(volume);
	g_displayAdapter->BeginMaterial(&m_textureMaterial);
	g_displayAdapter->BeginPass(0);
	DrawShadowNode(m_node);
	for (int i = 0; i < 4; i++)
	{
		if (m_wheelNodes[i])
			DrawShadowNode(m_wheelNodes[i]);
	}
	g_displayAdapter->EndMaterial();
}
