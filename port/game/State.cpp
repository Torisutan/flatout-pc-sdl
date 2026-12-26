// What the port has to know about the game.
#include "Game.h"

// Another player would wait for a game that stops
bool PortIsNetworkGame() { return g_game && g_game->IsNetworkGame(); }
