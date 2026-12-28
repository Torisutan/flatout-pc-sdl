cmake_minimum_required(VERSION 3.16)
project(flatout VERSION 0.3.0 LANGUAGES C CXX)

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

file(GLOB LUA third_party/lua-5.0.2/src/*.c)
add_library(lua STATIC ${LUA})
target_include_directories(lua PUBLIC third_party/lua-5.0.2/include PRIVATE third_party/lua-5.0.2/src)
target_compile_definitions(lua PUBLIC LUA_NUMBER=float)
target_compile_options(lua PRIVATE -w)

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

# The game. src/lmem.c is its own version of a file of Lua
file(GLOB GAME src/*.cpp src/lmem.c port/game/*.cpp)
if(WIN32)
	# Global objects are set up from the last file to the first there. The heap of the strings has to come before the strings, as on the other systems
	list(REVERSE GAME)
endif()
add_library(game OBJECT ${GAME})
target_include_directories(game PRIVATE port/include include third_party/lua-5.0.2/src)
target_link_libraries(game PRIVATE lua zlib114)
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
else()
	add_executable(flatout ${PORT} $<TARGET_OBJECTS:game>)
endif()
target_include_directories(flatout PRIVATE port/include include)
target_compile_definitions(flatout PRIVATE PORT_VERSION="${PROJECT_VERSION}")
target_link_libraries(flatout PRIVATE lua zlib114 vorbis theora)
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
