// Pieces with physics: what comes off the cars, broken glass and stones from the wheels. They bounce off the track and the cars, stay where they stop and fly up
// again when a car drives over them. Only for the eye, see pieces.h.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "Camera.h"
#include "Car.h"
#include "DynamicObject.h"
#include "Material.h"
#include "ObjectParts.h"
#include "ParticleSystem.h"
#include "Player.h"
#include "Race.h"
#include "RenderDevice.h"
#include "Setup.h"
#include "TrackCollision.h"
#include "VectorTools.h"
#include "options.h"
#include "pieces.h"

namespace
{

const float GRAVITY = 9.81f;
const float FADE = 1.0f;				// seconds at the end of a life
const float SEEN = 90.0f;				// meters
const int VERTICES_OF_PIECE = 12;		// four triangles
const int PIECES_AT_ONCE = 80;			// 341 pieces of glass with three vertices are the most that the game puts into the buffer

struct Piece
{
	Vector3 m_position, m_before;		// now and a step before
	Vector3 m_velocity;					// meters a second
	Vector3 m_axis;						// of the turn, length 1
	Vector3 m_shape;					// half length, width and height
	float m_angle, m_turned, m_spin;	// radians, in the last step, a second
	float m_age, m_life;
	DWORD m_color;
	bool m_rests;
};

std::vector<Piece> s_pieces;
unsigned int s_next;			// the oldest one when all places are taken
const TrackCollision *s_track;
unsigned int s_random = 2463534242u;

float Random()
{
	s_random ^= s_random << 13;
	s_random ^= s_random >> 17;
	s_random ^= s_random << 5;
	return (s_random >> 8) * (1.0f / 16777216.0f);
}
float RandomIn(float from, float to) { return from + (to - from) * Random(); }
Vector3 RandomDirection()
{
	Vector3 direction;
	float square;
	do
	{
		direction = Vector3(RandomIn(-1.0f, 1.0f), RandomIn(-1.0f, 1.0f), RandomIn(-1.0f, 1.0f));
		square = direction.LengthSquared();
	}
	while (square > 1.0f || square < 0.01f);
	return direction * (1.0f / sqrtf(square));
}

int GetMost() { return (int)GetPortOption(OPTION_PIECES); }

void Add(const Vector3 &position, const Vector3 &velocity, const Vector3 &shape, float life, DWORD color)
{
	unsigned int most = GetMost();
	Piece piece;
	piece.m_position = piece.m_before = position;
	piece.m_velocity = velocity;
	piece.m_axis = RandomDirection();
	piece.m_shape = shape;
	piece.m_angle = RandomIn(0.0f, 6.28f);
	piece.m_turned = 0.0f;
	piece.m_spin = RandomIn(-20.0f, 20.0f);
	piece.m_age = 0.0f;
	piece.m_life = life;
	piece.m_color = color;
	piece.m_rests = false;
	if (s_pieces.size() < most)
		s_pieces.push_back(piece);
	else
	{
		s_next = (s_next + 1) % s_pieces.size();
		s_pieces[s_next] = piece;
	}
}

DWORD GetGrey(float brightness, float red, float blue)
{
	return 0xFF000000 | (DWORD)(int)(brightness * red * 255.0f) << 16 | (DWORD)(int)(brightness * 255.0f) << 8 | (DWORD)(int)(brightness * blue * 255.0f);
}

// Without the turn of the car, which hardly matters for a kick
bool HitBox(Piece &piece, const CenterBox &box, const Matrix &matrix, const Vector3 &speed)
{
	Vector3 distance = piece.m_position - *(const Vector3 *)matrix.m[3];
	float inside[3], center[3] = { box.m_center.x, box.m_center.y, box.m_center.z }, half[3] = { box.m_halfSize.x, box.m_halfSize.y, box.m_halfSize.z };
	int nearest = 0;
	float least = 1e9f;
	for (int i = 0; i < 3; i++)
	{
		inside[i] = distance.Dot(*(const Vector3 *)matrix.m[i]) - center[i];
		float depth = half[i] - fabsf(inside[i]);
		if (depth <= 0.0f)
			return false;
		if (depth < least)
		{
			least = depth;
			nearest = i;
		}
	}
	Vector3 normal = *(const Vector3 *)matrix.m[nearest] * (inside[nearest] < 0.0f ? -1.0f : 1.0f);
	piece.m_position += normal * least;
	Vector3 relative = piece.m_velocity - speed;
	float towards = relative.Dot(normal);
	if (towards < 0.0f)
		piece.m_velocity = speed + (relative - normal * (towards * 1.4f)) * 0.8f;
	piece.m_rests = false;
	return true;
}

void HitCar(Piece &piece, const Car &car)
{
	const Matrix &matrix = car.m_body.m_matrix;
	Vector3 distance = piece.m_position - *(const Vector3 *)matrix.m[3];
	if (distance.LengthSquared() > 16.0f)
		return;
	const Vector3 &speed = car.m_body.m_speed;
	if (piece.m_rests)
	{
		// The wheels and the wind under the car
		float square = speed.LengthSquared();
		if (square < 9.0f || fabsf(distance.Dot(*(const Vector3 *)matrix.m[0])) > car.m_startBoxes[0].m_halfSize.x
			|| fabsf(distance.Dot(*(const Vector3 *)matrix.m[2])) > car.m_startBoxes[0].m_halfSize.z || Random() > 0.15f)
			return;
		float strength = sqrtf(square);
		piece.m_velocity = speed * RandomIn(0.1f, 0.4f) + RandomDirection() * (strength * 0.08f);
		piece.m_velocity.y = strength * RandomIn(0.03f, 0.15f);
		piece.m_spin = RandomIn(-25.0f, 25.0f);
		piece.m_rests = false;
		return;
	}
	if (piece.m_age > 0.2f && !HitBox(piece, car.m_startBoxes[0], matrix, speed))
		HitBox(piece, car.m_startBoxes[1], matrix, speed);
}

void Fly(Piece &piece, float time)
{
	piece.m_velocity.y -= GRAVITY * time;
	piece.m_velocity *= 1.0f - 0.25f * time;
	piece.m_turned = piece.m_spin * time;
	piece.m_angle += piece.m_turned;
	Vector3 way = piece.m_velocity * time;
	float length = way.Length();
	if (length < 0.00001f)
		return;
	Vector3 direction = way * (1.0f / length);
	Ray ray;
	RayHit hit;
	ray.m_unk75 = false;
	ray.m_unk74 = true;
	ray.m_length = length;
	ray.m_unk40 = 1.0f / length;
	if (!s_track->CastRay(ray, piece.m_position, NULL, direction, &hit, 8, NULL))
	{
		piece.m_position += way;
		return;
	}
	const TrackVertex *points[3];
	hit.m_triangle->GetPoints(s_track->m_vertices, points);
	Vector3 normal;
	SetCross(normal, points[1]->m_position - points[0]->m_position, points[2]->m_position - points[0]->m_position);
	Normalize(normal);
	float towards = piece.m_velocity.Dot(normal);
	if (towards > 0.0f)
	{
		normal = normal * -1.0f;
		towards = -towards;
	}
	piece.m_position += direction * hit.m_distance + normal * 0.01f;
	Vector3 along = piece.m_velocity - normal * towards;
	piece.m_velocity = along * 0.65f - normal * (towards * 0.35f);
	piece.m_spin *= 0.6f;
	if (normal.y > 0.6f && piece.m_velocity.LengthSquared() < 0.2f)
	{
		piece.m_rests = true;
		piece.m_velocity = Vector3(0.0f, 0.0f, 0.0f);
		piece.m_spin = piece.m_turned = 0.0f;
	}
}

struct PieceVertex
{
	Vector3 m_position;
	DWORD m_color;
};

DWORD Shade(DWORD color, float light, float alpha)
{
	int red = (int)((color >> 16 & 255) * light), green = (int)((color >> 8 & 255) * light), blue = (int)((color & 255) * light);
	return (DWORD)(int)((color >> 24) * alpha) << 24 | (red < 255 ? red : 255) << 16 | (green < 255 ? green : 255) << 8 | (blue < 255 ? blue : 255);
}

void Write(PieceVertex *vertices, const Piece &piece, float back)
{
	// The three directions of the piece, turned around its axis
	float angle = piece.m_angle - piece.m_turned * back, s = sinf(angle), c = cosf(angle);
	const Vector3 &a = piece.m_axis;
	Vector3 x(c + a.x * a.x * (1.0f - c), a.x * a.y * (1.0f - c) + a.z * s, a.x * a.z * (1.0f - c) - a.y * s);
	Vector3 y(a.x * a.y * (1.0f - c) - a.z * s, c + a.y * a.y * (1.0f - c), a.y * a.z * (1.0f - c) + a.x * s);
	Vector3 z;
	SetCross(z, x, y);
	x *= piece.m_shape.x;
	y *= piece.m_shape.y;
	z *= piece.m_shape.z;
	Vector3 place = piece.m_position + (piece.m_before - piece.m_position) * back;
	const Vector3 corners[4] = { place + x + z, place - x * 0.7f + y + z * 0.4f, place - x * 0.8f - y * 0.8f + z * 0.7f, place - z };
	static const int faces[4][3] = { { 0, 1, 2 }, { 0, 3, 1 }, { 1, 3, 2 }, { 2, 3, 0 } };
	float left = piece.m_life - piece.m_age, alpha = left < FADE ? (left > 0.0f ? left / FADE : 0.0f) : 1.0f;
	for (int i = 0; i < 4; i++)
	{
		const Vector3 &p = corners[faces[i][0]], &q = corners[faces[i][1]], &r = corners[faces[i][2]];
		Vector3 normal;
		SetCross(normal, q - p, r - p);
		float square = normal.LengthSquared();
		float light = square > 0.0f ? normal.Dot(g_lightDirection) / sqrtf(square) : 0.0f;
		DWORD color = Shade(piece.m_color, 0.5f + 0.6f * fabsf(light), alpha);
		for (int j = 0; j < 3; j++)
		{
			vertices->m_position = corners[faces[i][j]];
			vertices->m_color = color;
			vertices++;
		}
	}
}

}

void PortThrowPieces(const Car *car, const Contact &contact)
{
	float strength = fabsf(car->m_body.m_inverseMass * contact.m_strength);
	int most = GetMost();
	if (!most || strength < 1.0f)
		return;
	Vector3 place, speed;
	TransformPoint(place, contact.m_position, car->m_body.m_matrix);
	GetSpeedAt(speed, car->m_body, place);
	int count = (int)((strength < 12.0f ? strength : 12.0f) * most * (1.0f / 600.0f) + Random());
	for (int i = 0; i < count; i++)
	{
		Vector3 velocity = speed * RandomIn(0.5f, 0.95f) + RandomDirection() * (RandomIn(0.2f, 0.6f) * strength + 0.5f);
		velocity.y += RandomIn(0.5f, 1.0f + strength * 0.3f);
		float size = Random();
		size = 0.012f + size * size * 0.06f;
		Vector3 shape(size, size * RandomIn(0.4f, 0.9f), size * RandomIn(0.1f, 0.4f));
		Add(place + RandomDirection() * 0.15f, velocity, shape, RandomIn(15.0f, 40.0f), GetGrey(RandomIn(0.08f, 0.55f), 1.0f, 1.0f));
	}
}

void PortThrowGlass(const Car *car, int window)
{
	int most = GetMost();
	if (!most)
		return;
	const CenterBox &cabin = car->m_startBoxes[1];
	for (int i = 0; i < 20 + most / 50; i++)
	{
		Vector3 place(RandomIn(-1.0f, 1.0f), RandomIn(-0.5f, 1.0f), RandomIn(-1.0f, 1.0f));
		(window < 2 ? place.z : place.x) = window == 0 || window == 3 ? 1.0f : -1.0f;
		place = Vector3(place.x * cabin.m_halfSize.x, place.y * cabin.m_halfSize.y, place.z * cabin.m_halfSize.z) + cabin.m_center;
		Vector3 position;
		TransformPoint(position, place, car->m_body.m_matrix);
		float size = RandomIn(0.008f, 0.022f);
		Add(position, car->m_body.m_speed * RandomIn(0.5f, 0.9f) + RandomDirection() * RandomIn(0.3f, 2.0f), Vector3(size, size, size * 0.3f), RandomIn(15.0f, 40.0f), 0xB0B4C8C8);
	}
}

void PortThrowGravel(const Vector3 &position, const Vector3 &velocity, unsigned int color)
{
	int most = GetMost();
	if (!most || Random() > most * (1.0f / 3000.0f))
		return;
	float size = RandomIn(0.006f, 0.022f), brightness = RandomIn(0.5f, 0.9f);
	Vector3 speed = velocity * RandomIn(0.7f, 1.3f) + RandomDirection() * 0.6f;
	speed.y += RandomIn(0.5f, 2.5f);
	Add(position, speed, Vector3(size, size * RandomIn(0.6f, 1.0f), size * RandomIn(0.5f, 0.9f)), RandomIn(4.0f, 10.0f), Shade(color | 0xFF000000, brightness, 1.0f));
}

void PortMovePieces(float time)
{
	const TrackCollision *track = g_scene ? g_scene->m_collision : NULL;
	if (track != s_track)
	{
		s_pieces.clear();
		s_track = track;
	}
	if (!track || s_pieces.empty())
		return;
	int numCars = g_race ? g_race->GetNumPlayers() : 0;
	for (unsigned int i = 0; i < s_pieces.size();)
	{
		Piece &piece = s_pieces[i];
		piece.m_age += time;
		if (piece.m_age >= piece.m_life || piece.m_position.y < -1000.0f)
		{
			piece = s_pieces.back();
			s_pieces.pop_back();
			continue;
		}
		piece.m_before = piece.m_position;
		if (!piece.m_rests)
			Fly(piece, time);
		for (int j = 0; j < numCars; j++)
		{
			const Car *car = g_race->GetPlayer(j)->m_car;
			if (car)
				HitCar(piece, *car);
		}
		i++;
	}
}

void PortDrawPieces(const CameraView *view, float back)
{
	if (s_pieces.empty())
		return;
	static Material material;
	static DrawCall call;
	material.m_texture = NULL;
	material.m_flags = 1;
	material.m_unk14 = 1;
	material.m_unk18 = 0;
	material.m_shader = g_renderDevice->GetShader(16);
	call.m_material = &material;
	call.m_format = D3DFVF_XYZ | D3DFVF_DIFFUSE;
	call.m_vertexSize = sizeof(PieceVertex);
	call.m_primitiveType = D3DPT_TRIANGLELIST;
	call.m_vertexBuffer = g_displayAdapter->GetDynamicVertexBuffer(call.m_format, call.m_vertexSize);
	call.m_indexBuffer = NULL;
	g_displayAdapter->BeginMaterial(&material);
	g_displayAdapter->BeginPass(0);
	const Matrix &matrix = view->m_worldMatrix;
	const Vector3 &eye = *(const Vector3 *)matrix.m[3], &forward = *(const Vector3 *)matrix.m[2];
	PieceVertex vertices[PIECES_AT_ONCE * VERTICES_OF_PIECE];
	int count = 0;
	for (unsigned int i = 0; i < s_pieces.size(); i++)
	{
		Vector3 distance = s_pieces[i].m_position - eye;
		float ahead = distance.Dot(forward);
		if (ahead > 0.0f && ahead < SEEN)
			Write(&vertices[count++ * VERTICES_OF_PIECE], s_pieces[i], back);
		if (!count || (count < PIECES_AT_ONCE && i + 1 < s_pieces.size()))
			continue;
		void *target = call.m_vertexBuffer->Lock(count * VERTICES_OF_PIECE * sizeof(PieceVertex));
		if (target)
		{
			memcpy(target, vertices, count * VERTICES_OF_PIECE * sizeof(PieceVertex));
			call.m_numVertices = count * VERTICES_OF_PIECE;
			call.m_numPrimitives = count * VERTICES_OF_PIECE / 3;
			call.m_numIndices = 0;
			call.m_firstVertex = call.m_vertexBuffer->m_firstVertex;
			call.m_unk20 = 0;
			call.m_vertexBuffer->Unlock();
			g_displayAdapter->Draw(&call, 0);
		}
		count = 0;
	}
	g_displayAdapter->EndMaterial();
}
