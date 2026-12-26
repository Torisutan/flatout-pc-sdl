// A sound library that plays nothing. A channel counts as busy as long as its sound would last, because the game waits for some of them.
#include <vector>
#include <FMOD.h>
#include <windows.h>
#include "Port.h"

struct FSOUND_SAMPLE
{
	unsigned int m_length, m_mode;	// samples
	int m_frequency, m_volume, m_pan, m_priority;
};
struct FSOUND_STREAM { int m_channel; };
struct FMUSIC_MODULE { std::vector<FSOUND_SAMPLE> m_samples; };

struct Channel { bool m_used, m_endless, m_paused, m_reserved; unsigned int m_end; };
enum { NUM_CHANNELS = 64 };
static Channel s_channels[NUM_CHANNELS];

static bool IsBusy(const Channel &channel)
{
	return channel.m_used && (channel.m_endless || channel.m_paused || (int)(channel.m_end - GetClock()) > 0);
}
static int Play(int number, unsigned int time, bool endless, bool paused)
{
	if (number < 0)
	{
		for (int i = 0; i < NUM_CHANNELS && number < 0; i++)
		{
			if (!IsBusy(s_channels[i]) && !s_channels[i].m_reserved)
				number = i;
		}
		if (number < 0)
			return -1;
	}
	Channel &channel = s_channels[number % NUM_CHANNELS];
	channel.m_used = true;
	channel.m_endless = endless;
	channel.m_paused = paused;
	channel.m_end = GetClock() + time;
	return number;
}

static unsigned int Read32(const char *data) { unsigned int value; memcpy(&value, data, 4); return value; }
static unsigned int Read16(const char *data) { unsigned short value; memcpy(&value, data, 2); return value; }

extern "C"
{
FSOUND_STREAM *FSOUND_Stream_Create(FSOUND_STREAMCALLBACK, int, unsigned int, int, void *) { return NULL; }
FSOUND_STREAM *FSOUND_Stream_Open(const char *, unsigned int, int, int) { return new FSOUND_STREAM(); }
int FSOUND_Stream_GetOpenState(FSOUND_STREAM *) { return 0; }
int FSOUND_Stream_PlayEx(int channel, FSOUND_STREAM *stream, FSOUND_DSPUNIT *, signed char paused) { return stream->m_channel = Play(channel, 0, true, paused); }
int FSOUND_Stream_Play(int channel, FSOUND_STREAM *stream) { return stream->m_channel = Play(channel, 0, true, false); }
signed char FSOUND_Stream_Stop(FSOUND_STREAM *stream) { return FSOUND_StopSound(stream->m_channel); }
signed char FSOUND_Stream_Close(FSOUND_STREAM *stream) { delete stream; return 1; }
signed char FSOUND_Stream_SetBufferSize(int) { return 1; }

FSOUND_SAMPLE *FSOUND_Sample_Load(int, const char *data, unsigned int mode, int, int length)
{
	FSOUND_SAMPLE *sample = new FSOUND_SAMPLE();
	sample->m_mode = mode;
	sample->m_frequency = 44100;
	sample->m_volume = 255;
	sample->m_pan = 128;
	sample->m_priority = 128;
	if ((mode & FSOUND_LOADMEMORY) && length > 12 && !memcmp(data, "RIFF", 4))
	{
		int size = 2;
		for (int position = 12; position + 8 <= length; position += 8 + ((Read32(data + position + 4) + 1) & ~1u))
		{
			const char *chunk = data + position;
			if (!memcmp(chunk, "fmt ", 4) && position + 24 <= length)
			{
				sample->m_frequency = Read32(chunk + 12);
				size = Read16(chunk + 20);
			}
			else if (!memcmp(chunk, "data", 4))
				sample->m_length = Read32(chunk + 4) / (size ? size : 1);
		}
	}
	return sample;
}
unsigned int FSOUND_Sample_GetLength(FSOUND_SAMPLE *sample) { return sample->m_length; }
signed char FSOUND_Sample_GetDefaults(FSOUND_SAMPLE *sample, int *frequency, int *volume, int *pan, int *priority)
{
	if (frequency) *frequency = sample->m_frequency;
	if (volume) *volume = sample->m_volume;
	if (pan) *pan = sample->m_pan;
	if (priority) *priority = sample->m_priority;
	return 1;
}
signed char FSOUND_Sample_SetDefaults(FSOUND_SAMPLE *sample, int frequency, int volume, int pan, int priority)
{
	if (frequency != -1) sample->m_frequency = frequency;
	if (volume != -1) sample->m_volume = volume;
	if (pan != -1) sample->m_pan = pan;
	if (priority != -1) sample->m_priority = priority;
	return 1;
}
signed char FSOUND_Sample_SetMode(FSOUND_SAMPLE *sample, unsigned int mode) { sample->m_mode = mode; return 1; }
signed char FSOUND_Sample_SetMinMaxDistance(FSOUND_SAMPLE *, float, float) { return 1; }

FMUSIC_MODULE *FMUSIC_LoadSongEx(const char *, int, int, unsigned int, const int *, int) { return new FMUSIC_MODULE(); }
int FMUSIC_GetOpenState(FMUSIC_MODULE *) { return 0; }
signed char FMUSIC_FreeSong(FMUSIC_MODULE *module) { delete module; return 1; }
FSOUND_SAMPLE *FMUSIC_GetSample(FMUSIC_MODULE *, int) { return NULL; }

int FSOUND_PlaySoundEx(int channel, FSOUND_SAMPLE *sample, FSOUND_DSPUNIT *, signed char paused)
{
	unsigned int time = sample->m_frequency > 0 ? (unsigned long long)sample->m_length * 1000 / sample->m_frequency : 0;
	return Play(channel, time, sample->m_mode & FSOUND_LOOP_NORMAL, paused);
}
int FSOUND_PlaySound(int channel, FSOUND_SAMPLE *sample) { return FSOUND_PlaySoundEx(channel, sample, NULL, 0); }
signed char FSOUND_StopSound(int channel)
{
	if (channel >= 0)
		s_channels[channel % NUM_CHANNELS].m_used = false;
	return 1;
}
signed char FSOUND_SetPaused(int channel, signed char paused)
{
	if (channel >= 0)
		s_channels[channel % NUM_CHANNELS].m_paused = paused;
	return 1;
}
signed char FSOUND_SetReserved(int channel, signed char reserved)
{
	if (channel >= 0)
		s_channels[channel % NUM_CHANNELS].m_reserved = reserved;
	return 1;
}
signed char FSOUND_IsPlaying(int channel) { return channel >= 0 && IsBusy(s_channels[channel % NUM_CHANNELS]); }
signed char FSOUND_SetFrequency(int, int) { return 1; }
signed char FSOUND_SetCurrentPosition(int, unsigned int) { return 1; }
signed char FSOUND_SetVolume(int, int) { return 1; }
signed char FSOUND_SetVolumeAbsolute(int, int) { return 1; }
void FSOUND_3D_Listener_SetAttributes(const float *, const float *, float, float, float, float, float, float) {}
void FSOUND_3D_Listener_SetCurrent(int, int) {}
signed char FSOUND_3D_SetAttributes(int, const float *, const float *) { return 1; }
void FSOUND_Close() {}
signed char FSOUND_SetOutput(int) { return 1; }
int FSOUND_GetOutput() { return 0; }
int FSOUND_GetNumDrivers() { return 1; }
const char *FSOUND_GetDriverName(int) { return "No sound"; }
signed char FSOUND_SetDriver(int) { return 1; }
void FSOUND_SetSpeakerMode(unsigned int) {}
signed char FSOUND_SetMinHardwareChannels(int) { return 1; }
signed char FSOUND_SetMaxHardwareChannels(int) { return 1; }
signed char FSOUND_SetHWND(void *) { return 1; }
signed char FSOUND_Init(int, int, unsigned int) { return 1; }
void FSOUND_Update() {}
void FSOUND_SetSFXMasterVolume(int) {}
}
