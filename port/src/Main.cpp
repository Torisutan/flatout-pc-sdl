// Start of the program: finds the data of the game and calls its WinMain.
#include <string>
#include <windows.h>
#include "Port.h"

// Two scripts are part of the exe and not of the archives. They belong to the game, so they are read from the exe that the player owns.
extern char g_hostScript[3468];
extern char g_windowFunctionsScript[7947];
alignas(4) char g_hostScript[3468];
alignas(4) char g_windowFunctionsScript[7947];

static bool ReadScripts()
{
	FILE *file = fopen(FindPath("flatout.exe").c_str(), "rb");
	if (!file)
		return false;
	bool read = !fseek(file, 0x259FE0, SEEK_SET) && fread(g_hostScript, sizeof(g_hostScript), 1, file) == 1
		&& !fseek(file, 0x25B018, SEEK_SET) && fread(g_windowFunctionsScript, sizeof(g_windowFunctionsScript), 1, file) == 1;
	fclose(file);
	unsigned int hash = 2166136261u;
	for (char c : g_hostScript)
		hash = (hash ^ (unsigned char)c) * 16777619u;
	for (char c : g_windowFunctionsScript)
		hash = (hash ^ (unsigned char)c) * 16777619u;
	return read && hash == 0x60FE7CA5u;
}

int main(int count, char **arguments)
{
	std::string commandLine;
	const char *folder = getenv("FLATOUT_DATA");
	for (int i = 1; i < count; i++)
	{
		if (!strcmp(arguments[i], "--data") && i + 1 < count)
			folder = arguments[++i];
		else
			commandLine += (commandLine.empty() ? "" : " ") + std::string(arguments[i]);
	}
	ChoosePicture(!getenv("FO_SCRIPT") || getenv("FO_PICTURE"));	// a comparison with a recording only needs the simulation
	StartReplay();	// before the folder changes, its files are relative to the one of the caller
	if (folder && !SetCurrentDirectoryA(folder))
	{
		fprintf(stderr, "cannot open the folder %s\n", folder);
		return 1;
	}
	if (!ReadScripts())
	{
		fprintf(stderr, "There is no flatout.exe of version 1.1 here. Start the program in the folder of the game or name it with --data FOLDER.\n");
		return 1;
	}
	return WinMain((HINSTANCE)0x400000, NULL, &commandLine[0], SW_SHOWNORMAL);
}
