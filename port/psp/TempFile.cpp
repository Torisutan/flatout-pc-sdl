#include <cstdio>
#include <map>
#include <mutex>
#include <pspiofilemgr.h>
#include "tempfile.h"

struct TempFileState
{
	const char *m_name;
	int m_file = -1;
	bool m_isBroken = false;
	unsigned int m_end = 0;
	std::map<unsigned int, unsigned int> m_gaps;	// by their start
	std::mutex m_mutex;
};
TempFile::TempFile(const char *name) : m_state(new TempFileState) { m_state->m_name = name; }

typedef std::map<unsigned int, unsigned int>::iterator Gap;

unsigned int TempFile::Write(const void *data, unsigned int length)
{
	std::lock_guard<std::mutex> lock(m_state->m_mutex);
	if (m_state->m_isBroken || !length)
		return NOWHERE;
	// The first gap that is large enough, or the end
	const unsigned int size = (length + 63) & ~63;
	Gap gap = m_state->m_gaps.begin();
	while (gap != m_state->m_gaps.end() && gap->second < size)
		++gap;
	const unsigned int place = gap != m_state->m_gaps.end() ? gap->first : m_state->m_end;
	if (m_state->m_file < 0)
		m_state->m_file = sceIoOpen(m_state->m_name, PSP_O_RDWR | PSP_O_CREAT | PSP_O_TRUNC, 0666);
	if (m_state->m_file < 0 || sceIoLseek32(m_state->m_file, place, PSP_SEEK_SET) != (int)place || sceIoWrite(m_state->m_file, data, length) != (int)length)
	{
		fprintf(stderr, "%s cannot be written, all stays in memory\n", m_state->m_name);
		m_state->m_isBroken = true;
		return NOWHERE;
	}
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
	std::lock_guard<std::mutex> lock(m_state->m_mutex);
	for (int i = 0; i < 3; i++)
	{
		if (sceIoLseek32(m_state->m_file, place, PSP_SEEK_SET) == (int)place && sceIoRead(m_state->m_file, data, size) == (int)size)
			return true;
	}
	return false;
}

void TempFile::Remove(unsigned int place, unsigned int size)
{
	std::lock_guard<std::mutex> lock(m_state->m_mutex);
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
