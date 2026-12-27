// How much of the sky is hidden by what is close, from the depth of the picture (occlusion.h). tools/shaders.sh makes OcclusionShaders.h from this file: the text for
// OpenGL and SPIR-V for Vulkan. In both the first line of a picture is the upper one.
layout(std140 BLOCK_PLACE) uniform Occlusion
{
	vec4 volume;	// half of the width and the height that the view sees at a distance of 1, then the two numbers of the projection: depth = z + w / distance
	vec4 area;		// of the view in the depth, pixels: left, top, width, height
	vec4 look;		// how far away things have an effect, how strong it is, the distance from which it fades and 1 / the length of that
	vec4 scale;		// pixels of the picture for one of the depth
};
layout(FIRST_PLACE) uniform sampler2D depths;
layout(SECOND_PLACE) uniform sampler2D hidden;
layout(location = 0) out vec4 color;

float GetDepth(ivec2 p) { return texelFetch(depths, clamp(p, ivec2(area.xy), ivec2(area.xy + area.zw) - 1), 0).x; }
float GetDistance(float depth) { return volume.w / (depth - volume.z); }
vec3 GetPlace(ivec2 p)
{
	vec2 side = (vec2(p) + 0.5 - area.xy) / area.zw * 2.0 - 1.0;
	return vec3(side.x * volume.x, -side.y * volume.y, 1.0) * GetDistance(GetDepth(p));
}
// To the neighbour on the side where the surface goes on
vec3 GetStep(ivec2 p, ivec2 side, vec3 place)
{
	vec3 after = GetPlace(p + side) - place, before = place - GetPlace(p - side);
	return abs(after.z) < abs(before.z) ? after : before;
}
float GetSlope(ivec2 p, ivec2 side, float depth)
{
	float after = GetDepth(p + side) - depth, before = depth - GetDepth(p - side);
	return abs(after) < abs(before) ? after : before;
}

#ifdef FIND
// Half as wide and high as the depth. Points on a spiral, turned differently for each of 4x4 pixels, which the second shader mixes
void main()
{
	const int POINTS = 12;
	ivec2 p = ivec2(gl_FragCoord.xy) * 2;
	vec3 place = GetPlace(p);
	color = vec4(1.0);
	float pixels = look.x * area.w * 0.5 / (volume.y * place.z);
	if (place.z > look.z + 1.0 / look.w || pixels < 1.5)
		return;
	pixels = min(pixels, area.w * 0.2);
	vec3 normal = normalize(cross(GetStep(p, ivec2(0, 1), place), GetStep(p, ivec2(1, 0), place)));
	if (dot(normal, place) > 0.0)
		normal = -normal;
	ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
	int order = (cell.x ^ cell.y) * 4 + cell.y;		// 0 to 15, each once
	order = ((order * 7) & 15);
	float turn = float(order) * 0.39269908, sum = 0.0, size = look.x * look.x;
	for (int i = 0; i < POINTS; i++)
	{
		float part = (float(i) + (float(order) + 0.5) / 16.0) / float(POINTS), angle = part * 31.415927 + turn;
		vec3 other = GetPlace(p + ivec2(vec2(cos(angle), sin(angle)) * (part * pixels + 1.0))) - place;
		float square = dot(other, other), above = dot(other, normal) - 0.01 - 0.002 * place.z, reach = max(0.0, 1.0 - square / size);
		sum += reach * reach * max(0.0, above / sqrt(square + 0.0001));
	}
	color = vec4(vec3(max(0.0, 1.0 - sum * 4.0 / float(POINTS))), 1.0);
}
#else
// The mean of 4x4 of them on the same surface. The picture is multiplied by the result
void main()
{
	ivec2 p = ivec2(gl_FragCoord.xy / scale.x);
	float depth = GetDepth(p), distance = GetDistance(depth);
	if (depth >= 1.0 || distance > look.z + 1.0 / look.w)
		discard;
	vec2 slope = vec2(GetSlope(p, ivec2(1, 0), depth), GetSlope(p, ivec2(0, 1), depth));
	float sum = 0.0, weights = 0.0;
	ivec2 first = (p - 3 + (p & 1)) / 2;
	for (int i = 0; i < 16; i++)
	{
		ivec2 half_ = first + ivec2(i & 3, i >> 2), other = clamp(half_ * 2, ivec2(area.xy), ivec2(area.xy + area.zw) - 1);
		// The depth of a flat surface changes evenly over the picture
		float off = abs(GetDepth(other) - depth - dot(slope, vec2(other - p))) * distance * distance / abs(volume.w);
		float weight = max(0.0, 1.0 - off * 8.0) + 0.0001;
		sum += texelFetch(hidden, other / 2, 0).x * weight;
		weights += weight;
	}
	float fade = clamp(1.0 - (distance - look.z) * look.w, 0.0, 1.0);
	color = vec4(vec3(1.0 - (1.0 - sum / weights) * look.y * fade), 1.0);
}
#endif
