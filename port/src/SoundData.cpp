#include <algorithm>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "Port.h"
#include "SoundData.h"
#include "psppicture.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#ifdef __PSP__
#include <mutex>
#include "tempfile.h"
#include <pspintrman.h>
#include <pspiofilemgr.h>
#include <unistd.h>
#include "../psp/sleep.h"
#include "../psp/songfile.h"
#endif

static unsigned int Read32(const unsigned char *data) { return data[0] | data[1] << 8 | data[2] << 16 | (unsigned int)data[3] << 24; }
static unsigned int Read16(const unsigned char *data) { return data[0] | data[1] << 8; }

class WaveSource : public SoundSource
{
public:
	WaveSource() { m_canJump = true; }
	void Get(unsigned int position, int &left, int &right) override
	{
#ifdef __PSP__
		if (m_samples.empty())
		{
			left = right = 0;
			return;
		}
#endif
		left = m_samples[position * m_channels];
		right = m_channels == 2 ? m_samples[position * 2 + 1] : left;
	}
	unsigned int GetRun(unsigned int position, const short *&left, const short *&right, int &step, bool isNeeded) override
	{
		unsigned int count = m_samples.size() / m_channels;
		if (position >= count)
			return 0;
		left = &m_samples[position * m_channels];
		right = left + m_channels - 1;
		step = m_channels;
		return count - position;
	}

	std::vector<short> m_samples;
	// They are read from the file in memory instead, as there is not much of it
	int GetRaw(unsigned int i) const { return m_bits == 16 ? (short)(m_raw[i * 2] | m_raw[i * 2 + 1] << 8) : (m_raw[i] - 128) * 256; }
	int GetSample(unsigned int i) const
	{
		if (!m_shift)
			return GetRaw(i);
		// Half as many samples take half of the memory. What is too high for them is taken away
		static const int FILTER[4] = { 16, 9, 0, -1 };
		const int side = i % m_channels, at = i / m_channels * 2;
		int sum = FILTER[0] * GetRaw(at * m_channels + side);
		for (int k = 1; k < 4; k++)
			if (FILTER[k])
				sum += FILTER[k] * (GetRaw(std::max(at - k, 0) * m_channels + side) + GetRaw(std::min(at + k, m_last) * m_channels + side));
		return std::max(-32768, std::min(32767, sum >> 5));
	}
	const unsigned char *m_raw = NULL;
	int m_bits = 0, m_last = 0;
};

static const short s_steps[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
	130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707,
	1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
	16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
static const signed char s_changes[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

// IMA ADPCM in blocks of 36 bytes per side for 64 samples: the first sample and the step, then the sides take turns every 4 bytes
class AdpcmSource : public SoundSource
{
public:
	AdpcmSource() { m_canJump = true; }
	enum { BLOCK_SAMPLES = 64, BLOCK_SIZE = 36 };

	void Get(unsigned int position, int &left, int &right) override
	{
		unsigned int number = position / BLOCK_SAMPLES;
		Block &block = m_blocks[number & 1];
		if (block.m_number != number)
			Decode(block, number);
		left = block.m_samples[0][position % BLOCK_SAMPLES];
		right = block.m_samples[m_channels - 1][position % BLOCK_SAMPLES];
	}
	unsigned int GetRun(unsigned int position, const short *&left, const short *&right, int &step, bool isNeeded) override
	{
		int a, b;
		if (isNeeded)
			Get(position, a, b);
		const Block &block = m_blocks[position / BLOCK_SAMPLES & 1];
		left = block.m_samples[0] + position % BLOCK_SAMPLES;
		right = block.m_samples[m_channels - 1] + position % BLOCK_SAMPLES;
		step = 1;
		return BLOCK_SAMPLES - position % BLOCK_SAMPLES;
	}

	const unsigned char *m_data;

protected:
	virtual const unsigned char *GetBlock(unsigned int number) { return m_data + number * BLOCK_SIZE * m_channels; }
	static void Advance(int code, int &sample, int &index)
	{
		int step = s_steps[index], change = step >> 3;
		if (code & 4) change += step;
		if (code & 2) change += step >> 1;
		if (code & 1) change += step >> 2;
		sample = std::max(-32768, std::min(32767, code & 8 ? sample - change : sample + change));
		index = std::max(0, std::min(88, index + s_changes[code & 7]));
	}

private:
	// What Advance does for each step and code: how far the sample moves in the upper 20 bits, and where the row of the next step is in the lower 12
	struct Moves
	{
		Moves()
		{
			for (int index = 0; index < 89; index++)
				for (int code = 0; code < 16; code++)
				{
					int sample = 0, next = index;
					Advance(code, sample, next);
					int step = s_steps[index], change = (step >> 3) + (code & 4 ? step : 0) + (code & 2 ? step >> 1 : 0) + (code & 1 ? step >> 2 : 0);
					m_moves[index * 16 + code] = (code & 8 ? -change : change) * 4096 + next * 16;
				}
		}
		int m_moves[89 * 16];
	};
	struct Block { unsigned int m_number = 0xFFFFFFFF; short m_samples[2][BLOCK_SAMPLES]; };

	void Decode(Block &block, unsigned int number)
	{
		const unsigned char *data = GetBlock(number);
		if (!data)
		{
			memset(block.m_samples, 0, sizeof(block.m_samples));
			return;
		}
		block.m_number = number;
		static const Moves s_moves;
		const int *moves = s_moves.m_moves;
		for (int side = 0; side < m_channels; side++)
		{
			const unsigned char *head = data + side * 4;
			int sample = (short)Read16(head);
			unsigned int row = std::min<int>(head[2], 88) * 16;
			short *to = block.m_samples[side], *end = to + BLOCK_SAMPLES;
			*to++ = sample;
			// 8 samples in 4 bytes, and only 7 in the last ones
			for (const unsigned char *from = head + 4 * m_channels; to < end; from += 4 * m_channels)
			{
				unsigned int codes = Read32(from);
				for (int left = std::min<int>(8, end - to); left > 0; left--, codes >>= 4)
				{
					const int move = moves[row + (codes & 15)];
					row = move & 4095;
					sample = std::max(-32768, std::min(32767, sample + (move >> 12)));
					*to++ = sample;
				}
			}
		}
	}

	Block m_blocks[2];
};

#ifdef __PSP__
// All sounds of a race take 1.8 MB, but few are heard at a time. So they are in a file, and only the parts that were heard last are in memory
class SoundPages
{
public:
	enum { SIZE = 32 * 2 * 36, COUNT = 256, LEAST = 128 };	// whole blocks, for one and for two sides
	// NULL: it cannot be read. The number is where the source remembers the page
	const unsigned char *Get(short &number, unsigned int place, unsigned int size)
	{
		// Only the mixer comes here, for every 64 samples of a sound, and most of the time the page is there. Without interrupts nobody can take it away now,
		// which is much shorter than the lock
		const unsigned int flags = sceKernelCpuSuspendIntr();
		const unsigned char *memory = NULL;
		if (number >= 0)
		{
			m_pages[number].m_time = ++m_time;
			memory = m_pages[number].m_memory;
		}
		sceKernelCpuResumeIntr(flags);
		if (memory)
			return memory;
		std::lock_guard<std::mutex> lock(m_mutex);
		if (number < 0)
		{
			int oldest = 0;
			for (int i = 0; i < COUNT; i++)
			{
				if (!m_pages[i].m_memory && (m_pages[i].m_memory = (unsigned char *)malloc(SIZE)))
				{
					oldest = i;
					break;
				}
				if (m_pages[i].m_memory && (!m_pages[oldest].m_memory || m_pages[i].m_time < m_pages[oldest].m_time))
					oldest = i;
			}
			Page &page = m_pages[oldest];
			if (!page.m_memory)
				return NULL;
			if (page.m_owner)
				*page.m_owner = -1;
			page.m_owner = NULL;
			page.m_time = 0;
			if (!GetDataFile().Read(place, page.m_memory, size))
				return NULL;
			page.m_owner = &number;
			number = oldest;
		}
		m_pages[number].m_time = ++m_time;
		return m_pages[number].m_memory;
	}
	// Gives the memory of a page back that was not heard for a while. The sound may still read the last ones. False: there is none, or the sound is
	// looking for one now
	bool FreeOldest()
	{
		std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
		if (!lock.owns_lock())
			return false;
		int oldest = -1, count = 0;
		for (int i = 0; i < COUNT; i++)
			if (m_pages[i].m_memory)
			{
				count++;
				if (oldest < 0 || m_pages[i].m_time < m_pages[oldest].m_time)
					oldest = i;
			}
		if (count <= LEAST)
			return false;
		const unsigned int flags = sceKernelCpuSuspendIntr();
		unsigned char *memory = NULL;
		Page &page = m_pages[oldest];
		if (m_time - page.m_time >= LEAST)
		{
			if (page.m_owner)
				*page.m_owner = -1;
			memory = page.m_memory;
			page = Page();
		}
		sceKernelCpuResumeIntr(flags);
		free(memory);
		return memory != NULL;
	}
	void Forget(short &number)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (number < 0)
			return;
		m_pages[number].m_owner = NULL;
		m_pages[number].m_time = 0;
		number = -1;
	}

private:
	struct Page { unsigned char *m_memory; short *m_owner; unsigned int m_time; };
	Page m_pages[COUNT] = {};
	unsigned int m_time = 0;
	std::mutex m_mutex;
};
static SoundPages s_soundPages;
bool FreeOldSound() { return s_soundPages.FreeOldest(); }
#endif

// A WAV file packed in the same way, to a quarter of its size
class PackedSource : public AdpcmSource
{
public:
	// One that --psp-data has packed
	PackedSource(const ReadySound &ready, const unsigned char *data)
	{
		m_channels = ready.m_channels;
		m_frequency = ready.m_frequency;
		m_length = m_loopEnd = ready.m_length;
		m_shift = ready.m_shift;
		m_packed.assign(data, data + ready.m_size);
		Keep();
	}
	explicit PackedSource(const WaveSource &wave)
	{
		m_channels = wave.m_channels;
		m_frequency = wave.m_frequency;
		m_length = wave.m_length;
		m_loopEnd = wave.m_loopEnd;
		m_shift = wave.m_shift;
		unsigned int numBlocks = (m_length + BLOCK_SAMPLES - 1) / BLOCK_SAMPLES;
		m_packed.resize(numBlocks * BLOCK_SIZE * m_channels);
		int indices[2] = { 0, 0 };
		for (unsigned int block = 0; block < numBlocks; block++)
		{
			for (int side = 0; side < m_channels; side++)
				Encode(wave, block, side, indices[side]);
		}
		Keep();
	}
	const std::vector<unsigned char> &GetPacked() const { return m_packed; }
	void Keep()
	{
		m_data = m_packed.data();
#ifdef __PSP__
		m_size = m_packed.size();
		if (m_size > SoundPages::SIZE)
			m_place = GetDataFile().Write(m_data, m_size);
		if (m_place != TempFile::NOWHERE)
		{
			std::vector<unsigned char>().swap(m_packed);
			m_pages.assign((m_size + SoundPages::SIZE - 1) / SoundPages::SIZE, -1);
		}
#endif
	}
#ifdef __PSP__
	~PackedSource()
	{
		if (m_place == TempFile::NOWHERE)
			return;
		for (short &page : m_pages)
			s_soundPages.Forget(page);
		GetDataFile().Remove(m_place, m_size);
	}
	const unsigned char *GetBlock(unsigned int number) override
	{
		if (m_place == TempFile::NOWHERE)
			return AdpcmSource::GetBlock(number);
		unsigned int start = number * BLOCK_SIZE * m_channels, page = start / SoundPages::SIZE;
		const unsigned char *data = s_soundPages.Get(m_pages[page], m_place + page * SoundPages::SIZE, std::min<unsigned int>(SoundPages::SIZE, m_size - page * SoundPages::SIZE));
		return data ? data + start % SoundPages::SIZE : NULL;
	}

	unsigned int m_place = TempFile::NOWHERE, m_size = 0;
	std::vector<short> m_pages;
#endif

private:
	void Encode(const WaveSource &wave, unsigned int block, int side, int &index)
	{
		unsigned char *data = &m_packed[block * BLOCK_SIZE * m_channels], *head = data + side * 4;
		unsigned int start = block * BLOCK_SAMPLES;
		int sample = wave.GetSample(start * m_channels + side);
		head[0] = sample & 0xFF;
		head[1] = sample >> 8 & 0xFF;
		head[2] = index;
		for (int i = 1; i < BLOCK_SAMPLES; i++)
		{
			unsigned int position = std::min(start + i, m_length - 1);
			int rest = wave.GetSample(position * m_channels + side) - sample, step = s_steps[index], code = rest < 0 ? 8 : 0;
			rest = abs(rest);
			if (rest >= step) { code |= 4; rest -= step; }
			if (rest >= step >> 1) { code |= 2; rest -= step >> 1; }
			if (rest >= step >> 2) code |= 1;
			Advance(code, sample, index);
			int nibble = i - 1;
			data[(1 + nibble / 8) * 4 * m_channels + side * 4 + nibble % 8 / 2] |= code << (nibble & 1) * 4;
		}
	}
	std::vector<unsigned char> m_packed;
};

#ifdef __PSP__
// A song in the same format needs up to 7 MB: it stays in the file
class SongSource : public AdpcmSource
{
public:
	SongSource(const ReadySound &ready, const std::string &path, unsigned int offset, bool loops) : m_file(path, offset, ready.m_size, loops)
	{
		m_canJump = false;
		m_data = NULL;
		m_channels = ready.m_channels;
		m_frequency = ready.m_frequency;
		m_length = m_loopEnd = ready.m_length;
		m_shift = ready.m_shift;
	}
	const unsigned char *GetBlock(unsigned int number) override
	{
		const unsigned int start = number * BLOCK_SIZE * m_channels;
		const unsigned char *data = m_file.Get(start / SongFile::PAGE_SIZE);
		return data ? data + start % SongFile::PAGE_SIZE : NULL;
	}
	SongFile m_file;
};

SoundSource *ReadSong(const char *name, unsigned int offset, unsigned int size, bool loops)
{
	if (!HasPicture())
		return NULL;		// a comparison with a recording
	std::string path = FindPath(name);
	char folder[256];
	if (path.find(':') == std::string::npos && getcwd(folder, sizeof(folder)))		// each thread has a folder of its own
		path = std::string(folder) + (folder[strlen(folder) - 1] == '/' ? "" : "/") + path;
	ReadySound ready = {};
	const int file = OpenAwake(path.c_str(), PSP_O_RDONLY);
	if (file < 0)
		return NULL;
	const bool isRead = sceIoLseek32(file, offset, PSP_SEEK_SET) == (int)offset && sceIoRead(file, &ready, sizeof(ready)) == (int)sizeof(ready);
	sceIoClose(file);
	if (!isRead || ready.m_magic != READY_SOUND || !ready.m_length || ready.m_size + sizeof(ready) > size)
		return NULL;
	SongSource *song = new SongSource(ready, path, offset + sizeof(ready), loops);
	if (song->m_file.IsReady())
		return song;
	delete song;
	return NULL;
}
#endif

// isRaw: the samples stay in the memory of the file
static WaveSource *OpenWave(const void *memory, unsigned int size, bool isRaw)
{
	const unsigned char *data = (const unsigned char *)memory;
	if (size < 12 || memcmp(data, "RIFF", 4) || memcmp(data + 8, "WAVE", 4))
		return NULL;
	WaveSource *wave = new WaveSource;
	unsigned int format = 0, bits = 0;
	for (unsigned int position = 12; position <= size && size - position >= 8;)
	{
		const unsigned char *chunk = data + position;
		unsigned int length = std::min(Read32(chunk + 4), size - position - 8);
		if (!memcmp(chunk, "fmt ", 4) && length >= 16)
		{
			format = Read16(chunk + 8);
			wave->m_channels = Read16(chunk + 10);
			wave->m_frequency = Read32(chunk + 12);
			bits = Read16(chunk + 22);
		}
		else if (!memcmp(chunk, "data", 4) && format == 1 && (bits == 8 || bits == 16) && (wave->m_channels == 1 || wave->m_channels == 2))
		{
			unsigned int count = length / (bits / 8);
			wave->m_length = count / wave->m_channels;
#ifdef __PSP__
			if (!HasPicture())
				break;		// a comparison with a recording has no sound, and little memory
#endif
			if (isRaw)
			{
				wave->m_raw = chunk + 8;
				wave->m_bits = bits;
				break;
			}
			wave->m_samples.resize(count);
			for (unsigned int i = 0; i < count; i++)
				wave->m_samples[i] = bits == 16 ? (short)Read16(chunk + 8 + i * 2) : (chunk[8 + i] - 128) * 256;
			break;
		}
		position += 8 + length + (length & 1);
	}
	wave->m_loopEnd = wave->m_length;
	if (wave->m_length && wave->m_frequency > 0)
	{
		if (wave->m_raw && wave->m_frequency > 32000 && wave->m_length >= 2)
		{
			wave->m_last = wave->m_length - 1;
			wave->m_length = wave->m_loopEnd = wave->m_length / 2;
			wave->m_shift = 1;
		}
		return wave;
	}
	delete wave;
	return NULL;
}

SoundSource *ReadWave(const void *memory, unsigned int size)
{
#ifdef INTEGER_SOUND
	ReadySound ready;
	if (size >= sizeof(ready))
	{
		memcpy(&ready, memory, sizeof(ready));
		if (ready.m_magic == READY_SOUND && ready.m_size <= size - sizeof(ready))
		{
			if (HasPicture())
				return new PackedSource(ready, (const unsigned char *)memory + sizeof(ready));
			WaveSource *silent = new WaveSource;		// as below
			silent->m_channels = ready.m_channels;
			silent->m_frequency = ready.m_frequency;
			silent->m_length = silent->m_loopEnd = ready.m_fileLength;
			return silent;
		}
	}
	WaveSource *wave = OpenWave(memory, size, true);
	if (!wave || !wave->m_raw)
		return wave;
	SoundSource *packed = new PackedSource(*wave);
	delete wave;
	return packed;
#else
	return OpenWave(memory, size, false);
#endif
}

#ifndef __PSP__
// A song with half as many samples. What is higher than these can tell has to go before, or it is heard as something else
static WaveSource *OpenSong(const char *file, unsigned int size, std::vector<unsigned char> &memory)
{
	int channels, rate;
	short *samples;
	const int length = stb_vorbis_decode_memory((const unsigned char *)file, size, &channels, &rate, &samples);
	if (length < 0)
		return NULL;
	WaveSource *wave = NULL;
	const int step = rate > 32000 ? 2 : 1, count = length / step;
	if (count && channels <= 2)
	{
		enum { REACH = 31 };
		float filter[REACH + 1], sum = 0.0f;
		for (int k = 0; k <= REACH; k++)
		{
			const double angle = k * 3.14159265358979 * 0.46;		// up to 10.1 of 11 kHz
			filter[k] = (float)((k ? sin(angle) / angle : 1.0) * (0.54 + 0.46 * cos(k * 3.14159265358979 / (REACH + 1))));
			sum += k ? filter[k] * 2.0f : filter[k];
		}
		memory.resize(count * channels * 2);
		for (int i = 0; i < count * channels; i++)
		{
			const int at = i / channels * step, side = i % channels;
			float value = samples[at * channels + side];
			if (step == 2)
			{
				value *= filter[0];
				for (int k = 1; k <= REACH; k++)
					value += filter[k] * (samples[std::max(at - k, 0) * channels + side] + samples[std::min(at + k, length - 1) * channels + side]);
				value /= sum;
			}
			const int sample = std::max(-32768, std::min(32767, (int)lrintf(value)));
			memory[i * 2] = sample & 0xFF;
			memory[i * 2 + 1] = sample >> 8 & 0xFF;
		}
		wave = new WaveSource;
		wave->m_raw = memory.data();
		wave->m_bits = 16;
		wave->m_channels = channels;
		wave->m_frequency = rate / step;
		wave->m_length = wave->m_loopEnd = count;
	}
	free(samples);
	return wave;
}
unsigned int PortPackSound(const char *file, unsigned int size, char *to, unsigned int room)
{
	std::vector<unsigned char> memory;
	WaveSource *wave = size >= 4 && !memcmp(file, "OggS", 4) ? OpenSong(file, size, memory) : OpenWave(file, size, true);
	if (!wave || !wave->m_raw)
	{
		delete wave;
		return 0;
	}
	PackedSource packed(*wave);
	const std::vector<unsigned char> &data = packed.GetPacked();
	ReadySound ready = { READY_SOUND, (unsigned int)data.size(), (unsigned int)(wave->m_shift ? wave->m_last + 1 : wave->m_length), wave->m_length, wave->m_frequency, wave->m_channels, wave->m_shift };
	delete wave;
	if (sizeof(ready) + data.size() > room)
		return 0;
	memcpy(to, &ready, sizeof(ready));
	memcpy(to + sizeof(ready), data.data(), data.size());
	return sizeof(ready) + data.size();
}
#endif

SoundSource *ReadBank(const void *memory, unsigned int size)
{
	const unsigned char *data = (const unsigned char *)memory;
	enum { HEADER = 24, ENTRY = 64, ADPCM = 0x400000, STEREO = 0x40 };
	if (size < HEADER + ENTRY || memcmp(data, "FSB3", 4) || Read32(data + 4) < 1)
		return NULL;
	const unsigned char *entry = data + HEADER;
	unsigned int start = HEADER + Read32(data + 8), mode = Read32(entry + 48);
	if (!(mode & ADPCM) || start > size)
		return NULL;
	AdpcmSource *source = new AdpcmSource;
	source->m_data = data + start;
	source->m_channels = mode & STEREO ? 2 : 1;
	source->m_frequency = Read32(entry + 52);
	source->m_length = std::min(Read32(entry + 32), (size - start) / (AdpcmSource::BLOCK_SIZE * source->m_channels) * AdpcmSource::BLOCK_SAMPLES);
	source->m_loopStart = Read32(entry + 40);
	source->m_loopEnd = std::min(Read32(entry + 44) + 1, source->m_length);
	if (source->m_loopStart >= source->m_loopEnd)
		source->m_loopStart = 0;
	if (source->m_length && source->m_frequency > 0)
		return source;
	delete source;
	return NULL;
}

class VorbisSource : public SoundSource
{
public:
	~VorbisSource() { stb_vorbis_close(m_file); }
	void Get(unsigned int position, int &left, int &right) override
	{
		unsigned int number = position / PIECE;
		if (m_numbers[number & 1] != number)
		{
			if (m_next != number)
				stb_vorbis_seek(m_file, number * PIECE);
			short *samples = m_samples[number & 1];
			int count = stb_vorbis_get_samples_short_interleaved(m_file, 2, samples, PIECE * 2);
			std::fill(samples + count * 2, samples + PIECE * 2, 0);
			m_numbers[number & 1] = number;
			m_next = number + 1;
		}
		const short *sample = m_samples[number & 1] + position % PIECE * 2;
		left = sample[0];
		right = sample[1];
	}
	unsigned int GetRun(unsigned int position, const short *&left, const short *&right, int &step, bool isNeeded) override
	{
		int a, b;
		Get(position, a, b);
		left = m_samples[position / PIECE & 1] + position % PIECE * 2;
		right = left + 1;
		step = 2;
		return PIECE - position % PIECE;
	}

	stb_vorbis *m_file;

private:
	enum { PIECE = 1024 };
	short m_samples[2][PIECE * 2];
	unsigned int m_numbers[2] = { 0xFFFFFFFF, 0xFFFFFFFF }, m_next = 0;
};

SoundSource *ReadVorbis(const void *data, unsigned int size)
{
	if (size < 4 || memcmp(data, "OggS", 4))
		return NULL;
	stb_vorbis *file = stb_vorbis_open_memory((const unsigned char *)data, size, NULL, NULL);
	if (!file)
		return NULL;
	VorbisSource *source = new VorbisSource;
	source->m_file = file;
	stb_vorbis_info info = stb_vorbis_get_info(file);
	source->m_frequency = info.sample_rate;
	source->m_channels = info.channels;
	source->m_length = source->m_loopEnd = stb_vorbis_stream_length_in_samples(file);
	if (source->m_length)
		return source;
	delete source;
	return NULL;
}
