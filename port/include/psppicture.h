// Pictures and sounds for the PSP, port/psp/Renderer.cpp, port/src/PspPicture.cpp and port/src/SoundData.cpp
#ifndef PSPPICTURE_H
#define PSPPICTURE_H

struct IDirect3DTexture9;
typedef void (*ReadBytes)(void *file, void *to, int size);

// A level of a compressed picture that the chip gets smaller, straight out of the file and a few rows at a time: as a whole it takes up to 512 KB in one
// piece, which there may not be after the first race. False: nothing is read, the game has to fill the level. In port/psp/Renderer.cpp
bool PortReadPicture(IDirect3DTexture9 *texture, unsigned int level, ReadBytes read, void *file);

// What --psp-data has made of a picture beside it, in a file with the ending psp: the 128 bytes before the picture of the game, then this for a texture with
// all levels and for one with only the largest, then the bytes of both, each followed by one with half the width and height for when the memory is full
struct ReadyPicture
{
	unsigned int m_offset, m_size, m_smallSize;		// m_size 0: there is none, the game has to read its own
	unsigned short m_width, m_height;
	unsigned int m_format;
};
enum { READY_HEADER = 128, READY_START = READY_HEADER + 2 * sizeof(ReadyPicture) };
// False: nothing is drawn, as in a recording without pictures
bool PortTakesPictures();
// Fills the texture with it, the file is at its start
void PortTakePicture(IDirect3DTexture9 *texture, const ReadyPicture &ready, ReadBytes read, void *file);

// Makes such a file out of one of the game. Returns its size and writes no more than there is room for, 0: nothing to gain
// hasWhole: also for a texture with only the largest level
unsigned int PortPackPicture(const char *file, unsigned int size, bool hasWhole, char *to, unsigned int room);

// A WAV file as the PSP keeps it, in place of the one of the game: this, then the blocks of ADPCM
struct ReadySound
{
	unsigned int m_magic, m_size;
	unsigned int m_fileLength, m_length;	// samples, before and after the higher ones were taken away
	int m_frequency, m_channels, m_shift;
};
enum { READY_SOUND = 0x31575350, READY_VOICE = 0x31565350 };	// the second one: see VoiceData.h, for sounds with one side
unsigned int PortPackSound(const char *file, unsigned int size, char *to, unsigned int room);	// 0: it stays as it is

#endif
