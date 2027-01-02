// The picture of the path tracer in passes. The first one collects light, MEASURE finds how bright it is all together and DEVELOP makes numbers for the screen of it.
// As soon as something moves, LIVE stands in for the first one: a single path for each pixel, mixed with the light that the last pictures had there, FILTER takes the noise out of that, and SMOOTH the steps out of edges. SHOW draws what it keeps for that as colours (FLATOUT_SEE)
// Rays from the camera go on from thing to thing until they find the sky, and each thing asks for the sun. Things are dull, and some have a shine over that
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler samplers[8];
layout(set = 0, binding = 1) uniform texture2D textures[];
layout(set = 1, binding = 0, rgba8) uniform writeonly image2D picture;
layout(set = 1, binding = 1, rgba32f) uniform image2D collected;		// light and the number of rays, as long as nothing moves
// What the camera sees in each pixel of the drawn picture, from LIVE. Before: the same of the last picture
layout(set = 1, binding = 2, r32f) uniform image2D seenFar;			// how far away, 0: the sky
layout(set = 1, binding = 3, r32f) uniform readonly image2D seenFarBefore;
layout(set = 1, binding = 4, rgba16f) uniform image2D seenNormal;		// on an octahedron, roughness, and what it is: 0 the track, 1 a thing, 2 leaves, 3 the sky
layout(set = 1, binding = 5, rgba16f) uniform readonly image2D seenNormalBefore;
// Light of many pictures and of how many. Matte light is without the colour of the thing, mirrored light without how much it mirrors
layout(set = 1, binding = 6, rgba16f) uniform image2D matteLight;
layout(set = 1, binding = 7, rgba16f) uniform readonly image2D matteLightBefore;
layout(set = 1, binding = 8, rgba16f) uniform image2D mirroredLight;
layout(set = 1, binding = 9, rgba16f) uniform readonly image2D mirroredLightBefore;
// The whole light of many pictures, through the middle of each pixel. a: how many
layout(set = 1, binding = 10, rgba16f) uniform writeonly image2D smoothLight;
layout(set = 1, binding = 11, rgba16f) uniform readonly image2D smoothLightBefore;
layout(set = 1, binding = 12, r16f) uniform image2D nowLight;		// how bright the matte light of this picture alone is
layout(set = 1, binding = 13, rgba16f) uniform image2D seenMotion;		// by how many pixels it was elsewhere in the last picture, how far away it was then, and whether that was in the view
layout(set = 1, binding = 14, rgba8) uniform image2D seenColor;		// as numbers for the screen. a: how much of the sun gets to the air in front of it, of every second one: AIR
layout(set = 1, binding = 15, rgba8) uniform image2D seenMirrored;		// how much is mirrored in this direction, the same. a: how wide the soft edge of the shadow is, 1 are 16 pixels
// Between the passes of FILTER, in turns, the first one then holds the whole light for SMOOTH. a: how much the matte light still jumps (variance), and how much of the sun is there, -1 for what faces away from it
layout(set = 1, binding = 16, rgba16f) uniform image2D matteOne;
layout(set = 1, binding = 17, rgba16f) uniform image2D mirroredOne;
layout(set = 1, binding = 18, rgba16f) uniform image2D matteOther;
layout(set = 1, binding = 19, rgba16f) uniform image2D mirroredOther;
layout(set = 1, binding = 20, rgba16f) uniform image2D glowLight;		// of what shines itself. It has no noise, so it goes past the filter
layout(set = 1, binding = 21, rgba32ui) uniform uimage2D seenWires;		// for FENCES: the thing of the fence in front and 1 more, its triangle, and the light there as half floats

struct Vertex { vec3 place; vec2 uv; uint normal, color; };
struct Material { uint slot, damagedSlot, flags; float cut; uint mapSlot; float roughness, reflectance, metal; };		// WorldMaterial in PathWorld.h
const uint TWO_SIDES = 1u, MIXED = 2u, LEAVES = 16u, GROUND = 32u, MAP_NORMALS = 64u, MAP_ROUGHNESS = 128u, PAINT = 256u, GLASS = 512u, SHINES = 1024u, WATER = 2048u, COLORED = 4096u, MARK = 8192u, ICE = 16384u, WIRES = 262144u;		// PathMaterial in pathscene.h, and 4 and 8 for clamped u and v. MAP: PathWorld.cpp
layout(buffer_reference, scalar) readonly buffer Vertices { Vertex v[]; };
layout(buffer_reference, scalar) readonly buffer Numbers { uint n[]; };
layout(buffer_reference, scalar) readonly buffer Materials { Material m[]; };
struct Picture { vec3 place; vec2 halfSize; vec4 uv; uint material; };		// PathPicture
layout(buffer_reference, scalar) readonly buffer Pictures { Picture p[]; };
layout(buffer_reference, scalar) readonly buffer Ground { vec4 sky; vec4 sun[]; };		// GroundValues in PathWorld.h
const int GROUND_SIZE = 64;
struct Thing												// ThingValues in PathWorld.cpp, the first one is the track
{
	mat4x3 place;
	Vertices vertices;
	Numbers indices, triangleMaterials;
	uint firstOpen, firstMaterial;
	mat4x3 placeBefore;			// in the last picture
	Vertices verticesBefore;	// or 0
	vec4 dirt[3];				// up and forward of its car, both with a distance, then how much mud and snow and how much of the mud is sand: dirt.h
};
layout(buffer_reference, scalar) readonly buffer Things { Thing t[]; };
struct Lamp { vec3 place; float reach; vec3 direction; float cone; vec3 color; float size, housing; };		// PathLamp in pathscene.h
layout(buffer_reference, scalar) readonly buffer Lamps { Lamp l[]; };
struct Glow { vec3 place, right, up, direction, color; vec4 uv; float least, sharpness; uint flags, slot; };		// WorldGlow in PathWorld.h, PathGlow in pathscene.h
layout(buffer_reference, scalar) readonly buffer Glows { Glow g[]; };
layout(buffer_reference, scalar) writeonly buffer LitGlows { Glow g[]; };
struct World												// WorldValues in PathWorld.h
{
	uint64_t tree;
	Things things;
	Materials materials;
	Pictures pictures;
	Ground ground;
	Lamps lamps;
	Glows glows;
	uint64_t glowTree;		// of the glows alone
	Glows litGlows;			// from SMOKE, for all other passes
	uint numLamps, numGlows, hasSmoke, unused;		// an even number of them: C++ fills up to 8 bytes, GLSL does not, and all behind it would be read from the wrong place
};
struct Sky													// SkyValues in PathWorld.h, PathSky in pathscene.h
{
	vec3 toSun, sunColor;
	float sunIntensity, domeAmbient;
	vec3 gradient[64];
	float cloudAltitude, cloudVolume, cloudSlope, cloudSize, cloudTiling, cloudAmbient, cloudWind;
	float horizonRadius, horizonBottom, horizonHeight;
	float rain;				// 0: none, else seconds that go on
	vec4 puddles;			// how far the pattern is moved, how much of it lies in a meter, how high the water stands
	float haze;				// 1: beams of the sun in the air
	vec4 waves[2];
	vec3 waterColor;
	uint clouds[2], horizon;
	vec3 sunLight;			// of something white that faces it
	float skyLight, exposure;
};
struct View { vec3 place, corner, right, down; float near; uvec4 area, drawn; };		// ViewValues in PathRenderer.cpp
layout(buffer_reference, scalar) readonly buffer Values		// PathValues in PathRenderer.cpp
{
	World world;
	Sky sky;
	uvec2 size, drawnSize;		// of the picture, and of what LIVE and FILTER draw, from which SMOOTH makes the picture
	float time;		// seconds
	uint numViews;
	View views[4], viewsBefore[4];
	uint hasBefore;
	vec2 jitter, jitterBefore;		// where in the pixels the rays go through, from the middle, and where they did in the last picture
};
layout(buffer_reference, scalar) buffer Eyes { float bright[4]; };		// for each view, the logarithm to 2 of how bright a picture they are used to
layout(push_constant) uniform Constants { Values values; Eyes eyes; uint pass; float share; uint show, chance; };		// PassConstants in PathRenderer.cpp. pass: how many went into collected already, or which one of FILTER. share: how much of the new picture the eyes get used to. chance: another number for each picture

#if defined(LIVE) || defined(AIR) || defined(FILTER) || defined(SHOW)
#define AREA drawn
#define SIZE drawnSize
#else
#define AREA area
#define SIZE size
#endif
#if !defined(FILTER) && !defined(SMOOTH) && !defined(SHOW) && !defined(MEASURE) && !defined(DEVELOP)
#define FOLLOWS			// rays
#endif

const int SAMPLES = 4;
const int BOUNCES = 2;
const float FAR = 100000.0, PI = 3.14159265;
const vec3 BRIGHTNESS = vec3(0.2126, 0.7152, 0.0722);
// The old light has both in one number of 16 bits: how many pictures are in it, and behind the point how much of the sun got there
float PackPictures(float count, float lit) { return count < 1.0 ? 0.0 : count + clamp(lit, 0.0, 1.0) * 0.9; }
float UnpackLit(float packed) { return clamp(fract(packed) / 0.9, 0.0, 1.0); }
const float SKY_COLOR = 0.5;		// how much of its colour the light of the sky keeps, as the eye gets used to it
const float THROUGH = 1.7;			// leaves let nearly as much light through as their picture says that they give back
float GetSunSize() { return values.sky.rain > 0.0 ? 0.03 : 0.0012; }		// half of it as an angle, for the edges of shadows. The real one has 0.0047, but then the shadows of leaves are only spots. Clouds make it wide
const float MOST_SHINE = 40.0;		// of the sun. White anyway, and more would only be noise
const float LAMP_GLASS = 4.0;		// how bright the glass of a lamp is that is on, in the numbers of a picture that is as bright as it should be
const float SHARD_ALPHA = 31.0 / 255.0;		// PathMaterial, how dirty flying glass is
const float SHARP = 0.11;			// what is less rough shows the lamps as a mirror does, all else only their shine
const float SUN_DISC = 0.006;		// half of it as an angle, as it is seen

uint random;
float ToPart(uint state)
{
	uint word = ((state >> ((state >> 28) + 4u)) ^ state) * 277803737u;
	return float((word >> 22) ^ word) / 4294967296.0;
}
// So that pixels beside each other and passes after each other have nothing in common
void StartRandom(uvec2 pixel)
{
	random = 0u;
	uint numbers[3] = uint[3](pixel.x, pixel.y, chance);
	for (int i = 0; i < 3; i++)
	{
		uint state = (random + numbers[i]) * 747796405u + 2891336453u, word = ((state >> ((state >> 28) + 4u)) ^ state) * 277803737u;
		random = (word >> 22) ^ word;
	}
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

// A picture is two triangles, and its sets turn in other ways: WriteLeaf and BuildPictures in PathWorld.cpp
const uint PICTURES = 2u;		// of the geometries in a tree, after what has no holes and what has some
vec2 GetPictureAt(Picture picture, uint triangle, vec2 at) { return mix(picture.uv.xy, picture.uv.zw, (triangle & 1u) == 0u ? vec2(at.x + at.y, at.y) : vec2(at.x, at.x + at.y)); }
// The one that turns to a ray most
uint GetLeafSet(vec3 direction)
{
	vec3 sun = values.sky.toSun, side = dot(sun.xz, sun.xz) > 1.0e-8 ? normalize(vec3(sun.z, 0.0, -sun.x)) : vec3(1.0, 0.0, 0.0);
	vec3 parts = abs(vec3(dot(direction, sun), dot(direction, side), dot(direction, cross(sun, side))));
	return parts.x >= max(parts.y, parts.z) ? 0x10u : parts.y >= parts.z ? 0x20u : 0x40u;
}
vec4 ReadPicture(Picture picture, vec2 uv, float width, uint slot)
{
	vec2 slope = (picture.uv.zw - picture.uv.xy) * 0.5 / picture.halfSize * width;
	return textureGrad(sampler2D(textures[nonuniformEXT(slot)], samplers[0]), uv, vec2(slope.x, 0.0), vec2(0.0, slope.y));
}

// PackNormal in PathScene.cpp. That of the triangle when it has none, and always to the side of that
vec3 GetNormal(Thing thing, uint thingNumber, uint corner, vec3 flatNormal)
{
	uint bits = thing.vertices.v[corner].normal;
	if (bits == 0u)
		return flatNormal;
	vec2 at = unpackUnorm2x16(bits) * 2.0 - 1.0;
	vec3 normal = vec3(at, 1.0 - abs(at.x) - abs(at.y));
	if (normal.z < 0.0)
		normal.xy = (1.0 - abs(at.yx)) * mix(vec2(1.0), vec2(-1.0), lessThan(at, vec2(0.0)));
	if (thingNumber != 0u)
		normal = mat3(thing.place) * normal;
	normal = normalize(normal);
	float same = dot(normal, flatNormal);
	return abs(same) < 0.25 ? flatNormal : same < 0.0 ? -normal : normal;		// in a dent they may have nothing to do with each other
}

// How much of the light a pane mirrors, both of its sides together. The rest goes through
float GetPane(Triangle on, uint thingNumber, uint number, vec2 at, vec3 direction)
{
	Thing thing = values.world.things.t[thingNumber];
	vec3 parts = vec3(1.0 - at.x - at.y, at), flatNormal = normalize(on.normal), sum = vec3(0.0);
	for (uint i = 0u; i < 3u; i++)
		sum += GetNormal(thing, thingNumber, thing.indices.n[number * 3u + i], flatNormal) * parts[i];
	float one = 0.04 + 0.96 * pow(1.0 - min(abs(dot(normalize(sum), direction)), 1.0), 5.0);
	return 2.0 * one / (1.0 + one);
}

uint GetNumber(uint thing, uint geometry, uint primitive) { return primitive + (geometry != 0u ? values.world.things.t[thing].firstOpen : 0u); }

struct Hit { bool isPicture; uint thing, number; vec2 at; float distance; };		// at: in a triangle, or the uv of a picture
bool keepsPanes = false;		// for the camera of LIVE: rays go through clean panes, and nearestPane is the first one
Hit nearestPane, nearestShard;	// shard: of glass that flies
Hit nearestWires;				// of a fence, for the same camera
const uint OTHERS = 0x80u, TURNS = 1u, STREAK = 2u, PARTICLE = 4u, COVERS = 8u, ROUND = 16u;		// the last five of PathGlow
float farthest = FAR;			// Follow looks no further
bool keepsWater = false;		// for cameras: rays go through water too, and nearestWater is where. Beyond farthest: there was none
Hit nearestWater;
Hit nearestMark;				// of tyres on the ground, for cameras too, only they find them
const uint NO_PICTURE = ~0u;
const float SHARP_HOLES = 0.05;		// of the holes in leaves for cameras: chance decides whether a ray goes through, so the mean is right without soft edges
#ifdef FOLLOWS
rayQueryEXT query;				// one for all: on an RX 9060 XT a second one in the shader costs 1 to 1.6 ms
// flags: gl_RayFlagsNoOpaqueEXT asks for each triangle, also for those that stop every ray. leftOut: the picture that the ray comes from
bool Follow(vec3 from, vec3 direction, float nearest, float spread, uint seenBy, uint flags, uint leftOut, out Hit hit)
{
	bool isCamera = seenBy != OTHERS;
	rayQueryInitializeEXT(query, accelerationStructureEXT(values.world.tree), flags, isCamera ? seenBy : seenBy | GetLeafSet(direction), from, nearest, direction, farthest);
	while (rayQueryProceedEXT(query))
	{
		if (rayQueryGetIntersectionGeometryIndexEXT(query, false) == PICTURES)
		{
			uint triangle = rayQueryGetIntersectionPrimitiveIndexEXT(query, false), number = triangle >> 1;
			if (number == leftOut)
				continue;
			Picture picture = values.world.pictures.p[number];
			Material material = values.world.materials.m[picture.material];
			float alpha = ReadPicture(picture, GetPictureAt(picture, triangle, rayQueryGetIntersectionBarycentricsEXT(query, false)), rayQueryGetIntersectionTEXT(query, false) * (isCamera ? spread * SHARP_HOLES : spread), material.slot).a;
			if (alpha > material.cut && alpha > GetRandomOf(number + 0x80000000u))
				rayQueryConfirmIntersectionEXT(query);
			continue;
		}
		uint thing = rayQueryGetIntersectionInstanceCustomIndexEXT(query, false), number = GetNumber(thing, rayQueryGetIntersectionGeometryIndexEXT(query, false), rayQueryGetIntersectionPrimitiveIndexEXT(query, false));
		Triangle on = GetTriangle(thing, number);
		if (isCamera && (on.material.flags & TWO_SIDES) == 0 && dot(on.normal, direction) > 0.0)
			continue;
		// Whoever looks from above finds the water, and then asks what is under it. Light gets out of it and to what is in it
		if ((on.material.flags & WATER) != 0u)
		{
			if (direction.y < 0.0)
			{
				if (!keepsWater)
					rayQueryConfirmIntersectionEXT(query);
				else if (rayQueryGetIntersectionTEXT(query, false) < nearestWater.distance)
					nearestWater = Hit(false, thing, number, rayQueryGetIntersectionBarycentricsEXT(query, false), rayQueryGetIntersectionTEXT(query, false));
			}
			continue;
		}
		if ((on.material.flags & MARK) != 0u)
		{
			if (rayQueryGetIntersectionTEXT(query, false) < nearestMark.distance)
				nearestMark = Hit(false, thing, number, rayQueryGetIntersectionBarycentricsEXT(query, false), rayQueryGetIntersectionTEXT(query, false));
			continue;
		}
		if (on.material.cut < 0.0 && (on.material.flags & MIXED) == 0)
		{
			rayQueryConfirmIntersectionEXT(query);
			continue;
		}
		float alpha = (on.material.flags & COLORED) != 0u ? SHARD_ALPHA : ReadTexture(on, rayQueryGetIntersectionBarycentricsEXT(query, false), direction, rayQueryGetIntersectionTEXT(query, false) * (isCamera ? spread * SHARP_HOLES : spread), on.material.slot).a;
		if (keepsPanes && (on.material.flags & WIRES) != 0u)
		{
			if (rayQueryGetIntersectionTEXT(query, false) < nearestWires.distance)
				nearestWires = Hit(false, thing, number, rayQueryGetIntersectionBarycentricsEXT(query, false), rayQueryGetIntersectionTEXT(query, false));
			continue;
		}
		if (keepsPanes && (on.material.flags & GLASS) != 0u)
		{
			if ((on.material.flags & COLORED) != 0u)
			{
				if (rayQueryGetIntersectionTEXT(query, false) < nearestShard.distance)
					nearestShard = Hit(false, thing, number, rayQueryGetIntersectionBarycentricsEXT(query, false), rayQueryGetIntersectionTEXT(query, false));
				continue;
			}
			if (alpha > 0.97)
				rayQueryConfirmIntersectionEXT(query);
			else if (rayQueryGetIntersectionTEXT(query, false) < nearestPane.distance)
				nearestPane = Hit(false, thing, number, rayQueryGetIntersectionBarycentricsEXT(query, false), rayQueryGetIntersectionTEXT(query, false));
			continue;
		}
		if (keepsWater && (on.material.flags & (GLASS | COLORED)) == GLASS && rayQueryGetIntersectionTEXT(query, false) < nearestPane.distance)		// for the drops on it
			nearestPane = Hit(false, thing, number, rayQueryGetIntersectionBarycentricsEXT(query, false), rayQueryGetIntersectionTEXT(query, false));
		if ((on.material.flags & GLASS) != 0u)
			alpha += (1.0 - alpha) * GetPane(on, thing, number, rayQueryGetIntersectionBarycentricsEXT(query, false), direction);
		// Half of the rays go through what is half there
		if (alpha > on.material.cut && ((on.material.flags & MIXED) == 0 || alpha > GetRandomOf(number + thing * 0x1000000u)))
			rayQueryConfirmIntersectionEXT(query);
	}
	if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT)
		return false;
	uint thing = rayQueryGetIntersectionInstanceCustomIndexEXT(query, true);
	if (rayQueryGetIntersectionGeometryIndexEXT(query, true) == PICTURES)
	{
		uint triangle = rayQueryGetIntersectionPrimitiveIndexEXT(query, true);
		hit = Hit(true, 0u, triangle >> 1, GetPictureAt(values.world.pictures.p[triangle >> 1], triangle, rayQueryGetIntersectionBarycentricsEXT(query, true)), rayQueryGetIntersectionTEXT(query, true));
		return true;
	}
	hit = Hit(false, thing, GetNumber(thing, rayQueryGetIntersectionGeometryIndexEXT(query, true), rayQueryGetIntersectionPrimitiveIndexEXT(query, true)), rayQueryGetIntersectionBarycentricsEXT(query, true),
		rayQueryGetIntersectionTEXT(query, true));
	return true;
}
#endif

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

// What the painters gave the ground, without their sun and their sky
vec3 GetGroundColor(Hit hit, Triangle on, float width)
{
	Thing thing = values.world.things.t[hit.thing];
	vec2 at[3];
	for (uint i = 0u; i < 3u; i++)
		at[i] = unpackUnorm2x16(thing.vertices.v[thing.indices.n[hit.number * 3u + i]].color);
	at[1] -= at[0];
	at[2] -= at[0];
	vec2 uv = at[0] + at[1] * hit.at.x + at[2] * hit.at.y;
	float size = width * sqrt(abs(at[1].x * at[2].y - at[1].y * at[2].x) / length(on.normal));
	vec4 painted = textureGrad(sampler2D(textures[nonuniformEXT(on.material.damagedSlot)], samplers[7]), uv, vec2(size, 0.0), vec2(0.0, size));
	Ground ground = values.world.ground;
	vec2 cell = clamp(uv * float(GROUND_SIZE) - 0.5, vec2(0.0), vec2(float(GROUND_SIZE) - 1.001)), part = fract(cell);
	int first = int(cell.y) * GROUND_SIZE + int(cell.x);
	vec3 sun = mix(mix(ground.sun[first].rgb, ground.sun[first + 1].rgb, part.x), mix(ground.sun[first + GROUND_SIZE].rgb, ground.sun[first + GROUND_SIZE + 1].rgb, part.x), part.y);
	return painted.rgb / ((1.0 + sun * painted.a) * ground.sky.rgb);
}

#ifdef FOLLOWS
// For cameras. spread: how much wider the ray gets with each meter. seenBy: the bit of a view, what has one side is not there from behind then
bool Trace(vec3 from, vec3 direction, float nearest, float spread, uint seenBy, out Hit hit)
{
	if (!Follow(from, direction, nearest, spread, seenBy, gl_RayFlagsNoneEXT, NO_PICTURE, hit))
		return false;
	if (hit.isPicture)
		return true;
	// The card does not know which triangles have one side. Going on behind it is not enough: the front of a sheet of metal lies in the same place as its back
	Triangle on = GetTriangle(hit.thing, hit.number);
	if ((on.material.flags & TWO_SIDES) != 0 || dot(on.normal, direction) <= 0.0)
		return true;
	return Follow(from, direction, nearest, spread, seenBy, gl_RayFlagsNoOpaqueEXT, NO_PICTURE, hit);
}
#endif

vec3 ToNumbers(vec3 light) { return mix(light * 12.92, 1.055 * pow(light, vec3(1.0 / 2.4)) - 0.055, greaterThan(light, vec3(0.0031308))); }

vec3 ToLight(vec3 number) { return mix(number / 12.92, pow((number + 0.055) / 1.055, vec3(2.4)), greaterThan(number, vec3(0.04045))); }
// As film: more between dark and bright around the grey in the middle, then softly to white, where strong colours lose some of themselves. The same as in glow.glsl
vec3 ToFilm(vec3 light)
{
	const float GREY = 0.18, CONTRAST = 1.12, SOFT = 0.55;
	light = GREY * pow(light / GREY, vec3(CONTRAST));
	float most = max(max(light.x, light.y), light.z);
	light = mix(light, vec3(dot(light, vec3(0.2126, 0.7152, 0.0722))), clamp((most - 1.0) * 0.15, 0.0, 0.6));
	return mix(light, SOFT + (1.0 - SOFT) * (1.0 - exp((SOFT - light) / (1.0 - SOFT))), greaterThan(light, vec3(SOFT)));
}

// What SkyDome draws, without the sun. from: of the camera, as the clouds move against it. width: of the ray as an angle
vec3 GetSky(vec3 from, vec3 direction, float width)
{
	Sky sky = values.sky;
	float at = clamp(1.0 - direction.y, 0.0, 1.0) * 63.0;
	uint first = min(uint(at), 62u);
	float toSun = max(dot(direction, sky.toSun), 0.0), level = length(direction.xz);
	vec3 color = min(mix(sky.gradient[first], sky.gradient[first + 1u], at - float(first)) * (toSun * toSun * toSun * sky.sunIntensity * 0.5 + sky.domeAmbient), vec3(1.0));
	for (uint i = 0u; i < 2u && sky.cloudSize > 0.0; i++)
	{
		float sinks = direction.y + level * sky.cloudSlope;
		if (sinks <= 0.0)
			continue;
		float distance = (sky.cloudAltitude + (i == 0u ? sky.cloudVolume : 0.0)) / sinks;
		float fade = clamp(3.0 - 3.0 * distance * level / sky.cloudSize, 0.0, 1.0);
		if (fade <= 0.0)
			continue;
		float scale = sky.cloudTiling / sky.cloudSize, power = toSun * toSun * toSun * toSun;
		vec2 uv = (direction.xz * distance * 0.5 + sky.cloudSize * 0.5 + from.xz) * scale + vec2(sky.cloudWind, 0.0);
		float size = distance * width * scale * 0.5;
		vec4 cloud = textureGrad(sampler2D(textures[nonuniformEXT(sky.clouds[i])], samplers[0]), uv, vec2(size, 0.0), vec2(0.0, size));
		float light = i == 0u ? sky.cloudAmbient * 0.5 : min((sky.sunIntensity * power + sky.cloudAmbient) * 0.5, 1.0);
		float alpha = i == 0u ? fade : min(power * 2.0 + 0.5, 1.0) * fade;
		color = mix(color, min(cloud.rgb * light * 2.0, vec3(1.0)), min(cloud.a * alpha * 2.0, 1.0));
	}
	if (sky.rain > 0.0)
	{
		// One grey ceiling, a little brighter where the clouds were
		float grey = dot(color, vec3(0.299, 0.587, 0.114));
		color = mix(color, mix(0.48, grey, 0.3) * vec3(0.96, 1.0, 1.04), 0.95);
	}
	if (sky.horizonHeight > 0.0 && level > 0.0)
	{
		// Four strips of the texture, one below the other, go around. Under them the lowest line goes on
		float height = (direction.y / level * sky.horizonRadius - sky.horizonBottom) / sky.horizonHeight;
		if (height < 1.0)
		{
			float around = fract(atan(direction.z, direction.x) / (2.0 * PI)) * 4.0;
			vec2 uv = vec2(fract(around) * (255.0 / 256.0) + 1.0 / 512.0, floor(around) * 0.25 + 1.0 / 512.0 + (1.0 - max(height, 0.0)) * (0.25 - 1.0 / 256.0));
			vec4 land = textureGrad(sampler2D(textures[nonuniformEXT(sky.horizon)], samplers[0]), uv, vec2(width * 2.0 / PI, 0.0), vec2(0.0, width * sky.horizonRadius / sky.horizonHeight * 0.25));
			land.rgb = sky.rain > 0.0 ? mix(land.rgb, color * 0.8, 0.5) : land.rgb;		// far away behind much of it
			color = mix(color, land.rgb, land.a);
		}
	}
	return ToLight(color);
}

// From around the z axis to around another one
vec3 Turn(vec3 around, vec3 direction)
{
	float side = around.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (side + around.z), b = around.x * around.y * a;
	return vec3(1.0 + side * around.x * around.x * a, side * b, -side * around.x) * direction.x + vec3(b, side + around.y * around.y * a, -around.y) * direction.y + around * direction.z;
}
// All the same likely. cosine: of the half angle, -1 is every direction
vec3 GetInCone(vec3 around, float cosine)
{
	float z = 1.0 - GetRandom() * (1.0 - cosine), angle = GetRandom() * 2.0 * PI;
	return Turn(around, vec3(vec2(cos(angle), sin(angle)) * sqrt(max(1.0 - z * z, 0.0)), z));
}

// ---- Shine: GGX. The normals of the small facets that can be seen are taken as often as they are seen (Dupuy and Benyoub, "Sampling Visible GGX Normals with Spherical Caps") ----
float GetHidden(float up, float a) { return (sqrt(1.0 + a * a * (1.0 / (up * up) - 1.0)) - 1.0) * 0.5; }		// lambda of Smith
vec3 GetMirrored(vec3 straight, float rough, float cosine) { return straight + (max(vec3(1.0 - rough), straight) - straight) * pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0); }
// How much of the light from there is seen, with the cosine. All directions from around the z axis
vec3 GetShine(vec3 view, vec3 toLight, float rough, vec3 straight)
{
	if (toLight.z <= 0.0)
		return vec3(0.0);
	vec3 between = normalize(view + toLight);
	float a = rough * rough, spread = between.z * between.z * (a * a - 1.0) + 1.0;
	return GetMirrored(straight, rough, dot(view, between)) * (a * a / (PI * spread * spread * 4.0 * view.z * (1.0 + GetHidden(view.z, a) + GetHidden(toLight.z, a))));
}
// A direction in which the light goes on, and how much of it
vec3 GetShineRay(vec3 view, float rough, vec3 straight, out vec3 part)
{
	float a = rough * rough, angle = GetRandom() * 2.0 * PI;
	vec3 stretched = normalize(vec3(a * view.xy, view.z));
	float z = (1.0 - GetRandom()) * (1.0 + stretched.z) - stretched.z;
	vec3 facet = vec3(vec2(cos(angle), sin(angle)) * sqrt(clamp(1.0 - z * z, 0.0, 1.0)), z) + stretched;
	facet = normalize(vec3(a * facet.xy, max(facet.z, 1.0e-6)));
	vec3 direction = reflect(-view, facet);
	direction.z = max(direction.z, 1.0e-4);		// a few would go into the thing
	part = GetMirrored(straight, rough, dot(view, facet)) * ((1.0 + GetHidden(view.z, a)) / (1.0 + GetHidden(view.z, a) + GetHidden(direction.z, a)));
	return normalize(direction);
}

// The painters made whole paint a quarter polished, chrome more, and rust, rubber and the inside not at all
void AddPaint(inout vec3 color, float polished, out float rough, out vec3 mirrored)
{
	float most = max(max(color.x, color.y), color.z), least = min(min(color.x, color.y), color.z);
	float grey = 1.0 - smoothstep(0.35, 0.65, (most - least) / max(most, 0.001));
	float chrome = smoothstep(0.42, 0.7, polished) * grey, coat = smoothstep(0.02, 0.2, polished);
	rough = mix(mix(0.75, 0.13, coat), 0.18, chrome);
	mirrored = mix(vec3(0.04), mix(color, vec3(0.6), 0.5), chrome);
	color *= 1.0 - chrome;
}

// ---- Water ----
const float WATER_REFLECTANCE = 0.02, WATER_ROUGH = 0.06, WAVES = 0.35, CLEAR = 1.6, SHORE = 0.04, WAVE_SPREAD = 0.015;		// how steep the waves are, then meters: a way through water after which a third of the light is left, and how deep it is where it begins to mirror. The last one: a pixel has waves of many slopes in it, so what they mirror is that wide
// Two pictures of waves that move over each other. width: of the ray at that place
vec3 GetWaves(vec3 place, vec3 direction, float width, uint slot)
{
	vec2 along = dot(direction.xz, direction.xz) > 1.0e-8 ? normalize(direction.xz) : vec2(1.0, 0.0), across = vec2(-along.y, along.x) * width, sum = vec2(0.0);
	along *= width / max(abs(direction.y), 0.01);
	for (int i = 0; i < 2; i++)
	{
		vec4 waves = values.sky.waves[i];
		sum += textureGrad(sampler2D(textures[nonuniformEXT(slot)], samplers[0]), place.xz * waves.xy + waves.zw, along * waves.xy, across * waves.xy).xy;
	}
	sum = (sum - 1.0) * WAVES;
	return normalize(vec3(sum.x, 1.0, sum.y));
}
// How much of what is seen the water mirrors, and how much comes from what lies under it. The rest is its own colour. way: through the water, as if light went on straight
void GetWaterParts(vec3 normal, vec3 direction, float way, out float mirror, out float through)
{
	float deep = way * abs(direction.y), bent = sqrt(1.0 - (1.0 - direction.y * direction.y) / (1.33 * 1.33));		// it goes down steeper than it looks
	mirror = GetMirrored(vec3(WATER_REFLECTANCE), WATER_ROUGH, max(-dot(normal, direction), 0.0)).x * clamp(deep / SHORE, 0.0, 1.0);
	through = (1.0 - mirror) * exp(-(deep / bent + deep) / CLEAR);		// and before that the light came down to there
}

struct Surface
{
	vec3 place, normal, flatNormal, color;		// normals: to the side of the ray, that of the triangle and that of the round thing that it belongs to. color: how much of the light goes on
	uint picture;					// or NO_PICTURE
	bool isLeaves;
	float rough;
	vec3 mirrored;					// how much of the light when it comes straight, 0 for what has no shine
	vec3 glow;						// light that it makes itself
};
Surface GetSurface(Hit hit, vec3 from, vec3 direction, float width)
{
	Surface found = Surface(from + direction * hit.distance, -direction, -direction, vec3(0.0), NO_PICTURE, true, 1.0, vec3(0.0), vec3(0.0));
	if (hit.isPicture)
	{
		Picture picture = values.world.pictures.p[hit.number];
		found.color = ReadPicture(picture, hit.at, width, values.world.materials.m[picture.material].slot + 1u).rgb * THROUGH;
		found.picture = hit.number;
	}
	else
	{
		Triangle on = GetTriangle(hit.thing, hit.number);
		vec4 seen = ReadTexture(on, hit.at, direction, width, on.material.slot + 1u);
		bool isGround = (on.material.flags & GROUND) != 0u;
		if (isGround && on.material.damagedSlot != 0u)
			seen.rgb *= ToLight(GetGroundColor(hit, on, width));
		bool isColored = (on.material.flags & COLORED) != 0u;
		vec4 painted = isColored || (on.material.damagedSlot != 0u && !isGround) ? GetCornerColor(hit) : vec4(0.0);
		float damage = isColored ? 0.0 : painted.a;
		if (isColored)
			seen = vec4(ToLight(painted.rgb), painted.a);
		if (damage > 0.0)
		{
			// The scratches first, where both differ most
			vec4 damaged = ReadTexture(on, hit.at, direction, width, on.material.damagedSlot + 1u);
			damage = clamp(damage + (distance(sqrt(damaged.rgb), sqrt(seen.rgb)) - 0.25) * 6.0 * damage * (1.0 - damage), 0.0, 1.0);
			seen = mix(seen, damaged, damage);
		}
		found.flatNormal = normalize(on.normal) * (dot(on.normal, direction) > 0.0 ? -1.0 : 1.0);
		// From the triangle itself, and not from the ray: that is closer to it far away
		vec3 way = on.b * hit.at.x + on.c * hit.at.y;		// from the first corner
		found.place = on.a + way;
		// Rays start where the round thing would be, or its shadow on itself gets the edges of the triangles (Hanika, "Hacking the Shadow Terminator")
		Thing thing = values.world.things.t[hit.thing];
		vec3 parts = vec3(1.0 - hit.at.x - hit.at.y, hit.at), corners[3] = vec3[3](vec3(0.0), on.b, on.c), sum = vec3(0.0);
		for (uint i = 0u; i < 3u; i++)
		{
			vec3 normal = GetNormal(thing, hit.thing, thing.indices.n[hit.number * 3u + i], found.flatNormal);
			sum += normal * parts[i];
			found.place -= normal * min(dot(way - corners[i], normal), 0.0) * parts[i];
		}
		found.normal = normalize(sum);
		found.isLeaves = (on.material.flags & LEAVES) != 0u;
		found.color = min(seen.rgb * (found.isLeaves ? THROUGH : 1.0), vec3(0.9));
		if ((on.material.flags & SHINES) != 0u)
			found.glow = found.color * (LAMP_GLASS / values.sky.exposure);
		if ((on.material.flags & PAINT) != 0u)
			AddPaint(found.color, seen.a, found.rough, found.mirrored);
		else if ((on.material.flags & GLASS) != 0u)
		{
			// The ray did not go through, so it was either the dirt or the pane
			float pane = (1.0 - seen.a) * GetPane(on, hit.thing, hit.number, hit.at, direction);
			if (keepsPanes)
			{
				found.rough = 0.1;
				found.mirrored = vec3(0.04);
			}
			else if (GetRandom() * (seen.a + pane) >= seen.a)
			{
				found.color = vec3(0.0);
				found.rough = 0.1;
				found.mirrored = vec3(1.0);
			}
		}
		else if ((on.material.flags & WATER) != 0u)
		{
			// The camera adds the waves (GetWaves): here they cost 0.6 to 1 ms, as this is at many places in the shader
			found.color = ToLight(values.sky.waterColor);
			found.rough = WATER_ROUGH;
			found.mirrored = vec3(WATER_REFLECTANCE);
		}
		else if (on.material.reflectance > 0.0)
		{
			found.rough = on.material.roughness;
			found.mirrored = mix(vec3(on.material.reflectance), found.color, on.material.metal);
			found.color *= 1.0 - on.material.metal;
		}
		if (on.material.mapSlot != 0u)
		{
			vec3 map = ReadTexture(on, hit.at, direction, width, on.material.mapSlot).rgb;
			if ((on.material.flags & MAP_ROUGHNESS) != 0u)
				found.rough = max(map.z, 0.08);
			if ((on.material.flags & MAP_NORMALS) != 0u)
			{
				// Where u and v rise, along the thing
				vec3 right = on.b * on.uvC.y - on.c * on.uvB.y, down = on.c * on.uvB.x - on.b * on.uvC.x;
				float side = on.uvB.x * on.uvC.y - on.uvC.x * on.uvB.y < 0.0 ? -1.0 : 1.0;
				right -= found.normal * dot(right, found.normal);
				down -= found.normal * dot(down, found.normal);
				vec2 tilt = (map.xy * 255.0 - 128.0) / 127.0;
				found.normal = normalize(found.normal * sqrt(max(1.0 - dot(tilt, tilt), 0.01)) + side * (right * (tilt.x / max(length(right), 1.0e-12)) - down * (tilt.y / max(length(down), 1.0e-12))));
			}
		}
	}
	found.color = min(found.color, vec3(0.9));
	vec3 size = abs(found.place);
	found.place += found.flatNormal * (0.001 + max(max(size.x, size.y), size.z) * 4.0e-7);
	return found;
}

// ---- Relief: what the camera sees is as deep as its texture looks, as GetBumps in surfaces.glsl has it. Only there, on all rays it would cost too much ----
const float RELIEFS[8] = float[8](0.0, 0.01, 0.02, 0.04, 0.08, -0.02, 0.015, 0.0);		// g_reliefs in Materials.cpp
const int RELIEF_STEPS = 10;
const float RELIEF_END = 100.0;
float GetHeight(Triangle on, vec2 uv, float level) { return dot(textureLod(sampler2D(textures[nonuniformEXT(on.material.slot)], samplers[nonuniformEXT(4u + (on.material.flags >> 2 & 3u))]), uv, level).rgb, vec3(0.299, 0.587, 0.114)); }
// The surface that a ray of the camera hits. width: of the ray there
Surface GetDeepSurface(Hit hit, vec3 from, vec3 direction, float width)
{
	float deep = 0.0, near = clamp(2.0 - 2.0 * hit.distance / RELIEF_END, 0.0, 1.0);
	Triangle on;
	if (!hit.isPicture && near > 0.0)
	{
		on = GetTriangle(hit.thing, hit.number);
		deep = RELIEFS[on.material.flags >> 15 & 7u];
	}
	float turned = deep == 0.0 ? 0.0 : on.uvB.x * on.uvC.y - on.uvC.x * on.uvB.y;
	if (abs(turned) < 1.0e-12)
		return GetSurface(hit, from, direction, width);
	vec3 normal = normalize(on.normal);
	normal *= dot(normal, direction) > 0.0 ? -1.0 : 1.0;
	float slant = -dot(direction, normal), most = abs(deep), strong = deep < 0.0 ? -3.0 : deep == RELIEFS[6] ? 6.0 : 3.0;		// tyres are nearly black
	vec2 uv = on.uvA + on.uvB * hit.at.x + on.uvC * hit.at.y, points = vec2(textureSize(sampler2D(textures[nonuniformEXT(on.material.slot)], samplers[0]), 0));
	vec3 right = normalize(on.b), down = cross(normal, right);
	vec2 alongRight = GetSlope(on, right), alongDown = GetSlope(on, down), way = GetSlope(on, (-direction - normal * slant) * (most / max(slant, 0.2)));
	float wide = max(length(alongRight * points), length(alongDown * points)) * width;		// points of the texture in a pixel
	float level = max(log2(max(wide, 1.0e-6)) + 0.5, log2(points.x) - ((on.material.flags & GROUND) != 0u ? 6.5 : 7.5)), middle = GetHeight(on, uv, level + 5.0);
	float high = 0.0, last = 1.0, lastOver = 1.0;
	for (int i = 0; i < RELIEF_STEPS; i++)
	{
		float now = 1.0 - (float(i) + 0.5) / float(RELIEF_STEPS), over = now - clamp(0.5 + (GetHeight(on, uv + way * (now - 0.5), level) - middle) * strong, 0.0, 1.0);
		if (over <= 0.0)
		{
			high = mix(now, last, clamp(-over / max(lastOver - over, 1.0e-4), 0.0, 1.0));
			break;
		}
		last = now;
		lastOver = over;
	}
	vec2 moved = way * ((high - 0.5) * near), beside = exp2(level) / points, there = uv + moved;
	vec2 lumps = vec2(GetHeight(on, there + vec2(beside.x, 0.0), level) - GetHeight(on, there - vec2(beside.x, 0.0), level), GetHeight(on, there + vec2(0.0, beside.y), level) - GetHeight(on, there - vec2(0.0, beside.y), level));
	lumps *= strong * most * 0.5 * near / beside;
	// The same place on the triangle, but the picture and the normals from where the ray comes to. The place stays, or the light of the last picture would not be found
	vec2 shift = vec2(moved.x * on.uvC.y - on.uvC.x * moved.y, on.uvB.x * moved.y - moved.x * on.uvB.y) / turned;
	hit.at += shift;
	Surface found = GetSurface(hit, from, direction, width);
	found.place -= on.b * shift.x + on.c * shift.y;
	vec3 tilt = (right * (alongRight.x * lumps.x + alongRight.y * lumps.y) + down * (alongDown.x * lumps.x + alongDown.y * lumps.y)) * 0.6;
	found.normal = normalize(found.normal - tilt);
	found.color *= deep < 0.0 ? 1.0 : 1.0 + (high - 0.5) * (strong > 3.0 ? 1.0 : 0.4) * near;
	return found;
}

// ---- Ice: that of the game is nearly all frozen lakes. Whoever looks sees into it, but there is nothing under it in the tracks ----
const int ICE_LAYERS = 5;
const float ICE_DEEP = 0.45, ICE_CLEAR = 0.3, ICE_BENDS = 1.0 / 1.31;		// meters: the lowest layer, and after how much ice a third of the light is left
vec2 GetIceCorner(vec2 cell)
{
	uvec2 n = uvec2(ivec2(cell)) * uvec2(1597334677u, 3812015801u);
	uint hash = (n.x ^ n.y) * 1597334677u;
	return vec2(hash >> 16u, hash & 0xFFFFu) / 65535.0;
}
// Cracks run where two of the points around are as far away as each other. 0 to 1, wide: of the ray there, in meters: finer than that they are only a shade
float GetCrack(vec2 place, float size, float thick, float wide)
{
	place /= size;
	vec2 cell = floor(place);
	float nearest = 9.0, second = 9.0;
	for (int i = 0; i < 9; i++)
	{
		vec2 other = cell + vec2(i % 3, i / 3) - 1.0, way = other + GetIceCorner(other) - place;
		float far = dot(way, way);
		second = far < nearest ? nearest : min(second, far);
		nearest = min(nearest, far);
	}
	float edge = (sqrt(second) - sqrt(nearest)) * size * 0.5, seen = max(thick, wide);
	return clamp(1.0 - edge / seen, 0.0, 1.0) * thick / seen;
}
// spread: how much wider the ray gets with each meter
void AddIce(inout Surface on, Hit hit, vec3 direction, float spread)
{
	Triangle ice = GetTriangle(hit.thing, hit.number);
	if ((ice.material.flags & ICE) == 0u || direction.y > -0.001)
		return;
	const vec3 DEEP = vec3(0.012, 0.05, 0.062), MILK = vec3(0.5, 0.72, 0.78);
	float width = hit.distance * spread;
	// The painters made it white all over: the brightest of it is frost and scratches, and the rest is clear
	float frost = smoothstep(0.7, 0.92, dot(ReadTexture(ice, hit.at, direction, width, ice.material.slot + 1u).rgb, BRIGHTNESS));
	vec3 inside = refract(direction, vec3(0.0, 1.0, 0.0), ICE_BENDS);
	vec2 way = inside.xz / -inside.y, uv = ice.uvA + ice.uvB * hit.at.x + ice.uvC * hit.at.y;
	float through = 1.0, milk = 0.0, longer = 1.0 / -inside.y, last = 0.0, wide = width / max(-direction.y, 0.05);
	vec2 slope = GetSlope(ice, vec3(wide, 0.0, 0.0));
	for (int i = 0; i < ICE_LAYERS; i++)
	{
		float deep = ICE_DEEP * float(i * i + 1) / float((ICE_LAYERS - 1) * (ICE_LAYERS - 1) + 1);
		vec2 place = on.place.xz + way * deep;
		through *= exp((last - deep) * longer / ICE_CLEAR);
		last = deep;
		// Clouds of small bubbles are the same picture once more, larger. They bend the cracks as well
		float cloud = dot(textureGrad(sampler2D(textures[nonuniformEXT(ice.material.slot + 1u)], samplers[4]), (uv + GetSlope(ice, vec3(way.x * deep, 0.0, way.y * deep))) * 0.43 + float(i) * 0.37, slope, slope.yx).rgb, BRIGHTNESS);
		place += (cloud - 0.74) * 0.6;
		float crack = max(GetCrack(place, 2.7, 0.012, wide), GetCrack(place + 31.0, 0.9, 0.004, wide) * 0.7);
		milk += through * (1.0 - milk) * clamp(crack * 0.55 + smoothstep(0.74, 0.95, cloud) * 0.3, 0.0, 1.0);
	}
	on.color = mix(mix(DEEP, MILK, milk), on.color, 0.12 + 0.88 * frost);
	on.rough = mix(0.08, 0.7, frost);
	on.mirrored = mix(vec3(0.018), vec3(0.01), frost);		// frost is dull as snow
	// It froze in slight waves, which break the sun in it into streaks. Far away they are finer than the pixels
	vec2 place = on.place.xz, bent = sin(place * vec2(1.3, 1.9) + 2.1 * sin(place.yx * vec2(0.83, 0.61))) + 0.7 * sin(place.yx * vec2(4.7, 3.9) + 1.7 * sin(place * 2.3));
	on.normal = normalize(mix(on.flatNormal, on.normal, 0.3 + 0.7 * frost) + vec3(bent.x, 0.0, bent.y) * (0.035 / (1.0 + wide * 4.0)));
}

// ---- The air: a little haze where the sun gets to it, seen towards the sun (as air.glsl), and what is far away fades in the rain ----
const float AIR_REACH = 100.0, AIR_HIGH = 30.0, AIR_MUCH = 0.35, AIR_FORWARD = 0.65, AIR_SIDEWAYS = 0.03, RAIN_FAR = 450.0;		// meters. The haze gets thinner above the camera
// Air that is in the sun all the way is as clear as before, or everything would be behind a veil. So shade counts more than it should. With two single answers the mean of many pictures is the same
float GetDeeper(float one, float other) { return one * mix(other, 1.0, 0.3); }
// inAir: how much of the way is in the sun, after GetDeeper
vec3 AddAir(vec3 light, vec3 direction, float far, float inAir)
{
	if (values.sky.rain > 0.0 && far > 0.0)
		light = mix(ToLight(vec3(0.5, 0.52, 0.54)), light, exp(-far / RAIN_FAR));
	if (values.sky.haze == 0.0)
		return light;
	float towards = dot(direction, values.sky.toSun), phase = pow((1.0 - AIR_FORWARD) * (1.0 - AIR_FORWARD) / (1.0 + AIR_FORWARD * AIR_FORWARD - 2.0 * AIR_FORWARD * towards), 1.5) + AIR_SIDEWAYS;
	float haze = 1.0 - exp(-inAir * (far > 0.0 ? min(far / AIR_REACH, 1.0) : 1.0) * phase * AIR_MUCH);
	return mix(light, values.sky.sunLight, haze);
}

// ---- Rain: a film of water on all that lies flat, puddles in the ground, and rings around the drops in both. As in surfaces.glsl ----
const float WET_DARK = 0.5, PUDDLE_DARK = 0.32, FILM_ROUGH = 0.38, RING_CELL = 0.4, RING_END = 16.0, RING_TIME = 0.7;		// how dark: as light
float GetPart(ivec2 cell, uint number) { return float(((uint(cell.x) * 1597334677u ^ uint(cell.y) * 3812015801u ^ number * 2912667907u) * 1597334677u) >> 16u) / 65535.0; }
float GetSpots(vec2 at)
{
	ivec2 cell = ivec2(floor(at));
	vec2 part = fract(at);
	part *= part * (3.0 - 2.0 * part);
	return mix(mix(GetPart(cell, 7u), GetPart(cell + ivec2(1, 0), 7u), part.x), mix(GetPart(cell + ivec2(0, 1), 7u), GetPart(cell + ivec2(1, 1), 7u), part.x), part.y);
}
void AddRain(inout Surface on, Hit hit)
{
	if (values.sky.rain == 0.0 || on.isLeaves || hit.isPicture || on.flatNormal.y < 0.3)
		return;
	Triangle under = GetTriangle(hit.thing, hit.number);
	if ((under.material.flags & (PAINT | GLASS | WATER)) != 0u)
		return;
	float wet = smoothstep(0.3, 0.8, on.flatNormal.y), puddle = 0.0;
	vec2 place = on.place.xz, tilt = vec2(0.0);
	if ((under.material.flags & GROUND) != 0u)		// the lower places fill first, they are the dark ones
	{
		vec2 at = place * values.sky.puddles.z + values.sky.puddles.xy;
		puddle = smoothstep(0.58, 0.64, values.sky.puddles.w + (GetSpots(at * 0.04 + 80.0) - 0.5) * 0.16 + GetSpots(mat2(0.8, 0.6, -0.6, 0.8) * at * 0.3) * 0.65 + GetSpots(mat2(0.6, -0.8, 0.8, 0.6) * at + 40.0) * 0.35 + (0.45 - sqrt(dot(on.color, BRIGHTNESS))) * 0.2) * smoothstep(0.95, 0.99, on.flatNormal.y);
	}
	float near = clamp(2.0 - 2.0 * hit.distance / RING_END, 0.0, 1.0);
	for (uint i = 0u; i < 3u && near > 0.0; i++)
	{
		vec2 at = place / RING_CELL + float(i) * vec2(0.37, 0.61);
		ivec2 cell = ivec2(floor(at));
		float time = values.sky.rain / RING_TIME + GetPart(cell, i), age = fract(time);
		uint drop = uint(time) * 3u + i;		// each one at another place
		vec2 away = (fract(at) - 0.3 - 0.4 * vec2(GetPart(cell, drop + 20u), GetPart(cell, drop + 150000u))) * RING_CELL;
		float far = length(away), off = far - age * RING_CELL * 0.3;
		tilt += away / max(far, 0.001) * (sin(off * 140.0) * exp(-abs(off) * 50.0) * (1.0 - age));
	}
	tilt *= near * mix(0.1, 0.35, puddle);
	on.color *= mix(1.0, mix(WET_DARK, PUDDLE_DARK, puddle), wet);
	on.normal = normalize(mix(on.normal, on.flatNormal, max(puddle, 0.4 * wet)) + vec3(tilt.x, 0.0, tilt.y));
	on.rough = mix(on.rough, mix(min(on.rough, FILM_ROUGH), 0.05, puddle), wet);
	on.mirrored = max(on.mirrored, vec3(WATER_REFLECTANCE * wet));
}

// ---- Mud, snow and drops on the cars, as in surfaces.glsl ----
float GetLump(uvec3 cell)
{
	uint x = cell.x * 1597334677u ^ cell.y * 3812015801u ^ cell.z * 2798796415u;
	x = (x ^ (x >> 15u)) * 2246822519u;
	return float((x ^ (x >> 13u)) & 0xffffu) / 65535.0;
}
float GetLumps(vec3 at)
{
	uvec3 low = uvec3(ivec3(floor(at)));
	vec3 part = fract(at);
	part *= part * (3.0 - 2.0 * part);
	vec4 near = vec4(GetLump(low), GetLump(low + uvec3(1u, 0u, 0u)), GetLump(low + uvec3(0u, 1u, 0u)), GetLump(low + uvec3(1u, 1u, 0u)));
	low.z += 1u;
	vec4 sides = mix(near, vec4(GetLump(low), GetLump(low + uvec3(1u, 0u, 0u)), GetLump(low + uvec3(0u, 1u, 0u)), GetLump(low + uvec3(1u, 1u, 0u))), part.z);
	vec2 rows = mix(sides.xy, sides.zw, part.y);
	return mix(rows.x, rows.y, part.x);
}
// size: of a pixel there
void AddDirt(inout Surface on, vec4 dirt[3], float size)
{
	vec3 up = dirt[0].xyz, forward = dirt[1].xyz, right = cross(up, forward);
	vec3 at = vec3(dot(right, on.place) - dirt[2].w * 4096.0, dot(up, on.place) - dirt[0].w * 4096.0, dot(forward, on.place) - dirt[1].w * 4096.0);
	// Thrown up from the ground, and the air behind the car carries it to the back
	float low = 1.0 - smoothstep(0.1, 1.0, at.y) + 0.35 * max(-dot(on.normal, forward), 0.0) - 0.25 * max(dot(on.normal, up), 0.0);
	// It turns with a wheel, all around the same
	bool isWheel = dirt[2].z < -0.25;
	float sand = isWheel ? -2.0 * dirt[2].z - 1.0 : dirt[2].z;
	low = isWheel ? 0.8 + 0.5 * length(at.yz) : low;
	vec2 much = dirt[2].xy, start = 1.45 - sqrt(much) * 0.66;
	if (low * 0.6 + 1.0 < min(start.x, start.y) - 0.22)		// clean whatever the lumps are
		return;
	// Each layer is turned, else the cells show as a grid. What is finer than a pixel goes to its mean
	const mat3 turned = mat3(0.36, 0.48, -0.8, -0.8, 0.6, 0.0, 0.48, 0.64, 0.6);
	vec3 a = turned * at, b = turned * a, c = turned * b, d = turned * c;
	float fine = mix(GetLumps(c * 41.0), 0.5, smoothstep(0.012, 0.03, size)), finest = mix(GetLumps(d * 97.0), 0.5, smoothstep(0.005, 0.012, size));
	float lumps = GetLumps(a * 4.0) * 0.4 + GetLumps(b * 13.0 + 9.0) * 0.28 + fine * 0.2 + finest * 0.12;
	vec2 share = smoothstep(start - 0.22, start + 0.28, vec2(low * 0.6 + lumps)) * min(much * 20.0, 1.0);
	float grain = (fine + finest) * 0.5, all = 1.0 - (1.0 - share.x * (0.6 + 0.2 * much.x)) * (1.0 - share.y * (0.6 + 0.2 * much.y));
	vec3 mud = mix(vec3(0.27, 0.195, 0.13), vec3(0.45, 0.36, 0.25), sand) * (0.7 + 0.6 * grain), white = vec3(0.68, 0.72, 0.77) * (0.85 + 0.3 * grain);
	on.color = mix(on.color, ToLight(mix(mud, white, share.y)), all);
	on.rough = mix(on.rough, 0.9, all);
	on.mirrored *= 1.0 - all;
}
// They lie in cells of the texture, so they stay where they are on the car, but are measured in meters. On what is steep some run down. Returns how much of a drop is there
const float DROP_CELL = 0.06, DROP_TILT = 1.2, DROP_LENS = 0.5, DROP_FINE = 0.005, RUN_CELL = 0.2, RUN_WIDE = 0.008, DROP_ALPHA = 0.3, DROP_BRIGHT = 0.6;		// the last two: on a window, where a drop shows the sky
float AddDrops(inout Surface on, Triangle under, vec2 at, float size)
{
	float open = smoothstep(-0.3, 0.1, on.normal.y), share = clamp(1.5 - 0.5 * size / DROP_FINE, 0.0, 1.0) * open;		// closer together than the pixels they would only flicker
	float turned = under.uvB.x * under.uvC.y - under.uvC.x * under.uvB.y, water = 0.0, light = 0.0;
	vec3 tilt = vec3(0.0);
	if (share > 0.0 && abs(turned) > 1.0e-12)
	{
		vec2 uv = under.uvA + under.uvB * at.x + under.uvC * at.y;
		// How far it is in the world from one end of the texture to the other
		vec3 alongU = (under.b * under.uvC.y - under.c * under.uvB.y) / turned, alongV = (under.c * under.uvB.x - under.b * under.uvC.x) / turned;
		vec2 far = vec2(length(alongU), length(alongV));
		for (uint i = 0u; i < 2u; i++)
		{
			vec2 cells = exp2(floor(log2(max(far, vec2(1.0e-6)) / DROP_CELL) + 0.5)), place = uv * cells + float(i) * vec2(0.43, 0.57);
			ivec2 cell = ivec2(floor(place));
			vec2 part = fract(place) - 0.3 - 0.4 * vec2(GetPart(cell, i * 5u), GetPart(cell, i * 5u + 1u));
			float age = fract(values.sky.rain * 0.125 + GetPart(cell, i * 5u + 2u)), large = GetPart(cell, i * 5u + 3u);
			vec3 way = (alongU * (part.x / cells.x) + alongV * (part.y / cells.y)) / max(DROP_CELL * mix(0.08, 0.26, large * large) * (1.0 - age * age * age), 1.0e-4);
			float off = length(way), inside = 1.0 - smoothstep(0.8, 1.0, off);
			tilt += way * (off * inside * DROP_TILT);
			water = max(water, inside);
			light -= way.y * inside;
		}
		float steep = smoothstep(0.9, 0.7, abs(on.flatNormal.y));
		if (steep > 0.0)
		{
			vec2 cells = exp2(floor(log2(max(far, vec2(1.0e-6)) / RUN_CELL) + 0.5)), place = uv * cells;
			ivec2 cell = ivec2(floor(place));
			vec2 part = fract(place) - 0.5;
			float age = fract(values.sky.rain * mix(0.25, 0.6, GetPart(cell, 11u)) + GetPart(cell, 12u));
			vec3 fall = normalize(on.flatNormal * on.flatNormal.y - vec3(0.0, 1.0, 0.0)), aside = cross(fall, on.flatNormal);
			vec3 way = alongU * (part.x / cells.x) + alongV * (part.y / cells.y);
			float behind = (age - 0.5) * RUN_CELL * 0.7 - dot(way, fall);		// above the drop is its trail
			float off = dot(way, aside) - (GetPart(cell, 13u) - 0.5) * RUN_CELL * 0.4 - 0.004 * sin(dot(way, fall) * 90.0 + 6.0 * GetPart(cell, 14u));
			float tail = clamp(1.0 - behind / (RUN_CELL * 0.45), 0.0, 1.0), narrow = RUN_WIDE * (behind < 0.0 ? 1.0 : 0.35 + 0.65 * tail);
			float inside = (1.0 - smoothstep(0.7, 1.0, length(vec2(off, min(behind, 0.0))) / narrow)) * smoothstep(0.0, 0.3, tail) * steep * smoothstep(1.0, 0.85, age);
			vec3 leans = (aside * off - fall * min(behind, 0.0)) / narrow;
			tilt += leans * (inside * DROP_TILT);
			water = max(water, inside);
			light -= leans.y * inside;
		}
	}
	// Between them is a film
	on.color *= max(1.0 - 0.2 * open + light * share * DROP_LENS, 0.2);		// a drop is a lens: the sky is seen at its lower side
	on.rough = mix(on.rough, min(on.rough, 0.12), max(0.7 * open, water * share));
	on.mirrored = max(on.mirrored, vec3(0.04 * open));
	on.normal = normalize(on.normal + tilt * share);
	return water * share;
}
// What lies on a car. Returns how much of a drop is there
float AddCar(inout Surface on, Hit hit, float spread)
{
	if (hit.isPicture || hit.thing == 0u)
		return 0.0;
	Triangle under = GetTriangle(hit.thing, hit.number);
	float size = hit.distance * spread;
	float water = values.sky.rain > 0.0 && (under.material.flags & (PAINT | GLASS)) != 0u && (under.material.flags & COLORED) == 0u ? AddDrops(on, under, hit.at, size) : 0.0;
	vec4 dirt[3] = values.world.things.t[hit.thing].dirt;
	if (dirt[2].x + dirt[2].y > 0.01 && (under.material.flags & GLASS) == 0u)
		AddDirt(on, dirt, size);
	return water;
}

// The mark of a tyre is paint on what lies under it. spread: how much wider the ray gets with each meter
void AddMark(inout Surface on, vec3 direction, float spread)
{
	Triangle mark = GetTriangle(nearestMark.thing, nearestMark.number);
	vec4 painted = GetCornerColor(nearestMark);
	float width = nearestMark.distance * spread, alpha = painted.a * ReadTexture(mark, nearestMark.at, direction, width, mark.material.slot).a;
	on.color = ToLight(mix(ToNumbers(on.color), painted.rgb * ReadTexture(mark, nearestMark.at, direction, width, mark.material.slot).rgb, alpha));		// as the game mixes them: in light it would be fainter
}

// size: of a direction whose part to the front is 1. spread: how much wider the ray of a pixel gets with each meter
vec3 GetRay(View view, vec2 at, out float size, out float spread)
{
	vec3 direction = view.corner + view.right * at.x + view.down * at.y;
	size = length(direction);
	spread = length(view.down) / float(view.AREA.w) / size;
	return direction / size;
}

vec3 GetSkyOrSun(vec3 from, vec3 direction, float spread)
{
	return GetSky(from, direction, spread) + (dot(direction, values.sky.toSun) > cos(SUN_DISC) && values.sky.rain == 0.0 ? values.sky.sunLight * 20.0 : vec3(0.0));
}

// A bit of glass is so fast that the light of the last pictures does not fit to what is behind it, so it is a layer without noise as smoke is: the sky in it, whatever stands before that, and its dust
void AddShard(inout vec4 glow, vec3 from, vec3 direction)
{
	Triangle on = GetTriangle(nearestShard.thing, nearestShard.number);
	vec3 normal = normalize(on.normal);
	normal *= dot(normal, direction) > 0.0 ? -1.0 : 1.0;
	float mirror = (1.0 - SHARD_ALPHA) * GetPane(on, nearestShard.thing, nearestShard.number, nearestShard.at, direction), toSun = dot(normal, values.sky.toSun);
	vec3 way = reflect(direction, normal), above = GetSky(from, vec3(0.0, 1.0, 0.0), 0.5), sky = GetSky(from, vec3(way.x, abs(way.y), way.z), 0.05);
	// Dust shines through from the other side too
	vec3 dust = ToLight(GetCornerColor(nearestShard).rgb) * (above * values.sky.skyLight + values.sky.sunLight * (toSun > 0.0 ? toSun : -0.5 * toSun));
	sky += values.sky.sunLight * smoothstep(0.985, 1.0, dot(way, values.sky.toSun)) * MOST_SHINE;
	glow.rgb += (sky * mirror + dust * SHARD_ALPHA) * glow.a;
	glow.a *= 1.0 - mirror - SHARD_ALPHA;
}

#ifdef FOLLOWS
// The sides of one that turns to whoever looks
void TurnGlow(Glow glow, vec3 direction, out vec3 right, out vec3 up)
{
	vec3 side = cross(vec3(0.0, 1.0, 0.0), direction);
	side = dot(side, side) > 1.0e-8 ? normalize(side) : vec3(1.0, 0.0, 0.0);
	vec3 above = cross(direction, side);
	right = side * glow.right.x + above * glow.right.y;
	up = side * glow.up.x + above * glow.up.y;
}
// How much of the sun gets through smoke, dust and spray to a place. Always the same for the same place, so it brings no noise
float GetSunThroughSmoke(vec3 from, float nearest)
{
	const float FARTHEST = 40.0, THICK = 0.8;
	float through = 1.0;
	if (values.world.hasSmoke == 0u)
		return through;
	vec3 toSun = values.sky.toSun;
	rayQueryInitializeEXT(query, accelerationStructureEXT(values.world.glowTree), gl_RayFlagsNoneEXT, 0xFFu, from, nearest, toSun, FARTHEST);
	while (rayQueryProceedEXT(query))
	{
#ifdef SMOKE
		Glow glow = values.world.glows.g[rayQueryGetIntersectionPrimitiveIndexEXT(query, false)];		// the lit ones are just made
#else
		Glow glow = values.world.litGlows.g[rayQueryGetIntersectionPrimitiveIndexEXT(query, false)];
#endif
		if ((glow.flags & (COVERS | ROUND | STREAK)) != COVERS)
			continue;
		vec3 right = glow.right, up = glow.up, offset = glow.place - from;
		if ((glow.flags & TURNS) != 0u)
			TurnGlow(glow, toSun, right, up);
		float distance = dot(offset, toSun);
		if (distance <= nearest)
			continue;
		vec3 away = toSun * distance - offset;
		vec2 at = vec2(dot(away, right) / dot(right, right), dot(away, up) / dot(up, up));
		if (any(greaterThan(abs(at), vec2(1.0))))
			continue;
		float alpha = textureLod(sampler2D(textures[nonuniformEXT(glow.slot + 1u)], samplers[0]), mix(glow.uv.xy, glow.uv.zw, at * 0.5 + 0.5), 0.0).a;
		through *= 1.0 - THICK * min(alpha * glow.least, 1.0) * clamp((distance - nearest) / (0.6 * length(right)), 0.0, 1.0);
	}
	return through;
}
// The shine of all lamps between a place and what is seen from there, far away, and the smoke there. a: how much of what is behind gets through
vec4 GetGlow(vec3 from, vec3 direction, float nearest, float far, float spread)
{
	vec3 sum = vec3(0.0), covering = vec3(0.0);
	float through = 1.0, weights = 0.0;
	if (values.world.numGlows == 0u)
		return vec4(sum, 1.0);
	rayQueryInitializeEXT(query, accelerationStructureEXT(values.world.glowTree), gl_RayFlagsNoneEXT, 0xFFu, from, nearest, direction, far);
	while (rayQueryProceedEXT(query))
	{
		Glow glow = values.world.litGlows.g[rayQueryGetIntersectionPrimitiveIndexEXT(query, false)];
		vec3 right = glow.right, up = glow.up, offset = glow.place - from;
		float facing = (glow.flags & PARTICLE) != 0u ? 1.0 : -dot(direction, glow.direction), distance, part = 1.0;
		if (facing <= 0.0)
			continue;
		if ((glow.flags & TURNS) != 0u)
		{
			TurnGlow(glow, direction, right, up);
			distance = dot(offset, direction);
		}
		else
		{
			if ((glow.flags & STREAK) != 0u)
			{
				vec3 side = cross(right, direction);
				if (dot(side, side) < 1.0e-8)
					continue;
				// Not less than a pixel, but as much light as it has. Close to the eye no beam, it stays a line
				float away = length(offset), wide = min(max(up.x, min(away * spread * 0.7, up.x + 0.04)), max(away * 0.006, away * spread * 0.7));
				part = min(up.x / wide, 1.0);
				up = normalize(side) * wide;
			}
			vec3 normal = cross(right, up);
			distance = dot(offset, normal) / dot(direction, normal);
		}
		// Before the glass that it belongs to
		if (distance <= nearest || distance - min(length(right), 0.3) >= far)
			continue;
		vec3 away = direction * distance - offset;
		vec2 at = vec2(dot(away, right) / dot(right, right), dot(away, up) / dot(up, up));		// -1 to 1
		if (any(greaterThan(abs(at), vec2(1.0))))
			continue;
		vec2 slope = (glow.uv.zw - glow.uv.xy) * 0.5 / vec2(length(right), length(up)) * distance * spread;
		vec4 light = textureGrad(sampler2D(textures[nonuniformEXT(glow.slot + 1u)], samplers[0]), mix(glow.uv.xy, glow.uv.zw, at * 0.5 + 0.5), vec2(slope.x, 0.0), vec2(0.0, slope.y));
		if ((glow.flags & ROUND) != 0u)
			light.a = clamp(1.6 * (1.0 - length(at)), 0.0, 1.0);
		if ((glow.flags & COVERS) != 0u)
		{
			// They come in any order: how much gets through all of them is the same in each, and the colour is mostly that of the nearest and of what is solid. No edges where they stand in the ground
			float fades = 1.0 / (0.6 * length(right)), alpha = min(light.a * glow.least * part, 1.0) * clamp((far - distance) * fades, 0.0, 1.0) * clamp((distance - nearest) * fades, 0.0, 1.0), weight = alpha * (0.03 + alpha * alpha) / (distance * distance);
			covering += glow.color * light.rgb * weight;
			weights += weight;
			through *= 1.0 - alpha;
			continue;
		}
		sum += glow.color * light.rgb * ((glow.flags & PARTICLE) != 0u ? light.a : 1.0) * part * mix(glow.least, 1.0, pow(facing, glow.sharpness));
	}
	return vec4(sum + covering * ((1.0 - through) / max(weights, 1.0e-12)), through);
}

// The light of one lamp, picked by how much it would give here, and worth as much as all of them. direction: to a place on it. 0: nothing, or something is in the way
vec3 GetLamp(Surface on, out vec3 direction)
{
	float sum = 0.0, chance = GetRandom(), likely = 1.0;
	uint picked = ~0u;
	vec3 light = vec3(0.0);
	for (uint i = 0u; i < values.world.numLamps; i++)
	{
		Lamp lamp = values.world.lamps.l[i];
		vec3 way = lamp.place - on.place;
		float square = dot(way, way), far = square / (lamp.reach * lamp.reach);
		if (far >= 1.0)
			continue;
		way /= sqrt(square);
		vec3 bright = lamp.color * (mix(1.0, max(-dot(way, lamp.direction), 0.0), lamp.cone) * (1.0 - far) * (1.0 - far) / (square + 0.2));
		float worth = dot(bright, BRIGHTNESS) * (on.isLeaves ? 0.5 : max(dot(way, on.normal), 0.0));
		if (worth <= 0.0)
			continue;
		sum += worth;
		float share = worth / sum;
		// One random number is enough for all of them
		if (chance < share)
		{
			picked = i;
			light = bright;
			likely = worth;
			chance /= share;
		}
		else
			chance = (chance - share) / (1.0 - share);
	}
	direction = on.normal;
	if (picked == ~0u)
		return vec3(0.0);
	Lamp lamp = values.world.lamps.l[picked];
	float z = GetRandom() * 2.0 - 1.0, angle = GetRandom() * 2.0 * PI;
	vec3 way = lamp.place + vec3(vec2(cos(angle), sin(angle)) * sqrt(1.0 - z * z), z) * lamp.size - on.place;
	float distance = length(way);
	direction = way / distance;
	if (!on.isLeaves && dot(direction, on.normal) <= 0.0)
		return vec3(0.0);
	Hit hit;
	farthest = max(distance - lamp.housing, 0.0);
	bool isHidden = Follow(on.place, direction, 0.0, 0.001, OTHERS, gl_RayFlagsTerminateOnFirstHitEXT, on.picture, hit);
	farthest = FAR;
	return isHidden ? vec3(0.0) : light * (sum / likely);
}

// The light that comes from a thing to where direction starts, by one path. matte: without the colour of the thing. mirrored: to be multiplied by share
// The sun on the thing itself: direct when nothing is before it, and in shadow how far away that is, 0: nothing
void Collect(Surface on, vec3 camera, vec3 direction, float spread, out vec3 matte, out vec3 mirrored, out vec3 share, out vec3 direct, out float shadow)
{
	const float sunCosine = cos(GetSunSize());
	const vec3 BRIGHT = vec3(0.2126, 0.7152, 0.0722);
	vec3 sun = values.sky.sunLight, part = vec3(1.0);
	matte = mirrored = share = direct = vec3(0.0);
	shadow = 0.0;
	bool isInMirror = false, isInWater = false;		// what is seen in it
	float dull = 0.0;		// the roughest thing so far: behind it a small bright spot would only be noise
	Hit hit;
	for (int i = 0; ; i++)
	{
		vec3 sideX = Turn(on.normal, vec3(1.0, 0.0, 0.0)), sideY = Turn(on.normal, vec3(0.0, 1.0, 0.0));
		vec3 toView = -vec3(dot(direction, sideX), dot(direction, sideY), dot(direction, on.normal));
		toView = normalize(vec3(toView.xy, max(toView.z, 0.01)));
		bool shines = on.mirrored.x > 0.0;
		float rough = max(on.rough, dull);
		vec3 lost = shines ? GetMirrored(on.mirrored, rough, toView.z) : vec3(0.0), color = on.color * (1.0 - lost);
		if (i == 0 && shines)
			share = max(lost, vec3(0.001));
		// Leaves lie in all directions and let light through, half of it is the mean
		vec3 toSun = GetInCone(values.sky.toSun, sunCosine);
		float facing = on.isLeaves ? 0.5 : dot(on.normal, toSun);
		if (i == 0 && on.isLeaves)
		{
			// Towards the sun one sees what comes through them: brighter, and of a stronger colour
			float behind = max(dot(direction, toSun), 0.0);
			behind *= behind;
			facing *= 0.8 + 1.1 * behind;
			color = mix(color, color * color / max(max(max(color.r, color.g), color.b), 0.001), 0.7 * behind);
		}
		// Where only little light comes back a few paths ask for the sun, and count for the others. Measured in the forest: each one asking cost 1.8 of 16.6 ms
		if (i > (isInWater ? 1 : 0) && !shines && facing > 0.0)		// what water mirrors is seen, and has no old light
		{
			float asks = clamp(dot(part * color, BRIGHT) * facing * dot(sun, BRIGHT) * values.sky.exposure * 2.0, 0.1, 1.0);
			facing = GetRandom() < asks ? facing / asks : 0.0;
		}
		// At first the nearest one, which makes the sharpest edge. In the rain all are soft
		if (facing > 0.0 && Follow(on.place, toSun, 0.0, 0.001, OTHERS, i == 0 && values.sky.rain == 0.0 ? gl_RayFlagsNoneEXT : gl_RayFlagsTerminateOnFirstHitEXT, on.picture, hit))
		{
			if (i == 0)
				shadow = max(hit.distance, 0.001);
			else
				facing = 0.0;
		}
		if (facing > 0.0)
		{
			vec3 shine = shines ? min(GetShine(toView, vec3(dot(toSun, sideX), dot(toSun, sideY), dot(toSun, on.normal)), rough, on.mirrored) * PI, vec3(MOST_SHINE)) : vec3(0.0);
			if (i == 0)
				direct = sun * (color * facing + shine) * GetSunThroughSmoke(on.place, 0.0);
			else if (isInMirror)
				mirrored += part * sun * (color * facing + shine);
			else
				matte += part * sun * (color * facing + shine);
		}
		if (i == BOUNCES)
			return;
		vec3 toLamp, lamp = GetLamp(on, toLamp);
		if (lamp != vec3(0.0))
		{
			float lampFacing = on.isLeaves ? 0.5 : dot(on.normal, toLamp);
			vec3 shine = shines && (i > 0 || rough > SHARP) ? min(GetShine(toView, vec3(dot(toLamp, sideX), dot(toLamp, sideY), dot(toLamp, on.normal)), rough, on.mirrored) * PI, vec3(MOST_SHINE)) : vec3(0.0);
			if (i == 0)
			{
				// Not with the light of the sun: there are too many lamps for a shadow of each one, so this needs the noise filter
				matte += lamp * lampFacing * (1.0 - lost);
				mirrored += lamp * shine / max(share, vec3(0.001));
			}
			else if (isInMirror)
				mirrored += part * lamp * (color * lampFacing + shine);
			else
				matte += part * lamp * (color * lampFacing + shine);
		}
		float likely = shines ? clamp(dot(lost, BRIGHT) / max(dot(lost + color, BRIGHT), 1.0e-6), 0.1, 0.9) : 0.0, wide = 1.0;
		bool isMirrored = shines && GetRandom() < likely;
		if (isMirrored)
		{
			vec3 much;
			vec3 local = GetShineRay(toView, rough, on.mirrored, much);
			direction = sideX * local.x + sideY * local.y + on.normal * local.z;
			part *= much / likely;
			if (i == 0)
			{
				part /= share;
				isInMirror = true;
				isInWater = rough <= WATER_ROUGH;		// nothing else is that smooth
			}
			wide = rough;
		}
		else if (on.isLeaves)
			direction = GetInCone(on.normal, -1.0);
		else
		{
			float square = GetRandom(), angle = GetRandom() * 2.0 * PI;
			direction = Turn(on.normal, vec3(vec2(cos(angle), sin(angle)) * sqrt(square), sqrt(1.0 - square)));
		}
		if (!isMirrored)
			part *= (i == 0 ? 1.0 - lost : color) / (1.0 - likely);
		if (!on.isLeaves)
			direction -= on.flatNormal * min(dot(direction, on.flatNormal), 0.0) * 2.0;		// not into the triangle
		if (i > 0 || !isMirrored)
		{
			// Something dark gives little back: most paths from there end, and the others count for them. Measured: a third less time, and no more noise that can be seen
			vec3 back = i > 0 ? part : color;		// at first the colour is not in the part yet
			float brightest = max(max(back.r, back.g), back.b), worth = i > 0 ? clamp(brightest * 0.45, isInWater ? 0.6 : 0.05, 1.0) : clamp(brightest * 3.0, 0.2, 1.0);
			if (GetRandom() >= worth)
				return;
			part /= worth;
		}
		dull = max(dull, min(wide, 0.6));
		float ends = max(isInWater ? WAVE_SPREAD : 0.1 * wide * wide, spread);		// the light of many directions comes together, so nothing fine is seen in it
		bool isLost = !Follow(on.place, direction, 0.0, ends, OTHERS, gl_RayFlagsNoneEXT, on.picture, hit), showsLamps = i == 0 && isMirrored && rough <= SHARP;
		if (showsLamps)
		{
			vec4 glow = GetGlow(on.place, direction, 0.0, isLost ? FAR : hit.distance, spread);
			mirrored += part * glow.rgb;
			part *= glow.a;
		}
		if (isLost)
		{
			vec3 sky = GetSky(camera, direction, ends);
			// A mirror shows the sky as it is painted
			sky = part * mix(sky, mix(vec3(dot(sky, BRIGHT)), sky, SKY_COLOR) * values.sky.skyLight, wide);
			if (isInMirror)
				mirrored += sky;
			else
				matte += sky;
			return;
		}
		on = GetSurface(hit, on.place, direction, hit.distance * ends);
		if (showsLamps)
			mirrored += part * on.glow;
	}
}

// Whether the sun gets to a place on the way of a ray. part: which place, 0 to 1. far: 0 is the sky
float GetSunInAir(vec3 from, vec3 direction, float far, float part)
{
	vec3 way = direction * ((far > 0.0 ? min(far, AIR_REACH) : AIR_REACH) * part);
	Hit hit;
	return Follow(from + way, values.sky.toSun, 0.0, 0.01, OTHERS, gl_RayFlagsTerminateOnFirstHitEXT, NO_PICTURE, hit) ? 0.0 : exp(-max(way.y, 0.0) / AIR_HIGH);
}

vec3 GetLight(uint viewNumber, View view, vec2 at)
{
	float size, spread;
	vec3 direction = GetRay(view, at, size, spread), matte, mirrored, share, direct;
	float shadow;
	Hit hit;
	if (values.world.tree == 0ul)
		return vec3(0.0);
	keepsWater = true;
	nearestWater.distance = nearestMark.distance = nearestPane.distance = FAR;
	bool isFound = Trace(view.place, direction, view.near * size, spread, 1u << viewNumber, hit);
	keepsWater = false;
	bool isUnderWater = isFound && nearestWater.distance < hit.distance;
	Hit under = hit;
	if (nearestWater.distance < (isFound ? hit.distance : FAR))
	{
		isFound = true;
		hit = nearestWater;
	}
	vec4 glow = GetGlow(view.place, direction, view.near * size, isFound ? hit.distance : FAR, spread);
	float far = isFound ? hit.distance : 0.0, inAir = values.sky.haze > 0.0 ? GetSunInAir(view.place, direction, far, GetRandom()) : 0.0;
	if (inAir > 0.0)
		inAir = GetDeeper(inAir, GetSunInAir(view.place, direction, far, GetRandom()));
	if (!isFound)
		return AddAir(GetSkyOrSun(view.place, direction, spread) * glow.a + glow.rgb, direction, far, inAir);
	Surface on = GetDeepSurface(hit, view.place, direction, hit.distance * spread);
	AddIce(on, hit, direction, spread);
	if (nearestMark.distance < hit.distance)
		AddMark(on, direction, spread);
	AddRain(on, hit);
	AddCar(on, hit, spread);
	if (isUnderWater)
	{
		on.normal = GetWaves(on.place, direction, hit.distance * spread, GetTriangle(hit.thing, hit.number).material.slot);
		float mirror, through, chance = GetRandom();
		GetWaterParts(on.normal, direction, under.distance - hit.distance, mirror, through);
		if (chance < mirror)
		{
			on.color = vec3(0.0);
			on.mirrored = vec3(1.0);
		}
		else if (chance < mirror + through)
		{
			on = GetSurface(under, view.place, direction, under.distance * spread);
			if (nearestMark.distance < under.distance)
				AddMark(on, direction, spread);
		}
		else
			on.mirrored = vec3(0.0);
	}
	if (values.sky.rain > 0.0 && nearestPane.distance <= hit.distance)
	{
		Surface pane = GetSurface(nearestPane, view.place, direction, nearestPane.distance * spread);
		if (GetRandom() < DROP_ALPHA * AddCar(pane, nearestPane, spread))
		{
			on = pane;
			on.color = vec3(DROP_BRIGHT);
			on.mirrored = vec3(0.0);
		}
	}
	Collect(on, view.place, direction, spread, matte, mirrored, share, direct, shadow);
	return AddAir((matte * on.color + mirrored * share + (shadow > 0.0 ? vec3(0.0) : direct) + on.glow) * glow.a + glow.rgb, direction, far, inAir);
}
#endif

// Which view a pixel belongs to, or numViews
uint FindView(uvec2 pixel)
{
	uint i = 0u;
	while (i < values.numViews && (any(lessThan(pixel, values.views[i].AREA.xy)) || any(greaterThanEqual(pixel, values.views[i].AREA.xy + values.views[i].AREA.zw))))
		i++;
	return i;
}

vec2 PackNormal(vec3 normal)
{
	normal /= abs(normal.x) + abs(normal.y) + abs(normal.z);
	return normal.z >= 0.0 ? normal.xy : (1.0 - abs(normal.yx)) * mix(vec2(1.0), vec2(-1.0), lessThan(normal.xy, vec2(0.0)));
}
vec3 UnpackNormal(vec2 at)
{
	vec3 normal = vec3(at, 1.0 - abs(at.x) - abs(at.y));
	if (normal.z < 0.0)
		normal.xy = (1.0 - abs(at.yx)) * mix(vec2(1.0), vec2(-1.0), lessThan(at, vec2(0.0)));
	return normalize(normal);
}

#ifdef SMOKE
// The light on each particle of smoke, dust and water, before the pictures are drawn: rays for each pixel would be more, and noise. They go to the same places in each picture
void main()
{
	const float SUN_PART = 0.45, SKY_PART = 0.8, GROUND_PART = 0.12, LAMP_PART = 0.25;		// how much of it goes on to whoever looks
	uint number = gl_WorkGroupID.x * 64u + gl_LocalInvocationIndex;
	if (number >= values.world.numGlows)
		return;
	Glow glow = values.world.glows.g[number];
	if ((glow.flags & COVERS) == 0u || values.world.tree == 0ul)
	{
		LitGlows(uint64_t(values.world.litGlows)).g[number] = glow;
		return;
	}
	const vec3 AROUND[4] = vec3[4](vec3(0.8, 0.5, 0.2), vec3(-0.6, 0.6, 0.5), vec3(-0.1, 0.5, -0.8), vec3(0.1, 1.0, 0.1));
	float size = length(glow.right);
	vec3 light = vec3(0.0);
	random = 1u;
	for (int i = 0; i < 4; i++)
	{
		vec3 from = glow.place + AROUND[i] * size * 0.5, direction = normalize(AROUND[i]);
		Hit hit;
		if (!Follow(from, values.sky.toSun, 0.0, 0.01, OTHERS, gl_RayFlagsTerminateOnFirstHitEXT, NO_PICTURE, hit))
			light += values.sky.sunLight * (0.25 * (SUN_PART + GROUND_PART * max(values.sky.toSun.y, 0.0)) * GetSunThroughSmoke(from, size));
		if (!Follow(from, direction, 0.0, 0.01, OTHERS, gl_RayFlagsTerminateOnFirstHitEXT, NO_PICTURE, hit))
		{
			vec3 sky = GetSky(from, direction, 0.5);
			light += mix(vec3(dot(sky, BRIGHTNESS)), sky, SKY_COLOR) * (values.sky.skyLight * 0.25 * SKY_PART);
		}
	}
	for (uint i = 0u; i < values.world.numLamps; i++)
	{
		Lamp lamp = values.world.lamps.l[i];
		vec3 way = lamp.place - glow.place;
		float square = dot(way, way), far = square / (lamp.reach * lamp.reach);
		if (far < 1.0)
			light += lamp.color * (mix(1.0, max(-dot(way, lamp.direction) / sqrt(max(square, 1.0e-6)), 0.0), lamp.cone) * (1.0 - far) * (1.0 - far) / (square + max(size * size, 0.2)) * LAMP_PART);
	}
	glow.color *= light;
	LitGlows(uint64_t(values.world.litGlows)).g[number] = glow;
}
#elif defined(LIVE)
// The light on the wires of a fence. They are thinner than a pixel, and one ray for each only says yes or no: they broke into bits, other ones in each picture. So FENCES draws them, when the picture has its whole size
// through: how much of them is seen through the smoke in front
uvec4 GetWires(vec3 from, vec3 direction, float through)
{
	const float ROUND_PART = 0.6, SKY_PART = 1.1;		// some side of a wire looks to the sun, whatever way the fence stands
	vec3 light = GetSky(from, vec3(0.0, 1.0, 0.0), 0.5) * (values.sky.skyLight * SKY_PART);
	Hit hit;
	if (!Follow(from + direction * nearestWires.distance, values.sky.toSun, 0.02, 0.001, OTHERS, gl_RayFlagsTerminateOnFirstHitEXT, NO_PICTURE, hit))
		light += values.sky.sunLight * ROUND_PART;
	return uvec4(nearestWires.thing + 1u, nearestWires.number, packHalf2x16(light.rg), packHalf2x16(vec2(light.b, through)));
}

// Where the place was in the last picture
vec3 GetBefore(Hit hit, vec3 place)
{
	if (hit.isPicture || hit.thing == 0u)
		return place;
	Thing thing = values.world.things.t[hit.thing];
	Vertices vertices = uint64_t(thing.verticesBefore) != 0ul ? thing.verticesBefore : thing.vertices;
	vec3 parts = vec3(1.0 - hit.at.x - hit.at.y, hit.at), before = vec3(0.0);
	for (uint i = 0u; i < 3u; i++)
		before += vertices.v[thing.indices.n[hit.number * 3u + i]].place * parts[i];
	return thing.placeBefore * vec4(before, 1.0);
}
// Light of the last picture where the motion leads: from the four pixels around it that saw the same thing. a: how many pictures are in it, 0: none
// lit: how much of the sun got there (PackPictures)
void GetLightBefore(View view, vec2 at, float far, float most, vec3 normal, float kind, out vec4 matte, out vec4 mirrored, out float lit)
{
	vec2 first = floor(at), part = at - first;
	float sum = 0.0;
	matte = mirrored = vec4(0.0);
	lit = 0.0;
	for (int i = 0; i < 4; i++)
	{
		ivec2 corner = ivec2(i & 1, i >> 1), pixel = ivec2(first) + corner;
		if (any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, ivec2(view.AREA.zw))))
			continue;
		pixel += ivec2(view.AREA.xy);
		vec4 other = imageLoad(seenNormalBefore, pixel);
		if (abs(other.w - kind) > 0.25 || abs(imageLoad(seenFarBefore, pixel).r - far) > most * far || (kind < 1.5 && dot(UnpackNormal(other.xy), normal) < 0.8))
			continue;
		vec2 near = mix(1.0 - part, part, vec2(corner));
		float weight = near.x * near.y + 0.001;
		vec4 light = imageLoad(matteLightBefore, pixel);
		matte += vec4(light.rgb, floor(light.a)) * weight;
		lit += UnpackLit(light.a) * weight;
		mirrored += imageLoad(mirroredLightBefore, pixel) * weight;
		sum += weight;
	}
	if (sum > 0.01)
	{
		matte /= sum;
		matte.a = floor(matte.a + 0.5);		// PackPictures needs whole ones
		mirrored /= sum;
		lit /= sum;
	}
	else
		matte = mirrored = vec4(0.0);
}
vec4 MixLight(vec3 now, vec4 before, float most)
{
	if (any(isnan(now)) || any(isinf(now)))
		return before;
	float count = min(before.a + 1.0, most);
	return vec4(mix(before.rgb, min(now, vec3(30000.0)), 1.0 / count), count);
}

// One path for each pixel, and the light of the pictures before. Only the sun on the thing itself is that of now: it has little noise, and the shadows of cars move.
// Measured: more paths for what was hidden before cost half as much again and help little
void main()
{
	const float MOST_PICTURES = 16.0, LEAST_PICTURES = 6.0, WAVE_PICTURES = 3.0;		// for matte light, and for what is mirrored as in a mirror: that moves in another way than the thing. Waves are so fast that old light is in the wrong place, they only count as this many for FILTER
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, ivec2(values.SIZE))))
		return;
	uint viewNumber = FindView(uvec2(pixel));
	if (viewNumber == values.numViews || values.world.tree == 0ul)
	{
		imageStore(collected, pixel, vec4(0.0, 0.0, 0.0, -1.0));
		imageStore(seenFar, pixel, vec4(0.0));
		imageStore(seenNormal, pixel, vec4(0.0, 0.0, 1.0, 3.0));
		imageStore(matteLight, pixel, vec4(0.0));
		imageStore(mirroredLight, pixel, vec4(0.0));
		imageStore(nowLight, pixel, vec4(0.0));
		imageStore(seenMotion, pixel, vec4(0.0));
		imageStore(seenColor, pixel, vec4(0.0));
		imageStore(seenMirrored, pixel, vec4(0.0));
		imageStore(glowLight, pixel, vec4(0.0));
		imageStore(seenWires, pixel, uvec4(0u));
		return;
	}
	View view = values.views[viewNumber], last = values.viewsBefore[viewNumber];
	StartRandom(uvec2(pixel));
	float size, spread;
	vec2 at = vec2(uvec2(pixel) - view.AREA.xy) + values.jitter;
	vec3 direction = GetRay(view, at / vec2(view.AREA.zw), size, spread), way = direction;
	const float fine = spread * float(view.drawn.w) / float(view.area.w);		// textures as sharp as the picture shows them
	Hit hit;
	keepsPanes = keepsWater = true;
	nearestPane.distance = nearestShard.distance = nearestWater.distance = nearestMark.distance = nearestWires.distance = FAR;
	bool isSky = !Trace(view.place, direction, view.near * size, fine, 1u << viewNumber, hit);
	keepsWater = false;
	bool isUnderWater = false;
	float glowsUntil = isSky ? FAR : hit.distance;
	if (nearestWater.distance < glowsUntil)
	{
		// Water is a pane too when something lies under it. Behind a window it is as deep as it can be
		isUnderWater = !isSky && nearestWater.distance < nearestPane.distance;
		glowsUntil = nearestWater.distance;
		if (isUnderWater)
			nearestPane = nearestWater;
		else
			hit = nearestWater;
		isSky = false;
	}
	Surface on = Surface(vec3(0.0), -direction, -direction, vec3(1.0), NO_PICTURE, false, 1.0, vec3(0.0), vec3(0.0));
	if (!isSky)
	{
		on = GetDeepSurface(hit, view.place, direction, hit.distance * fine);
		AddIce(on, hit, direction, fine);
		if (nearestMark.distance < hit.distance)
			AddMark(on, direction, fine);
		AddRain(on, hit);
		AddCar(on, hit, fine);
		way = GetBefore(hit, view.place + direction * hit.distance) - last.place;
	}
	keepsPanes = false;
	vec4 glow = GetGlow(view.place, direction, view.near * size, glowsUntil, fine);
	if (nearestShard.distance < glowsUntil)
		AddShard(glow, view.place, direction);
	uvec4 wires = uvec4(0u);
	if (nearestWires.distance < glowsUntil)
	{
		const float PANE_THROUGH = 0.5;		// about as much as a window of a car lets through
		float through = glow.a > 0.99 ? 1.0 : GetGlow(view.place, direction, view.near * size, nearestWires.distance, fine).a;
		wires = GetWires(view.place, direction, nearestPane.distance < nearestWires.distance ? through * PANE_THROUGH : through);
	}
	imageStore(seenWires, pixel, wires);
	imageStore(glowLight, pixel, vec4(min(on.glow * glow.a + glow.rgb, vec3(30000.0)), glow.a));
	// The part of each side of the view, as GetRay adds them up
	vec3 parts = inverse(mat3(last.right, last.down, last.corner)) * way;
	vec2 atBefore = parts.xy / max(parts.z, 1.0e-6) * vec2(last.AREA.zw);		// the last picture may have had another size
	float far = isSky ? 0.0 : hit.distance, farBefore = isSky ? 0.0 : length(way), kind = isSky ? 3.0 : on.isLeaves ? 2.0 : hit.thing != 0u ? 1.0 : 0.0;
	bool isInside = values.hasBefore != 0u && parts.z > 0.0 && all(greaterThan(atBefore, vec2(-0.5))) && all(lessThan(atBefore, vec2(last.AREA.zw) - 0.5));
	bool isBehindPane = nearestPane.distance < (isSky ? FAR : hit.distance);
	vec4 matteAll = vec4(0.0), mirroredAll = vec4(0.0);
	float now = 0.0, litBefore = 0.0;
	bool noMatte = false, noMirrored = false;		// water: other pixels ask for that
	if (isInside && (!isSky || isBehindPane))		// the sky has no noise
	{
		// On what lies flat a pixel reaches far, up to that much is no difference
		float most = kind == 2.0 ? 0.05 : max(0.01, spread / max(abs(dot(on.normal, direction)), 0.001));
		GetLightBefore(last, atBefore - values.jitterBefore, farBefore, most, on.normal, kind, matteAll, mirroredAll, litBefore);
	}
	vec3 color = on.color, share = vec3(0.0), direct = vec3(0.0);
	float rough = on.rough, shadow = 0.0;
	if (isSky && !isBehindPane)
		matteAll = vec4(GetSkyOrSun(view.place, direction, fine), 1.0);
	else
	{
		vec3 matte = vec3(0.0), mirrored = vec3(0.0);
		if (!isBehindPane)
			Collect(on, view.place, direction, fine, matte, mirrored, share, direct, shadow);
		else
		{
			// There are three things to see, and the path goes to one of them: the dirt on the pane or the colour of the water, what it mirrors, and what is behind
			Triangle triangle = GetTriangle(nearestPane.thing, nearestPane.number);
			keepsPanes = true;
			Surface pane = GetSurface(nearestPane, view.place, direction, nearestPane.distance * fine), seen = on;
			keepsPanes = false;
			float dirt, mirror, through;
			if (isUnderWater)
			{
				pane.normal = GetWaves(pane.place, direction, nearestPane.distance * fine, triangle.material.slot);
				GetWaterParts(pane.normal, direction, hit.distance - nearestPane.distance, mirror, through);
				dirt = 1.0 - mirror - through;
			}
			else
			{
				float drop = AddCar(pane, nearestPane, fine);
				dirt = ReadTexture(triangle, nearestPane.at, direction, nearestPane.distance * fine, triangle.material.slot).a;
				pane.color = mix(pane.color, vec3(DROP_BRIGHT), drop);
				dirt = max(dirt, DROP_ALPHA * drop);
				mirror = (1.0 - dirt) * GetPane(triangle, nearestPane.thing, nearestPane.number, nearestPane.at, direction);
				through = 1.0 - dirt - mirror;
			}
			float mirrorLikely = clamp(mirror, 0.15, 0.5);
			if (isUnderWater)
			{
				// Old light does not help against the noise of waves. So of four pixels three ask what the water mirrors and one what lies under it, in turns, and FILTER fills the gaps. What lies under it has old light, but not at first
				uint turn = (uint(pixel.x & 1) + uint(pixel.y & 1) * 2u + chance) & 3u;
				noMirrored = turn == 0u || (turn == 3u && matteAll.a < 4.0);
				noMatte = !noMirrored;
				mirrorLikely = noMatte ? 1.0 : 0.0;
			}
			vec3 ofMirror = vec3(0.0);
			if (!isUnderWater)
			{
				// Few pixels are glass, so they get a path for what it mirrors and one for what is behind it
				vec3 seenShare, seenDirect;
				float seenShadow;
				Surface glass = pane;
				glass.color = vec3(0.0);
				glass.mirrored = vec3(1.0);
				Collect(glass, view.place, direction, fine, matte, mirrored, seenShare, seenDirect, seenShadow);
				ofMirror = mirrored * seenShare + (seenShadow > 0.0 ? vec3(0.0) : seenDirect);
				matte = mirrored = vec3(0.0);
				mirrorLikely = 0.0;
			}
			float dirtLikely = dirt * (1.0 - mirrorLikely), dice = GetRandom();
			bool isMirror = dice < mirrorLikely, isDirt = !isMirror && dice < mirrorLikely + dirtLikely;
			color = max(pane.color * dirt + on.color * through, vec3(0.001));
			rough = pane.rough;
			share = vec3(mirror);
			if (isMirror || isDirt)
			{
				seen = pane;
				seen.color *= isDirt ? 1.0 : 0.0;
				seen.mirrored = vec3(isDirt ? 0.0 : 1.0);
			}
			vec3 light;
			if (isSky && !isMirror && !isDirt)
				light = GetSkyOrSun(view.place, direction, fine);
			else
			{
				vec3 seenShare, seenDirect;
				Collect(seen, view.place, direction, fine, matte, mirrored, seenShare, seenDirect, shadow);
				light = matte * seen.color + mirrored * seenShare + (shadow > 0.0 ? vec3(0.0) : seenDirect);
			}
			mirrored = !isUnderWater ? ofMirror : isMirror ? light / mirrorLikely : vec3(0.0);
			matte = isMirror ? vec3(0.0) : light * (isDirt ? dirt / dirtLikely : through / (1.0 - mirrorLikely - dirtLikely)) / color;
		}
		now = dot(noMatte ? matteAll.rgb : MixLight(matte, vec4(0.0), 1.0).rgb, BRIGHTNESS);
		if (!noMatte)
			matteAll = MixLight(matte, matteAll, MOST_PICTURES);
		mirroredAll = isUnderWater ? vec4(MixLight(mirrored, vec4(0.0), 1.0).rgb, noMirrored ? 0.0 : WAVE_PICTURES) : MixLight(mirrored, mirroredAll, mix(LEAST_PICTURES, MOST_PICTURES, clamp(rough * 1.5 - 0.1, 0.0, 1.0)));
	}
	imageStore(collected, pixel, vec4(direct, direct == vec3(0.0) ? -1.0 : shadow));		// for FILTER
	imageStore(seenFar, pixel, vec4(far));
	imageStore(seenNormal, pixel, vec4(PackNormal(on.normal), rough, kind));
	imageStore(matteLight, pixel, vec4(matteAll.rgb, PackPictures(matteAll.a, litBefore)));
	imageStore(mirroredLight, pixel, mirroredAll);
	imageStore(nowLight, pixel, vec4(now));
	imageStore(seenMotion, pixel, isInside ? vec4(atBefore * (vec2(view.AREA.zw) / vec2(last.AREA.zw)) - at, farBefore, 1.0) : vec4(0.0));
	imageStore(seenColor, pixel, vec4(ToNumbers(color), 0.0));
	imageStore(seenMirrored, pixel, vec4(ToNumbers(clamp(share, vec3(0.0), vec3(1.0))), 1.0));
}
#elif defined(AIR)
// Whether the sun gets to the air in front of every second pixel of every second row, only with haze. In LIVE this costs 1 ms even without it
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) * 2;
	uint viewNumber = FindView(uvec2(pixel));
	if (values.world.tree == 0ul || viewNumber == values.numViews)
		return;
	View view = values.views[viewNumber];
	StartRandom(uvec2(pixel));		// for the leaves on the way to the sun
	float size, spread;
	vec3 direction = GetRay(view, (vec2(uvec2(pixel) - view.AREA.xy) + values.jitter) / vec2(view.AREA.zw), size, spread);
	// Neighbours ask at places of their way that lie well apart, in each picture at others, and FILTER takes their mean (interleaved gradient noise, Jimenez, "Next Generation Post Processing in Call of Duty"). In a fixed grid one saw its blocks
	vec2 cell = vec2(gl_GlobalInvocationID.xy) + 5.588238 * float(chance & 63u);
	float order = fract(52.9829189 * fract(dot(cell, vec2(0.06711056, 0.00583715))));
	imageStore(seenColor, pixel, vec4(imageLoad(seenColor, pixel).rgb, GetSunInAir(view.place, direction, imageLoad(seenFar, pixel).r, order)));
}
#elif defined(FILTER)
// Neighbours that see the same thing share their light, each pass twice as far away as the one before (a trous, as in Schied and others, "Spatiotemporal Variance-Guided Filtering").
// The first one also makes the edges of shadows soft, by how far away is what throws them. The last one puts the picture together
const uint FILTERS = 5u;			// NUM_FILTERS in PathRenderer.cpp
const float UNSURE = 0.5, SUN_PICTURES = 12.0;

vec4 LoadOld(ivec2 pixel) { vec4 light = imageLoad(matteLight, pixel); return vec4(light.rgb, floor(light.a)); }
vec4 LoadMatte(ivec2 pixel) { return pass == 0u ? LoadOld(pixel) : (pass & 1u) != 0u ? imageLoad(matteOne, pixel) : imageLoad(matteOther, pixel); }
vec4 LoadMirrored(ivec2 pixel) { return pass == 0u ? imageLoad(mirroredLight, pixel) : (pass & 1u) != 0u ? imageLoad(mirroredOne, pixel) : imageLoad(mirroredOther, pixel); }

struct Seen { vec3 place, normal; float far, rough, kind, spread; };		// place: from the camera
Seen GetSeen(View view, ivec2 pixel)
{
	vec4 normal = imageLoad(seenNormal, pixel);
	Seen seen;
	float size;
	seen.far = imageLoad(seenFar, pixel).r;
	seen.place = GetRay(view, (vec2(uvec2(pixel) - view.AREA.xy) + values.jitter) / vec2(view.AREA.zw), size, seen.spread) * seen.far;
	seen.normal = UnpackNormal(normal.xy);
	seen.rough = normal.z;
	seen.kind = normal.w;
	return seen;
}
// Whether another pixel sees the same thing, from 0 to 1. step: how many pixels away
float GetSame(Seen here, Seen other, float step)
{
	if (abs(here.kind - other.kind) > 0.25)
		return 0.0;
	if (here.kind > 2.5)
		return 1.0;
	if (here.kind > 1.5)		// leaves lie in all directions
		return exp(-abs(here.far - other.far) / (here.far * 0.02 + 0.1));
	float away = abs(dot(other.place - here.place, here.normal));
	return exp(-away / (here.far * here.spread * step + 0.005)) * pow(max(dot(here.normal, other.normal), 0.0), 16.0);
}
bool IsInView(View view, ivec2 pixel) { return all(greaterThanEqual(pixel, ivec2(view.AREA.xy))) && all(lessThan(pixel, ivec2(view.AREA.xy + view.AREA.zw))); }

// What the neighbours know, a bit further away than the filter begins. edge: how wide the edges of the shadows are here, in pixels to each side of the middle.
// bright: how much light this picture alone has around here, and by how much that may be wrong
void AskNeighbours(View view, ivec2 pixel, Seen here, out float edge, out vec2 bright)
{
	float sumFar = 0.0, numShadows = 0.0, sum = 0.0, squares = 0.0, count = 0.0;
	// Each pixel asks others: with the same steps for all, one bright pixel would be seen as a grid of dots around it
	const ivec2 moved = ivec2(fract(52.9829189 * fract(0.06711056 * float(pixel.x) + 0.00583715 * float(pixel.y))) * 9.0) / ivec2(1, 3) % 3 - 1;
	for (int i = 0; i < 49; i++)
	{
		ivec2 other = pixel + (ivec2(i % 7, i / 7) - 3) * 3 + moved;
		if (!IsInView(view, other))
			continue;
		float shadow = imageLoad(collected, other).a, same = other == pixel ? 1.0 : GetSame(here, GetSeen(view, other), 6.0), now = imageLoad(nowLight, other).r;
		if (shadow > 0.0)
		{
			sumFar += log2(shadow);
			numShadows++;
		}
		sum += now * same;
		squares += now * now * same;
		count += same;
	}
	edge = here.kind < 1.5 && numShadows > 0.0 ? exp2(sumFar / numShadows) * GetSunSize() * 0.5 / (here.far * here.spread) : 0.0;		// half of it: the rays already make the edge soft, and SMOOTH takes the rest of the noise
	bright.x = sum / count;
	bright.y = count < 12.0 ? 1.0e6 : UNSURE * sqrt(max(squares / count - bright.x * bright.x, 0.0) / count) + 0.05 * bright.x;
}
// How much of the sun is there. -1: it faces away
float LoadLit(ivec2 pixel)
{
	if (pass > 0u)
		return LoadMirrored(pixel).a;
	float shadow = imageLoad(collected, pixel).a;
	return shadow < 0.0 ? -1.0 : shadow > 0.0 ? 0.0 : 1.0;
}

void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, ivec2(values.SIZE))))
		return;
	uint viewNumber = FindView(uvec2(pixel));
	vec4 matte = LoadMatte(pixel), mirrored = LoadMirrored(pixel);
	if (pass == 1u)			// the next picture begins with this
	{
		imageStore(matteLight, pixel, vec4(matte.rgb, PackPictures(floor(imageLoad(matteLight, pixel).a), mirrored.a)));		// mirrored.a: how much sun there is, from the first pass
		imageStore(mirroredLight, pixel, vec4(mirrored.rgb, imageLoad(mirroredLight, pixel).a));
	}
	if (viewNumber < values.numViews)
	{
		View view = values.views[viewNumber];
		Seen here = GetSeen(view, pixel);
		int step = 1 << pass;
		vec4 share = imageLoad(seenMirrored, pixel);
		bool isMirrored = share.g > 0.0;
		vec2 around = vec2(0.0);
		if (pass == 0u)
		{
			float edge;
			AskNeighbours(view, pixel, here, edge, around);
			share.a = min(edge / 16.0, 1.0);
			imageStore(seenMirrored, pixel, share);
			mirrored.a = LoadLit(pixel);
		}
		bool isEdge = mirrored.a >= 0.0 && share.a * 16.0 > (pass == 0u ? 0.7 : 1.5 * float(step));
		if (here.kind < 2.5 || isMirrored)
		{
			const float NEAR[3] = float[3](0.375, 0.25, 0.0625);
			float bright = dot(matte.rgb, BRIGHTNESS), mirroredBright = dot(mirrored.rgb, BRIGHTNESS), sum = 0.0, squares = 0.0, sumMirrored = 0.0, first = 0.0, second = 0.0, count = 0.0;
			// With the light of few pictures the few bright pixels are as right as the many dark ones
			float tolerance = 1.0 / (max(4.0, 32.0 / max(floor(imageLoad(matteLight, pixel).a), 1.0)) * sqrt(max(matte.a, 0.0)) + 0.02 * bright + 1.0e-4);
			// What is mirrored as in a mirror is sharp. Not in the first pictures of something that has just come into view, they would be nothing but noise
			float pictures = imageLoad(mirroredLight, pixel).a, reach = max(1.0 + 24.0 * here.rough * here.rough, pictures > 0.0 ? 16.0 / (pictures * pictures) : 1.0), farMirrored = float(step) > reach ? 0.0 : 1.0;
			// Far away a pixel has many waves in it, and without old light they are nothing but noise. From the side they are lines, so there the light is spread along them. The size of a pixel on the water, in meters, says how far
			bool isWater = isMirrored && here.rough < WATER_ROUGH + 0.005, isAlong = isWater && float(step) < here.far * here.far * here.spread / max(abs(here.place.y), 0.01) * 25.0;
			vec3 all = vec3(0.0), allMirrored = vec3(0.0);
			float doubt = 0.0, jumps = 0.0, lit = 0.0, sumLit = 0.0, own = mirrored.a, litAround = 0.0, numAround = 0.0;
			for (int i = 0; i < 25; i++)
			{
				ivec2 way = ivec2(i % 5, i / 5) - 2, other = pixel + way * step;
				if (!IsInView(view, other))
					continue;
				Seen seen = GetSeen(view, other);
				float same = way == ivec2(0) ? 1.0 : GetSame(here, seen, float(step) * 2.0);
				bool isSameWater = isWater && seen.rough < WATER_ROUGH + 0.005 && seen.kind < 2.5;		// whatever the ground under it looks like
				if (same < 0.001 && !isSameWater)
					continue;
				vec4 light = LoadMatte(other);
				float otherBright = dot(light.rgb, BRIGHTNESS), weight = same * NEAR[abs(way.x)] * NEAR[abs(way.y)];
				first += otherBright * same;
				second += otherBright * otherBright * same;
				count += same;
				if (isEdge || (pass == 0u && own >= 0.0))
				{
					float otherLit = LoadLit(other);
					litAround += otherLit < 0.0 ? 0.0 : otherLit * same;
					numAround += otherLit < 0.0 ? 0.0 : same;
					lit += otherLit < 0.0 ? 0.0 : otherLit * weight;
					sumLit += otherLit < 0.0 ? 0.0 : weight;
				}
				// A pixel of water has only one of both lights (LIVE)
				float weightMatte = pass == 0u ? (light.a > 0.0 ? weight : 0.0) : weight * exp(-abs(otherBright - bright) * tolerance);
				all += light.rgb * weightMatte;
				jumps += light.a * weightMatte * weightMatte;
				sum += weightMatte;
				squares += weightMatte * weightMatte;
				if (isMirrored && (farMirrored > 0.0 || way == ivec2(0) || (isAlong && way.y == 0)))
				{
					vec4 otherMirrored = LoadMirrored(other);
					float weightMirrored = pass == 0u && otherMirrored.a <= 0.0 ? 0.0 : isSameWater ? NEAR[abs(way.x)] * NEAR[abs(way.y)] : weight * exp(-abs(seen.rough - here.rough) * 10.0);
					allMirrored += otherMirrored.rgb * weightMirrored;
					sumMirrored += weightMirrored;
				}
			}
			sum = max(sum, 1.0e-6);
			matte.rgb = all / sum;
			if (pass == 0u)
			{
				// Old light goes when this picture says that it cannot be right: the road behind a car was dark when it came into view, and a mean keeps that for long
				float old = dot(matte.rgb, BRIGHTNESS), now = clamp(old, around.x - around.y, around.x + around.y);
				// Neighbours ask other pixels, so their limits differ. The next passes have to even that out: they took it for right, and the shadow behind a car was a chessboard
				if (now != old)
					doubt = around.y + abs(now - old);
				matte.rgb = old > 1.0e-5 ? matte.rgb * (now / old) : vec3(now);
			}
			if (isEdge)
				mirrored.a = lit / sumLit;
			if (pass == 0u && own >= 0.0)
			{
				// Far away many leaves and gaps lie in one pixel, and one ray says only yes or no. So the last pictures count too, but never more than the neighbours show just now:
				// where all of them are in the sun or all in the shadow nothing stays. Near the camera a leaf is larger than a pixel, and there the edge of the shadow of a car would lag
				float old = imageLoad(matteLight, pixel).a, pictures = min(floor(old), mix(1.0, SUN_PICTURES, smoothstep(20.0, 60.0, here.far))), middle = litAround / max(numAround, 1.0e-6), wide = sqrt(max(middle - middle * middle, 0.0));
				if (pictures > 1.0)
					mirrored.a = mix(clamp(UnpackLit(old), middle - wide, middle + wide), mirrored.a, 1.0 / pictures);
			}
			if (pass == 0u)
				matte.a = max(second / count - first * first / (count * count), 0.0) * squares / (sum * sum) + doubt * doubt;
			else
				matte.a = jumps / (sum * sum);
			if (isMirrored)
				mirrored.rgb = allMirrored / max(sumMirrored, 1.0e-6);
		}
		else if (pass == 0u)
			matte.a = 0.0;
		if (pass == FILTERS - 1u)
		{
			vec4 glow = imageLoad(glowLight, pixel);
			vec3 light = (matte.rgb * ToLight(imageLoad(seenColor, pixel).rgb) + mirrored.rgb * ToLight(share.rgb) + imageLoad(collected, pixel).rgb * max(mirrored.a, 0.0)) * glow.a + glow.rgb;
			float size, spread, far = imageLoad(seenFar, pixel).r, inAir = 0.0;
			if (values.sky.haze > 0.0)
			{
				float here = far > 0.0 ? min(far, AIR_REACH) : AIR_REACH, sum = 0.0;
				for (int i = 0; i < 36; i++)
				{
					ivec2 step = ivec2(i % 6, i / 6), start = pixel / 2 * 2 - 4, other = clamp(start + step * 2, ivec2(view.AREA.xy), ivec2(view.AREA.xy + view.AREA.zw) - 1) / 2 * 2;		// those of AIR
					float there = imageLoad(seenFar, other).r, weight = max(1.0 - abs((there > 0.0 ? min(there, AIR_REACH) : AIR_REACH) - here) / here * 5.0, 0.0) + 0.001;
					vec2 near = max(1.0 - abs(vec2(start + step * 2 - pixel)) / 6.0, vec2(0.0));
					weight *= near.x * near.y;
					inAir += imageLoad(seenColor, other).a * weight;
					sum += weight;
				}
				inAir = GetDeeper(inAir / sum, inAir / sum);
			}
			light = AddAir(light, GetRay(view, (vec2(uvec2(pixel) - view.AREA.xy) + values.jitter) / vec2(view.AREA.zw), size, spread), far, inAir);
			imageStore(matteOne, pixel, vec4(min(light, vec3(30000.0)), 1.0));
			return;
		}
	}
	else if (pass == FILTERS - 1u)
		matte = vec4(0.0);
	if ((pass & 1u) == 0u)
	{
		imageStore(matteOne, pixel, matte);
		imageStore(mirroredOne, pixel, mirrored);
	}
	else
	{
		imageStore(matteOther, pixel, matte);
		imageStore(mirroredOther, pixel, mirrored);
	}
}
#elif defined(SMOOTH)
// Each picture sends its rays through another place of the pixels, and here they come together over time. That makes edges smooth, and leaves half there where they are
const float WORTH = 16.0;			// this many rays, once nothing moves and the still picture begins
const float MOST_PICTURES = 8.0, FEW_PICTURES = 1.5, WIDE = 0.9;

// Bright light weighs less, or one bright ray would make steps again. And as brightness and two colours, where a box fits closer
float exposure;
vec3 Press(vec3 light)
{
	light /= 1.0 + dot(light, BRIGHTNESS) * exposure;
	return vec3(dot(light, vec3(0.25, 0.5, 0.25)), dot(light, vec3(0.5, 0.0, -0.5)), dot(light, vec3(-0.25, 0.5, -0.25)));
}
vec3 Release(vec3 pressed)
{
	vec3 light = max(vec3(pressed.x + pressed.y - pressed.z, pressed.x + pressed.z, pressed.x - pressed.y - pressed.z), vec3(0.0));
	return light / max(1.0 - dot(light, BRIGHTNESS) * exposure, 0.001);
}
// Between the pixels, without getting softer each time: Catmull-Rom. a: how many pictures, 0: outside
vec4 LoadBefore(View view, vec2 at)
{
	vec2 first = floor(at), part = at - first;
	vec2 weights[4] = vec2[4](part * (-0.5 + part * (1.0 - 0.5 * part)), 1.0 + part * part * (-2.5 + 1.5 * part), part * (0.5 + part * (2.0 - 1.5 * part)), part * part * (-0.5 + 0.5 * part));
	ivec2 most = ivec2(view.area.zw) - 1;
	vec4 all = vec4(0.0);
	for (int i = 0; i < 16; i++)
	{
		ivec2 way = ivec2(i & 3, i >> 2);
		vec4 light = imageLoad(smoothLightBefore, ivec2(view.area.xy) + clamp(ivec2(first) + way - 1, ivec2(0), most));
		all += vec4(Press(light.rgb), light.a) * weights[way.x].x * weights[way.y].y;
	}
	return all;
}
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, ivec2(values.size))))
		return;
	uint viewNumber = FindView(uvec2(pixel));
	if (viewNumber == values.numViews)
	{
		imageStore(collected, pixel, vec4(0.0, 0.0, 0.0, 1.0));
		imageStore(smoothLight, pixel, vec4(0.0));
		return;
	}
	View view = values.views[viewNumber];
	exposure = values.sky.exposure * 0.3;
	const vec2 at = vec2(uvec2(pixel) - view.area.xy), ratio = vec2(view.drawn.zw) / vec2(view.area.zw), drawnAt = at * ratio;
	const ivec2 first = ivec2(view.drawn.xy), last = first + ivec2(view.drawn.zw) - 1, near = min(first + ivec2(round(drawnAt)), last);
	vec3 now = vec3(0.0), sum = vec3(0.0), squares = vec3(0.0);
	float weights = 0.0, count = 0.0, nearest = imageLoad(seenFar, near).r * 0.95;
	vec4 motion = imageLoad(seenMotion, near);
	nearest = nearest > 0.0 ? nearest : FAR;
	for (int i = 0; i < 9; i++)
	{
		ivec2 other = near + ivec2(i % 3, i / 3) - 1;
		if (any(lessThan(other, first)) || any(greaterThan(other, last)))
			continue;
		vec3 light = Press(imageLoad(matteOne, other).rgb);
		vec2 away = (vec2(other - first) + values.jitter - drawnAt) / ratio;
		float weight = exp(-dot(away, away) * 2.3), far = imageLoad(seenFar, other).r;
		now += light * weight;
		weights += weight;
		sum += light;
		squares += light * light;
		count++;
		// An edge moves with what is in front. Only an edge: on one thing the nearest neighbour is always to the same side, and that adds up
		if (far > 0.0 && far < nearest)
		{
			nearest = far;
			motion = imageLoad(seenMotion, other);
		}
	}
	vec4 before = vec4(0.0);
	if (motion.w > 0.0)
		before = LoadBefore(view, at + motion.xy / ratio);
	// Where the drawn picture is smaller, not each one has something for this pixel
	// Smoke, drops and stones fly in another way than what is behind them, and would only be smeared
	float share = clamp(weights, 0.01, 1.0), most = mix(FEW_PICTURES, MOST_PICTURES, imageLoad(glowLight, near).a), pictures = clamp(before.a, 0.0, most - share) + share;
	now /= max(weights, 1.0e-12);
	// What was before has to be like something around here, else something else was there
	vec3 middle = sum / count, wide = sqrt(max(squares / count - middle * middle, vec3(0.0))) * WIDE;
	vec3 way = before.xyz - middle, parts = abs(way) / max(wide, vec3(1.0e-5));
	before.xyz = middle + way / max(max(max(parts.x, parts.y), parts.z), 1.0);
	vec3 light = min(Release(mix(before.xyz, now, share / pictures)), vec3(30000.0));
	if (any(isnan(light)))
		light = vec3(0.0);
	imageStore(smoothLight, pixel, vec4(light, pictures));
	imageStore(collected, pixel, vec4(light, 1.0) * WORTH);
}
#elif defined(FENCES)
// The wires of fences, as thick in each pixel as their part of it. No rays: LIVE knows where a fence is and its light, and the rest is in the texture
const float WORTH = 16.0;		// as in SMOOTH
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	uint viewNumber = FindView(uvec2(pixel));
	if (any(greaterThanEqual(pixel, ivec2(values.size))) || viewNumber >= values.numViews)
		return;
	View view = values.views[viewNumber];
	const vec2 at = vec2(uvec2(pixel) - view.area.xy), from = at * vec2(view.drawn.zw) / vec2(view.area.zw) - values.jitter, part = fract(from);
	const ivec2 first = ivec2(view.drawn.xy), last = first + ivec2(view.drawn.zw) - 1;
	float size, spread, covered = 0.0, alpha = 0.0;
	vec3 direction = GetRay(view, at / vec2(view.area.zw), size, spread), sum = vec3(0.0), color = vec3(0.0);
	uvec2 known = uvec2(0u);
	for (int i = 0; i < 4; i++)
	{
		const ivec2 way = ivec2(i & 1, i >> 1), other = clamp(first + ivec2(floor(from)) + way, first, last);
		uvec4 wires = imageLoad(seenWires, other);
		if (wires.x == 0u)
			continue;
		if (wires.xy != known)
		{
			known = wires.xy;
			alpha = 0.0;
			// Where this pixel looks through the fence. Its next triangle goes on with the same picture
			Triangle on = GetTriangle(wires.x - 1u, wires.y);
			float towards = dot(on.normal, direction), distance = dot(on.normal, on.a - view.place) / (abs(towards) > 1.0e-9 ? towards : 1.0e-9);
			if (distance > 0.0 && distance < FAR)
			{
				vec3 offset = view.place + direction * distance - on.a;
				float scale = 1.0 / dot(on.normal, on.normal);
				vec2 place = vec2(dot(cross(offset, on.c), on.normal), dot(cross(on.b, offset), on.normal)) * scale;
				alpha = ReadTexture(on, place, direction, distance * spread, on.material.slot).a;
				color = ToLight(ReadTexture(on, place, direction, distance * spread, on.material.slot + 1u).rgb) * vec3(unpackHalf2x16(wires.z), unpackHalf2x16(wires.w).x);
				color = AddAir(color, direction, distance, imageLoad(seenColor, other / 2 * 2).a);
			}
		}
		float weight = (way.x != 0 ? part.x : 1.0 - part.x) * (way.y != 0 ? part.y : 1.0 - part.y) * alpha * unpackHalf2x16(wires.w).y;
		sum += color * weight;
		covered += weight;
	}
	if (covered > 0.0)
	{
		vec4 all = imageLoad(collected, pixel);
		imageStore(collected, pixel, vec4(all.rgb / max(all.a, 1.0e-6) * (1.0 - covered) + sum, 1.0) * WORTH);
	}
}
#elif defined(SHOW)
// 1: normals, 2: colours, 3: roughness (red) and what is mirrored (green), 4: motion, grey is none, 5: whether the last picture had the same thing where the motion leads.
// Green: yes, red: no, so it was behind something or the motion is wrong, blue: it was outside
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, ivec2(values.size))))
		return;
	const ivec2 shown = pixel;
	pixel = min(ivec2((vec2(pixel) + 0.5) * vec2(values.SIZE) / vec2(values.size)), ivec2(values.SIZE) - 1);
	vec4 normal = imageLoad(seenNormal, pixel), motion = imageLoad(seenMotion, pixel);
	vec3 color = vec3(0.0);
	if (show == 1u)
		color = UnpackNormal(normal.xy) * 0.5 + 0.5;
	else if (show == 2u)
		color = imageLoad(seenColor, pixel).rgb;
	else if (show == 3u)
		color = vec3(normal.z, imageLoad(seenMirrored, pixel).g, 0.0);
	else if (show == 4u)
		color = vec3(clamp(motion.xy * 0.02 + 0.5, 0.0, 1.0), 0.5);
	else if (motion.w == 0.0)
		color = vec3(0.0, 0.0, 1.0);
	else
	{
		// One of the four around it is enough. On what lies flat a pixel reaches far, up to that much is no difference
		uint viewNumber = FindView(uvec2(pixel));
		View view = values.views[viewNumber];
		float size, spread;
		vec3 direction = GetRay(view, vec2(uvec2(pixel) - view.AREA.xy) / vec2(view.AREA.zw), size, spread);
		float most = max(0.01, spread / max(abs(dot(UnpackNormal(normal.xy), direction)), 0.001));
		ivec2 first = ivec2(floor(vec2(pixel) + motion.xy));
		float least = 1.0;
		for (int i = 0; i < 4; i++)
		{
			float far = imageLoad(seenFarBefore, clamp(first + ivec2(i & 1, i >> 1), ivec2(0), ivec2(values.SIZE) - 1)).r;
			least = min(least, abs(far - motion.z) / max(motion.z, 0.01));
		}
		color = least < most ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
	}
	imageStore(picture, shown, vec4(color, 1.0));
}
#elif defined(MEASURE)
// A group for each view. Places all over it are enough
const uint MEASURED = 32u;		// in a row
shared float sums[64];
void main()
{
	uint viewNumber = gl_WorkGroupID.x, here = gl_LocalInvocationIndex;
	uvec4 area = values.views[viewNumber].area;
	float sum = 0.0;
	for (uint i = here; i < MEASURED * MEASURED; i += 64u)
	{
		vec4 all = imageLoad(collected, ivec2(area.xy + (uvec2(i % MEASURED, i / MEASURED) * 2u + 1u) * area.zw / (MEASURED * 2u)));
		sum += log2(clamp(dot(all.rgb, vec3(0.2126, 0.7152, 0.0722)) / max(all.a, 1.0) * values.sky.exposure, 0.002, 2.0));
	}
	sums[here] = sum;
	barrier();
	if (here != 0u)
		return;
	sum = 0.0;
	for (int i = 0; i < 64; i++)
		sum += sums[i];
	sum /= float(MEASURED * MEASURED);
	eyes.bright[viewNumber] = share < 1.0 ? mix(eyes.bright[viewNumber], sum, share) : sum;
}
#elif defined(DEVELOP)
void main()
{
	uvec2 pixel = gl_GlobalInvocationID.xy;
	if (any(greaterThanEqual(pixel, values.size)))
		return;
	uint viewNumber = FindView(pixel);
	vec3 light = vec3(0.0);
	if (viewNumber < values.numViews)
	{
		// Eyes get used to a dark forest and to bright snow, but not all the way: it is still a dark forest
		const float MIDDLE = -3.3, USED = 0.5, MOST_DARKER = -1.0, MOST_BRIGHTER = 2.0;
		vec4 all = imageLoad(collected, ivec2(pixel));
		light = all.rgb / all.a * values.sky.exposure * exp2(clamp((MIDDLE - eyes.bright[viewNumber]) * USED, MOST_DARKER, MOST_BRIGHTER));
	}
	imageStore(picture, ivec2(pixel), vec4(ToNumbers(ToFilm(light)), 1.0));
}
#else
void main()
{
	uvec2 pixel = gl_GlobalInvocationID.xy;
	if (any(greaterThanEqual(pixel, values.size)))
		return;
	uint viewNumber = FindView(pixel);
	if (viewNumber == values.numViews)
		return;
	View view = values.views[viewNumber];
	StartRandom(pixel);
	vec4 all = pass > 0u ? imageLoad(collected, ivec2(pixel)) : vec4(0.0);
	// As in Direct3D 9, the middle of a pixel is where its number is, not half a pixel further
	for (int i = 0; i < SAMPLES; i++)
		all += vec4(GetLight(viewNumber, view, (vec2(pixel - view.area.xy) - 0.5 + vec2(GetRandom(), GetRandom())) / vec2(view.area.zw)), 1.0);
	imageStore(collected, ivec2(pixel), all);
}
#endif
