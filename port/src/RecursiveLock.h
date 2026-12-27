// A lock that the thread which has it can take once more.
#pragma once
#include <mutex>

#ifdef __PSP__
#include <pspthreadman.h>

// The one of the C++ library looks for the thread by its name, twice every time, which takes longer than what is done under the lock
class RecursiveLock
{
public:
	void lock()
	{
		const int thread = sceKernelGetThreadId();
		// Only this thread can have written its own number there
		if (__atomic_load_n(&m_thread, __ATOMIC_RELAXED) != thread)
		{
			m_mutex.lock();
			__atomic_store_n(&m_thread, thread, __ATOMIC_RELAXED);
		}
		m_depth++;
	}
	bool try_lock()
	{
		const int thread = sceKernelGetThreadId();
		if (__atomic_load_n(&m_thread, __ATOMIC_RELAXED) != thread)
		{
			if (!m_mutex.try_lock())
				return false;
			__atomic_store_n(&m_thread, thread, __ATOMIC_RELAXED);
		}
		m_depth++;
		return true;
	}
	void unlock()
	{
		if (--m_depth)
			return;
		__atomic_store_n(&m_thread, 0, __ATOMIC_RELAXED);
		m_mutex.unlock();
	}

private:
	std::mutex m_mutex;
	int m_thread = 0, m_depth = 0;
};
#else
typedef std::recursive_mutex RecursiveLock;
#endif
