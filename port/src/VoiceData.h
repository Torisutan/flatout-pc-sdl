// Sounds with one side in the format that the sound hardware of the PSP plays by itself: 28 samples in 16 bytes. The first byte has the filter and the shift, the second one says
// where the end is, then two samples in a byte. PspData packs them, and the mixer can read them as well.
#ifndef PORT_VOICEDATA_H
#define PORT_VOICEDATA_H

enum { VOICE_SAMPLES = 28, VOICE_BLOCK = 16, VOICE_FILTERS = 5 };
static const int s_voiceFilters[VOICE_FILTERS][2] = { { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 } };

inline int LimitSample(int value) { return value < -32768 ? -32768 : value > 32767 ? 32767 : value; }

// before: the last two samples of the block before it, the later one first. Changed to those of this one
inline void DecodeVoiceBlock(const unsigned char *data, short *to, int *before)
{
	const int shift = data[0] & 15, filter = data[0] >> 4, *factors = s_voiceFilters[filter < VOICE_FILTERS ? filter : 0];
	int last = before[0], older = before[1];
	for (int i = 0; i < VOICE_SAMPLES; i++)
	{
		const int code = data[2 + i / 2] >> (i & 1) * 4 & 15;
		const int sample = LimitSample((((code ^ 8) - 8) * 4096 >> shift) + ((last * factors[0] + older * factors[1] + 32) >> 6));
		older = last;
		last = sample;
		to[i] = sample;
	}
	before[0] = last;
	before[1] = older;
}

#endif
