// Compiled with the real headers of Windows, not with those of port/include.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <stdio.h>
#include <string>

// In a laptop with two graphics chips the drivers of NVIDIA and AMD look for these names, and let OpenGL draw with the fast one
extern "C"
{
	__declspec(dllexport) DWORD NvOptimusEnablement = 1;
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

int fnmatch(const char *pattern, const char *name, int flags)
{
	for (; *pattern; pattern++, name++)
	{
		if (*pattern == '*')
		{
			while (*pattern == '*')
				pattern++;
			if (!*pattern)
				return 0;
			for (; *name; name++)
			{
				if (fnmatch(pattern, name, flags) == 0)
					return 0;
			}
			return 1;
		}
		if (!*name || (*pattern != '?' && tolower((unsigned char)*pattern) != tolower((unsigned char)*name)))
			return 1;
	}
	return *name ? 1 : 0;
}

ssize_t pread(int file, void *buffer, size_t size, long long offset)
{
	HANDLE handle = (HANDLE)_get_osfhandle(file);
	OVERLAPPED place = {};
	place.Offset = (DWORD)offset;
	place.OffsetHigh = (DWORD)(offset >> 32);
	DWORD done = 0;
	if (!ReadFile(handle, buffer, (DWORD)size, &done, &place) && GetLastError() != ERROR_HANDLE_EOF)
	{
		errno = EIO;
		return -1;
	}
	return done;
}

// The program belongs to the windows, so it has no console of its own. Output that goes to a file or a pipe stays as it is
void UseConsole()
{
	bool hasOut = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) != FILE_TYPE_UNKNOWN, hasErr = GetFileType(GetStdHandle(STD_ERROR_HANDLE)) != FILE_TYPE_UNKNOWN;
	if ((hasOut && hasErr) || !AttachConsole(ATTACH_PARENT_PROCESS))
		return;
	if (!hasOut)
		freopen("CONOUT$", "w", stdout);
	if (!hasErr)
		freopen("CONOUT$", "w", stderr);
	setvbuf(stderr, NULL, _IONBF, 0);
}

std::string GetSteamFolder()
{
	char path[MAX_PATH];
	DWORD size = sizeof(path);
	if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", RRF_RT_REG_SZ, NULL, path, &size) == ERROR_SUCCESS)
		return path;
	return "C:/Program Files (x86)/Steam";
}
