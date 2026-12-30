// What the menus leave out of network games: the event "Double Smash" and damage on or off. Both are in the program and in the texts of all languages.
// The tables of these menus are local variables of their scripts, so the text is changed before it is compiled. No file of the game is changed.
#include <string>
#include <string.h>
#include <strings.h>
#include "File.h"
#include "LuaTable.h"
#include "NetworkModes.h"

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
		"local DamageLevel=8 local RagdollRelease=9 table.insert(OptionItems, DamageLevel, { LINK_DAMAGE, {LINK_ON, LINK_OFF}, "
		"{SessionInfo.DamageLevel.On, SessionInfo.DamageLevel.Off}, 1, true })" },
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
	const Change *changes = strcasecmp(name, "lancreategame.bed") == 0 ? s_createGame : strcasecmp(name, "changetrack.bed") == 0 ? s_changeTrack : NULL;
	if (!changes)
		return -1;
	std::string text;
	char buffer[512];
	int size;
	while ((size = file.Read(buffer, sizeof(buffer))) > 0)
		text.append(buffer, size);
	ChangeText(text, changes);		// otherwise the text stays as it is
	return luaL_loadbuffer(L, text.data(), text.size(), chunkName);
}
