// The objects behind a HANDLE.
#ifndef PORT_HANDLES_H
#define PORT_HANDLES_H

#include <unistd.h>
#include <windows.h>
#include "System.h"

struct Handle
{
	virtual ~Handle() {}
	virtual bool Wait(unsigned int) { return true; }	// milliseconds, false: time is over
};

struct FileHandle : Handle
{
	explicit FileHandle(int file) : m_file(file) {}
	~FileHandle() { close(m_file); }
	int m_file;
};

void SetLastError(DWORD error);

#endif
