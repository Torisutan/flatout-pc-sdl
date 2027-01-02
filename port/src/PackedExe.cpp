// See PackedExe.h. UPX writes a head of 32 bytes that begins with "UPX!", and puts all of the program into one stream, here one of LZMA.
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include "PackedExe.h"

static uint32_t Read(const std::string &data, size_t place, int size)
{
	uint32_t number = 0;
	for (int i = 0; i < size && place + i < data.size(); i++)
		number |= (uint32_t)(uint8_t)data[place + i] << 8 * i;
	return number;
}

static uint32_t Adler(const char *data, size_t size)
{
	uint32_t a = 1, b = 0;
	for (size_t i = 0; i < size; i++)
	{
		a = (a + (uint8_t)data[i]) % 65521;
		b = (b + a) % 65521;
	}
	return b << 16 | a;
}

namespace
{
// A decoder for LZMA as its specification describes it. Reading behind the end gives zeros and shows at the end by the sum of the result
struct LzmaDecoder
{
	typedef uint16_t Chance;
	static const int NUM_STATES = 12, NUM_LENGTH_BITS = 8;
	struct Length
	{
		Chance m_isLong, m_isLongest;
		Chance m_low[16][8], m_middle[16][8], m_high[1 << NUM_LENGTH_BITS];
	};

	const uint8_t *m_in, *m_end;
	uint32_t m_range = 0xFFFFFFFF, m_code = 0;
	struct Chances
	{
		Chance m_isMatch[NUM_STATES][16], m_isRepeat[NUM_STATES], m_isRepeat1[NUM_STATES], m_isRepeat2[NUM_STATES], m_isRepeat3[NUM_STATES], m_isLongRepeat[NUM_STATES][16];
		Chance m_slot[4][64], m_distance[128], m_align[16];
		Length m_length, m_repeatLength;
	} m_chances;
	std::vector<Chance> m_literals;

	static void Reset(Chance *first, size_t count) { std::fill(first, first + count, (Chance)1024); }
	uint8_t GetByte() { return m_in < m_end ? *m_in++ : 0; }
	void Normalize()
	{
		if (m_range >> 24)
			return;
		m_range <<= 8;
		m_code = m_code << 8 | GetByte();
	}
	int GetBit(Chance &chance)
	{
		const uint32_t bound = (m_range >> 11) * chance;
		const int bit = m_code >= bound;
		if (bit)
		{
			m_range -= bound;
			m_code -= bound;
			chance -= chance >> 5;
		}
		else
		{
			m_range = bound;
			chance += (2048 - chance) >> 5;
		}
		Normalize();
		return bit;
	}
	uint32_t GetBits(Chance *tree, int count)
	{
		uint32_t node = 1;
		for (int i = 0; i < count; i++)
			node = node << 1 | GetBit(tree[node]);
		return node - (1u << count);
	}
	uint32_t GetBitsReversed(Chance *tree, int count)
	{
		uint32_t node = 1, result = 0;
		for (int i = 0; i < count; i++)
		{
			const int bit = GetBit(tree[node]);
			node = node << 1 | bit;
			result |= (uint32_t)bit << i;
		}
		return result;
	}
	uint32_t GetEvenBits(int count)		// both values are as likely
	{
		uint32_t result = 0;
		while (count--)
		{
			m_range >>= 1;
			const int bit = m_code >= m_range;
			if (bit)
				m_code -= m_range;
			Normalize();
			result = result << 1 | bit;
		}
		return result;
	}
	uint32_t GetLength(Length &length, int place)
	{
		if (!GetBit(length.m_isLong))
			return 2 + GetBits(length.m_low[place], 3);
		if (!GetBit(length.m_isLongest))
			return 10 + GetBits(length.m_middle[place], 3);
		return 18 + GetBits(length.m_high, NUM_LENGTH_BITS);
	}
	uint32_t GetDistance(uint32_t length)
	{
		const uint32_t slot = GetBits(m_chances.m_slot[std::min(length - 2, 3u)], 6);
		if (slot < 4)
			return slot;
		const int count = (slot >> 1) - 1;
		const uint32_t start = (2 | (slot & 1)) << count;
		if (slot < 14)
			return start + GetBitsReversed(m_chances.m_distance + start - slot, count);
		return start + (GetEvenBits(count - 4) << 4) + GetBitsReversed(m_chances.m_align, 4);
	}

	bool Decode(const uint8_t *in, size_t inSize, std::string &out, int literalBits, int literalPlaceBits, int placeBits)
	{
		m_in = in;
		m_end = in + inSize;
		static_assert(sizeof(Chances) % sizeof(Chance) == 0, "nothing but chances");
		Reset((Chance *)&m_chances, sizeof(Chances) / sizeof(Chance));
		m_literals.assign((size_t)0x300 << (literalBits + literalPlaceBits), 1024);
		for (int i = 0; i < 5; i++)
			m_code = m_code << 8 | GetByte();
		uint32_t last[4] = {};		// distances, without 1
		int state = 0;
		size_t done = 0;
		while (done < out.size())
		{
			const int place = done & ((1 << placeBits) - 1);
			if (!GetBit(m_chances.m_isMatch[state][place]))
			{
				const uint8_t before = done ? out[done - 1] : 0;
				Chance *tree = &m_literals[(size_t)0x300 * (((done & ((1 << literalPlaceBits) - 1)) << literalBits) + (before >> (8 - literalBits)))];
				uint32_t symbol = 1;
				if (state >= 7)
				{
					uint32_t match = (uint8_t)out[done - last[0] - 1];
					while (symbol < 0x100)
					{
						const int matchBit = match >> 7 & 1;
						match <<= 1;
						const int bit = GetBit(tree[((1 + matchBit) << 8) + symbol]);
						symbol = symbol << 1 | bit;
						if (bit != matchBit)
							break;
					}
				}
				while (symbol < 0x100)
					symbol = symbol << 1 | GetBit(tree[symbol]);
				out[done++] = (char)symbol;
				state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
				continue;
			}
			uint32_t length;
			if (GetBit(m_chances.m_isRepeat[state]))
			{
				if (!GetBit(m_chances.m_isRepeat1[state]))
				{
					if (!GetBit(m_chances.m_isLongRepeat[state][place]))
					{
						if (last[0] >= done)
							return false;
						out[done] = out[done - last[0] - 1];
						done++;
						state = state < 7 ? 9 : 11;
						continue;
					}
				}
				else
				{
					const int number = !GetBit(m_chances.m_isRepeat2[state]) ? 1 : !GetBit(m_chances.m_isRepeat3[state]) ? 2 : 3;
					const uint32_t distance = last[number];
					for (int i = number; i > 0; i--)
						last[i] = last[i - 1];
					last[0] = distance;
				}
				length = GetLength(m_chances.m_repeatLength, place);
				state = state < 7 ? 8 : 11;
			}
			else
			{
				last[3] = last[2];
				last[2] = last[1];
				last[1] = last[0];
				length = GetLength(m_chances.m_length, place);
				last[0] = GetDistance(length);
				state = state < 7 ? 7 : 10;
			}
			if (last[0] >= done || length > out.size() - done)		// also the mark of an end, which comes too early here
				return false;
			for (; length > 0; length--, done++)
				out[done] = out[done - last[0] - 1];
		}
		return true;
	}
};
}

static const int HEAD_SIZE = 32;

// The head is before the first section
static size_t FindHead(const std::string &exe)
{
	const size_t place = exe.substr(0, 0x1000).find("UPX!");
	return place == std::string::npos || place + HEAD_SIZE > exe.size() ? std::string::npos : place;
}

bool IsPackedExe(const std::string &exe) { return FindHead(exe) != std::string::npos; }

std::string UnpackExe(const std::string &exe)
{
	const int LZMA = 14;
	const size_t MAX_SIZE = 64 << 20;
	const size_t head = FindHead(exe);
	if (head == std::string::npos || Read(exe, head + 6, 1) != LZMA)
		return "";
	const uint32_t sum = Read(exe, head + 8, 4), packedSum = Read(exe, head + 12, 4);
	const size_t size = Read(exe, head + 16, 4), packedSize = Read(exe, head + 20, 4);
	if (size > MAX_SIZE || packedSize < 2 || packedSize > exe.size())
		return "";
	// The stream begins with one of the sections
	const size_t windowsHead = Read(exe, 0x3C, 4);
	if (windowsHead > 0x1000)
		return "";
	const size_t sections = windowsHead + 24 + Read(exe, windowsHead + 20, 2);
	const int count = std::min(Read(exe, windowsHead + 6, 2), 16u);
	for (int i = 0; i < count; i++)
	{
		const size_t start = Read(exe, sections + 40 * i + 20, 4);
		if (start == 0 || start > exe.size() - packedSize || Adler(&exe[start], packedSize) != packedSum)
			continue;
		// UPX has its own two bytes for the numbers of LZMA
		const uint8_t *packed = (const uint8_t *)&exe[start];
		const int placeBits = packed[0] & 7, literalPlaceBits = packed[1] >> 4, literalBits = packed[1] & 15;
		if (placeBits > 4 || literalPlaceBits > 4 || literalBits > 8 || packed[0] >> 3 != literalBits + literalPlaceBits)
			return "";
		std::string result(size, '\0');
		LzmaDecoder decoder;
		if (!decoder.Decode(packed + 2, packedSize - 2, result, literalBits, literalPlaceBits, placeBits) || Adler(result.data(), size) != sum)
			return "";
		return result;
	}
	return "";
}
