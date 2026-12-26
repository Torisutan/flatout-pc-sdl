// Functions that the decompilation only declares, because in the exe they share an address with another one that does the same.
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

// 0x00485b10, the same as GetPositionFrame2
void CameraEditor::GetPositionFrame3(int index, PositionFrame3 &frame)
{
	GetPositionFrame2(index, (PositionFrame2 &)frame);
}
