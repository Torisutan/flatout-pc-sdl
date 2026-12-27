#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <unistd.h>
#include <pspiofilemgr.h>
#include <pspthreadman.h>
#include "sleep.h"
#include "tempfile.h"

struct TempFileState
{
	const char *m_name;
	std::string m_path;		// whole, as each thread has a folder of its own
	int m_file = -1;
	bool m_isBroken = false, m_wasOpen = false;
	unsigned int m_end = 0;
	std::map<unsigned int, unsigned int> m_gaps;	// by their start
	SceUID m_turn = sceKernelCreateSema("file", 0, 1, 1, NULL);		// the thread of the system uses it, too, where a std::mutex may not work

	// A file that was closed for the sleep mode has its content
	bool Open(bool isNew)
	{
		char folder[256];
		if (isNew && getcwd(folder, sizeof(folder)))
			m_path = std::string(folder) + (folder[strlen(folder) - 1] == '/' ? "" : "/") + m_name;
		if (m_file < 0 && !m_isBroken)
			m_file = OpenAwake(m_path.c_str(), isNew ? PSP_O_RDWR | PSP_O_CREAT | PSP_O_TRUNC : PSP_O_RDWR);
		return m_file >= 0;
	}
};
struct Turn
{
	explicit Turn(TempFileState &state) : m_state(state) { sceKernelWaitSema(state.m_turn, 1, NULL); }
	~Turn() { sceKernelSignalSema(m_state.m_turn, 1); }
	TempFileState &m_state;
};
TempFile::TempFile(const char *name) : m_state(new TempFileState) { m_state->m_name = name; }

typedef std::map<unsigned int, unsigned int>::iterator Gap;

unsigned int TempFile::Write(const void *data, unsigned int length)
{
	Turn turn(*m_state);
	if (m_state->m_isBroken || !length)
		return NOWHERE;
	// The first gap that is large enough, or the end
	const unsigned int size = (length + 63) & ~63;
	Gap gap = m_state->m_gaps.begin();
	while (gap != m_state->m_gaps.end() && gap->second < size)
		++gap;
	const unsigned int place = gap != m_state->m_gaps.end() ? gap->first : m_state->m_end;
	if (!m_state->Open(!m_state->m_wasOpen) || sceIoLseek32(m_state->m_file, place, PSP_SEEK_SET) != (int)place || sceIoWrite(m_state->m_file, data, length) != (int)length)
	{
		fprintf(stderr, "%s cannot be written, all stays in memory\n", m_state->m_name);
		m_state->m_isBroken = true;
		return NOWHERE;
	}
	m_state->m_wasOpen = true;
	if (gap == m_state->m_gaps.end())
		m_state->m_end += size;
	else
	{
		if (gap->second > size)
			m_state->m_gaps[place + size] = gap->second - size;
		m_state->m_gaps.erase(place);
	}
	return place;
}

bool TempFile::Read(unsigned int place, void *data, unsigned int size)
{
	Turn turn(*m_state);
	for (int i = 0; i < 3; i++)
	{
		if (m_state->Open(false) && sceIoLseek32(m_state->m_file, place, PSP_SEEK_SET) == (int)place && sceIoRead(m_state->m_file, data, size) == (int)size)
			return true;
	}
	return false;
}

void TempFile::Remove(unsigned int place, unsigned int size)
{
	Turn turn(*m_state);
	size = (size + 63) & ~63;
	Gap next = m_state->m_gaps.lower_bound(place);
	if (next != m_state->m_gaps.end() && next->first == place + size)
	{
		size += next->second;
		next = m_state->m_gaps.erase(next);
	}
	if (next != m_state->m_gaps.begin())
	{
		Gap before = next;
		--before;
		if (before->first + before->second == place)
		{
			place = before->first;
			size += before->second;
			m_state->m_gaps.erase(before);
		}
	}
	if (place + size == m_state->m_end)
		m_state->m_end = place;
	else
		m_state->m_gaps[place] = size;
}

TempFile &GetTrackFile()
{
	static TempFile s_file("track.tmp");
	return s_file;
}
TempFile &GetDataFile()
{
	static TempFile s_file("data.tmp");
	return s_file;
}

static bool s_isClosed;
void TempFile::Close()
{
	sceKernelWaitSema(m_state->m_turn, 1, NULL);
	if (m_state->m_file >= 0)
		sceIoClose(m_state->m_file);
	m_state->m_file = -1;
}
void TempFile::Allow() { sceKernelSignalSema(m_state->m_turn, 1); }
void CloseTempFiles()
{
	GetTrackFile().Close();
	GetDataFile().Close();
	s_isClosed = true;
}
void OpenTempFiles()
{
	if (!s_isClosed)
		return;
	s_isClosed = false;
	GetTrackFile().Allow();
	GetDataFile().Allow();
}
