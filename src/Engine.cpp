// File name: inferred (functions 0x4312e0..0x431ed0 in address order).
#include "AIDriver.h"
#include "Car.h"
#include "Game.h"
#include "Inventory.h"
#include "ScriptHost.h"
#include "Spline.h"


// FUNCTION: FLATOUT 0x004312e0
// name: community - nya-common-fo1 "Engine", re-checked: constructor, stores the vtable 0x65ea68, called from 0x430d30
Engine::Engine()
{
	m_nitro = 0.0f;
	m_unkFC = 0.0f;
	m_mass = 0.0f;
	m_unk118 = 0.0f;
	m_rpm = 0.0f;
	m_health = 1.0f;
	m_unk124 = 1.0f;
	m_unk128 = 1.0f;
	m_maxNitro = 6.0f;	// 1.0f in the exe, its copy protection changes that
	m_idleRpm = 1200.0f;
	m_friction = 0.015f;
}

// FUNCTION: FLATOUT 0x004314b0
// name: inferred - reads the values of the car's engine from the script database
void Engine::Load()
{
	static char pointName[] = "Torque00";	// 0x006954e4
	lua_State *state = g_scriptHost->m_lua->m_state;
	LuaStackGuard guard(state);
	Car *car = m_performance->m_car;
	Equipment *equipment = FindEquipment(g_playerInventory->GetEquipmentList(car->m_player->m_index), "Car", "Engine");
	LuaValue table = LuaValue(state, LUA_GLOBALSINDEX)[equipment->GetRootTable()][equipment->GetTypeTable()][equipment->GetName()][g_playerInventory->GetSettingsTable()];
	m_mass = table.GetFloat("Mass");
	float inertia = table.GetFloat("InertiaEngine");
	m_unk44 = inertia;
	SetInertia(inertia);
	m_idleRpm = table.GetFloat("IdleRpm");
	m_zeroPowerRpm = m_idleRpm * 0.5f;
	m_turbo = table.GetFloat("TurboAcceleration");
	m_nitroAcceleration = table.GetFloat("NitroAcceleration");
	m_torqueMax = table.GetFloat("TorqueMax");
	m_numTorquePoints = table.GetInt("TorqueCurveParams");
	m_friction = table.GetFloat("EngineFriction");
	for (int i = 0; i < 20; i++)
	{
		pointName[6] = '0' + i / 10;
		pointName[7] = '0' + i % 10;
		Vector2 point = table.GetVector2(pointName);
		m_torqueCurve[i][0] = point.x;
		m_torqueCurve[i][1] = point.y;
	}
	m_exhaustPeakRpm = table.GetFloat("ExhaustPeakRpm");
	float drag = -m_idleRpm * m_friction;
	float idleTorque = GetEngineSpeed(m_idleRpm) * m_torqueMax;
	m_unk100 = drag * (-1.0f / (idleTorque - drag));
	m_unk104 = 1.0f - m_unk100;

	if (car->m_player->m_unk328 == 4)
	{
		LuaValue best = LuaValue(state, LUA_GLOBALSINDEX)[equipment->GetRootTable()][equipment->GetTypeTable()][equipment->GetName()]["MaxSettings"];
		float bestTorque = best.GetFloat("TorqueMax");
		float bestTurbo = best.GetFloat("TurboAcceleration");
		int level = g_game->GetAIUpgradeLevel();
		LuaValue upgrades = LuaValue(state, LUA_GLOBALSINDEX)["AIUpgrades"][level];
		int driver = static_cast<AIDriver *>(car->m_player)->m_unk668;
		float torqueShare = upgrades["TorqueMax"][driver].ToFloat();
		float turboShare = upgrades["TurboAcceleration"][driver].ToFloat();
		if (g_game->m_eventType == EVENTTYPE_DERBY)
		{
			if (torqueShare < 0.5f)
				torqueShare = 0.5f;
			if (turboShare < 0.5f)
				turboShare = 0.5f;
		}
		else if (!g_game->m_careerMode)
		{
			torqueShare = 0.0f;
			turboShare = 0.0f;
		}
		m_torqueMax = (1.0f - torqueShare) * m_torqueMax + bestTorque * torqueShare;
		m_turbo = (1.0f - turboShare) * m_turbo + bestTurbo * turboShare;
	}
	else if (g_game->m_eventType == EVENTTYPE_DERBY)
	{
		LuaValue best = LuaValue(state, LUA_GLOBALSINDEX)[equipment->GetRootTable()][equipment->GetTypeTable()][equipment->GetName()]["MaxSettings"];
		float bestTorque = best.GetFloat("TorqueMax");
		float bestTurbo = best.GetFloat("TurboAcceleration");
		m_torqueMax += (bestTorque - m_torqueMax) * 0.5f;
		m_turbo += (bestTurbo - m_turbo) * 0.5f;
	}
}

// FUNCTION: FLATOUT 0x00431ce0
// name: inferred - slot 1 of every drivetrain vtable, back to idle speed
void Engine::Reset()
{
	m_rpm = m_idleRpm;
	m_angularAcceleration = 0.0f;
	m_unk118 = 0.0f;
	m_unkFC = 0.0f;
	m_angularVelocity = m_rpm * 0.10471976f;
}

// FUNCTION: FLATOUT 0x00431d10
// name: community - nya-common-fo1 "GetEngineSpeed", re-checked: takes an rpm and interpolates the torque curve, so the name is doubtful
float Engine::GetEngineSpeed(float rpm)
{
	int last = m_numTorquePoints - 1;
	int i;
	for (i = 0; i < last - 1; i++)
	{
		if (m_torqueCurve[i + 1][0] >= rpm)
			break;
	}
	if (i == 0)
	{
		float t = rpm / m_torqueCurve[1][0];
		return t * (m_torqueCurve[1][1] - m_torqueCurve[0][1]) + m_torqueCurve[0][1];
	}
	if (i >= last - 1)
	{
		float t = (rpm - m_torqueCurve[last - 1][0]) / (m_torqueCurve[last][0] - m_torqueCurve[last - 1][0]);
		return t * (m_torqueCurve[last][1] - m_torqueCurve[last - 1][1]) + m_torqueCurve[last - 1][1];
	}
	float t = (rpm - m_torqueCurve[i][0]) / (m_torqueCurve[i + 1][0] - m_torqueCurve[i][0]);
	CurveTime time;
	time.m_time = t;
	time.m_square = t * t;
	time.m_cube = time.m_square * t;
	return CatmullRom(m_torqueCurve[i - 1][1], m_torqueCurve[i][1], m_torqueCurve[i + 1][1], m_torqueCurve[i + 2][1], time);
}

// FUNCTION: FLATOUT 0x00431e80
// name: inferred - slot 2 of every drivetrain vtable, writes the torque at +0x34
void Engine::CalculateTorque()
{
	m_torque = GetEngineSpeed(m_rpm) * (1.0f - (1.0f - m_health) * 0.1f) * m_torqueMax * m_unkFC
		- (1.0f - m_unkFC) * m_friction * m_rpm;
}

// FUNCTION: FLATOUT 0x00431ed0
// name: community - nya-common-fo1 slot 4 "Process(float)", re-checked: integrates the angular velocity
void Engine::Process(float time)
{
	m_angularVelocity += m_angularAcceleration * time;
	m_rpm = m_angularVelocity * 9.5492964f;
	if (m_rpm < m_zeroPowerRpm)
	{
		m_rpm = m_zeroPowerRpm;
		m_angularVelocity = m_rpm * 0.10471976f;
	}
}
