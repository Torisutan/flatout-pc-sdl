// What a program of the PSP says about itself, and how it starts.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <mutex>
#include <unistd.h>
#include "floats.h"
#include "smallblocks.h"
#include <pspkernel.h>
#include <psppower.h>

// Nothing is drawn with the renderers of SDL. One for the PSP would bring 1 MB of its own and this name keeps it out of the program
struct NoRenderer { bool (*m_create)(void *renderer, void *window, unsigned int properties); const char *m_name; };
extern "C" { NoRenderer PSP_RenderDriver = { [](void *, void *, unsigned int) { return false; }, "none" }; }

// The same for its renderer without a graphics chip and for all that copies between pictures, 0.6 MB. Without them SDL says that it cannot copy
struct NoBlit { unsigned int m_from, m_to; int m_flags; unsigned int m_processor; void *m_function; };
extern "C"
{
	NoRenderer SW_RenderDriver = { [](void *, void *, unsigned int) { return false; }, "none" };
	bool SW_CreateRendererForSurface(void *, void *, unsigned int) { return false; }
	NoBlit SDL_GeneratedBlitFuncTable[] = { { 0, 0, 0, 0, 0 } };
	void *SDL_CalculateBlit0(void *) { return 0; }
	void *SDL_CalculateBlit1(void *) { return 0; }
	void *SDL_CalculateBlitN(void *) { return 0; }
	void *SDL_CalculateBlitA(void *) { return 0; }
	void SDL_Blit_Slow(void *) {}
	void SDL_Blit_Slow_Float(void *) {}
	bool SDL_RLESurface(void *) { return false; }
	void SDL_UnRLESurface(void *) {}
}

PSP_MODULE_INFO("FlatOut", 0, 0, 2);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(512);
PSP_HEAP_SIZE_KB(-512);		// all but what other threads and the system need. The stack of this one is taken already

// There is no environment, so its variables are lines such as NAME=value in flatout.env next to the program
__attribute__((constructor(101))) static void ReadEnvironment()
{
	AllowAllFloats();
	scePowerSetClockFrequency(333, 333, 166);
	SceUID file = sceIoOpen("flatout.env", PSP_O_RDONLY, 0);
	if (file < 0)
		return;
	static char text[4096];
	int size = sceIoRead(file, text, sizeof(text) - 1);
	sceIoClose(file);
	text[size > 0 ? size : 0] = '\0';
	for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n"))
	{
		if (char *value = strchr(line, '='))
		{
			*value++ = '\0';
			setenv(line, value, 1);
		}
	}
}

// Reads a part of a file. Another thread may read the same file, so the place and the reading belong together
extern "C" ssize_t pread(int file, void *buffer, size_t size, off_t offset)
{
	static std::mutex s_mutex;
	std::lock_guard<std::mutex> lock(s_mutex);
	off_t before = lseek(file, 0, SEEK_CUR);
	if (lseek(file, offset, SEEK_SET) < 0)
		return -1;
	ssize_t result = read(file, buffer, size);
	lseek(file, before, SEEK_SET);
	return result;
}

// Small blocks are in a place of their own, see SmallBlocks.cpp
static void *TakeSmall(struct _reent *reent, size_t size)
{
	if (size > SMALL_BLOCK)
		return NULL;
	__malloc_lock(reent);
	void *memory = TakeSmallBlock(size);
	__malloc_unlock(reent);
	return memory;
}
extern "C" void __real__free_r(struct _reent *reent, void *memory);
extern "C" void *__real__realloc_r(struct _reent *reent, void *memory, size_t size);
extern "C" void *__real__memalign_r(struct _reent *reent, size_t alignment, size_t size);
extern "C" void *__wrap__malloc_r(struct _reent *reent, size_t size);
extern "C" void __wrap__free_r(struct _reent *reent, void *memory)
{
	if (!GetSmallBlockSize(memory))
	{
		__real__free_r(reent, memory);
		return;
	}
	__malloc_lock(reent);
	GiveSmallBlock(memory);
	__malloc_unlock(reent);
}
extern "C" void *__wrap__realloc_r(struct _reent *reent, void *memory, size_t size)
{
	if (!memory)
		return __wrap__malloc_r(reent, size);
	size_t before = GetSmallBlockSize(memory);
	if (!before && size > SMALL_BLOCK)
		return __real__realloc_r(reent, memory, size);
	if (before >= size && before <= size + 64)
		return memory;
	if (!before)
		before = _malloc_usable_size_r(reent, memory);
	void *other = __wrap__malloc_r(reent, size);
	if (!other)
		return before >= size ? memory : NULL;
	memcpy(other, memory, before < size ? before : size);
	__wrap__free_r(reent, memory);
	return other;
}
extern "C" void *__wrap__calloc_r(struct _reent *reent, size_t count, size_t size)
{
	if (size && count > ~(size_t)0 / size)
		return NULL;
	void *memory = __wrap__malloc_r(reent, count * size);
	return memory ? memset(memory, 0, count * size) : NULL;
}
extern "C" void *__wrap__memalign_r(struct _reent *reent, size_t alignment, size_t size)
{
	return __real__memalign_r(reent, alignment, size > SMALL_BLOCK ? size : SMALL_BLOCK + 1);		// it looks in front of the block, where only large ones have their size
}

// Where the memory ends, there is no other sign of it
bool FreeOldPiece();	// see Renderer.cpp
extern "C" void *__real__malloc_r(struct _reent *reent, size_t size);
extern "C" void *__wrap__malloc_r(struct _reent *reent, size_t size)
{
	void *memory = TakeSmall(reent, size);
	if (!memory)
		memory = __real__malloc_r(reent, size);
	while (!memory && size && FreeOldPiece())
		memory = __real__malloc_r(reent, size);
	if (!memory && size)
	{
		char text[120];
		sceIoWrite(2, text, snprintf(text, sizeof(text), "no memory for %u bytes, %d KB in use, from %p\n", (unsigned)size, _mallinfo_r(reent).uordblks / 1024, __builtin_return_address(0)));
	}
	return memory;
}
