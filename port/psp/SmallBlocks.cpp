// Memory for small blocks. The game has 25000 of them, for scripts, lists and names, about 1.2 MB in the menu as well as in a race. Between the large ones they
// would leave no room in one piece for the next race. So they are in a place of their own: pages with blocks of one size each
#include "smallblocks.h"

namespace
{
enum { PAGE_SIZE = 4096, NUM_PAGES = 336, UNIT = 8, NUM_SIZES = SMALL_BLOCK / UNIT + 1, NONE = 0 };

// Memory is asked for before the first constructor runs, so all of this starts as zeros. Numbers of pages and blocks count from 1
struct Page
{
	unsigned short m_size;		// of a block, in units
	unsigned short m_used, m_touched;		// blocks: taken now, and taken at least once
	unsigned short m_free;		// the first one that was given back, it holds the number of the next
	unsigned short m_before, m_next;
};
Page s_table[NUM_PAGES + 1];
unsigned short s_open[NUM_SIZES];		// pages of a size that have room
unsigned short s_empty;		// pages that were given back
unsigned int s_numTouched, s_inUse;
char s_memory[NUM_PAGES * PAGE_SIZE] __attribute__((aligned(64)));

void Link(unsigned int number)
{
	Page &page = s_table[number];
	unsigned short &first = s_open[page.m_size];
	page.m_before = NONE;
	page.m_next = first;
	if (first)
		s_table[first].m_before = number;
	first = number;
}
void Unlink(unsigned int number)
{
	Page &page = s_table[number];
	(page.m_before ? s_table[page.m_before].m_next : s_open[page.m_size]) = page.m_next;
	if (page.m_next)
		s_table[page.m_next].m_before = page.m_before;
}
char *GetBlock(unsigned int number, unsigned int block) { return s_memory + (number - 1) * PAGE_SIZE + (block - 1) * s_table[number].m_size * UNIT; }
}

void *TakeSmallBlock(size_t size)
{
	unsigned int units = size ? (size + UNIT - 1) / UNIT : 1, number = s_open[units];
	if (!number)
	{
		if (s_empty)
		{
			number = s_empty;
			s_empty = s_table[number].m_next;
		}
		else if (s_numTouched < NUM_PAGES)
			number = ++s_numTouched;
		else
			return NULL;
		s_table[number] = Page();
		s_table[number].m_size = units;
		Link(number);
	}
	Page &page = s_table[number];
	char *block;
	if (page.m_free)
	{
		block = GetBlock(number, page.m_free);
		page.m_free = *(unsigned short *)block;
	}
	else
		block = GetBlock(number, ++page.m_touched);
	if (++page.m_used == PAGE_SIZE / UNIT / units)
		Unlink(number);
	s_inUse += units * UNIT;
	return block;
}

size_t GetSmallBlockSize(const void *memory)
{
	unsigned int offset = (const char *)memory - s_memory;
	return offset < sizeof(s_memory) ? s_table[offset / PAGE_SIZE + 1].m_size * UNIT : 0;
}

void GiveSmallBlock(void *memory)
{
	unsigned int offset = (char *)memory - s_memory, number = offset / PAGE_SIZE + 1;
	Page &page = s_table[number];
	*(unsigned short *)memory = page.m_free;
	page.m_free = offset % PAGE_SIZE / (page.m_size * UNIT) + 1;
	s_inUse -= page.m_size * UNIT;
	if (page.m_used-- == PAGE_SIZE / UNIT / page.m_size)
		Link(number);
	if (page.m_used)
		return;
	Unlink(number);
	page.m_next = s_empty;
	s_empty = number;
}

unsigned int GetSmallBlocksInUse() { return s_inUse; }
