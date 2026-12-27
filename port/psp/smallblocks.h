// See SmallBlocks.cpp. Whoever calls these has the lock of malloc
#ifndef SMALLBLOCKS_H
#define SMALLBLOCKS_H

#include <stddef.h>

enum { SMALL_BLOCK = 256 };
void *TakeSmallBlock(size_t size);		// NULL: there is no room
void GiveSmallBlock(void *memory);
size_t GetSmallBlockSize(const void *memory);		// 0: it is not one
unsigned int GetSmallBlocksInUse();

#endif
