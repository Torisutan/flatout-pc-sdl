// Functions that the decompilation only declares, because in the exe they share an address with another one that does the same,
// and the constructor that other files only see declared.
#include "Camera.h"
#include "GameScript.h"
#include "GUI.h"
#include "LuaLibrary.h"
#include "MenuScene.h"
#include "Player.h"
#include "RenderDevice.h"
#include "SaveScript.h"
#include "ScriptHost.h"
#include "Sound.h"
#include "VideoPlayer.h"

// 0x00618e80: returns 0
int LaunchDashboard(lua_State *) { return 0; }
int LogScript(lua_State *) { return 0; }
int SetCarController(lua_State *) { return 0; }
int SetMenuController(lua_State *) { return 0; }
int math_randomseed(lua_State *) { return 0; }
Material *MakeMenuMaterial(const MaterialRecord *, void *) { return NULL; }

// 0x00448f60, 0x0044b5a0 and 0x005df660: empty
void Player::Unk18(PhysicsWorld *, int) {}
void Player::Unk1C(PhysicsWorld *, int) {}
void Player::Unk20(PhysicsWorld *, int) {}
void UnkCallback1() {}
void UnkCallback2() {}
void RenderDevice::Unk84(int) {}

// 0x00485b10, the same as GetPositionFrame2
void CameraEditor::GetPositionFrame3(int index, PositionFrame3 &frame)
{
	GetPositionFrame2(index, (PositionFrame2 &)frame);
}
