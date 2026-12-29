// port: Smashy Smash, an event for one player that the original has most of but no menu for. Five minutes to destroy as much as possible
#ifndef SMASHYSMASH_H
#define SMASHYSMASH_H

class LuaState;
class Player;

bool IsSmashySmash();
// Money for what the player has destroyed so far, counted as after a race of the career
int GetSmashySmashMoney();
// At the end: gives the profile what the page with the smashed objects shows
void FinishSmashySmash();
void DrawSmashySmash(Player *player);
// Adds the entry, the choice of the car and the way to the results. Called after the last script of the menus was run
void AddSmashySmashMenus(LuaState &state);

#endif
