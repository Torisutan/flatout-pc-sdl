# Builds for Windows on Linux: cmake -B build-windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=port/windows/toolchain.cmake -DCMAKE_PREFIX_PATH=FOLDER_OF_SDL3
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
