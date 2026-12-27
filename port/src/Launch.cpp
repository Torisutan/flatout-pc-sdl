// What the command line chooses for one start, and how the program behaves when a launcher such as RecompLauncher started it: the settings of the game are shown there, so the
// window with the settings only comes when it is asked for, and messages go into a file that the launcher finds.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <SDL3/SDL.h>
#include "Port.h"
#include "System.h"

static int s_width, s_height;		// 0: as in the settings
static bool s_desktopSize, s_showSettings;
static int s_samples = -1, s_fullScreen = -1;

bool IsFromLauncher()
{
	static const char *const text = getenv("RECOMPLAUNCHER");
	return text && !strcmp(text, "1") && !IsReplay();
}

int TakeArgument(const char *argument, const char *next)
{
	if (!strcmp(argument, "--window") || !strcmp(argument, "--fullscreen"))
		s_fullScreen = !strcmp(argument, "--fullscreen");
	else if (!strcmp(argument, "--settings"))
		s_showSettings = true;
	else if (!strcmp(argument, "-setup") || !strcmp(argument, "setup"))
	{
		s_showSettings = true;
		return 0;		// the game knows this one as well
	}
	else if (!strcmp(argument, "--size") && next)
	{
		s_desktopSize = !strcmp(next, "desktop");
		if (!s_desktopSize && (sscanf(next, "%dx%d", &s_width, &s_height) != 2 || s_width < 640 || s_height < 480 || s_width > 8192 || s_height > 8192))
		{
			fprintf(stderr, "--size needs a size from 640x480 to 8192x8192, or desktop\n");
			s_width = s_height = 0;
		}
		return 2;
	}
	else if (!strcmp(argument, "--antialiasing") && next)
	{
		s_samples = atoi(next);
		return 2;
	}
	else
		return 0;
	return 1;
}

bool PortHidesSettings() { return IsFromLauncher() && !s_showSettings; }
int PortShowsSettings() { return s_showSettings && !IsReplay(); }

bool WantsFullScreen(bool chosen)
{
	if (IsReplay() || getenv("FLATOUT_WINDOW"))
		return false;
	const char *mode = getenv("RECOMPLAUNCHER_MODE");
	if (s_fullScreen < 0 && IsFromLauncher() && mode && !strcmp(mode, "bigpicture"))
		return true;
	return s_fullScreen < 0 ? chosen : s_fullScreen != 0;
}

bool PortGetWantedSize(int *width, int *height)
{
#ifdef __PSP__
	*width = 480;		// there is only this one, for a comparison with a recording too
	*height = 272;
	return true;
#endif
	if (IsReplay() || (!s_desktopSize && !s_width))
		return false;
	if (s_desktopSize)
		return PortGetDesktopSize(width, height);
	*width = s_width;
	*height = s_height;
	return true;
}

int PortGetWantedSamples(int chosen, unsigned int types)
{
	if (IsReplay() || s_samples < 0)
		return chosen;
	int samples = s_samples < 16 ? s_samples : 16;
	while (samples > 1 && !(types & (1u << samples)))
		samples--;
	return samples > 1 ? samples : 0;
}

void OpenLog(const char *folder)
{
	if (!IsFromLauncher() || !folder || !*folder)
		return;
	std::string logs = std::string(folder) + "/logs", name = logs + "/flatout-sdl.log", last = logs + "/flatout-sdl-last.log";
	mkdir(folder, 0777);
	mkdir(logs.c_str(), 0777);
	remove(last.c_str());
	rename(name.c_str(), last.c_str());
	if (!freopen(name.c_str(), "w", stderr))
		return;
	setvbuf(stderr, NULL, _IONBF, 0);
	int version = SDL_GetVersion();
	fprintf(stderr, "FlatOut SDL " PORT_VERSION ", %s, SDL %d.%d.%d\n", SDL_GetPlatform(), SDL_VERSIONNUM_MAJOR(version), SDL_VERSIONNUM_MINOR(version), SDL_VERSIONNUM_MICRO(version));
}
