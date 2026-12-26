// What the parts of the port share.
#ifndef PORT_PORT_H
#define PORT_PORT_H

#include <string>

// Finds a file whose name differs in case or slashes, as Windows does. A name that does not exist keeps its last parts as they are.
std::string FindPath(const char *name);

// Clock in milliseconds. A replay counts frames instead of the real time
bool IsReplay();
unsigned int GetClock();			// milliseconds
unsigned long long GetPreciseClock();	// microseconds
void SleepClock(unsigned int time);
long long GetTimeOfDay();

// Called whenever the game has fetched all messages, which it does once per frame
void ReplayFrame();
void StartReplay();
// The keyboard hook of the game with a key of Windows
void SendKey(int virtualKey, bool down);

#endif
