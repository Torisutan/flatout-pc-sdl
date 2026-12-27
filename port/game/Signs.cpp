// The signs of the buttons in the menus, see signs.h.
#include <stdio.h>
#include <string.h>
#include "signs.h"
#include "Controller.h"
#include "ForceFeedback.h"
#include "Material.h"
#include "File.h"
#include "ScriptHost.h"
#include "Texture.h"
#include "Window.h"

#ifndef __PSP__
static const struct { const char *m_name; int m_x, m_y; } s_signs[NUM_SIGNS] =
{
	{ "port_a", 105, 193 }, { "port_b", 124, 193 }, { "port_x", 143, 193 }, { "port_y", 162, 193 },
	{ "port_cross", 50, 192 }, { "port_circle", 68, 192 }, { "port_square", 32, 192 }, { "port_triangle", 86, 192 }
};

void PortLoadSigns(LuaState &state)
{
	if (!FileExists("data/menu/menucommon.dds", 0) && !FileExists("data/menu/menucommon.tga", 0))
		return;
	for (int i = 0; i < NUM_SIGNS; i++)
	{
		char script[200];
		sprintf(script, "if SubImage then SubImage(\"%s\", \"menucommon.tga\", { %d, %d, 18, 18 }, { 1024, 256 }) end", s_signs[i].m_name, s_signs[i].m_x, s_signs[i].m_y);
		state.RunString(script);
	}
}

// The gamepad whose buttons count. The cross sends keys, after which the keyboard is the last one
static Controller *GetGamepad()
{
	unsigned int index = g_controllerManager->m_lastPressed ? g_controllerManager->m_lastPressed : 1;
	return index < g_controllerManager->m_numControllers ? g_controllerManager->m_controllers[index] : NULL;
}

static GamepadSign GetActionSign(int action)
{
	Controller *gamepad = GetGamepad();
	if (!gamepad || gamepad->m_actionMap[action].m_type != BINDING_BUTTON)
		return SIGN_NONE;
	return GetGamepadSign(gamepad->m_actionMap[action].m_code);
}

const Resource *PortGetSign(const Resource &resource, WindowArea &area)
{
	const char *name = resource.m_name.c_str();
	int action = !strcmp(name, "enter") ? CONTROLLER_BUTTON_A : !strcmp(name, "esc") ? CONTROLLER_BUTTON_B : !strcmp(name, "del") ? CONTROLLER_BUTTON_Y : -1;
	if (action < 0)
		return NULL;
	GamepadSign sign = GetActionSign(action);
	const Resource *other = sign == SIGN_NONE ? NULL : g_windowManager->FindResourceByName(s_signs[sign].m_name);
	if (!other || !other->m_image)
		return NULL;
	// Those of the keyboard are 28 wide
	const float size = 22.0f / 28.0f;
	area.m_position.x += area.m_size.x * (1.0f - size) * 0.5f;
	area.m_position.y += area.m_size.y * (1.0f - size) * 0.5f;
	area.m_size.x *= size;
	area.m_size.y *= size;
	return other;
}

// "START" is right for both, so also as long as nobody knows what the player will use
bool PortHasStartButton() { return IsGamepadWaiting() || GetActionSign(CONTROLLER_BUTTON_A) != SIGN_NONE; }

bool PortIsDeletePressed()
{
	return GetActionSign(CONTROLLER_BUTTON_Y) != SIGN_NONE && GetGamepad()->IsActionPressed(CONTROLLER_BUTTON_Y);
}
#endif

const char *PortGetBindingName(const Controller &controller, int action)
{
	const ActionBinding &binding = controller.m_actionMap[action];
	if (binding.m_type != BINDING_AXIS && binding.m_type != BINDING_BUTTON)
		return NULL;
	const JoystickController &joystick = static_cast<const JoystickController &>(controller);	// a keyboard has only keys
	return GetGamepadInputName(joystick.m_forceFeedback->m_joysticks.m_devices[joystick.m_joystick], binding.m_type == BINDING_AXIS, binding.m_code,
		binding.m_position < binding.m_restPosition);
}

static Material *s_raceSigns;

void PortLoadRaceSigns()
{
#ifdef __PSP__
	const char *const name = "data/menu/psp_buttons.tga", *const packed = "data/menu/psp_buttons.dds";
#else
	const char *const name = "data/menu/menucommon.tga", *const packed = "data/menu/menucommon.dds";
#endif
	if (!FileExists(packed, 0) && !FileExists(name, 0))
		return;
	s_raceSigns = new Material("racesigns");
	s_raceSigns->m_texture = g_textureManager->Load(name, 1, 4);
	s_raceSigns->m_unk14 = 1;
	s_raceSigns->m_flags = 0x42;
	s_raceSigns->m_unk18 = 1;
}

void PortFreeRaceSigns()
{
	delete s_raceSigns;
	s_raceSigns = NULL;
}

Material *PortGetRaceSign(Vector4 &source)
{
#ifdef __PSP__
	source.x = 2 / 64.0f;		// the cross
	source.y = 0.0f;
	source.z = 20 / 64.0f;
	source.w = 18 / 32.0f;
#else
	GamepadSign sign = GetActionSign(CONTROLLER_BUTTON_A);
	if (sign == SIGN_NONE)
		return NULL;
	source.x = s_signs[sign].m_x / 1024.0f;
	source.y = s_signs[sign].m_y / 256.0f;
	source.z = (s_signs[sign].m_x + 18) / 1024.0f;
	source.w = (s_signs[sign].m_y + 18) / 256.0f;
#endif
	return s_raceSigns;
}
