// The picture of the path tracer. So far only a sky with a sun that moves, to see that pictures arrive
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0, rgba16f) uniform writeonly image2D picture;
layout(push_constant) uniform Values
{
	uvec2 size;
	float time;		// seconds
};

vec3 ToNumbers(vec3 light) { return pow(max(light, 0.0), vec3(1.0 / 2.2)); }

void main()
{
	uvec2 pixel = gl_GlobalInvocationID.xy;
	if (any(greaterThanEqual(pixel, size)))
		return;
	vec2 at = (vec2(pixel) + 0.5) / vec2(size), way = (at - vec2(0.5 + 0.3 * sin(time), 0.35)) * vec2(float(size.x) / float(size.y), 1.0);
	vec3 light = mix(vec3(0.10, 0.25, 0.60), vec3(0.65, 0.75, 0.85), at.y);
	light += vec3(1.0, 0.8, 0.5) * (smoothstep(0.052, 0.048, length(way)) + 0.02 / (dot(way, way) * 20.0 + 0.05));
	imageStore(picture, ivec2(pixel), vec4(ToNumbers(light / (1.0 + light)), 1.0));
}
