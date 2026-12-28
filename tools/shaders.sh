#!/bin/bash
# Makes port/src/OcclusionShaders.h, GlowShaders.h, AirShaders.h, TemporalShaders.h, SurfaceShaders.h, PathShaders.h and PanelShaders.h from the .glsl files beside them. Needs glslangValidator and spirv-val, and only after a change of the shaders
set -e
cd "$(dirname "$0")/../port/src"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
words() { od -An -v -tx4 -w32 "$1" | sed 's/ \([0-9a-f]\{8\}\)/ 0x\1,/g; s/^ /\t/'; }
# make FILE NAME SHADER..: a shader is the name of its words and what is defined for it, or a file that is there already
make()
{
	local file=$1 name=$2 shader
	shift 2
	echo "// Made by tools/shaders.sh from $file, do not edit"
	echo "static const char $name[] ="
	sed 's/\\/\\\\/g; s/"/\\"/g; s/^/\t"/; s/$/\\n"/' "$file"
	echo "	;"
	for shader in "$@"; do
		if [[ $shader == *:* ]]; then
			printf '#version 450\n#define %s\n#ifndef BLOCK_PLACE\n#define BLOCK_PLACE , set = 3, binding = 0\n#define FIRST_PLACE set = 2, binding = 0\n#endif\n#define SECOND_PLACE set = 2, binding = 1\n#define THIRD_PLACE set = 2, binding = 2\n' "${shader#*:}" \
				| cat - "$file" > "$work/${shader%:*}.frag"
			shader=${shader%:*}.frag
		fi
		glslangValidator -V --target-env vulkan1.0 "$work/$shader" -o "$work/out.spv" >&2
		spirv-val --target-env vulkan1.0 "$work/out.spv"
		echo "static const unsigned int ${shader%.*}[] ="
		echo "{"
		words "$work/out.spv"
		echo "};"
	done
}
printf '#version 450\nvoid main()\n{\n\tgl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);\n}\n' > "$work/s_screenVertexCode.vert"
make occlusion.glsl s_occlusionText s_screenVertexCode.vert s_findCode:FIND s_useCode:USE > "$work/occlusion.h"
make glow.glsl s_glowText s_glowFirstCode:FIRST s_glowDownCode:DOWN s_glowUpCode:UP s_glowLastCode:LAST > "$work/glow.h"
make air.glsl s_airText s_airFindCode:FIND s_airUseCode:USE > "$work/air.h"
make temporal.glsl s_temporalText s_temporalCameraCode:CAMERA $'s_temporalObjectCode:OBJECT\n#define BLOCK_PLACE , set = 3, binding = 1\n#define FIRST_PLACE set = 2, binding = 4' $'s_temporalHolesCode:HOLES\n#define BLOCK_PLACE , set = 3, binding = 1\n#define FIRST_PLACE set = 2, binding = 4\n#define PICTURE_PLACE set = 2, binding = 0\n#define COORDINATES_PLACE location = 2' s_temporalMixCode:MIX s_temporalCopyCode:COPY > "$work/temporal.h"
make surfaces.glsl s_surfacesText s_groundCode:GROUND $'s_groundMirrorCode:GROUND\n#define MIRRORS' s_paintedCode:PAINTED $'s_paintedMirrorCode:PAINTED\n#define MIRRORS' \
	s_thingCode:THING $'s_thingMirrorCode:THING\n#define MIRRORS' $'s_thingHolesCode:THING\n#define HOLES' s_paintCode:PAINT $'s_paintMirrorCode:PAINT\n#define MIRRORS' $'s_waterCode:WATER\n#define MIRRORS' s_cloudsCode:CLOUDS s_glassCode:GLASS > "$work/surfaces.h"
# The path tracer only has Vulkan 1.3: modern FILE NAME [STAGE DEFINE]
modern()
{
	local stage=${3:-comp}
	echo "// Made by tools/shaders.sh from $1, do not edit"
	printf '#version 460\n%s\n' "${4:+#define $4}" | cat - "$1" > "$work/$2.$stage"
	glslangValidator -V --target-env vulkan1.3 "$work/$2.$stage" -o "$work/out.spv" >&2
	spirv-val --target-env vulkan1.3 --scalar-block-layout "$work/out.spv"
	echo "static const unsigned int $2[] ="
	echo "{"
	words "$work/out.spv"
	echo "};"
}
{ modern path.glsl s_pathCode; modern path.glsl s_smokeCode comp SMOKE; modern path.glsl s_liveCode comp LIVE; modern path.glsl s_airCode comp AIR; modern path.glsl s_filterCode comp FILTER; modern path.glsl s_smoothCode comp SMOOTH; modern path.glsl s_showCode comp SHOW; modern path.glsl s_measureCode comp MEASURE; modern path.glsl s_developCode comp DEVELOP; } > "$work/path.h"
{ modern panels.glsl s_panelVertexCode vert VERTEX; modern panels.glsl s_panelPixelCode frag; } > "$work/panels.h"
mv "$work/panels.h" PanelShaders.h
mv "$work/path.h" PathShaders.h
mv "$work/occlusion.h" OcclusionShaders.h
mv "$work/glow.h" GlowShaders.h
mv "$work/air.h" AirShaders.h
mv "$work/temporal.h" TemporalShaders.h
mv "$work/surfaces.h" SurfaceShaders.h
