#include <algorithm>
#include <atomic>
#include <stdlib.h>
#include <pspiofilemgr.h>
#include <pspthreadman.h>
#include "floats.h"
#include "sleep.h"
#include "songfile.h"
#include "../src/Port.h"

static std::atomic<int> s_numReading;
static std::atomic<bool> s_isLeaving;
struct Reading { Reading() { s_numReading++; } ~Reading() { s_numReading--; } };
bool EndSongReads()
{
	s_isLeaving = true;
	for (int i = 0; i < 500 && s_numReading; i++)
		sceKernelDelayThread(2000);
	return !s_numReading;
}

SongFile::SongFile(const std::string &path, unsigned int offset, unsigned int size, bool loops)
	: m_path(path), m_offset(offset), m_size(size), m_numPages((size + PAGE_SIZE - 1) / PAGE_SIZE), m_numSleeps(0), m_loops(loops), m_wanted(0), m_isDone(false), m_file(-1), m_thread(-1), m_news(-1)
{
	bool hasMemory = true;
	for (Page &page : m_pages)
	{
		page.m_data = (unsigned char *)malloc(PAGE_SIZE);
		page.m_number = NOTHING;
		hasMemory &= page.m_data != NULL;
	}
	// The start is there before it is heard
	if (!hasMemory || !m_numPages || !ReadNext())
		return;
	m_news = sceKernelCreateSema("song", 0, 0, 1, NULL);
	m_thread = sceKernelCreateThread("song", Run, 0x18, 4096, 0, NULL);		// before the game, which would let it wait, behind the mixer
	SongFile *self = this;
	if (m_thread >= 0)
		sceKernelStartThread(m_thread, sizeof(self), &self);
}

SongFile::~SongFile()
{
	m_isDone = true;
	if (m_thread >= 0)
	{
		sceKernelSignalSema(m_news, 1);
		sceKernelWaitThreadEnd(m_thread, NULL);
		sceKernelDeleteThread(m_thread);
	}
	if (m_news >= 0)
		sceKernelDeleteSema(m_news);
	if (m_file >= 0 && m_numSleeps == GetNumSleeps())
		sceIoClose(m_file);
	for (Page &page : m_pages)
		free(page.m_data);
}

int SongFile::Run(unsigned int, void *argument)
{
	AllowAllFloats();
	SongFile &song = **(SongFile **)argument;
	while (!song.m_isDone)
	{
		if (!song.ReadNext())
			sceKernelWaitSema(song.m_news, 1, NULL);
	}
	return 0;
}

const SongFile::Page *SongFile::Find(unsigned int number) const
{
	for (const Page &page : m_pages)
		if (page.m_number == number)
			return &page;
	return NULL;
}

// The next page that will be heard and is not there. False: all are there, or it cannot be read
bool SongFile::ReadNext()
{
	const Reading reading;
	if (s_isLeaving)
		return false;
	const unsigned int wanted = m_wanted;
	unsigned int next[COUNT];
	for (unsigned int i = 0; i < COUNT; i++)
		next[i] = wanted + i < m_numPages ? wanted + i : m_loops ? (wanted + i) % m_numPages : NOTHING;
	for (unsigned int number : next)
	{
		if (number == NOTHING || Find(number))
			continue;
		for (Page &page : m_pages)
		{
			if (page.m_number != NOTHING && std::find(next, next + COUNT, page.m_number) != next + COUNT)
				continue;
			page.m_number = NOTHING;
			if (!Read(m_offset + number * PAGE_SIZE, page.m_data, std::min<unsigned int>(PAGE_SIZE, m_size - number * PAGE_SIZE)))
				return false;
			page.m_number = number;
			return true;
		}
	}
	return false;
}

bool SongFile::Read(unsigned int place, void *data, unsigned int size)
{
	for (int i = 0; i < 3 && !m_isDone; i++)
	{
		// After a sleep the number belongs to nobody, or already to a file of somebody else
		if (m_file < 0 || m_numSleeps != GetNumSleeps())
		{
			m_numSleeps = GetNumSleeps();
			m_file = OpenAwake(m_path.c_str(), PSP_O_RDONLY);
		}
		if (m_file >= 0 && sceIoLseek32(m_file, place, PSP_SEEK_SET) == (int)place && sceIoRead(m_file, data, size) == (int)size && m_numSleeps == GetNumSleeps())
			return true;
		if (m_file < 0 || !WaitForSleep(m_numSleeps))
			return false;
	}
	return false;
}

const unsigned char *SongFile::Get(unsigned int number)
{
	if (m_wanted != number)
	{
		m_wanted = number;
		sceKernelSignalSema(m_news, 1);
	}
	const Page *page = Find(number);
	// A recording mixes as fast as it can and has to sound the same every time
	for (int i = 0; !page && IsReplay() && i < 2000; i++)
	{
		sceKernelDelayThread(1000);
		page = Find(number);
	}
	return page ? page->m_data : NULL;
}
