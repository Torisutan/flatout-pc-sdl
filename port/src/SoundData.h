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

	unsigned int m_length = 0;		// samples
	unsigned int m_loopStart = 0, m_loopEnd = 0;	// the sample behind the last one
	int m_frequency = 44100, m_channels = 1;
};

// NULL when the data is something else. The WAV file is copied, the bank stays where it is
SoundSource *ReadWave(const void *data, unsigned int size);
SoundSource *ReadBank(const void *data, unsigned int size);
SoundSource *ReadVorbis(const void *data, unsigned int size);		// stays where it is, too

#endif
