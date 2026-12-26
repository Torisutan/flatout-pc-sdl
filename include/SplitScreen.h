// port: the parts of splitscreen that the PC version left out. The code of a race with a divided screen is the original's.
#ifndef SPLITSCREEN_H
#define SPLITSCREEN_H

class Controller;
class LuaState;

// The device of a player, for the races of one player and for turns that of the settings
Controller *GetPlayerController(int player);
// Keyboards act on gamepads too in the original. This gives them back what splitscreen took away
void ResetPlayerControllers();
// Called after a script was run. Adds the entry of splitscreen to the menu "Multiplayer"
void ExtendScript(LuaState &state, const char *fileName);

#endif
