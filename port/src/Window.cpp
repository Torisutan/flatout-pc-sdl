// The window, its messages and what else belongs to the desktop. Without a picture (see HasPicture) there is no real window.
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>
#include <SDL3/SDL.h>
#include <dinput.h>
#include <windows.h>
#include "../../include/JoinAddress.h"
#include "Port.h"
#include "Resources.h"
#include "Window.h"

static bool s_fullScreen = true;
static bool s_hasFocus = true, s_minimized;
static WNDCLASSA s_class;
static std::string s_className;
static std::deque<MSG> s_messages;
static HOOKPROC s_keyboardHook;
static bool s_picture = true;
static HWND s_window;	// the one with a picture

bool HasPicture() { return s_picture; }
void ChoosePicture(bool picture) { s_picture = picture; }

static bool s_waitsForScreen;

bool OpenGlWindow(HWND window)
{
	if (!window || !window->m_window)
		return false;
	window->m_context = SDL_GL_CreateContext(window->m_window);
	if (!window->m_context)
	{
		// The renderer needs nothing of 3.3 but samplers, which cards like the one of the Raspberry Pi 4 have as an extension of 3.1
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
		window->m_context = SDL_GL_CreateContext(window->m_window);
		if (window->m_context && !SDL_GL_ExtensionSupported("GL_ARB_sampler_objects"))
		{
			SDL_GL_DestroyContext(window->m_context);
			window->m_context = NULL;
		}
	}
	if (!window->m_context)
	{
		fprintf(stderr, "no OpenGL 3.3, and no 3.1 with GL_ARB_sampler_objects: %s\n", SDL_GetError());
		return false;
	}
	s_window = window;
	s_waitsForScreen = !IsReplay() && GetPortOption(OPTION_VSYNC) != 0.0f && SDL_GL_SetSwapInterval(1);
	if (!s_waitsForScreen)
		SDL_GL_SetSwapInterval(0);
	return true;
}
IDirect3DDevice9 *CreatePictureDevice(HWND window, const D3DPRESENT_PARAMETERS &parameters)
{
	if (window && window->m_followsRays)
	{
		s_window = window;
		s_waitsForScreen = !IsReplay() && GetPortOption(OPTION_VSYNC) != 0.0f;
		g_pictureDevice = CreatePathDevice(parameters, s_waitsForScreen);
	}
	else if (!window || !window->m_vulkan)
		g_pictureDevice = CreateGlDevice(window, parameters);
	else
	{
		s_window = window;
		s_waitsForScreen = SetGpuVsync(!IsReplay() && GetPortOption(OPTION_VSYNC) != 0.0f);
		g_pictureDevice = CreateGpuDevice(parameters);
	}
	return g_pictureDevice;
}
bool HasGlExtension(const char *name) { return SDL_GL_ExtensionSupported(name); }
void *FindGlFunction(const char *name) { return (void *)SDL_GL_GetProcAddress(name); }
void GetWindowPixels(int &width, int &height) { SDL_GetWindowSizeInPixels(s_window->m_window, &width, &height); }
void SwapWindow() { SDL_GL_SwapWindow(s_window->m_window); }
void WaitPrecisely(unsigned int microseconds) { SDL_DelayPrecise(microseconds * 1000ull); }
unsigned int GetScreenPeriod(bool &waits)
{
	waits = s_waitsForScreen && !(SDL_GetWindowFlags(s_window->m_window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED));
	const SDL_DisplayMode *mode = s_window ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(s_window->m_window)) : NULL;
	return mode && mode->refresh_rate > 1.0f ? (unsigned int)(1000000.0f / mode->refresh_rate) : 16667;
}

// Keys are found by their place on the keyboard, letters by what is printed on them
static int GetVirtualKey(const SDL_KeyboardEvent &event)
{
	static const struct { SDL_Scancode m_code; int m_key; } keys[] =
	{
		{ SDL_SCANCODE_RETURN, 0x0D }, { SDL_SCANCODE_ESCAPE, 0x1B }, { SDL_SCANCODE_BACKSPACE, 0x08 }, { SDL_SCANCODE_TAB, 0x09 }, { SDL_SCANCODE_SPACE, 0x20 },
		{ SDL_SCANCODE_PAGEUP, 0x21 }, { SDL_SCANCODE_PAGEDOWN, 0x22 }, { SDL_SCANCODE_END, 0x23 }, { SDL_SCANCODE_HOME, 0x24 },
		{ SDL_SCANCODE_LEFT, 0x25 }, { SDL_SCANCODE_UP, 0x26 }, { SDL_SCANCODE_RIGHT, 0x27 }, { SDL_SCANCODE_DOWN, 0x28 }, { SDL_SCANCODE_PRINTSCREEN, 0x2C },
		{ SDL_SCANCODE_INSERT, 0x2D }, { SDL_SCANCODE_DELETE, 0x2E }, { SDL_SCANCODE_PAUSE, 0x13 }, { SDL_SCANCODE_CAPSLOCK, 0x14 },
		{ SDL_SCANCODE_LSHIFT, 0x10 }, { SDL_SCANCODE_RSHIFT, 0x10 }, { SDL_SCANCODE_LCTRL, 0x11 }, { SDL_SCANCODE_RCTRL, 0x11 }, { SDL_SCANCODE_LALT, 0x12 },
		{ SDL_SCANCODE_RALT, 0x12 }, { SDL_SCANCODE_KP_ENTER, 0x0D }, { SDL_SCANCODE_KP_MULTIPLY, 0x6A }, { SDL_SCANCODE_KP_PLUS, 0x6B }, { SDL_SCANCODE_KP_MINUS, 0x6D },
		{ SDL_SCANCODE_KP_PERIOD, 0x6E }, { SDL_SCANCODE_KP_DIVIDE, 0x6F }, { SDL_SCANCODE_NUMLOCKCLEAR, 0x90 }, { SDL_SCANCODE_SCROLLLOCK, 0x91 },
		{ SDL_SCANCODE_SEMICOLON, 0xBA }, { SDL_SCANCODE_EQUALS, 0xBB }, { SDL_SCANCODE_COMMA, 0xBC }, { SDL_SCANCODE_MINUS, 0xBD }, { SDL_SCANCODE_PERIOD, 0xBE },
		{ SDL_SCANCODE_SLASH, 0xBF }, { SDL_SCANCODE_GRAVE, 0xC0 }, { SDL_SCANCODE_LEFTBRACKET, 0xDB }, { SDL_SCANCODE_BACKSLASH, 0xDC }, { SDL_SCANCODE_RIGHTBRACKET, 0xDD },
		{ SDL_SCANCODE_APOSTROPHE, 0xDE }, { SDL_SCANCODE_NONUSBACKSLASH, 0xE2 }
	};
	SDL_Scancode code = event.scancode;
	if (event.key >= 'a' && event.key <= 'z')
		return event.key - 'a' + 'A';
	if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9)
		return '1' + code - SDL_SCANCODE_1;
	if (code == SDL_SCANCODE_0)
		return '0';
	if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12)
		return 0x70 + code - SDL_SCANCODE_F1;
	if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_9)
		return 0x61 + code - SDL_SCANCODE_KP_1;
	if (code == SDL_SCANCODE_KP_0)
		return 0x60;
	for (const auto &key : keys)
	{
		if (key.m_code == code)
			return key.m_key;
	}
	return 0;
}

static void Post(UINT message, WPARAM wParam, LPARAM lParam)
{
	MSG entry = {};
	entry.hwnd = s_window;
	entry.message = message;
	entry.wParam = wParam;
	entry.lParam = lParam;
	s_messages.push_back(entry);
}

// The original loses the screen when another window gets the focus. It stops then, and the race is paused
static void UpdateActivity()
{
	static bool active = true;
	SetSoundFocus(s_hasFocus);
	bool now = (s_hasFocus && !s_minimized) || PortIsNetworkGame();
	if (now != active && !IsReplay())
		Post(WM_SIZE, now ? 0 : SIZE_MINIMIZED, now ? MAKELPARAM(s_window->m_width, s_window->m_height) : 0);
	active = now;
}

static void FetchEvents()
{
	ShowWriteError();
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		switch (event.type)
		{
		case SDL_EVENT_QUIT:
			Post(WM_CLOSE, 0, 0);
			break;
		case SDL_EVENT_WINDOW_MINIMIZED:
		case SDL_EVENT_WINDOW_RESTORED:
			s_minimized = event.type == SDL_EVENT_WINDOW_MINIMIZED;
			UpdateActivity();
			break;
		case SDL_EVENT_WINDOW_EXPOSED:
			if (!s_hasFocus)
				ShowPictureAgain();
			break;
		case SDL_EVENT_WINDOW_FOCUS_GAINED:
		case SDL_EVENT_WINDOW_FOCUS_LOST:
			s_hasFocus = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
			Post(WM_ACTIVATEAPP, s_hasFocus, 0);
			UpdateActivity();
			break;
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
			UseDevice(event.gbutton.which);
			HandleGamepadButton(event.gbutton.button, event.gbutton.down);
			break;
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			if (abs(event.gaxis.value) > 16000)
				UseDevice(event.gaxis.which);
			break;
		case SDL_EVENT_JOYSTICK_HAT_MOTION:
			HandleHat(event.jhat.which, event.jhat.value);
			break;
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
			UseDevice(0);
			if (event.key.down && event.key.scancode == SDL_SCANCODE_RETURN && event.key.mod & SDL_KMOD_ALT)
			{
				if (!event.key.repeat)
					SDL_SetWindowFullscreen(s_window->m_window, !(SDL_GetWindowFlags(s_window->m_window) & SDL_WINDOW_FULLSCREEN));
			}
			else if (!IsReplay())
			{
				if (int key = GetVirtualKey(event.key))
					SendKey(key, event.key.down, event.key.repeat);
			}
			break;
		}
	}
	InputRead();
}

void SendKey(int virtualKey, bool down, bool repeated)
{
	NoteKey(virtualKey, down);
	if (down && PortTypeKey(virtualKey))
		return;
	if (s_keyboardHook)
		s_keyboardHook(HC_ACTION, virtualKey, down ? (repeated ? 0x40000001 : 1) : (LPARAM)0xC0000001);
}

unsigned long long GetPreciseClock()
{
	// From zero in a replay too: the timer of the application is made, and reads the clock, before the replay starts. A few microseconds until then
	// would make its time a whole millisecond less in some replays
	if (MayBecomeReplay())
		return 0;
	static const auto start = std::chrono::steady_clock::now();
	return IsReplay() ? (GetClock() - REPLAY_START) * 1000ull : std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
}

void SetFullScreen(int fullScreen) { s_fullScreen = fullScreen != 0; }

void PortShowNotice(unsigned int time)
{
	if (IsReplay() || !s_picture)
	{
		SleepClock(time);
		return;
	}
	const Uint64 end = SDL_GetTicks() + time;
	while (SDL_GetTicks() < end)
	{
		SDL_Event event;		// taken out, so that the menu does not get it too. All others stay
		SDL_PumpEvents();
		if (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_DOWN) > 0 || SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_DOWN) > 0
			|| SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_EVENT_GAMEPAD_BUTTON_DOWN) > 0 || SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_DOWN) > 0
			|| SDL_HasEvent(SDL_EVENT_QUIT))
			break;
		SDL_Delay(10);
	}
}

static ScreenSize GetDesktopSize()
{
	ScreenSize size = { 0, 0 };
	if (!s_picture || IsReplay() || !SDL_InitSubSystem(SDL_INIT_VIDEO))
		return size;
	if (const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay()))
	{
		size.m_width = (int)lroundf(desktop->w * desktop->pixel_density);
		size.m_height = (int)lroundf(desktop->h * desktop->pixel_density);
	}
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	return size;
}

// Those of 4 to 3 like the original first, then wide ones and that of the desktop
const std::vector<ScreenSize> &GetScreenSizes()
{
	static std::vector<ScreenSize> sizes;
	if (sizes.empty())
	{
		sizes = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1152, 864 }, { 1280, 960 }, { 1280, 1024 }, { 1440, 1080 }, { 1600, 1200 }, { 1920, 1440 }, { 2880, 2160 },
			{ 1280, 720 }, { 1280, 800 }, { 1600, 900 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1080 }, { 2560, 1440 }, { 3440, 1440 }, { 3840, 2160 } };
		ScreenSize desktop = GetDesktopSize();
		bool found = desktop.m_width < 640 || desktop.m_height < 480;
		for (const ScreenSize &size : sizes)
			found |= size.m_width == desktop.m_width && size.m_height == desktop.m_height;
		if (!found)
			sizes.push_back(desktop);
		// and one with its shape that is not too large for the first start
		ScreenSize smaller = { desktop.m_width * 1440 / max(desktop.m_height, 1) & ~1, 1440 };
		if (desktop.m_height > 1440 && smaller.m_width >= 640 && !(smaller.m_width == 2560 || smaller.m_width == 3440 || smaller.m_width == 1920))
			sizes.push_back(smaller);
		ScreenSize wanted;
		if (PortGetWantedSize(&wanted.m_width, &wanted.m_height)
			&& std::none_of(sizes.begin(), sizes.end(), [&](const ScreenSize &size) { return size.m_width == wanted.m_width && size.m_height == wanted.m_height; }))
			sizes.push_back(wanted);
	}
	return sizes;
}

// For the first start: the size of the desktop, or the largest one that it has room for when it is very large or upright
void ChooseDisplayMode(int *width, int *height)
{
	ScreenSize desktop = GetDesktopSize();
	bool isWide = desktop.m_width * 3 > desktop.m_height * 4;
	int best = 0;
	for (const ScreenSize &size : GetScreenSizes())
	{
		if (size.m_width > desktop.m_width || size.m_height > min(desktop.m_height, 1440) || (size.m_width * 3 > size.m_height * 4) != isWide)
			continue;
		// The shape has to be about that of the desktop, bars at the sides are better than a small picture
		if (isWide && abs(size.m_width * desktop.m_height - desktop.m_width * size.m_height) > size.m_width * desktop.m_height / 50)
			continue;
		if (size.m_width * size.m_height > best)
		{
			best = size.m_width * size.m_height;
			*width = size.m_width;
			*height = size.m_height;
		}
	}
}

extern "C"
{
BOOL QueryPerformanceCounter(LARGE_INTEGER *value) { value->QuadPart = GetPreciseClock(); return TRUE; }
BOOL QueryPerformanceFrequency(LARGE_INTEGER *value) { value->QuadPart = 1000000; return TRUE; }
DWORD timeGetTime() { return GetClock(); }
UINT timeBeginPeriod(UINT) { return TIMERR_NOERROR; }
UINT timeEndPeriod(UINT) { return TIMERR_NOERROR; }
UINT timeGetDevCaps(TIMECAPS *caps, UINT) { caps->wPeriodMin = 1; caps->wPeriodMax = 1000000; return TIMERR_NOERROR; }
void Sleep(DWORD time) { SleepClock(time); }
void GetSystemTime(SYSTEMTIME *time)
{
	time_t now = GetTimeOfDay();
	tm parts;
#ifdef _WIN32
	gmtime_s(&parts, &now);
#else
	gmtime_r(&now, &parts);
#endif
	time->wYear = parts.tm_year + 1900;
	time->wMonth = parts.tm_mon + 1;
	time->wDayOfWeek = parts.tm_wday;
	time->wDay = parts.tm_mday;
	time->wHour = parts.tm_hour;
	time->wMinute = parts.tm_min;
	time->wSecond = parts.tm_sec;
	time->wMilliseconds = GetClock() % 1000;
}
void ExitProcess(UINT code) { fflush(NULL); _Exit(code); }
BOOL GetVersionExA(OSVERSIONINFOA *info)
{
	info->dwMajorVersion = 5;
	info->dwMinorVersion = 1;
	info->dwBuildNumber = 2600;
	info->dwPlatformId = VER_PLATFORM_WIN32_NT;
	info->szCSDVersion[0] = 0;
	return TRUE;
}
HMODULE GetModuleHandleA(LPCSTR) { return NULL; }
HRESULT CoInitializeEx(LPVOID, DWORD) { return S_OK; }
void CoUninitialize() {}

// The game only asks for the version of DirectX, 9.0c is the one it came with
LONG RegOpenKeyExA(HKEY, LPCSTR, DWORD, DWORD, HKEY *result) { *result = (HKEY)1; return ERROR_SUCCESS; }
LONG RegQueryValueExA(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE data, LPDWORD size)
{
	static const char version[] = "4.09.00.0904";
	if (*size < sizeof(version))
		return -1;
	memcpy(data, version, sizeof(version));
	*size = sizeof(version);
	return ERROR_SUCCESS;
}
LONG RegCloseKey(HKEY) { return ERROR_SUCCESS; }

int MessageBoxA(HWND, LPCSTR text, LPCSTR title, UINT) { ShowMessage(title, text); return IDOK; }

ATOM RegisterClassA(const WNDCLASSA *window) { s_class = *window; s_className = window->lpszClassName; return 1; }
BOOL UnregisterClassA(LPCSTR, HINSTANCE) { return TRUE; }
HWND CreateWindowExA(DWORD, LPCSTR, LPCSTR title, DWORD, int, int, int width, int height, HWND, HMENU, HINSTANCE, LPVOID)
{
	HWND window = new HWND__{ s_class.lpfnWndProc, s_className, width, height, NULL, NULL, false };
	if (s_picture)
	{
		if (!SDL_Init(SDL_INIT_VIDEO))
		{
			fprintf(stderr, "no display: %s\n", SDL_GetError());
			delete window;
			return NULL;
		}
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
		SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
		if (WantsFullScreen(s_fullScreen))
			flags |= SDL_WINDOW_FULLSCREEN;
		if (GetPortOption(OPTION_RENDERER) == 1.0f)
		{
			window->m_window = SDL_CreateWindow(title, width, height, flags);
			window->m_vulkan = window->m_window && OpenGpuWindow(window->m_window);
			if (window->m_window && !window->m_vulkan)
				SDL_DestroyWindow(window->m_window);
		}
		if (GetPortOption(OPTION_RENDERER) == 2.0f)
		{
			window->m_window = SDL_CreateWindow(title, width, height, flags | SDL_WINDOW_VULKAN);
			if (!window->m_window)		// without a desktop
				window->m_window = SDL_CreateWindow(title, width, height, flags);
			window->m_followsRays = window->m_window && OpenPathWindow(window->m_window);
			if (window->m_window && !window->m_followsRays)
				SDL_DestroyWindow(window->m_window);
		}
		if (!window->m_vulkan && !window->m_followsRays)
			window->m_window = SDL_CreateWindow(title, width, height, flags | SDL_WINDOW_OPENGL);
		if (!window->m_window)
		{
			fprintf(stderr, "no window: %s\n", SDL_GetError());
			delete window;
			return NULL;
		}
		SDL_HideCursor();
	}
	SendMessageA(window, WM_ACTIVATEAPP, TRUE, 0);
	SendMessageA(window, WM_SIZE, 0, MAKELPARAM(width, height));
	return window;
}
BOOL DestroyWindow(HWND window)
{
	if (window->m_context)
		SDL_GL_DestroyContext(window->m_context);
	if (window->m_vulkan)
		CloseGpuWindow();
	if (window->m_followsRays)
		ClosePathWindow();
	if (window->m_window)
		SDL_DestroyWindow(window->m_window);
	if (s_window == window)
		s_window = NULL;
	delete window;
	return TRUE;
}
BOOL ShowWindow(HWND, int) { return TRUE; }
BOOL UpdateWindow(HWND) { return TRUE; }
BOOL EnableWindow(HWND, BOOL) { return FALSE; }
HWND SetFocus(HWND) { return NULL; }
LRESULT DefWindowProcA(HWND, UINT, WPARAM, LPARAM) { return 0; }
LRESULT SendMessageA(HWND window, UINT message, WPARAM wParam, LPARAM lParam) { return window ? window->m_procedure(window, message, wParam, lParam) : 0; }
BOOL PeekMessageA(MSG *message, HWND, UINT, UINT, UINT flags)
{
	if (s_messages.empty() && s_window)
		FetchEvents();
	if (s_messages.empty())
	{
		ReplayFrame();
		return FALSE;
	}
	*message = s_messages.front();
	if (flags & PM_REMOVE)
		s_messages.pop_front();
	return TRUE;
}
BOOL TranslateMessage(const MSG *) { return FALSE; }
LRESULT DispatchMessageA(const MSG *message) { return SendMessageA(message->hwnd, message->message, message->wParam, message->lParam); }
BOOL WaitMessage() { std::this_thread::sleep_for(std::chrono::milliseconds(10)); return TRUE; }
void PostQuitMessage(int code)
{
	MSG message = {};
	message.message = WM_QUIT;
	message.wParam = code;
	s_messages.push_back(message);
}

HICON LoadIconA(HINSTANCE, LPCSTR) { return NULL; }
HCURSOR LoadCursorA(HINSTANCE, LPCSTR) { return NULL; }
HANDLE LoadImageA(HINSTANCE, LPCSTR, UINT, int, int, UINT) { return NULL; }
HCURSOR SetCursor(HCURSOR) { return NULL; }
int ShowCursor(BOOL show) { static int count; return count += show ? 1 : -1; }
HGDIOBJ GetStockObject(int) { return NULL; }
BOOL DeleteObject(HGDIOBJ) { return TRUE; }
int GetSystemMetrics(int) { return 0; }
BOOL GetWindowRect(HWND window, RECT *rect) { rect->left = rect->top = 0; rect->right = window ? window->m_width : 0; rect->bottom = window ? window->m_height : 0; return TRUE; }
BOOL GetTitleBarInfo(HWND, TITLEBARINFO *info) { memset(&info->rcTitleBar, 0, sizeof(info->rcTitleBar)); return TRUE; }
int GetClassNameA(HWND window, LPSTR name, int size) { return snprintf(name, size, "%s", window->m_class.c_str()); }

HHOOK SetWindowsHookExA(int id, HOOKPROC function, HINSTANCE, DWORD)
{
	if (id == WH_KEYBOARD)
		s_keyboardHook = function;
	return (HHOOK)1;
}
BOOL UnhookWindowsHookEx(HHOOK) { s_keyboardHook = NULL; return TRUE; }
LRESULT CallNextHookEx(HHOOK, int, WPARAM, LPARAM) { return 0; }
HKL GetKeyboardLayout(DWORD) { return NULL; }
SHORT GetKeyState(int key)
{
	SDL_Keymod mask = key == VK_SHIFT ? SDL_KMOD_SHIFT : key == VK_CONTROL ? SDL_KMOD_CTRL : SDL_KMOD_NONE;
	return s_window && SDL_GetModState() & mask ? (SHORT)0x8000 : 0;
}
// The character of a key that was just pressed, with the layout of the keyboard
int ToAscii(UINT virtualKey, UINT, const BYTE *, WORD *characters, UINT)
{
	if (!s_window)
		return 0;
	for (int code = 0; code < SDL_SCANCODE_COUNT; code++)
	{
		SDL_KeyboardEvent event = {};
		event.scancode = (SDL_Scancode)code;
		event.key = SDL_GetKeyFromScancode(event.scancode, SDL_KMOD_NONE, false);
		if (GetVirtualKey(event) != (int)virtualKey)
			continue;
		SDL_Keycode key = SDL_GetKeyFromScancode(event.scancode, SDL_GetModState(), false);
		if (key <= 0 || key > 255)
			return 0;
		characters[0] = key;
		return 1;
	}
	return 0;
}
HINSTANCE ShellExecuteA(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, int) { return NULL; }
}
