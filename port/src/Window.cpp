// The window, its messages and what else belongs to the desktop. There is no real window yet.
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>
#include <dinput.h>
#include <windows.h>
#include "Port.h"

struct HWND__ { WNDPROC m_procedure; std::string m_class; int m_width, m_height; };
static WNDCLASSA s_class;
static std::string s_className;
static std::deque<MSG> s_messages;
static HOOKPROC s_keyboardHook;

void SendKey(int virtualKey, bool down)
{
	if (s_keyboardHook)
		s_keyboardHook(HC_ACTION, virtualKey, down ? 1 : (LPARAM)0xC0000001);
}

unsigned long long GetPreciseClock()
{
	static const auto start = std::chrono::steady_clock::now();
	return IsReplay() ? GetClock() * 1000ull : std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
}

// No joysticks yet
struct NoInput : IDirectInput8
{
	ULONG AddRef() { return 1; }
	ULONG Release() { return 1; }
	HRESULT CreateDevice(REFGUID, IDirectInputDevice8 **device, IUnknown *) { *device = NULL; return E_FAIL; }
	HRESULT EnumDevices(DWORD, LPDIENUMDEVICESCALLBACK, LPVOID, DWORD) { return S_OK; }
};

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
	gmtime_r(&now, &parts);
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
LANGID GetUserDefaultLangID() { return 0x0409; }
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

int MessageBoxA(HWND, LPCSTR text, LPCSTR title, UINT) { fprintf(stderr, "%s: %s\n", title, text); return IDOK; }
// A dialog counts as confirmed with the settings that it would show
INT_PTR DialogBoxParamA(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM) { return IDOK; }
BOOL EndDialog(HWND, INT_PTR) { return TRUE; }
HWND GetDlgItem(HWND, int) { return NULL; }
LRESULT SendDlgItemMessageA(HWND, int, UINT, WPARAM, LPARAM) { return 0; }
LRESULT SendDlgItemMessageW(HWND, int, UINT, WPARAM, LPARAM) { return 0; }

ATOM RegisterClassA(const WNDCLASSA *window) { s_class = *window; s_className = window->lpszClassName; return 1; }
BOOL UnregisterClassA(LPCSTR, HINSTANCE) { return TRUE; }
HWND CreateWindowExA(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int width, int height, HWND, HMENU, HINSTANCE, LPVOID)
{
	HWND window = new HWND__{ s_class.lpfnWndProc, s_className, width, height };
	SendMessageA(window, WM_ACTIVATEAPP, TRUE, 0);
	SendMessageA(window, WM_SIZE, 0, MAKELPARAM(width, height));
	return window;
}
BOOL DestroyWindow(HWND window) { delete window; return TRUE; }
BOOL ShowWindow(HWND, int) { return TRUE; }
BOOL UpdateWindow(HWND) { return TRUE; }
BOOL EnableWindow(HWND, BOOL) { return FALSE; }
HWND SetFocus(HWND) { return NULL; }
LRESULT DefWindowProcA(HWND, UINT, WPARAM, LPARAM) { return 0; }
LRESULT SendMessageA(HWND window, UINT message, WPARAM wParam, LPARAM lParam) { return window ? window->m_procedure(window, message, wParam, lParam) : 0; }
BOOL PeekMessageA(MSG *message, HWND, UINT, UINT, UINT flags)
{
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
SHORT GetKeyState(int) { return 0; }
int ToAscii(UINT, UINT, const BYTE *, WORD *, UINT) { return 0; }
HINSTANCE ShellExecuteA(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, int) { return NULL; }

HRESULT DirectInput8Create(HINSTANCE, DWORD, REFIID, LPVOID *out, IUnknown *) { static NoInput input; *out = &input; return S_OK; }
extern const DIDATAFORMAT c_dfDIJoystick2 = { sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), 0, sizeof(DIJOYSTATE2), 0, NULL };
}
