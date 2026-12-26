// What Windows has not under the names of POSIX. On Windows it is in port/windows/System.cpp, which uses the real windows.h.
#ifndef PORT_SYSTEM_H
#define PORT_SYSTEM_H

#ifdef _WIN32
#include <string>
#include <direct.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/types.h>

#define O_CLOEXEC (_O_NOINHERIT | _O_BINARY)
#define FNM_CASEFOLD 0
int fnmatch(const char *pattern, const char *name, int flags);		// 0: fits. Always without upper and lower case
ssize_t pread(int file, void *buffer, size_t size, long long offset);
inline int mkdir(const char *name, int) { return _mkdir(name); }
inline char *realpath(const char *name, char *path) { return _fullpath(path, name, PATH_MAX); }
void UseConsole();		// messages go to the console that started the program, if there is one
std::string GetSteamFolder();
#else
#include <fnmatch.h>
inline void UseConsole() {}
#endif

#endif
