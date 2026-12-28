// The picture of the path tracer. So far only a wall of all textures that the game has loaded, to see that they arrive: the left half of each as it is, the right one through light and back
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_samplerless_texture_functions : require
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler samplers[4];		// + 1: single pixels, + 2: not repeated
layout(set = 0, binding = 1) uniform texture2D textures[];		// see PathTexture::m_slot
layout(set = 1, binding = 0, rgba16f) uniform writeonly image2D picture;
layout(buffer_reference, scalar) readonly buffer Slots { uint slots[]; };
layout(buffer_reference, scalar) readonly buffer Values		// PathValues in PathRenderer.cpp
{
	uvec2 size;
	float time;		// seconds
	uint numSlots;
	Slots slots;
};
layout(push_constant) uniform Constants { Values values; };

vec3 ToNumbers(vec3 light) { return mix(1.055 * pow(max(light, 0.0), vec3(1.0 / 2.4)) - 0.055, 12.92 * light, lessThan(light, vec3(0.0031308))); }

void main()
{
	uvec2 pixel = gl_GlobalInvocationID.xy, size = values.size;
	if (any(greaterThanEqual(pixel, size)))
		return;
	float side = max(floor(sqrt(float(size.x) * float(size.y) / float(max(values.numSlots, 1u)))), 1.0);
	uint columns;
	do		// until all have a place
		columns = uint(float(size.x) / side--);
	while (columns * uint(float(size.y) / (side + 1.0)) < values.numSlots && side > 1.0);
	side += 1.0;
	vec2 at = (vec2(pixel) + 0.5) / side;
	uint number = uint(at.y) * columns + uint(at.x);
	vec3 numbers = vec3(0.1);
	if (uint(at.x) < columns && number < values.numSlots)
	{
		uint slot = values.slots.slots[number];
		vec2 place = fract(at);
		float level = log2(max(float(max(textureSize(textures[nonuniformEXT(slot)], 0).x, textureSize(textures[nonuniformEXT(slot)], 0).y)) / side, 1.0));
		if (place.x < 0.5)
			numbers = textureLod(sampler2D(textures[nonuniformEXT(slot)], samplers[2]), place, level).rgb;
		else
			numbers = ToNumbers(textureLod(sampler2D(textures[nonuniformEXT(slot + 1)], samplers[2]), place, level).rgb);
	}
	imageStore(picture, ivec2(pixel), vec4(numbers, 1.0));
}
