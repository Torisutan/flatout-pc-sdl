// Copies memory with the routine that fits the processor.
// File name: inferred (0x4d96c0, 0x4d98a0 and 0x4d9e30 belong together, everybody else calls through the pointer).
#ifndef COPYMEMORY_H
#define COPYMEMORY_H

// name: inferred - called through a pointer in 0x4fa7e0 and 0x4ff150 with (destination, source, size)
typedef void *(*CopyMemoryFunction)(void *destination, const void *source, unsigned int size);
extern CopyMemoryFunction g_copyMemory;	// 0x00694368


#endif
