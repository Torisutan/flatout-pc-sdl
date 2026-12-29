// Included in front of every source file of the game (see CMakeLists.txt): what Visual C++ 7.1 and its C library have and others do not.
#ifndef PORT_COMPAT_H
#define PORT_COMPAT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>
#include <wchar.h>
#ifdef _WIN32
// before the names below, which would change them
#include <float.h>
#include <intrin.h>
#include <malloc.h>
#include <pthread.h>
#include <sys/timeb.h>
#endif
#ifdef __cplusplus
// before the macros below, which would change them
#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <deque>
#include <iterator>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#endif

#undef __int64
#undef __cdecl
#undef __stdcall
#undef __fastcall
#undef __declspec
#define __int64 long long
#define __cdecl
#define __stdcall
#define __fastcall
#undef __forceinline
#define __forceinline inline __attribute__((always_inline))
#define __declspec(x) PORT_DECLSPEC_##x
#define PORT_DECLSPEC_align(n) __attribute__((aligned(n)))
#define PORT_DECLSPEC_noinline __attribute__((noinline))
#define PORT_DECLSPEC_noreturn __attribute__((noreturn))
#define PORT_DECLSPEC_novtable
#ifdef _WIN32
#include "names.h"
#define PORT_DECLSPEC_selectany __attribute__((selectany))
#define PORT_DECLSPEC_dllimport __attribute__((dllimport))
#define PORT_DECLSPEC_dllexport __attribute__((dllexport))
#undef _stat
#undef _ftime
#undef _timeb
#undef _strlwr
#undef _snprintf
#undef _vsnprintf
#define _stat PortStat
#define _ftime PortFtime
#define _timeb PortTimeb
#define _strlwr PortStrlwr
#else
#define PORT_DECLSPEC_selectany __attribute__((weak))
#endif
#undef __debugbreak
#define __debugbreak() abort()
#define __assume(x) ((void)0)
#undef alloca
#undef _alloca
#define _alloca __builtin_alloca
#define alloca __builtin_alloca

// The game reads members that it never sets, in the simulation too. Windows gives new pages filled with zeros, so that is what the
// original mostly finds there. Here all new memory is zero, so that a race does not depend on chance (docs/RETAIL_BUGS.md, number 4)
extern "C" void *PortMalloc(size_t size);
#define malloc PortMalloc

#define _stricmp strcasecmp
#define stricmp strcasecmp
#define _strnicmp strncasecmp
#define strnicmp strncasecmp
#define _snprintf snprintf
#define _vsnprintf vsnprintf
#define _isnan(x) __builtin_isnan(x)
#define _finite(x) __builtin_isfinite(x)
#define _copysign copysign
#define _strtoi64 strtoll
#define _strtoui64 strtoull
#define _atoi64 atoll

// The game gives paths with either slash and any case, as Windows allows it
#ifdef __PSP__
#define _stat PortStat	// newlib has a function with this name
#endif
struct _stat { long st_size; };
extern "C" int _stat(const char *name, struct _stat *status);
// The time of day, a replay stops it
extern "C" time_t PortTime(time_t *result);
#define time(x) PortTime(x)
#undef _timeb	// newlib has them as macros
#undef _ftime
struct _timeb { time_t time; unsigned short millitm; short timezone, dstflag; };
extern "C" void _ftime(struct _timeb *now);

// The random numbers of the Visual C++ library. The game draws from them in the simulation too, so they have to be the same
extern "C" int PortRand();
extern "C" void PortSrand(unsigned int seed);
#undef RAND_MAX
#define RAND_MAX 0x7FFF
#define rand PortRand
#define srand PortSrand

// The order of equal elements is that of the original, port/src/Sort.cpp
extern "C" void PortQsort(void *base, size_t count, size_t width, int (*compare)(const void *, const void *));
#define qsort PortQsort

#ifdef __cplusplus
void PortBeforeStep();	// port/game/Replay.cpp
// How long a step of the simulation is, in ms. The game always has 10. The PSP takes 20: half as many steps are half the time of the processor, and it does not have to
// match the original to the bit
#ifdef __PSP__
int PortGetStep();		// port/game/Replay.cpp
#else
inline int PortGetStep() { return 10; }
#endif
struct CollisionShape;
void PortOrderShape(CollisionShape *shape);
#endif

extern "C" char *_strlwr(char *text);
#define strlwr _strlwr

// wchar_t has 16 bits in the game and its files (-fshort-wchar), so the functions of the system do not fit
extern "C" size_t PortWcslen(const wchar_t *text);
extern "C" wchar_t *PortWcscpy(wchar_t *to, const wchar_t *from);
extern "C" wchar_t *PortWcsncpy(wchar_t *to, const wchar_t *from, size_t count);
extern "C" wchar_t *PortWcscat(wchar_t *to, const wchar_t *from);
extern "C" int PortWcscmp(const wchar_t *a, const wchar_t *b);
extern "C" size_t PortWcstombs(char *to, const wchar_t *from, size_t count);
extern "C" int PortSwprintf(wchar_t *to, const wchar_t *format, ...);
extern "C" int PortVswprintf(wchar_t *to, const wchar_t *format, __builtin_va_list list);
#define wcslen PortWcslen
#define wcscpy PortWcscpy
#define wcsncpy PortWcsncpy
#define wcscat PortWcscat
#define wcscmp PortWcscmp
#define wcstombs PortWcstombs
#ifdef __cplusplus
struct PortWideTraits : std::char_traits<wchar_t>
{
	static size_t length(const wchar_t *text) { return PortWcslen(text); }
	static int compare(const wchar_t *a, const wchar_t *b, size_t count)
	{
		for (; count; a++, b++, count--)
		{
			if (*a != *b)
				return *a < *b ? -1 : 1;
		}
		return 0;
	}
	static const wchar_t *find(const wchar_t *text, size_t count, const wchar_t &c)
	{
		for (; count; text++, count--)
		{
			if (*text == c)
				return text;
		}
		return NULL;
	}
	static wchar_t *move(wchar_t *to, const wchar_t *from, size_t count) { return (wchar_t *)memmove(to, from, count * sizeof(wchar_t)); }
	static wchar_t *copy(wchar_t *to, const wchar_t *from, size_t count) { return (wchar_t *)memcpy(to, from, count * sizeof(wchar_t)); }
	static void assign(wchar_t &a, const wchar_t &b) { a = b; }
	static wchar_t *assign(wchar_t *text, size_t count, wchar_t c)
	{
		for (size_t i = 0; i < count; i++)
			text[i] = c;
		return text;
	}
};
#endif
#undef swprintf
#undef vswprintf
#undef _swprintf
#define swprintf PortSwprintf
#define _swprintf PortSwprintf
#define vswprintf PortVswprintf

#ifdef __cplusplus
#include "exact.h"
#endif

// Precision and rounding of the x87. The port calculates with single precision instead (see docs/PORTING.md)
#undef _MCW_PC
#undef _MCW_EM
#undef _MCW_RC
#undef _PC_24
#undef _PC_53
#undef _RC_NEAR
#undef _RC_CHOP
#define _MCW_PC 0x00030000
#define _MCW_EM 0x0008001F
#define _MCW_RC 0x00000300
#define _PC_24 0x00020000
#define _PC_53 0x00010000
#define _RC_NEAR 0
#define _RC_CHOP 0x00000300
#define _control87(value, mask) ((unsigned int)(_PC_24 | _MCW_EM | _RC_NEAR))
#define _controlfp _control87

#endif
