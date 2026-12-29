// Runs a race without a player and records it, to compare the simulation with a recording of the original (see tools/trace).
// It gives the game a clock that advances by a fixed time per frame, starts the race with the game's own scripts, holds the
// keys of an input script and writes the state of all cars and a hash of all active bodies before every step of the physics.
//
// With FO_PICTURE=1 there is a picture, and FO_SHOTS="100 500" saves it as FO_SHOTNAME + number + ".bmp" at these frames (counted from
// the first step of the race, before it from the start with a minus).
//
// FO_RACES=N drives N whole races from the start to the results and back to the menu instead of the input script: it holds the keys that
// lead the car along the line of the computer drivers, presses Enter in the menus of the race and writes down their states and the memory in use.
// FO_SCRIPT runs again for every race. FO_WATCH=N shows N pictures of each replay instead of leaving it at once.
//
// FO_DRIVE=1 is for a game with picture, sound and menus as usual, as network games are: it only drives the car in the race and writes down
// the states of its menu.
//
// FO_KEYS presses keys at certain times in such a game, see PressKeys.
// FO_SCRIPT, FO_INPUT, FO_TRACE, FO_WHEELS, FO_STEPS and FO_FRAMETIME have the same meaning as for tools/trace/trace.cpp.
#ifdef __PSP__
#include <malloc.h>
#include <pspge.h>
#include <pspthreadman.h>
#include "../psp/sleep.h"
#include "../psp/songfile.h"
#include "tempfile.h"
unsigned int GetSmallBlocksInUse();		// see SmallBlocks.cpp
#endif
#include <unistd.h>
#include "Application.h"
#include "Controller.h"
#include "DriverList.h"
#include "Game.h"
#include "IngameMenu.h"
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
static FILE *s_wheels;
static int s_races;		// still to drive, with FO_RACES
static std::string s_raceScript;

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
	if (const char *text = getenv("FO_RACES"))
	{
		s_races = atoi(text);
		s_raceScript = s_script;
	}
	if (const char *name = getenv("FO_TRACE"))
		s_out = fopen(name, "wb");
	if (const char *name = getenv("FO_WHEELS"))
		s_wheels = fopen(name, "wb");
	const std::string lines = ReadAll("FO_INPUT");
	for (size_t start = 0, end; start < lines.size(); start = end + 1)
	{
		end = std::min(lines.find('\n', start), lines.size());
		const std::string line = lines.substr(start, end - start);
		Input input = { 0, { 0, 0 } };
		if (sscanf(line.c_str(), "%u", &input.m_frame) != 1)
			continue;
		int count = 0;
		for (size_t i = 0; i < line.size() && count < 2; i++)
		{
			char c = line[i];
			int key = c == 'U' ? VK_UP : c == 'D' ? VK_DOWN : c == 'L' ? VK_LEFT : c == 'R' ? VK_RIGHT : c == 'E' ? VK_RETURN : c == 'N' ? VK_CONTROL : c == 'H' ? VK_SPACE : strchr("wasd", c) ? c - 'a' + 'A' : 0;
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
	if (s_wheels)
		fclose(s_wheels);
	fprintf(stderr, "replay: %u steps, %u frames\n", s_step, s_frame);
#ifdef __PSP__
	// PSPLink stops all threads wherever they are and starts the system again. Twice it did not come back, so nothing may still read, play or draw then
	const bool hasRead = EndSongReads() & EndFileWrites();
	CloseSoundDevice();
	for (int i = 0; i < 100 && sceGeDrawSync(1) > 0; i++)
		sceKernelDelayThread(2000);
	const int drawing = sceGeDrawSync(1);
	if (drawing <= 0)
		GiveBackExtraMemory();
	fprintf(stderr, "leaving: song %s, chip %d\n", hasRead ? "quiet" : "STILL READS", drawing);
	fflush(stderr);
	sceKernelDelayThread(200000);
#endif
	_exit(code);
}

// Of the process, 0 where the system has no such file
static long GetMemoryInUse()
{
#ifdef _WIN32
	return 0;
#elif defined(__PSP__)
	return mallinfo().uordblks + GetSmallBlocksInUse();
#else
	long pages = 0, resident = 0;
	if (FILE *file = fopen("/proc/self/statm", "r"))
	{
		if (fscanf(file, "%ld %ld", &pages, &resident) != 2)
			resident = 0;
		fclose(file);
	}
	return resident * sysconf(_SC_PAGESIZE);
#endif
}

static const int MAX_KEYS = 4;	// two for each player

static void HoldKeys(const unsigned char (&wanted)[MAX_KEYS])
{
	static unsigned char held[MAX_KEYS];
	for (int k = 0; k < MAX_KEYS; k++)
	{
		if (held[k] && !memchr(wanted, held[k], MAX_KEYS))
			SendKey(held[k], false);
	}
	for (int j = 0; j < MAX_KEYS; j++)
	{
		if (wanted[j] && !memchr(held, wanted[j], MAX_KEYS))
			SendKey(wanted[j], true);
	}
	memcpy(held, wanted, MAX_KEYS);
}

static void HoldInput(unsigned int frame)
{
	unsigned char wanted[MAX_KEYS] = { 0, 0, 0, 0 };
	for (size_t i = 0; i < s_input.size() && s_input[i].m_frame <= frame; i++)
		memcpy(wanted, s_input[i].m_keys, 2);
	HoldKeys(wanted);
}

// The two keys that lead the car of a player along the line of the computer drivers
static void ChooseDriverKeys(int number, unsigned char *keys)
{
	static int restFramesOf[2];
	int &restFrames = restFramesOf[number];
	const Player *player = g_race->GetLocalPlayer(number);
	const AILine *line = g_driverList->m_raceLine;
	const RigidBody &body = player->m_car->m_body;
	const float (*matrix)[4] = body.m_matrix.m;
	float speed = sqrtf(body.m_speed.x * body.m_speed.x + body.m_speed.z * body.m_speed.z);
	keys[0] = VK_UP;
	if (g_game->m_eventType == EVENTTYPE_STUNT)
	{
		// Down the ramp, and the driver flies when the key for the nitro is let go
		if (g_race->m_unk1E24C > 6000 && g_race->m_unk1E24C < 7500)
			keys[1] = VK_CONTROL;
		return;
	}
	if (!line || !line->m_numPoints)
		return;
	restFrames = speed < 1.5f && g_race->m_unk1E24C > 3000 ? restFrames + 1 : 0;
	if (restFrames > 80)
	{
		keys[0] = 'R';		// back to the track
		restFrames = 0;
		return;
	}
	// The nearest place on the line, its points are up to 50 m apart
	int segment = 0;
	float part = 0.0f, least = 1e30f;
	for (int i = 0; i < line->m_numPoints; i++)
	{
		const Vector3 &from = line->GetPoint(i), &to = line->GetPoint(i + 1);
		float x = to.x - from.x, z = to.z - from.z, length = x * x + z * z;
		float t = length > 0.0f ? ((matrix[3][0] - from.x) * x + (matrix[3][2] - from.z) * z) / length : 0.0f;
		t = max(0.0f, min(1.0f, t));
		x = from.x + x * t - matrix[3][0];
		z = from.z + z * t - matrix[3][2];
		if (x * x + z * z < least)
		{
			least = x * x + z * z;
			segment = i;
			part = t;
		}
	}
	// How far the line is to the side at some distances ahead, 1 for a right angle and more
	float sides[3];
	for (int k = 0; k < 3; k++)
	{
		float left = k == 0 ? 6.0f + speed * 0.45f : speed * (k == 1 ? 1.0f : 1.8f) + 8.0f, x = 0.0f, z = 0.0f, t = part;
		for (int i = segment; ; i++, t = 0.0f)
		{
			const Vector3 &from = line->GetPoint(i), &to = line->GetPoint(i + 1);
			x = to.x - from.x;
			z = to.z - from.z;
			float length = sqrtf(x * x + z * z), rest = length * (1.0f - t);
			if (left <= rest)
			{
				t += left / length;
				x = from.x + x * t - matrix[3][0];
				z = from.z + z * t - matrix[3][2];
				break;
			}
			left -= rest;
		}
		sides[k] = (x * matrix[0][0] + z * matrix[0][2]) / sqrtf(x * x + z * z + 0.01f);
		if (x * matrix[2][0] + z * matrix[2][2] < 0.0f)
			sides[k] = sides[k] > 0.0f ? 1.5f : -1.5f;
	}
	// The keys move the steering bit by bit. Turning already counts against it, or the car swings from side to side
	float steering = sides[0] * 2.2f - body.m_unk120.y * 0.25f;
	steering = max(-1.0f, min(1.0f, steering));
	if (fabsf(steering - player->m_steering) > 0.08f)
		keys[1] = steering > player->m_steering ? VK_RIGHT : VK_LEFT;
	float bend = max(fabsf(sides[0]), max(fabsf(sides[1]), fabsf(sides[2])));
	float wanted = 48.0f - 38.0f * min(bend * 1.2f, 1.0f);
	if (speed > wanted + 3.0f)
		keys[0] = VK_DOWN;
	else if (speed > wanted)
		keys[0] = 0;
}

static void ChooseDriverKeys(unsigned char (&keys)[MAX_KEYS])
{
	ChooseDriverKeys(0, keys);
	if (g_race->GetNumLocalPlayers() < 2)
		return;
	ChooseDriverKeys(1, keys + 2);
	for (int i = 2; i < 4; i++)		// the second player of a divided keyboard, see SplitScreen.cpp
		keys[i] = keys[i] == VK_UP ? 'W' : keys[i] == VK_DOWN ? 'S' : keys[i] == VK_LEFT ? 'A' : keys[i] == VK_RIGHT ? 'D' : keys[i] == 'R' ? 'T' : 0;
}

static void DriveRaces()
{
	static int lastState = -1, frames;
	static bool wasRace;
	unsigned char keys[MAX_KEYS] = { 0, 0, 0, 0 };
	bool isRace = !g_game->m_gui && g_race && s_script.empty() && g_game->m_raceLoop.m_menu;
	if (isRace)
	{
		int state = g_game->m_raceLoop.m_menu->m_state;
		if (state != lastState)
			fprintf(stderr, "replay: step %u, time %d, menu %d, lap %d\n", s_step, g_race->m_unk1E24C, state, g_race->GetLocalPlayer(0)->m_unk448);
		frames = state == lastState ? frames + 1 : 0;
		lastState = state;
		static const int watched = getenv("FO_WATCH") ? atoi(getenv("FO_WATCH")) : 0;
		static bool hasWatched;
		hasWatched = (hasWatched || state == INGAMEMENU_REPLAY) && state != INGAMEMENU_COUNTDOWN;
		if (state == INGAMEMENU_NONE)
			ChooseDriverKeys(keys);
		else if (state == INGAMEMENU_REPLAY && frames < watched)
			keys[0] = 0;
		else if (state == INGAMEMENU_STUNT_FINISH && watched && !hasWatched && frames >= 6 && frames <= 8)
			keys[0] = VK_DOWN;		// to the replay
		else if (frames % 20 > 16)
			keys[0] = VK_RETURN;
		else if ((state == INGAMEMENU_AFTER_SAVE || state == INGAMEMENU_REPLAY_QUIT) && frames >= 6 && frames <= 8)
			keys[0] = VK_DOWN;		// from "restart" or "no" to the line below
		wasRace = true;
	}
	else if (g_game->m_gui && wasRace)
	{
		wasRace = false;
		fprintf(stderr, "replay: race over, step %u, %ld KB in use\n", s_step, GetMemoryInUse() / 1024);
		if (--s_races <= 0)
			Stop(0);
		s_script = s_raceScript;
	}
	HoldKeys(keys);
}

// Presses the keys of FO_KEYS: pairs of seconds and a code of Windows, such as "6 0D 8.5 0D"
static void PressKeys()
{
	static const char *keys = getenv("FO_KEYS") ? getenv("FO_KEYS") : "";
	static const unsigned int start = GetClock();
	static double next = -1.0;
	static int key, held;
	double now = (GetClock() - start) * 0.001;
	if (held && now > next + 0.1)
	{
		SendKey(held, false);
		held = 0;
		next = -1.0;
	}
	if (next < 0.0)
	{
		int length = 0;
		if (sscanf(keys, "%lf %x%n", &next, (unsigned int *)&key, &length) == 2)
			keys += length;
		else
			next = 1e9;
	}
	if (!held && now >= next)
	{
		held = key;
		SendKey(key, true);
	}
}

static void DriveLive()
{
	static int lastState = -1;
	static bool holding;
	unsigned char keys[MAX_KEYS] = { 0, 0, 0, 0 };
	bool isRace = !g_game->m_gui && g_race && g_game->m_raceLoop.m_menu;
	int state = isRace ? g_game->m_raceLoop.m_menu->m_state : -1;
	if (state != lastState)
	{
		if (isRace)
			fprintf(stderr, "drive: time %d, menu %d, lap %d\n", g_race->m_unk1E24C, state, g_race->GetLocalPlayer(0)->m_unk448);
		else
			fprintf(stderr, "drive: race over\n");
		lastState = state;
	}
	bool drive = isRace && state == INGAMEMENU_NONE;
	if (drive)
		ChooseDriverKeys(keys);
	if (drive || holding)
		HoldKeys(keys);
	holding = drive;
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
		const char *numbers = getenv("FO_SHOTS") ? getenv("FO_SHOTS") : "";
		for (int frame, length; sscanf(numbers, "%d%n", &frame, &length) == 1; numbers += length)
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
	if (!s_replay)
	{
		static bool drive = getenv("FO_DRIVE") != NULL;
		PressKeys();
		if (drive && g_game)
			DriveLive();
		return;
	}
	if (GetCurrentThreadId() != s_mainThread)
		return;
	SavePictures();
	s_frame++;
	s_time += s_frameTime;
	RunScript();
	if (!s_raceScript.empty())
		DriveRaces();
	else if (s_step)
		HoldInput(s_frame - s_firstFrame);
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

// With FLATOUT_STATS: how long a step takes, and what else a picture needs. In milliseconds of the machine, not of the replay
#ifdef __PSP__
extern unsigned int g_longestRead;		// port/psp/TempFile.cpp
#endif
static void MeasureSteps()
{
	static const bool isWanted = getenv("FLATOUT_STATS") != NULL;
	static unsigned long long last;
	static unsigned int lastFrame, numSteps, numFrames;
	static double inSteps, inFrames;
	static unsigned long long longestStep, longestFrame;
	if (!isWanted)
		return;
	unsigned long long now = GetMachineClock();
	if (last && s_frame == lastFrame)
	{
		inSteps += now - last;
		if (now - last > longestStep)
			longestStep = now - last;
		numSteps++;
	}
	else if (last && s_frame > s_firstFrame + 1)		// not the first picture, which is still drawn behind the loading screen
	{
		inFrames += now - last;
		if (now - last > longestFrame)
			longestFrame = now - last;
		numFrames++;
	}
	if (numSteps >= 50 && numFrames)
	{
		double step = inSteps / numSteps;
		fprintf(stderr, "replay: step %u, %.2f ms for a step, %.2f ms for the rest of a picture, %ld KB in use\n", s_step, step * 0.001, (inFrames / numFrames - step) * 0.001,
			GetMemoryInUse() / 1024);
		fprintf(stderr, "replay: longest step %.1f, picture %.1f", longestStep * 0.001, longestFrame * 0.001);
#ifdef __PSP__
		fprintf(stderr, ", read %.1f", g_longestRead * 0.001);
		g_longestRead = 0;
#endif
		fprintf(stderr, " ms\n");
		longestStep = longestFrame = 0;
		inSteps = inFrames = 0.0;
		numSteps = numFrames = 0;
	}
	lastFrame = s_frame;
	last = GetMachineClock();
}

// The same as PutWheels in tools/trace/trace.cpp
static void WriteWheels(Player **player, unsigned int count)
{
	unsigned int header[2] = { s_step, count };
	fwrite(header, sizeof(header), 1, s_wheels);
	for (unsigned int i = 0; i < count; i++)
	{
		const Car *car = player[i]->m_car;
		for (int w = 0; w < 4; w++)
		{
			const CarWheel &wheel = car->m_wheels[w];
			for (int row = 0; row < 4; row++)
				fwrite(wheel.m_matrix.m[row], 12, 1, s_wheels);
			fwrite(&wheel.m_angle, 4, 1, s_wheels);
			fwrite(&wheel.m_angularVelocity, 4, 1, s_wheels);
			fwrite(&wheel.m_unk170, 4, 1, s_wheels);
			fwrite(&wheel.m_unk180, 4, 1, s_wheels);
			fwrite(&wheel.m_unk194, 12, 1, s_wheels);
			fwrite(&car->m_wheelSuspension[w].m_length, 4, 1, s_wheels);
			fwrite(&car->m_wheelSuspension[w].m_springSpeed, 4, 1, s_wheels);
		}
	}
}

#ifdef __PSP__
int PortGetStep()
{
	static const int step = getenv("FLATOUT_STEP") ? atoi(getenv("FLATOUT_STEP")) : 20;
	return step;
}
#endif
void PortBeforeStep()
{
	if (!s_replay)
		return;
	MeasureSteps();
	const LinkedList<RigidBody *> &active = g_race->m_world.m_activeBodies;
	unsigned int header[8] = { s_step, (unsigned int)g_race->m_unk1E24C, s_frame, 0, 2166136261u, 0, 0, PortRandState() };
	unsigned int left = g_randomLeft;
	header[3] = 2166136261u;
	const bool isRecorded = s_out || s_step == 0;		// without a file only the time is measured, and this takes a PSP 0.2 ms a step
	for (int i = 0; isRecorded && i < RANDOM_N; i++)
	{
		unsigned int value = g_randomState[i];
		header[3] = Hash(header[3], &value, 4);
	}
	header[3] = Hash(header[3], &left, 4);
	for (const ListNode<RigidBody *> *node = active.m_next; isRecorded && node != &active; node = node->m_next)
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
	if (s_wheels)
		WriteWheels(player, header[6]);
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
