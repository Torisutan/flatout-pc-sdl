// HOME and sleep mode, see sleep.h.
#include <pspkernel.h>
#include <psppower.h>
#include <pspsuspend.h>
#include "floats.h"
#include "sleep.h"
#include "../src/Port.h"

static volatile unsigned int s_numSleeps, s_numChanges;
static volatile bool s_isAsleep;
static volatile unsigned long long s_asleepSince, s_timeAsleep;

unsigned int GetNumSleeps() { return s_numSleeps; }
bool IsAsleep() { return s_isAsleep; }

static char *volatile s_extra;
static volatile bool s_wantsExtra, s_isLeaving;
static void TakeExtra()
{
	void *memory = NULL;
	int size = 0;
	if (!s_isLeaving && !s_extra && !sceKernelVolatileMemTryLock(0, &memory, &size))
	{
		if (size >= EXTRA_MEMORY)
			s_extra = (char *)memory;
		else
			sceKernelVolatileMemUnlock(0);
	}
}
char *GetExtraMemory()
{
	s_wantsExtra = true;
	if (!s_isAsleep)
		TakeExtra();
	return s_extra;
}

void GiveBackExtraMemory()
{
	s_isLeaving = true;
	if (!s_extra)
		return;
	s_extra = NULL;
	sceKernelVolatileMemUnlock(0);
}

// The time of day would go on
unsigned long long GetAwakeTime()
{
	unsigned long long time;
	unsigned int change;
	do
	{
		change = s_numChanges;		// the values have two halves
		time = sceKernelGetSystemTimeWide() - s_timeAsleep;
	}
	while (change != s_numChanges);
	return time;
}

int OpenAwake(const char *name, int flags)
{
	int file = sceIoOpen(name, flags, 0666);
	for (int i = 0; file < 0 && s_numSleeps && i < 100; i++)
	{
		sceKernelDelayThread(100000);
		file = sceIoOpen(name, flags, 0666);
	}
	return file;
}

bool WaitForSleep(unsigned int numSleeps)
{
	for (int i = 0; i < 50 && s_numSleeps == numSleeps; i++)
		sceKernelDelayThread(100000);
	return s_numSleeps != numSleeps;
}

static void FallAsleep()
{
	if (s_isAsleep)
		return;
	s_asleepSince = sceKernelGetSystemTimeWide();
	s_isAsleep = true;
	CloseTempFiles();		// only then all that was written is on the memory stick
	if (s_extra)
	{
		s_extra = NULL;
		sceKernelVolatileMemUnlock(0);		// or it does not fall asleep
	}
}

static void WakeUp()
{
	if (!s_isAsleep)
		return;
	scePowerSetClockFrequency(333, 333, 166);
	if (s_wantsExtra)
		TakeExtra();
	s_numSleeps = s_numSleeps + 1;
	// Whether the clock of the system stops as well is not known. A second stays, as threads went on for a moment, and time must not go back
	const unsigned long long passed = sceKernelGetSystemTimeWide() - s_asleepSince;
	if (passed > 1000000)
		s_timeAsleep = s_timeAsleep + passed - 1000000;
	s_isAsleep = false;
	s_numChanges = s_numChanges + 1;
	OpenTempFiles();
}

static int OnPower(int, int events, void *)
{
	if (events & (PSP_POWER_CB_POWER_SWITCH | PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY))
		FallAsleep();
	if (events & PSP_POWER_CB_RESUME_COMPLETE)
		WakeUp();
	return 0;
}

// HOME asks whether to leave, then the system calls this on a thread that has to be waiting for it
static int OnExit(int, int, void *) { sceKernelExitGame(); return 0; }

static int WaitForSystem(SceSize, void *)
{
	AllowAllFloats();
	sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", OnExit, NULL));
	scePowerRegisterCallback(-1, sceKernelCreateCallback("power", OnPower, NULL));
	for (int seconds = 0; ; seconds = s_isAsleep ? seconds + 1 : 0)
	{
		sceKernelDelayThreadCB(1000000);
		if (seconds >= 5)
			WakeUp();		// the switch was touched, but it stayed on
	}
	return 0;
}

void StartSystemThread()
{
	SceUID thread = sceKernelCreateThread("system", WaitForSystem, 0x11, 4096, 0, NULL);
	if (thread >= 0)
		sceKernelStartThread(thread, 0, NULL);
}
