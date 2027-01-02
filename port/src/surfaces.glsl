// What the options of the picture make of the surfaces of a race, one source for all renderers. Surfaces.cpp chooses the kind for a shader of the game and gives the settings.
// OpenGL gets this text, with the settings as constants before it. For Vulkan tools/shaders.sh compiles it, and Surfaces.cpp writes the settings into the finished words.
// Kinds: GROUND, PAINTED, THING, PAINT, WATER, CLOUDS, GLASS. MIRRORS is defined when the surroundings are there and can be seen in the surface, HOLES when it has the alpha test.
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
layout(constant_id = 9) const int DOUBLED = 0;			// the light may be twice as bright as white
layout(constant_id = 10) const int LINEAR = 0;			// light is added up as light and not as the numbers of a picture, and may be brighter than white
layout(constant_id = 11) const int MAPS = 0;				// 1: the player has normals for the texture, 2: roughness (TextureMaps in textures.h)
layout(constant_id = 12) const float GRAIN = 0.0;		// how strong the finer grain is where the texture is stretched
layout(constant_id = 13) const float DEEP = 0.0;			// meters between the lowest and the highest place near the camera, less than 0 when the dark places are the high ones, 0 for the single step of SHIFT
layout(constant_id = 14) const float RAIN = 0.0;			// how much of a film of water stays on it in the rain
layout(constant_id = 15) const float RUTS = 0.0;			// how deep the wheels press into it, in meters
layout(constant_id = 16) const int WET_RUTS = 0;		// and that water stays there
layout(constant_id = 17) const int DIRT = 0;			// mud and snow stick to it when it belongs to a car
layout(constant_id = 18) const int ICE = 0;				// a frozen lake, one sees into it
layout(constant_id = 19) const float CONTRAST = 3.0;		// how much height a difference in brightness makes, with DEEP
layout(constant_id = 20) const int alphaFunction = 8;	// D3DCMPFUNC
layout(constant_id = 21) const float alphaReference = 0.0;
#define FROM(number) layout(location = number) in
#define TEXTURE(number) layout(set = 2, binding = number) uniform
#define BLOCK(number) layout(std140, set = 3, binding = number) uniform
layout(location = 0) out vec4 color;
BLOCK(0) Constants
{
	vec4 port;
	vec4 pc[11];		// of the shader of the game: 2 is the light of the sun where this thing is
};
#else
#define FROM(number) in
#define TEXTURE(number) uniform
#define BLOCK(number) layout(std140) uniform
out vec4 color;
uniform vec4 pc[11];
uniform int alphaFunction;
uniform float alphaReference;
#endif
const float BUMPS_END = 220.0, MOST_SHINE = 8.0, MIRROR_BLUR = 5.0, PAINT_BLUR = 4.0, PAINT_COAT = 0.05, SUN_BOOST = 1.3, SKY_SHARE = 0.8;
const float COAT = 0.04, COAT_EDGE = 0.5, COAT_SHINE = 0.0003, COAT_MOST = 2.5;
const float DEEP_END = 100.0;
const int DEEP_STEPS = 12, DEEP_SHADOW_STEPS = 5;
const float GRAIN_SCALE = 6.0, GRAIN_BUMPS = 0.003;

FROM(0) vec4 d0;
FROM(2) vec4 c0t;
TEXTURE(0) sampler2D s0;
#ifdef GROUND
FROM(3) vec4 c1t;
TEXTURE(1) sampler2D s1;
TEXTURE(5) sampler2D sunMap;
#endif
#ifdef WATER				// two pictures of waves that move over each other, then the way to the camera for what the game shows in them
FROM(3) vec4 c1t;
FROM(4) vec4 c2t;
TEXTURE(1) sampler2D s1;
TEXTURE(2) samplerCube s2;
TEXTURE(10) sampler2D depths;		// of all that is solid
#endif
#if defined(THING) || defined(PAINT) || defined(GLASS)
FROM(3) vec4 c1t;
TEXTURE(1) samplerCube s1;
#endif
#ifdef GLASS
FROM(4) vec4 c2t;			// the normal
TEXTURE(2) samplerCube s2;
#endif
#if !defined(THING) && !defined(GLASS)
FROM(5) vec4 c3t;			// the normal. That of the track is 0 where it has none (normals.h)
#endif
#ifdef PAINT
FROM(1) vec4 d1;
FROM(4) vec4 c2t;
TEXTURE(2) sampler2D s2;
TEXTURE(3) samplerCube s3;
#endif
#ifdef VULKAN
TEXTURE(4) sampler2DShadow shadowMaps;		// all maps in one picture
#else
uniform sampler2DArrayShadow shadowMaps;
#endif
TEXTURE(6) sampler2D maps;
#ifdef MIRRORS
TEXTURE(7) samplerCube surroundings;
#if defined(GROUND) || defined(WATER)
#define SCREEN				// what is mirrored can come from the screen
TEXTURE(8) sampler2D motion;			// the way of each pixel since the last picture as a part of the view, then its distance (temporal.glsl)
TEXTURE(9) sampler2D pictureBefore;
#endif
#ifdef GROUND
TEXTURE(10) sampler2D ruts;				// ruts.h
#endif
#endif
// ShadowValues in shadows.h, for Vulkan GpuShadowValues
struct Lamp
{
	vec4 place;
	vec4 color;
	vec4 direction;
};
BLOCK(1) Shadows
{
	mat4 camera;
	mat4 toLight[6];
	vec4 volume;
	vec4 viewport;
	vec4 sunlight;
	vec4 light;
	vec4 under;
	vec4 screen;
	vec4 motionArea;
	vec4 beforeArea;
	vec4 snow;				// the last one: 1 it snows, 2 it rains
	vec4 puddles;
	Lamp lamps[24];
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

// In the rain clouds are in front of the sun
bool IsRaining() { return snow.w > 1.5; }
const float RAIN_FALL = 9.0;		// meters a second
float GetThroughClouds() { return IsRaining() ? 0.45 : 1.0; }		// PortGetSunInRain in weather.h
vec3 GetGreySky(vec3 sky) { return mix(sky, dot(sky, vec3(0.299, 0.587, 0.114)) * vec3(0.96, 1.0, 1.05), 0.85); }

// ---- Light (LINEAR). To multiply is the same in the numbers of a picture and in light, but for a constant that is in the light of the game already. To add is not ----
vec3 ToLight(vec3 numbers) { return pow(max(numbers, 0.0), vec3(2.2)); }
vec3 ToNumbers(vec3 light) { return pow(max(light, 0.0), vec3(1.0 / 2.2)); }
// lit: with the light of the painters. strength: how much brighter the sun makes it, less one. painted, sunlit: how much sun it had and gets
vec3 ChangeSun(vec3 lit, vec3 strength, float painted, float sunlit, float sun, float sky)
{
	if (LINEAR == 0)
		return lit * ((sky + strength * sun * sunlit) / (1.0 + strength * painted));
	strength = ToLight(1.0 + strength) - 1.0;
	return lit * ToNumbers((pow(sky, 2.2) + strength * (SUN_BOOST * pow(sun, 2.2) * sunlit)) / (1.0 + strength * painted));
}
// The numbers of the game stop at white. A sign in the sun is a little brighter than that at most, otherwise it would glow as a lamp does
vec3 Limit(vec3 lit) { return LINEAR != 0 ? min(lit, 0.75 + 0.25 * lit) : clamp(lit, 0.0, 1.0); }

// The light that does not come from the sun is the same from all sides in the game. How much more or less of each colour there is where a normal points to, on average 1: the smallest
// level of the surroundings has one colour for each side
vec3 GetSkyColor(vec3 normal)
{
#ifdef MIRRORS
	if (LINEAR != 0)
	{
		vec3 sides[6];
		for (int i = 0; i < 3; i++)
		{
			vec3 axis = vec3(i == 0, i == 1, i == 2);
			sides[i] = ToLight(textureLod(surroundings, axis, 16.0).xyz);
			sides[i + 3] = ToLight(textureLod(surroundings, -axis, 16.0).xyz);
		}
		vec3 all = (sides[0] + sides[1] + sides[2] + sides[3] + sides[4] + sides[5]) / 6.0, share = normal * normal;
		vec3 seen = (normal.x > 0.0 ? sides[0] : sides[3]) * share.x + (normal.y > 0.0 ? sides[1] : sides[4]) * share.y + (normal.z > 0.0 ? sides[2] : sides[5]) * share.z;
		return ToNumbers(mix(vec3(1.0), clamp(seen / max(all, 0.001), 0.3, 2.5), SKY_SHARE));
	}
#endif
	return vec3(1.0);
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
// Past what moves. The largest map of the track has loose things too, where those of moving things end
float GetMovingSun(vec3 place)
{
	float moving = GetSun(place, 3, 2, -1.0);
	return moving < 0.0 ? GetSun(place, 2, 1, 1.0) : moving;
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

// ---- Lamps (LampValues in shadows.h). albedo: the colour of the surface without light, normal: 0 when there is none, then it is that of the triangle ----
vec3 AddLamps(vec3 lit, vec3 albedo, vec3 normal, Pixel here)
{
	int count = int(under.w);
	if (count == 0)
		return lit;
	if (dot(normal, normal) == 0.0)
	{
		normal = cross(dFdx(here.m_ray), dFdy(here.m_ray));
		normal *= (dot(normal, here.m_ray) > 0.0 ? -1.0 : 1.0) / max(length(normal), 1e-12);
	}
	vec3 sum = vec3(0.0);
	for (int i = 0; i < count; i++)
	{
		vec3 way = lamps[i].place.xyz - here.m_place;
		float square = dot(way, way), far = square * lamps[i].place.w;
		if (far >= 1.0)
			continue;
		way *= inversesqrt(max(square, 1e-6));
		float cone = mix(1.0, max(-dot(way, lamps[i].direction.xyz), 0.0), lamps[i].direction.w);
		sum += lamps[i].color.xyz * (max(dot(way, normal), 0.0) * cone * (1.0 - far) * (1.0 - far) / (square + 0.2));
	}
	return LINEAR != 0 ? ToNumbers(ToLight(lit) + ToLight(albedo) * sum) : lit + albedo * sum;
}

// ---- Bumps: the brighter a place of the texture, the higher. The meshes have no directions of their textures, so these come from the places of the pixels ----
struct Bumps
{
	vec3 m_flat, m_rough;	// the normal of the surface and that with the bumps
	vec3 m_view;			// to the camera
	float m_sun;			// how much more or less of the sun a place gets than the flat surface
	float m_sky;			// the same for the sky
	float m_shade;			// how much of the sun higher places take away, is in m_sun already
	float m_grain;			// and for the colour
};
// How rough the surface is there
float GetRoughness(vec2 at) { return (MAPS & 2) != 0 ? clamp(texture(maps, at).z, 0.08, 1.0) : ROUGHNESS; }
float GetHeight(sampler2D image, vec2 at, float level) { return dot(textureLod(image, at, level).xyz, vec3(0.299, 0.587, 0.114)); }
// What a texture would show if it had more pixels: its own fine parts once more, but smaller, without what is larger than 8 of its pixels. The picture still repeats at the same places
float GetGrain(sampler2D image, vec2 at, float level)
{
	vec2 small = at.yx * GRAIN_SCALE;
	float grain = GetHeight(image, small, level) - GetHeight(image, small, level + 3.0), strong = grain * grain * 20.0;
	return grain / (1.0 + strong * strong);		// painted lines are not grain
}
float GetDeepHeight(sampler2D image, vec2 at, float level, float middle) { return clamp(0.5 + (GetHeight(image, at, level) - middle) * (DEEP < 0.0 ? -CONTRAST : CONTRAST), 0.0, 1.0); }
#ifdef GROUND
const float DEEP_SOFT = 6.5;
#else
const float DEEP_SOFT = 7.5;		// joints and gaps of boards are thinner than lumps of earth
#endif
// at: the coordinate, is moved to what is seen there. smoothed: the normal between those of the vertices, or 0. mapped: image is the texture that the maps belong to
Bumps GetBumps(sampler2D image, inout vec2 at, vec3 smoothed, Pixel here, bool mapped)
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
	vec2 before = at;
	const float most = abs(DEEP), rise = DEEP < 0.0 ? -1.0 : 1.0;
	at += vec2(dot(toU, along), dot(toV, along)) * ((GetHeight(image, at, level) - 0.5) * rise);
	float near = most > 0.0 ? clamp(2.0 - 2.0 * here.m_depth / DEEP_END, 0.0, 1.0) : 0.0, shade = 0.0, high = 0.5;
	vec2 lumps = vec2(0.0);
	if (near > 0.0)
	{
		// The ray goes down from the highest place until it is in the ground. Heights are a little soft, or each stone would be a needle, and as high as they are brighter than what is around them
		float soft = max(level, log2(points.x) - DEEP_SOFT);
		vec3 aside = (bumps.m_view - normal * slant) * (most / max(slant, 0.2));
		vec2 way = vec2(dot(toU, aside), dot(toV, aside));
		float middle = GetHeight(image, before, soft + 5.0), last = 1.0, lastOver = 1.0, noise = 0.5;
		high = 0.0;
		for (int i = 0; i < DEEP_STEPS; i++)
		{
			float now = 1.0 - (float(i) + noise) / float(DEEP_STEPS), over = now - GetDeepHeight(image, before + way * (now - 0.5), soft, middle);
			if (over <= 0.0)
			{
				high = mix(now, last, clamp(-over / max(lastOver - over, 1e-4), 0.0, 1.0));
				break;
			}
			last = now;
			lastOver = over;
		}
		vec2 deep = before + way * (high - 0.5);
		vec3 toSun = GetSunDirection();
		float up = dot(toSun, normal);
		if (up > 0.0)
		{
			vec3 beside = (toSun - normal * up) * (most / max(up, 0.2));
			vec2 sunWay = vec2(dot(toU, beside), dot(toV, beside));
			for (int i = 0; i < DEEP_SHADOW_STEPS; i++)
			{
				float higher = (1.0 - high) * (float(i) + 0.5 + 0.5 * noise) / float(DEEP_SHADOW_STEPS);
				shade = max(shade, (GetDeepHeight(image, deep + sunWay * higher, soft, middle) - high - higher) * 3.0);
			}
			shade = min(shade, 1.0) * near;
		}
		vec2 wide = exp2(soft) / points;
		lumps = vec2(GetDeepHeight(image, deep + vec2(wide.x, 0.0), soft, middle) - GetDeepHeight(image, deep - vec2(wide.x, 0.0), soft, middle),
			GetDeepHeight(image, deep + vec2(0.0, wide.y), soft, middle) - GetDeepHeight(image, deep - vec2(0.0, wide.y), soft, middle)) / wide * (most * 0.5 * near);
		at = mix(at, deep, near);
	}
	float known = length(smoothed);
	if (known > 0.1)
		normal = smoothed * ((dot(smoothed, normal) < 0.0 ? -1.0 : 1.0) / known);
	bumps.m_flat = normal;
	if (mapped && (MAPS & 1) != 0)
	{
		vec2 tilt = (texture(maps, at).xy * 255.0 - 128.0) / 127.0;
		float straight = sqrt(max(1.0 - dot(tilt, tilt), 0.01));
		bumps.m_rough = normalize(normal * straight + toU * (tilt.x / max(length(toU), 1e-12)) - toV * (tilt.y / max(length(toV), 1e-12)));
	}
	else
	{
		float slopeU = GetHeight(image, at + vec2(next.x, 0.0), level) - GetHeight(image, at - vec2(next.x, 0.0), level);
		float slopeV = GetHeight(image, at + vec2(0.0, next.y), level) - GetHeight(image, at - vec2(0.0, next.y), level);
		bumps.m_rough = normalize(normal - (toU * (slopeU / next.x) + toV * (slopeV / next.y)) * (BUMPS * rise * 0.5 * share * (1.0 - 0.5 * near)) - (toU * lumps.x + toV * lumps.y) * 0.6);
	}
	bumps.m_grain = 1.0;
	if (GRAIN > 0.0)
	{
		// Pixels of the texture in one of the screen, the middle of both directions. Where it is one or more, the texture has everything that can be seen
		vec2 across = du * points, along = dv * points;
		float stretched = 0.5 * log2(max(abs(across.x * along.y - across.y * along.x), 1e-9)), much = GRAIN * clamp(-stretched, 0.0, 1.0);
		if (mapped && much > 0.0)
		{
			// Seen from low, one direction is much closer together. It may be a little too fine for that one, but not more, or it glitters
			float closest = 0.5 * log2(max(dot(across, across), dot(along, along))), fine = max(max(stretched, closest - 1.0) + log2(GRAIN_SCALE) + 0.5, 0.0);
			vec2 further = exp2(fine) / (points * GRAIN_SCALE);
			float grain = GetGrain(image, at, fine);
			vec2 slope = (vec2(GetGrain(image, at + vec2(further.x, 0.0), fine), GetGrain(image, at + vec2(0.0, further.y), fine)) - grain) / further;
			bumps.m_grain += grain * 2.0 * much;
			vec3 tilt = (toU * slope.x + toV * slope.y) * (GRAIN_BUMPS * much);
			bumps.m_rough = normalize(bumps.m_rough - tilt / (1.0 + length(tilt) * 3.0));		// never steeper than a third, where a texture is small and repeats often
		}
	}
	vec3 toSun = GetSunDirection();
	float facing = dot(normal, toSun);
	bumps.m_sun = clamp(1.0 + (dot(bumps.m_rough, toSun) - facing) / max(facing, 0.3), 0.0, 2.0) * (1.0 - shade);
	bumps.m_sky = (0.5 + 0.5 * dot(bumps.m_rough, normal)) * (DEEP < 0.0 ? 1.0 : 1.0 + (high - 0.5) * (CONTRAST > 3.0 ? 1.0 : 0.4) * near);		// bright mortar would get the colour of the stones
	bumps.m_shade = shade;
	return bumps;
}

// ---- What is mirrored from the screen: the ray is followed over the map of the movement, which has the distance of each pixel, to a place in the last picture ----
#ifdef SCREEN
const int STEPS = 32, CLOSER_STEPS = 5;
const float LEAST_UP = 0.02, THICK = 0.4, THICK_FAR = 0.15, TILT = 0.15, SCREEN_BORDER = 0.08, MOST_SEEN = 3.0;
float GetNoise(float number) { return fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy) + 5.588238 * (screen.y + number), vec2(0.06711056, 0.00583715)))); }
vec4 ReadMotion(vec2 at) { return texelFetch(motion, ivec2(motionArea.xy + clamp(at * motionArea.zw, vec2(0.0), motionArea.zw - 1.0)), 0); }
vec3 GetOnScreen(vec3 inView) { return vec3(vec2(inView.x, -inView.y) / (inView.z * volume.xy) * 0.5 + 0.5, 1.0 / inView.z); }		// 1 / distance goes evenly along a line on the screen
// w: how much it counts
vec4 FindOnScreen(Pixel here, vec3 direction)
{
	vec3 from = here.m_ray * mat3(camera), along = direction * mat3(camera);
	float farthest = along.z < 0.0 ? min((from.z - 0.3) * 0.95 / max(-along.z, 1e-4), 3000.0) : 3000.0;
	if (screen.x == 0.0 || farthest <= 0.0)
		return vec4(0.0);
	vec3 start = GetOnScreen(from), way = GetOnScreen(from + along * farthest) - start;
	vec2 edges = (step(0.0, way.xy) - start.xy) / mix(way.xy, vec2(1e-6), equal(way.xy, vec2(0.0)));
	float inside = min(min(edges.x, edges.y), 1.0), noise = GetNoise(0.0), before = 0.0, found = -1.0;
	for (int i = 0; i < STEPS && found < 0.0; i++)
	{
		float now = (float(i) + noise) / float(STEPS);
		now *= now * inside;
		vec3 p = start + way * now;
		float there = ReadMotion(p.xy).z, distance = 1.0 / p.z;
		if (there < screen.z && distance > there * 1.003 + 0.03)
		{
			// Between the last step and this one it went behind something
			float close = before, far = now;
			for (int j = 0; j < CLOSER_STEPS; j++)
			{
				float middle = (close + far) * 0.5;
				p = start + way * middle;
				if (1.0 / p.z > ReadMotion(p.xy).z * 1.003 + 0.03)
					far = middle;
				else
					close = middle;
			}
			p = start + way * far;
			there = ReadMotion(p.xy).z;
			if (1.0 / p.z - there < THICK + THICK_FAR * there)
				found = far;		// else it went by behind a thing that is closer
		}
		before = now;
	}
	if (found < 0.0 && inside >= 1.0 && ReadMotion((start + way).xy).z > screen.z)
		found = 1.0;		// the sky
	if (found < 0.0)
		return vec4(0.0);
	vec2 at = (start + way * found).xy, then = at + ReadMotion(at).xy, border = min(min(at, 1.0 - at), min(then, 1.0 - then)) / SCREEN_BORDER;
	vec2 halfPixel = 0.5 / vec2(textureSize(pictureBefore, 0));
	vec3 seen = textureLod(pictureBefore, clamp(beforeArea.xy + then * beforeArea.zw, beforeArea.xy + halfPixel, beforeArea.xy + beforeArea.zw - halfPixel), 0.0).xyz;
	return vec4(min(seen, MOST_SEEN), clamp(min(border.x, border.y), 0.0, 1.0));
}
// Another small tilt for each pixel and picture, as wide as the surface is rough. Mixing the pictures over time makes it even
vec3 GetTilted(vec3 normal, float rough)
{
	float around = 6.2831853 * GetNoise(17.0), share = GetNoise(31.0) * 0.8;
	vec3 side = normalize(cross(normal, abs(normal.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	return normalize(normal + (side * cos(around) + cross(normal, side) * sin(around)) * (TILT * rough * rough * sqrt(share / (1.0 - share))));
}
#endif

// ---- Shine: that of the sun (GGX, with the shorter term for shadows between the bumps by Karis), then what is mirrored. sunlit: how much of the sun gets there ----
// flatNormal: the normal without bumps
vec3 AddShine(vec3 lit, vec3 normal, vec3 flatNormal, vec3 view, float sunlit, float rough, Pixel here)
{
	float alongEdge = (MAPS & 2) != 0 ? max(1.0 - rough - REFLECTANCE, 0.0) : EDGE;		// GetEdgeReflectance in materials.h
	vec3 toSun = GetSunDirection(), between = normalize(toSun + view);
	float a2 = rough * rough * rough * rough, straight = max(dot(normal, between), 0.0), low = max(dot(view, between), 0.0);
	float spread = straight * straight * (a2 - 1.0) + 1.0;
	float shine = a2 / (spread * spread * max(low * low, 0.1) * (rough * 4.0 + 2.0)) * (REFLECTANCE + alongEdge * pow(1.0 - low, 5.0));
	lit = LINEAR != 0 ? ToLight(lit) : lit;
	lit += (LINEAR != 0 ? ToLight(light.xyz) * SUN_BOOST : light.xyz) * (min(shine, MOST_SHINE) * max(dot(normal, toSun), 0.0) * sunlit);
#ifdef MIRRORS
	if (MIRROR > 0.0)
	{
		float edge = pow(1.0 - clamp(dot(normal, view), 0.0, 1.0), 5.0);
		vec3 seen = textureLod(surroundings, reflect(-view, normal), rough * MIRROR_BLUR).xyz;
#ifdef SCREEN
		if (screen.x > 0.0)
		{
			// Bumps would send some rays into the ground, which then mirrors itself. They leave it upwards, as the ones from the next bump would
			vec3 mirrored = reflect(-view, GetTilted(normal, rough));
			float up = dot(mirrored, flatNormal);
			vec4 onScreen = FindOnScreen(here, normalize(mirrored + flatNormal * (max(abs(up), LEAST_UP) - up)));
			seen = mix(seen, onScreen.xyz, onScreen.w);
		}
#endif
		lit = mix(lit, LINEAR != 0 ? ToLight(seen) : seen, (REFLECTANCE + alongEdge * edge) * MIRROR);
	}
#endif
	return LINEAR != 0 ? ToNumbers(lit) : lit;
}

// Without them the surface is flat, and nothing asks for the directions
Bumps GetNoBumps() { return Bumps(vec3(0.0), vec3(0.0), vec3(0.0), 1.0, 1.0, 0.0, 1.0); }
// A picture of 8 bits a colour does the same by itself, one of 16 does not (glow.h)
vec4 Finish(vec4 lit) { return vec4(clamp(lit.xyz, 0.0, 16.0), clamp(lit.w, 0.0, 1.0)); }

// Numbers for the cells of flakes and drops, as in Weather.cpp
int MixSnow(int x) { return (34 * x + 10) * x % 289; }
int WrapSnow(int x) { return (x + 289000) % 289; }		// what % does with less than 0 is not said
float GetPart(ivec2 cell, int number) { return (float(MixSnow(MixSnow(MixSnow(WrapSnow(cell.x)) + WrapSnow(cell.y)) + number)) + 0.5) / 289.0; }

#ifdef GROUND
// The soft shadows of the flakes that are nearly down, close to the camera. Where they are: weather.h and Weather.cpp
const float SNOW_CELL = 1.0, SNOW_HIGH = 0.7, SNOW_END = 16.0, SNOW_SHADE = 0.6;
float GetSnowShade(Pixel here)
{
	if (snow.w != 1.0 || here.m_depth > SNOW_END)
		return 0.0;
	vec3 toSun = GetSunDirection();
	ivec3 first = ivec3(floor((here.m_place + toSun * (SNOW_HIGH * 0.5) - snow.xyz) / SNOW_CELL - 0.5));
	float shade = 0.0;
	for (int i = 0; i < 8; i++)
	{
		ivec3 cell = first + ivec3(i & 1, i >> 1 & 1, i >> 2);
		int a = MixSnow(MixSnow(MixSnow(WrapSnow(cell.x)) + WrapSnow(cell.y)) + WrapSnow(cell.z)), b = MixSnow(a + 17), c = MixSnow(b + 31);
		vec3 flake = (vec3(cell) + (vec3(a, b, c) + 0.5) / 289.0) * SNOW_CELL + snow.xyz;
		flake.xz += 0.15 * sin(flake.y * vec2(1.0, 0.8) + vec2(a, b));
		vec3 way = flake - here.m_place;
		float high = dot(way, toSun), wide = 0.025 + 0.06 * high;
		if (high > 0.0 && high < SNOW_HIGH)
			shade = max(shade, (1.0 - high / SNOW_HIGH) * (1.0 - smoothstep(0.3 * wide, wide, length(way - toSun * high))));
	}
	return shade * SNOW_SHADE * clamp(4.0 - 4.0 * here.m_depth / SNOW_END, 0.0, 1.0);
}
// ---- Rain: a film of water on everything, puddles where the ground is flat, and rings in both ----
const float WET_DARK = 0.72, PUDDLE_DARK = 0.6, RING_CELL = 0.4, RING_END = 16.0, RING_TIME = 0.7, WATER_BLUR = 5.0;
float GetSpots(vec2 at)
{
	ivec2 cell = ivec2(floor(at));
	vec2 part = fract(at);
	part *= part * (3.0 - 2.0 * part);
	return mix(mix(GetPart(cell, 7), GetPart(cell + ivec2(1, 0), 7), part.x), mix(GetPart(cell + ivec2(0, 1), 7), GetPart(cell + ivec2(1, 1), 7), part.x), part.y);
}
// height: of the ground there, 0 to 1. Its lower places fill first
// Each race has others, some stretches are wetter, and all fill during the race: PortGetPuddles in weather.h
float GetPuddle(vec2 place, float height)
{
	vec2 at = place * puddles.z + puddles.xy;
	return smoothstep(0.58, 0.64, puddles.w + (GetSpots(at * 0.04 + 80.0) - 0.5) * 0.16 + GetSpots(mat2(0.8, 0.6, -0.6, 0.8) * at * 0.3) * 0.65 + GetSpots(mat2(0.6, -0.8, 0.8, 0.6) * at + 40.0) * 0.35 + (0.45 - height) * 0.2);
}
// How much the water is tilted by the rings around the drops
vec2 GetRings(Pixel here)
{
	float near = clamp(2.0 - 2.0 * here.m_depth / RING_END, 0.0, 1.0);
	vec2 tilt = vec2(0.0);
	for (int i = 0; i < 3 && near > 0.0; i++)
	{
		vec2 at = here.m_place.xz / RING_CELL + float(i) * vec2(0.37, 0.61);
		ivec2 cell = ivec2(floor(at));
		float time = -snow.y / (RAIN_FALL * RING_TIME) + GetPart(cell, i) + 60.0, age = fract(time);
		int drop = int(time) * 3 + i;		// each one at another place
		vec2 way = (fract(at) - 0.3 - 0.4 * vec2(GetPart(cell, drop + 20), GetPart(cell, drop + 150))) * RING_CELL;
		float far = length(way), off = far - age * RING_CELL * 0.3;
		tilt += way / max(far, 0.001) * (sin(off * 140.0) * exp(-abs(off) * 50.0) * (1.0 - age));
	}
	return tilt * near;
}
// What the water mirrors. rough: how broken the film is, share: how much of the ground is under it
vec3 AddWater(vec3 lit, vec3 normal, vec3 flatNormal, vec3 view, float rough, float share, Pixel here)
{
#ifdef MIRRORS
	share *= 0.02 + 0.98 * pow(1.0 - clamp(dot(normal, view), 0.0, 1.0), 5.0) * (1.0 - rough);
	vec3 seen = textureLod(surroundings, reflect(-view, normal), rough * WATER_BLUR).xyz;
	if (IsRaining())
		seen = GetGreySky(seen);
	if (screen.x > 0.0 && share > 0.015)
	{
		vec3 mirrored = reflect(-view, GetTilted(normal, rough));
		float up = dot(mirrored, flatNormal);
		vec4 onScreen = FindOnScreen(here, normalize(mirrored + flatNormal * (max(abs(up), LEAST_UP) - up)));
		seen = mix(seen, onScreen.xyz, onScreen.w);
	}
	return LINEAR != 0 ? ToNumbers(mix(ToLight(lit), ToLight(seen), share)) : mix(lit, seen, share);
#else
	return lit;
#endif
}
// ---- What the wheels have pressed into the ground (ruts.h) ----
const float RUT_SIZE = 256.0, RUT_START = 90.0, RUT_END = 118.0, RUT_GROUND = 180.0 / 255.0, RUT_DARK = 0.6;
struct Rut
{
	float m_depth;		// 0 to 1
	vec3 m_tilt;		// of the normal
};
Rut GetRut(vec3 view, Pixel here)
{
	Rut rut = Rut(0.0, vec3(0.0));
#ifdef MIRRORS
	float share = clamp((RUT_END - length(here.m_ray.xz)) / (RUT_END - RUT_START), 0.0, 1.0);		// the map ends there
	vec2 at = here.m_place.xz / RUT_SIZE, dx = dFdx(here.m_ray.xz) / RUT_SIZE, dy = dFdy(here.m_ray.xz) / RUT_SIZE;
	if (share <= 0.0)
		return rut;
	// The bottom is seen a little further away
	vec2 aside = view.xz * (RUTS / (max(view.y, 0.25) * RUT_SIZE));
	at += aside * min(textureGrad(ruts, at, dx, dy).x / RUT_GROUND - 1.0, 0.0);
	float next = max(0.0625 / RUT_SIZE, 0.5 * max(length(dx), length(dy)));
	float high = textureGrad(ruts, at, dx, dy).x / RUT_GROUND - 1.0;
	vec2 slope = vec2(textureGrad(ruts, at + vec2(next, 0.0), dx, dy).x - textureGrad(ruts, at - vec2(next, 0.0), dx, dy).x,
		textureGrad(ruts, at + vec2(0.0, next), dx, dy).x - textureGrad(ruts, at - vec2(0.0, next), dx, dy).x) / (RUT_GROUND * 2.0 * next * RUT_SIZE);
	rut.m_depth = clamp(-high, 0.0, 1.0) * share;
	rut.m_tilt = vec3(-slope.x, 0.0, -slope.y) * (RUTS * share);
#endif
	return rut;
}
// ---- Ice: that of the game is nearly all frozen lakes, but there is nothing under it in the tracks. As AddIce in path.glsl, with less layers ----
const int ICE_LAYERS = 4;
const float ICE_DEEP = 0.45, ICE_CLEAR = 0.3, ICE_BENDS = 1.0 / 1.31, ICE_END = 0.35;		// meters: the lowest layer, after how much ice a third of the light is left. The last one: how much of the ice a pixel sees where all of that is only a shade
vec2 GetIceCorner(vec2 cell)
{
	uvec2 n = uvec2(ivec2(cell)) * uvec2(1597334677u, 3812015801u);
	uint hash = (n.x ^ n.y) * 1597334677u;
	return vec2(hash >> 16u, hash & 0xFFFFu) / 65535.0;
}
// Cracks run where two of the points around are as far away as each other. wide: what a pixel sees there, in meters: finer than that they are only a shade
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
// How much frost is there: the painters made it white all over, the brightest of it is frost and scratches and the rest is clear
float AddIce(inout vec3 seen, inout Bumps bumps, vec3 place)
{
	const vec3 DEEP_ICE = vec3(0.134, 0.256, 0.282), MILK = vec3(0.73, 0.861, 0.893);		// as numbers of a picture
	vec2 alongX = dFdx(place.xz), alongY = dFdy(place.xz);
	float wide = sqrt(max(dot(alongX, alongX), dot(alongY, alongY))), frost = smoothstep(0.85, 0.963, dot(seen / max(bumps.m_grain, 0.1), vec3(0.299, 0.587, 0.114))), milk = 0.12;		// the finer grain would only be speckles
	if (bumps.m_view.y <= 0.001)
		return 1.0;
	if (wide < ICE_END)
	{
		vec3 inside = refract(-bumps.m_view, vec3(0.0, 1.0, 0.0), ICE_BENDS);
		vec2 way = inside.xz / -inside.y;
		float through = 1.0, longer = 1.0 / -inside.y, last = 0.0, found = 0.0;
		for (int i = 0; i < ICE_LAYERS; i++)
		{
			float deep = ICE_DEEP * float(i * i + 1) / float((ICE_LAYERS - 1) * (ICE_LAYERS - 1) + 1);
			vec2 there = place.xz + way * deep;
			through *= exp((last - deep) * longer / ICE_CLEAR);
			last = deep;
			// Clouds of small bubbles are the same picture once more, larger. They bend the cracks as well
			float cloud = dot(textureGrad(s1, there * 0.06 + float(i) * 0.37, alongX * 0.06, alongY * 0.06).xyz, vec3(0.299, 0.587, 0.114));
			there += (cloud - 0.87) * 1.0;
			float crack = GetCrack(there, 2.7, 0.012, wide);
			if (i < 2)
				crack = max(crack, GetCrack(there + 31.0, 0.9, 0.004, wide) * 0.7);
			found += through * (1.0 - found) * clamp(crack * 0.8 + smoothstep(0.87, 0.977, cloud) * 0.3, 0.0, 1.0);
		}
		milk = mix(found, milk, smoothstep(0.5 * ICE_END, ICE_END, wide));
	}
	seen = mix(mix(DEEP_ICE, MILK, sqrt(milk)), seen, 0.12 + 0.88 * frost);
	// It froze in slight waves, which break the sun in it into streaks
	vec2 at = place.xz, bent = sin(at * vec2(1.3, 1.9) + 2.1 * sin(at.yx * vec2(0.83, 0.61))) + 0.7 * sin(at.yx * vec2(4.7, 3.9) + 1.7 * sin(at * 2.3));
	bumps.m_rough = normalize(mix(bumps.m_flat, bumps.m_rough, 0.15 + 0.6 * frost) + vec3(bent.x, 0.0, bent.y) * (0.035 / (1.0 + wide * 4.0)));
	bumps.m_sun = mix(1.0, bumps.m_sun, frost);
	return frost;
}

// Texture 0 is the light map, its alpha says how much of the sun the painters let through: that goes and the new one comes
void main()
{
	Pixel here = GetPixel();
	Bumps bumps = GetNoBumps();
	vec2 at = c1t.xy;
	if (HAS_BUMPS != 0)
		bumps = GetBumps(s1, at, c3t.xyz, here, true);
	vec4 painted = texture(s0, c0t.xy), seen = (DEEP != 0.0 ? textureGrad(s1, at, dFdx(c1t.xy), dFdy(c1t.xy)) : texture(s1, at)) * vec4(vec3(bumps.m_grain), 1.0);
	float wet = 0.0, puddle = 0.0, frost = 0.0;
	if (ICE != 0)
		frost = AddIce(seen.xyz, bumps, here.m_place);
	if (RAIN > 0.0 && IsRaining())
	{
		wet = smoothstep(0.3, 0.8, bumps.m_flat.y);
		puddle = GetPuddle(here.m_place.xz, GetHeight(s1, at, max(log2(float(textureSize(s1, 0).x)) - 5.0, 0.0))) * smoothstep(0.95, 0.99, bumps.m_flat.y);
		seen.xyz *= mix(1.0, mix(WET_DARK, PUDDLE_DARK, puddle), wet);
		vec2 rings = GetRings(here) * mix(0.1, 0.35, puddle);
		bumps.m_rough = normalize(mix(bumps.m_rough, bumps.m_flat, max(puddle, 0.4 * wet)) + vec3(rings.x, 0.0, rings.y));
		bumps.m_sun = mix(bumps.m_sun, 1.0, puddle);
	}
	if (RUTS > 0.0)
	{
		Rut rut = GetRut(bumps.m_view, here);
		vec3 toSun = GetSunDirection(), before = bumps.m_rough;
		// Pressed flat, with steep sides
		bumps.m_rough = normalize(mix(bumps.m_rough, bumps.m_flat, 0.8 * rut.m_depth * (1.0 - puddle)) + rut.m_tilt * (1.0 - puddle));
		bumps.m_sun = clamp(bumps.m_sun + (dot(bumps.m_rough, toSun) - dot(before, toSun)) / max(dot(bumps.m_flat, toSun), 0.3), 0.0, 2.0);
		bumps.m_sky *= 1.0 - 0.35 * rut.m_depth;
		seen.xyz *= mix(1.0, WET_RUTS != 0 ? RUT_DARK : 0.78, rut.m_depth);
		if (WET_RUTS != 0 || (RAIN > 0.0 && IsRaining()))
		{
			// Fills from the lowest places, here and there and not everywhere, when some cars were there
			float spots = GetSpots(here.m_place.xz * 0.45 + 17.0), level = IsRaining() ? 0.45 : 0.62, height = GetHeight(s1, at, max(log2(float(textureSize(s1, 0).x)) - 6.0, 0.0));
			float water = smoothstep(level, level + 0.12, rut.m_depth * (0.55 + 0.6 * spots) + (0.5 - height) * 0.25) * smoothstep(0.93, 0.98, bumps.m_flat.y);
			seen.xyz *= mix(1.0, PUDDLE_DARK, water * (1.0 - puddle));
			bumps.m_rough = normalize(mix(bumps.m_rough, bumps.m_flat, water));
			bumps.m_sun = mix(bumps.m_sun, 1.0, water);
			puddle = max(puddle, water);
			wet = max(wet, water);
		}
	}
	vec4 lit = painted * seen;
	if (GLARE != 0)
		lit.xyz = Limit(d0.xyz * lit.w + lit.xyz);
	float still = GetSun(here.m_place, 0, 3, painted.w), moving = GetMovingSun(here.m_place);
	float sunlit = mix(min(still, moving), painted.w, here.m_far) * (1.0 - GetSnowShade(here)) * GetThroughClouds();
	vec3 strength = textureLod(sunMap, c0t.xy, 0.0).xyz;
	float sky = GetSky(here.m_place);
	lit.xyz = ChangeSun(lit.xyz, strength, painted.w, sunlit, bumps.m_sun, sky * bumps.m_sky);
	lit.xyz = AddLamps(lit.xyz, seen.xyz * sky, bumps.m_rough, here);
	if (wet > 0.0)
		lit.xyz = AddWater(lit.xyz, bumps.m_rough, bumps.m_flat, bumps.m_view, mix(0.4, 0.04, puddle), wet * mix(RAIN, 1.0, puddle), here);
	else if (ICE != 0)
		lit.xyz = mix(AddShine(lit.xyz, bumps.m_rough, bumps.m_flat, bumps.m_view, sunlit, mix(0.08, 0.7, frost), here), lit.xyz, 0.75 * frost);		// frost is dull as snow
	else if (SHINES != 0)
		lit.xyz = AddShine(lit.xyz, bumps.m_rough, bumps.m_flat, bumps.m_view, sunlit, GetRoughness(at), here);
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
		bumps = GetBumps(s0, at, c3t.xyz, here, true);
	vec4 seen = DEEP != 0.0 ? textureGrad(s0, at, dFdx(c0t.xy), dFdy(c0t.xy)) : texture(s0, at), lit = vec4(Limit((seen.xyz * d0.xyz) * 2.0), seen.w * d0.w);
	float still = GetSun(here.m_place, 0, 3, 1.0), moving = GetSun(here.m_place, 3, 2, 1.0), sunlit = mix(min(still, moving), 1.0, here.m_far);
	// In the rain what is far away gets darker too, as if half of it was in the sun
	still = IsRaining() ? mix(still, 0.5, here.m_far) : still * (1.0 - here.m_far);
	sunlit *= GetThroughClouds();
	lit.xyz = ChangeSun(lit.xyz, sunlight.xyz, still, min(still, moving) * GetThroughClouds(), bumps.m_sun, GetSky(here.m_place) * bumps.m_sky);
	lit.xyz = AddLamps(lit.xyz, seen.xyz, bumps.m_rough, here);
	if (SHINES != 0)
		lit.xyz = AddShine(lit.xyz, bumps.m_rough, bumps.m_flat, bumps.m_view, sunlit, GetRoughness(at), here);
	color = Finish(lit);
}
#endif

#ifdef CLOUDS
// The picture of the game is a map of the clouds: the more of one there is, the higher it goes. The ray is followed through that. pc[4]: the coordinate for a meter, how much the layer
// bends down for a meter, what moves the noise when pictures are mixed, else less than 0
const int CLOUD_STEPS = 18, SUN_STEPS = 3;
const float CLOUD_HEIGHT = 170.0, DENSITY = 0.05, FARTHEST = 1100.0;		// meters, part of the light that a meter takes, meters
float GetHash(vec3 p)
{
	p = fract(p * vec3(0.1031, 0.1030, 0.0973));
	p += dot(p, p.yxz + 33.33);
	return fract((p.x + p.y) * p.z);
}
float GetSoftNoise(vec3 p)
{
	vec3 cell = floor(p), part = fract(p);
	part *= part * (3.0 - 2.0 * part);
	vec2 o = vec2(0.0, 1.0);
	vec4 low = vec4(GetHash(cell), GetHash(cell + o.yxx), GetHash(cell + o.xyx), GetHash(cell + o.yyx)), high = vec4(GetHash(cell + o.xxy), GetHash(cell + o.yxy), GetHash(cell + o.xyy), GetHash(cell + o.yyy));
	low = mix(low, high, part.z);
	return mix(mix(low.x, low.y, part.x), mix(low.z, low.w, part.x), part.y);
}
// How much cloud is at a place, y from 0 at the bottom to 1. rough: with frayed edges. fine: how much of the two smaller kinds of heaps, what is smaller than a step would be streaks
float GetCloud(vec3 p, float level, float rough, vec2 fine)
{
	float there = textureLod(s0, p.xz * pc[4].x, level).w, base = min(there * 2.0, 1.0);
	if (base < 0.02)
		return 0.0;
	float frayed = 0.0, full = base * 1.3 - abs(p.y - 0.25) * 0.9;
	if (full <= 0.0)
		return 0.0;
	if (rough > 0.0 && full < 0.34 + rough * 1.2)		// else nothing of it is seen
	{
		vec3 q = p * vec3(0.016, 0.016 * CLOUD_HEIGHT, 0.016);
		frayed = abs(GetSoftNoise(q) * 2.0 - 1.0) * 0.6 + 0.225;
		if (fine.x > 0.0)
			frayed += (abs(GetSoftNoise(q * 2.7) * 2.0 - 1.0) * 0.35 - 0.1) * fine.x;
		if (fine.y > 0.0)
			frayed += (GetSoftNoise(q * 7.1) * 0.25 - 0.125) * fine.y;
		frayed *= rough;		// round heaps
	}
	return clamp((full - frayed) * 3.0, 0.0, 1.0) * (0.12 + 0.88 * there * there);		// a veil stays one
}
void main()
{
	vec3 along = normalize(GetPixel().m_ray), toSun = GetSunDirection();
	float flatWay = length(along.xz), climb = max(along.y + flatWay * pc[4].y, 0.02), way = min(CLOUD_HEIGHT / climb, FARTHEST), dt = way / float(CLOUD_STEPS);
	vec2 at = c0t.xy / pc[4].x, du = dFdx(c0t.xy), dv = dFdy(c0t.xy);
	float level = 0.25 * log2(max(dot(du, du) * dot(dv, dv), 1e-24)) + log2(float(textureSize(s0, 0).x)), rough = clamp(3.5 - level, 0.0, 1.0);
	level = max(level + 1.0, 2.0);		// soft, the noise makes the edges
	float noise = pc[4].z < 0.0 ? 0.5 : fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715)) + pc[4].z));
	vec2 fine = clamp(vec2(24.0, 9.0) / dt - 0.4, 0.0, 1.0);
	float towards = max(dot(along, toSun), 0.0), glow = 0.75 + 0.5 * pow(towards, 3.0) + 1.5 * pow(towards, 24.0), left = 1.0;
	vec3 sun = light.xyz / max(max(light.x, light.y), max(light.z, 0.001)), sum = vec3(0.0);
	for (int i = 0; i < CLOUD_STEPS && left > 0.02; i++)
	{
		float far = (float(i) + noise) * dt;
		vec3 p = vec3(at.x + along.x * far, far * climb / CLOUD_HEIGHT, at.y + along.z * far);
		float cloud = GetCloud(p, level, rough, fine);
		if (cloud <= 0.0)
			continue;
		float before = 0.0, step = 20.0, there = 10.0;
		for (int j = 0; j < SUN_STEPS; j++)
		{
			before += GetCloud(p + vec3(toSun.x, (toSun.y + 0.12) / CLOUD_HEIGHT, toSun.z) * there, level, 0.0, vec2(0.0)) * step;
			there += step * 1.5;
			step *= 2.0;
		}
		before *= DENSITY;
		float lit = max(exp(-before), 0.45 * exp(-before * 0.25)), stopped = 1.0 - exp(-cloud * DENSITY * dt);
		sum += (vec3(0.70, 0.72, 0.76) + 0.14 * clamp(p.y, 0.0, 1.0) + sun * (0.45 * lit * glow)) * (left * stopped);
		left *= 1.0 - stopped;
	}
	if (IsRaining())
	{
		// Between the clouds is not much of the sky either
		sum = sum * 0.72 + vec3(0.56, 0.58, 0.62) * (left * 0.9);
		left *= 0.1;
	}
	float there = 1.0 - left;
	vec3 seen = min(textureLod(s0, c0t.xy, level + 1.0).xyz * d0.xyz * 2.0, 1.0);
	if (IsRaining())
		seen = GetGreySky(max(seen, 0.5));
	color = Finish(vec4(seen * sum / max(there, 0.001), there * min(d0.w * 2.0, 1.0)));
}
#endif

#ifdef WATER
const float WAVES = 0.35, SUN_WAVES = 2.5, WATER_SHINE = 0.0012, MOST_GLITTER = 2.0, WATER_REFLECTANCE = 0.02, CLEAR = 1.1, MOST_CLEAR = 0.55, SHORE = 0.12;		// how steep, more of that for the sun, how wide its shine is and how bright at most, then meters: what is so deep is seen a third as well, that at most, or a brook would not be seen, and where the edge ends
// The game takes a finished picture of the sky, made while loading. Here it is what is really around, and the ground shines through where it is not deep. The colour already has its alpha in it
void main()
{
	Pixel here = GetPixel();
	vec3 view = -normalize(here.m_ray), waves = texture(s0, c0t.xy).xyz + texture(s1, c1t.xy).xyz - 1.0, up = vec3(0.0, 1.0, 0.0);
	vec3 normal = normalize(vec3(waves.x * WAVES, max(waves.z, 0.2), waves.y * WAVES));
	vec4 deep = textureLod(s2, up, 0.0);		// looking straight down
	float clear = 1.0 - deep.w, shore = 1.0;
	if (screen.w != 0.0)
	{
		float solid = texelFetch(depths, ivec2(motionArea.xy + clamp((gl_FragCoord.xy - viewport.xy) * volume.zw * motionArea.zw, vec2(0.0), motionArea.zw - 1.0)), 0).x;
		float way = max(screen.w / (solid - light.w) - here.m_depth, 0.0) * length(here.m_ray) / here.m_depth;
		clear = MOST_CLEAR * exp(-way / CLEAR);
		shore = clamp(way * max(view.y, 0.1) / SHORE, 0.0, 1.0);
	}
	float still = GetSun(here.m_place, 0, 3, 1.0), sunlit = mix(min(still, GetMovingSun(here.m_place)), 1.0, here.m_far) * GetThroughClouds();
	float share = WATER_REFLECTANCE + (1.0 - WATER_REFLECTANCE) * pow(1.0 - clamp(dot(normal, view), 0.0, 1.0), 5.0);
	vec3 mirrored = reflect(-view, normal);
	mirrored = normalize(vec3(mirrored.x, max(abs(mirrored.y), LEAST_UP), mirrored.z));
	vec3 seen = textureLod(surroundings, mirrored, 0.0).xyz;
	vec4 onScreen = FindOnScreen(here, mirrored);
	seen = mix(seen, onScreen.xyz, onScreen.w);
	vec3 toSun = GetSunDirection(), between = normalize(toSun + view);
	// The sun is in the waves that are too small for the picture: glitter instead of one bright spot
	vec3 small = normalize(vec3(normal.x * SUN_WAVES, normal.y, normal.z * SUN_WAVES));
	float straight = max(dot(small, between), 0.0), low = max(dot(view, between), 0.0), spread = straight * straight * (WATER_SHINE - 1.0) + 1.0;
	float shine = WATER_SHINE / (spread * spread * max(low * low, 0.1) * 2.0) * (WATER_REFLECTANCE + (1.0 - WATER_REFLECTANCE) * pow(1.0 - low, 5.0));
	vec3 body = deep.xyz / max(deep.w, 0.05) * (0.6 + 0.4 * sunlit), sun = light.xyz * (min(shine, MOST_GLITTER) * max(toSun.y, 0.0) * sunlit);
	vec3 lit = LINEAR != 0 ? ToNumbers(mix(ToLight(body) * (1.0 - clear), ToLight(seen), share) + ToLight(sun)) : mix(body * (1.0 - clear), seen, share) + sun;
	color = Finish(vec4(lit, 1.0 - clear * (1.0 - share)) * shore);
}
#endif

#if defined(THING) || defined(PAINT) || defined(GLASS)
// Lit when they are drawn: the game says how much of the sun there is where the thing stands, and 0.2 of it are always there. Now each pixel has its own
float GetSunOnThing(Pixel here)
{
	float painted = clamp((pc[2].y / max(light.y, 0.001) - 0.2) / 0.8, 0.0, 1.0);
	return mix(min(GetSun(here.m_place, 0, 3, painted), GetMovingSun(here.m_place)), painted, here.m_far) * GetThroughClouds();
}
// The light on it, from that of the sky and the whole sun. In the shade 0.2 of the sun are left
// How much of the light of an open field there is at this place, from the side that the surface looks to (probes.h). 1 without
vec3 GetProbe(vec3 normal)
{
	if (LINEAR == 0 || pc[8].x <= 0.0)
		return vec3(1.0);
	vec4 to = vec4(1.0, normal) * 4.0;
	return mix(vec3(1.0), clamp(vec3(dot(pc[8], to), dot(pc[9], to), dot(pc[10], to)), 0.05, 2.5), 0.8);		// not all of it: a door has the light of only one side of its wall
}
vec3 GetThingLight(vec3 sky, vec3 sun, float sunlit, vec3 probe)
{
	if (LINEAR == 0)
		return sun * (0.2 + 0.8 * sunlit) + sky;
	vec3 shade = ToLight(sky + sun * 0.2);
	return ToNumbers(shade * probe + (ToLight(sky + sun) - shade) * (sunlit * SUN_BOOST));
}
// Vulkan always mixes the pixels at the edges of a cube with those of the next side, OpenGL here too (GL_TEXTURE_CUBE_MAP_SEAMLESS), Direct3D 9 never. So nothing is read closer to an edge than half a pixel
vec3 StayOnSide(samplerCube picture, vec3 at)
{
	vec3 sizes = abs(at);
	float largest = max(max(sizes.x, sizes.y), sizes.z), limit = largest * (1.0 - 1.0 / float(textureSize(picture, 0).x));
	return mix(clamp(at, -limit, limit), at, greaterThanEqual(sizes, vec3(largest)));
}
#endif

#if defined(THING) || defined(PAINT)
// ---- Mud and snow on the cars (dirt.h). at: a place in the car, in meters ----
float GetLump(uvec3 cell)		// without a division, as there are 32 of them for a pixel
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
// The colour and how much of the surface is under it
vec4 GetDirt(vec3 normal, Pixel here)
{
	if (DIRT == 0 || pc[5].x + pc[5].y <= 0.01)
		return vec4(0.0);
	vec3 up = pc[3].xyz, forward = pc[4].xyz, right = cross(up, forward);
	vec3 at = vec3(dot(right, here.m_place) - pc[5].w * 4096.0, dot(up, here.m_place) - pc[3].w * 4096.0, dot(forward, here.m_place) - pc[4].w * 4096.0);
	// Thrown up from the ground, and the air behind the car carries it to the back
	float low = 1.0 - smoothstep(0.1, 1.0, at.y) + 0.35 * max(-dot(normal, forward), 0.0) - 0.25 * max(dot(normal, up), 0.0);
	// It turns with a wheel, all around the same
	bool isWheel = pc[5].z < -0.25;
	float sand = isWheel ? -2.0 * pc[5].z - 1.0 : pc[5].z;
	low = isWheel ? 0.8 + 0.5 * length(at.yz) : low;
	vec2 much = pc[5].xy, start = 1.45 - sqrt(much) * 0.66;
	float size = length(fwidth(at));
	if (low * 0.6 + 1.0 < min(start.x, start.y) - 0.22)		// clean whatever the lumps are
		return vec4(0.0);
	// Each layer is turned, else the cells show as a grid. What is finer than a pixel goes to its mean
	const mat3 turned = mat3(0.36, 0.48, -0.8, -0.8, 0.6, 0.0, 0.48, 0.64, 0.6);
	vec3 a = turned * at, b = turned * a, c = turned * b, d = turned * c;
	float fine = mix(GetLumps(c * 41.0), 0.5, smoothstep(0.012, 0.03, size)), finest = mix(GetLumps(d * 97.0), 0.5, smoothstep(0.005, 0.012, size));
	float lumps = GetLumps(a * 4.0) * 0.4 + GetLumps(b * 13.0 + 9.0) * 0.28 + fine * 0.2 + finest * 0.12;
	vec2 share = smoothstep(start - 0.22, start + 0.28, vec2(low * 0.6 + lumps)) * min(much * 20.0, 1.0);
	float grain = (fine + finest) * 0.5;
	vec3 mud = mix(vec3(0.27, 0.195, 0.13), vec3(0.45, 0.36, 0.25), sand) * (0.7 + 0.6 * grain), white = vec3(0.68, 0.72, 0.77) * (0.85 + 0.3 * grain);
	return vec4(mix(mud, white, share.y), 1.0 - (1.0 - share.x * (0.6 + 0.2 * much.x)) * (1.0 - share.y * (0.6 + 0.2 * much.y)));
}
#endif

#ifdef THING
// Loose things, drivers and parts of the cars. Texture 1 says in its alpha how much of the sun a normal gets
void main()
{
	vec4 seen = texture(s0, c0t.xy);
	Pixel here = GetPixel();
	vec3 normal = normalize(c1t.xyz);
	const bool isRough = (MAPS & 1) != 0 || DEEP != 0.0;
	float open = 1.0, shade = 0.0;
	if (isRough)
	{
		vec2 at = c0t.xy;
		Bumps bumps = GetBumps(s0, at, normal, here, true);
		normal = bumps.m_rough;
		if (DEEP != 0.0)
		{
			seen = textureGrad(s0, at, dFdx(c0t.xy), dFdy(c0t.xy));
			open = bumps.m_sky;
			shade = bumps.m_shade;
		}
	}
	float facing = texture(s1, StayOnSide(s1, isRough ? normal : c1t.xyz)).w * (1.0 - shade);
	vec4 dirt = GetDirt(normal, here);
	seen.xyz = mix(seen.xyz, dirt.xyz, dirt.w);
#ifdef HOLES
	// The test compares the 8 bits that the picture gets
	float a = floor(clamp(seen.w, 0.0, 1.0) * 255.0 + 0.5);
	if (alphaFunction != 8 && !(alphaFunction == 5 ? a > alphaReference : alphaFunction == 7 ? a >= alphaReference : alphaFunction == 2 ? a < alphaReference
		: alphaFunction == 4 ? a <= alphaReference : alphaFunction == 3 ? a == alphaReference : alphaFunction == 6 ? a != alphaReference : false))
		discard;
#endif
	float sunlit = GetSunOnThing(here);
	vec3 all = GetThingLight(d0.xyz * GetSkyColor(normal) * open, facing * light.xyz, sunlit, GetProbe(normal) * open);
	vec4 lit = vec4(DOUBLED != 0 ? Limit((all * 0.5 * seen.xyz) * 2.0) : Limit(all) * seen.xyz, seen.w);
	lit.xyz = AddLamps(lit.xyz, seen.xyz, normal, here);
	if (SHINES != 0)
		lit.xyz = mix(AddShine(lit.xyz, normal, normal, normalize(camera[3].xyz - here.m_place), sunlit, GetRoughness(c0t.xy), here), lit.xyz, dirt.w);
	color = Finish(lit);
}
#endif

#if defined(PAINT) || defined(GLASS)
// ---- Drops on the cars in the rain. They lie in cells of the texture, so they stay where they are on the car, but are measured in meters. On what is steep some run down ----
const float DROP_CELL = 0.06, DROP_TILT = 1.2, DROP_LENS = 0.8, DROP_FINE = 0.005, RUN_CELL = 0.2, RUN_WIDE = 0.008;
struct Drops
{
	vec3 m_tilt;		// of the normal
	float m_water;		// 1 where a drop is
	float m_film;		// of water between them, where the rain gets to
	float m_light;		// a drop is a lens: how much brighter it is on the side away from the sun, and darker on the other
};
Drops GetDrops(vec2 at, vec3 normal, Pixel here)
{
	Drops drops = Drops(vec3(0.0), 0.0, 0.0, 0.0);
	vec3 right = dFdx(here.m_ray), down = dFdy(here.m_ray), flatNormal = cross(right, down);
	vec2 du = dFdx(at), dv = dFdy(at);
	float turned = du.x * dv.y - du.y * dv.x, wide = max(length(right), length(down));
	// Closer together than the pixels they would only flicker
	float open = smoothstep(-0.3, 0.1, normal.y), share = clamp(1.5 - 0.5 * wide / DROP_FINE, 0.0, 1.0) * open;
	drops.m_film = 0.7 * open;
	if (share <= 0.0 || abs(turned) < 1e-14)
		return drops;
	flatNormal *= (dot(flatNormal, here.m_ray) > 0.0 ? -1.0 : 1.0) / max(length(flatNormal), 1e-12);
	// How far it is in the world from one end of the texture to the other
	vec3 alongU = (right * dv.y - down * du.y) / turned, alongV = (down * du.x - right * dv.x) / turned;
	vec2 size = vec2(length(alongU), length(alongV));
	float time = -snow.y / RAIN_FALL + 60.0;
	vec3 toSun = GetSunDirection();
	for (int i = 0; i < 2; i++)
	{
		vec2 cells = exp2(floor(log2(max(size, 1e-6) / DROP_CELL) + 0.5)), place = at * cells + float(i) * vec2(0.43, 0.57);
		ivec2 cell = ivec2(floor(place));
		vec2 part = fract(place) - 0.3 - 0.4 * vec2(GetPart(cell, i * 5), GetPart(cell, i * 5 + 1));
		float age = fract(time * 0.125 + GetPart(cell, i * 5 + 2)), large = GetPart(cell, i * 5 + 3);
		float round = DROP_CELL * mix(0.08, 0.26, large * large) * (1.0 - age * age * age);
		vec3 way = (alongU * (part.x / cells.x) + alongV * (part.y / cells.y)) / max(round, 1e-4);
		float far = length(way), inside = 1.0 - smoothstep(0.8, 1.0, far);
		drops.m_tilt += way * (far * inside * DROP_TILT);
		drops.m_water = max(drops.m_water, inside);
		drops.m_light -= dot(way, toSun) * inside * DROP_LENS;
	}
	float steep = smoothstep(0.9, 0.7, abs(flatNormal.y));
	if (steep > 0.0)
	{
		vec2 cells = exp2(floor(log2(max(size, 1e-6) / RUN_CELL) + 0.5)), place = at * cells;
		ivec2 cell = ivec2(floor(place));
		vec2 part = fract(place) - 0.5;
		float age = fract(time * mix(0.25, 0.6, GetPart(cell, 11)) + GetPart(cell, 12));
		vec3 fall = normalize(flatNormal * flatNormal.y - vec3(0.0, 1.0, 0.0)), aside = cross(fall, flatNormal);
		vec3 way = alongU * (part.x / cells.x) + alongV * (part.y / cells.y);
		float behind = (age - 0.5) * RUN_CELL * 0.7 - dot(way, fall);		// above the drop is its trail
		float off = dot(way, aside) - (GetPart(cell, 13) - 0.5) * RUN_CELL * 0.4 - 0.004 * sin(dot(way, fall) * 90.0 + 6.0 * GetPart(cell, 14));
		float tail = clamp(1.0 - behind / (RUN_CELL * 0.45), 0.0, 1.0), narrow = RUN_WIDE * (behind < 0.0 ? 1.0 : 0.35 + 0.65 * tail);
		float far = length(vec2(off, min(behind, 0.0))) / narrow, inside = (1.0 - smoothstep(0.7, 1.0, far)) * smoothstep(0.0, 0.3, tail) * steep * smoothstep(1.0, 0.85, age);
		vec3 tilt = (aside * off - fall * min(behind, 0.0)) / narrow;
		drops.m_tilt += tilt * (inside * DROP_TILT);
		drops.m_water = max(drops.m_water, inside);
		drops.m_light -= dot(tilt, toSun) * inside * DROP_LENS;
	}
	drops.m_tilt *= share;
	drops.m_water *= share;
	drops.m_light *= share;
	return drops;
}
#endif

#ifdef GLASS
// The windows of the cars, only while it rains. The picture of the game, with drops: texture 0 is the dirt, 1 what is mirrored, 2 how much of the sun a normal gets
void main()
{
	Pixel here = GetPixel();
	vec3 view = -normalize(here.m_ray), normal = normalize(c2t.xyz);
	Drops drops = GetDrops(c0t.xy, normal, here);
	normal = normalize(normal + drops.m_tilt);
	vec3 mirror = drops.m_water > 0.0 ? reflect(-view, normal) : c1t.xyz;
	vec4 dirt = texture(s0, c0t.xy), seen = texture(s1, StayOnSide(s1, mirror));
	float edge = drops.m_water > 0.0 ? max(d0.w, 0.375 + 0.625 * pow(1.0 - clamp(abs(dot(normal, view)), 0.0, 1.0), 5.0)) : d0.w;
	vec3 sun = light.xyz * (0.2 + 0.8 * GetSunOnThing(here));		// as on the paint
	vec3 lit = dirt.xyz * clamp(texture(s2, StayOnSide(s2, normal)).w * sun + d0.xyz, 0.0, 1.0);
	float mirrors = clamp(edge - dirt.w, 0.0, 1.0);
	lit = mix(lit, GetGreySky(seen.xyz), mirrors) + sun * (mirrors * seen.w);
	float bright = max(drops.m_light, 0.0);		// what is behind the car, seen through a drop
	lit = lit * max(1.0 + drops.m_light, 0.3) + GetGreySky(textureLod(s1, view * vec3(-1.0, 0.0, -1.0) + vec3(0.0, 0.7, 0.0), 3.0).xyz) * (bright * 0.5);
	color = Finish(vec4(clamp(lit, 0.0, 1.0), clamp(seen.w * 0.5 + clamp(edge + dirt.w, 0.0, 1.0) + 0.3 * drops.m_water, 0.0, 1.0)));
}
#endif

#ifdef PAINT
// Texture 1 is what the car mirrors, with the shine of the sun in its alpha. Dull paint shows it blurred and has a wide shine, polished one the opposite.
// Half of the angle to what is mirrored is that of the normal
vec4 GetPaint(float polished, vec3 at)
{
	vec4 seen = texture(s1, StayOnSide(s1, at), (1.0 - polished) * PAINT_BLUR);
	float rough = mix(0.5, 0.15, polished), a2 = rough * rough * rough * rough;
	float straight = 0.5 + 0.5 * dot(normalize(at), GetSunDirection()), spread = straight * (a2 - 1.0) + 1.0;
	return vec4(seen.xyz, seen.w * 0.7 + min(PAINT_COAT * a2 / (spread * spread * (rough * 2.0 + 1.0)), MOST_SHINE));
}
// The clear coat on paint that is whole: it mirrors sharply, most along the surface. Where the paint is not polished at all is rust, rubber or the inside
vec3 AddCoat(vec3 lit, float coat, vec3 normal, vec3 view, vec3 mirror, float sunlit)
{
	float share = (COAT + COAT_EDGE * pow(1.0 - clamp(dot(normal, view), 0.15, 1.0), 5.0)) * coat;
	float straight = 0.5 + 0.5 * dot(normalize(mirror), GetSunDirection()), spread = straight * (COAT_SHINE - 1.0) + 1.0;
	float shine = min(COAT * COAT_SHINE / (spread * spread), COAT_MOST) * coat * sunlit;
	vec3 seen = texture(s1, StayOnSide(s1, mirror), 1.0).xyz;
	if (LINEAR == 0)
		return clamp(mix(lit, seen, share) + light.xyz * shine, 0.0, 1.0);
	return ToNumbers(mix(ToLight(lit), ToLight(seen), share) + ToLight(light.xyz) * shine);
}
// The paint of the cars: texture 0 new, 2 damaged, with the alpha of the second colour between them. Their alpha is how polished they are, 3 is as 1 for a thing
void main()
{
	vec4 fresh = texture(s0, c0t.xy), damaged = texture(s2, c2t.xy);
	vec3 normal = normalize(c3t.xyz), mirror = c1t.xyz, view = vec3(0.0);
	float hurt = d1.w;		// for each corner of a triangle. So with materials the scratches, where both pictures differ most, come first
	Pixel here = GetPixel();
	if (SHINES != 0)
	{
		hurt = clamp(hurt + (length(damaged.xyz - fresh.xyz) - 0.25) * 6.0 * hurt * (1.0 - hurt), 0.0, 1.0);
		view = -normalize(here.m_ray);
		vec3 change = vec3(0.0);
		if (HAS_BUMPS != 0)
		{
			vec2 at = c2t.xy;
			Bumps bumps = GetBumps(s2, at, normal, here, false);
			change = (bumps.m_rough - bumps.m_flat) * hurt;
		}
		if ((MAPS & 1) != 0)
		{
			vec2 at = c0t.xy;
			Bumps bumps = GetBumps(s0, at, normal, here, true);
			change += (bumps.m_rough - bumps.m_flat) * (1.0 - hurt);
		}
		normal = normalize(normal + change);
		mirror = reflect(-view, normal);
	}
	vec4 seen = hurt * (damaged - fresh) + fresh, dirt = GetDirt(normal, here);
	seen = mix(seen, vec4(dirt.xyz, 0.0), dirt.w);
	Drops drops = Drops(vec3(0.0), 0.0, 0.0, 0.0);
	if (RAIN > 0.0 && IsRaining())
	{
		drops = GetDrops(c0t.xy, normal, here);
		normal = normalize(normal + drops.m_tilt);
		mirror = reflect(-view, normal);
		seen.xyz *= max(1.0 - 0.15 * drops.m_film + drops.m_light, 0.2);
	}
	float polished = clamp(seen.w, 0.0, 1.0), coat = 1.0;
	if ((MAPS & 2) != 0)
	{
		coat = clamp((0.5 - GetRoughness(c0t.xy)) / 0.35, 0.0, 1.0);		// as GetPaint makes it rough
		polished = mix(coat, polished, hurt);
	}
	coat *= 1.0 - dirt.w;
	vec4 mirrored = SHINES != 0 ? GetPaint(polished, mirror) : texture(s1, StayOnSide(s1, mirror));
	float facing = texture(s3, StayOnSide(s3, SHINES != 0 ? normal : c3t.xyz)).w;
	float sunlit = GetSunOnThing(here), mirrors = clamp(seen.w * d0.w, 0.0, 1.0);
	vec3 sun = light.xyz * (0.2 + 0.8 * sunlit), all = GetThingLight(d0.xyz * GetSkyColor(normal), facing * light.xyz, sunlit, GetProbe(normal)), lit;
	if (LINEAR != 0)
	{
		lit = ToLight(Limit(seen.xyz * all)) + min(ToLight(sun * (seen.w * mirrored.w)), vec3(MOST_SHINE));		// wide, so it would make dark paint milky as light
		lit = ToNumbers(mix(lit, ToLight(mirrored.xyz), mirrors));
	}
	else
	{
		lit = clamp((seen.xyz * (all * 0.5) + sun * (seen.w * mirrored.w) * 0.5) * 2.0, 0.0, 1.0);
		lit = mirrors * (mirrored.xyz - lit) + lit;
	}
	if (SHINES != 0)
		lit = AddCoat(lit, max(clamp((fresh.w - 0.06) * 8.0, 0.0, 1.0) * coat * (1.0 - hurt), max(drops.m_water, drops.m_film)), normal, view, mirror, sunlit);
	color = Finish(vec4(AddLamps(lit, seen.xyz, normal, here), seen.w));
}
#endif
