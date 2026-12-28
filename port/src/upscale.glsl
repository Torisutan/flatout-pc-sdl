// What lies between path.glsl and the shaders of FSR 3.1 (third_party/fsr3): their inputs, and the picture that they made. tools/shaders.sh makes FsrShaders.h of it
#extension GL_EXT_scalar_block_layout : require
layout(local_size_x = 8, local_size_y = 8) in;
layout(push_constant, scalar) uniform Constants
{
	ivec2 first, size;		// of this view in the picture that is read or written
	float exposure;			// FSR thinks that 1 is white
};
#ifdef BEGIN
layout(binding = 0, rgba16f) uniform readonly image2D matteOne;
layout(binding = 1, r32f) uniform readonly image2D seenFar;
layout(binding = 2, rgba16f) uniform readonly image2D seenMotion;
layout(binding = 3, rgba16f) uniform readonly image2D glowLight;
layout(binding = 4, rgba16f) uniform writeonly image2D color;
layout(binding = 5, r32f) uniform writeonly image2D depth;
layout(binding = 6, rg16f) uniform writeonly image2D motion;
layout(binding = 7, r8) uniform writeonly image2D reactive;
const float SHORTEST = 0.1;			// as in Upscaler.cpp
void main()
{
	ivec2 to = ivec2(gl_GlobalInvocationID.xy), from = to + first;
	if (any(greaterThanEqual(to, size)))
		return;
	vec4 moved = imageLoad(seenMotion, from);
	float far = imageLoad(seenFar, from).r;
	imageStore(color, to, vec4(min(imageLoad(matteOne, from).rgb * exposure, vec3(1000.0)), 1.0));
	imageStore(depth, to, vec4(far > 0.0 ? SHORTEST / max(far, SHORTEST) : 0.0));
	imageStore(motion, to, moved.w > 0.0 ? vec4(moved.xy, 0.0, 0.0) : vec4(float(size.x) * 2.0, 0.0, 0.0, 0.0));		// what was not there comes from outside the picture
	// Smoke, drops and stones fly in another way than what is behind them
	imageStore(reactive, to, vec4(min(1.0 - imageLoad(glowLight, from).a, 0.9)));
}
#else
layout(binding = 0, rgba16f) uniform readonly image2D made;
layout(binding = 1, rgba32f) uniform writeonly image2D collected;
const float WORTH = 16.0;		// as in SMOOTH of path.glsl
void main()
{
	ivec2 from = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(from, size)))
		return;
	vec3 light = max(imageLoad(made, from).rgb, vec3(0.0)) / max(exposure, 1.0e-9);
	if (any(isnan(light)) || any(isinf(light)))
		light = vec3(0.0);
	imageStore(collected, from + first, vec4(min(light, vec3(30000.0)), 1.0) * WORTH);
}
#endif
