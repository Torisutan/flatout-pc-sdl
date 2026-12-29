cmake_minimum_required(VERSION 3.16)
project(flatout VERSION 0.2.2 LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
set(CMAKE_C_FLAGS_RELWITHDEBINFO "-O2 -g")
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g")

option(BUILD_32 "Build with pointers of 32 bits, as the original has them" OFF)
if(BUILD_32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
	add_compile_options(-m32)
	add_link_options(-m32)
endif()

# A compiler may turn a loop over characters into a call of wcslen, which counts characters of 32 bits
add_compile_options(-fno-builtin-wcslen)

# Single precision without extra bits, as the x87 of the original does it with its precision control, and no reordering or merging of operations.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86|AMD64|i.86")
	add_compile_options(-msse2 -mfpmath=sse)
endif()
add_compile_options(-ffp-contract=off -fsigned-char -fwrapv -fno-strict-aliasing -fno-delete-null-pointer-checks)

# The PSP has no doubles, and nobody compares its races with those of the original. OFF gives a program for the recordings (port/game/Replay.cpp)
option(FAST_FLOATS "Calculate with single precision only, not as the original to the bit" ${PSP})

if(PSP)
	add_compile_definitions(_GNU_SOURCE)
	set(LUA_OPTIONS USE_POPEN=0)
	# What is never called takes memory there too
	add_compile_options(-fno-math-errno)	# else some square roots go through the library, which has no use for the instruction
	add_compile_options(-ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>)
endif()

file(GLOB LUA third_party/lua-5.0.2/src/*.c)
add_library(lua STATIC ${LUA})
target_include_directories(lua PUBLIC third_party/lua-5.0.2/include PRIVATE third_party/lua-5.0.2/src)
target_compile_definitions(lua PUBLIC LUA_NUMBER=float)
target_compile_options(lua PRIVATE -w)
target_compile_definitions(lua PRIVATE ${LUA_OPTIONS})

file(GLOB ZLIB third_party/zlib-1.1.4/*.c)
add_library(zlib114 STATIC ${ZLIB})
target_include_directories(zlib114 PUBLIC third_party/zlib-1.1.4)
target_compile_options(zlib114 PRIVATE -std=gnu89 -w)

add_library(vorbis STATIC third_party/stb/stb_vorbis.c)
target_include_directories(vorbis PUBLIC third_party/stb)
target_compile_definitions(vorbis PRIVATE STB_VORBIS_NO_STDIO STB_VORBIS_NO_PUSHDATA_API)
target_compile_options(vorbis PRIVATE -w)

file(GLOB THEORA third_party/theora/lib/*.c)
add_library(theora STATIC ${THEORA})
target_include_directories(theora PUBLIC third_party/theora/include)
target_compile_options(theora PRIVATE -w)

if(NOT PSP)
	file(GLOB MESHOPTIMIZER third_party/meshoptimizer/*.cpp)
	add_library(meshoptimizer STATIC ${MESHOPTIMIZER})
	target_compile_options(meshoptimizer PRIVATE -std=gnu++17 -w)
endif()

# The game. src/lmem.c is its own version of a file of Lua
file(GLOB GAME src/*.cpp src/lmem.c port/game/*.cpp)
if(WIN32)
	# Global objects are set up from the last file to the first there. The heap of the strings has to come before the strings, as on the other systems
	list(REVERSE GAME)
endif()
add_library(game OBJECT ${GAME})
target_include_directories(game PRIVATE port/include include third_party/lua-5.0.2/src)
target_link_libraries(game PRIVATE lua zlib114)
if(FAST_FLOATS)
	target_compile_definitions(game PRIVATE FAST_FLOATS)
	target_compile_options(game PRIVATE -fsingle-precision-constant -fno-signed-zeros -fno-trapping-math)
endif()
# The game moves objects with strings as plain memory. The new string of libstdc++ has a pointer into itself, the old one does not
target_compile_definitions(game PRIVATE _GLIBCXX_USE_CXX11_ABI=0)
option(ORIGINAL_LAYOUT "Give the objects of the game the layout of the original, to compare them with tools/trace/watch.py" OFF)
if(ORIGINAL_LAYOUT)
	target_compile_definitions(game PRIVATE PORT_ORIGINAL_LAYOUT)
endif()
set_source_files_properties(src/lmem.c PROPERTIES LANGUAGE C)
option(STRICT "Show the warnings of the game's code too, which are off because it is kept as it was" OFF)
if(NOT STRICT)
	target_compile_options(game PRIVATE -w)
endif()
target_compile_options(game PRIVATE -fshort-wchar $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++98>
	$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:GNU>>:-fpermissive>
	$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:Clang,AppleClang>>:-Wno-error=address-of-temporary>
)
target_precompile_headers(game PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/port/include/compat.h>)

file(GLOB PORT port/src/*.cpp)
if(WIN32)
	# Bit fields as on the other systems
	add_compile_options(-mno-ms-bitfields)
	target_compile_options(game PRIVATE -mno-ms-bitfields)
	list(FILTER PORT EXCLUDE REGEX "/Udp.cpp$")
	list(REVERSE PORT)
	# With the real headers of Windows
	add_library(system OBJECT port/windows/System.cpp port/windows/Udp.cpp)
	enable_language(RC)
	add_executable(flatout WIN32 ${PORT} $<TARGET_OBJECTS:game> $<TARGET_OBJECTS:system> port/windows/flatout.rc)
	target_link_libraries(flatout PRIVATE ws2_32 iphlpapi advapi32)
elseif(PSP)
	list(FILTER PORT EXCLUDE REGEX "/(Udp|Joysticks|GlRenderer|GpuRenderer|GlShader|SpirvShader)\\.cpp$")
	file(GLOB PSP_PORT port/psp/*.cpp)
	add_executable(flatout ${PORT} ${PSP_PORT} $<TARGET_OBJECTS:game>)
else()
	add_executable(flatout ${PORT} $<TARGET_OBJECTS:game>)
endif()
target_include_directories(flatout PRIVATE port/include include)
target_compile_definitions(flatout PRIVATE PORT_VERSION="${PROJECT_VERSION}" $<$<BOOL:${FAST_FLOATS}>:FAST_FLOATS>)
target_link_libraries(flatout PRIVATE lua zlib114 vorbis theora)
if(NOT PSP)
	target_link_libraries(flatout PRIVATE meshoptimizer)
endif()
target_compile_options(flatout PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17 -Wall -Wno-attributes $<$<CXX_COMPILER_ID:GNU>:-Wno-class-memaccess> -Wno-exceptions -Wno-overloaded-virtual -fshort-wchar -include compat.h>)
if(ORIGINAL_LAYOUT)
	target_compile_definitions(flatout PRIVATE PORT_ORIGINAL_LAYOUT)
endif()
find_package(Threads REQUIRED)
target_link_libraries(flatout PRIVATE Threads::Threads)
option(STATIC_SDL "Put SDL3 and the C++ library into the program, for packages" OFF)
if(WIN32)
	find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3-shared)
	target_link_libraries(flatout PRIVATE SDL3::SDL3-shared)
	target_link_options(flatout PRIVATE -static)
elseif(STATIC_SDL)
	find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3-static)
	target_link_libraries(flatout PRIVATE SDL3::SDL3-static)
	if(NOT APPLE)
		# There the C++ library is a part of the system
		target_link_options(flatout PRIVATE -static-libgcc -static-libstdc++)
	endif()
else()
	# The package of a system with 64 bits does not name its library for 32 bits, the linker finds it
	find_path(SDL3_INCLUDE SDL3/SDL.h REQUIRED)
	target_include_directories(flatout PRIVATE ${SDL3_INCLUDE})
	if(APPLE)
		# Homebrew has its libraries where the linker does not look
		find_library(SDL3_LIBRARY SDL3 REQUIRED)
		target_link_libraries(flatout PRIVATE ${SDL3_LIBRARY})
	else()
		target_link_libraries(flatout PRIVATE SDL3)
	endif()
endif()
if(PSP)
	# After everything else, or the calls of the system go to the wrong places
	target_link_libraries(flatout PRIVATE GL pspgu pspvram pspvfpu pspge pspdisplay pspctrl pspaudio psphprm psppower pspsascore)
	target_link_options(flatout PRIVATE -Wl,--wrap=_malloc_r,--wrap=_free_r,--wrap=_realloc_r,--wrap=_calloc_r,--wrap=_memalign_r)
	# Without what is never called. The linker does not know that the tables with the calls of the system are needed
	execute_process(COMMAND ${CMAKE_LINKER} --verbose OUTPUT_VARIABLE LINKER_SCRIPT)
	string(REGEX REPLACE "^.*======+\n(.*)\n======+.*$" "\\1" LINKER_SCRIPT "${LINKER_SCRIPT}")
	string(REGEX REPLACE "(\\*\\(\\.(lib\\.(ent|stub)|sceStub|rodata\\.sce)[^)]*\\))" "KEEP (\\1)" LINKER_SCRIPT "${LINKER_SCRIPT}")
	# The processor keeps 16 KB of the program at hand: two pieces for each place in 8 KB. Functions that run by turns must not have the same places there, or
	# they push each other out, and a picture of a race takes 7 % longer. The list is the result of a search with a model of that memory, with what ran in some
	# pictures. After ALIGN the next 8 KB begin, a line with @ is a file of a library. The rest of each 8 KB is filled with functions that a race does not need.
	# A name that does not exist any more does no harm
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS port/psp/order.txt)
	file(STRINGS port/psp/order.txt ORDER)
	list(TRANSFORM ORDER REPLACE "^ALIGN$" ". = ALIGN(8192)|\n    ")
	list(TRANSFORM ORDER REPLACE "^@(.+)$" ". = ALIGN(16)| \\1(.text)\n    ")
	list(TRANSFORM ORDER REPLACE "^([^.*]+[^|]*)$" ". = ALIGN(16)| *(.text.\\1)\n    ")
	list(JOIN ORDER "" ORDER)
	string(REPLACE "|" ";" ORDER "${ORDER}")
	string(REPLACE "*(.text .stub" "${ORDER}*(.text .stub" LINKER_SCRIPT "${LINKER_SCRIPT}")
	if(LINKER_SCRIPT MATCHES "KEEP \\(\\*\\(\\.lib\\.stub\\)\\)")
		file(WRITE ${CMAKE_BINARY_DIR}/psp.ld "${LINKER_SCRIPT}")
		target_link_options(flatout PRIVATE -Wl,--gc-sections -Wl,-T,${CMAKE_BINARY_DIR}/psp.ld)
		set_property(TARGET flatout APPEND PROPERTY LINK_DEPENDS ${CMAKE_BINARY_DIR}/psp.ld)
	endif()
	# EBOOT.PBP for the memory stick, out of a copy as the program itself keeps its names. MEMSIZE: models after the first one have twice the memory
	add_custom_command(TARGET flatout POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:flatout> eboot.elf
		COMMAND $ENV{PSPDEV}/bin/psp-fixup-imports eboot.elf
		COMMAND $ENV{PSPDEV}/bin/psp-strip eboot.elf
		COMMAND $ENV{PSPDEV}/bin/mksfoex -d MEMSIZE=1 FlatOut PARAM.SFO
		COMMAND $ENV{PSPDEV}/bin/pack-pbp EBOOT.PBP PARAM.SFO NULL NULL NULL NULL NULL eboot.elf NULL > pbp.txt
		COMMAND ${CMAKE_COMMAND} -E rm eboot.elf
		WORKING_DIRECTORY ${CMAKE_BINARY_DIR} VERBATIM)
endif()
