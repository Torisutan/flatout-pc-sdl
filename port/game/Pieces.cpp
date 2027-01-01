// Pieces with physics: what comes off the cars, broken glass and stones from the wheels. They bounce off the track and the cars, stay where they stop and fly up
// again when a car drives over them. Only for the eye, see pieces.h.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "Camera.h"
#include "Car.h"
#include "DebrisParticles.h"
#include "DeviceTexture.h"
#include "DynamicObject.h"
#include "Material.h"
#include "ObjectParts.h"
#include "ParticleSystem.h"
#include "Player.h"
#include "Race.h"
#include "RenderDevice.h"
#include "Setup.h"
#include "TrackCollision.h"
#include "TrackObject.h"
#include "VectorTools.h"
#include "options.h"
#include "pathscene.h"
#include "pieces.h"
#include "shadows.h"

namespace
{

const float GRAVITY = 9.81f;
const float FADE = 1.0f;				// seconds at the end of a life
const float SEEN = 90.0f;				// meters
const int POLISHED = 60;				// as whole paint
const int VERTICES_OF_PIECE = 12;		// four triangles
const int PIECES_AT_ONCE = 80;			// 341 pieces of glass with three vertices are the most that the game puts into the buffer

struct Piece : PhysicalPlace
{
	Vector3 m_axis;						// of the turn, length 1
	Vector3 m_shape;					// half length, width and height
	float m_angle, m_turned, m_spin;	// radians, in the last step, a second
	float m_age, m_life;
	DWORD m_color;
	int m_polish;						// 0 to 255, only for the path tracer
	bool m_rests;
	const RigidBody *m_support;			// what it lies on when that is not the track
	Vector3 m_onSupport;				// its place there, along the axes of the body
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

int GetMost()
{
	static const int most = (int)GetPortOption(OPTION_PIECES);
	return most;
}

void Add(const Vector3 &position, const Vector3 &velocity, const Vector3 &shape, float life, DWORD color, int polish)
{
	unsigned int most = GetMost();
	Piece piece;
	piece.m_position = piece.m_before = position;
	piece.m_velocity = velocity;
	piece.m_sinceHit = piece.m_markTime = piece.m_markX = 0.0f;
	piece.m_axis = RandomDirection();
	piece.m_shape = shape;
	piece.m_angle = RandomIn(0.0f, 6.28f);
	piece.m_turned = 0.0f;
	piece.m_spin = RandomIn(-20.0f, 20.0f);
	piece.m_age = 0.0f;
	piece.m_life = life;
	piece.m_color = color;
	piece.m_polish = polish;
	piece.m_rests = false;
	piece.m_support = NULL;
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

// Only what comes from outside: many particles start within a car. Without the turn of the car, which hardly matters for a kick
bool HitBox(PhysicalPlace &place, const CenterBox &box, const Matrix &matrix, const Vector3 &speed, float time, float bounce, float keep, Vector3 *side = NULL)
{
	const Vector3 middle = *(const Vector3 *)matrix.m[3];
	Vector3 distance = place.m_position - middle, start = place.m_before + speed * time - middle;
	float inside[3], center[3] = { box.m_center.x, box.m_center.y, box.m_center.z }, half[3] = { box.m_halfSize.x, box.m_halfSize.y, box.m_halfSize.z };
	int nearest = 0;
	float least = 1e9f;
	bool wasInside = true;
	for (int i = 0; i < 3; i++)
	{
		inside[i] = distance.Dot(*(const Vector3 *)matrix.m[i]) - center[i];
		float depth = half[i] - fabsf(inside[i]);
		if (depth <= 0.0f)
			return false;
		if (fabsf(start.Dot(*(const Vector3 *)matrix.m[i]) - center[i]) > half[i])
			wasInside = false;
		if (depth < least)
		{
			least = depth;
			nearest = i;
		}
	}
	if (wasInside)
		return false;
	Vector3 normal = *(const Vector3 *)matrix.m[nearest] * (inside[nearest] < 0.0f ? -1.0f : 1.0f);
	place.m_position += normal * (least + 0.005f);
	if (side)
		*side = normal;
	Vector3 relative = place.m_velocity - speed;
	float towards = relative.Dot(normal);
	if (towards < 0.0f)
		place.m_velocity = speed + (relative - normal * (towards * (1.0f + bounce))) * keep;
	place.m_sinceHit = 0.0f;
	return true;
}

// Pylons, tyres, barrels and the like that are close enough to a car. Pieces fly nowhere else
struct NearObject
{
	const RigidBody *m_body;
	float m_reach;		// square of the largest distance at which something can touch it
};
std::vector<NearObject> s_objects;
// Which of them reach into a square of the ground. The squares repeat, so a few are looked at in vain
enum { GRID = 32 };
const float SQUARE = 4.0f;
std::vector<unsigned short> s_grid[GRID][GRID];
int GetSquare(float place) { return (int)floorf(place * (1.0f / SQUARE)); }

void FindObjects()
{
	s_objects.clear();
	for (int cell = 0; cell < GRID * GRID; cell++)
		s_grid[cell / GRID][cell % GRID].clear();
	const TrackObjects *objects = g_scene ? g_scene->m_objects : NULL;
	int numCars = g_race ? g_race->GetNumPlayers() : 0;
	if (!objects || !numCars)
		return;
	static std::vector<Vector3> cars;
	cars.clear();
	for (int i = 0; i < numCars; i++)
	{
		if (const Car *car = g_race->GetPlayer(i)->m_car)
			cars.push_back(*(const Vector3 *)car->m_body.m_matrix.m[3]);
	}
	for (TrackObject **next = objects->m_objects.Begin(); next != objects->m_objects.End(); next++)
	{
		if (next + 4 < objects->m_objects.End())		// thousands that are spread over the memory
		{
			__builtin_prefetch(&next[4]->m_body.m_shape.m_category);
			__builtin_prefetch(next[4]->m_body.m_matrix.m[3]);
		}
		const RigidBody &body = (*next)->m_body;
		if (!body.m_shape.m_category)
			continue;
		for (size_t i = 0; i < cars.size(); i++)
		{
			if ((*(const Vector3 *)body.m_matrix.m[3] - cars[i]).LengthSquared() > 900.0f)
				continue;
			NearObject object;
			object.m_body = &body;
			float reach = body.m_box.m_center.Length() + body.m_box.m_halfSize.Length() + 0.5f;
			object.m_reach = reach * reach;
			s_objects.push_back(object);
			const Vector3 &place = *(const Vector3 *)body.m_matrix.m[3];
			int firstX = GetSquare(place.x - reach), lastX = GetSquare(place.x + reach), firstZ = GetSquare(place.z - reach), lastZ = GetSquare(place.z + reach);
			for (int x = firstX; x <= lastX && x < firstX + GRID; x++)
			{
				for (int z = firstZ; z <= lastZ && z < firstZ + GRID; z++)
					s_grid[x & (GRID - 1)][z & (GRID - 1)].push_back((unsigned short)(s_objects.size() - 1));
			}
			break;
		}
	}
}

const RigidBody *HitObjects(PhysicalPlace &place, float time, float bounce, float keep, Vector3 *side)
{
	if (s_objects.empty() || !(fabsf(place.m_position.x) + fabsf(place.m_position.z) < 100000.0f))
		return NULL;
	const std::vector<unsigned short> &close = s_grid[GetSquare(place.m_position.x) & (GRID - 1)][GetSquare(place.m_position.z) & (GRID - 1)];
	for (unsigned int i = 0; i < close.size(); i++)
	{
		const NearObject &object = s_objects[close[i]];
		const RigidBody &body = *object.m_body;
		if ((place.m_position - *(const Vector3 *)body.m_matrix.m[3]).LengthSquared() > object.m_reach)
			continue;
		if (HitBox(place, body.m_box, body.m_matrix, body.m_speed, time, bounce, keep, side))
			return &body;
	}
	return NULL;
}

// One step with what is in the way
bool Move(PhysicalPlace &place, float time, float bounce, float keep, Vector3 *normal)
{
	place.m_before = place.m_position;
	place.m_sinceHit += time;
	Vector3 way = place.m_velocity * time;
	float length = way.Length();
	if (length < 0.00001f)
		return false;
	Vector3 direction = way * (1.0f / length);
	Ray ray;
	RayHit hit;
	ray.m_unk75 = false;
	ray.m_unk74 = true;
	ray.m_length = length;
	ray.m_unk40 = 1.0f / length;
	if (!s_track->CastRay(ray, place.m_position, NULL, direction, &hit, 8, NULL))
	{
		place.m_position += way;
		return false;
	}
	const TrackVertex *points[3];
	hit.m_triangle->GetPoints(s_track->m_vertices, points);
	SetCross(*normal, points[1]->m_position - points[0]->m_position, points[2]->m_position - points[0]->m_position);
	Normalize(*normal);
	float towards = place.m_velocity.Dot(*normal);
	if (towards > 0.0f)
	{
		*normal = *normal * -1.0f;
		towards = -towards;
	}
	place.m_position += direction * hit.m_distance + *normal * 0.01f;
	place.m_velocity = (place.m_velocity - *normal * towards) * keep - *normal * (towards * bounce);
	place.m_sinceHit = 0.0f;
	return true;
}

void HitCar(Piece &piece, const Car &car, float time)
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
		piece.m_support = NULL;
		return;
	}
	if (HitBox(piece, car.m_startBoxes[0], matrix, speed, time, 0.4f, 0.8f) || HitBox(piece, car.m_startBoxes[1], matrix, speed, time, 0.4f, 0.8f))
		piece.m_rests = false;
}

void Rest(Piece &piece)
{
	piece.m_rests = true;
	piece.m_velocity = Vector3(0.0f, 0.0f, 0.0f);
	piece.m_spin = piece.m_turned = 0.0f;
}

// What lies on something that can be moved goes with it, and falls when that is hit or tips over
void Follow(Piece &piece)
{
	const RigidBody &body = *piece.m_support;
	Vector3 place;
	TransformPoint(place, piece.m_onSupport, body.m_matrix);
	if (body.m_speed.LengthSquared() < 1.0f && (place - piece.m_position).LengthSquared() < 0.01f)
	{
		piece.m_position = place;
		return;
	}
	piece.m_support = NULL;
	piece.m_rests = false;
	piece.m_velocity = body.m_speed.LengthSquared() < 2500.0f ? body.m_speed * RandomIn(0.3f, 0.9f) : Vector3(0.0f, 0.0f, 0.0f);
	piece.m_spin = RandomIn(-15.0f, 15.0f);
}

void Fly(Piece &piece, float time)
{
	piece.m_velocity.y -= GRAVITY * time;
	piece.m_velocity *= 1.0f - 0.25f * time;
	piece.m_turned = piece.m_spin * time;
	piece.m_angle += piece.m_turned;
	Vector3 normal;
	bool hit = Move(piece, time, 0.35f, 0.65f, &normal);
	if (const RigidBody *body = HitObjects(piece, time, 0.35f, 0.65f, &normal))
	{
		piece.m_spin *= 0.6f;
		if (normal.y > 0.6f && (piece.m_velocity - body->m_speed).LengthSquared() < 0.2f && body->m_speed.LengthSquared() < 1.0f)
		{
			Rest(piece);
			piece.m_support = body;
			Vector3 distance = piece.m_position - *(const Vector3 *)body->m_matrix.m[3];
			piece.m_onSupport = Vector3(distance.Dot(*(const Vector3 *)body->m_matrix.m[0]), distance.Dot(*(const Vector3 *)body->m_matrix.m[1]), distance.Dot(*(const Vector3 *)body->m_matrix.m[2]));
		}
		return;
	}
	if (!hit)
		return;
	piece.m_spin *= 0.6f;
	if (normal.y > 0.6f && piece.m_velocity.LengthSquared() < 0.2f)
		Rest(piece);
}

// Bounces off everything, for the particles of the game
bool MoveAmongCars(PhysicalPlace &place, float time, float bounce, float keep)
{
	Vector3 normal;
	bool hit = Move(place, time, bounce, keep, &normal);
	int numCars = g_race ? g_race->GetNumPlayers() : 0;
	for (int i = 0; i < numCars; i++)
	{
		const Car *car = g_race->GetPlayer(i)->m_car;
		if (!car || (place.m_position - *(const Vector3 *)car->m_body.m_matrix.m[3]).LengthSquared() > 16.0f)
			continue;
		for (int j = 0; j < 2; j++)
			hit |= HitBox(place, car->m_startBoxes[j], car->m_body.m_matrix, car->m_body.m_speed, time, bounce, keep);
	}
	hit |= HitObjects(place, time, bounce, keep, NULL) != NULL;
	return hit;
}

// The air behind a fast car takes smoke and dust along and whirls it
void Whirl(PhysicalPlace &place, const Car *own, float time)
{
	int numCars = g_race ? g_race->GetNumPlayers() : 0;
	for (int i = 0; i < numCars; i++)
	{
		const Car *car = g_race->GetPlayer(i)->m_car;
		if (!car || car == own)
			continue;
		const Matrix &matrix = car->m_body.m_matrix;
		Vector3 distance = place.m_position - *(const Vector3 *)matrix.m[3];
		float square = distance.LengthSquared(), speed = car->m_body.m_speed.Length();
		if (square > 25.0f || speed < 3.0f)
			continue;
		float share = (1.0f - sqrtf(square) * 0.2f) * 4.0f * time;
		float side = distance.Dot(*(const Vector3 *)matrix.m[0]) < 0.0f ? -1.0f : 1.0f;
		Vector3 wind = car->m_body.m_speed * 0.5f + *(const Vector3 *)matrix.m[0] * (side * speed * 0.12f);
		wind.y += speed * 0.08f;
		place.m_velocity += (wind - place.m_velocity) * share;
	}
}

// A new particle starts where that of the original is
template <class T> void Begin(T &particle, float time)
{
	PhysicalPlace &place = particle.m_physical;
	if (place.m_markTime == particle.m_time && place.m_markX == particle.m_position.x)
		return;
	place.m_position = particle.m_position;
	place.m_velocity = particle.m_velocity * (1.0f / time);
	place.m_sinceHit = 100.0f;
}
template <class T> void Mark(ParticlePool<T> &pool)
{
	for (int i = 0; i < pool.m_count; i++)
	{
		pool.m_particles[i].m_physical.m_markTime = pool.m_particles[i].m_time;
		pool.m_particles[i].m_physical.m_markX = pool.m_particles[i].m_position.x;
	}
}

void MoveDebris(ParticlePool<DebrisParticle> &pool, float time)
{
	for (int i = 0; i < pool.m_count; i++)
	{
		Begin(pool.m_particles[i], time);
		PhysicalPlace &place = pool.m_particles[i].m_physical;
		place.m_velocity.y -= 7.81f * time;
		MoveAmongCars(place, time, 0.35f, 0.7f);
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

// The colour of a texture at a place, from its largest picture. 0 when it cannot be read
DWORD ReadTexture(const Texture *texture, float u, float v)
{
	const DeviceTexture *image = (const DeviceTexture *)texture;
	if (!image || image->m_unk8 != TEXTURE_2D || !image->m_texture || !image->m_width || !image->m_height)
		return 0;
	unsigned int x = (unsigned int)((u - floorf(u)) * image->m_width), y = (unsigned int)((v - floorf(v)) * image->m_height);
	x = x < image->m_width ? x : image->m_width - 1;
	y = y < image->m_height ? y : image->m_height - 1;
	int blockSize = image->m_format == FORMAT_DXT1 ? 8 : image->m_format >= FORMAT_DXT2 && image->m_format <= FORMAT_DXT5 ? 16 : 0;
	if (!blockSize && image->m_format != FORMAT_A8R8G8B8 && image->m_format != FORMAT_X8R8G8B8)
		return 0;
	D3DLOCKED_RECT locked;
	IDirect3DTexture9 *data = (IDirect3DTexture9 *)image->m_texture;
	if (FAILED(data->LockRect(0, &locked, NULL, D3DLOCK_READONLY)))
		return 0;
	const unsigned char *bytes = (const unsigned char *)locked.pBits + (blockSize ? y / 4 : y) * locked.Pitch;
	int red, green, blue;
	if (blockSize)
	{
		// One of the two colours that the block of 4 x 4 pixels is mixed from. Those of DXT3 and DXT5 come after the alpha
		bytes += x / 4 * blockSize + blockSize - 8 + (Random() < 0.5f ? 0 : 2);
		int color = bytes[0] | bytes[1] << 8;
		red = (color >> 11) * 255 / 31;
		green = (color >> 5 & 63) * 255 / 63;
		blue = (color & 31) * 255 / 31;
	}
	else
	{
		bytes += x * 4;
		blue = bytes[0];
		green = bytes[1];
		red = bytes[2];
	}
	data->UnlockRect(0);
	return 0xFF000000 | red << 16 | green << 8 | blue;
}

// Of the paint next to a place on the body, 0 without. The points that get the dents are in the order of the vertices that are drawn
DWORD GetPaint(const Car *car, const Vector3 &place)
{
	const ObjectPart *nearest = NULL;
	const PartPoint *point = NULL;
	float distance = 1.0f;
	if (!car->m_unk10D8)
		return 0;
	for (ObjectPart **next = car->m_unk10D8->m_parts.Begin(); next != car->m_unk10D8->m_parts.End(); next++)
	{
		const ObjectPart *part = *next;
		if (!part->m_shape->m_material || part->m_shape->m_material->m_unk8C != 5 || !part->m_shape->m_memory)
			continue;
		float before = distance;
		part->FindNearestPoint(place, &point, &distance);
		if (distance < before)
			nearest = part;
	}
	if (!nearest)
		return 0;
	const DrawCall &shape = *nearest->m_shape;
	int offset = shape.m_format & D3DFVF_DIFFUSE ? 28 : 24;
	if ((int)shape.m_vertexSize < offset + 8)
		return 0;
	const float *coordinate = (const float *)(shape.m_memory + (point - nearest->m_points) * shape.m_vertexSize + offset);
	return ReadTexture(shape.m_material->m_texture, coordinate[0], coordinate[1]);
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
	const Vector3 onBody = contact.m_position + car->m_centerOfMass;
	for (int i = 0; i < count; i++)
	{
		Vector3 velocity = speed * RandomIn(0.5f, 0.95f) + RandomDirection() * (RandomIn(0.2f, 0.6f) * strength + 0.5f);
		velocity.y += RandomIn(0.5f, 1.0f + strength * 0.3f);
		float size = Random();
		size = 0.012f + size * size * 0.06f;
		Vector3 shape(size, size * RandomIn(0.4f, 0.9f), size * RandomIn(0.1f, 0.4f));
		// Two of three have paint on them, the others are bare metal and plastic
		DWORD color = Random() < 0.67f ? GetPaint(car, onBody + RandomDirection() * 0.3f) : 0;
		color = color ? Shade(color, RandomIn(0.7f, 1.0f), 1.0f) : GetGrey(RandomIn(0.08f, 0.55f), 1.0f, 1.0f);
		Add(place + RandomDirection() * 0.15f, velocity, shape, RandomIn(15.0f, 40.0f), color, POLISHED);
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
		Add(position, car->m_body.m_speed * RandomIn(0.5f, 0.9f) + RandomDirection() * RandomIn(0.3f, 2.0f), Vector3(size, size, size * 0.3f), RandomIn(15.0f, 40.0f), 0xB0B4C8C8, POLISHED);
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
	Add(position, speed, Vector3(size, size * RandomIn(0.6f, 1.0f), size * RandomIn(0.5f, 0.9f)), RandomIn(4.0f, 10.0f), Shade(color | 0xFF000000, brightness, 1.0f), 0);
}

// Always as many as were there at once, or a few more: so the renderer knows where each corner was in the last picture
static void FillUp(std::vector<PathVertex> &vertices, size_t &most)
{
	const size_t STEP = 64 * VERTICES_OF_PIECE;
	if (vertices.size() > most)
		most = (vertices.size() + STEP - 1) / STEP * STEP;
	if (!vertices.empty())
		vertices.resize(most, PathVertex(vertices[0]));		// triangles without a size
}

void PortTakePieces(std::vector<PathVertex> &pieces, std::vector<PathVertex> &glass)
{
	static size_t mostPieces = 0, mostGlass = 0;
	const ParticleRenderer &particles = g_particleRenderer;
	PathVertex vertex;
	memset(&vertex, 0, sizeof(vertex));
	unsigned int i, j;
	for (i = 0; i < s_pieces.size(); i++)
	{
		// They get smaller at the end, as what is half there would only be noise
		Piece piece = s_pieces[i];
		const float left = piece.m_life - piece.m_age;
		if (left < FADE)
			piece.m_shape *= left > 0.0f ? left / FADE : 0.0f;
		PieceVertex corners[VERTICES_OF_PIECE];
		Write(corners, piece, particles.m_unk24);
		vertex.m_color = (piece.m_color & 0xFFFFFF) | (DWORD)piece.m_polish << 24;
		for (j = 0; j < (unsigned int)VERTICES_OF_PIECE; j++)
		{
			memcpy(vertex.m_place, &corners[j].m_position, sizeof(vertex.m_place));
			pieces.push_back(vertex);
		}
	}
	FillUp(pieces, mostPieces);
	// As DrawGlass
	const bool isPhysical = PortMovesParticles();
	vertex.m_color = 0xB4C8C8 | (DWORD)PathMaterial::SHARD_ALPHA << 24;
	for (i = 0; i < (unsigned int)g_glassPieces.m_count; i++)
	{
		const GlassPiece &piece = g_glassPieces.m_particles[i];
		const float age = (particles.m_numSteps - piece.m_startStep) * particles.m_stepTime + piece.m_startAge + particles.m_stepTime - particles.m_unk20;
		if (age < 0.0f || age >= piece.m_life)
			continue;
		const bool isMoved = isPhysical && piece.m_startStep <= particles.m_numSteps;
		const float half = (isMoved && piece.m_physical.m_markTime < age ? piece.m_physical.m_markTime : age) * 0.5f;
		Quaternion turned = piece.m_rotation;
		const Quaternion &from = piece.m_rotation;
		const Vector3 &speed = piece.m_angleSpeed;
		turned.x += (from.z * speed.y + from.w * speed.x - from.y * speed.z) * half;
		turned.y += (from.x * speed.z + from.w * speed.y - from.z * speed.x) * half;
		turned.z += (from.y * speed.x - from.x * speed.y + from.w * speed.z) * half;
		turned.w -= (from.x * speed.x + from.y * speed.y + from.z * speed.z) * half;
		const float scale = 1.0f / sqrtf(turned.x * turned.x + turned.y * turned.y + turned.z * turned.z + turned.w * turned.w);
		turned.x *= scale;
		turned.y *= scale;
		turned.z *= scale;
		turned.w *= scale;
		Matrix matrix;
		matrix.SetFromQuaternion(turned);
		const Vector3 right = *(const Vector3 *)matrix.m[0] * piece.m_halfWidth, up = *(const Vector3 *)matrix.m[1] * piece.m_halfHeight;
		Vector3 place = piece.m_position + piece.m_velocity * age;
		place.y -= age * age * 4.0f;
		if (isMoved)
			place = piece.m_physical.m_position + (piece.m_physical.m_before - piece.m_physical.m_position) * particles.m_unk24;
		const Vector3 corners[3] = { place + up, place - up + right, place - up - right };
		for (j = 0; j < 3; j++)
		{
			memcpy(vertex.m_place, &corners[j], sizeof(vertex.m_place));
			glass.push_back(vertex);
		}
	}
	FillUp(glass, mostGlass);
}

bool g_drawsPhysical;

bool PortMovesParticles() { return GetMost() > 0; }

void PortMoveParticles(float time)
{
	s_track = g_scene ? g_scene->m_collision : NULL;
	if (!GetMost() || !s_track)
		return;
	FindObjects();
	int i;
	for (ParticleSystem **next = g_particleRenderer.m_unk4.Begin(); next != g_particleRenderer.m_unk4.End(); next++)
	{
		if ((*next)->m_type == 1)
		{
			MoveDebris(((DebrisParticleSystem *)*next)->m_particles, time);
			MoveDebris(((DebrisParticleSystem *)*next)->m_unk64, time);
		}
		else if ((*next)->m_type == 2 || (*next)->m_type == 3)
		{
			bool isWater = (*next)->m_type == 3;
			ParticlePool<SmokeParticle> &pool = isWater ? ((WaterParticleSystem *)*next)->m_particles : ((DirtParticleSystem *)*next)->m_particles;
			for (i = 0; i < pool.m_count; i++)
			{
				SmokeParticle &particle = pool.m_particles[i];
				Begin(particle, time);
				PhysicalPlace &place = particle.m_physical;
				place.m_velocity *= isWater ? 0.975f : g_dirtDamping;
				place.m_velocity.y -= GRAVITY * time * (isWater ? particle.m_weight : 1.0f);
				if (particle.m_time > 0.3f)
					Whirl(place, NULL, time);
				MoveAmongCars(place, time, isWater ? 0.05f : 0.35f, isWater ? 0.5f : 0.7f);
			}
		}
		else if ((*next)->m_type == 4)
		{
			ExhaustParticleSystem *system = (ExhaustParticleSystem *)*next;
			for (i = 0; i < system->m_particles.m_count; i++)
			{
				ExhaustParticle &particle = system->m_particles.m_particles[i];
				Begin(particle, time);
				PhysicalPlace &place = particle.m_physical;
				place.m_velocity = place.m_velocity * 0.9f + (particle.m_targetVelocity * 0.1f + particle.m_drift) * (1.0f / time);
				Whirl(place, system->m_car, time);
				MoveAmongCars(place, time, 0.0f, 0.95f);
			}
		}
		else if ((*next)->m_type == 5)
		{
			ParticlePool<SurfaceParticle> &pool = ((SurfaceParticleSystem *)*next)->m_particles;
			for (i = 0; i < pool.m_count; i++)
			{
				SurfaceParticle &particle = pool.m_particles[i];
				Begin(particle, time);
				PhysicalPlace &place = particle.m_physical;
				place.m_velocity *= particle.m_damping;
				place.m_velocity.y -= GRAVITY * time;
				MoveAmongCars(place, time, 0.35f, 0.7f);
			}
		}
	}
	int step = g_particleRenderer.m_numSteps;
	for (i = 0; i < g_sparks.m_count; i++)
	{
		Spark &spark = g_sparks.m_particles[i];
		PhysicalPlace &place = spark.m_physical;
		if (spark.m_step >= step)
		{
			place.m_position = spark.m_position + spark.m_velocity * spark.m_time;
			place.m_velocity = spark.m_velocity;
			place.m_sinceHit = 100.0f;
		}
		place.m_velocity.y += g_sparkGravity * time;
		MoveAmongCars(place, time, 0.5f, 0.8f);
	}
	for (i = 0; i < g_glassPieces.m_count; i++)
	{
		GlassPiece &piece = g_glassPieces.m_particles[i];
		PhysicalPlace &place = piece.m_physical;
		if (piece.m_startStep >= step)
		{
			place.m_position = piece.m_position + piece.m_velocity * piece.m_startAge;
			place.m_velocity = piece.m_velocity;
			place.m_sinceHit = 100.0f;
			place.m_markTime = 1.0e9f;		// for glass: when it came to rest
		}
		place.m_velocity.y -= 8.0f * time;
		if (MoveAmongCars(place, time, 0.3f, 0.6f) && place.m_velocity.LengthSquared() < 0.2f && place.m_markTime > 1.0e8f)
			place.m_markTime = (step - piece.m_startStep + 1) * time + piece.m_startAge;
	}
}

void PortMarkParticles()
{
	if (!GetMost())
		return;
	for (ParticleSystem **next = g_particleRenderer.m_unk4.Begin(); next != g_particleRenderer.m_unk4.End(); next++)
	{
		switch ((*next)->m_type)
		{
		case 1:
			Mark(((DebrisParticleSystem *)*next)->m_particles);
			Mark(((DebrisParticleSystem *)*next)->m_unk64);
			break;
		case 2:
			Mark(((DirtParticleSystem *)*next)->m_particles);
			break;
		case 3:
			Mark(((WaterParticleSystem *)*next)->m_particles);
			break;
		case 4:
			Mark(((ExhaustParticleSystem *)*next)->m_particles);
			break;
		case 5:
			Mark(((SurfaceParticleSystem *)*next)->m_particles);
			break;
		}
	}
}

Vector3 PortGetWind(const Car *car, float age)
{
	Vector3 wind = car->m_body.m_speed * (-0.15f * age);
	float square = wind.LengthSquared();
	return square > 1.0f ? wind * (1.0f / sqrtf(square)) : wind;
}

void PortMovePieces(float time)
{
	static const TrackCollision *last;
	const TrackCollision *track = g_scene ? g_scene->m_collision : NULL;
	if (track != last)
		s_pieces.clear();
	last = s_track = track;
	if (!track || s_pieces.empty())
		return;
	FindObjects();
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
		if (piece.m_support)
			Follow(piece);
		else if (!piece.m_rests)
			Fly(piece, time);
		for (int j = 0; j < numCars; j++)
		{
			const Car *car = g_race->GetPlayer(j)->m_car;
			if (car)
				HitCar(piece, *car, time);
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
		if (g_drawsShadowMap || (ahead > 0.0f && ahead < SEEN))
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
