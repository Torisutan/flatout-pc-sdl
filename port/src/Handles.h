// The objects behind a HANDLE.
#ifndef PORT_HANDLES_H
#define PORT_HANDLES_H

#include <string>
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
#ifdef __PSP__	// to open it again after the sleep mode
	std::string m_path;
	int m_flags = 0;
	unsigned int m_numSleeps = 0;
	off_t m_position = 0;
#endif
};

void SetLastError(DWORD error);

#endif
