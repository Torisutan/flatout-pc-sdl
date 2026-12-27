#!/bin/bash
# Makes port/src/OcclusionShaders.h from port/src/occlusion.glsl. Needs glslangValidator and spirv-val, and only after a change of the shaders
set -e
cd "$(dirname "$0")/../port/src"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
words() { od -An -v -tx4 -w32 "$1" | sed 's/ \([0-9a-f]\{8\}\)/ 0x\1,/g; s/^ /\t/'; }
{
	echo "// Made by tools/shaders.sh from occlusion.glsl, do not edit"
	echo "static const char s_occlusionText[] ="
	sed 's/\\/\\\\/g; s/"/\\"/g; s/^/\t"/; s/$/\\n"/' occlusion.glsl
	echo "	;"
	printf '#version 450\nvoid main()\n{\n\tgl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);\n}\n' > "$work/s_screenVertexCode.vert"
	for shader in s_findCode:FIND s_useCode:USE; do
		printf '#version 450\n#define %s\n#define BLOCK_PLACE , set = 3, binding = 0\n#define FIRST_PLACE set = 2, binding = 0\n#define SECOND_PLACE set = 2, binding = 1\n' "${shader#*:}" \
			| cat - occlusion.glsl > "$work/${shader%:*}.frag"
	done
	for file in s_screenVertexCode.vert s_findCode.frag s_useCode.frag; do
		glslangValidator -V --target-env vulkan1.0 "$work/$file" -o "$work/out.spv" >&2
		spirv-val --target-env vulkan1.0 "$work/out.spv"
		echo "static const unsigned int ${file%.*}[] ="
		echo "{"
		words "$work/out.spv"
		echo "};"
	done
} > "$work/made.h"
mv "$work/made.h" OcclusionShaders.h
