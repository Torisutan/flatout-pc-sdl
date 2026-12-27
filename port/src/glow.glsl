// Light brighter than white spreads around where it is (glow.h). The picture has 16 bits a colour then. tools/shaders.sh makes GlowShaders.h from this file.
// The bright parts go through pictures that are half as large each time, and back up, which adds them all; the last shader puts that over the picture.
layout(std140 BLOCK_PLACE) uniform Glow
{
	vec4 area;		// what may be read, as parts of the picture: left, top, right, bottom. Two views do not shine into each other
	vec4 texel;		// 1 / width and 1 / height of what is read, then of what is drawn into
	vec4 look;		// brightness from which it glows, how strong, brightness from which the picture gets softer towards white
};
layout(FIRST_PLACE) uniform sampler2D source;
layout(SECOND_PLACE) uniform sampler2D glow;
layout(location = 0) out vec4 color;

vec2 Inside(vec2 at) { return clamp(at, area.xy + texel.xy * 0.5, area.zw - texel.xy * 0.5); }
vec3 Read(float x, float y) { return textureLod(source, Inside(gl_FragCoord.xy * texel.zw + vec2(x, y) * texel.xy), 0.0).xyz; }

#ifdef FIRST
// A single very bright pixel counts less, otherwise it flickers
vec4 GetBright(vec3 light)
{
	float most = dot(light, vec3(0.299, 0.587, 0.114));		// as the eye sees it: a blue sky does not glow
	return vec4(light * (max(0.0, most - look.x) / max(most, 0.001)), 1.0) / (1.0 + most);
}
void main()
{
	vec4 sum = GetBright(Read(-1.0, -1.0)) + GetBright(Read(1.0, -1.0)) + GetBright(Read(-1.0, 1.0)) + GetBright(Read(1.0, 1.0));
	color = vec4(sum.xyz / sum.w, 1.0);
}
#endif
#ifdef DOWN
void main()
{
	vec3 sum = Read(0.0, 0.0) * 4.0 + Read(-1.0, -1.0) + Read(1.0, -1.0) + Read(-1.0, 1.0) + Read(1.0, 1.0);
	color = vec4(sum / 8.0, 1.0);
}
#endif
#ifdef UP
void main()
{
	vec3 sum = Read(0.0, 0.0) * 4.0 + (Read(-1.0, 0.0) + Read(1.0, 0.0) + Read(0.0, -1.0) + Read(0.0, 1.0)) * 2.0
		+ Read(-1.0, -1.0) + Read(1.0, -1.0) + Read(-1.0, 1.0) + Read(1.0, 1.0);
	color = vec4(sum / 16.0, 1.0);
}
#endif
#ifdef LAST
void main()
{
	vec2 at = gl_FragCoord.xy * texel.zw;
	vec3 light = textureLod(source, at, 0.0).xyz + textureLod(glow, Inside(at), 0.0).xyz * look.y;
	vec3 soft = look.z + (1.0 - look.z) * (1.0 - exp((look.z - light) / (1.0 - look.z)));
	color = vec4(mix(light, soft, greaterThan(light, vec3(look.z))), 1.0);
}
#endif
