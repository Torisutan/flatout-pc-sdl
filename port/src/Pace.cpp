// When the next picture is begun. The window waits for the screen when it shows one. Reading the input right after that makes it wait for the whole next picture,
// so the time that is left over is spent first, and the input is read as late as the work allows.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include "DrawnSize.h"
#include "Port.h"

typedef unsigned long long Time;	// microseconds

static const unsigned SHORTEST_MARGIN = 2000, NUM_WORKS = 60, PAUSE = 120, LONGEST_PAUSE = 3840;	// pictures
static Time s_started, s_drawn, s_shown, s_inputRead, s_waitedFor;
static unsigned s_works[NUM_WORKS], s_numWorks, s_margin = SHORTEST_MARGIN, s_inTime, s_pause, s_nextPause = PAUSE;
static bool s_isLate;		// the renderer finishes a picture before it is shown, so that its whole work is known

static struct Statistics
{
	Time m_begin = 0, m_age = 0, m_oldest = 0, m_work = 0, m_longest = 0, m_waited = 0;
	unsigned m_pictures = 0, m_missed = 0;
} s_statistics;

static bool IsOn(const char *name, bool standard)
{
	const char *text = getenv(name);
	return text ? atoi(text) != 0 : standard;
}

bool IsPictureFinishedFirst() { return s_isLate; }
void InputRead() { s_inputRead = GetPreciseClock(); }
void PictureDrawn() { s_drawn = GetPreciseClock(); }

static void Count(Time now, unsigned period, float delay)
{
	static const bool on = IsOn("FLATOUT_STATS", false);
	if (!on)
		return;
	Statistics &s = s_statistics;
	if (!s.m_begin || now - s.m_begin > 5000000)
	{
		s = Statistics();
		s.m_begin = now;
		return;
	}
	Time age = now - s_inputRead + (Time)(delay * 1000.0f), work = s_drawn - s_started;
	s.m_pictures++;
	s.m_age += age;
	s.m_oldest = std::max(s.m_oldest, age);
	s.m_work += work;
	s.m_longest = std::max(s.m_longest, work);
	s.m_waited += s_waitedFor;
	s.m_missed += now - s_shown > period * 3 / 2;
	if (now - s.m_begin < 1000000)
		return;
	double n = s.m_pictures * 1000.0;
	fprintf(stderr, "pace: %.0f pictures/s, work %.2f ms (longest %.2f), waited %.2f ms, moment shown %.2f ms ago (longest %.2f), late %u\n",
		s.m_pictures * 1e6 / (now - s.m_begin), s.m_work / n, s.m_longest / 1000.0, s.m_waited / n, s.m_age / n, s.m_oldest / 1000.0, s.m_missed);
	s = Statistics();
	s.m_begin = now;
}

// Time that may pass before the work begins
static unsigned GetTimeLeft(Time now, unsigned period)
{
	static const bool on = IsOn("FLATOUT_LATE", true);
	if (!on)
		return 0;
	if (!s_isLate)
	{
		// The work did not fit. Tried again after a while, and later each time, as finishing each picture first costs time then
		if (s_pause && --s_pause)
			return 0;
		// Trying costs a few pictures that are late. Not when the card alone, or both one after the other, already take too long
		if (GetCardTime() * 1000.0f + (s_drawn - s_started) + s_margin > period)
		{
			s_pause = PAUSE;
			return 0;
		}
		s_isLate = true;
		s_numWorks = 0;
		return 0;
	}
	Time interval = now - s_shown;
	if (interval > 8 * period)	// something was loaded
		return 0;
	s_works[s_numWorks++ % NUM_WORKS] = (unsigned)(s_drawn - s_started);
	if (s_waitedFor && interval > period * 3 / 2)
	{
		s_margin = std::min(s_margin * 3 / 2, period);
		s_inTime = 0;
	}
	else if (++s_inTime > 300)
	{
		s_margin = std::max(s_margin * 9 / 10, SHORTEST_MARGIN);
		s_inTime = 0;
	}
	if (s_numWorks < 10)
		return 0;
	// The fourth longest: a single hitch says nothing about the next picture
	unsigned sorted[NUM_WORKS], count = std::min(s_numWorks, NUM_WORKS);
	std::copy(s_works, s_works + count, sorted);
	std::nth_element(sorted, sorted + 3, sorted + count, std::greater<unsigned>());
	unsigned work = sorted[3] + s_margin;
	if (work < period)
	{
		if (s_numWorks > 300)
			s_nextPause = PAUSE;
		return period - work;
	}
	s_isLate = false;
	s_pause = s_nextPause;
	s_nextPause = std::min(s_nextPause * 2, LONGEST_PAUSE);
	return 0;
}

void WaitForNextPicture(float delay)
{
	if (IsReplay())
		return;
	Time now = GetPreciseClock();
	bool waits;
	unsigned period = GetScreenPeriod(waits);
	static const float limit = GetPortOption(OPTION_LIMIT);
	if (limit >= 10.0f && 1000000.0f / limit > period * 1.01f)
	{
		period = (unsigned)(1000000.0f / limit);
		waits = false;
	}
	else if (!waits && limit >= 10.0f)
		period = (unsigned)(1000000.0f / limit);
	Count(now, period, delay);
	RecordPicture((unsigned)(now - s_shown), (unsigned)(s_drawn - s_started), (unsigned)s_waitedFor, (unsigned)(GetLastCardTime() * 1000.0f), (unsigned)(GetDrawnSize() * 1000.0f));
	if (!waits && limit < 0.0f)
	{
		s_waitedFor = 0;
		s_isLate = false;
		s_shown = s_started = now;
		return;
	}
	if (waits)
	{
		unsigned left = GetTimeLeft(now, period);
		if (left)
			WaitPrecisely(left);
		s_waitedFor = left;
	}
	else
	{
		// The same pace without the help of the screen: the pictures come evenly, and not more than can be seen
		static Time next;
		s_waitedFor = now < next && next - now <= period ? next - now : 0;
		if (s_waitedFor)
			WaitPrecisely((unsigned)s_waitedFor);
		else
			next = now;
		next += period;
		s_isLate = false;
	}
	s_shown = now;
	s_started = GetPreciseClock();
}

// The menu does not read its input late and has no moments to interpolate, only its number of pictures follows the screen
static unsigned GetMenuPeriod(bool &waits, bool &isLimited)
{
	unsigned period = GetScreenPeriod(waits);
	isLimited = false;
	static const float limit = GetPortOption(OPTION_LIMIT);
	if (limit > 0.0f && 1000000.0f / limit > period * 1.01f)
	{
		period = (unsigned)(1000000.0f / limit);
		waits = false;
		isLimited = true;
	}
	return period;
}
bool PortHasFastMenu()
{
	bool waits, isLimited;
	return !IsReplay() && GetPortOption(OPTION_SMOOTH) != 0.0f && (GetMenuPeriod(waits, isLimited) < 9900 || isLimited);
}
bool PortIsMenuPictureDue()
{
	static Time begun;
	bool waits, isLimited;
	Time now = GetPreciseClock(), period = GetMenuPeriod(waits, isLimited);
	if (!waits && now - begun < period)
		return false;
	begun = !waits && now - begun < 2 * period ? begun + period : now;
	return true;
}
