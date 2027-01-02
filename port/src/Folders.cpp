// Where the game is, whether it is complete, and where saved games go.
#include <algorithm>
#include <atomic>
#include <errno.h>
#include <limits.h>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include <windows.h>
#include <SDL3/SDL.h>
#include "PackedExe.h"
#include "Port.h"
#include "System.h"

// Two scripts are part of the exe and not of the archives. They belong to the game, so they are read from the exe that the player owns.
extern char g_hostScript[3468];
extern char g_windowFunctionsScript[7947];
alignas(4) char g_hostScript[3468];
alignas(4) char g_windowFunctionsScript[7947];

// Finds a script by the hash of its bytes, as an exe of another shop can have it at another place than that of the patch 1.1
static bool FindScript(const std::string &exe, size_t usualPlace, unsigned long long wanted, char *script, size_t size)
{
	const unsigned long long factor = 0x01000193;
	const auto add = [&](unsigned long long hash, char c) { return hash * factor + (unsigned char)c + 1; };
	if (exe.size() < size)
		return false;
	unsigned long long highest = 1;		// what the first byte is multiplied with
	for (size_t i = 1; i < size; i++)
		highest *= factor;
	const auto test = [&](size_t first, size_t last)
	{
		unsigned long long hash = 0;
		for (size_t i = 0; i < size; i++)
			hash = add(hash, exe[first + i]);
		for (size_t place = first; ; place++)
		{
			if (hash == wanted)
			{
				memcpy(script, &exe[place], size);
				return true;
			}
			if (place == last)
				return false;
			hash = add(hash - ((unsigned char)exe[place] + 1) * highest, exe[place + size]);
		}
	};
	const size_t last = exe.size() - size;
	return (usualPlace <= last && test(usualPlace, usualPlace)) || test(0, last);
}

static std::string ReadText(const std::string &path);

static bool ReadScripts()
{
	std::string exe = ReadText(FindPath("flatout.exe"));
	if (IsPackedExe(exe))
		exe = UnpackExe(exe);
	return FindScript(exe, 0x259FE0, 0x85b6ebe70e012a02ull, g_hostScript, sizeof(g_hostScript)) && FindScript(exe, 0x25B018, 0x17d338f36421276dull, g_windowFunctionsScript, sizeof(g_windowFunctionsScript));
}

static const char *const USER_FOLDERS[] = { "savegame", "screenshots", "textures" };
static std::string s_userFolder;		// with a slash at the end, empty for that of the game

std::string GetFolderOf(const std::string &path)
{
	if (s_userFolder.empty())
		return "";
	for (const char *name : USER_FOLDERS)
	{
		size_t length = strlen(name);
		if (!strncasecmp(path.c_str(), name, length) && (path[length] == '\0' || path[length] == '/'))
			return s_userFolder;
	}
	return "";
}

void ShowMessage(const char *title, const char *text)
{
	fprintf(stderr, "%s: %s\n", title, text);
	if (HasPicture() && !IsReplay())
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, title, text, NULL);
}

static std::mutex s_writeErrorMutex;
static std::string s_writeError;
static std::atomic<bool> s_hasWriteError;

void ReportWriteError(const std::string &path, int error)
{
	std::string text = path.empty() ? strerror(error) : path + ": " + strerror(error);
	fprintf(stderr, "cannot write: %s\n", text.c_str());
	std::lock_guard<std::mutex> lock(s_writeErrorMutex);
	if (s_writeError.empty())
	{
		s_writeError = text;
		s_hasWriteError = true;
	}
}

void ShowWriteError()
{
	if (!s_hasWriteError.exchange(false))
		return;
	std::string text;
	{
		std::lock_guard<std::mutex> lock(s_writeErrorMutex);
		text = s_writeError;
	}
	ShowMessage("FlatOut", ("Your progress or options could not be saved.\n\n" + text + "\n\nThe folder is " + (s_userFolder.empty() ? "that of the game" : s_userFolder)).c_str());
}

static bool IsFile(const std::string &path)
{
	struct stat status;
	return stat(path.c_str(), &status) == 0 && S_ISREG(status.st_mode);
}

static std::string ReadText(const std::string &path)
{
	std::string text;
	if (FILE *file = fopen(path.c_str(), "rb"))
	{
		char buffer[4096];
		while (size_t size = fread(buffer, 1, sizeof(buffer), file))
			text.append(buffer, size);
		fclose(file);
	}
	return text;
}

// The parts between quotes, which are the names of the archives in filesystem.ini and the paths in libraryfolders.vdf
static std::vector<std::string> GetQuoted(const std::string &text)
{
	std::vector<std::string> parts;
	for (size_t start = text.find('"'); start != std::string::npos; start = text.find('"', start))
	{
		std::string part;
		for (start++; start < text.size() && text[start] != '"'; start++)
		{
			if (text[start] == '\\' && start + 1 < text.size())
				start++;
			part += text[start];
		}
		parts.push_back(part);
		if (start < text.size())
			start++;
	}
	return parts;
}

// The version of GOG has no archives and no lists of them, but the same files in the folder "data", with those of the patch
static bool HasLooseFiles()
{
	if (IsFile(FindPath("filesystem.ini")))
		return false;
	for (const char *name : { "data/scripts/main.bed", "data/language/languages.dat", "data/global/fonts/fonts.bed", "data/equipmnt/equipment.bed" })
	{
		if (!IsFile(FindPath(name)))
			return false;
	}
	return true;
}

// Since 2024 Steam has a version by ZOOM Platform. The files of the patch are in its large archive, so it has no list of them
static bool IsNewRelease()
{
	const std::vector<std::string> archives = GetQuoted(ReadText(FindPath("filesystem.ini")));
	return std::find(archives.begin(), archives.end(), "zoom_platform.bfs") != archives.end();
}

// What the current folder lacks, a line for each. Empty when the game is complete
static std::string FindMissing()
{
	std::string missing;
	const bool isLoose = HasLooseFiles(), isNew = IsNewRelease();
	for (const char *list : { "filesystem.ini", "patch.ini" })
	{
		if (isNew && !strcmp(list, "patch.ini"))
			break;
		if (isLoose)
			break;
		bool isPatch = !strcmp(list, "patch.ini");
		std::string path = FindPath(list);
		if (!IsFile(path))
		{
			missing += std::string(list) + (isPatch ? " is missing, it belongs to the patch 1.1\n" : " is missing\n");
			continue;
		}
		for (const std::string &archive : GetQuoted(ReadText(path)))
		{
			if (!IsFile(FindPath(archive.c_str())))
				missing += archive + (isPatch ? " is missing, it belongs to the patch 1.1\n" : " is missing\n");
		}
	}
	if (!IsFile(FindPath("flatout.exe")))
		missing += "flatout.exe is missing\n";
	else if (!ReadScripts())
		missing += IsPackedExe(ReadText(FindPath("flatout.exe"))) ? "flatout.exe is packed in a way that is not known here\n" : "flatout.exe is not that of version 1.1\n";
	return missing;
}

static std::vector<std::string> ListFolders()
{
	std::vector<std::string> folders;
	std::string last = ReadText(s_userFolder + "folder.txt");
	if (!last.empty())
		folders.push_back(last);
	folders.push_back(".");
	const char *image = getenv("APPIMAGE");		// the file, the program itself runs from a folder inside of it
	if (image && strrchr(image, '/'))
		folders.push_back(std::string(image, strrchr(image, '/') - image));
	if (const char *program = SDL_GetBasePath())
	{
		folders.push_back(program);
#ifdef __APPLE__
		// That is Contents/Resources inside of FlatOut SDL.app, the player sees only the folder around it
		std::string path = program;
		size_t end = path.rfind(".app/Contents/");
		if (end != std::string::npos)
			folders.push_back(path.substr(0, path.rfind('/', end) + 1));
#endif
	}
#ifdef _WIN32
	folders.push_back("C:/GOG Games/FlatOut");
	folders.push_back("C:/Program Files (x86)/GOG Galaxy/Games/FlatOut");
	std::vector<std::string> steams(1, GetSteamFolder());
#else
	std::vector<std::string> steams;
	if (const char *home = getenv("HOME"))
	{
		for (const char *steam : { "/.local/share/Steam", "/.steam/steam", "/.var/app/com.valvesoftware.Steam/.local/share/Steam", "/Library/Application Support/Steam" })
			steams.push_back(std::string(home) + steam);
		// The installer of GOG for Linux keeps the game inside of its Wine, the last one is Heroic
		for (const char *gog : { "/GOG Games/FlatOut/prefix/drive_c/GOG Games/FlatOut", "/GOG Games/FlatOut", "/Games/Heroic/FlatOut" })
			folders.push_back(std::string(home) + gog);
	}
#endif
	for (const std::string &base : steams)
	{
		folders.push_back(base + "/steamapps/common/FlatOut");
		std::vector<std::string> parts = GetQuoted(ReadText(base + "/steamapps/libraryfolders.vdf"));
		for (size_t i = 0; i + 1 < parts.size(); i++)
		{
			if (parts[i] == "path")
				folders.push_back(parts[i + 1] + "/steamapps/common/FlatOut");
		}
	}
	return folders;
}

static void OnFolder(void *data, const char *const *files, int)
{
	std::pair<std::string, bool> &result = *(std::pair<std::string, bool> *)data;
	if (files && files[0])
		result.first = files[0];
	else if (!files)
		fprintf(stderr, "cannot show a dialog: %s\n", SDL_GetError());
	result.second = true;
}

// Empty when the player wants to quit
static std::string AskForFolder(const std::string &text)
{
	fprintf(stderr, "%s\n", text.c_str());
	if (!HasPicture() || IsReplay() || IsFromLauncher() || !SDL_InitSubSystem(SDL_INIT_VIDEO))
		return "";
	const SDL_MessageBoxButtonData buttons[] =
	{
		{ SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit" }, { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose folder" }		// Windows cuts off longer ones
	};
	SDL_MessageBoxData box = {};
	box.flags = SDL_MESSAGEBOX_INFORMATION;
	box.title = "FlatOut";
	box.message = text.c_str();
	box.numbuttons = 2;
	box.buttons = buttons;
	int button = 0;
	if (!SDL_ShowMessageBox(&box, &button) || button != 1)
		return "";
	std::pair<std::string, bool> result("", false);
	SDL_ShowOpenFolderDialog(OnFolder, &result, NULL, NULL, false);
	while (!result.second)
	{
		SDL_PumpEvents();
		SDL_Delay(10);
	}
	return result.first;
}

static bool ChooseGameFolder(const char *given)
{
	char start[4096];
	if (!getcwd(start, sizeof(start)))
		start[0] = '\0';
	std::string wrong, missing;		// the first folder that has a part of the game
	for (const std::string &folder : given ? std::vector<std::string>(1, given) : ListFolders())
	{
		if (chdir(start) || chdir(folder.c_str()))
			continue;
		std::string lacks = FindMissing();
		if (lacks.empty())
			return true;
		if (wrong.empty() && (given || IsFile(FindPath("filesystem.ini")) || IsFile(FindPath("flatout.exe"))))
		{
			char path[4096];
			wrong = getcwd(path, sizeof(path)) ? path : folder;
			missing = lacks;
		}
	}
	for (;;)
	{
		const char *help = "\n\nThe port needs the files of the game with the patch 1.1. Those of Steam and GOG have it already. Only for a disc, or an old version from Steam's betas, copy patch1.bfs, patch.ini and flatout.exe of the patch into the folder.";
		std::string text = wrong.empty() ? given ? "Cannot open the folder " + std::string(given) + "." : std::string("The game was not found.") : "The game in " + wrong + " is not complete:\n\n" + missing;
		while (text.back() == '\n')
			text.pop_back();
		std::string folder = AskForFolder(text + help);
		if (folder.empty())
			return false;
		wrong = folder;
		if (chdir(folder.c_str()))
		{
			missing = "It cannot be opened";
			continue;
		}
		missing = FindMissing();
		if (missing.empty())
		{
			if (FILE *file = fopen((s_userFolder + "folder.txt").c_str(), "wb"))
			{
				fwrite(folder.data(), folder.size(), 1, file);
				fclose(file);
			}
			return true;
		}
	}
}

// Saved games that the player has from the original. The display and sound settings of Windows stay behind
static void CopySavedGames(const std::string &from)
{
	std::string to = s_userFolder + "Savegame";
	int count = 0;
	if (mkdir(to.c_str(), 0777))
	{
		// A launcher may have made it for the options, which are no saved game
		char **own = SDL_GlobDirectory(to.c_str(), NULL, 0, &count);
		bool hasMore = !own;
		for (int i = 0; own && i < count; i++)
			hasMore |= strcasecmp(own[i], "port.cfg") != 0;
		SDL_free(own);
		if (hasMore)
			return;
	}
	char **names = SDL_GlobDirectory(from.c_str(), NULL, 0, &count);
	for (int i = 0; names && i < count; i++)
	{
		if (strcasecmp(names[i], "device.cfg") && strcasecmp(names[i], "port.cfg") && IsFile(from + "/" + names[i]) && !SDL_CopyFile((from + "/" + names[i]).c_str(), (to + "/" + names[i]).c_str()))
			fprintf(stderr, "cannot copy %s: %s\n", names[i], SDL_GetError());
	}
	if (count)
		fprintf(stderr, "saved games copied from %s\n", from.c_str());
	SDL_free(names);
}

bool ChooseFolders(const char *gameFolder, const char *userFolder)
{
	std::string user;
	if (userFolder)
	{
		mkdir(userFolder, 0777);
		char path[PATH_MAX];
		if (!realpath(userFolder, path))
		{
			ShowMessage("FlatOut", ("Cannot open the folder " + std::string(userFolder) + " for saved games.").c_str());
			return false;
		}
		user = std::string(path) + "/";
	}
	else if (!IsReplay())
	{
		if (char *path = SDL_GetPrefPath(NULL, "flatout-sdl"))
		{
			user = path;
			SDL_free(path);
		}
		else
			fprintf(stderr, "no folder for the user, saved games go to that of the game: %s\n", SDL_GetError());
	}
	s_userFolder = user;
	SDL_SetAppMetadata("FlatOut SDL", PORT_VERSION, "flatout-sdl");	// a desktop finds the icon by this name of its .desktop file
	if (!ChooseGameFolder(gameFolder))
		return false;
	if (!user.empty())
	{
		s_userFolder.clear();
		std::string own = FindPath("Savegame");
		s_userFolder = user;
		CopySavedGames(own);
	}
	return true;
}
