// DirectInput on top of SDL: gamepads, wheels, joysticks and their forces.
//
// Wheels and joysticks keep the axes and buttons that they have. Gamepads always look the same to the game, whatever their maker:
//   X, Y left stick; Rx, Ry right stick; Z and Rz the triggers, like pedals at 10000 when they are not pressed.
// The cross works as the arrow keys, also that of a wheel. Gamepads have no axis that could be pushed, so the vibrations among the forces go to the motors.
#include <SDL3/SDL.h>
#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <dinput.h>
#include "Port.h"
#include "SplitScreen.h"
#include "signs.h"

namespace		// the game and the renderer have classes with these names
{
enum { RANGE = 10000, NUM_AXES = 8, NUM_BUTTONS = 128, AXIS_TYPE = 2, BUTTON_TYPE = 4 };

static const GUID *const s_axisGuids[NUM_AXES] = { &GUID_XAxis, &GUID_YAxis, &GUID_ZAxis, &GUID_RxAxis, &GUID_RyAxis, &GUID_RzAxis, &GUID_Slider, &GUID_Slider };
static const SDL_GamepadButton s_buttons[] = { SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
	SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK,
	SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2,
	SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, SDL_GAMEPAD_BUTTON_MISC1 };

class Device;

// Vibrations of a gamepad and forces of a wheel
class Effect : public IDirectInputEffect
{
public:
	Effect(Device &device, REFGUID guid) : m_device(device), m_guid(guid) {}
	ULONG AddRef() override { return ++m_references; }
	ULONG Release() override;
	HRESULT SetParameters(const DIEFFECT *effect, DWORD flags) override;
	HRESULT Start(DWORD iterations, DWORD flags) override;
	HRESULT Stop() override;
	HRESULT GetEffectStatus(DWORD *status) override;
	HRESULT Unload() override;		// the game forgets the effect behind this, so it releases it too

	bool Upload(const DIEFFECT &effect);
	bool IsPlaying() const { return m_playing && (m_endless || SDL_GetTicks() < m_end); }

	Device &m_device;
	GUID m_guid;
	int m_references = 1, m_id = -1;
	bool m_playing = false, m_endless = false;
	Uint64 m_end = 0;
	DWORD m_duration = 0;
	int m_magnitude = 0;		// of 10000
	bool m_isPeriodic = false;
};

class Device : public IDirectInputDevice8
{
public:
	Device(SDL_JoystickID id) { Open(id); }
	~Device() { Close(); }

	ULONG AddRef() override { return ++m_references; }
	ULONG Release() override
	{
		int left = --m_references;
		if (!left)
			delete this;
		return left;
	}

	void Open(SDL_JoystickID id)
	{
		if (SDL_IsGamepad(id))
			m_gamepad = SDL_OpenGamepad(id);
		m_joystick = m_gamepad ? SDL_GetGamepadJoystick(m_gamepad) : SDL_OpenJoystick(id);
		if (!m_joystick)
			return;
		m_guid = SDL_GetJoystickGUID(m_joystick);
		const char *name = m_gamepad ? SDL_GetGamepadName(m_gamepad) : SDL_GetJoystickName(m_joystick);
		snprintf(m_name, sizeof(m_name), "%s", name ? name : "Joystick");
		SDL_JoystickType type = SDL_GetJoystickType(m_joystick);
		m_type = m_gamepad || type == SDL_JOYSTICK_TYPE_GAMEPAD ? DI8DEVTYPE_GAMEPAD : type == SDL_JOYSTICK_TYPE_WHEEL ? DI8DEVTYPE_DRIVING : DI8DEVTYPE_JOYSTICK;
		m_numAxes = m_gamepad ? 6 : std::min<int>(SDL_GetNumJoystickAxes(m_joystick), NUM_AXES);
		m_numButtons = m_gamepad ? SDL_arraysize(s_buttons) : std::min<int>(SDL_GetNumJoystickButtons(m_joystick), NUM_BUTTONS);
		if (!m_gamepad && SDL_IsJoystickHaptic(m_joystick))
		{
			m_haptic = SDL_OpenHapticFromJoystick(m_joystick);
			if (m_haptic && !(SDL_GetHapticFeatures(m_haptic) & SDL_HAPTIC_CONSTANT))
			{
				SDL_CloseHaptic(m_haptic);		// a motor for vibrations, no force
				m_haptic = NULL;
			}
		}
		if (m_haptic)
		{
			SetForceGain();
			SDL_SetHapticAutocenter(m_haptic, m_autoCenter ? 100 : 0);
		}
		m_canRumble = !m_haptic && SDL_GetBooleanProperty(SDL_GetJoystickProperties(m_joystick), SDL_PROP_JOYSTICK_CAP_RUMBLE_BOOLEAN, false);
	}
	void Close()
	{
		for (Effect *effect : m_effects)
			effect->m_id = -1;		// gone with the device
		if (m_haptic)
			SDL_CloseHaptic(m_haptic);
		if (m_gamepad)
			SDL_CloseGamepad(m_gamepad);
		else if (m_joystick)
			SDL_CloseJoystick(m_joystick);
		m_haptic = NULL;
		m_gamepad = NULL;
		m_joystick = NULL;
	}
	// A device that was pulled out is found again by its kind
	bool Reconnect()
	{
		if (m_joystick && SDL_JoystickConnected(m_joystick))
			return true;
		Close();
		int count = 0;
		SDL_JoystickID *ids = SDL_GetJoysticks(&count);
		for (int i = 0; i < count && !m_joystick; i++)
		{
			SDL_GUID guid = SDL_GetJoystickGUIDForID(ids[i]);
			if (!memcmp(&guid, &m_guid, sizeof(guid)) && !SDL_GetJoystickFromID(ids[i]))
				Open(ids[i]);
		}
		SDL_free(ids);
		return m_joystick != NULL;
	}

	HRESULT GetCapabilities(DIDEVCAPS *caps) override { caps->dwAxes = m_numAxes; caps->dwButtons = m_numButtons; caps->dwDevType = m_type; return DI_OK; }
	bool Describe(DIDEVICEOBJECTINSTANCEA &object, DWORD id) const
	{
		int number = DIDFT_GETINSTANCE(id);
		memset(&object, 0, sizeof(object));
		object.dwSize = sizeof(object);
		object.dwType = id;
		if (id & AXIS_TYPE)
		{
			object.guidType = *s_axisGuids[number & 7];
			object.dwOfs = number * sizeof(LONG);
			if (number < (m_haptic ? 1 : m_canRumble ? 1 : 0))
				object.dwFlags = DIDOI_FFACTUATOR;
			return number < m_numAxes;
		}
		object.guidType = GUID_Button;
		return id & BUTTON_TYPE && number < m_numButtons;
	}
	HRESULT EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACK callback, LPVOID context, DWORD flags) override
	{
		DIDEVICEOBJECTINSTANCEA object;
		for (int i = 0; i < m_numAxes; i++)
		{
			Describe(object, AXIS_TYPE | i << 8);
			if (callback(&object, context) == DIENUM_STOP)
				return DI_OK;
		}
		for (int i = 0; flags != DIDFT_AXIS && i < m_numButtons; i++)
		{
			Describe(object, BUTTON_TYPE | i << 8);
			if (callback(&object, context) == DIENUM_STOP)
				return DI_OK;
		}
		return DI_OK;
	}
	HRESULT GetObjectInfo(DIDEVICEOBJECTINSTANCEA *instance, DWORD object, DWORD) override { return Describe(*instance, object) ? DI_OK : E_FAIL; }

	HRESULT GetProperty(DIPROPERTY, DIPROPHEADER *) override { return E_FAIL; }
	HRESULT SetProperty(DIPROPERTY property, const DIPROPHEADER *header) override
	{
		if (property == DIPROP_RANGE)
			return DI_OK;		// the game only asks for -10000 to 10000
		DWORD value = ((const DIPROPDWORD *)header)->dwData;
		if (value > RANGE)
			return E_FAIL;		// as DirectInput does: the game asks for a saturation of 95000
		switch (property)
		{
		case DIPROP_DEADZONE:
			m_deadZone = value;
			break;
		case DIPROP_SATURATION:
			m_saturation = value;
			break;
		case DIPROP_FFGAIN:
			m_gain = value;
			SetForceGain();
			break;
		case DIPROP_AUTOCENTER:
			m_autoCenter = value != DIPROPAUTOCENTER_OFF;
			if (m_haptic)
				SDL_SetHapticAutocenter(m_haptic, m_autoCenter ? 100 : 0);
			break;
		default:
			break;
		}
		return DI_OK;
	}
	void SetForceGain()
	{
		if (m_haptic)
			SDL_SetHapticGain(m_haptic, m_gain * 100 / DI_FFNOMINALMAX);
	}
	HRESULT Acquire() override { return DI_OK; }
	HRESULT Unacquire() override { return DI_OK; }
	HRESULT Poll() override
	{
		if (!Reconnect())
			return DI_OK;
		UpdateRumble();
		return DI_OK;
	}

	LONG GetAxis(int value) const
	{
		double part = value / (value < 0 ? 32768.0 : 32767.0) * RANGE, size = part < 0 ? -part : part;
		if (size <= m_deadZone)
			return 0;
		size = size >= m_saturation ? RANGE : (size - m_deadZone) * RANGE / (m_saturation - m_deadZone);
		return (LONG)(part < 0 ? -size : size);
	}
	// Of the cross, clockwise from the top in hundredths of a degree
	static DWORD GetAngle(int hat)
	{
		switch (hat)
		{
		case SDL_HAT_UP: return 0;
		case SDL_HAT_RIGHTUP: return 4500;
		case SDL_HAT_RIGHT: return 9000;
		case SDL_HAT_RIGHTDOWN: return 13500;
		case SDL_HAT_DOWN: return 18000;
		case SDL_HAT_LEFTDOWN: return 22500;
		case SDL_HAT_LEFT: return 27000;
		case SDL_HAT_LEFTUP: return 31500;
		}
		return 0xFFFFFFFF;
	}
	HRESULT GetDeviceState(DWORD, LPVOID data) override
	{
		DIJOYSTATE2 &state = *(DIJOYSTATE2 *)data;
		memset(&state, 0, sizeof(state));
		memset(state.rgdwPOV, 0xFF, sizeof(state.rgdwPOV));
		LONG *axes = &state.lX;
		if (m_gamepad)
		{
			axes[0] = GetAxis(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_LEFTX));
			axes[1] = GetAxis(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_LEFTY));
			axes[2] = RANGE - SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) * 2 * RANGE / 32767;
			axes[3] = GetAxis(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_RIGHTX));
			axes[4] = GetAxis(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_RIGHTY));
			axes[5] = RANGE - SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) * 2 * RANGE / 32767;
			for (int i = 0; i < m_numButtons; i++)
				state.rgbButtons[i] = SDL_GetGamepadButton(m_gamepad, s_buttons[i]) ? 0x80 : 0;
			state.rgdwPOV[0] = GetAngle((SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP) ? SDL_HAT_UP : 0) | (SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) ? SDL_HAT_RIGHT : 0)
				| (SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) ? SDL_HAT_DOWN : 0) | (SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT) ? SDL_HAT_LEFT : 0));
		}
		else if (m_joystick)
		{
			for (int i = 0; i < m_numAxes; i++)
				axes[i] = GetAxis(SDL_GetJoystickAxis(m_joystick, i));
			for (int i = 0; i < m_numButtons; i++)
				state.rgbButtons[i] = SDL_GetJoystickButton(m_joystick, i) ? 0x80 : 0;
			if (SDL_GetNumJoystickHats(m_joystick) > 0)
				state.rgdwPOV[0] = GetAngle(SDL_GetJoystickHat(m_joystick, 0));
		}
		else if (m_type != DI8DEVTYPE_JOYSTICK)
			axes[2] = axes[5] = RANGE;		// pulled out: no pedal is pressed
		return DI_OK;
	}
	HRESULT SetDataFormat(const DIDATAFORMAT *) override { return DI_OK; }
	HRESULT SetCooperativeLevel(HWND, DWORD) override { return DI_OK; }
	HRESULT GetDeviceInfo(DIDEVICEINSTANCEA *instance) override
	{
		memset(instance, 0, sizeof(*instance));
		instance->dwSize = sizeof(*instance);
		memcpy(&instance->guidProduct, &m_guid, sizeof(GUID));
		memcpy(&instance->guidInstance, &m_guid, sizeof(GUID));
		instance->dwDevType = m_type;
		memcpy(instance->tszInstanceName, m_name, sizeof(m_name));
		memcpy(instance->tszProductName, m_name, sizeof(m_name));
		return DI_OK;
	}
	HRESULT CreateEffect(REFGUID guid, const DIEFFECT *parameters, IDirectInputEffect **result, IUnknown *) override
	{
		Effect *effect = new Effect(*this, guid);
		m_effects.push_back(effect);
		if (FAILED(effect->SetParameters(parameters, 0)))
		{
			effect->Release();
			return E_FAIL;
		}
		*result = effect;
		return DI_OK;
	}
	HRESULT SendForceFeedbackCommand(DWORD flags) override
	{
		m_actuators = flags != DISFFC_SETACTUATORSOFF;
		if (!m_actuators && m_haptic)
			SDL_StopHapticEffects(m_haptic);
		return DI_OK;
	}

	// The default bindings of a racing game. The number of an action is its place in the list of the game
	HRESULT BuildActionMap(DIACTIONFORMATA *format, LPCSTR, DWORD) override
	{
		//                            steer both gas brake  handbrake nitro view up down rear reset pause
		static const int gamepad[] = { 0,   -1,  5,  2,     0,        1,    3,   5, 4,   2,   6,    7 };
		static const int wheel[] = { 0, -1, 2, 3, 0, 1, 2, 4, 5, 3, 6, 7 }, twoPedals[] = { 0, -1, 1, 2, 0, 1, 2, 4, 5, 3, 6, 7 }, joystick[] = { 0, 1, -1, -1, 0, 1, 2, 4, 5, 3, 6, 7 };
		const int *map = m_gamepad ? gamepad : m_numAxes < 3 || m_type == DI8DEVTYPE_JOYSTICK ? joystick : m_numAxes == 3 ? twoPedals : wheel;
		for (DWORD i = 0; i < format->dwNumActions && i < SDL_arraysize(gamepad); i++)
		{
			DIACTIONA &action = format->rgoAction[i];
			bool isAxis = i < 4;
			action.dwHow = DIAH_UNMAPPED;
			if (map[i] < 0 || map[i] >= (isAxis ? m_numAxes : m_numButtons))
				continue;
			action.dwHow = 8;		// DIAH_HWDEFAULT
			action.dwObjID = (isAxis ? AXIS_TYPE : BUTTON_TYPE) | map[i] << 8;
		}
		return DI_OK;
	}
	HRESULT SetActionMap(DIACTIONFORMATA *, LPCSTR, DWORD) override { return DI_OK; }

	// Hits go to the heavy motor and rough ground to the light one
	void UpdateRumble()
	{
		if (!m_canRumble)
			return;
		int strong = 0, weak = 0;
		for (Effect *effect : m_effects)
		{
			if (!m_actuators || !effect->m_isPeriodic || !effect->IsPlaying())
				continue;
			int &motor = effect->m_endless ? weak : strong;
			motor = std::max(motor, effect->m_magnitude);
		}
		Uint64 now = SDL_GetTicks();
		strong = std::min(strong * m_gain / RANGE, (int)RANGE);
		weak = std::min(weak * m_gain / RANGE, (int)RANGE);
		if (strong != m_strong || weak != m_weak || ((strong || weak) && now - m_rumbleTime > 200))
			SDL_RumbleJoystick(m_joystick, strong * 65535 / RANGE, weak * 65535 / RANGE, 500);
		else
			return;
		m_strong = strong;
		m_weak = weak;
		m_rumbleTime = now;
	}

	SDL_Joystick *m_joystick = NULL;
	SDL_Gamepad *m_gamepad = NULL;
	SDL_Haptic *m_haptic = NULL;
	SDL_GUID m_guid = {};
	char m_name[MAX_PATH] = "";
	int m_type = DI8DEVTYPE_JOYSTICK, m_numAxes = 0, m_numButtons = 0, m_deadZone = 0, m_saturation = RANGE, m_gain = RANGE;
	bool m_autoCenter = true, m_actuators = true, m_canRumble = false;
	int m_strong = 0, m_weak = 0;
	Uint64 m_rumbleTime = 0;
	std::vector<Effect *> m_effects;

private:
	int m_references = 1;
};

ULONG Effect::Release()
{
	int left = --m_references;
	if (left)
		return left;
	if (m_id >= 0 && m_device.m_haptic)
		SDL_DestroyHapticEffect(m_device.m_haptic, m_id);
	m_device.m_effects.erase(std::find(m_device.m_effects.begin(), m_device.m_effects.end(), this));
	delete this;
	return 0;
}

HRESULT Effect::Unload() { Release(); return DI_OK; }

static Sint16 ToForce(LONG value) { return (Sint16)std::max<LONG>(-32767, std::min<LONG>(32767, value * 32767 / RANGE)); }
static Uint16 ToLevel(DWORD value) { return (Uint16)std::min<DWORD>(65535, std::min<DWORD>(value, RANGE) * 65535 / RANGE); }

bool Effect::Upload(const DIEFFECT &parameters)
{
	SDL_Haptic *haptic = m_device.m_haptic;
	SDL_HapticEffect effect;
	memset(&effect, 0, sizeof(effect));
	SDL_HapticDirection direction = {};
	direction.type = SDL_HAPTIC_CARTESIAN;
	for (DWORD i = 0; i < parameters.cAxes && i < 2; i++)
		direction.dir[i] = parameters.rglDirection[i];
	Uint32 length = m_endless ? SDL_HAPTIC_INFINITY : m_duration / 1000;
	const DIENVELOPE *envelope = parameters.lpEnvelope;
	if (m_guid == GUID_ConstantForce)
	{
		effect.type = SDL_HAPTIC_CONSTANT;
		effect.constant.direction = direction;
		effect.constant.length = length;
		effect.constant.level = ToForce(((const DICONSTANTFORCE *)parameters.lpvTypeSpecificParams)->lMagnitude);
	}
	else if (m_isPeriodic)
	{
		const DIPERIODIC &periodic = *(const DIPERIODIC *)parameters.lpvTypeSpecificParams;
		effect.type = m_guid == GUID_Square ? SDL_HAPTIC_SQUARE : m_guid == GUID_Triangle ? SDL_HAPTIC_TRIANGLE : m_guid == GUID_SawtoothUp ? SDL_HAPTIC_SAWTOOTHUP
			: m_guid == GUID_SawtoothDown ? SDL_HAPTIC_SAWTOOTHDOWN : SDL_HAPTIC_SINE;
		if (!(SDL_GetHapticFeatures(haptic) & effect.type))
			effect.type = SDL_HAPTIC_SINE;
		effect.periodic.direction = direction;
		effect.periodic.length = length;
		effect.periodic.period = (Uint16)std::max<DWORD>(1, periodic.dwPeriod / 1000);
		effect.periodic.magnitude = ToForce(std::min<DWORD>(periodic.dwMagnitude, RANGE));
		effect.periodic.offset = ToForce(periodic.lOffset);
		effect.periodic.phase = (Uint16)periodic.dwPhase;
		if (envelope)
		{
			effect.periodic.attack_length = envelope->dwAttackTime / 1000;
			effect.periodic.attack_level = ToLevel(envelope->dwAttackLevel);
			effect.periodic.fade_length = envelope->dwFadeTime / 1000;
			effect.periodic.fade_level = ToLevel(envelope->dwFadeLevel);
		}
	}
	else
	{
		const DICONDITION *conditions = (const DICONDITION *)parameters.lpvTypeSpecificParams;
		effect.type = m_guid == GUID_Damper ? SDL_HAPTIC_DAMPER : SDL_HAPTIC_SPRING;
		effect.condition.direction = direction;
		effect.condition.length = length;
		for (DWORD i = 0; i < parameters.cbTypeSpecificParams / sizeof(DICONDITION) && i < 2; i++)
		{
			effect.condition.right_sat[i] = ToLevel(conditions[i].dwPositiveSaturation);
			effect.condition.left_sat[i] = ToLevel(conditions[i].dwNegativeSaturation);
			effect.condition.right_coeff[i] = ToForce(conditions[i].lPositiveCoefficient);
			effect.condition.left_coeff[i] = ToForce(conditions[i].lNegativeCoefficient);
			effect.condition.deadband[i] = ToLevel(conditions[i].lDeadBand);
			effect.condition.center[i] = ToForce(conditions[i].lOffset);
		}
	}
	if (!SDL_HapticEffectSupported(haptic, &effect))
		return true;		// the wheel does without it
	if (m_id >= 0)
		return SDL_UpdateHapticEffect(haptic, m_id, &effect);
	m_id = SDL_CreateHapticEffect(haptic, &effect);
	return m_id >= 0;
}

HRESULT Effect::SetParameters(const DIEFFECT *effect, DWORD)
{
	m_isPeriodic = m_guid == GUID_Sine || m_guid == GUID_Square || m_guid == GUID_Triangle || m_guid == GUID_SawtoothUp || m_guid == GUID_SawtoothDown;
	m_duration = effect->dwDuration;
	m_endless = effect->dwDuration == INFINITE;
	if (m_isPeriodic)
		m_magnitude = ((const DIPERIODIC *)effect->lpvTypeSpecificParams)->dwMagnitude;
	return !m_device.m_haptic || Upload(*effect) ? DI_OK : E_FAIL;
}
HRESULT Effect::Start(DWORD iterations, DWORD)
{
	m_playing = true;
	m_end = SDL_GetTicks() + m_duration / 1000;
	if (m_device.m_haptic && m_id >= 0 && m_device.m_actuators)
		return SDL_RunHapticEffect(m_device.m_haptic, m_id, iterations) ? DI_OK : E_FAIL;
	return DI_OK;
}
HRESULT Effect::Stop()
{
	m_playing = false;
	if (m_device.m_haptic && m_id >= 0)
		SDL_StopHapticEffect(m_device.m_haptic, m_id);
	return DI_OK;
}
HRESULT Effect::GetEffectStatus(DWORD *status) { *status = IsPlaying() ? DIEGES_PLAYING : 0; return DI_OK; }

class Input : public IDirectInput8
{
public:
	ULONG AddRef() override { return 1; }
	ULONG Release() override { return 1; }
	HRESULT EnumDevices(DWORD, LPDIENUMDEVICESCALLBACK callback, LPVOID context, DWORD) override
	{
		if (!HasPicture() || IsReplay())
			return DI_OK;
		if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_HAPTIC) && !SDL_InitSubSystem(SDL_INIT_GAMEPAD))
			return DI_OK;
		int count = 0;
		SDL_JoystickID *ids = SDL_GetJoysticks(&count);
		for (int i = 0; i < count; i++)
		{
			Device *device = new Device(ids[i]);
			DIDEVICEINSTANCEA instance;
			device->GetDeviceInfo(&instance);
			m_next = device;
			if (!device->m_joystick || !device->m_numAxes)
				device->Release();
			else if (callback(&instance, context) == DIENUM_STOP)
				count = 0;
			else if (m_next)
				device->Release();		// the game has no place left
			m_next = NULL;
		}
		SDL_free(ids);
		return DI_OK;
	}
	// Only called by the callback above, for the device that it got
	HRESULT CreateDevice(REFGUID, IDirectInputDevice8 **device, IUnknown *) override
	{
		*device = m_next;
		m_next = NULL;
		return *device ? DI_OK : E_FAIL;
	}

private:
	Device *m_next = NULL;
};

}

static SDL_JoystickID s_lastDevice;
static bool s_wasUsed;
void UseDevice(unsigned gamepad)
{
	s_lastDevice = gamepad;
	s_wasUsed = true;
}
bool IsGamepadWaiting() { return !s_wasUsed && SDL_HasGamepad(); }

const char *GetGamepadInputName(IDirectInputDevice8 *device, bool isAxis, int number, bool isNegative)
{
	SDL_Gamepad *gamepad = device ? static_cast<Device *>(device)->m_gamepad : NULL;
	if (!gamepad || number < 0 || number >= (isAxis ? (int)NUM_AXES : (int)SDL_arraysize(s_buttons)))
		return NULL;
	const SDL_GamepadType type = SDL_GetGamepadType(gamepad);
	const bool isSony = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
	if (isAxis)
	{
		// In the order of GetDeviceState, upwards is negative
		static const char *const s_names[NUM_AXES][2] = { { "LS RIGHT", "LS LEFT" }, { "LS DOWN", "LS UP" }, { "LT", "L2" },
			{ "RS RIGHT", "RS LEFT" }, { "RS DOWN", "RS UP" }, { "RT", "R2" } };
		return s_names[number][number == 2 || number == 5 ? isSony : isNegative];
	}
	switch (SDL_GetGamepadButtonLabel(gamepad, s_buttons[number]))
	{
	case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
	case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
	case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
	case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
	case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "CROSS";
	case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "CIRCLE";
	case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "SQUARE";
	case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "TRIANGLE";
	default: break;
	}
	switch (s_buttons[number])
	{
	case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return isSony ? "L1" : "LB";
	case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return isSony ? "R1" : "RB";
	case SDL_GAMEPAD_BUTTON_LEFT_STICK: return isSony ? "L3" : "LS";
	case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return isSony ? "R3" : "RS";
	case SDL_GAMEPAD_BUTTON_BACK: return type == SDL_GAMEPAD_TYPE_PS3 ? "SELECT" : type == SDL_GAMEPAD_TYPE_PS5 ? "CREATE" : isSony ? "SHARE" : "BACK";
	case SDL_GAMEPAD_BUTTON_START: return isSony && type != SDL_GAMEPAD_TYPE_PS3 ? "OPTIONS" : "START";
	default: return NULL;
	}
}

GamepadSign GetGamepadSign(int button)
{
	SDL_Gamepad *gamepad = s_lastDevice ? SDL_GetGamepadFromID(s_lastDevice) : NULL;
	if (!gamepad || button < 0 || button >= (int)SDL_arraysize(s_buttons))
		return SIGN_NONE;
	switch (SDL_GetGamepadButtonLabel(gamepad, s_buttons[button]))
	{
	case SDL_GAMEPAD_BUTTON_LABEL_A: return SIGN_A;
	case SDL_GAMEPAD_BUTTON_LABEL_B: return SIGN_B;
	case SDL_GAMEPAD_BUTTON_LABEL_X: return SIGN_X;
	case SDL_GAMEPAD_BUTTON_LABEL_Y: return SIGN_Y;
	case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return SIGN_CROSS;
	case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return SIGN_CIRCLE;
	case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return SIGN_SQUARE;
	case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return SIGN_TRIANGLE;
	default: return SIGN_NONE;
	}
}

// The cross of a gamepad as keys, called with the events of the window
void HandleGamepadButton(int button, bool down)
{
	int key = button == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? VK_LEFT : button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT ? VK_RIGHT : button == SDL_GAMEPAD_BUTTON_DPAD_UP ? VK_UP
		: button == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? VK_DOWN : 0;
	if (key && (!down || IsCrossForKeys()))
		SendKey(key, down);
}

// The same for the cross of a wheel
void HandleHat(unsigned joystick, int position)
{
	static const int s_keys[][2] = { { SDL_HAT_LEFT, VK_LEFT }, { SDL_HAT_RIGHT, VK_RIGHT }, { SDL_HAT_UP, VK_UP }, { SDL_HAT_DOWN, VK_DOWN } };
	static int s_last;
	if (SDL_IsGamepad(joystick))
		return;		// sends buttons
	for (const int *key : s_keys)
		if ((position ^ s_last) & key[0])
		{
			if (!(position & key[0]) || IsCrossForKeys())
				SendKey(key[1], position & key[0]);
		}
	s_last = position;
}

extern "C"
{
HRESULT DirectInput8Create(HINSTANCE, DWORD, REFIID, LPVOID *out, IUnknown *) { static Input input; *out = &input; return S_OK; }
extern const DIDATAFORMAT c_dfDIJoystick2 = { sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), 0, sizeof(DIJOYSTATE2), 0, NULL };
}
