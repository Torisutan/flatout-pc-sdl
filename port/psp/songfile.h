// Music that is read from the memory stick while it plays, SongFile.cpp
#ifndef PORT_PSP_SONGFILE_H
#define PORT_PSP_SONGFILE_H

#include <string>

class SongFile
{
public:
	enum { PAGE_SIZE = 9216, COUNT = 4 };		// whole blocks of ADPCM for one and two sides, together a second and a half
	SongFile(const std::string &path, unsigned int offset, unsigned int size, bool loops);		// the path from the root
	~SongFile();
	bool IsReady() const { return m_thread >= 0; }
	// Only for the mixer. NULL: it was not there in time. It stays until a later page is asked for
	const unsigned char *Get(unsigned int page);

private:
	enum { NOTHING = 0xFFFFFFFF };
	struct Page { unsigned char *m_data; volatile unsigned int m_number; };
	static int Run(unsigned int size, void *argument);
	bool ReadNext();
	bool Read(unsigned int place, void *data, unsigned int size);
	const Page *Find(unsigned int page) const;

	std::string m_path;
	unsigned int m_offset, m_size, m_numPages, m_numSleeps;
	bool m_loops;
	Page m_pages[COUNT];
	volatile unsigned int m_wanted;		// the page that is heard
	volatile bool m_isDone;
	int m_file, m_thread, m_news;		// m_news: the thread waits for it
};

// Before the program goes away: no song begins to read any more. Waits for the read that is under way, at most a second, and returns whether it ended
bool EndSongReads();
#endif
