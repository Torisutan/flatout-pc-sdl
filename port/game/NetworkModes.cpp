// What the menus leave out of network games: the event "Double Smash" and damage on or off. Both are in the program and in the texts of all languages.
// The tables of these menus are local variables of their scripts, so the text is changed before it is compiled. No file of the game is changed.
#include <string>
#include <string.h>
#include <strings.h>
#include "File.h"
#include "LuaTable.h"
#include "NetworkModes.h"
#include "Internet.h"
#include "JoinAddress.h"
#include "LuaScript.h"
#include "ScriptHost.h"
#include "Session.h"
#include "Window.h"

bool PortIsLevel(int level)
{
	lua_State *L = g_scriptHost->m_lua->m_state;
	LuaStackGuard guard(L);
	LuaValue levels = (*g_scriptHost->m_lua)["Levels"];
	return levels.IsNil() || !levels[level].IsNil();	// the list is not read yet: another place finds out
}

bool PortIsCar(int car, int skin)
{
	char name[64];
	sprintf(name, "data/cars/car_%i/skin%i.dds", car + 1, skin);
	return FileExists(name, 0);
}

unsigned int PortGetCarNumber()
{
	static unsigned int number;
	if (number)
		return number;
	number = 2166136261u;
	for (int car = 1; car <= 60; car++)
	{
		static const char *const files[] = { "body.bgm", "crash.dat" };
		for (int i = 0; i < 2; i++)
		{
			char name[64];
			sprintf(name, "data/cars/car_%i/%s", car, files[i]);
			File file;
			unsigned int size = FileExists(name, 0) && file.Open(name, 1) ? file.GetSize() : 0;
			number = (number ^ size) * 16777619u;
		}
	}
	return number;
}

struct Change
{
	const char *m_old;		// has to be in the file exactly once
	const char *m_new;		// one line as the old one, so that the numbers in messages about errors stay right
};

// A race against the bar of the nitro needs tracks with something to smash, and has a limit of time instead of laps
static const Change s_createGame[] =
{
	{ "{LINK_GAME_QUICK, LINK_GAME_DERBY,}", "{LINK_GAME_QUICK, LINK_GAME_DERBY, GAME_TYPE_DOUBLE}" },
	{ "{\"DERBY\", \"DERBY_LASTMANSTANDING\"}}", "{\"DERBY\", \"DERBY_LASTMANSTANDING\"}, {\"RACE\", \"RACE_DOUBLESMASH\"}}" },
	{ "local RagdollRelease=8",
		"local DamageLevel=8 local RagdollRelease=9 local Internet=10 table.insert(OptionItems, DamageLevel, { LINK_DAMAGE, {LINK_ON, LINK_OFF}, "
		"{SessionInfo.DamageLevel.On, SessionInfo.DamageLevel.Off}, 1, true }) "
		"if PortHasServer() then table.insert(OptionItems, Internet, { PortInternetTitle(), {LINK_OFF, LINK_ON}, {false, true}, 1, true }) end" },
	{ "\tSession:CreateSession()", "\tPortOpenToInternet(OptionItems[Internet]~=nil and GetSelectedItemValue(Internet)) Session:CreateSession()" },
	{ "\tinfo.DamageLevel=SessionInfo.DamageLevel.On", "\tinfo.DamageLevel=GetSelectedItemValue(DamageLevel)" },
	{ "SetEnabled(RagdollRelease, true)", "SetEnabled(RagdollRelease, true) SetEnabled(DamageLevel, true)" },
	// Double Smash is a race too. A derby without damage would have no loser
	{ "SetEnabled(RagdollRelease, false)",
		"SetEnabled(RagdollRelease, eventType==\"RACE\") SetEnabled(DamageLevel, eventType==\"RACE\") "
		"if eventType==\"RACE\" then wm.GetWindow(\"labellist\"):Refresh() wm.GetWindow(\"optionslist\"):Refresh() return end SetSelectedItem(DamageLevel, 1)" },
	{ "OptionItems[TrackType]=DerbyTrackType", "OptionItems[TrackType]=eventType==\"RACE\" and RaceTrackType or DerbyTrackType" },
	{ NULL, NULL }
};

static const Change s_changeTrack[] =
{
	{ "\t\tOptionItems=DerbyItems", "\t\tOptionItems=info.EventType==EventType.RACE and { RaceItems[1], RaceItems[2], DerbyItems[3] } or DerbyItems" },
	{ NULL, NULL }
};

// "Join by address": the keyboard of the menu, then the usual list of games, whose search also asks that address
static const Change s_multiplayer[] =
{
	{ "{ MULTIPLAYER_JOIN, noimage(),entermenu(\"menu_lan_results\") },",
		"{ MULTIPLAYER_JOIN, noimage(), function() PortSearchInternet(false) PortUseAddress(false) EnterMenu(\"menu_lan_results\") end }, "
		"{ PortJoinTitle(), noimage(), entermenu(\"menu_join_address\") }," },
	{ "menu_multiplayer = {",
		"if PortHasServer() then table.insert(menu_multiplayer_modeselect.items, 2, { PortInternetGamesTitle(), noimage(), "
		"function() PortUseAddress(false) PortSearchInternet(true) EnterMenu(\"menu_lan_results\") end }) end "
		"menu_join_address = { options = { title = nil, background = noimage(), orientation = MENU_HORIZONTAL, position = DEFAULTBUTTONPOS(), padding = { 6,0 }, "
		"button = { image = image(\"button.tga\"), }, back_action = entermenu(\"menu_multiplayer_modeselect\"), }, "
		"init_function = function() windows_reset() StandardUpperBalk() StandardLowerBalk() PortTypeAddress(true) "
		"addparent(StaticText{ Position=POS(120,140), Size=SIZE(16,300), Font=font12(), Title=PortJoinTitle(), ShowBorders=FALSE }) "
		"local kb=addparent(VirtualKeyboard{ Name=\"virtualkeyboard\", Position=POS(80,170), Size=SIZE(32,32) }) kb:AttachResource(font12()) activateparents() kb:SetFocus() "
		"kb.onEscape = function(self) menu_join_address.options.back_action() end "
		"kb.onAction = function(self) PortSearchInternet(false) if PortUseAddress(true) then EnterMenu(\"menu_lan_results\") else ShowMessageBox(SAFEPOS(154, 70), PortBadAddress(), LINKRESULTS_TRY, function() end) end end "
		"Menu:DisableButtons() end, "
		"deinit_function = function() PortTypeAddress(false) windows_reset() Menu:EnableButtons() end, items = {}, } "
		"menu_multiplayer = {" },
	{ NULL, NULL }
};

static const Change s_results[] =
{
	{ "LINKRESULTS_NOGAMES,", "PortHasWrongCode() and PortWrongCode() or PortIsServerSilent() and PortServerSilent() or LINKRESULTS_NOGAMES," },
	{ NULL, NULL }
};

// Computer drivers, with a car that the game allows
static const Change s_lobby[] =
{
	// a row may still wait to be drawn when its player is gone
	{ "local player=Session:GetPlayer(RowNr)", "if RowNr>Session:GetNumPlayers() then return end local player=Session:GetPlayer(RowNr)" },
	{ "infoMes:SetColor(Layout.InfoMessageFontColor)", "infoMes:SetColor(Layout.InfoMessageFontColor) "
		"local codeMes=addparent(StaticText{ Name=\"portcode\", Position=MakeSafePos(POS(305, 345)), Size=SIZE(300, 16), Font=Layout.InfoMessageFont, ShowBorders=FALSE, TitleCentering=TITLE_CENTER_NONE }) "
		"codeMes:SetColor(Layout.InfoMessageFontColor) codeMes:SetTitle(PortLobbyText())" },
	{ "{LINKLOBBY_CHANGE_TRACK, noimage(), changeTrack},",
		"{LINKLOBBY_CHANGE_TRACK, noimage(), changeTrack}, "
		"{PortAddBotTitle(), noimage(), function() local class=Session:GetSessionInfo().CarClass local cars={} "
		"for i,v in ipairs(cardealer_data.car_data) do if class==SessionInfo.CarClass.Any or class==v.car or (class==SessionInfo.CarClass.ClassA and v.class==3) "
		"or (class==SessionInfo.CarClass.ClassB and v.class==2) or (class==SessionInfo.CarClass.ClassC and v.class==1) then table.insert(cars, v.car) end end "
		"if table.getn(cars)>0 then PortAddBot(cars[PortRandom(table.getn(cars))]-1, PortRandom(5)) end end}, "
		"{PortRemoveBotTitle(), noimage(), function() if PortRemoveBot() then SetNumRows(Session:GetNumPlayers()) end end}," },
	{ NULL, NULL }
};

// The texts of the port are in UTF-8
static int PushTranslated(lua_State *L, const char *english, bool capitals)
{
	wchar_t text[128];
	int length = 0;
	for (const unsigned char *c = (const unsigned char *)PortTranslate(english); *c && length < 127; c++)
	{
		int character = *c;
		if (character >= 0xC0 && c[1])
			character = (character & 0x1F) << 6 | (*++c & 0x3F);
		if (capitals && ((character >= 'a' && character <= 'z') || (character >= 0xE0 && character <= 0xFE)))
			character -= 0x20;
		text[length++] = (wchar_t)character;
	}
	text[length] = 0;
	PushWideString(L, text);
	return 1;
}

static int PortJoinTitle(lua_State *L) { return PushTranslated(L, "Join by address", true); }
static int PortInternetGamesTitle(lua_State *L) { return PushTranslated(L, "Internet games", true); }
static int PortInternetTitle(lua_State *L) { return PushTranslated(L, "Internet", true); }
static int PortHasWrongCode(lua_State *L)
{
	lua_pushboolean(L, PortHasWrongCode());
	return 1;
}
static int PortIsServerSilent(lua_State *L)
{
	lua_pushboolean(L, PortIsServerSilent());
	return 1;
}
static int PortServerSilent(lua_State *L) { return PushTranslated(L, "The server with the list of internet games does not answer.", false); }
static int PortWrongCode(lua_State *L) { return PushTranslated(L, "The code does not belong to the game at this address.", false); }
static int PortBadAddress(lua_State *L) { return PushTranslated(L, "This is not a valid address.", false); }

// PortTypeAddress(BOOLEAN): starts with the last address
static int PortTypeAddressScript(lua_State *L)
{
	bool typing = lua_toboolean(L, 1) != 0;
	PortTypeAddress(typing);
	if (typing)
	{
		wchar_t text[MAX_ADDRESS_TEXT + 1];
		const char *saved = PortGetSavedAddress();
		int i = 0;
		for (; saved[i] && i < MAX_ADDRESS_TEXT; i++)
			text[i] = saved[i];
		text[i] = 0;
		g_windowManager->SetTextInput(text);
	}
	return 0;
}

// PortUseAddress(BOOLEAN): the search asks what was typed, or only the local network again. Returns false when it can be no address
static int PortUseAddress(lua_State *L)
{
	char text[MAX_ADDRESS_TEXT + 1] = "";
	if (lua_toboolean(L, 1))
	{
		const wchar_t *typed = g_windowManager->m_textInput.c_str();
		int i = 0;
		for (; typed[i] && i < MAX_ADDRESS_TEXT; i++)
			text[i] = (char)typed[i];
		text[i] = 0;
	}
	lua_pushboolean(L, PortSetSearchAddress(text) && (text[0] || !lua_toboolean(L, 1)));
	return 1;
}

static int PortHasServerScript(lua_State *L)
{
	lua_pushboolean(L, PortHasServer());
	return 1;
}

static int PortSearchInternetScript(lua_State *L)
{
	PortSetInternetSearch(lua_toboolean(L, 1) != 0);
	return 0;
}

static int PortOpenToInternetScript(lua_State *L)
{
	PortOpenToInternet(lua_toboolean(L, 1) != 0);
	return 0;
}

static int PortAddBotTitle(lua_State *L) { return PushTranslated(L, "Add bot", true); }
static int PortRemoveBotTitle(lua_State *L) { return PushTranslated(L, "Remove bot", true); }

// The host sees its code for "Join by address", the others whether the connection is encrypted
static int PortLobbyText(lua_State *L)
{
	wchar_t text[64];
	const char *line = "";
	if (g_network && g_network->m_isHost)
	{
		swprintf(text, L"%S: %S", PortTranslate("Code"), PortGetHostCode());
		PushWideString(L, text);
		return 1;
	}
	if (g_network && g_network->m_transport)
	{
		NetworkLock transport(g_network->m_transport);
		int host = transport->FindConnection(g_network->m_hostConnection);
		if (host != -1 && PortIsTunnel(transport->m_connections[host]->m_netId.m_addresses[0]))
			line = "Encrypted";
	}
	return PushTranslated(L, line, false);
}

static int PortAddBot(lua_State *L)
{
	int car = (int)lua_tonumber(L, 1), skin = (int)lua_tonumber(L, 2);
	lua_pushboolean(L, g_session && PortIsCar(car, 1) && g_session->AddBot(car, PortIsCar(car, skin) ? skin : 1));
	return 1;
}

static int PortRemoveBot(lua_State *L)
{
	lua_pushboolean(L, g_session && g_session->RemoveBot());
	return 1;
}

// From 1 to the argument
static int PortRandom(lua_State *L)
{
	lua_pushnumber(L, 1 + (unsigned int)PortMixNumber(0) % (unsigned int)lua_tonumber(L, 1));
	return 1;
}

static bool ChangeText(std::string &text, const Change *changes)
{
	std::string result = text;
	for (; changes->m_old; changes++)
	{
		size_t place = result.find(changes->m_old);
		if (place == std::string::npos || result.find(changes->m_old, place + 1) != std::string::npos)
			return false;
		result.replace(place, strlen(changes->m_old), changes->m_new);
	}
	text = result;
	return true;
}

int LoadChangedScript(lua_State *L, const char *fileName, File &file, const char *chunkName)
{
	const char *name = fileName;
	for (const char *c = fileName; *c; c++)
	{
		if (*c == '/' || *c == '\\')
			name = c + 1;
	}
	const Change *changes = strcasecmp(name, "lancreategame.bed") == 0 ? s_createGame : strcasecmp(name, "changetrack.bed") == 0 ? s_changeTrack
		: strcasecmp(name, "multiplayer.bed") == 0 ? s_multiplayer : strcasecmp(name, "lanlobby.bed") == 0 ? s_lobby
		: strcasecmp(name, "lanresults.bed") == 0 ? s_results : NULL;
	if (!changes)
		return -1;
	lua_register(L, "PortHasServer", PortHasServerScript);
	lua_register(L, "PortInternetTitle", PortInternetTitle);
	lua_register(L, "PortOpenToInternet", PortOpenToInternetScript);
	lua_register(L, "PortAddBotTitle", PortAddBotTitle);
	lua_register(L, "PortRemoveBotTitle", PortRemoveBotTitle);
	lua_register(L, "PortAddBot", PortAddBot);
	lua_register(L, "PortLobbyText", PortLobbyText);
	lua_register(L, "PortHasWrongCode", PortHasWrongCode);
	lua_register(L, "PortWrongCode", PortWrongCode);
	lua_register(L, "PortIsServerSilent", PortIsServerSilent);
	lua_register(L, "PortServerSilent", PortServerSilent);
	lua_register(L, "PortRemoveBot", PortRemoveBot);
	lua_register(L, "PortRandom", PortRandom);
	if (changes == s_multiplayer)
	{
		lua_register(L, "PortInternetGamesTitle", PortInternetGamesTitle);
		lua_register(L, "PortSearchInternet", PortSearchInternetScript);
		lua_register(L, "PortJoinTitle", PortJoinTitle);
		lua_register(L, "PortBadAddress", PortBadAddress);
		lua_register(L, "PortTypeAddress", PortTypeAddressScript);
		lua_register(L, "PortUseAddress", PortUseAddress);
	}
	std::string text;
	char buffer[512];
	int size;
	while ((size = file.Read(buffer, sizeof(buffer))) > 0)
		text.append(buffer, size);
	ChangeText(text, changes);		// otherwise the text stays as it is
	return luaL_loadbuffer(L, text.data(), text.size(), chunkName);
}
