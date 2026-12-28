// A lock that the thread which has it can take once more.
#pragma once
#include <mutex>

#ifdef __PSP__
#include <pspthreadman.h>

// The one of the C++ library looks for the thread by its name, twice every time, and asks the system for the lock itself: all that takes longer than what is done
// under the lock. Two threads hardly ever want it at the same time, then one of them sleeps for a moment
class RecursiveLock
{
public:
	void lock()
	{
		while (!try_lock())
			sceKernelDelayThread(50);
	}
	bool try_lock()
	{
		const int thread = sceKernelGetThreadId();
		// Only this thread can have written its own number there
		if (__atomic_load_n(&m_thread, __ATOMIC_RELAXED) != thread)
		{
			int none = 0;
			if (!__atomic_compare_exchange_n(&m_thread, &none, thread, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
				return false;
		}
		m_depth++;
		return true;
	}
	void unlock()
	{
		if (!--m_depth)
			__atomic_store_n(&m_thread, 0, __ATOMIC_RELEASE);
	}

private:
	int m_thread = 0, m_depth = 0;
};
#else
typedef std::recursive_mutex RecursiveLock;
#endif
