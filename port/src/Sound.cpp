// The sound library of the game (FMOD 3) as far as the game uses it, with a mixer of its own. Levels, panning, Doppler effect and the choice
// of channels follow measurements of the original (tools/trace/soundprobe.py). The device is behind OpenSoundDevice.
//
// Without a device the sounds advance with the clock of the game, so that nothing waits for ever for the end of one.
#include <algorithm>
#include <atomic>
#include <math.h>
#include <mutex>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include <FMOD.h>
#include <windows.h>
#include "RecursiveLock.h"
#include "Port.h"
#include "SoundData.h"
#ifdef __PSP__
#include "VoiceData.h"
#include "../psp/sleep.h"
#include "../psp/voices.h"
#endif

struct Vector { float x, y, z; };
static Vector operator-(const Vector &a, const Vector &b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static float Dot(const Vector &a, const Vector &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float Length(const Vector &a) { return sqrtf(Dot(a, a)); }
static Vector ToVector(const float *p) { return p ? Vector{ p[0], p[1], p[2] } : Vector{ 0.0f, 0.0f, 0.0f }; }

struct FSOUND_SAMPLE
{
	SoundSource *m_source;
	unsigned int m_mode;
	int m_frequency, m_volume, m_pan, m_priority;
	float m_minDistance;
};

struct FSOUND_STREAM : FSOUND_SAMPLE
{
	int m_channel;
};

// Sound that the game makes piece by piece (the videos)
class CallbackSource : public SoundSource
{
public:
	void Get(unsigned int position, int &left, int &right) override
	{
		unsigned int piece = position / m_pieceLength;
		std::vector<short> &samples = m_pieces[piece & 1];
		if (m_numbers[piece & 1] != piece)
		{
			std::fill(samples.begin(), samples.end(), 0);
			m_numbers[piece & 1] = piece;
			m_callback(m_stream, &samples[0], samples.size() * 2, m_user);
		}
		const short *sample = &samples[position % m_pieceLength * m_channels];
		left = sample[0];
		right = sample[m_channels - 1];
	}

	FSOUND_STREAMCALLBACK m_callback;
	FSOUND_STREAM *m_stream;
	void *m_user;
	unsigned int m_pieceLength;
	std::vector<short> m_pieces[2];
	unsigned int m_numbers[2] = { 0xFFFFFFFF, 0xFFFFFFFF };
};

struct FMUSIC_MODULE { int m_unused; };

struct Channel
{
	const FSOUND_SAMPLE *m_sample;		// NULL: free
	SoundSource *m_source;
	int m_uses;							// the part of the handle that tells an old sound from the one that plays now
	bool m_paused, m_reserved, m_placed, m_absolute;
	int m_volume, m_pan, m_priority, m_frequency;
	Vector m_position, m_velocity;
	unsigned long long m_time;			// samples, 32 bits behind the point
	int m_gain[2];						// of 256
	float m_level[2], m_change[2];		// the level reaches the gain in 128 samples of 44100 Hz, however far it is
	int m_reached[2];					// the gain it goes to
	int m_rampLeft;
	int m_voice = 0;					// of the sound hardware, from 1 on
	int m_wait = 0;						// periods until it starts
	unsigned long long m_step = 0;		// its time goes on by this for each sample of the hardware
};
enum { NUM_CHANNELS = 64, INDEX_MASK = 0xFFF, USES_SHIFT = 12, MAX_USES = 0x7FFFF, MAX_LISTENERS = 4 };

struct Listener { Vector m_position, m_velocity, m_right; };

static RecursiveLock s_mutex;	// the device asks for samples from a thread of its own
#define LOCK() std::lock_guard<RecursiveLock> lock(s_mutex)
static Channel s_channels[NUM_CHANNELS];
static int s_nextChannel, s_masterVolume = 255, s_mixRate = 44100;
static Listener s_listeners[MAX_LISTENERS] = { { {}, {}, { 1.0f, 0.0f, 0.0f } } };
static int s_listener, s_numListeners = 1;
static bool s_hasDevice;
static unsigned int s_lastClock;
static FILE *s_file;
static unsigned int s_changes;		// something of a channel or a listener is another one now

static Channel *FindChannel(int handle)
{
	if (handle < 0 || (handle & INDEX_MASK) >= NUM_CHANNELS)
		return NULL;
	Channel &channel = s_channels[handle & INDEX_MASK];
	return channel.m_sample && channel.m_uses == handle >> USES_SHIFT ? &channel : NULL;
}

// Calls the function for one channel or for all of them
template <class Function> static signed char ForChannel(int handle, Function function)
{
	LOCK();
	s_changes++;
	if (handle == FSOUND_ALL)
	{
		for (Channel &channel : s_channels)
			function(channel);
		return 1;
	}
	Channel *channel = FindChannel(handle);
	if (channel)
		function(*channel);
	return channel != NULL;
}

// The gains, all numbers cut to integers where FMOD does it. Returns how much faster it is by its movement
static float UpdateChannel(Channel &channel)
{
	int volume = channel.m_volume, pan = channel.m_pan;
	float speed = 1.0f;
	if (!channel.m_absolute)
		volume = volume * s_masterVolume / 255;
	if (!(channel.m_sample->m_mode & FSOUND_2D))
	{
		pan = 128;
		if (channel.m_placed)
		{
			const Listener *listener = &s_listeners[0];
			for (int i = 1; i < s_numListeners; i++)
			{
				if (Length(channel.m_position - s_listeners[i].m_position) < Length(channel.m_position - listener->m_position))
					listener = &s_listeners[i];
			}
			Vector way = channel.m_position - listener->m_position;
			float distance = Length(way), minDistance = channel.m_sample->m_minDistance;
			if (distance > minDistance)
				volume = volume * (int)(255.0f * minDistance / distance + 0.001f) / 255;	// a distance that is only rounded up is none
			if (s_numListeners == 1 && distance > 0.0f)
				pan = std::min(255, 128 + (int)(128.001f * Dot(way, listener->m_right) / distance));
			// the change of the distance since a second ago
			float change = Length(way - (channel.m_velocity - listener->m_velocity)) - distance;
			speed = std::max(0.01f, 1.0f + change / 340.0f);
		}
	}
	int left = 255, right = 255;		// FSOUND_STEREOPAN
	if (pan >= 0)
	{
		left = (int)(16.0f * sqrtf((float)(255 - pan)));
		right = (int)(16.0f * sqrtf((float)pan));
	}
	channel.m_gain[0] = left * volume / 255;
	channel.m_gain[1] = right * volume / 255;
	return speed;
}

#ifndef INTEGER_SOUND
static void MixChannel(Channel &channel, float *buffer, int count)
{
	SoundSource &source = *channel.m_source;
	bool loop = channel.m_sample->m_mode & FSOUND_LOOP_NORMAL;
	const float speed = UpdateChannel(channel);
	unsigned long long step = (unsigned long long)((double)channel.m_frequency / (s_mixRate << source.m_shift) * speed * 4294967296.0);
	unsigned int end = loop ? source.m_loopEnd : source.m_length;
	if (channel.m_gain[0] != channel.m_reached[0] || channel.m_gain[1] != channel.m_reached[1])
	{
		channel.m_rampLeft = std::max(1, 128 * s_mixRate / 44100);
		for (int side = 0; side < 2; side++)
		{
			channel.m_reached[side] = channel.m_gain[side];
			channel.m_change[side] = (channel.m_gain[side] / 256.0f - channel.m_level[side]) / channel.m_rampLeft;
		}
	}
	for (int i = 0; i < count; i++)
	{
		unsigned int position = channel.m_time >> 32;
		if (position >= end)
		{
			if (!loop)
			{
				channel.m_sample = NULL;
				return;
			}
			position = source.m_loopStart + (position - end) % (end - source.m_loopStart);
			channel.m_time = (unsigned long long)position << 32 | (unsigned int)channel.m_time;
		}
		unsigned int next = position + 1 < end ? position + 1 : loop ? source.m_loopStart : position;
		float part = (unsigned int)channel.m_time * (1.0f / 4294967296.0f);
		int samples[2], following[2];
		source.Get(position, samples[0], samples[1]);
		source.Get(next, following[0], following[1]);
		bool ramp = channel.m_rampLeft > 0;
		if (ramp)
			channel.m_rampLeft--;
		for (int side = 0; side < 2; side++)
		{
			float &level = channel.m_level[side];
			level = ramp && channel.m_rampLeft ? level + channel.m_change[side] : channel.m_reached[side] / 256.0f;
			buffer[i * 2 + side] += (samples[side] + (following[side] - samples[side]) * part) * level;
		}
		channel.m_time += step;
	}
}
#else
// Samples of the source for one of the mixer, with 32 bits behind the point. The processor of the PSP has no double numbers, and divides 32 bits at a time
static unsigned long long GetStep(int frequency, unsigned int rate, float speed)
{
	if (frequency <= 0)
		return 0;
	unsigned long long step;
	if (rate < 65536)
	{
		const unsigned int whole = frequency / rate, rest = (frequency % rate) << 16, high = rest / rate, low = ((rest % rate) << 16) / rate;
		step = (unsigned long long)whole << 32 | high << 16 | low;
	}
	else
		step = ((unsigned long long)frequency << 32) / rate;
	if (speed == 1.0f)
		return step;
	return (step >> 8) * (unsigned int)(int)(std::min(speed, 100.0f) * 16777216.0f) >> 16;
}
// The same with integers and for a run of samples at a time. Louder and quieter goes in stairs of 8 samples
static void MixChannel(Channel &channel, int *buffer, int count, float speed)
{
	SoundSource &source = *channel.m_source;
	bool loop = channel.m_sample->m_mode & FSOUND_LOOP_NORMAL;
	// 32 bits behind the point from run to run, or loops that belong together drift apart. 16 are enough within one
	unsigned long long exactStep = GetStep(channel.m_frequency, s_mixRate << source.m_shift, speed);
	unsigned int step = (unsigned int)(exactStep >> 16), end = loop ? source.m_loopEnd : source.m_length;
	if (!step)
		return;
	if (channel.m_gain[0] != channel.m_reached[0] || channel.m_gain[1] != channel.m_reached[1])
	{
		channel.m_rampLeft = std::max(1, 128 * s_mixRate / 44100);
		for (int side = 0; side < 2; side++)
		{
			channel.m_reached[side] = channel.m_gain[side];
			channel.m_change[side] = (channel.m_gain[side] / 256.0f - channel.m_level[side]) / channel.m_rampLeft;
		}
	}
	if (!channel.m_reached[0] && !channel.m_reached[1] && channel.m_rampLeft <= 0 && source.m_canJump)
	{
		// Nothing of it is heard: only its time goes on
		const unsigned long long limit = (unsigned long long)end << 32, last = channel.m_time + exactStep * (count - 1);
		if (last >= limit && !loop)
		{
			channel.m_sample = NULL;
			return;
		}
		channel.m_time += exactStep * count;
		if (channel.m_time >= limit && loop)
		{
			const unsigned int position = source.m_loopStart + ((unsigned int)(channel.m_time >> 32) - end) % (end - source.m_loopStart);
			channel.m_time = (unsigned long long)position << 32 | (unsigned int)channel.m_time;
		}
		return;
	}
	while (count > 0)
	{
		unsigned int position = channel.m_time >> 32, part = (unsigned int)channel.m_time >> 16;
		if (position >= end)
		{
			if (!loop)
			{
				channel.m_sample = NULL;
				return;
			}
			position = source.m_loopStart + (position - end) % (end - source.m_loopStart);
			channel.m_time = (unsigned long long)position << 32 | (unsigned int)channel.m_time;
		}
		int size = count;
		if (channel.m_rampLeft > 0)
			size = std::min(size, std::min(channel.m_rampLeft, 8));
		int level[2];
		for (int side = 0; side < 2; side++)
		{
			if (channel.m_rampLeft > size)
				channel.m_level[side] += channel.m_change[side] * size;
			else
				channel.m_level[side] = channel.m_reached[side] / 256.0f;
			level[side] = (int)(channel.m_level[side] * 4096.0f);
		}
		bool isSilent = !level[0] && !level[1];
		const short *left, *right;
		int stride;
		unsigned int run = std::min(source.GetRun(position, left, right, stride, !isSilent), end - position);
		if (run >= 2)
		{
			// up to the last one that still has a neighbour, but not further than the time can count here
			unsigned int most = (std::min(run - 1, 32767u) << 16) - part;
			size = std::min(size, (int)((most + step - 1) / step));
			unsigned int at = part;
			const int shift = stride - 1;		// one or two sides lie next to each other
			if (isSilent)
				;
			else if (left == right)
			{
				for (int i = 0; i < size; i++, at += step)
				{
					const short *a = left + ((at >> 16) << shift);
					int sample = a[0] + ((a[stride] - a[0]) * (int)((at & 0xFFFF) >> 1) >> 15);
					buffer[i * 2] += sample * level[0] >> 8;
					buffer[i * 2 + 1] += sample * level[1] >> 8;
				}
			}
			else
			{
				for (int i = 0; i < size; i++, at += step)
				{
					int place = (at >> 16) << shift, fraction = (at & 0xFFFF) >> 1;
					const short *a = left + place, *b = right + place;
					buffer[i * 2] += (a[0] + ((a[stride] - a[0]) * fraction >> 15)) * level[0] >> 8;
					buffer[i * 2 + 1] += (b[0] + ((b[stride] - b[0]) * fraction >> 15)) * level[1] >> 8;
				}
			}
		}
		else
		{
			// one sample over an edge
			int samples[2], following[2];
			size = 1;
			source.Get(position, samples[0], samples[1]);
			source.Get(position + 1 < end ? position + 1 : loop ? source.m_loopStart : position, following[0], following[1]);
			for (int side = 0; side < 2; side++)
				buffer[side] += (samples[side] + ((following[side] - samples[side]) * (int)(part >> 1) >> 15)) * level[side] >> 8;
		}
		channel.m_time += exactStep * size;
		channel.m_rampLeft = std::max(0, channel.m_rampLeft - size);
		buffer += size * 2;
		count -= size;
	}
}
#ifdef __PSP__
static bool IsForVoices(const Channel &channel)
{
	unsigned int size;
	return HasVoices() && channel.m_source->GetVoice(size);
}
// The channel that has the voice, NULL: it is free
static struct { Channel *m_channel; int m_uses; bool m_isPaused; } s_voices[NUM_VOICES];
static void FreeVoice(int voice)
{
	Channel *channel = s_voices[voice].m_channel;
	if (channel && channel->m_uses == s_voices[voice].m_uses)
		channel->m_voice = 0;
	s_voices[voice].m_channel = NULL;
	StopVoice(voice);
}
// Before each period of the hardware: it plays the channels, and here only their time goes on
static void PrepareVoices()
{
	static unsigned int s_lastSleeps, s_lastChanges;
	LOCK();
	const bool isChanged = s_lastChanges != s_changes;		// for most periods nothing is, as pictures take longer
	s_lastChanges = s_changes;
	if (s_lastSleeps != GetNumSleeps())
	{
		s_lastSleeps = GetNumSleeps();		// it knows of nothing any more
		for (int voice = 0; voice < NUM_VOICES; voice++)
			if (s_voices[voice].m_channel)
				FreeVoice(voice);
	}
	for (int voice = 0; voice < NUM_VOICES; voice++)
	{
		const Channel *channel = s_voices[voice].m_channel;
		if (channel && (!channel->m_sample || channel->m_uses != s_voices[voice].m_uses || channel->m_voice != voice + 1 || !IsForVoices(*channel)))
			FreeVoice(voice);
	}
	for (Channel &channel : s_channels)
	{
		unsigned int size;
		const unsigned char *data = channel.m_sample ? (const unsigned char *)channel.m_source->GetVoice(size) : NULL;
		if (!data)
			continue;
		const int number = channel.m_voice - 1;
		if (channel.m_paused)
		{
			if (number >= 0 && !s_voices[number].m_isPaused)
				PauseVoice(number, s_voices[number].m_isPaused = true);
			continue;
		}
		if (number >= 0 && s_voices[number].m_isPaused)
			PauseVoice(number, s_voices[number].m_isPaused = false);
		SoundSource &source = *channel.m_source;
		const bool loops = channel.m_sample->m_mode & FSOUND_LOOP_NORMAL;
		if (isChanged || !channel.m_step)
		{
			const float speed = UpdateChannel(channel);
			channel.m_step = GetStep(channel.m_frequency, VOICE_RATE << source.m_shift, speed);
		}
		const unsigned long long step = channel.m_step;
		int voice = number;
		if (voice < 0 && channel.m_time >> 32 < source.m_length)
		{
			// A free one, or that of a quieter channel
			int least = std::max(channel.m_gain[0], channel.m_gain[1]);
			bool isFree = false;
			for (int i = 0; i < NUM_VOICES && !isFree; i++)
			{
				const Channel *other = s_voices[i].m_channel;
				const int volume = other ? std::max(other->m_gain[0], other->m_gain[1]) : -1;
				if (volume < least)
				{
					least = volume;
					voice = i;
				}
				isFree = !other;
			}
			if (voice >= 0 && s_voices[voice].m_channel)
				FreeVoice(voice);		// it is quiet from the next period on, and this channel gets it then
			// A loop comes back to where it was started, so that has to be its start. The game lets some of them begin elsewhere, so that they do not sound as one
			if (loops && channel.m_time)
			{
				channel.m_wait = (1023 - ((unsigned int)(channel.m_time >> 32) & 1023)) >> 8;
				channel.m_time = 0;
			}
			if (voice >= 0 && channel.m_wait > 0)
			{
				channel.m_wait--;
				continue;
			}
			const unsigned int start = loops ? 0 : (unsigned int)(channel.m_time >> 32) / VOICE_SAMPLES * VOICE_BLOCK;
			if (voice >= 0 && start < size && StartVoice(voice, data + start, size - start, loops))
			{
				s_voices[voice] = { &channel, channel.m_uses, false };
				channel.m_voice = voice + 1;
			}
			else
				voice = -1;
		}
		if (voice >= 0)
			ChangeVoice(voice, (int)((step + (1 << 19)) >> 20), channel.m_gain[0] * 16, channel.m_gain[1] * 16);
		channel.m_time += step * VOICE_PERIOD;
		if (channel.m_time >> 32 >= source.m_length)
		{
			if (loops)
				channel.m_time = (unsigned long long)((unsigned int)(channel.m_time >> 32) % source.m_length) << 32 | (unsigned int)channel.m_time;
			else
				channel.m_sample = NULL;		// the voice has ended, or does within the last block
		}
	}
}
#else
static bool IsForVoices(const Channel &) { return false; }
#endif
// Up to 44 sounds play at a time, and a third of them is covered by the louder ones. The quietest that together have a thirtieth of the volume of all become silent
static void MixChannels(int *buffer, int count)
{
	Channel *channels[NUM_CHANNELS];
	float speeds[NUM_CHANNELS];
	int volumes[NUM_CHANNELS], number = 0, all = 0;
	for (Channel &channel : s_channels)
	{
		if (!channel.m_sample || channel.m_paused || IsForVoices(channel))
			continue;
		const float speed = UpdateChannel(channel);
		const int volume = std::max(channel.m_gain[0], channel.m_gain[1]);
		int place = number++;
		for (; place > 0 && volumes[place - 1] > volume; place--)
		{
			channels[place] = channels[place - 1];
			speeds[place] = speeds[place - 1];
			volumes[place] = volumes[place - 1];
		}
		channels[place] = &channel;
		speeds[place] = speed;
		volumes[place] = volume;
		all += volume;
	}
	int left = all / 30;
	for (int i = 0; i < number; i++)
	{
		left -= volumes[i];
		if (left >= 0)
			channels[i]->m_gain[0] = channels[i]->m_gain[1] = 0;
		MixChannel(*channels[i], buffer, count, speeds[i]);
	}
}
#endif

// Fills the buffer with samples for two sides, from -1 to 1
static std::atomic<bool> s_hasFocus(true);
static bool s_ended;
// The program can end at any time, as when the connection to the X server breaks. The thread of the device goes on until the last moment and must not mix what is being cleared away
static void EndMixing()
{
#ifdef __PSP__
	CloseVoices();
#endif
	LOCK();
	s_ended = true;
}
void SetSoundFocus(bool focus) { s_hasFocus = focus; }

static void Mix(MixSample *samples, int count)
{
	LOCK();
#ifdef INTEGER_SOUND
	enum { MOST = 512 };
	static int buffer[MOST * 2];
	for (; count > MOST; count -= MOST, samples += MOST * 2)
		Mix(samples, MOST);
#else
	float *buffer = samples;
#endif
	std::fill(buffer, buffer + count * 2, 0);
#ifdef INTEGER_SOUND
	if (!s_ended)
		MixChannels(buffer, count);
	for (int i = 0; i < count * 2; i++)
		samples[i] = s_hasFocus ? std::max(-32768, std::min(32767, buffer[i] >> 4)) : 0;
#else
	for (Channel &channel : s_channels)
	{
		if (channel.m_sample && !channel.m_paused && !s_ended)
			MixChannel(channel, buffer, count);
	}
	for (int i = 0; i < count * 2; i++)
		buffer[i] = s_hasFocus ? std::max(-1.0f, std::min(1.0f, buffer[i] / 32768.0f)) : 0.0f;
#endif
}

static void Advance()
{
	if (s_hasDevice)
		return;
	LOCK();
	MixSample buffer[1024];
	unsigned int now = GetClock();
	int count = std::min(now - s_lastClock, s_file ? 60000u : 1000u) * s_mixRate / 1000;
	s_lastClock = now;
	for (; count > 0; count -= 512)
	{
		int size = std::min(count, 512);
		Mix(buffer, size);
		if (s_file)
			fwrite(buffer, sizeof(MixSample) * 2, size, s_file);
	}
}

static int Play(int number, const FSOUND_SAMPLE *sample, bool paused)
{
	LOCK();
	Advance();
	if (!sample || !sample->m_source)
		return -1;
	int index = number >= 0 ? number & INDEX_MASK : -1;
	if (index < 0)
	{
		// a free channel, else the one that matters least
		int priority = sample->m_priority;
		for (int i = 0; i < NUM_CHANNELS; i++)
		{
			int candidate = (s_nextChannel + i) % NUM_CHANNELS;
			const Channel &channel = s_channels[candidate];
			if (channel.m_reserved)
				continue;
			if (!channel.m_sample)
			{
				index = candidate;
				break;
			}
			if (channel.m_priority < priority || (channel.m_priority == priority && index < 0))
			{
				index = candidate;
				priority = channel.m_priority;
			}
		}
	}
	if (index < 0 || index >= NUM_CHANNELS)
		return -1;
	s_nextChannel = (index + 1) % NUM_CHANNELS;
	s_changes++;
	Channel &channel = s_channels[index];
	int uses = channel.m_uses % MAX_USES + 1;
	bool reserved = channel.m_reserved;
	channel = Channel();
	channel.m_sample = sample;
	channel.m_source = sample->m_source;
	channel.m_uses = uses;
	channel.m_reserved = reserved;
	channel.m_paused = paused;
	channel.m_volume = sample->m_volume;
	channel.m_pan = sample->m_pan;
	channel.m_priority = sample->m_priority;
	channel.m_frequency = sample->m_frequency;
	return uses << USES_SHIFT | index;
}

static void SetDefaults(FSOUND_SAMPLE &sample, SoundSource *source, unsigned int mode)
{
	sample.m_source = source;
	sample.m_mode = mode;
	sample.m_frequency = source->m_frequency;
	sample.m_volume = 255;
	sample.m_pan = source->m_channels == 2 ? -1 : 128;
	sample.m_priority = 255;
	sample.m_minDistance = 1.0f;
}

static int LimitVolume(int volume) { return std::max(0, std::min(255, volume)); }

static int s_output = 2;	// 2 is Direct Sound in FMOD and SDL here, 0 no sound; the others are not there
static int s_driver;

extern "C"
{
FSOUND_STREAM *FSOUND_Stream_Create(FSOUND_STREAMCALLBACK callback, int length, unsigned int mode, int frequency, void *user)
{
	CallbackSource *source = new CallbackSource;
	source->m_channels = mode & FSOUND_STEREO ? 2 : 1;
	source->m_frequency = frequency;
	source->m_length = 0xFFFFFFFF;
	source->m_callback = callback;
	source->m_user = user;
	source->m_pieceLength = std::max(1, length / (2 * source->m_channels));
	for (std::vector<short> &piece : source->m_pieces)
		piece.resize(source->m_pieceLength * source->m_channels);
	FSOUND_STREAM *stream = new FSOUND_STREAM();
	SetDefaults(*stream, source, FSOUND_2D);
	stream->m_channel = -1;
	source->m_stream = stream;
	return stream;
}
FSOUND_STREAM *FSOUND_Stream_Open(const char *data, unsigned int mode, int offset, int length)
{
	SoundSource *source = NULL;
	if (mode & FSOUND_LOADMEMORY)
	{
		source = ReadVorbis(data, length);
		if (!source)
			source = ReadBank(data, length);
		if (!source)
			source = ReadWave(data, length);
	}
#ifdef __PSP__
	else
		source = ReadSong(data, offset, length, mode & FSOUND_LOOP_NORMAL);
#endif
	if (!source)
		return NULL;
	FSOUND_STREAM *stream = new FSOUND_STREAM();
	SetDefaults(*stream, source, mode | FSOUND_2D);
	stream->m_channel = -1;
	return stream;
}
int FSOUND_Stream_GetOpenState(FSOUND_STREAM *stream) { return stream ? 0 : -1; }
int FSOUND_Stream_PlayEx(int channel, FSOUND_STREAM *stream, FSOUND_DSPUNIT *, signed char paused)
{
	return stream ? stream->m_channel = Play(channel, stream, paused) : -1;
}
int FSOUND_Stream_Play(int channel, FSOUND_STREAM *stream) { return FSOUND_Stream_PlayEx(channel, stream, NULL, 0); }
signed char FSOUND_Stream_Stop(FSOUND_STREAM *stream) { return stream && FSOUND_StopSound(stream->m_channel); }
signed char FSOUND_Stream_Close(FSOUND_STREAM *stream)
{
	if (stream)
	{
		FSOUND_Stream_Stop(stream);		// the mixer does not know it any more
		delete stream->m_source;		// may wait for the memory stick on the PSP
		delete stream;
	}
	return 1;
}
signed char FSOUND_Stream_SetBufferSize(int) { return 1; }

FSOUND_SAMPLE *FSOUND_Sample_Load(int, const char *data, unsigned int mode, int, int length)
{
	SoundSource *source = mode & FSOUND_LOADMEMORY ? ReadWave(data, length) : NULL;
	if (!source)
		return NULL;
	FSOUND_SAMPLE *sample = new FSOUND_SAMPLE();
	SetDefaults(*sample, source, mode);
	return sample;
}
void FSOUND_Sample_Free(FSOUND_SAMPLE *sample)
{
	LOCK();
	for (Channel &channel : s_channels)
	{
		if (channel.m_sample == sample)
			channel.m_sample = NULL;
	}
#ifdef __PSP__
	unsigned int size;
	if (sample->m_source->GetVoice(size))
		WaitForVoices();		// the place of its data can go to another one
#endif
	delete sample->m_source;
	delete sample;
}
unsigned int FSOUND_Sample_GetLength(FSOUND_SAMPLE *sample) { return sample->m_source->m_length << sample->m_source->m_shift; }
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
	LOCK();
	if (frequency != -1) sample->m_frequency = frequency;
	if (volume != -1) sample->m_volume = LimitVolume(volume);
	if (pan != -1) sample->m_pan = pan;
	if (priority != -1) sample->m_priority = priority;
	return 1;
}
signed char FSOUND_Sample_SetMode(FSOUND_SAMPLE *sample, unsigned int mode) { LOCK(); s_changes++; sample->m_mode = mode; return 1; }
signed char FSOUND_Sample_SetMinMaxDistance(FSOUND_SAMPLE *sample, float distance, float) { LOCK(); s_changes++; sample->m_minDistance = distance; return 1; }

// Banks with all samples: the game has the code but no such file
FMUSIC_MODULE *FMUSIC_LoadSongEx(const char *, int, int, unsigned int, const int *, int) { return NULL; }
int FMUSIC_GetOpenState(FMUSIC_MODULE *) { return -1; }
signed char FMUSIC_FreeSong(FMUSIC_MODULE *) { return 1; }
FSOUND_SAMPLE *FMUSIC_GetSample(FMUSIC_MODULE *, int) { return NULL; }

int FSOUND_PlaySoundEx(int channel, FSOUND_SAMPLE *sample, FSOUND_DSPUNIT *, signed char paused) { return Play(channel, sample, paused); }
int FSOUND_PlaySound(int channel, FSOUND_SAMPLE *sample) { return Play(channel, sample, false); }
signed char FSOUND_StopSound(int channel) { return ForChannel(channel, [](Channel &c) { c.m_sample = NULL; }); }
signed char FSOUND_SetPaused(int channel, signed char paused) { return ForChannel(channel, [=](Channel &c) { c.m_paused = paused; }); }
signed char FSOUND_SetReserved(int channel, signed char reserved) { return ForChannel(channel, [=](Channel &c) { c.m_reserved = reserved; }); }
signed char FSOUND_IsPlaying(int channel) { LOCK(); Advance(); return FindChannel(channel) != NULL; }
signed char FSOUND_SetFrequency(int channel, int frequency) { return ForChannel(channel, [=](Channel &c) { c.m_frequency = std::max(frequency, 100); }); }
signed char FSOUND_SetCurrentPosition(int channel, unsigned int position)
{
	return ForChannel(channel, [=](Channel &c) { c.m_time = (unsigned long long)position << 32 >> c.m_source->m_shift; });
}
signed char FSOUND_SetVolume(int channel, int volume)
{
	return ForChannel(channel, [=](Channel &c) { c.m_volume = LimitVolume(volume); c.m_absolute = false; });
}
signed char FSOUND_SetVolumeAbsolute(int channel, int volume)
{
	return ForChannel(channel, [=](Channel &c) { c.m_volume = LimitVolume(volume); c.m_absolute = true; });
}

void FSOUND_3D_Listener_SetAttributes(const float *position, const float *velocity, float fx, float fy, float fz, float tx, float ty, float tz)
{
	LOCK();
	s_changes++;
	Listener &listener = s_listeners[s_listener];
	listener.m_position = ToVector(position);
	listener.m_velocity = ToVector(velocity);
	Vector right = { ty * fz - tz * fy, tz * fx - tx * fz, tx * fy - ty * fx };
	float length = Length(right);
	if (length > 0.0f)
		listener.m_right = { right.x / length, right.y / length, right.z / length };
}
void FSOUND_3D_Listener_SetCurrent(int current, int count)
{
	LOCK();
	s_listener = std::max(0, std::min<int>(current, MAX_LISTENERS - 1));
	s_numListeners = std::max(1, std::min<int>(count, MAX_LISTENERS));
}
signed char FSOUND_3D_SetAttributes(int channel, const float *position, const float *velocity)
{
	return ForChannel(channel, [=](Channel &c)
	{
		c.m_position = ToVector(position);
		c.m_velocity = ToVector(velocity);
		c.m_placed = position != NULL;
	});
}

void FSOUND_Close()
{
	if (s_hasDevice)
		CloseSoundDevice();
	s_hasDevice = false;
	LOCK();
	for (Channel &channel : s_channels)
		channel.m_sample = NULL;
	if (s_file)
		fclose(s_file);
	s_file = NULL;
}
signed char FSOUND_SetOutput(int output) { s_output = output == 0 ? 0 : output == -1 || output == 2 ? 2 : 1; return 1; }
int FSOUND_GetOutput() { return s_output; }
int FSOUND_GetNumDrivers() { return s_output == 0 ? 1 : s_output == 2 ? CountSoundDevices() : 0; }
const char *FSOUND_GetDriverName(int driver) { return s_output == 0 ? "NoSound" : GetSoundDeviceName(driver); }
signed char FSOUND_SetDriver(int driver) { s_driver = driver; return 1; }
void FSOUND_SetSpeakerMode(unsigned int) {}
signed char FSOUND_SetMinHardwareChannels(int) { return 1; }
signed char FSOUND_SetMaxHardwareChannels(int) { return 1; }
signed char FSOUND_SetHWND(void *) { return 1; }
signed char FSOUND_Init(int mixRate, int, unsigned int)
{
#ifdef INTEGER_SOUND
	mixRate = std::min(mixRate, 22050);
#endif
	s_mixRate = mixRate;
	s_lastClock = GetClock();
	static const int registered = atexit(EndMixing);	// so late that it comes before the destructors of everything that is mixed
	(void)registered;
#ifdef __PSP__
	OnVoices(PrepareVoices);
#endif
	s_hasDevice = !IsReplay() && s_output && OpenSoundDevice(mixRate, Mix, s_driver);
	const char *file = getenv("FO_SOUND");		// a replay writes what it plays as 32-bit floats for two sides
	if (file && !s_hasDevice)
		s_file = fopen(file, "wb");
	return 1;
}
void FSOUND_Update() { Advance(); }
void FSOUND_SetSFXMasterVolume(int volume) { LOCK(); s_changes++; s_masterVolume = LimitVolume(volume); }
}
