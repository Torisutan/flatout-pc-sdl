// Sunbeams (air.h). tools/shaders.sh makes AirShaders.h from this file.
// FIND: how much of the air in front of a pixel is in the sun, half as wide and high as the depth. USE: the haze that comes from that, over the picture
layout(std140 BLOCK_PLACE) uniform Air
{
	mat4 camera;
	mat4 toMap[3];
	vec4 tiles[3];
	vec4 volume;
	vec4 area;
	vec4 look;
	vec4 sun;
	vec4 toSun;
};
layout(FIRST_PLACE) uniform sampler2D first;		// the depth, or the map of the movement
layout(SECOND_PLACE) uniform sampler2D second;		// what FIND has found
layout(location = 0) out vec4 color;

float GetDistance(ivec2 p)
{
	vec4 there = texelFetch(first, clamp(p, ivec2(area.xy), ivec2(area.xy + area.zw) - 1), 0);
	return look.y > 0.0 ? there.z : volume.w / (there.x - volume.z);
}
vec3 GetRay(vec2 p)		// to a distance of 1 along the view
{
	vec2 side = (p - area.xy) / area.zw * 2.0 - 1.0;
	return mat3(camera) * vec3(side.x * volume.x, -side.y * volume.y, 1.0);
}

#ifdef FIND
#ifdef VULKAN
layout(THIRD_PLACE) uniform sampler2D third;		// all maps in one picture
float ReadMap(int map, vec2 at, float depth) { return textureLod(third, tiles[map].xy + at * tiles[map].zw, 0.0).x >= depth ? 1.0 : 0.0; }
#else
layout(THIRD_PLACE) uniform sampler2DArrayShadow third;
float ReadMap(int map, vec2 at, float depth) { return texture(third, vec4(at, tiles[map].x, depth)); }
#endif
const int STEPS = 24;
const float HIGH = 30.0;		// meters. The haze gets thinner above the camera
float GetSun(vec3 place)
{
	for (int i = 0; i < 3; i++)
	{
		vec3 p = (toMap[i] * vec4(place, 1.0)).xyz;
		if (max(abs(p.x), abs(p.y)) < 0.98)
			return p.z >= 1.0 ? 1.0 : ReadMap(i, vec2(0.5 + 0.5 * p.x, 0.5 - 0.5 * p.y), p.z);
	}
	return 1.0;
}
void main()
{
	ivec2 p = ivec2(gl_FragCoord.xy) * 2, cell = ivec2(gl_FragCoord.xy) & 3;
	vec3 ray = GetRay(vec2(p) + 0.5);
	float end = min(GetDistance(p), look.w), sum = 0.0;
	// Each of 4x4 pixels begins at another place, which USE mixes, and all move on with each picture
	float order = fract((float((((cell.x ^ cell.y) * 4 + cell.y) * 7) & 15) + 0.5) / 16.0 + look.z * 0.61803399);
	for (int i = 0; i < STEPS; i++)
	{
		// Closer together near the camera, where the beams are thin
		float part = (float(i) + order) / float(STEPS);
		vec3 way = ray * (end * part * part);
		sum += GetSun(camera[3].xyz + way) * part * 2.0 * exp(-max(way.y, 0.0) / HIGH);
	}
	// Air that is in the sun all the way is as clear as the game shows it, or everything would be behind a veil. So shade counts more than it should
	sum /= float(STEPS);
	color = vec4(vec3(sum * mix(sum, 1.0, 0.3) * end / look.w), 1.0);
}
#endif
#ifdef USE
const float FORWARD = 0.65, SIDEWAYS = 0.03;
// The mean of 4x4 of them that are about as far away
void main()
{
	ivec2 p = ivec2(gl_FragCoord.xy / look.x);
	float distance = min(GetDistance(p), look.w), sum = 0.0, weights = 0.0;
	ivec2 start = (p - 3 + (p & 1)) / 2;
	for (int i = 0; i < 16; i++)
	{
		ivec2 other = clamp((start + ivec2(i & 3, i >> 2)) * 2, ivec2(area.xy), ivec2(area.xy + area.zw) - 1);
		float weight = max(0.0, 1.0 - abs(min(GetDistance(other), look.w) - distance) / distance * 5.0) + 0.0001;
		sum += texelFetch(second, other / 2, 0).x * weight;
		weights += weight;
	}
	float towards = dot(normalize(GetRay(gl_FragCoord.xy / look.x)), toSun.xyz);		// to the sun 1
	float share = pow((1.0 - FORWARD) * (1.0 - FORWARD) / (1.0 + FORWARD * FORWARD - 2.0 * FORWARD * towards), 1.5) + SIDEWAYS;
	float haze = 1.0 - exp(-sum / weights * share * sun.w * 3.0);
	color = vec4(sun.xyz / max(max(max(sun.x, sun.y), sun.z), 0.001) * haze, haze);
}
#endif
