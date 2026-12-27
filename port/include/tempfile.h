// Memory that is rarely needed waits in a file on the PSP. Any thread may use it
#ifndef TEMPFILE_H
#define TEMPFILE_H

struct TempFileState;
class TempFile
{
public:
	enum { NOWHERE = 0xFFFFFFFF };
	explicit TempFile(const char *name);
	unsigned int Write(const void *data, unsigned int size);	// the place in the file, NOWHERE: it has to stay in memory
	bool Read(unsigned int place, void *data, unsigned int size);
	void Remove(unsigned int place, unsigned int size);

private:
	TempFileState *m_state;
};
TempFile &GetTrackFile();		// for what is drawn
TempFile &GetDataFile();		// for sounds and tables

#endif
