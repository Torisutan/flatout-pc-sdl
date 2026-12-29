// Sleep mode, Sleep.cpp: the memory stick forgets the files that were open, so whoever keeps one opens it again
#ifndef PORT_PSP_SLEEP_H
#define PORT_PSP_SLEEP_H

unsigned int GetNumSleeps();			// another number: files from before are gone
bool WaitForSleep(unsigned int numSleeps);	// after an error, which may come before the news: was there a sleep since that number?
int OpenAwake(const char *name, int flags);	// sceIoOpen, but after a sleep it waits until the memory stick is there again
unsigned long long GetAwakeTime();		// microseconds, without those in sleep mode
bool IsAsleep();						// from the news on until it is awake
// The 4 MB of memory that programs may only have while they are awake. NULL: another one has it. What was there is lost after a sleep
char *GetExtraMemory();
enum { EXTRA_MEMORY = 4 << 20 };
void CloseTempFiles();					// before it, nobody can use them until they are opened
void OpenTempFiles();

// Before the program goes away, when nothing plays or draws any more
void GiveBackExtraMemory();
#endif
