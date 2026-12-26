// The original has a copy routine for MMX here and asks the processor what it can do. The port leaves that to the C library.
#include <string.h>
#include "CopyMemory.h"

static void *CopyMemoryPlain(void *destination, const void *source, unsigned int size)
{
	return memcpy(destination, source, size);
}

CopyMemoryFunction g_copyMemory = CopyMemoryPlain;
