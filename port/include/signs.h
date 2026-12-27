// The signs of the buttons in the menus follow the device that was used last: Enter, Esc and Del for the keyboard, those of the Xbox or the PlayStation
// for a gamepad. Every copy of the game has them in the picture menucommon, which the version for the PC does not use. port/game/Signs.cpp
#ifndef PORT_SIGNS_H
#define PORT_SIGNS_H

class LuaState;
class Controller;
struct IDirectInputDevice8;
class Resource;
class Material;
struct Vector4;
struct WindowArea;

enum GamepadSign { SIGN_NONE = -1, SIGN_A, SIGN_B, SIGN_X, SIGN_Y, SIGN_CROSS, SIGN_CIRCLE, SIGN_SQUARE, SIGN_TRIANGLE, NUM_SIGNS };
#ifdef __PSP__	// has only its own, see ExtendScript
inline const Resource *PortGetSign(const Resource &, WindowArea &) { return NULL; }
inline bool PortIsDeletePressed() { return false; }
inline bool PortHasStartButton() { return true; }
#else
// What is drawn instead of a sign of the keyboard, NULL: nothing else. The area is made to fit
const Resource *PortGetSign(const Resource &resource, WindowArea &area);
// Whether the gamepad asks to delete something, for which the original needs the keyboard
bool PortIsDeletePressed();
// Whether a race starts with a button, not with Enter
bool PortHasStartButton();
// Reads the signs, after the script with those of the keyboard
void PortLoadSigns(LuaState &state);
// Joysticks.cpp: what is on a button of the gamepad that was used last. SIGN_NONE: that was the keyboard, or the button has none of these signs
GamepadSign GetGamepadSign(int button);
// There is a gamepad, and neither that nor the keyboard was used yet
bool IsGamepadWaiting();
#endif

// The options: what is written on a button of a gamepad or which stick it is, not its number. NULL: as in the original
const char *PortGetBindingName(const Controller &controller, int action);
// Joysticks.cpp or port/psp/Controls.cpp, for the function above
const char *GetGamepadInputName(IDirectInputDevice8 *device, bool isAxis, int number, bool isNegative);

// The same on the pages of a race such as the rules and the results, where the menu is gone. NULL: Enter
void PortLoadRaceSigns();
void PortFreeRaceSigns();
Material *PortGetRaceSign(Vector4 &source);

#endif
