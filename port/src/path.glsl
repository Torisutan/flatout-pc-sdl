// The picture of the path tracer. The world is still empty
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 1, binding = 0, rgba8) uniform writeonly image2D picture;
layout(buffer_reference, scalar) readonly buffer Values		// PathValues in PathRenderer.cpp
{
	uvec2 size;
	float time;		// seconds
};
layout(push_constant) uniform Constants { Values values; };

void main()
{
	uvec2 pixel = gl_GlobalInvocationID.xy;
	if (all(lessThan(pixel, values.size)))
		imageStore(picture, ivec2(pixel), vec4(0.0, 0.0, 0.0, 1.0));
}
