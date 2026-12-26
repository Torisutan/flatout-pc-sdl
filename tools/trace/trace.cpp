// Records the simulation of the original flatout.exe v1.1, to compare the port with it.
//
// Built as dinput8.dll and put next to the exe, which is not changed on disk. It
// - gives the game a clock that advances by a fixed time per frame, so that two runs are equal,
// - starts a race with the game's own scripts and holds the keys of a small input script,
// - writes the state of all cars and a hash of all active bodies before every step of the physics.
// No C runtime and no floating point in here: the FPU of the game must stay as it is.
#include <windows.h>

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned __int64 u64;

extern "C" void *memset(void *p, int c, unsigned n) { u8 *d = (u8 *)p; while (n--) *d++ = (u8)c; return p; }
extern "C" void *memcpy(void *p, const void *s, unsigned n) { u8 *d = (u8 *)p; const u8 *q = (const u8 *)s; while (n--) *d++ = *q++; return p; }

// Addresses of v1.1, from the decompilation
#define AT(type, address) (*(type *)(address))
static const u32 CALL_STEP = 0x44bfbc, STEP = 0x4b3e20;		// Race::Simulate calls PhysicsWorld::Step(this, 0.01f)
#define g_race AT(u8 *, 0x68b7c0)
#define g_scriptHost AT(u8 *, 0x6c5224)
typedef int (__cdecl *LoadBuffer)(void *L, const char *text, u32 size, const char *name);
typedef int (__cdecl *PCall)(void *L, int arguments, int results, int handler);
typedef const char *(__cdecl *ToString)(void *L, int index);
typedef void (__cdecl *SetTop)(void *L, int index);
static const LoadBuffer luaL_loadbuffer = (LoadBuffer)0x50fb40;
static const PCall lua_pcall = (PCall)0x50ecc0;
static const ToString lua_tostring = (ToString)0x50e4d0;
static const HOOKPROC KeyboardHook = (HOOKPROC)0x4fb170;
static const SetTop lua_settop = (SetTop)0x50e090;

static HANDLE g_out, g_log;
static u32 g_mainThread, g_frameTime = 10, g_maxSteps = 6000;
static volatile u32 g_virtualTime = 1000000;		// milliseconds, the only clock the game sees
static u32 g_frame, g_step, g_firstFrame;
static char g_script[16384];
static u32 g_scriptSize;

// frame since the first step of the physics and up to two keys (virtual key codes), ordered; a row holds until the next one
struct Input { u32 frame; u8 a, b; };
static Input g_input[256];
static u32 g_numInputs;

static void Log(const char *format, ...)
{
	char text[1024];
	va_list list;
	__builtin_va_start(list, format);	// not the macro of Visual C++ 7.1, which clang breaks
	int length = wvsprintfA(text, format, list);
	__builtin_va_end(list);
	DWORD done;
	WriteFile(g_log, text, length, &done, NULL);
}

static u32 ReadSetting(const char *name, u32 value)
{
	char text[32];
	if (!GetEnvironmentVariableA(name, text, sizeof(text)))
		return value;
	value = 0;
	for (const char *p = text; *p >= '0' && *p <= '9'; p++)
		value = value * 10 + *p - '0';
	return value;
}

static u32 Hash(u32 hash, const void *data, u32 size)
{
	const u8 *p = (const u8 *)data;
	while (size--)
		hash = (hash ^ *p++) * 16777619u;
	return hash;
}

static u8 g_buffer[1 << 16];
static u32 g_used;
static void Flush() { DWORD done; WriteFile(g_out, g_buffer, g_used, &done, NULL); g_used = 0; }
static void Put(const void *data, u32 size)
{
	if (g_used + size > sizeof(g_buffer))
		Flush();
	memcpy(g_buffer + g_used, data, size);
	g_used += size;
}

// Keys go through the keyboard hook of the game, which Windows calls for those of a player. Wine does not call it for posted messages.
static void HoldKeys(u32 frame)
{
	static u8 held[2];
	Input now = { 0, 0, 0 };
	for (u32 i = 0; i < g_numInputs && g_input[i].frame <= frame; i++)
		now = g_input[i];
	u8 wanted[2] = { now.a, now.b };
	for (int k = 0; k < 2; k++)
	{
		if (held[k] && held[k] != wanted[0] && held[k] != wanted[1])
			KeyboardHook(HC_ACTION, held[k], 0xC0000001 | MapVirtualKeyA(held[k], 0) << 16);
	}
	for (int j = 0; j < 2; j++)
	{
		if (wanted[j] && wanted[j] != held[0] && wanted[j] != held[1])
			KeyboardHook(HC_ACTION, wanted[j], 1 | MapVirtualKeyA(wanted[j], 0) << 16);
	}
	held[0] = wanted[0];
	held[1] = wanted[1];
}

static u32 ReadAll(const char *variable, char *buffer, u32 size)
{
	char path[MAX_PATH];
	DWORD done = 0;
	if (!GetEnvironmentVariableA(variable, path, sizeof(path)))
		return 0;
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE || !ReadFile(file, buffer, size, &done, NULL))
		Log("cannot read %s, error %u\r\n", path, GetLastError());
	CloseHandle(file);
	return done;
}

// FO_PROBE names a file with one call per line: address, first and second argument, all hexadecimal. An argument is a number, $n for the
// result of line n (from 0) or @x for what stands at address x, @$n+x for what stands x behind the address
// that line n gave. Address 0 only gives the
// first argument. The results go to the log, then the game ends. The calls are made in the menu, or with
// FO_PROBE_RACE=1 before the first step of the race.
static u32 ProbeValue(const char *&p, const u32 *results)
{
	while (*p == ' ')
		p++;
	bool read = *p == '@';
	if (read)
		p++;
	bool result = *p == '$';
	if (result)
		p++;
	u32 value = 0;
	for (;; p++)
	{
		if (*p >= '0' && *p <= '9')
			value = value * 16 + *p - '0';
		else if (*p >= 'a' && *p <= 'f')
			value = value * 16 + *p - 'a' + 10;
		else
			break;
	}
	if (result)
		value = results[value];
	if (*p == '+')
		value += ProbeValue(++p, results);
	return read ? AT(u32, value) : value;
}

static void Probe()
{
	static char text[16384];
	static u32 results[1024];
	u32 size = ReadAll("FO_PROBE", text, sizeof(text) - 1), line = 0;
	if (!size)
		return;
	for (const char *p = text; *p && line < 1024; line++)
	{
		u32 address = ProbeValue(p, results), a = ProbeValue(p, results), b = ProbeValue(p, results);
		results[line] = address ? ((u32 (__cdecl *)(u32, u32))address)(a, b) : a;
		Log("probe %x %x %x = %x\r\n", address, a, b, results[line]);
		while (*p && *p != '\n')
			p++;
		if (*p)
			p++;
	}
	TerminateProcess(GetCurrentProcess(), 0);
}

// Record: step, race time, frame, hash of the Mersenne Twister, hash and number of the active bodies, number of cars, state of rand(),
// then per car matrix (64 bytes), rotation (16), speed (12) and turning speed (12)
extern "C" void __cdecl BeforeStep(u8 *world)
{
	u32 header[8];
	header[0] = g_step;
	header[1] = AT(u32, g_race + 0x1E24C);
	header[2] = g_frame;
	header[3] = Hash(Hash(2166136261u, (void *)0x6bf370, 624 * 4), (void *)0x6948f0, 4);	// Mersenne Twister and what is left of it
	header[4] = 2166136261u;
	header[5] = 0;
	u8 *end = world + 0xDC;
	for (u8 *node = AT(u8 *, end + 4); node != end; node = AT(u8 *, node + 4))
	{
		u8 *body = AT(u8 *, node + 8);
		header[4] = Hash(header[4], body, 64);
		header[4] = Hash(header[4], body + 0xF0, 16);
		header[4] = Hash(header[4], body + 0x110, 12);
		header[4] = Hash(header[4], body + 0x120, 12);
		header[5]++;
	}
	u8 **players = AT(u8 **, g_race + 0x14), **last = AT(u8 **, g_race + 0x18);
	header[6] = last - players;
	header[7] = AT(u32, ((u8 *(__cdecl *)())0x5eee74)() + 0x14);	// rand() of the C runtime
	Put(header, sizeof(header));
	for (; players != last; players++)
	{
		u8 *body = AT(u8 *, *players + 0x2C0) + 0x150;
		Put(body, 64);
		Put(body + 0xF0, 16);
		Put(body + 0x110, 12);
		Put(body + 0x120, 12);
	}
	if (g_step == 0)
	{
		Probe();
		g_firstFrame = g_frame;
		Log("first step, %u cars, %u active bodies\r\n", header[6], header[5]);
	}
	if (++g_step == g_maxSteps)
	{
		Flush();
		Log("done, %u steps, %u frames\r\n", g_step, g_frame);
		TerminateProcess(GetCurrentProcess(), 0);
	}
}

extern "C" __declspec(naked) void StepHook()
{
	__asm
	{
		pushfd
		pushad
		mov eax, [esp + 40]
		push eax
		call BeforeStep
		add esp, 4
		popad
		popfd
		push 0x4b3e20
		ret
	}
}

static void RunScript()
{
	void *L;
	if (!g_scriptSize || !g_scriptHost || !AT(u8 *, g_scriptHost + 4) || !(L = AT(void *, AT(u8 *, g_scriptHost + 4) + 4)))
		return;
	// The game seeds from the time of day and draws in the menu. The race must not depend on either.
	((void (__cdecl *)(u32))0x5e65dd)(1);
	((void (__cdecl *)(u32))0x501a60)(1);
	int failed = luaL_loadbuffer(L, g_script, g_scriptSize, "trace");
	if (!failed)
		failed = lua_pcall(L, 0, 1, 0);
	const char *text = lua_tostring(L, -1);
	if (failed || (text && text[0] != 'w'))
	{
		if (!ReadSetting("FO_PROBE_RACE", 0))
			Probe();
		Log("script: %s\r\n", text ? text : "(no text)");
		g_scriptSize = 0;
		if (failed)
			TerminateProcess(GetCurrentProcess(), 1);
	}
	lua_settop(L, -2);
}

static BOOL WINAPI MyPeekMessage(MSG *message, HWND window, UINT first, UINT last, UINT flags)
{
	BOOL result = PeekMessageA(message, window, first, last, flags);
	if (!result && GetCurrentThreadId() == g_mainThread)
	{
		g_frame++;
		g_virtualTime += g_frameTime;
		RunScript();
		if (g_step)
			HoldKeys(g_frame - g_firstFrame);
	}
	return result;
}
static DWORD WINAPI MyTime() { return g_virtualTime; }
static DWORD WINAPI MyTickCount() { return g_virtualTime; }
// Always the same moment, 1 January 2005
static void WINAPI MySystemTime(FILETIME *time) { time->dwLowDateTime = 0x5D5F0000; time->dwHighDateTime = 0x01C4EF95; }
static BOOL WINAPI MyFrequency(LARGE_INTEGER *value) { value->QuadPart = 1000000; return TRUE; }
static BOOL WINAPI MyCounter(LARGE_INTEGER *value)
{
	value->QuadPart = (u64)MyTime() * 1000;
	return TRUE;
}
static void WINAPI MySleep(DWORD time)
{
	if (GetCurrentThreadId() == g_mainThread)
	{
		g_virtualTime += time;
		time = time > 5 ? 5 : time;
	}
	Sleep(time);
}

static BOOL CALLBACK PressOK(HWND window, LPARAM)
{
	DWORD process;
	char name[16];
	GetWindowThreadProcessId(window, &process);
	if (process == GetCurrentProcessId() && GetClassNameA(window, name, sizeof(name)) && !lstrcmpA(name, "#32770") && IsWindowVisible(window))
	{
		Log("dialog confirmed\r\n");
		PostMessageA(window, WM_COMMAND, IDOK, 0);
	}
	return TRUE;
}
static DWORD WINAPI DialogThread(void *)
{
	for (;;)
	{
		Sleep(1500);
		EnumWindows(PressOK, 0);
	}
}

static void Patch(u32 address, u32 value)
{
	DWORD old;
	VirtualProtect((void *)address, 4, PAGE_EXECUTE_READWRITE, &old);
	AT(u32, address) = value;
	VirtualProtect((void *)address, 4, old, &old);
}

static void ReadInput()
{
	static char text[8192];
	u32 size = ReadAll("FO_INPUT", text, sizeof(text) - 1);
	u32 step = 0;
	bool hasStep = false;
	Input row = { 0, 0, 0 };
	for (u32 i = 0; i <= size; i++)
	{
		char c = i < size ? text[i] : '\n';
		u8 key = c == 'U' ? VK_UP : c == 'D' ? VK_DOWN : c == 'L' ? VK_LEFT : c == 'R' ? VK_RIGHT : c == 'E' ? VK_RETURN : 0;
		if (c >= '0' && c <= '9')
		{
			step = step * 10 + c - '0';
			hasStep = true;
		}
		else if (key)
			(row.a ? row.b : row.a) = key;
		else if (c == '\n')
		{
			row.frame = step;
			if (hasStep && g_numInputs < 256)
				g_input[g_numInputs++] = row;
			row.a = row.b = 0;
			step = 0;
			hasStep = false;
		}
	}
}

typedef HRESULT (WINAPI *CreateInput)(HINSTANCE, DWORD, REFIID, void **, void *);
extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE instance, DWORD version, REFIID id, void **out, void *outer)
{
	HMODULE library = LoadLibraryA("C:\\windows\\system32\\dinput8.dll");
	CreateInput create = library ? (CreateInput)GetProcAddress(library, "DirectInput8Create") : NULL;
	if (!create || (void *)create == (void *)DirectInput8Create)
		return E_FAIL;
	return create(instance, version, id, out, outer);
}

extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void *)
{
	if (reason != DLL_PROCESS_ATTACH)
		return TRUE;
	char path[MAX_PATH] = "trace.log";
	GetEnvironmentVariableA("FO_LOG", path, sizeof(path));
	g_log = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	lstrcpyA(path, "trace.bin");
	GetEnvironmentVariableA("FO_TRACE", path, sizeof(path));
	g_mainThread = GetCurrentThreadId();
	if (AT(u8, CALL_STEP) != 0xE8 || AT(u32, CALL_STEP + 1) != STEP - CALL_STEP - 5)
	{
		Log("this is not flatout.exe v1.1\r\n");
		return TRUE;
	}
	g_out = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	g_frameTime = ReadSetting("FO_FRAMETIME", 10);
	g_maxSteps = ReadSetting("FO_STEPS", 6000);
	g_scriptSize = ReadAll("FO_SCRIPT", g_script, sizeof(g_script));
	ReadInput();
	Patch(CALL_STEP + 1, (u32)StepHook - CALL_STEP - 5);
	Patch(0x4a6d60, (AT(u32, 0x4a6d60) & ~0xFF) | 0xC3);	// PlayIntroVideos returns at once
	Patch(0x631238, (u32)MyPeekMessage);
	Patch(0x63131c, (u32)MyTime);
	Patch(0x63117c, (u32)MyTickCount);
	Patch(0x631184, (u32)MySystemTime);
	Patch(0x6310c4, (u32)MyCounter);
	Patch(0x6310c8, (u32)MyFrequency);
	Patch(0x6310c0, (u32)MySleep);
	CreateThread(NULL, 0, DialogThread, NULL, 0, NULL);
	Log("ready, %u bytes of script, %u rows of input\r\n", g_scriptSize, g_numInputs);
	return TRUE;
}
