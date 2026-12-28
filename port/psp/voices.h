// The sound hardware, Voices.cpp: the library of the system for 32 voices (sceSasCore), which runs on the second processor.
// It adds them to what the mixer makes, the song. This is also the sound device of the PSP, see Port.h.
#ifndef PORT_PSP_VOICES_H
#define PORT_PSP_VOICES_H

enum { NUM_VOICES = 32, VOICE_PERIOD = 512, VOICE_RATE = 44100 };	// each period the voices take new values, 11.6 ms

// Before the device is opened. The function is called from the thread of the sound before each period, it may use those below
void OnVoices(void (*prepare)());
bool HasVoices();						// they play
void WaitForVoices();					// until the period that is being made is done
void CloseVoices();						// no period begins any more

// The data has to lie in memory from GetVoiceMemory. Returns false when the voice is still ending, then later once more
bool StartVoice(int voice, const void *data, unsigned int size, bool loops);
void StopVoice(int voice);
void ChangeVoice(int voice, int pitch, int left, int right);	// pitch: 4096 for 44100 samples a second. Loudest: 4096
void PauseVoice(int voice, bool isPaused);

// Memory for the sounds, at the end of the extra one. It is empty after a sleep. NULL: no room
enum { VOICE_ROOM = 1900 << 10 };
char *TakeVoiceMemory(unsigned int size);
void FreeVoiceMemory(char *memory);

// In SoundData.cpp: writes all sounds into that memory again
void RefillVoices();
void ForgetVoices();	// it is not there any more

#endif
