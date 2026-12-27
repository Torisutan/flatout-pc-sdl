// The buttons and the stick of the PSP as the gamepad that the game knows, and the HOME button.
//
// Driving: cross accelerates, square brakes, R is the handbrake, circle the nitro, L looks back, triangle changes the view, SELECT puts the car
// back on the track, START pauses, up and down change gears. The cross pad steers like the stick.
// Menus: cross and START choose, circle goes back, triangle deletes, stick and cross pad are the arrow keys.
#include <algorithm>
#include <string.h>
#include <dinput.h>
#include <pspctrl.h>
#include <pspkernel.h>
#include "sleep.h"
#include "../src/Port.h"
#include "SplitScreen.h"
#include "signs.h"

namespace
{
enum { RANGE = 10000, NUM_AXES = 6, AXIS_TYPE = 2, BUTTON_TYPE = 4 };
enum Button { HANDBRAKE, NITRO, LOOK_BACK, VIEW, GEAR_DOWN, GEAR_UP, RESET, PAUSE, START, NUM_BUTTONS };	// HANDBRAKE and PAUSE choose and go back in menus. START: see ResetActionMap in JoystickController.cpp
enum { STICK_REST = 24 };		// of 128, so far from the middle a worn stick stays

const GUID *const s_axisGuids[NUM_AXES] = { &GUID_XAxis, &GUID_YAxis, &GUID_ZAxis, &GUID_RxAxis, &GUID_RyAxis, &GUID_RzAxis };
const GUID s_padGuid = { 0x50535000, 0x666C, 0x6F75, { 0x74, 0x20, 0x70, 0x61, 0x64, 0x00, 0x00, 0x01 } };
const int CROSS_TIME = 200;		// milliseconds until the cross pad steers fully

struct Pad
{
	int m_steering;		// -RANGE to RANGE
	bool m_gas, m_brake, m_down[NUM_BUTTONS];
};
Pad s_pad;

int GetStick(int value)
{
	int distance = value - 128, size = std::min(abs(distance), 127) - STICK_REST;
	if (size <= 0)
		return 0;
	size = size * RANGE / (127 - STICK_REST);
	return distance < 0 ? -size : size;
}

class Device : public IDirectInputDevice8
{
public:
	ULONG AddRef() override { return 1; }
	ULONG Release() override { return 1; }		// there is only this one
	HRESULT GetCapabilities(DIDEVCAPS *caps) override { caps->dwAxes = NUM_AXES; caps->dwButtons = NUM_BUTTONS; caps->dwDevType = DI8DEVTYPE_GAMEPAD; return DI_OK; }
	HRESULT EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACK callback, LPVOID context, DWORD flags) override
	{
		DIDEVICEOBJECTINSTANCEA object;
		for (int i = 0; i < NUM_AXES + (flags == DIDFT_AXIS ? 0 : NUM_BUTTONS); i++)
		{
			GetObjectInfo(&object, i < NUM_AXES ? AXIS_TYPE | i << 8 : BUTTON_TYPE | (i - NUM_AXES) << 8, 0);
			if (callback(&object, context) == DIENUM_STOP)
				break;
		}
		return DI_OK;
	}
	HRESULT GetObjectInfo(DIDEVICEOBJECTINSTANCEA *object, DWORD id, DWORD) override
	{
		const int number = DIDFT_GETINSTANCE(id);
		const bool isAxis = id & AXIS_TYPE;
		if (number >= (isAxis ? (int)NUM_AXES : (int)NUM_BUTTONS))
			return E_FAIL;
		memset(object, 0, sizeof(*object));
		object->dwSize = sizeof(*object);
		object->dwType = id;
		object->guidType = isAxis ? *s_axisGuids[number] : GUID_Button;
		object->dwOfs = isAxis ? number * sizeof(LONG) : 0;
		return DI_OK;
	}
	HRESULT GetProperty(DIPROPERTY, DIPROPHEADER *) override { return E_FAIL; }
	HRESULT SetProperty(DIPROPERTY property, const DIPROPHEADER *header) override
	{
		if (property == DIPROP_DEADZONE)
			m_deadZone = std::min<int>(((const DIPROPDWORD *)header)->dwData, RANGE - 1);
		return DI_OK;
	}
	HRESULT Acquire() override { return DI_OK; }
	HRESULT Unacquire() override { return DI_OK; }
	HRESULT Poll() override { return DI_OK; }
	HRESULT GetDeviceState(DWORD, LPVOID data) override
	{
		DIJOYSTATE2 &state = *(DIJOYSTATE2 *)data;
		memset(&state, 0, sizeof(state));
		memset(state.rgdwPOV, 0xFF, sizeof(state.rgdwPOV));
		const int size = abs(s_pad.m_steering) - m_deadZone;
		if (size > 0)
			state.lX = size * RANGE / (RANGE - m_deadZone) * (s_pad.m_steering < 0 ? -1 : 1);
		state.lZ = s_pad.m_brake ? -RANGE : RANGE;
		state.lRz = s_pad.m_gas ? -RANGE : RANGE;
		for (int i = 0; i < NUM_BUTTONS; i++)
			state.rgbButtons[i] = s_pad.m_down[i] ? 0x80 : 0;
		return DI_OK;
	}
	HRESULT SetDataFormat(const DIDATAFORMAT *) override { return DI_OK; }
	HRESULT SetCooperativeLevel(HWND, DWORD) override { return DI_OK; }
	HRESULT GetDeviceInfo(DIDEVICEINSTANCEA *instance) override
	{
		memset(instance, 0, sizeof(*instance));
		instance->dwSize = sizeof(*instance);
		instance->guidProduct = instance->guidInstance = s_padGuid;
		instance->dwDevType = DI8DEVTYPE_GAMEPAD;
		strcpy(instance->tszInstanceName, "PSP");
		strcpy(instance->tszProductName, "PSP");
		return DI_OK;
	}
	HRESULT CreateEffect(REFGUID, const DIEFFECT *, IDirectInputEffect **, IUnknown *) override { return E_FAIL; }
	HRESULT SendForceFeedbackCommand(DWORD) override { return DI_OK; }
	HRESULT BuildActionMap(DIACTIONFORMATA *format, LPCSTR, DWORD) override
	{
		//                            steer both gas brake, then the buttons in the order of the game
		static const int map[] = { 0, -1, 5, 2, HANDBRAKE, NITRO, VIEW, GEAR_UP, GEAR_DOWN, LOOK_BACK, RESET, PAUSE };
		for (DWORD i = 0; i < format->dwNumActions && i < sizeof(map) / sizeof(map[0]); i++)
		{
			DIACTIONA &action = format->rgoAction[i];
			action.dwHow = map[i] < 0 ? DIAH_UNMAPPED : 8;		// DIAH_HWDEFAULT
			action.dwObjID = (i < 4 ? AXIS_TYPE : BUTTON_TYPE) | map[i] << 8;
		}
		return DI_OK;
	}
	HRESULT SetActionMap(DIACTIONFORMATA *, LPCSTR, DWORD) override { return DI_OK; }

private:
	int m_deadZone = 0;
};
Device s_device;

class Input : public IDirectInput8
{
public:
	ULONG AddRef() override { return 1; }
	ULONG Release() override { return 1; }
	HRESULT EnumDevices(DWORD, LPDIENUMDEVICESCALLBACK callback, LPVOID context, DWORD) override
	{
		if (!HasPicture() || IsReplay())
			return DI_OK;
		sceCtrlSetSamplingCycle(0);
		sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
		DIDEVICEINSTANCEA instance;
		s_device.GetDeviceInfo(&instance);
		callback(&instance, context);
		return DI_OK;
	}
	HRESULT CreateDevice(REFGUID, IDirectInputDevice8 **device, IUnknown *) override { *device = &s_device; return DI_OK; }
};
}

// Once a picture, before the game looks at its devices
void ReadPad()
{
	static bool s_wasDriving;
	static unsigned int s_ignored, s_keysDown, s_lastTime;
	static int s_cross;		// how far the cross pad steers, it has only on and off
	SceCtrlData data;
	if (IsReplay() || sceCtrlPeekBufferPositive(&data, 1) < 1)
		return;
	const unsigned int time = sceKernelGetSystemTimeLow();
	const int passed = std::min(time - s_lastTime, 100000u) / 1000;
	if (!passed)
		return;		// the game asks more than once a picture
	s_lastTime = time;

	// What was pressed for a menu must not fire the nitro and the other way round. Only cross may be held, to accelerate at once
	const bool isDriving = IsDriving();
	if (isDriving != s_wasDriving)
		s_ignored = isDriving ? data.Buttons & ~PSP_CTRL_CROSS : data.Buttons;
	s_wasDriving = isDriving;
	s_ignored &= data.Buttons;
	const unsigned int buttons = data.Buttons & ~s_ignored;
	const int x = GetStick(data.Lx), y = GetStick(data.Ly);

	const int wanted = (buttons & PSP_CTRL_RIGHT ? RANGE : 0) - (buttons & PSP_CTRL_LEFT ? RANGE : 0), step = passed * RANGE / CROSS_TIME;
	if (!wanted || (s_cross && (wanted < 0) != (s_cross < 0)))
		s_cross = 0;
	s_cross = wanted > s_cross ? std::min(s_cross + step, wanted) : std::max(s_cross - step, wanted);

	Pad pad = {};
	if (isDriving)
	{
		pad.m_steering = s_cross ? s_cross : x;
		pad.m_gas = buttons & PSP_CTRL_CROSS;
		pad.m_brake = buttons & PSP_CTRL_SQUARE;
		pad.m_down[HANDBRAKE] = buttons & PSP_CTRL_RTRIGGER;
		pad.m_down[GEAR_UP] = buttons & PSP_CTRL_UP;
		pad.m_down[GEAR_DOWN] = buttons & PSP_CTRL_DOWN;
		pad.m_down[PAUSE] = buttons & PSP_CTRL_START;
		pad.m_down[NITRO] = buttons & PSP_CTRL_CIRCLE;
	}
	else
	{
		pad.m_down[HANDBRAKE] = buttons & (PSP_CTRL_CROSS | PSP_CTRL_START);
		pad.m_down[PAUSE] = pad.m_down[NITRO] = buttons & PSP_CTRL_CIRCLE;		// some menus look for the one, some for the other
	}
	static unsigned int s_numSleeps;
	if (s_numSleeps != GetNumSleeps() && isDriving)
		pad.m_down[PAUSE] = true;		// nobody is ready when the PSP wakes up
	s_numSleeps = GetNumSleeps();
	pad.m_down[START] = buttons & (PSP_CTRL_CROSS | PSP_CTRL_START);		// a race waits for it, the game counts that as driving
	pad.m_down[LOOK_BACK] = buttons & PSP_CTRL_LTRIGGER;
	pad.m_down[VIEW] = buttons & PSP_CTRL_TRIANGLE;
	pad.m_down[RESET] = buttons & PSP_CTRL_SELECT;
	s_pad = pad;

	static const int s_keys[] = { VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_DELETE };
	unsigned int keys = 0;
	if (!isDriving)
		keys = (buttons & PSP_CTRL_LEFT || x < -RANGE / 2 ? 1 : 0) | (buttons & PSP_CTRL_RIGHT || x > RANGE / 2 ? 2 : 0) | (buttons & PSP_CTRL_UP || y < -RANGE / 2 ? 4 : 0)
			| (buttons & PSP_CTRL_DOWN || y > RANGE / 2 ? 8 : 0) | (buttons & PSP_CTRL_TRIANGLE ? 16 : 0);
	for (int i = 0; i < 5; i++)
	{
		if ((keys ^ s_keysDown) >> i & 1)
			SendKey(s_keys[i], keys >> i & 1);
	}
	s_keysDown = keys;
}

// As ReadPad has them in a race
const char *GetGamepadInputName(IDirectInputDevice8 *, bool isAxis, int number, bool isNegative)
{
	static const char *const s_names[NUM_BUTTONS] = { "R", "CIRCLE", "L", "TRIANGLE", "DOWN", "UP", "SELECT", "START", "CROSS" };
	if (isAxis)
		return number == 0 ? isNegative ? "LEFT" : "RIGHT" : number == 2 ? "SQUARE" : number == 5 ? "CROSS" : NULL;
	return number >= 0 && number < NUM_BUTTONS ? s_names[number] : NULL;
}

extern "C"
{
HRESULT DirectInput8Create(HINSTANCE, DWORD, REFIID, LPVOID *out, IUnknown *) { static Input input; *out = &input; return S_OK; }
extern const DIDATAFORMAT c_dfDIJoystick2 = { sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), 0, sizeof(DIJOYSTATE2), 0, NULL };
}
