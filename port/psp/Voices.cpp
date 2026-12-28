#include <algorithm>
#include <mutex>
#include <vector>
#include <pspaudio.h>
#include <pspkernel.h>
#include <pspsascore.h>
#include <psputility.h>
#include <psputils.h>
#include <stdio.h>
#include "floats.h"
#include "sleep.h"
#include "voices.h"
#include "../src/Port.h"

static SceSasCore __attribute__((aligned(64))) s_core;
static volatile bool s_isRunning, s_isClosed;
static volatile bool s_isLoaded;
static void (*s_prepare)();
static MixFunction s_mix;
static SceUID s_thread = -1;
static SceUID s_turn = -1;		// whoever has it knows that the hardware reads nothing
static unsigned int s_resting;		// voices that were stopped since the last period

// What a voice has. Each change is a call of the system, and most of the time nothing changes
struct Values { int m_pitch = -1, m_left = -1, m_right = -1; };
static Values s_values[NUM_VOICES];

bool HasVoices() { return s_isRunning; }
void WaitForVoices()
{
	if (s_turn < 0)
		return;
	sceKernelWaitSema(s_turn, 1, NULL);
	sceKernelSignalSema(s_turn, 1);
}
void CloseVoices()
{
	s_isClosed = true;
	s_isRunning = false;
	WaitForVoices();
}

bool StartVoice(int voice, const void *data, unsigned int size, bool loops)
{
	if (s_resting >> voice & 1)
		return false;
	return __sceSasSetVoice(&s_core, voice, (void *)data, size, loops) >= 0 && __sceSasSetSimpleADSR(&s_core, voice, 0x000F, 0) >= 0 && __sceSasSetKeyOn(&s_core, voice) >= 0;
}
void StopVoice(int voice)
{
	__sceSasSetPause(&s_core, 1u << voice, 0);
	__sceSasSetVolume(&s_core, voice, 0, 0, 0, 0);
	__sceSasSetKeyOff(&s_core, voice);
	s_values[voice] = Values();
	s_resting |= 1u << voice;
}
void ChangeVoice(int voice, int pitch, int left, int right)
{
	Values &values = s_values[voice];
	pitch = std::max<int>(PSP_SAS_PITCH_MIN, std::min<int>(pitch, PSP_SAS_PITCH_MAX));
	left = std::min<int>(left, PSP_SAS_VOLUME_MAX);
	right = std::min<int>(right, PSP_SAS_VOLUME_MAX);
	if (values.m_pitch != pitch)
		__sceSasSetPitch(&s_core, voice, pitch);
	if (values.m_left != left || values.m_right != right)
		__sceSasSetVolume(&s_core, voice, left, right, 0, 0);
	values.m_pitch = pitch;
	values.m_left = left;
	values.m_right = right;
}
void PauseVoice(int voice, bool isPaused) { __sceSasSetPause(&s_core, 1u << voice, isPaused); }

// Under PSPLink this once did not come back, so nobody waits for it: until then, or without it, the processor mixes all sounds
static int Load(SceSize, void *)
{
	if (sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC) >= 0 && sceUtilityLoadModule(PSP_MODULE_AV_SASCORE) >= 0)
		s_isLoaded = true;
	else
		fprintf(stderr, "the sound hardware is not there, the processor mixes\n");
	return 0;
}

static bool s_hasBegun;
// Before a period: do the voices play it? After a sleep they begin anew
static bool AreReady()
{
	static unsigned int s_numSleeps;
	if (!s_isLoaded || s_isClosed)
		return false;
	if (s_hasBegun && s_numSleeps == GetNumSleeps())
		return s_isRunning;
	s_isRunning = false;
	const bool isAgain = s_hasBegun;
	s_hasBegun = true;
	s_numSleeps = GetNumSleeps();
	if (!GetExtraMemory())
		ForgetVoices();
	else if (isAgain)
		RefillVoices();
	s_resting = 0;
	std::fill(s_values, s_values + NUM_VOICES, Values());
	s_isRunning = __sceSasInit(&s_core, VOICE_PERIOD, NUM_VOICES, PSP_SAS_OUTPUTMODE_STEREO, VOICE_RATE) >= 0;
	return s_isRunning;
}

static int Play(SceSize, void *)
{
	AllowAllFloats();
	// One is played while the next one is made, and one waits
	enum { NUM_BUFFERS = 3, NUM_MIXED = VOICE_PERIOD / 2 };
	static short __attribute__((aligned(64))) s_buffers[NUM_BUFFERS][VOICE_PERIOD * 2];
	static short s_mixed[NUM_MIXED * 2];
	int last[2] = {};
	for (int next = 0; !s_isClosed; next = (next + 1) % NUM_BUFFERS)
	{
		if (IsAsleep())
		{
			s_isRunning = false;
			sceKernelDelayThread(50000);
			continue;
		}
		const bool hasVoices = AreReady();
		if (hasVoices)
			s_prepare();
		// The mixer works with half as many samples
		s_mix(s_mixed, NUM_MIXED);
		short *to = s_buffers[next];
		for (int i = 0; i < NUM_MIXED * 2; i += 2, to += 4)
		{
			const int left = s_mixed[i], right = s_mixed[i + 1];
			to[0] = (last[0] + left) >> 1;
			to[1] = (last[1] + right) >> 1;
			to[2] = last[0] = left;
			to[3] = last[1] = right;
		}
		sceKernelDcacheWritebackInvalidateRange(s_buffers[next], sizeof(s_buffers[next]));
		if (hasVoices)
		{
			sceKernelWaitSema(s_turn, 1, NULL);
			if (!s_isClosed && __sceSasCoreWithMix(&s_core, s_buffers[next], PSP_SAS_VOLUME_MAX, PSP_SAS_VOLUME_MAX) < 0)
				s_isRunning = false;
			sceKernelSignalSema(s_turn, 1);
			s_resting = 0;
		}
		// The other outputs of the system are mixed by the main processor, this one is not
		sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, s_buffers[next]);
	}
	s_isRunning = false;
	return 0;
}

int CountSoundDevices() { return 1; }
const char *GetSoundDeviceName(int device) { return device == 0 ? "Primary Sound Driver" : ""; }
void OnVoices(void (*prepare)()) { s_prepare = prepare; }
bool OpenSoundDevice(int, MixFunction mix, int)
{
	s_mix = mix;
	s_isClosed = s_hasBegun = false;
	if (sceAudioSRCChReserve(VOICE_PERIOD, VOICE_RATE, 2) < 0)
		return false;
	if (s_turn < 0)
	{
		s_turn = sceKernelCreateSema("voices", 0, 1, 1, NULL);
		const SceUID loader = sceKernelCreateThread("load voices", Load, 0x20, 0x2000, THREAD_ATTR_USER, NULL);
		if (loader >= 0)
			sceKernelStartThread(loader, 0, NULL);
	}
	s_thread = sceKernelCreateThread("sound", Play, 0x12, 0x8000, THREAD_ATTR_USER | THREAD_ATTR_VFPU, NULL);
	return s_thread >= 0 && sceKernelStartThread(s_thread, 0, NULL) >= 0;
}
void CloseSoundDevice()
{
	CloseVoices();
	sceKernelWaitThreadEnd(s_thread, NULL);
	sceKernelDeleteThread(s_thread);
	sceAudioSRCChRelease();
}

struct Part { char *m_start; unsigned int m_size; };
static std::vector<Part> s_parts;		// by their place
static std::mutex s_partsMutex;
char *TakeVoiceMemory(unsigned int size)
{
	char *extra = GetExtraMemory();
	if (!extra)
		return NULL;
	std::lock_guard<std::mutex> lock(s_partsMutex);
	size = (size + 63) & ~63;
	char *start = extra + EXTRA_MEMORY - VOICE_ROOM;
	for (size_t i = 0; ; i++)
	{
		char *end = i < s_parts.size() ? s_parts[i].m_start : extra + EXTRA_MEMORY;
		if (end - start >= (int)size)
		{
			s_parts.insert(s_parts.begin() + i, Part{ start, size });
			return start;
		}
		if (i == s_parts.size())
			return NULL;
		start = end + s_parts[i].m_size;
	}
}
void FreeVoiceMemory(char *memory)
{
	std::lock_guard<std::mutex> lock(s_partsMutex);
	for (size_t i = 0; i < s_parts.size(); i++)
		if (s_parts[i].m_start == memory)
		{
			s_parts.erase(s_parts.begin() + i);
			return;
		}
}
