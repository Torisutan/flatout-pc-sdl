// The event RACE_SMASHYSMASH. The original has the clock that runs down from five minutes, the end, the race without other cars, the counting of
// the objects and a page for the results (of the career), but no entry in a menu and no score. A comment in trackselectionmenu.bed calls a fourth event of each track "Smashy".
#include "Car.h"
#include "FontManager.h"
#include "Game.h"
#include "DynamicObject.h"
#include "Phrases.h"
#include "Player.h"
#include "Race.h"
#include "RenderDevice.h"
#include "Scoring.h"
#include "SmashySmash.h"

static const int PHRASE_SMASH_TOTAL = 203;	// RESULTS_SMASHY

bool IsSmashySmash()
{
	return g_game->m_eventType == EVENTTYPE_RACE && g_game->m_subEventType == SUBEVENTTYPE_RACE_SMASHYSMASH;
}

// Kind 0 has no price and no place on the page
int GetSmashySmashMoney()
{
	const Car *car = g_race->GetLocalPlayer(0)->m_car;
	int money = 0;
	for (int i = 1; i < 10; i++)
		money += (int)(Rounded)(car->m_unk0[i] * g_smashMoney[i]);
	return money;
}

void FinishSmashySmash()
{
	const Car *car = g_race->GetLocalPlayer(0)->m_car;
	PlayerProfile &profile = g_game->m_profile;
	for (int i = 0; i < 10; i++)
	{
		profile.m_smashScores[i].m_unk0 = i ? car->m_unk0[i] : 0;
		profile.m_smashScores[i].m_money = i ? (int)(Rounded)(car->m_unk0[i] * g_smashMoney[i]) : 0;
	}
	profile.m_lastRaceFinished = 1;
}

void DrawSmashySmash(Player *player)
{
	RaceViewport area;
	if (!GetScreenArea(player, &area))
		return;
	RenderDevice *device = g_renderDevice;
	const float scaleX = device->m_width * (1.0f / 640.0f), scaleY = device->m_height * (1.0f / 480.0f);
	const float right = area.m_x + area.m_width - 4.0f * scaleX + g_sideWidth;
	const wchar_t *title = GetPhrase(PHRASE_SMASH_TOTAL);
	const int money = GetSmashySmashMoney();
	device->Unk40();
	for (int i = 0; i < 2; i++)
	{
		Font *font = g_fontManager->GetFont(i ? "Ingame24" : "Ingame10");
		const float oldScaleX = font->m_scaleX, oldScaleY = font->m_scaleY;
		font->m_scaleX = scaleX;
		font->m_scaleY = scaleY;
		font->m_color.m_value = g_palette[i ? 3 : 2];
		font->SetAlignment(0);
		if (i)
			font->DrawFormatted(right - font->GetTextWidth(L"$%d", money), 20.0f * scaleY + area.m_y, L"$%d", money);
		else
			font->Draw(right - font->GetTextWidth(title), 4.0f * scaleY + area.m_y, 0, 0.0f, title);
		font->m_scaleX = oldScaleX;
		font->m_scaleY = oldScaleY;
	}
	device->Unk44();
}

// The game loads all menus again after each race, so this must not ask whether it was here before
void AddSmashySmashMenus(LuaState &state)
{
	state.RunString(
		"if menu_singleplayer and menu_timetrial_carselect and menu_smashresult and trackselection_enableclasses and enter_trackselection then\n"
		"	local copy = function(from)\n"
		"		local to = {}\n"
		"		for key, value in pairs(from) do to[key] = value end\n"
		"		return to\n"
		"	end\n"
		"	local isSmashy = function() return GameFlow.GetGameMode() == \"SINGLEPLAYER\" and GameFlow.GetSubEventType() == \"RACE_SMASHYSMASH\" end\n"
		"	menu_smashy_carselect = copy(menu_timetrial_carselect)\n"
		"	menu_smashy_carselect.options = copy(menu_timetrial_carselect.options)\n"
		"	menu_smashy_carselect.options.title = ConvertToWString(\"SMASHY SMASH\")\n"
		"	menu_smashy_carselect.init_function = function()\n"
		"		GameFlow.SetEventType(\"RACE\")\n"
		"		GameFlow.SetSubEventType(\"RACE_SMASHYSMASH\")\n"
		"		cardealer_init(entermenu(\"menu_singleplayer\"), cardealer_transmissionselect(enter_trackselection(\"menu_smashy_carselect\", race)))\n"
		"	end\n"
		"	table.insert(menu_singleplayer.items, { ConvertToWString(\"SMASHY SMASH\"), noimage(), function()\n"
		"		GameFlow.SetEventType(\"RACE\")\n"
		"		GameFlow.SetSubEventType(\"RACE_SMASHYSMASH\")\n"
		"		EnterMenu(\"menu_smashy_carselect\")\n"
		"	end })\n"
		// The class with derbies and stunts sets events of its own, as in the time trial it is left out
		"	local enableClasses = trackselection_enableclasses\n"
		"	trackselection_enableclasses = function(c1, c2, c3, c4)\n"
		"		if isSmashy() then c4 = nil end\n"
		"		return enableClasses(c1, c2, c3, c4)\n"
		"	end\n"
		// After a race main.bed goes back to the tracks. The page with the objects comes first, unless the race was left
		"	local enterTracks = enter_trackselection\n"
		"	enter_trackselection = function(back, complete, fromRace)\n"
		"		if not (fromRace and isSmashy()) then return enterTracks(back, complete, fromRace) end\n"
		"		local tracks = enterTracks(\"menu_smashy_carselect\", complete, fromRace)\n"
		"		if not PlayerProfile:GetLastRaceFinished() then return tracks end\n"
		"		menu_smashy_results = copy(menu_smashresult)\n"
		"		menu_smashy_results.items = { { RESULTS_CONTINUE, noimage(), tracks } }\n"
		"		return entermenu(\"menu_smashy_results\")\n"
		"	end\n"
		"end\n");
}
