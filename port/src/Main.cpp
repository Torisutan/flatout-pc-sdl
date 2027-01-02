// Start of the program: reads the command line and calls the WinMain of the game.
#include <string>
#include <windows.h>
#include "Port.h"
#include "System.h"

int main(int count, char **arguments)
{
	UseConsole();
	std::string commandLine;
	const char *folder = getenv("FLATOUT_DATA"), *userFolder = getenv("FLATOUT_USER");
	if (!userFolder)
		userFolder = getenv("RECOMPLAUNCHER_DATA");		// a launcher wants everything in one folder
	for (int i = 1; i < count; i++)
	{
		if (!strcmp(arguments[i], "--data") && i + 1 < count)
			folder = arguments[++i];
		else if (!strcmp(arguments[i], "--user") && i + 1 < count)
			userFolder = arguments[++i];
		else if (!strcmp(arguments[i], "--help") || !strcmp(arguments[i], "--version"))
		{
			printf("FlatOut SDL " PORT_VERSION "\n\n"
				"  --data FOLDER   the game with patch 1.1, also FLATOUT_DATA. Without it: the folder chosen last, this one, that of the program, Steam\n"
				"  --user FOLDER   for saved games, options and pictures, also FLATOUT_USER\n"
				"  -setup          language, resolution, picture and sound, then ends\n"
				"  --settings      the same, then starts the game\n"
				"  --size SIZE     such as 1920x1080, or desktop. For this start, as the next ones\n"
				"  --antialiasing N   0, 2, 4 or 8\n"
				"  --window, --fullscreen\n"
				"  --server HOST[:PORT][#CODE]   where the list of internet games comes from, \"\" for none\n");
			return 0;
		}
		else if (int used = TakeArgument(arguments[i], i + 1 < count ? arguments[i + 1] : NULL))
			i += used - 1;
		else
			commandLine += (commandLine.empty() ? "" : " ") + std::string(arguments[i]);
	}
	OpenLog(userFolder);
	ChoosePicture(!getenv("FO_SCRIPT") || getenv("FO_PICTURE") || getenv("FO_RECORD"));	// a comparison with a recording only needs the simulation
	StartReplay();	// before the folder changes, its files are relative to the one of the caller
	if (!ChooseFolders(folder, userFolder))
		return EXIT_NO_GAME;
	return WinMain((HINSTANCE)0x400000, NULL, &commandLine[0], SW_SHOWNORMAL);
}
