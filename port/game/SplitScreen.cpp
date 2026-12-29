// What the PC version left out of splitscreen: the entry in the menu and an input device for each player.
// Everything else (menu with the cars, views, displays, results) is the original's.
#include <string.h>
#include <strings.h>
#include "SmashySmash.h"
#include "File.h"
#include "SplitScreen.h"
#include "Controller.h"
#include "ForceFeedback.h"
#include "Game.h"
#include "ScriptHost.h"
#include "signs.h"

struct KeySet
{
	int m_action;
	int m_key;
};

static const int NUM_KEY_SETS = 2;
static const int NUM_SET_KEYS = 11;
static const int NUM_DRIVING_KEYS = 4;		// the first ones of a set

// Keys of the second player on the same keyboard. The second set is for a first player who drives with W, A, S and D
static const KeySet s_keySets[NUM_KEY_SETS][NUM_SET_KEYS] =
{
	{
		{ CONTROLLER_BUTTON_UP, 'W' }, { CONTROLLER_BUTTON_DOWN, 'S' }, { CONTROLLER_BUTTON_LEFT, 'A' }, { CONTROLLER_BUTTON_RIGHT, 'D' },
		{ CONTROLLER_BUTTON_A, VK_SHIFT }, { CONTROLLER_BUTTON_B, 'Q' }, { CONTROLLER_BUTTON_Y, 'E' }, { CONTROLLER_BUTTON_EXTRA1, 'X' },
		{ CONTROLLER_BUTTON_EXTRA2, 'T' }, { CONTROLLER_BUTTON_LEFT_TRIGGER, '1' }, { CONTROLLER_BUTTON_RIGHT_TRIGGER, '2' }
	},
	{
		{ CONTROLLER_BUTTON_UP, VK_UP }, { CONTROLLER_BUTTON_DOWN, VK_DOWN }, { CONTROLLER_BUTTON_LEFT, VK_LEFT }, { CONTROLLER_BUTTON_RIGHT, VK_RIGHT },
		{ CONTROLLER_BUTTON_A, VK_DELETE }, { CONTROLLER_BUTTON_B, VK_END }, { CONTROLLER_BUTTON_Y, VK_PRIOR }, { CONTROLLER_BUTTON_EXTRA1, VK_NEXT },
		{ CONTROLLER_BUTTON_EXTRA2, VK_HOME }, { CONTROLLER_BUTTON_LEFT_TRIGGER, VK_NUMPAD1 }, { CONTROLLER_BUTTON_RIGHT_TRIGGER, VK_NUMPAD2 }
	}
};

// One player's part of the keyboard. Never initialized, so it neither hooks the keyboard nor reads or writes a file
class KeyboardPart : public KeyboardController
{
public:
	void Clear()
	{
		memset(m_actionMap, 0, sizeof(m_actionMap));
		for (int i = 0; i < MAX_ACTIONS; i++)
			m_actionMap[i].m_action = i;
		m_index = 0;
		m_active = true;
	}
	bool Uses(int key) const
	{
		for (int i = 0; i < MAX_ACTIONS; i++)
		{
			if (m_actionMap[i].m_code == key)
				return true;
		}
		return false;
	}
	virtual int IsActionDown(int action)
	{
		int key = m_actionMap[action].m_code;
		return key ? s_keys[key] & 0x80 : 0;
	}
	virtual unsigned char IsActionPressed(int action)
	{
		return IsKeyPressed(m_actionMap[action].m_code);
	}
};

static KeyboardPart s_keyboardParts[2];

static void DivideKeyboard()
{
	KeyboardPart &first = s_keyboardParts[0], &second = s_keyboardParts[1];
	first.Clear();
	second.Clear();
	const ActionBinding *own = g_controllerManager->m_controllers[0]->m_actionMap;
	for (int i = 0; i < MAX_ACTIONS; i++)
		first.m_actionMap[i] = own[i];
	int set = 0;
	for (int i = 0; i < NUM_SET_KEYS; i++)
	{
		int action = s_keySets[0][i].m_action;
		if (action == CONTROLLER_BUTTON_UP || action == CONTROLLER_BUTTON_DOWN || action == CONTROLLER_BUTTON_LEFT || action == CONTROLLER_BUTTON_RIGHT)
		{
			for (int j = 0; j < NUM_DRIVING_KEYS; j++)
			{
				if (own[action].m_code == s_keySets[0][j].m_key)
					set = 1;
			}
		}
	}
	for (int i = 0; i < NUM_SET_KEYS; i++)
		second.m_actionMap[s_keySets[set][i].m_action].m_code = s_keySets[set][i].m_key;
	// a key that both have belongs to the second player
	for (int i = 0; i < MAX_ACTIONS; i++)
	{
		int key = first.m_actionMap[i].m_code;
		if (key && second.Uses(key))
			first.m_actionMap[i].m_code = 0;
	}
}

// Index of the device a player gets: the one the car was chosen with, or another one when a player before has that gamepad already
static int GetDevice(int player)
{
	const int numDevices = g_controllerManager->m_numControllers;
	int devices[4] = { 0, 0, 0, 0 };
	int numKeyboards = 0;
	for (int i = 0; i <= player && i < 4; i++)
	{
		int device = g_game->m_splitScreenPlayers[i].m_controller - 1;
		if (device < 0 || device >= numDevices)
			device = i == 0 ? g_selectedController.m_index : 0;
		// A gamepad belongs to one player, the keyboard to two
		bool isTaken = !device && numKeyboards == 2;
		for (int j = 0; j < i; j++)
			isTaken = isTaken || (device && devices[j] == device);
		if (isTaken)
		{
			device = 0;
			for (int other = 1; other < numDevices && !device; other++)
			{
				bool isFree = true;
				for (int k = 0; k < i; k++)
					isFree = isFree && devices[k] != other;
				if (isFree)
					device = other;
			}
		}
		numKeyboards += !device;
		devices[i] = device;
	}
	return devices[player];
}

Controller *GetPlayerController(int player)
{
	int device = GetDevice(player);
	int numKeyboards = 0;
	for (int i = 0; i < g_game->m_numSplitScreenPlayers; i++)
		numKeyboards += GetDevice(i) == 0;
	if (device)
	{
		JoystickController *joystick = static_cast<JoystickController *>(g_controllerManager->m_controllers[device]);
		joystick->m_ignoreKeyboard = numKeyboards != 0 || player != 0;
		joystick->m_useCross = true;
		return joystick;
	}
	if (numKeyboards < 2)
		return g_controllerManager->m_controllers[0];
	int part = 0;
	for (int i = 0; i < player; i++)
		part += GetDevice(i) == 0;
	if (part == 0)
		DivideKeyboard();
	return &s_keyboardParts[part < 2 ? part : 1];
}

void ResetPlayerControllers()
{
	for (unsigned int i = 1; i < g_controllerManager->m_numControllers; i++)
	{
		JoystickController *joystick = static_cast<JoystickController *>(g_controllerManager->m_controllers[i]);
		joystick->m_ignoreKeyboard = false;
		joystick->m_useCross = false;
	}
}

#ifdef __PSP__
bool IsDriving() { return g_controllerManager && g_controllerManager->m_unk14; }		// see below
#endif

bool IsCrossForKeys()
{
	if (!g_controllerManager || !g_controllerManager->m_unk14)		// set while somebody drives and no menu is open
		return true;
	for (unsigned int i = 1; i < g_controllerManager->m_numControllers; i++)
	{
		if (static_cast<JoystickController *>(g_controllerManager->m_controllers[i])->m_useCross)
			return false;
	}
	return true;
}

void ExtendScript(LuaState &state, const char *fileName)
{
	const char *name = fileName;
	for (const char *c = fileName; *c; c++)
	{
		if (*c == '/' || *c == '\\')
			name = c + 1;
	}
#ifdef __PSP__
	// The signs of the buttons. Every copy of the game has those of the consoles in a picture that the version for the PC does not use, --psp-data cuts them out
	if (strcasecmp(name, "mainmenu.bed") == 0 && FileExists("data/menu/psp_buttons.dds", 0))
	{
		state.RunString(
			"if menucommon and SubImage then\n"
			"	local size = { 64, 32 }\n"
			"	menucommon.okbutton = SubImage(\"psp_cross\", \"psp_buttons.tga\", { 2, 0, 18, 18 }, size)\n"
			"	menucommon.backbutton = SubImage(\"psp_circle\", \"psp_buttons.tga\", { 20, 0, 18, 18 }, size)\n"
			"	menucommon.helpbutton = SubImage(\"psp_triangle\", \"psp_buttons.tga\", { 38, 0, 18, 18 }, size)\n"
			"	menucommon.del = menucommon.helpbutton\n"
			"end\n");
	}
#else
	if (strcasecmp(name, "mainmenu.bed") == 0)
		PortLoadSigns(state);
#endif
	if (strcasecmp(name, "timetrialmenu.bed") == 0)	// the last one that main.bed loads for all systems
		AddSmashySmashMenus(state);
	if (strcasecmp(name, "multiplayer.bed") != 0)
		return;
#ifdef __PSP__
	// One device has the controls for one player and no connection to others yet, only taking turns is left
	state.RunString(
		"for i = table.getn(menu_multiplayer.items), 1, -1 do\n"
		"	if menu_multiplayer.items[i][1] == MULTIPLAYER_NETWORK then table.remove(menu_multiplayer.items, i) end\n"
		"end\n");
#else
	// As the script does it for the consoles, unless a changed file has the entry already
	state.RunString(
		"if menu_multiplayer and MULTIPLAYER_SPLIT then\n"
		"	local found = false\n"
		"	for i = 1, table.getn(menu_multiplayer.items) do\n"
		"		if menu_multiplayer.items[i][1] == MULTIPLAYER_SPLIT then found = true end\n"
		"	end\n"
		"	if not found then\n"
		"		table.insert(menu_multiplayer.items, 1, { MULTIPLAYER_SPLIT, noimage(), function()\n"
		"			GameFlow.SetGameMode(\"SPLITSCREEN\")\n"
		"			GameFlow.SetSubEventType(\"RACE_NORMAL\")\n"
		// The script has the entry for four players only on the Xbox and that for three as a comment. The keyboard is enough for two players, each gamepad for one more
		"			local items = menu_multiplayer_splitscreen.items\n"
		"			while table.getn(items) > 1 do table.remove(items) end\n"
		"			local texts = { [3] = SPLIT_P3, [4] = SPLIT_P4 }\n"
		"			for count = 3, 4 do\n"
		"				local players = count\n"
		"				if texts[count] and Input.GetNumControllers() + 1 >= count then\n"
		"					table.insert(items, { texts[count], noimage(), function()\n"
		"						GameFlow.SetNumSplitScreenPlayers(players)\n"
		"						GameFlow.SetGameMode(\"SPLITSCREEN\")\n"
		"						EnterMenu(\"menu_multiplayer_splitscreen_carselect\")\n"
		"					end })\n"
		"				end\n"
		"			end\n"
		"			EnterMenu(\"menu_multiplayer_splitscreen\")\n"
		"		end })\n"
		"	end\n"
		"end\n");
#endif
}
