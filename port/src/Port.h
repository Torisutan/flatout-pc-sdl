// What the parts of the port share.
#ifndef PORT_PORT_H
#define PORT_PORT_H

#include <string>
#include <vector>
#include "../include/options.h"

// Finds a file whose name differs in case or slashes, as Windows does. A name that does not exist keeps its last parts as they are.
std::string FindPath(const char *name);
// The folder of the game is the current one and only read. Saved games and pictures go to a folder of the user, in Folders.cpp.
// Both arguments may be NULL. False: the game is not complete, the player has been told what is missing
bool ChooseFolders(const char *gameFolder, const char *userFolder);
// The folder of the user for the names that belong there, else empty
std::string GetFolderOf(const std::string &path);
// Something could not be written. The player is told once, by the thread of the window
void ReportWriteError(const std::string &path, int error);
void ShowWriteError();
// A window, or only a line on the console when there is no picture
void ShowMessage(const char *title, const char *text);

// Clock in milliseconds. A replay counts frames instead of the real time
bool IsReplay();
const unsigned int REPLAY_START = 1000000;	// the first value of GetClock
unsigned int GetClock();			// milliseconds
unsigned long long GetPreciseClock();	// microseconds
unsigned long long GetMachineClock();	// the same, but the real one in a replay too
void SleepClock(unsigned int time);
void WaitPrecisely(unsigned int microseconds);
long long GetTimeOfDay();

// Called whenever the game has fetched all messages, which it does once per frame
void ReplayFrame();
void StartReplay();
// The keyboard hook of the game with a key of Windows
void SendKey(int virtualKey, bool down, bool repeated = false);
#ifdef __PSP__
// port/psp/Controls.cpp
void ReadPad();
void StartSystemThread();	// for the HOME button and sleep mode, port/psp/Sleep.cpp
#endif

void UseDevice(unsigned gamepad);		// the one that was used last, 0: the keyboard
void HandleGamepadButton(int button, bool down);
void HandleHat(unsigned joystick, int position);

// Launch.cpp: what the command line chooses, and starts by a launcher
const int EXIT_NO_GAME = 20;		// recomplauncher.json has a message for it
bool IsFromLauncher();
int TakeArgument(const char *argument, const char *next);	// how many of the two it has used
bool WantsFullScreen(bool chosen);
void OpenLog(const char *folder);	// with a launcher, messages go to logs/flatout-sdl.log there

// False: the game runs without window and sound card, as the comparison with the recordings does
struct ScreenSize { int m_width, m_height; };
const std::vector<ScreenSize> &GetScreenSizes();	// what the game can draw
bool HasPicture();
void ChoosePicture(bool picture);
// Shows what the renderer has drawn. The window and everything of SDL is in Window.cpp
struct HWND__;
bool OpenGlWindow(HWND__ *window);
void *FindGlFunction(const char *name);
bool HasGlExtension(const char *name);
void GetWindowPixels(int &width, int &height);
void SwapWindow();
unsigned int GetScreenPeriod(bool &waits);	// microseconds. Whether SwapWindow waits for the screen

// Pace.cpp: the moments of a picture in a race
void InputRead();
bool IsPictureFinishedFirst();		// whether the card has to be done before PictureDrawn
void PictureDrawn();
void WaitForNextPicture(float delay);	// after it was shown, it showed the moment so many milliseconds before the input was read
void ShowPictureAgain();		// the last one, when the game stands still
bool PortIsNetworkGame();

// The sound card asks from its own thread for samples: two sides, -1 to 1. False when there is none
// INTEGER_SOUND, for processors without power to spare: a mixer with integers at 22050 Hz
#ifdef __PSP__
#define INTEGER_SOUND
#endif
#ifdef INTEGER_SOUND
typedef short MixSample;	// -32768 to 32767
#else
typedef float MixSample;
#endif
typedef void (*MixFunction)(MixSample *samples, int count);
bool OpenSoundDevice(int frequency, MixFunction mix, int device);
// Device 0 is the one that the desktop uses
int CountSoundDevices();
const char *GetSoundDeviceName(int device);
void CloseSoundDevice();
void SetSoundFocus(bool focus);		// silent without it, as FMOD in the original

#endif
