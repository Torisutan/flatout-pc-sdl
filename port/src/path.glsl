// The picture of the path tracer. So far only the first thing that a ray from the camera hits, with its texture and without light
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler samplers[8];
layout(set = 0, binding = 1) uniform texture2D textures[];
layout(set = 1, binding = 0, rgba8) uniform writeonly image2D picture;

struct Vertex { vec3 place; vec2 uv; uint color; };
struct Material { uint slot, damagedSlot, flags; float cut; };		// MaterialValues in PathWorld.cpp
const uint TWO_SIDES = 1u, MIXED = 2u;						// PathMaterial in pathscene.h, then 4 and 8 for clamped u and v
layout(buffer_reference, scalar) readonly buffer Vertices { Vertex v[]; };
layout(buffer_reference, scalar) readonly buffer Numbers { uint n[]; };
layout(buffer_reference, scalar) readonly buffer Materials { Material m[]; };
struct Picture { vec3 place; vec2 halfSize; vec4 uv; uint material; };		// PathPicture
layout(buffer_reference, scalar) readonly buffer Pictures { Picture p[]; };
struct Thing												// ThingValues in PathWorld.cpp, the first one is the track
{
	mat4x3 place;
	Vertices vertices;
	Numbers indices, triangleMaterials;
	uint firstOpen, firstMaterial;
};
layout(buffer_reference, scalar) readonly buffer Things { Thing t[]; };
struct World												// WorldValues in PathWorld.h
{
	uint64_t tree;
	Things things;
	Materials materials;
	Pictures pictures;
};
struct View { vec3 place, corner, right, down; float near; uvec4 area; };		// ViewValues in PathRenderer.cpp
layout(buffer_reference, scalar) readonly buffer Values		// PathValues in PathRenderer.cpp
{
	World world;
	uvec2 size;
	float time;		// seconds
	uint numViews;
	View views[4];
};
layout(push_constant) uniform Constants { Values values; };

const int SAMPLES = 4;
const float FAR = 100000.0;

uint random;
float ToPart(uint state)
{
	uint word = ((state >> ((state >> 28) + 4u)) ^ state) * 277803737u;
	return float((word >> 22) ^ word) / 4294967296.0;
}
float GetRandom()
{
	random = random * 747796405u + 2891336453u;
	return ToPart(random);
}
// The same for a triangle whenever it is asked for: the card finds them in any order, and that changes from start to start
float GetRandomOf(uint number) { return ToPart((random ^ number * 2654435761u) * 747796405u + 2891336453u); }

struct Triangle
{
	vec3 a, b, c;			// the first corner, and from it to the others
	vec2 uvA, uvB, uvC;
	vec3 normal;			// to the side from which it is seen, twice as long as the triangle is large
	Material material;
};
Triangle GetTriangle(uint thingNumber, uint number)
{
	Thing thing = values.world.things.t[thingNumber];
	Vertex a = thing.vertices.v[thing.indices.n[number * 3]], b = thing.vertices.v[thing.indices.n[number * 3 + 1]], c = thing.vertices.v[thing.indices.n[number * 3 + 2]];
	Triangle found = Triangle(a.place, b.place - a.place, c.place - a.place, a.uv, b.uv - a.uv, c.uv - a.uv, vec3(0.0), values.world.materials.m[thing.firstMaterial + thing.triangleMaterials.n[number]]);
	if (thingNumber != 0u)
	{
		found.a = thing.place * vec4(found.a, 1.0);
		found.b = mat3(thing.place) * found.b;
		found.c = mat3(thing.place) * found.c;
	}
	found.normal = cross(found.b, found.c);
	return found;
}

vec2 GetSlope(Triangle on, vec3 way)
{
	float scale = 1.0 / dot(on.normal, on.normal);
	return on.uvB * dot(cross(way, on.c), on.normal) * scale + on.uvC * dot(cross(on.b, way), on.normal) * scale;
}
// width: of the ray at that place. It lies on the triangle as an ellipse, and that part of the texture is what is seen
vec4 ReadTexture(Triangle on, vec2 at, vec3 direction, float width, uint slot)
{
	vec3 normal = normalize(on.normal);
	float facing = dot(normal, direction);
	vec3 along = direction - normal * facing;
	along = dot(along, along) > 1.0e-8 ? normalize(along) : normalize(on.b);
	vec2 uv = on.uvA + on.uvB * at.x + on.uvC * at.y;
	return textureGrad(sampler2D(textures[nonuniformEXT(slot)], samplers[nonuniformEXT(4u + (on.material.flags >> 2 & 3u))]), uv, GetSlope(on, along * width / max(abs(facing), 0.01)), GetSlope(on, cross(normal, along) * width));
}

// Where a ray goes through a picture, which turns to it. False: it goes past
bool FindPicture(Picture picture, vec3 from, vec3 direction, out float distance, out vec2 uv)
{
	distance = dot(picture.place - from, direction);
	vec3 side = cross(vec3(0.0, 1.0, 0.0), direction);
	side = dot(side, side) > 1.0e-8 ? normalize(side) : vec3(1.0, 0.0, 0.0);
	vec3 offset = from + direction * distance - picture.place;
	vec2 at = vec2(dot(offset, side), -dot(offset, cross(direction, side))) / picture.halfSize;		// -1 to 1
	uv = mix(picture.uv.xy, picture.uv.zw, at * 0.5 + 0.5);
	return all(lessThan(abs(at), vec2(1.0)));
}
vec4 ReadPicture(Picture picture, vec2 uv, float width, uint slot)
{
	vec2 slope = (picture.uv.zw - picture.uv.xy) * 0.5 / picture.halfSize * width;
	return textureGrad(sampler2D(textures[nonuniformEXT(slot)], samplers[0]), uv, vec2(slope.x, 0.0), vec2(0.0, slope.y));
}

uint GetNumber(uint thing, uint geometry, uint primitive) { return primitive + (geometry != 0u ? values.world.things.t[thing].firstOpen : 0u); }

struct Hit { bool isPicture; uint thing, number; vec2 at; float distance; };		// at: in a triangle, or the uv of a picture
const uint OTHERS = 0x80u;
// isExact: asks for each triangle, also for those that stop every ray
bool Follow(vec3 from, vec3 direction, float nearest, float spread, uint seenBy, bool isExact, out Hit hit)
{
	bool isCamera = seenBy != OTHERS;
	rayQueryEXT query;
	rayQueryInitializeEXT(query, accelerationStructureEXT(values.world.tree), isExact ? gl_RayFlagsNoOpaqueEXT : gl_RayFlagsNoneEXT, seenBy, from, nearest, direction, FAR);
	uint pictureNumber = 0u;
	vec2 pictureAt = vec2(0.0);
	while (rayQueryProceedEXT(query))
	{
		if (rayQueryGetIntersectionTypeEXT(query, false) == gl_RayQueryCandidateIntersectionAABBEXT)
		{
			uint number = rayQueryGetIntersectionPrimitiveIndexEXT(query, false);
			Picture picture = values.world.pictures.p[number];
			float distance;
			vec2 uv;
			if (!FindPicture(picture, from, direction, distance, uv) || distance <= nearest || (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT && distance >= rayQueryGetIntersectionTEXT(query, true)))
				continue;
			Material material = values.world.materials.m[picture.material];
			float alpha = ReadPicture(picture, uv, distance * spread, material.slot).a;
			if (alpha > material.cut && alpha > GetRandomOf(number + 0x80000000u))
			{
				rayQueryGenerateIntersectionEXT(query, distance);
				pictureNumber = number;
				pictureAt = uv;
			}
			continue;
		}
		uint thing = rayQueryGetIntersectionInstanceCustomIndexEXT(query, false), number = GetNumber(thing, rayQueryGetIntersectionGeometryIndexEXT(query, false), rayQueryGetIntersectionPrimitiveIndexEXT(query, false));
		Triangle on = GetTriangle(thing, number);
		if (isCamera && (on.material.flags & TWO_SIDES) == 0 && dot(on.normal, direction) > 0.0)
			continue;
		if (on.material.cut < 0.0 && (on.material.flags & MIXED) == 0)
		{
			rayQueryConfirmIntersectionEXT(query);
			continue;
		}
		float alpha = ReadTexture(on, rayQueryGetIntersectionBarycentricsEXT(query, false), direction, rayQueryGetIntersectionTEXT(query, false) * spread, on.material.slot).a;
		// Half of the rays go through what is half there
		if (alpha > on.material.cut && ((on.material.flags & MIXED) == 0 || alpha > GetRandomOf(number + thing * 0x1000000u)))
			rayQueryConfirmIntersectionEXT(query);
	}
	if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT)
		return false;
	if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionGeneratedEXT)
	{
		hit = Hit(true, 0u, pictureNumber, pictureAt, rayQueryGetIntersectionTEXT(query, true));
		return true;
	}
	uint thing = rayQueryGetIntersectionInstanceCustomIndexEXT(query, true);
	hit = Hit(false, thing, GetNumber(thing, rayQueryGetIntersectionGeometryIndexEXT(query, true), rayQueryGetIntersectionPrimitiveIndexEXT(query, true)), rayQueryGetIntersectionBarycentricsEXT(query, true),
		rayQueryGetIntersectionTEXT(query, true));
	return true;
}

// Painted at the corners, mixed between them. Red, green, blue
vec4 GetCornerColor(Hit hit)
{
	Thing thing = values.world.things.t[hit.thing];
	vec3 parts = vec3(1.0 - hit.at.x - hit.at.y, hit.at);
	vec4 color = vec4(0.0);
	for (uint i = 0u; i < 3u; i++)
		color += unpackUnorm4x8(thing.vertices.v[thing.indices.n[hit.number * 3u + i]].color).bgra * parts[i];
	return color;
}

// spread: how much wider the ray gets with each meter. seenBy: the bit of a view for its camera, what has one side is not there from behind then
bool Trace(vec3 from, vec3 direction, float nearest, float spread, uint seenBy, out Hit hit)
{
	if (!Follow(from, direction, nearest, spread, seenBy, false, hit))
		return false;
	if (seenBy == OTHERS || hit.isPicture)
		return true;
	// The card does not know which triangles have one side. Going on behind it is not enough: the front of a sheet of metal lies in the same place as its back
	Triangle on = GetTriangle(hit.thing, hit.number);
	if ((on.material.flags & TWO_SIDES) != 0 || dot(on.normal, direction) <= 0.0)
		return true;
	return Follow(from, direction, nearest, spread, seenBy, true, hit);
}

vec3 ToNumbers(vec3 light) { return mix(light * 12.92, 1.055 * pow(light, vec3(1.0 / 2.4)) - 0.055, greaterThan(light, vec3(0.0031308))); }

vec3 GetLight(uint viewNumber, View view, vec2 at)
{
	vec3 direction = view.corner + view.right * at.x + view.down * at.y;
	float size = length(direction);
	direction /= size;
	Hit hit;
	float spread = length(view.down) / float(view.area.w) / size;
	if (values.world.tree == 0ul || !Trace(view.place, direction, view.near * size, spread, 1u << viewNumber, hit))
		return vec3(0.35, 0.5, 0.7);
	if (hit.isPicture)
	{
		Picture picture = values.world.pictures.p[hit.number];
		return ReadPicture(picture, hit.at, hit.distance * spread, values.world.materials.m[picture.material].slot + 1u).rgb;
	}
	Triangle on = GetTriangle(hit.thing, hit.number);
	vec3 color = ReadTexture(on, hit.at, direction, hit.distance * spread, on.material.slot + 1u).rgb;
	if (on.material.damagedSlot != 0u)
	{
		float damage = GetCornerColor(hit).a;
		if (damage > 0.0)
			color = mix(color, ReadTexture(on, hit.at, direction, hit.distance * spread, on.material.damagedSlot + 1u).rgb, damage);
	}
	return color;
}

void main()
{
	uvec2 pixel = gl_GlobalInvocationID.xy;
	if (any(greaterThanEqual(pixel, values.size)))
		return;
	vec3 light = vec3(0.0);
	for (uint i = 0u; i < values.numViews; i++)
	{
		View view = values.views[i];
		if (any(lessThan(pixel, view.area.xy)) || any(greaterThanEqual(pixel, view.area.xy + view.area.zw)))
			continue;
		random = pixel.x * 1973u + pixel.y * 9277u + 1u;
		GetRandom();
		// As in Direct3D 9, the middle of a pixel is where its number is, not half a pixel further
		for (int j = 0; j < SAMPLES; j++)
			light += GetLight(i, view, (vec2(pixel - view.area.xy) - 0.5 + vec2(GetRandom(), GetRandom())) / vec2(view.area.zw)) / float(SAMPLES);
		break;
	}
	imageStore(picture, ivec2(pixel), vec4(ToNumbers(light), 1.0));
}
