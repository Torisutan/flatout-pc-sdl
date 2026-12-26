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
				"  -setup          language, resolution, picture and sound\n");
			return 0;
		}
		else
			commandLine += (commandLine.empty() ? "" : " ") + std::string(arguments[i]);
	}
	ChoosePicture(!getenv("FO_SCRIPT") || getenv("FO_PICTURE"));	// a comparison with a recording only needs the simulation
	StartReplay();	// before the folder changes, its files are relative to the one of the caller
	if (!ChooseFolders(folder, userFolder))
		return 1;
	return WinMain((HINSTANCE)0x400000, NULL, &commandLine[0], SW_SHOWNORMAL);
}
