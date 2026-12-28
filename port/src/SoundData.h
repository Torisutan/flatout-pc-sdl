// Sounds of the game in memory: WAV files, and the music as Ogg Vorbis or as FSB banks. Editions of the game differ in that.
#ifndef PORT_SOUNDDATA_H
#define PORT_SOUNDDATA_H

#include <vector>

// Something that gives samples by their number, always as two sides
class SoundSource
{
public:
	virtual ~SoundSource() {}
	virtual void Get(unsigned int position, int &left, int &right) = 0;
	// The samples that lie in memory from there on, every step-th one. The number of them, 0: use Get. They stay until the next call.
	// Not needed: only the number counts
	virtual unsigned int GetRun(unsigned int, const short *&, const short *&, int &, bool isNeeded = true) { return 0; }

	// What the sound hardware of the PSP can play, see voices.h. NULL: only the mixer can
	virtual const void *GetVoice(unsigned int &) { return NULL; }

	unsigned int m_length = 0;		// samples
	unsigned int m_loopStart = 0, m_loopEnd = 0;	// the sample behind the last one
	int m_frequency = 44100, m_channels = 1;
	bool m_canJump = false;			// any place can be asked for next. A song is read from the file bit by bit
	int m_shift = 0;				// 1: only every second sample is there, the lengths above count these. The frequency is that of the file
};

// NULL when the data is something else. The WAV file is copied, the bank stays where it is
SoundSource *ReadWave(const void *data, unsigned int size);
SoundSource *ReadBank(const void *data, unsigned int size);
#ifdef __PSP__
// A song that --psp-data has packed, from a part of a file. NULL: it is something else
SoundSource *ReadSong(const char *name, unsigned int offset, unsigned int size, bool loops);
#endif
SoundSource *ReadVorbis(const void *data, unsigned int size);		// stays where it is, too

#endif
