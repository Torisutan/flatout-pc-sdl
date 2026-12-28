// Mixes the pictures of a view over time (temporal.h). tools/shaders.sh makes TemporalShaders.h from this file.
// CAMERA: the way of each pixel since the last picture, when only the camera moves. OBJECT: the same for a thing that is drawn again, with a matrix of its own. HOLES: leaves and fences, which are not in the depth, and flakes of snow, which have no texture (look.x is 1). MIX: the picture. COPY: puts it on the screen
layout(std140 BLOCK_PLACE) uniform Temporal
{
	mat4 before;
	vec4 area;
	vec4 shift;
	vec4 look;
};
layout(FIRST_PLACE) uniform sampler2D first;		// the depth, or the picture
layout(SECOND_PLACE) uniform sampler2D second;		// the picture before
layout(THIRD_PLACE) uniform sampler2D third;		// the map: the way as a part of the view, the distance and that in the last picture
layout(location = 0) out vec4 color;

float GetDistance(float depth) { return shift.w / (depth - shift.z); }
vec4 GetWay(float depth)
{
	vec2 at = (gl_FragCoord.xy - 0.5 - area.xy) / area.zw;		// the pixels of Direct3D 9 begin in their middle
	vec4 place = before * vec4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, depth, 1.0);
	vec2 then = place.w > 0.0 ? vec2(place.x, -place.y) / place.w * 0.5 + 0.5 : vec2(-9.0);
	float distance = GetDistance(depth);
	return vec4(then - at - shift.xy, distance, place.w * distance);	// the place on the screen is one divided by the distance
}

#ifdef CAMERA
void main() { color = GetWay(texelFetch(first, ivec2(gl_FragCoord.xy), 0).x); }
#endif
#ifdef OBJECT
void main()
{
	// Only where it is what one sees
	float distance = GetDistance(gl_FragCoord.z);
	if (abs(GetDistance(texelFetch(first, ivec2(gl_FragCoord.xy), 0).x) - distance) > 0.005 + 0.001 * distance)
		discard;
	color = GetWay(gl_FragCoord.z);
}
#endif
#ifdef HOLES
layout(PICTURE_PLACE) uniform sampler2D s0;
layout(COORDINATES_PLACE) in vec4 c0t;
void main()
{
	float distance = GetDistance(gl_FragCoord.z);
	if ((look.x < 1.0 && texture(s0, c0t.xy).w < 0.5) || distance > GetDistance(texelFetch(first, ivec2(gl_FragCoord.xy), 0).x) * 1.001 + 0.005)
		discard;
	color = GetWay(gl_FragCoord.z);
}
#endif
#ifdef COPY
const float SHARPER = 0.5;
// A little sharper, as mixing makes it softer, but never beyond the colours around
void main()
{
	ivec2 p = ivec2(gl_FragCoord.xy), from = ivec2(area.xy), to = from + ivec2(area.zw) - 1;
	vec3 c = texelFetch(first, p, 0).xyz, least = c, most = c, sum = vec3(0.0);
	for (int i = 0; i < 4; i++)
	{
		vec3 other = texelFetch(first, clamp(p + (i < 2 ? ivec2(i * 2 - 1, 0) : ivec2(0, i * 2 - 5)), from, to), 0).xyz;
		least = min(least, other);
		most = max(most, other);
		sum += other;
	}
	color = vec4(clamp(c + (c - sum * 0.25) * SHARPER, least, most), 1.0);
}
#endif
#ifdef MIX
const float SHARE = 0.06, STILL_SHARE = 0.02;		// of the new picture
const float NARROW = 1.5, TRUST = 0.1;		// when it is smaller, in pixels of the large one
// Light much brighter than white counts less, or a single such pixel stays for long
vec3 Press(vec3 c) { return c / (1.0 + max(max(c.x, c.y), c.z)); }
vec3 Release(vec3 c) { return c / max(1.0 - max(max(c.x, c.y), c.z), 0.01); }
vec3 ReadBefore(vec2 at) { return textureLod(second, clamp(at, area.xy + 0.5, area.xy + area.zw - 0.5) * look.yz, 0.0).xyz; }
// Sharper than the mean of four pixels (Catmull-Rom, without the corners), which would blur the picture a little more each time
vec3 ReadSharp(vec2 at)
{
	vec2 middle = floor(at - 0.5) + 0.5, f = at - middle;
	vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (1.5 * f - 2.5), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (0.5 * f - 0.5);
	vec2 w12 = w1 + w2, p0 = middle - 1.0, p12 = middle + w2 / w12, p3 = middle + 2.0;
	float a = w12.x * w0.y, b = w0.x * w12.y, c = w12.x * w12.y, d = w3.x * w12.y, e = w12.x * w3.y;
	vec3 sum = ReadBefore(vec2(p12.x, p0.y)) * a + ReadBefore(vec2(p0.x, p12.y)) * b + ReadBefore(p12) * c + ReadBefore(vec2(p3.x, p12.y)) * d + ReadBefore(vec2(p12.x, p3.y)) * e;
	return max(sum / (a + b + c + d + e), 0.0);
}
void main()
{
	// The new picture may be smaller, and the place of its pixels is moved: those around count by how close they are to where this one would be
	vec4 source = before[0];
	vec2 larger = area.zw / source.zw, place = (gl_FragCoord.xy - 0.5 - area.xy) / larger + source.xy, moved = shift.xy * source.zw, nearest = floor(place - moved + 0.5);
	ivec2 p = ivec2(nearest), from = ivec2(source.xy), to = from + ivec2(source.zw) - 1;
	p = clamp(p, from, to);
	bool isSmaller = larger.x > 1.01;
	float narrow = isSmaller ? NARROW : 20.0;
	moved = nearest + moved - place;
	vec2 away = moved * larger;
	float weight = exp(-narrow * dot(away, away)), weights = weight, trust = isSmaller ? exp(-TRUST * dot(away, away)) : 1.0;
	vec3 now = Press(texelFetch(first, p, 0).xyz), near = now * weight, least = now, most = now, sum = now, squares = now * now;
	// The edge of a thing moves with it, so what counts is the closest around the pixel
	ivec2 q = ivec2(vec2(p) / look.w), mapFrom = ivec2(source.xy / look.w), mapTo = ivec2((source.xy + source.zw) / look.w) - 1;
	vec4 way = texelFetch(third, q, 0);
	float distance = way.z, distanceBefore = way.w;
	vec2 ownWay = way.xy;
	for (int i = 0; i < 9; i++)
	{
		if (i == 4)
			continue;
		ivec2 side = ivec2(i % 3, i / 3) - 1;
		vec3 other = Press(texelFetch(first, clamp(p + side, from, to), 0).xyz);
		least = min(least, other);
		most = max(most, other);
		away = (vec2(side) + moved) * larger;
		weight = exp(-narrow * dot(away, away));
		near += other * weight;
		weights += weight;
		sum += other;
		squares += other * other;
		vec4 otherWay = texelFetch(third, clamp(q + side, mapFrom, mapTo), 0);
		if (otherWay.z < min(way.z, distance * 0.9))		// not along a surface, whose own way is the right one
			way = otherWay;
	}
	if (isSmaller)
		now = near / weights;
	vec2 at = gl_FragCoord.xy + way.xy * area.zw;
	from = ivec2(area.xy);
	to = from + ivec2(area.zw) - 1;
	// Hidden in the last picture behind something that was closer: the picture before keeps the distance of each pixel
	ivec2 own = ivec2(floor(gl_FragCoord.xy + ownWay * area.zw - 0.5));
	float farthest = 0.0;
	for (int i = 0; i < 4; i++)
		farthest = max(farthest, texelFetch(second, clamp(own + ivec2(i & 1, i >> 1), from, to), 0).w);
	bool wasHidden = farthest < min(distanceBefore, 1000.0) * 0.95 - 0.1;
	if (look.x >= 1.0 || wasHidden || any(lessThan(at, area.xy)) || any(greaterThan(at, area.xy + area.zw)))
	{
		color = vec4(Release(now), min(distance, 1000.0));
		return;
	}
	// What cannot be from this surface, by the colours around the pixel, is drawn towards them: it was hidden before, or something else was there
	// Where nothing moves there is more trust in it, or the picture trembles with the shift
	float pixels = length(way.xy * area.zw) / look.w, moves = clamp(pixels, 0.0, 1.0);
	vec3 mean = sum / 9.0, spread = sqrt(max(squares / 9.0 - mean * mean, 0.0)) * mix(2.0, 1.0, moves) + 0.002;
	vec3 low = mix(mean - spread, max(least, mean - spread), moves), high = mix(mean + spread, min(most, mean + spread), moves), middle = (low + high) * 0.5, reach = (high - low) * 0.5 + 0.0005;
	vec3 then = Press(ReadSharp(at)), off = abs((then - middle) / reach);
	float excess = max(max(off.x, off.y), off.z);
	then = middle + (then - middle) / max(excess, 1.0);
	float share = mix(STILL_SHARE, SHARE, moves) + clamp(pixels * 0.1, 0.0, 1.0) * (0.2 + 0.4 * clamp(excess - 1.0, 0.0, 1.0));
	color = vec4(Release(mix(then, near / weights, share * trust)), min(distance, 1000.0));
}
#endif
