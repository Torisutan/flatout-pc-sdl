#ifndef PORT_DRAWN_SIZE_H
#define PORT_DRAWN_SIZE_H
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "options.h"

// OPTION_SCALE 0: as large as the card can draw 60 pictures a second, or as many as OPTION_LIMIT lets through when that is less
struct DrawnSize
{
	enum { MANY = 8 };
	DrawnSize(float size, float least, float part) : m_size(size), m_least(least), m_part(part) {}
	// ms: how long the card took for a picture of this size, 0 for one that says nothing
	void Take(float ms, float ofSize)
	{
		const int CALM = 4;		// pictures for one answer, and answers with time to spare before the next picture gets larger
		const float LARGER = 0.86f, STEP = 1.0f / 32.0f;
		if (ms <= 0.0f || ofSize != m_size)		// one from before the last change
			return;
		m_times[m_count++] = ms;
		if (m_count < MANY)
			return;
		// Not the slowest ones, in which something was loaded
		std::sort(m_times, m_times + MANY);
		const float limit = GetPortOption(OPTION_LIMIT), most = 1000.0f / (limit > 0.0f ? std::min(limit, 60.0f) : 60.0f) * m_part, usual = m_times[MANY * 5 / 8];
		m_count = 0;
		m_numCalm = usual < most * LARGER ? m_numCalm + 1 : 0;
		float size = m_size;
		if (usual > most)		// the time goes with the number of rays
			size = floorf(m_size * std::max(sqrtf(most / usual), 0.7f) / STEP) * STEP;
		else if (m_numCalm >= CALM)
			size += STEP;
		size = std::clamp(size, m_least, 1.0f);
		if (size == m_size)
			return;
		m_size = size;
		m_numCalm = 0;
		static const bool isWritten = getenv("FLATOUT_STATS") != NULL;
		if (isWritten)
			fprintf(stderr, "drawn size: %.3f after %.1f ms\n", m_size, usual);
	}

	float m_size, m_least, m_part;		// the last one: how much of the time of a picture the card may take
	float m_times[MANY];
	int m_count = 0, m_numCalm = 0;
};

// The same for OpenGL and Vulkan, which draw the race smaller only when OPTION_CALM mixes the pictures anyway. GetDrawnSize has the size from the next picture on.
bool HasAutomaticSize();
void TakeCardTime(float ms, float ofSize);
float GetLastCardTime();
float GetCardTime();		// of the last pictures, 0 when it is not known

#endif
