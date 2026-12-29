// Threads, events and locks.
#ifdef __PSP__
#include <pspthreadman.h>
#endif
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include "floats.h"
#include "RecursiveLock.h"
#include "Handles.h"

static thread_local DWORD s_error;
static std::atomic<DWORD> s_numThreads;
static thread_local DWORD s_thread = ++s_numThreads;

struct EventState
{
	std::mutex m_mutex;
	std::condition_variable m_condition;
	bool m_set, m_manual;

	void Set()
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_set = true;
		m_condition.notify_all();
	}
	bool Wait(unsigned int time)
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		auto isSet = [this] { return m_set; };
		if (time == INFINITE)
			m_condition.wait(lock, isSet);
		else if (!m_condition.wait_for(lock, std::chrono::milliseconds(time), isSet))
			return false;
		if (!m_manual)
			m_set = false;
		return true;
	}
};

struct EventHandle : Handle
{
	bool Wait(unsigned int time) { return m_state->Wait(time); }
	std::shared_ptr<EventState> m_state = std::make_shared<EventState>();	// a thread sets the one of its handle, which may be closed before
};

void SetLastError(DWORD error) { s_error = error; }

extern "C"
{
DWORD GetLastError() { return s_error; }
DWORD GetCurrentThreadId() { return s_thread; }

BOOL CloseHandle(HANDLE handle)
{
	if (!handle || handle == INVALID_HANDLE_VALUE)
		return FALSE;
	delete (Handle *)handle;
	return TRUE;
}

HANDLE CreateEventA(SECURITY_ATTRIBUTES *, BOOL manual, BOOL state, LPCSTR)
{
	EventHandle *event = new EventHandle;
	event->m_state->m_manual = manual;
	event->m_state->m_set = state;
	return (Handle *)event;
}
BOOL SetEvent(HANDLE event) { static_cast<EventHandle *>((Handle *)event)->m_state->Set(); return TRUE; }
BOOL ResetEvent(HANDLE event)
{
	EventState &state = *static_cast<EventHandle *>((Handle *)event)->m_state;
	std::lock_guard<std::mutex> lock(state.m_mutex);
	state.m_set = false;
	return TRUE;
}

DWORD WaitForSingleObject(HANDLE handle, DWORD time)
{
	if (!handle || handle == INVALID_HANDLE_VALUE)
		return WAIT_FAILED;
	return ((Handle *)handle)->Wait(time) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

HANDLE CreateThread(SECURITY_ATTRIBUTES *, SIZE_T, LPTHREAD_START_ROUTINE function, LPVOID parameter, DWORD, LPDWORD id)
{
	EventHandle *handle = new EventHandle;
	handle->m_state->m_manual = true;
	handle->m_state->m_set = false;
	std::shared_ptr<EventState> finished = handle->m_state;
	DWORD number = ++s_numThreads;
	if (id)
		*id = number;
	std::thread([=] {
		AllowAllFloats();
#ifdef __PSP__
		sceKernelChangeCurrentThreadAttr(0, PSP_THREAD_ATTR_VFPU);		// for the sine and the like (floatmath.h)
#endif
		s_thread = number;
		function(parameter);
		finished->Set();
	}).detach();
	return (Handle *)handle;
}
BOOL SetThreadPriority(HANDLE, int) { return TRUE; }

void InitializeCriticalSection(CRITICAL_SECTION *section) { section->m_mutex = new RecursiveLock; }
void DeleteCriticalSection(CRITICAL_SECTION *section) { delete (RecursiveLock *)section->m_mutex; section->m_mutex = NULL; }
void EnterCriticalSection(CRITICAL_SECTION *section) { ((RecursiveLock *)section->m_mutex)->lock(); }
void LeaveCriticalSection(CRITICAL_SECTION *section) { ((RecursiveLock *)section->m_mutex)->unlock(); }
}
