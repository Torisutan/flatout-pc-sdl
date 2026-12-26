#!/bin/bash
# Builds dinput8.dll into the folder given. INC: folders with the headers of Visual C++ 7.1 and the Platform SDK, LIB: its import libraries.
set -e
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
printf 'EXPORTS\n DirectInput8Create\n' > "$T/t.def"; I=(); for i in ${INC//:/ }; do I+=(-isystem "$i"); done
clang++ --target=i686-pc-windows-msvc -O1 -fms-extensions -fms-compatibility-version=13.10 -fno-builtin -fno-exceptions -fno-rtti -mno-sse -w -nostdinc "${I[@]}" -c trace.cpp -o "$T/trace.obj"
lld-link /nologo /dll /nodefaultlib /safeseh:no /entry:DllMain /subsystem:windows "/def:$T/t.def" "/out:$1/dinput8.dll" "$T/trace.obj" "$LIB/Kernel32.Lib" "$LIB/User32.Lib" "$LIB/WinMM.Lib"
