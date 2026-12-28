// Menus and gauges of the game over the picture of the path tracer, see PathPanels.cpp. The numbers are mixed as they are, as in the original
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
struct Corner { vec2 position, place; vec4 color; };
layout(buffer_reference, scalar) readonly buffer Corners { Corner corners[]; };
layout(push_constant, scalar) uniform Constants		// PanelValues in PathPanels.cpp
{
	Corners corners;
	uint slots[2], numTextures;
	uint smpl;
	float leastAlpha;		// what has less is a hole
};
#ifdef VERTEX
layout(location = 0) out vec4 color;
layout(location = 1) out vec2 place;
void main()
{
	Corner corner = corners.corners[gl_VertexIndex];
	color = corner.color;
	place = corner.place;
	gl_Position = vec4(corner.position, 0.0, 1.0);
}
#else
layout(set = 0, binding = 0) uniform sampler samplers[8];
layout(set = 0, binding = 1) uniform texture2D textures[];
layout(location = 0) in vec4 color;
layout(location = 1) in vec2 place;
layout(location = 0) out vec4 result;
void main()
{
	result = color;
	if (numTextures > 0)
	{
		vec4 first = texture(sampler2D(textures[slots[0]], samplers[smpl]), place);
		result.a *= first.a;
		if (numTextures > 1)
			result.rgb = first.rgb * texture(sampler2D(textures[slots[1]], samplers[smpl]), place).rgb;		// the colour is not used, as in the original
		else
			result.rgb *= first.rgb;
	}
	if (floor(result.a * 255.0 + 0.5) < leastAlpha)
		discard;
}
#endif
