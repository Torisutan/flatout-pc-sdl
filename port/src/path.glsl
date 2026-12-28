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

struct Vertex { vec3 place; vec2 uv; };
struct Material { uint slot; uint flags; float cut; };		// MaterialValues in PathWorld.cpp
const uint TWO_SIDES = 1u, MIXED = 2u;						// PathMaterial in pathscene.h, then 4 and 8 for clamped u and v
layout(buffer_reference, scalar) readonly buffer Vertices { Vertex v[]; };
layout(buffer_reference, scalar) readonly buffer Numbers { uint n[]; };
layout(buffer_reference, scalar) readonly buffer Materials { Material m[]; };
struct World												// WorldValues in PathWorld.h
{
	uint64_t tree;
	Vertices vertices;
	Numbers indices, triangleMaterials;
	Materials materials;
	uint firstOpen, unused;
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
Triangle GetTriangle(uint number)
{
	Vertex a = values.world.vertices.v[values.world.indices.n[number * 3]], b = values.world.vertices.v[values.world.indices.n[number * 3 + 1]], c = values.world.vertices.v[values.world.indices.n[number * 3 + 2]];
	Triangle found = Triangle(a.place, b.place - a.place, c.place - a.place, a.uv, b.uv - a.uv, c.uv - a.uv, vec3(0.0), values.world.materials.m[values.world.triangleMaterials.n[number]]);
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

uint GetNumber(uint geometry, uint primitive) { return primitive + geometry * values.world.firstOpen; }

struct Hit { uint number; vec2 at; float distance; };
// spread: how much wider the ray gets with each meter. isCamera: what has one side is not there from behind
bool Trace(vec3 from, vec3 direction, float nearest, float spread, bool isCamera, out Hit hit)
{
	for (int i = 0; i < 16; i++)
	{
		rayQueryEXT query;
		rayQueryInitializeEXT(query, accelerationStructureEXT(values.world.tree), 0, 0xFF, from, nearest, direction, FAR);
		while (rayQueryProceedEXT(query))
		{
			uint number = GetNumber(rayQueryGetIntersectionGeometryIndexEXT(query, false), rayQueryGetIntersectionPrimitiveIndexEXT(query, false));
			Triangle on = GetTriangle(number);
			if (isCamera && (on.material.flags & TWO_SIDES) == 0 && dot(on.normal, direction) > 0.0)
				continue;
			float alpha = ReadTexture(on, rayQueryGetIntersectionBarycentricsEXT(query, false), direction, rayQueryGetIntersectionTEXT(query, false) * spread, on.material.slot).a;
			// Half of the rays go through what is half there
			if (alpha > on.material.cut && ((on.material.flags & MIXED) == 0 || alpha > GetRandomOf(number)))
				rayQueryConfirmIntersectionEXT(query);
		}
		if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT)
			return false;
		hit = Hit(GetNumber(rayQueryGetIntersectionGeometryIndexEXT(query, true), rayQueryGetIntersectionPrimitiveIndexEXT(query, true)), rayQueryGetIntersectionBarycentricsEXT(query, true), rayQueryGetIntersectionTEXT(query, true));
		if (!isCamera)
			return true;
		Triangle on = GetTriangle(hit.number);
		if ((on.material.flags & TWO_SIDES) != 0 || dot(on.normal, direction) <= 0.0)
			return true;
		nearest = hit.distance * 1.00001 + 0.0001;
	}
	return false;
}

vec3 ToNumbers(vec3 light) { return mix(light * 12.92, 1.055 * pow(light, vec3(1.0 / 2.4)) - 0.055, greaterThan(light, vec3(0.0031308))); }

vec3 GetLight(View view, vec2 at)
{
	vec3 direction = view.corner + view.right * at.x + view.down * at.y;
	float size = length(direction);
	direction /= size;
	Hit hit;
	float spread = length(view.down) / float(view.area.w) / size;
	if (values.world.tree == 0ul || !Trace(view.place, direction, view.near * size, spread, true, hit))
		return vec3(0.35, 0.5, 0.7);
	Triangle on = GetTriangle(hit.number);
	return ReadTexture(on, hit.at, direction, hit.distance * spread, on.material.slot + 1u).rgb;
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
			light += GetLight(view, (vec2(pixel - view.area.xy) - 0.5 + vec2(GetRandom(), GetRandom())) / vec2(view.area.zw)) / float(SAMPLES);
		break;
	}
	imageStore(picture, ivec2(pixel), vec4(ToNumbers(light), 1.0));
}
