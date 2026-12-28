// The game calculates with infinity and with numbers that are too large, as on a PC, where nothing happens then. Each thread of the PSP starts with exceptions
// that end the program (PPSSPP does not have them), so every one that calculates calls this first
#ifndef FLOATS_H
#define FLOATS_H

static inline void AllowAllFloats()
{
#ifdef __PSP__
	unsigned int state;
	__asm__ volatile("cfc1 %0, $31" : "=r"(state));
	__asm__ volatile("ctc1 %0, $31" : : "r"(state & ~0x0003FFFCu));		// bits 7 to 11 turn them on, the others note what happened. The rounding stays
#endif
}

#endif
