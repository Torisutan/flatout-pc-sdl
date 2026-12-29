// Memory that is rarely needed waits in a file on the PSP. Any thread may use it
#ifndef TEMPFILE_H
#define TEMPFILE_H

struct TempFileState;
// A block on its way into the file, see TempFile::WriteLater
struct FileWrite
{
	enum { NONE, WAITING, WRITTEN, FAILED };
	class TempFile *m_file;
	const void *m_data;			// may not change until Finish
	unsigned int m_place, m_size;
	volatile int m_state = NONE;
	bool Finish();		// waits for it. Whether the last one is in the file, true when there was none
};
// The other way, see TempFile::ReadLater
struct FileRead
{
	enum { NONE, WAITING, READ, FAILED };
	volatile int m_state = NONE;
	bool Finish();		// waits for it
};
class TempFile
{
public:
	enum { NOWHERE = 0xFFFFFFFF };
	explicit TempFile(const char *name);
	unsigned int Write(const void *data, unsigned int size);	// the place in the file, NOWHERE: it has to stay in memory
	bool Read(unsigned int place, void *data, unsigned int size);
	void Remove(unsigned int place, unsigned int size);
	unsigned int Reserve(unsigned int size);		// a place without writing, NOWHERE as above
	// The same, and the file is made that long at once. A file that grows during a race slows down the memory stick. At a multiple of 4096
	unsigned int ReserveWritten(unsigned int size);
	bool WriteAt(unsigned int place, const void *data, unsigned int size);
	void WriteLater(FileWrite &write, unsigned int place, const void *data, unsigned int size);	// by a thread of its own, while the game goes on. Only one thread may call it
	// Also by a thread of its own, which goes before the game but mostly waits for the memory stick. False: too many are waiting, nothing happens. Nobody may touch
	// the memory until Finish. Those with a smaller turn go first
	bool ReadLater(FileRead &read, unsigned int place, void *data, unsigned int size, unsigned int turn = 0);
	void Close();		// for the sleep mode. All others wait until it is allowed again
	void Allow();

private:
	TempFileState *m_state;
};
TempFile &GetTrackFile();		// for what is drawn
TempFile &GetDataFile();		// for sounds and tables

bool EndFileWrites();		// before the program goes away: waits until all is written and read, at most a second, and returns whether it is

#endif
