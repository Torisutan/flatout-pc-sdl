// What the C library of Visual C++ does differently: random numbers and text with characters of 16 bits.
#include <ctype.h>
#include <stdarg.h>
#include <mutex>
#include <string>
#include <windows.h>
#include "Port.h"

static __thread unsigned int s_random = 1;	// every thread has its own, like in the original
#ifdef __PSP__
#include <pspthreadman.h>
// There a variable of a thread is looked for by the name of the thread, which takes longer than the rest of a random number or of a small request for
// memory. The first thread, which makes nearly all of them, is known by its stack
static unsigned int s_firstRandom = 1;
static const char *s_firstStack;
static size_t s_firstStackSize;
__attribute__((constructor(101))) static void FindFirstStack()
{
	SceKernelThreadInfo info = {};
	info.size = sizeof(info);
	if (sceKernelReferThreadStatus(sceKernelGetThreadId(), &info) < 0)
		return;
	s_firstStack = (const char *)info.stack;
	s_firstStackSize = info.stackSize;
}
static inline bool IsFirstThread()
{
	const char here = 0;
	return (size_t)&here - (size_t)s_firstStack < s_firstStackSize;
}
static inline unsigned int &GetRandom() { return IsFirstThread() ? s_firstRandom : s_random; }
#else
static inline unsigned int &GetRandom() { return s_random; }
#endif

typedef std::basic_string<wchar_t, PortWideTraits> WideText;

#ifdef __PSP__
// Its mutex needs a constructor, and global objects ask for memory before
static std::mutex &GetHeapLock() { static std::mutex *lock = new std::mutex; return *lock; }
#define s_heapLock GetHeapLock()
#else
static std::mutex s_heapLock;			// needs no constructor, so it works before all global objects
#endif
static __thread int s_heapDepth;		// the functions of the heap call each other
#ifdef __PSP__
static int s_firstHeapDepth;
static inline int &GetHeapDepth() { return IsFirstThread() ? s_firstHeapDepth : s_heapDepth; }
#else
static inline int &GetHeapDepth() { return s_heapDepth; }
#endif

extern "C"
{
#undef malloc
void *PortMalloc(size_t size) { return calloc(1, size); }

void PortLockHeaps()
{
	if (GetHeapDepth()++ == 0)
		s_heapLock.lock();
}
void PortUnlockHeaps()
{
	if (--GetHeapDepth() == 0)
		s_heapLock.unlock();
}

int PortRand()
{
	unsigned int &random = GetRandom();
	random = random * 0x343FD + 0x269EC3;
	return (random >> 16) & 0x7FFF;
}
void PortSrand(unsigned int seed) { GetRandom() = seed; }
unsigned int PortRandState() { return GetRandom(); }

char *_strlwr(char *text)
{
	for (char *p = text; *p; p++)
	{
		if (*p >= 'A' && *p <= 'Z')
			*p += 'a' - 'A';
	}
	return text;
}

size_t PortWcslen(const wchar_t *text)
{
	const wchar_t *p = text;
	while (*p)
		p++;
	return p - text;
}
wchar_t *PortWcscpy(wchar_t *to, const wchar_t *from)
{
	wchar_t *p = to;
	while ((*p++ = *from++))
		;
	return to;
}
wchar_t *PortWcsncpy(wchar_t *to, const wchar_t *from, size_t count)
{
	size_t i = 0;
	for (; i < count && from[i]; i++)
		to[i] = from[i];
	for (; i < count; i++)
		to[i] = 0;
	return to;
}
wchar_t *PortWcscat(wchar_t *to, const wchar_t *from)
{
	PortWcscpy(to + PortWcslen(to), from);
	return to;
}
int PortWcscmp(const wchar_t *a, const wchar_t *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (int)*a - (int)*b;
}
// In the "C" locale a character above 255 has no equivalent, the function fails then
size_t PortWcstombs(char *to, const wchar_t *from, size_t count)
{
	size_t i = 0;
	for (; !to || i < count; i++)
	{
		if ((unsigned int)from[i] > 0xFF)
			return (size_t)-1;
		if (to)
			to[i] = (char)from[i];
		if (!from[i])
			break;
	}
	return i;
}

// %s is wide text here, %S and %hs narrow text. Numbers go through the function for narrow text.
int PortVswprintf(wchar_t *to, const wchar_t *format, va_list list)
{
	WideText result;	// the target may be one of the arguments
	for (const wchar_t *p = format; *p; p++)
	{
		if (*p != '%')
		{
			result += *p;
			continue;
		}
		if (p[1] == '%')
		{
			result += *p++;
			continue;
		}
		std::string part = "%";
		int width = 0, precision = -1, star;
		bool left = false, isLong = false, isShort = false, isLongLong = false;
		p++;
		for (; *p == '-' || *p == '+' || *p == ' ' || *p == '#' || *p == '0'; p++)
		{
			left |= *p == '-';
			part += (char)*p;
		}
		if (*p == '*')
		{
			star = va_arg(list, int);
			left |= star < 0;
			width = abs(star);
			part += std::to_string(star);
			p++;
		}
		else
		{
			for (; *p >= '0' && *p <= '9'; p++)
			{
				width = width * 10 + *p - '0';
				part += (char)*p;
			}
		}
		if (*p == '.')
		{
			precision = 0;
			part += '.';
			p++;
			if (*p == '*')
			{
				precision = va_arg(list, int);
				part += std::to_string(precision);
				p++;
			}
			for (; *p >= '0' && *p <= '9'; p++)
			{
				precision = precision * 10 + *p - '0';
				part += (char)*p;
			}
		}
		if (p[0] == 'I' && p[1] == '6' && p[2] == '4')
			isLongLong = true, p += 3;
		else if (p[0] == 'l' && p[1] == 'l')
			isLongLong = true, p += 2;
		else if (*p == 'l' || *p == 'w')
			isLong = true, p++;
		else if (*p == 'h')
			isShort = true, p++;
		WideText text;
		if (*p == 's' || *p == 'S')
		{
			if ((*p == 's' && !isShort) || isLong)
			{
				const wchar_t *argument = va_arg(list, const wchar_t *);
				if (!argument)
					argument = L"(null)";
				while (*argument && (precision < 0 || (int)text.size() < precision))
					text += *argument++;
			}
			else
			{
				const char *argument = va_arg(list, const char *);
				if (!argument)
					argument = "(null)";
				while (*argument && (precision < 0 || (int)text.size() < precision))
					text += (wchar_t)(unsigned char)*argument++;
			}
			if ((int)text.size() < width)
				text.insert(left ? text.size() : 0, width - text.size(), L' ');
		}
		else if (*p == 'c' || *p == 'C')
		{
			text += (wchar_t)va_arg(list, int);
			if ((int)text.size() < width)
				text.insert(left ? text.size() : 0, width - text.size(), L' ');
		}
		else if (*p)
		{
			char buffer[512];
			if (isLongLong)
				part += "ll";
			part += (char)*p;
			if (strchr("eEfgG", *p))
				snprintf(buffer, sizeof(buffer), part.c_str(), va_arg(list, double));
			else if (*p == 'p')
				snprintf(buffer, sizeof(buffer), part.c_str(), va_arg(list, void *));
			else if (isLongLong)
				snprintf(buffer, sizeof(buffer), part.c_str(), va_arg(list, long long));
			else
				snprintf(buffer, sizeof(buffer), part.c_str(), va_arg(list, int));
			for (const char *q = buffer; *q; q++)
				text += (wchar_t)(unsigned char)*q;
		}
		else
			break;
		result += text;
	}
	memcpy(to, result.c_str(), (result.size() + 1) * sizeof(wchar_t));
	return result.size();
}
int PortSwprintf(wchar_t *to, const wchar_t *format, ...)
{
	va_list list;
	va_start(list, format);
	int length = PortVswprintf(to, format, list);
	va_end(list);
	return length;
}

time_t PortTime(time_t *result)
{
	time_t now = GetTimeOfDay();
	if (result)
		*result = now;
	return now;
}
void _ftime(struct _timeb *now)
{
	unsigned int clock = GetClock();
	now->time = GetTimeOfDay();
	now->millitm = clock % 1000;
	now->timezone = now->dstflag = 0;
	if (IsReplay())
		now->time += clock / 1000;
}
}
