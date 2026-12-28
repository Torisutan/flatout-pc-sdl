// Light brighter than white spreads around where it is (glow.h). The picture has 16 bits a colour then. tools/shaders.sh makes GlowShaders.h from this file.
// The bright parts go through pictures that are half as large each time, and back up, which adds them all; the last shader puts that over the picture.
layout(std140 BLOCK_PLACE) uniform Glow
{
	vec4 area;		// what may be read, as parts of the picture: left, top, right, bottom. Two views do not shine into each other
	vec4 texel;		// 1 / width and 1 / height of what is read, then of what is drawn into
	vec4 look;		// brightness from which it glows, how strong, brightness from which the picture gets softer towards white, 1 or more: with the light of OPTION_LIGHT, what is above 1 is how much of the colours is gone (rain)
};
layout(FIRST_PLACE) uniform sampler2D source;
layout(SECOND_PLACE) uniform sampler2D glow;
layout(location = 0) out vec4 color;

vec2 Inside(vec2 at) { return clamp(at, area.xy + texel.xy * 0.5, area.zw - texel.xy * 0.5); }
vec3 Read(float x, float y) { return textureLod(source, Inside(gl_FragCoord.xy * texel.zw + vec2(x, y) * texel.xy), 0.0).xyz; }

vec3 ToLight(vec3 numbers) { return look.w > 0.0 ? pow(max(numbers, 0.0), vec3(2.2)) : numbers; }

#ifdef FIRST
// A single very bright pixel counts less, otherwise it flickers
vec4 GetBright(vec3 light)
{
	light = ToLight(light);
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
	vec3 light = ToLight(textureLod(source, at, 0.0).xyz) + textureLod(glow, Inside(at), 0.0).xyz * look.y;
	if (look.w > 0.0)
	{
		// As film: more between dark and bright around the grey in the middle, then softly to white, where strong colours lose some of themselves
		const float GREY = 0.18, CONTRAST = 1.12, SOFT = 0.55;
		light = mix(light, vec3(0.94, 0.99, 1.05) * dot(light, vec3(0.2126, 0.7152, 0.0722)), look.w - 1.0) * (1.0 + 0.6 * (look.w - 1.0));		// the eye gets used to less light
		light = GREY * pow(light / GREY, vec3(CONTRAST));
		float most = max(max(light.x, light.y), light.z);
		light = mix(light, vec3(dot(light, vec3(0.2126, 0.7152, 0.0722))), clamp((most - 1.0) * 0.15, 0.0, 0.6));
		vec3 less = SOFT + (1.0 - SOFT) * (1.0 - exp((SOFT - light) / (1.0 - SOFT)));
		color = vec4(pow(mix(light, less, greaterThan(light, vec3(SOFT))), vec3(1.0 / 2.2)), 1.0);
		return;
	}
	vec3 soft = look.z + (1.0 - look.z) * (1.0 - exp((look.z - light) / (1.0 - look.z)));
	color = vec4(mix(light, soft, greaterThan(light, vec3(look.z))), 1.0);
}
#endif
