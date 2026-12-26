// Runs a race without a player and records it, to compare the simulation with a recording of the original (see tools/trace).
// It gives the game a clock that advances by a fixed time per frame, starts the race with the game's own scripts, holds the
// keys of an input script and writes the state of all cars and a hash of all active bodies before every step of the physics.
//
// With FO_PICTURE=1 there is a picture, and FO_SHOTS="100 500" saves it as FO_SHOTNAME + number + ".bmp" at these frames (counted from
// the first step of the race, before it from the start with a minus).
//
// FO_SCRIPT, FO_INPUT, FO_TRACE, FO_STEPS and FO_FRAMETIME have the same meaning as for tools/trace/trace.cpp.
#include <unistd.h>
#include "Application.h"
#include "Controller.h"
#include "Player.h"
#include "Race.h"
#include "Random.h"
#include "RenderDevice.h"
#include "ScriptHost.h"
#include "../src/Port.h"

extern "C" unsigned int PortRandState();

static bool s_replay;
static unsigned int s_time = REPLAY_START, s_frameTime = 10, s_maxSteps = 6000, s_frame, s_step, s_firstFrame;
static DWORD s_mainThread;
static std::string s_script;
static FILE *s_out;

// a row holds until the next one
struct Input { unsigned int m_frame; unsigned char m_keys[2]; };
static std::vector<Input> s_input;

static std::string ReadAll(const char *variable)
{
	std::string text;
	const char *name = getenv(variable);
	FILE *file = name ? fopen(name, "rb") : NULL;
	if (name && !file)
		fprintf(stderr, "replay: cannot read %s\n", name);
	if (file)
	{
		char buffer[4096];
		while (size_t size = fread(buffer, 1, sizeof(buffer), file))
			text.append(buffer, size);
		fclose(file);
	}
	return text;
}

bool IsReplay() { return s_replay; }

unsigned int GetClock()
{
	if (s_replay)
		return s_time;
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000u + now.tv_nsec / 1000000;
}

long long GetTimeOfDay()
{
	if (s_replay)
		return 1104537826;	// the time that tools/trace gives the original
	timespec now;
	clock_gettime(CLOCK_REALTIME, &now);
	return now.tv_sec;
}

void SleepClock(unsigned int milliseconds)
{
	if (s_replay && GetCurrentThreadId() == s_mainThread)
	{
		s_time += milliseconds;
		milliseconds = 0;
	}
	usleep(milliseconds * 1000);
}

void StartReplay()
{
	s_script = ReadAll("FO_SCRIPT");
	if (s_script.empty())
		return;
	s_replay = true;
	s_mainThread = GetCurrentThreadId();
	if (const char *text = getenv("FO_FRAMETIME"))
		s_frameTime = atoi(text);
	if (const char *text = getenv("FO_STEPS"))
		s_maxSteps = atoi(text);
	if (const char *name = getenv("FO_TRACE"))
		s_out = fopen(name, "wb");
	std::istringstream lines(ReadAll("FO_INPUT"));
	std::string line;
	while (std::getline(lines, line))
	{
		Input input = { 0, { 0, 0 } };
		if (sscanf(line.c_str(), "%u", &input.m_frame) != 1)
			continue;
		int count = 0;
		for (size_t i = 0; i < line.size() && count < 2; i++)
		{
			char c = line[i];
			int key = c == 'U' ? VK_UP : c == 'D' ? VK_DOWN : c == 'L' ? VK_LEFT : c == 'R' ? VK_RIGHT : c == 'E' ? VK_RETURN : c == 'N' ? VK_CONTROL : c == 'H' ? VK_SPACE : 0;
			if (key)
				input.m_keys[count++] = key;
		}
		s_input.push_back(input);
	}
}

static void Stop(int code)
{
	if (s_out)
		fclose(s_out);
	fprintf(stderr, "replay: %u steps, %u frames\n", s_step, s_frame);
	_exit(code);
}

static void HoldKeys(unsigned int frame)
{
	static unsigned char held[2];
	unsigned char wanted[2] = { 0, 0 };
	for (size_t i = 0; i < s_input.size() && s_input[i].m_frame <= frame; i++)
		memcpy(wanted, s_input[i].m_keys, 2);
	for (int k = 0; k < 2; k++)
	{
		if (held[k] && held[k] != wanted[0] && held[k] != wanted[1])
			SendKey(held[k], false);
	}
	for (int j = 0; j < 2; j++)
	{
		if (wanted[j] && wanted[j] != held[0] && wanted[j] != held[1])
			SendKey(wanted[j], true);
	}
	memcpy(held, wanted, 2);
}

static void RunScript()
{
	if (s_script.empty() || !g_scriptHost || !g_scriptHost->m_lua || !g_scriptHost->m_lua->m_state)
		return;
	lua_State *L = g_scriptHost->m_lua->m_state;
	// The game seeds from the time of day and draws in the menu. The race must not depend on either.
	srand(1);
	SeedRandom(1);
	int failed = luaL_loadbuffer(L, s_script.data(), s_script.size(), "trace");
	if (!failed)
		failed = lua_pcall(L, 0, 1, 0);
	const char *text = lua_tostring(L, -1);
	if (failed || (text && text[0] != 'w'))
	{
		fprintf(stderr, "replay: %s\n", text ? text : "(no text)");
		s_script.clear();
		if (failed)
			Stop(1);
	}
	lua_settop(L, -2);
}

static void SavePictures()
{
	static std::vector<int> frames;
	static bool read;
	if (!read)
	{
		read = true;
		std::istringstream numbers(getenv("FO_SHOTS") ? getenv("FO_SHOTS") : "");
		for (int frame; numbers >> frame;)
			frames.push_back(frame);
	}
	int now = s_step ? (int)(s_frame - s_firstFrame) : -(int)s_frame;
	if (std::find(frames.begin(), frames.end(), now) == frames.end() || !g_renderDevice)
		return;
	char name[512];
	const char *start = getenv("FO_SHOTNAME");
	snprintf(name, sizeof(name), "%s%d.bmp", start ? start : "shot", now);
	g_renderDevice->SaveScreen(name);
	fprintf(stderr, "replay: picture %d, timer %u ms\n", now, g_application->m_timer.m_time);
}

void ReplayFrame()
{
	if (!s_replay || GetCurrentThreadId() != s_mainThread)
		return;
	SavePictures();
	s_frame++;
	s_time += s_frameTime;
	RunScript();
	if (s_step)
		HoldKeys(s_frame - s_firstFrame);
}

static unsigned int Hash(unsigned int hash, const void *data, size_t size)
{
	const unsigned char *p = (const unsigned char *)data;
	while (size--)
		hash = (hash ^ *p++) * 16777619u;
	return hash;
}

// FO_ORDER is what tools/trace/trace.cpp has written for the original: the address of the shape at every call of AddShape
void PortOrderShape(CollisionShape *shape)
{
	static std::string order = s_replay ? ReadAll("FO_ORDER") : std::string();
	static size_t place;
	if (order.empty())
		return;
	if (place + 4 > order.size())
	{
		fprintf(stderr, "replay: more shapes than in FO_ORDER, step %u\n", s_step);
		order.clear();
		return;
	}
	memcpy(&shape->m_body->m_order, order.data() + place, 4);
	place += 4;
}

void PortBeforeStep()
{
	if (!s_replay)
		return;
	const LinkedList<RigidBody *> &active = g_race->m_world.m_activeBodies;
	unsigned int header[8] = { s_step, (unsigned int)g_race->m_unk1E24C, s_frame, 0, 2166136261u, 0, 0, PortRandState() };
	unsigned int left = g_randomLeft;
	header[3] = 2166136261u;
	for (int i = 0; i < RANDOM_N; i++)
	{
		unsigned int value = g_randomState[i];
		header[3] = Hash(header[3], &value, 4);
	}
	header[3] = Hash(header[3], &left, 4);
	for (const ListNode<RigidBody *> *node = active.m_next; node != &active; node = node->m_next)
	{
		const RigidBody *body = node->m_item;
		header[4] = Hash(header[4], &body->m_matrix, 64);
		header[4] = Hash(header[4], &body->m_rotation, 16);
		header[4] = Hash(header[4], &body->m_speed, 12);
		header[4] = Hash(header[4], &body->m_unk120, 12);
		header[5]++;
	}
	Player **player = g_race->m_players.Begin(), **last = g_race->m_players.End();
	header[6] = last - player;
	if (s_out)
	{
		fwrite(header, sizeof(header), 1, s_out);
		for (; player != last; player++)
		{
			const RigidBody &body = (*player)->m_car->m_body;
			fwrite(&body.m_matrix, 64, 1, s_out);
			fwrite(&body.m_rotation, 16, 1, s_out);
			fwrite(&body.m_speed, 12, 1, s_out);
			fwrite(&body.m_unk120, 12, 1, s_out);
		}
	}
	if (s_step == 0)
	{
		s_firstFrame = s_frame;
		fprintf(stderr, "replay: first step, %u cars, %u active bodies\n", header[6], header[5]);
	}
	if (++s_step == s_maxSteps)
		Stop(0);
}
