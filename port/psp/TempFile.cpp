#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <unistd.h>
#include <pspiofilemgr.h>
#include <pspthreadman.h>
#include <psputils.h>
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
	SceUID m_books = sceKernelCreateSema("places", 0, 1, 1, NULL);		// for the places, never held while something is read or written
	SceUID m_turn = sceKernelCreateSema("file", 0, 1, 1, NULL);		// the thread of the system uses it, too, where a std::mutex may not work

	// A file that was closed for the sleep mode has its content
	bool Open(bool isNew)
	{
		char folder[256];
		if (isNew && getcwd(folder, sizeof(folder)))
			m_path = std::string(folder) + (folder[strlen(folder) - 1] == '/' ? "" : "/") + m_name;
		// To measure with the files somewhere else: the start of their names
		if (const char *start = isNew ? getenv("FLATOUT_TEMP") : NULL)
			m_path = std::string(start) + m_name;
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
struct Books
{
	explicit Books(TempFileState &state) : m_state(state) { sceKernelWaitSema(state.m_books, 1, NULL); }
	~Books() { sceKernelSignalSema(m_state.m_books, 1); }
	TempFileState &m_state;
};
TempFile::TempFile(const char *name) : m_state(new TempFileState) { m_state->m_name = name; }

typedef std::map<unsigned int, unsigned int>::iterator Gap;

unsigned int TempFile::Write(const void *data, unsigned int length)
{
	const unsigned int place = Reserve(length);
	return place != NOWHERE && WriteAt(place, data, length) ? place : (unsigned int)NOWHERE;
}

bool TempFile::WriteAt(unsigned int place, const void *data, unsigned int length)
{
	Turn turn(*m_state);
	if (m_state->m_isBroken)
		return false;
	if (!m_state->Open(!m_state->m_wasOpen) || sceIoLseek32(m_state->m_file, place, PSP_SEEK_SET) != (int)place || sceIoWrite(m_state->m_file, data, length) != (int)length)
	{
		fprintf(stderr, "%s cannot be written, all stays in memory\n", m_state->m_name);
		m_state->m_isBroken = true;
		return false;
	}
	m_state->m_wasOpen = true;
	return true;
}

unsigned int TempFile::Reserve(unsigned int length)
{
	Books books(*m_state);
	if (m_state->m_isBroken || !length)
		return NOWHERE;
	// The first gap that is large enough, or the end
	const unsigned int size = (length + 63) & ~63;
	Gap gap = m_state->m_gaps.begin();
	while (gap != m_state->m_gaps.end() && gap->second < size)
		++gap;
	const unsigned int place = gap != m_state->m_gaps.end() ? gap->first : m_state->m_end;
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

unsigned int TempFile::ReserveWritten(unsigned int length)
{
	enum { SECTOR = 4096, BLOCK = 16384 };
	length = (length + 63) & ~63;
	const unsigned int start = Reserve(length + SECTOR);
	if (start == NOWHERE)
		return NOWHERE;
	const unsigned int place = (start + SECTOR - 1) & ~(SECTOR - 1);
	if (place > start)
		Remove(start, place - start);
	Remove(place + length, start + SECTOR - place);
	bool isWritten = false;
	if (void *zeros = calloc(1, BLOCK))
	{
		Turn turn(*m_state);
		isWritten = !m_state->m_isBroken && m_state->Open(!m_state->m_wasOpen);
		if (isWritten)
			m_state->m_wasOpen = true;
		isWritten = isWritten && sceIoLseek32(m_state->m_file, place, PSP_SEEK_SET) == (int)place;
		for (unsigned int done = 0; isWritten && done < length; done += BLOCK)
		{
			const unsigned int size = length - done < BLOCK ? length - done : BLOCK;
			isWritten = sceIoWrite(m_state->m_file, zeros, size) == (int)size;
		}
		free(zeros);
	}
	if (isWritten)
		return place;
	Remove(place, length);
	return NOWHERE;
}

unsigned int g_longestRead;		// in millionths of a second, for the times of a replay
bool TempFile::Read(unsigned int place, void *data, unsigned int size)
{
	struct Clock
	{
		const unsigned int m_start = sceKernelGetSystemTimeLow();
		~Clock()
		{
			const unsigned int time = sceKernelGetSystemTimeLow() - m_start;
			if (time > g_longestRead)
				g_longestRead = time;
		}
	} clock;
	Turn turn(*m_state);
	for (int i = 0; i < 3; i++)
	{
		if (m_state->Open(false) && sceIoLseek32(m_state->m_file, place, PSP_SEEK_SET) == (int)place && sceIoRead(m_state->m_file, data, size) == (int)size)
			return true;
	}
	return false;
}

// What waits to be written. One thread puts it in, another takes it out
enum { NUM_WAITING = 64 };
static FileWrite *volatile s_waiting[NUM_WAITING];
static volatile unsigned int s_numPut, s_numWritten;
static SceUID s_news = -1;

static int WriteAll(unsigned int, void *)
{
	for (;;)
	{
		sceKernelWaitSema(s_news, 1, NULL);
		// All that belong beside each other go in one piece: the replay blocks of eight cars. They come one after the other, and there is time enough
		sceKernelDelayThread(30000);
		static char __attribute__((aligned(64))) s_together[12288];
		const unsigned int first = s_numWritten, count = s_numPut - first;
		FileWrite *writes[NUM_WAITING];
		for (unsigned int i = 0; i < count; i++)
		{
			FileWrite *write = s_waiting[(first + i) % NUM_WAITING];
			unsigned int k = i;
			for (; k > 0 && writes[k - 1]->m_place > write->m_place; k--)
				writes[k] = writes[k - 1];
			writes[k] = write;
		}
		if (count > 1)
			sceKernelWaitSema(s_news, count - 1, NULL);
		int states[NUM_WAITING];
		for (unsigned int i = 0, end; i < count; i = end)
		{
			const FileWrite &write = *writes[i];
			unsigned int size = write.m_size;
			for (end = i + 1; end < count; end++)
			{
				const FileWrite &next = *writes[end];
				const unsigned int start = (size + 63) & ~63;
				if (next.m_file != write.m_file || next.m_place != write.m_place + start || start + next.m_size > sizeof(s_together))
					break;
				if (end == i + 1)
					memcpy(s_together, write.m_data, write.m_size);
				memset(s_together + size, 0, start - size);
				memcpy(s_together + start, next.m_data, next.m_size);
				size = start + next.m_size;
			}
			const bool isWritten = write.m_file->WriteAt(write.m_place, end > i + 1 ? s_together : write.m_data, size);
			for (unsigned int k = i; k < end; k++)
				states[k] = isWritten ? FileWrite::WRITTEN : FileWrite::FAILED;
		}
		s_numWritten = first + count;
		for (unsigned int i = 0; i < count; i++)
			writes[i]->m_state = states[i];		// the last access, it may be gone after that
	}
	return 0;
}

void TempFile::WriteLater(FileWrite &write, unsigned int place, const void *data, unsigned int size)
{
	static SceUID s_thread = -1;
	if (s_news < 0)
	{
		s_news = sceKernelCreateSema("writes", 0, 0, NUM_WAITING, NULL);
		s_thread = sceKernelCreateThread("writer", WriteAll, 0x28, 0x2000, 0, NULL);		// behind the game: it runs while that waits for the screen
		if (s_thread >= 0)
			sceKernelStartThread(s_thread, 0, NULL);
	}
	write.m_file = this;
	write.m_place = place;
	write.m_data = data;
	write.m_size = size;
	// The first one opens the file, which has to happen in the folder of this thread
	if (s_news < 0 || s_thread < 0 || !m_state->m_wasOpen || s_numPut - s_numWritten >= NUM_WAITING)
	{
		write.m_state = WriteAt(place, data, size) ? FileWrite::WRITTEN : FileWrite::FAILED;
		return;
	}
	write.m_state = FileWrite::WAITING;
	s_waiting[s_numPut % NUM_WAITING] = &write;
	s_numPut = s_numPut + 1;
	sceKernelSignalSema(s_news, 1);
}

bool FileWrite::Finish()
{
	while (m_state == WAITING)
		sceKernelDelayThread(500);
	return m_state != FAILED;
}

// The same for reading
enum { MOST_READS = 128 };
struct WaitingRead
{
	TempFile *m_file;
	FileRead *m_read;
	void *m_data;
	unsigned int m_place, m_size;
	bool m_isDone, m_isTaken;
	unsigned int m_turn;
};
static WaitingRead s_reads[MOST_READS];
static volatile unsigned int s_numWanted, s_numRead;
static SceUID s_readNews = -1;

// A read keeps the processor busy for 0.3 ms and takes a millisecond, 512 bytes as well as 2 KB. So what waits and lies close to the oldest one is read with it
static int ReadAll(unsigned int, void *)
{
	enum { MOST_AT_ONCE = 32 << 10, LARGEST_GAP = 4 << 10 };
	static char s_together[MOST_AT_ONCE] __attribute__((aligned(64)));
	static const bool isAlone = getenv("FLATOUT_NOJOIN") != NULL;
	for (;;)
	{
		sceKernelWaitSema(s_readNews, 1, NULL);
		const unsigned int first = s_numRead, end = s_numWanted;
		if (first == end)
			continue;		// was read with another one
		unsigned int next = end;
		for (unsigned int i = first; i != end; i++)
		{
			const WaitingRead &read = s_reads[i % MOST_READS];
			if (!read.m_isTaken && (next == end || read.m_turn < s_reads[next % MOST_READS].m_turn))
				next = i;
		}
		if (next == end)
			continue;
		WaitingRead &oldest = s_reads[next % MOST_READS];
		TempFile *file = oldest.m_file;
		unsigned int from = oldest.m_place, to = from + oldest.m_size, number = 1;
		oldest.m_isTaken = true;
		for (bool isMore = !isAlone; isMore; )
		{
			isMore = false;
			for (unsigned int i = first; i != end; i++)
			{
				WaitingRead &read = s_reads[i % MOST_READS];
				if (read.m_isTaken || read.m_file != file || read.m_place > to + LARGEST_GAP || read.m_place + read.m_size + LARGEST_GAP < from)
					continue;
				const unsigned int newFrom = read.m_place < from ? read.m_place : from, newTo = read.m_place + read.m_size > to ? read.m_place + read.m_size : to;
				if (newTo - newFrom > MOST_AT_ONCE)
					continue;
				from = newFrom;
				to = newTo;
				read.m_isTaken = true;
				isMore = true;
				number++;
			}
		}
		const bool isTogether = number > 1 && file->Read(from, s_together, to - from);
		for (unsigned int i = first; i != end; i++)
		{
			WaitingRead &read = s_reads[i % MOST_READS];
			if (!read.m_isTaken || read.m_isDone)
				continue;
			if (isTogether)
				memcpy(read.m_data, s_together + (read.m_place - from), read.m_size);
			const bool isRead = isTogether || file->Read(read.m_place, read.m_data, read.m_size);
			if (isRead)
				sceKernelDcacheWritebackRange(read.m_data, read.m_size);
			read.m_isDone = true;
			read.m_read->m_state = isRead ? FileRead::READ : FileRead::FAILED;		// the last access
		}
		while (s_numRead != end && s_reads[s_numRead % MOST_READS].m_isDone)
			s_numRead = s_numRead + 1;
	}
	return 0;
}

bool TempFile::ReadLater(FileRead &read, unsigned int place, void *data, unsigned int size, unsigned int turn)
{
	static SceUID s_thread = -1;
	if (s_readNews < 0)
	{
		s_readNews = sceKernelCreateSema("reads", 0, 0, MOST_READS, NULL);
		s_thread = sceKernelCreateThread("reader", ReadAll, 0x1C, 0x2000, 0, NULL);
		if (s_thread >= 0)
			sceKernelStartThread(s_thread, 0, NULL);
	}
	if (s_readNews < 0 || s_thread < 0 || s_numWanted - s_numRead >= MOST_READS)
		return false;
	WaitingRead &waiting = s_reads[s_numWanted % MOST_READS];
	waiting.m_file = this;
	waiting.m_read = &read;
	waiting.m_data = data;
	waiting.m_place = place;
	waiting.m_size = size;
	waiting.m_isDone = waiting.m_isTaken = false;
	waiting.m_turn = turn;
	read.m_state = FileRead::WAITING;
	s_numWanted = s_numWanted + 1;
	sceKernelSignalSema(s_readNews, 1);
	return true;
}

bool FileRead::Finish()
{
	while (m_state == WAITING)
		sceKernelDelayThread(100);
	return m_state != FAILED;
}

bool EndFileWrites()
{
	for (int i = 0; i < 500 && (s_numPut != s_numWritten || s_numWanted != s_numRead); i++)
		sceKernelDelayThread(2000);
	return s_numPut == s_numWritten && s_numWanted == s_numRead;
}

void TempFile::Remove(unsigned int place, unsigned int size)
{
	Books books(*m_state);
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
