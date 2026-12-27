// What the options of the picture make of the surfaces of a race, one source for all renderers. Surfaces.cpp chooses the kind for a shader of the game and gives the settings.
// OpenGL gets this text, with the settings as constants before it. For Vulkan tools/shaders.sh compiles it, and Surfaces.cpp writes the settings into the finished words.
// Kinds: GROUND, PAINTED. MIRRORS is defined when the surroundings are there and can be seen in the surface.
#ifdef VULKAN
layout(constant_id = 0) const int GLARE = 0;			// the colour of the vertices is a shine on the texture
layout(constant_id = 1) const int HAS_BUMPS = 0;		// the normal is wanted, for bumps or for the shine
layout(constant_id = 2) const int SHINES = 0;
layout(constant_id = 3) const float BUMPS = 0.0;		// heights in meters, of all that is between black and white: for the light
layout(constant_id = 4) const float SHIFT = 0.0;		// and for what is seen through the bumps
layout(constant_id = 5) const float ROUGHNESS = 1.0;	// MaterialValues in materials.h
layout(constant_id = 6) const float REFLECTANCE = 0.0;
layout(constant_id = 7) const float EDGE = 0.0;
layout(constant_id = 8) const float MIRROR = 0.0;
#define FROM(number) layout(location = number) in
#define TEXTURE(number) layout(set = 2, binding = number) uniform
#define BLOCK(number) layout(std140, set = 3, binding = number) uniform
layout(location = 0) out vec4 color;
#else
#define FROM(number) in
#define TEXTURE(number) uniform
#define BLOCK(number) layout(std140) uniform
out vec4 color;
#endif
const float BUMPS_END = 60.0, MOST_SHINE = 8.0, MIRROR_BLUR = 5.0;

FROM(0) vec4 d0;
FROM(2) vec4 c0t;
TEXTURE(0) sampler2D s0;
#ifdef GROUND
FROM(3) vec4 c1t;
TEXTURE(1) sampler2D s1;
TEXTURE(5) sampler2D sunMap;
#endif
#ifdef VULKAN
TEXTURE(4) sampler2DShadow shadowMaps;		// all maps in one picture
#else
uniform sampler2DArrayShadow shadowMaps;
#endif
#ifdef MIRRORS
TEXTURE(6) samplerCube surroundings;
#endif
// ShadowValues in shadows.h, for Vulkan GpuShadowValues
BLOCK(1) Shadows
{
	mat4 camera;
	mat4 toLight[6];
	vec4 volume;
	vec4 viewport;
	vec4 sunlight;
	vec4 light;
	vec4 under;
#ifdef VULKAN
	vec4 tiles[6];
	vec4 point;
#endif
};

// From 1/32 to 31/32, another one for each pixel of 4 x 4
float GetOrder()
{
	vec2 p = mod(floor(gl_FragCoord.xy), 4.0), q = floor(p * 0.5);
	p = mod(p, 2.0);
	return (4.0 * (2.0 * abs(p.x - p.y) + p.y) + 2.0 * abs(q.x - q.y) + q.y + 0.5) / 16.0;
}

// ---- Shadows. y goes down in the maps ----
#ifdef VULKAN
float ReadMap(int map, vec2 at, float depth) { return textureLod(shadowMaps, vec3(tiles[map].xy + at * tiles[map].zw, depth), 0.0); }
vec2 GetTexel(int map) { return point.xy / tiles[map].zw; }
#else
float ReadMap(int map, vec2 at, float depth) { return texture(shadowMaps, vec4(at, float(map) + sunlight.w, depth)); }
vec2 GetTexel(int map) { return 1.0 / vec2(textureSize(shadowMaps, 0).xy); }
#endif
// Read at 4 x 4 points, because the pattern of half transparent things in the maps repeats after 4 and so disappears
float GetSun(vec3 place, int first, int count, float outside)
{
	// Every pixel changes to the next map a little earlier or later, otherwise the edge between a sharp and a coarse one can be seen
	float border = 0.99 - 0.2 * GetOrder();
	for (int i = first; i < first + count; i++)
	{
		vec3 p = (toLight[i] * vec4(place, 1.0)).xyz;
		if (max(abs(p.x), abs(p.y)) > border || p.z >= 1.0)
			continue;
		vec2 texel = GetTexel(i), middle = vec2(0.5 + 0.5 * p.x, 0.5 - 0.5 * p.y) + 0.5 * texel;
		float sum = 0.0;
		for (float y = -1.5; y < 2.0; y += 1.0)
			for (float x = -1.5; x < 2.0; x += 1.0)
				sum += ReadMap(i, middle + vec2(x, y) * texel, p.z);
		return sum / 16.0;
	}
	return outside;
}
// How much light of the sky gets under cars and loose things. Each of the points asks for another height, so it goes over softly
float GetSky(vec3 place)
{
	vec3 p = (toLight[5] * vec4(place, 1.0)).xyz;
	float edge = max(abs(p.x), abs(p.y)), sum = 0.0;
	if (edge > 0.99)
		return 1.0;
	vec2 middle = vec2(0.5 + 0.5 * p.x, 0.5 - 0.5 * p.y);
	for (int i = 0; i < 16; i++)
	{
		float height = (float((i * 7) % 16) + 0.5) / 16.0;
		sum += ReadMap(5, middle + (vec2(float(i % 4), float(i / 4)) - 1.5) * under.x, p.z + height * under.y);
	}
	return 1.0 - under.z * (1.0 - sum / 16.0) * clamp((0.99 - edge) * 10.0, 0.0, 1.0);
}
vec3 GetSunDirection() { return -normalize(vec3(toLight[0][0].z, toLight[0][1].z, toLight[0][2].z)); }

// ---- The place of the pixel comes from where it is on the screen and how deep, so the shaders of the vertices stay those of the game ----
struct Pixel
{
	float m_depth;
	vec3 m_ray;		// from the camera to it, in the world
	vec3 m_place;
	float m_far;	// how far the shadows have gone over into the painted ones
};
Pixel GetPixel()
{
	Pixel here;
	here.m_depth = 1.0 / gl_FragCoord.w;
	vec2 onScreen = (gl_FragCoord.xy - viewport.xy) * volume.zw * 2.0 - 1.0;
	vec3 inView = vec3(vec2(onScreen.x, -onScreen.y) * volume.xy * here.m_depth, here.m_depth);
	here.m_ray = mat3(camera) * inView;
	here.m_place = (camera * vec4(inView, 1.0)).xyz;
	here.m_far = clamp((here.m_depth - viewport.z) * viewport.w, 0.0, 1.0);
	return here;
}

// ---- Bumps: the brighter a place of the texture, the higher. The meshes have no normals, so everything comes from the places of the pixels ----
struct Bumps
{
	vec3 m_flat, m_rough;	// the normal of the surface and that with the bumps
	vec3 m_view;			// to the camera
	float m_sun;			// how much more or less of the sun a place gets than the flat surface
	float m_sky;			// the same for the sky
};
float GetHeight(sampler2D image, vec2 at, float level) { return dot(textureLod(image, at, level).xyz, vec3(0.299, 0.587, 0.114)); }
// at: the coordinate, is moved to what is seen there
Bumps GetBumps(sampler2D image, inout vec2 at, Pixel here)
{
	Bumps bumps;
	// Seen from the camera, as places in the world are too coarse for differences between two pixels
	vec3 right = dFdx(here.m_ray), down = dFdy(here.m_ray), normal = cross(right, down);
	normal *= (dot(normal, here.m_ray) > 0.0 ? -1.0 : 1.0) / max(length(normal), 1e-12);
	vec3 a = cross(down, normal), b = cross(normal, right);
	float size = dot(right, a);
	size = (size < 0.0 ? -1.0 : 1.0) / max(abs(size), 1e-12);
	vec2 du = dFdx(at), dv = dFdy(at), points = vec2(textureSize(image, 0)), next = max(1.0 / points, 0.5 * (abs(du) + abs(dv)));
	// The smaller picture that fits the distance between the points. Without choosing it here, every read would take the slow filter for slanted surfaces
	float level = log2(max(next.x * points.x, next.y * points.y));
	// Where in the world the coordinate grows
	vec3 toU = (a * du.x + b * dv.x) * size, toV = (a * du.y + b * dv.y) * size;
	bumps.m_view = -normalize(here.m_ray);
	float slant = dot(bumps.m_view, normal), share = clamp(2.0 - 2.0 * here.m_depth / BUMPS_END, 0.0, 1.0);
	vec3 along = (bumps.m_view - normal * slant) * (SHIFT * share / (slant + 0.4));
	at += vec2(dot(toU, along), dot(toV, along)) * (GetHeight(image, at, level) - 0.5);
	float slopeU = GetHeight(image, at + vec2(next.x, 0.0), level) - GetHeight(image, at - vec2(next.x, 0.0), level);
	float slopeV = GetHeight(image, at + vec2(0.0, next.y), level) - GetHeight(image, at - vec2(0.0, next.y), level);
	bumps.m_flat = normal;
	bumps.m_rough = normalize(normal - (toU * (slopeU / next.x) + toV * (slopeV / next.y)) * (BUMPS * 0.5 * share));
	vec3 toSun = GetSunDirection();
	float facing = dot(normal, toSun);
	bumps.m_sun = clamp(1.0 + (dot(bumps.m_rough, toSun) - facing) / max(facing, 0.3), 0.0, 2.0);
	bumps.m_sky = 0.5 + 0.5 * dot(bumps.m_rough, normal);
	return bumps;
}

// ---- Shine: that of the sun (GGX, with the shorter term for shadows between the bumps by Karis), then what is mirrored. sunlit: how much of the sun gets there ----
vec3 AddShine(vec3 lit, vec3 normal, vec3 view, float sunlit)
{
	vec3 toSun = GetSunDirection(), between = normalize(toSun + view);
	float a2 = ROUGHNESS * ROUGHNESS * ROUGHNESS * ROUGHNESS, straight = max(dot(normal, between), 0.0), low = max(dot(view, between), 0.0);
	float spread = straight * straight * (a2 - 1.0) + 1.0;
	float shine = a2 / (spread * spread * max(low * low, 0.1) * (ROUGHNESS * 4.0 + 2.0)) * (REFLECTANCE + EDGE * pow(1.0 - low, 5.0));
	lit += light.xyz * (min(shine, MOST_SHINE) * max(dot(normal, toSun), 0.0) * sunlit);
#ifdef MIRRORS
	float edge = pow(1.0 - clamp(dot(normal, view), 0.0, 1.0), 5.0);
	lit = mix(lit, textureLod(surroundings, reflect(-view, normal), ROUGHNESS * MIRROR_BLUR).xyz, (REFLECTANCE + EDGE * edge) * MIRROR);
#endif
	return lit;
}

// Without them the surface is flat, and nothing asks for the directions
Bumps GetNoBumps() { return Bumps(vec3(0.0), vec3(0.0), vec3(0.0), 1.0, 1.0); }
// A picture of 8 bits a colour does the same by itself, one of 16 does not (glow.h)
vec4 Finish(vec4 lit) { return vec4(clamp(lit.xyz, 0.0, 16.0), clamp(lit.w, 0.0, 1.0)); }

#ifdef GROUND
// Texture 0 is the light map, its alpha says how much of the sun the painters let through: that goes and the new one comes
void main()
{
	Pixel here = GetPixel();
	Bumps bumps = GetNoBumps();
	vec2 at = c1t.xy;
	if (HAS_BUMPS != 0)
		bumps = GetBumps(s1, at, here);
	vec4 painted = texture(s0, c0t.xy), lit = painted * texture(s1, at);
	if (GLARE != 0)
		lit.xyz = clamp(d0.xyz * lit.w + lit.xyz, 0.0, 1.0);
	float still = GetSun(here.m_place, 0, 3, painted.w), moving = GetSun(here.m_place, 3, 2, -1.0);
	if (moving < 0.0)		// the largest map of the track has loose things too, where those of moving things end
		moving = GetSun(here.m_place, 2, 1, 1.0);
	float sunlit = mix(min(still, moving), painted.w, here.m_far);
	vec3 strength = textureLod(sunMap, c0t.xy, 0.0).xyz;
	lit.xyz *= (GetSky(here.m_place) * bumps.m_sky + strength * bumps.m_sun * sunlit) / (1.0 + strength * painted.w);
	if (SHINES != 0)
		lit.xyz = AddShine(lit.xyz, bumps.m_rough, bumps.m_view, sunlit);
	color = Finish(lit);
}
#endif

#ifdef PAINTED
// The light is in the colours of the vertices. So the shadow of the track itself is there already, and only what moves takes something away, where the sun gets to
void main()
{
	Pixel here = GetPixel();
	Bumps bumps = GetNoBumps();
	vec2 at = c0t.xy;
	if (HAS_BUMPS != 0)
		bumps = GetBumps(s0, at, here);
	vec4 seen = texture(s0, at), lit = vec4(clamp((seen.xyz * d0.xyz) * 2.0, 0.0, 1.0), seen.w * d0.w);
	float still = GetSun(here.m_place, 0, 3, 1.0), moving = GetSun(here.m_place, 3, 2, 1.0), sunlit = mix(min(still, moving), 1.0, here.m_far);
	still *= 1.0 - here.m_far;
	lit.xyz *= (GetSky(here.m_place) * bumps.m_sky + sunlight.xyz * bumps.m_sun * min(still, moving)) / (1.0 + sunlight.xyz * still);
	if (SHINES != 0)
		lit.xyz = AddShine(lit.xyz, bumps.m_rough, bumps.m_view, sunlit);
	color = Finish(lit);
}
#endif
