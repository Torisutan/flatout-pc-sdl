// Measures what an emulator does not tell: how long the graphics chip, the memory and the memory stick of a real PSP take for what the game asks of them.
// Everything here is made up, there are no files of the game. The numbers are on the screen and in result.txt next to the program.
#include <malloc.h>
#include <math.h>
#include <pspaudio.h>
#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <psppower.h>
#include <pspsascore.h>
#include <pspsuspend.h>
#include <psputility.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PSP_MODULE_INFO("psptest", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

enum { WIDTH = 480, HEIGHT = 272, ROW = 512, LIST_WORDS = 65536 };
static unsigned int __attribute__((aligned(64))) s_list[LIST_WORDS], s_frame[1024];
static FILE *s_file;
static char s_text[8192];
static int s_length;

// The screen is only written between the measurements: they use the same memory
static void Print(const char *format, ...)
{
	char line[256];
	va_list arguments;
	va_start(arguments, format);
	vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	if (s_file)
	{
		fputs(line, s_file);
		fflush(s_file);
	}
	int length = strlen(line);
	if (s_length + length < (int)sizeof(s_text))
	{
		memcpy(s_text + s_length, line, length + 1);
		s_length += length;
	}
}
static double Now() { return sceKernelGetSystemTimeWide() / 1000.0; }

// One list is written first and then sent, so that the time is that of the chip alone
struct Timing { double m_cpu, m_chip; };
static bool s_isSmall;		// only one pixel may be drawn: what is left are the vertices
template <class T> static Timing Measure(T draw, int mode = GU_SEND)
{
	Timing best = { 1e9, 1e9 };
	for (int i = 0; i < 5; i++)
	{
		sceGuStart(GU_DIRECT, s_frame);
		sceGuScissor(0, 0, WIDTH, HEIGHT);
		sceGuClearColor(0xFF402010);
		sceGuClearDepth(0);
		sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
		if (s_isSmall)
			sceGuScissor(0, 0, 1, 1);
		sceGuFinish();
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
		sceKernelDcacheWritebackInvalidateAll();
		double start = Now();
		sceGuStart(mode, s_list);
		draw();
		sceGuFinish();
		double written = Now();
		if (mode == GU_SEND)
		{
			sceKernelDcacheWritebackAll();
			written = Now();
			sceGuSendList(GU_TAIL, s_list, NULL);
		}
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);		// all lists
		double end = Now();
		if (end - written < best.m_chip)
			best.m_chip = end - written;
		if (written - start < best.m_cpu)
			best.m_cpu = written - start;
	}
	return best;
}

// Like the packed vertices of the game
struct Vertex { short m_u, m_v; unsigned int m_color; short m_x, m_y, m_z, m_more; };
enum { FORMAT = GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D };
enum { COLUMNS = 56, ROWS = 301 };		// 300 strips of 110 triangles
static Vertex *s_shared, *s_strips, *s_triangles;
static unsigned short *s_stripIndices, *s_triangleIndices;
template <class T> static T *Allocate(int count)
{
	T *memory = (T *)memalign(64, (count * sizeof(T) + 63) & ~63);
	if (!memory)
		Print("no memory for %d bytes\n", (int)(count * sizeof(T)));
	return memory;
}

static bool MakeTriangles()
{
	enum { STRIP = COLUMNS * 2, LIST = (COLUMNS - 1) * 6 };
	s_shared = Allocate<Vertex>(COLUMNS * ROWS);
	s_strips = Allocate<Vertex>((ROWS - 1) * STRIP);
	s_triangles = Allocate<Vertex>((ROWS - 1) * LIST);
	s_stripIndices = Allocate<unsigned short>((ROWS - 1) * STRIP);
	s_triangleIndices = Allocate<unsigned short>((ROWS - 1) * LIST);
	if (!s_shared || !s_strips || !s_triangles || !s_stripIndices || !s_triangleIndices)
		return false;
	for (int row = 0; row < ROWS; row++)
	{
		for (int column = 0; column < COLUMNS; column++)
		{
			// Rows of 8 pixels that start again at the top, triangles of 32 pixels
			Vertex &vertex = s_shared[row * COLUMNS + column];
			vertex.m_u = column * 512;
			vertex.m_v = row * 512;
			vertex.m_color = 0xFF808080 + column * 0x010203;
			vertex.m_x = (short)((column * 8 + 16 - 240) * 100);
			vertex.m_y = (short)(((row % 34) * 8 - 136) * 100);
			vertex.m_z = 0;
			vertex.m_more = 0;
		}
	}
	for (int row = 0; row < ROWS - 1; row++)
	{
		// The row below the last one is the first one again: that strip has no height worth mentioning, so it is taken from the row before
		int first = (row % 34 == 33 ? row - 1 : row) * COLUMNS;
		for (int column = 0; column < COLUMNS; column++)
		{
			s_stripIndices[row * STRIP + column * 2] = first + column;
			s_stripIndices[row * STRIP + column * 2 + 1] = first + COLUMNS + column;
			if (column == COLUMNS - 1)
				continue;
			const int corners[6] = { first + column, first + COLUMNS + column, first + column + 1, first + column + 1, first + COLUMNS + column, first + COLUMNS + column + 1 };
			for (int k = 0; k < 6; k++)
				s_triangleIndices[row * LIST + column * 6 + k] = corners[k];
		}
	}
	for (int i = 0; i < (ROWS - 1) * STRIP; i++)
		s_strips[i] = s_shared[s_stripIndices[i]];
	for (int i = 0; i < (ROWS - 1) * LIST; i++)
		s_triangles[i] = s_shared[s_triangleIndices[i]];
	return true;
}

static void SetView()
{
	ScePspFMatrix4 one = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } }, view = one;
	view.x.x = 32768.0f / 100.0f / 240.0f;
	view.y.y = -32768.0f / 100.0f / 136.0f;
	sceGuSetMatrix(GU_PROJECTION, &view);
	sceGuSetMatrix(GU_VIEW, &one);
	sceGuSetMatrix(GU_MODEL, &one);
}

// A texture with random contents: every kind of block or color is valid
static unsigned char *s_pixels;
static unsigned int __attribute__((aligned(64))) s_palette[256];
struct TextureKind { const char *m_name; int m_format, m_bits; bool m_isSwizzled; };
static const TextureKind s_kinds[] =
{
	{ "DXT1", GU_PSM_DXT1, 4, false }, { "DXT5", GU_PSM_DXT5, 8, false }, { "CLUT4", GU_PSM_T4, 4, true }, { "CLUT8", GU_PSM_T8, 8, true },
	{ "CLUT8 not swizzled", GU_PSM_T8, 8, false }, { "5650", GU_PSM_5650, 16, true }, { "8888", GU_PSM_8888, 32, true },
};
static void UseTexture(const TextureKind &kind, int size, int numLevels = 1)
{
	sceGuEnable(GU_TEXTURE_2D);
	if (kind.m_format == GU_PSM_T4 || kind.m_format == GU_PSM_T8)
	{
		sceGuClutMode(GU_PSM_8888, 0, kind.m_format == GU_PSM_T4 ? 15 : 255, 0);
		sceGuClutLoad(kind.m_format == GU_PSM_T4 ? 2 : 32, s_palette);
	}
	sceGuTexMode(kind.m_format, numLevels - 1, 0, kind.m_isSwizzled);
	unsigned char *pixels = s_pixels;
	for (int level = 0; level < numLevels; level++)
	{
		int width = size >> level, row = kind.m_bits * width / 8 < 16 ? 128 / kind.m_bits : width;
		sceGuTexImage(level, width, width, row, pixels);
		pixels += (row * width * kind.m_bits / 8 + 63) & ~63;
	}
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	// PPSSPP 1.20 crashes with DXT, levels and smooth pixels
	const bool isDxt = kind.m_format == GU_PSM_DXT1 || kind.m_format == GU_PSM_DXT5;
	sceGuTexFilter(numLevels == 1 ? GU_LINEAR : isDxt ? GU_NEAREST_MIPMAP_NEAREST : GU_LINEAR_MIPMAP_NEAREST, GU_LINEAR);
	sceGuTexWrap(GU_REPEAT, GU_REPEAT);
	sceGuTexFlush();
}

static void TestTriangles()
{
	Print("33000 triangles of 32 pixels, chip ms: whole picture / one pixel\n");
	static const char *s_names[] = { "list, indices", "strips, indices", "list", "strips" };
	for (int texture = 0; texture < 3; texture++)
	{
		static const char *s_textures[] = { "no texture", "DXT1 64", "CLUT4 64" };
		for (int kind = 0; kind < 4; kind++)
		{
			double times[2];
			for (int small = 0; small < 2; small++)
			{
				s_isSmall = small;
				times[small] = Measure([&]()
				{
					SetView();
					sceGuDisable(GU_TEXTURE_2D);
					if (texture)
						UseTexture(s_kinds[texture == 1 ? 0 : 2], 64);
					for (int row = 0; row < ROWS - 1; row++)
					{
						if (kind == 0)
							sceGuDrawArray(GU_TRIANGLES, FORMAT | GU_INDEX_16BIT, (COLUMNS - 1) * 6, s_triangleIndices + row * (COLUMNS - 1) * 6, s_shared);
						else if (kind == 1)
							sceGuDrawArray(GU_TRIANGLE_STRIP, FORMAT | GU_INDEX_16BIT, COLUMNS * 2, s_stripIndices + row * COLUMNS * 2, s_shared);
						else if (kind == 2)
							sceGuDrawArray(GU_TRIANGLES, FORMAT, (COLUMNS - 1) * 6, NULL, s_triangles + row * (COLUMNS - 1) * 6);
						else
							sceGuDrawArray(GU_TRIANGLE_STRIP, FORMAT, COLUMNS * 2, NULL, s_strips + row * COLUMNS * 2);
					}
				}).m_chip;
			}
			s_isSmall = false;
			Print(" %-10s %-15s %6.2f / %6.2f\n", s_textures[texture], s_names[kind], times[0], times[1]);
		}
	}
}

struct Corner { float m_u, m_v; float m_x, m_y, m_z; };
static Corner *s_corners;
// The whole picture ten times, in squares of 32 pixels
static void FillPicture(float texels, int size, int layers)
{
	enum { ACROSS = WIDTH / 32 };
	const int down = (HEIGHT + 31) / 32;
	for (int y = 0; y < down; y++)
	{
		for (int x = 0; x <= ACROSS; x++)
		{
			for (int k = 0; k < 2; k++)
			{
				Corner &corner = s_corners[y * (ACROSS + 1) * 2 + x * 2 + k];
				corner.m_u = x * 32 * texels / size;
				corner.m_v = (y + k) * 32 * texels / size;
				corner.m_x = x * 32 / 240.0f - 1.0f;
				corner.m_y = 1.0f - (y + k) * 32 / 136.0f;
				corner.m_z = 0.0f;
			}
		}
	}
	sceKernelDcacheWritebackAll();
	ScePspFMatrix4 one = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
	sceGuSetMatrix(GU_PROJECTION, &one);
	sceGuSetMatrix(GU_VIEW, &one);
	sceGuSetMatrix(GU_MODEL, &one);
	sceGuColor(0xFFFFFFFF);
	for (int i = 0; i < layers; i++)
	{
		for (int y = 0; y < down; y++)
			sceGuDrawArray(GU_TRIANGLE_STRIP, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, (ACROSS + 1) * 2, NULL, s_corners + y * (ACROSS + 1) * 2);
	}
}

static void TestTextures()
{
	Print("The picture filled 10 times, chip ms: 1 / 4 texels a pixel, 4 with mipmaps (DXT not smooth)\n");
	for (int size = 64; size <= 256; size *= 4)
	{
		for (const TextureKind &kind : s_kinds)
		{
			double times[3];
			for (int i = 0; i < 3; i++)
				times[i] = Measure([&]()
				{
					UseTexture(kind, size, i == 2 ? 3 : 1);
					sceGuTexLevelMode(i == 2 ? GU_TEXTURE_CONST : GU_TEXTURE_AUTO, i == 2 ? 2.0f : 0.0f);
					FillPicture(i ? 4.0f : 1.0f, size, 10);
				}).m_chip;
			Print(" %3d %-19s %6.2f %6.2f %6.2f\n", size, kind.m_name, times[0], times[1], times[2]);
		}
	}
	double flat = Measure([]() { sceGuDisable(GU_TEXTURE_2D); FillPicture(1.0f, 64, 10); }).m_chip;
	double blended = Measure([]() { sceGuDisable(GU_TEXTURE_2D); sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); FillPicture(1.0f, 64, 10); sceGuDisable(GU_BLEND); }).m_chip;
	double shortColors = Measure([]() { sceGuDrawBufferList(GU_PSM_5650, (void *)0, ROW); sceGuDisable(GU_TEXTURE_2D); FillPicture(1.0f, 64, 10); sceGuDrawBufferList(GU_PSM_8888, (void *)0, ROW); }).m_chip;
	Print(" no texture %.2f, blended %.2f, 16 bit picture %.2f\n", flat, blended, shortColors);
}

static void TestDraws()
{
	auto draw = []()
	{
		SetView();
		sceGuDisable(GU_TEXTURE_2D);
		for (int i = 0; i < 600; i++)
			sceGuDrawArray(GU_TRIANGLE_STRIP, FORMAT, 8, NULL, s_strips + i * 8);
	};
	Timing sent = Measure(draw), direct = Measure(draw, GU_DIRECT);
	Print("600 draws, processor ms: sent at the end %.2f, directly %.2f\n", sent.m_cpu, direct.m_cpu);
}

static void TestMemory()
{
	enum { SIZE = 1 << 20 };
	unsigned int *memory = Allocate<unsigned int>(SIZE / 4), *copy = Allocate<unsigned int>(SIZE / 4);
	if (!memory || !copy)
		return;
	memset(memory, 1, SIZE);
	volatile unsigned int sum = 0;
	double times[4];
	sceKernelDcacheWritebackInvalidateAll();
	times[0] = Now();
	unsigned int all = 0;
	for (int i = 0; i < SIZE / 4; i++)
		all += memory[i];
	times[1] = Now();
	sum = all;
	unsigned int place = 1;
	for (int i = 0; i < 100000; i++)
	{
		place = place * 1664525 + 1013904223 + sum * 0;
		all += memory[(place >> 8) % (SIZE / 4)];
	}
	times[2] = Now();
	sum = all;
	memcpy(copy, memory, SIZE);
	times[3] = Now();
	Print("Memory, ms: 1 MB read %.2f, 100000 reads anywhere %.2f, 1 MB copied %.2f\n", times[1] - times[0], times[2] - times[1], times[3] - times[2]);
	free(memory);
	free(copy);
}

static void TestSound()
{
	static SceSasCore __attribute__((aligned(64))) s_core;
	static short __attribute__((aligned(64))) s_out[1024 * 2], s_pcm[4096];
	sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
	int loaded = sceUtilityLoadModule(PSP_MODULE_AV_SASCORE);
	int result = __sceSasInit(&s_core, 256, 32, PSP_SAS_OUTPUTMODE_STEREO, 44100);
	if (result < 0)
	{
		Print("Sound hardware: %08x, module %08x\n", result, loaded);
		return;
	}
	for (int i = 0; i < 4096; i++)
		s_pcm[i] = (short)(sinf(i * 0.0981747704f) * 8000.0f);
	sceKernelDcacheWritebackAll();
	for (int voice = 0; voice < 32; voice++)
	{
		__sceSasSetVoicePCM(&s_core, voice, s_pcm, 4096, 0);
		__sceSasSetPitch(&s_core, voice, 2048 + voice * 100);
		__sceSasSetVolume(&s_core, voice, 100, 100, 0, 0);
		__sceSasSetSimpleADSR(&s_core, voice, 0x000F, 0);
		__sceSasSetKeyOn(&s_core, voice);
	}
	// The processor may be free while it waits: a second thread counts how much is left for it
	static volatile unsigned int s_count;
	static volatile bool s_ends;
	s_count = 0;
	s_ends = false;
	SceUID thread = sceKernelCreateThread("counter", [](SceSize, void *) -> int { while (!s_ends) s_count = s_count + 1; return 0; }, 0x60, 0x1000, 0, NULL);
	sceKernelStartThread(thread, 0, NULL);
	double start = Now();
	sceKernelDelayThread(50000);
	double perMs = s_count / (Now() - start);
	unsigned int before = s_count;
	start = Now();
	for (int i = 0; i < 200; i++)
		__sceSasCore(&s_core, s_out);
	double time = Now() - start, free = (s_count - before) / perMs;
	s_ends = true;
	sceKernelWaitThreadEnd(thread, NULL);
	sceKernelDeleteThread(thread);
	Print("Sound hardware, 32 voices for 10 ms of sound: %.3f ms, of them the processor %.3f\n", time / 200 * 441 / 256, (time - free) / 200 * 441 / 256);
}

static void TestCard()
{
	enum { SIZE = 8 << 20, PIECE = 1 << 18 };
	unsigned char *memory = Allocate<unsigned char>(PIECE);
	if (!memory)
		return;
	SceUID file = sceIoOpen("psptest.tmp", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
	bool isWritten = file >= 0;
	double start = Now();
	for (int i = 0; i < SIZE / PIECE && isWritten; i++)
		isWritten = sceIoWrite(file, memory, PIECE) == PIECE;
	double written = Now() - start;
	if (file >= 0)
		sceIoClose(file);
	file = sceIoOpen("psptest.tmp", PSP_O_RDONLY, 0777);
	if (isWritten && file >= 0)
	{
		Print("Memory stick: 8 MB written in %.0f ms; ms for a read somewhere, usual and longest\n", written);
		unsigned int place = 1;
		for (int size = 2048; size <= PIECE; size *= size < 65536 ? 2 : 4)
		{
			double all = 0.0, longest = 0.0;
			const int count = size < 65536 ? 60 : 20;
			for (int i = 0; i < count; i++)
			{
				place = place * 1664525 + 1013904223;
				start = Now();
				sceIoLseek32(file, (place >> 8) % ((SIZE - PIECE) / 2048) * 2048, PSP_SEEK_SET);
				sceIoRead(file, memory, size);
				double time = Now() - start;
				all += time;
				longest = time > longest ? time : longest;
			}
			Print(" %3d KB %6.2f %6.2f\n", size / 1024, all / count, longest);
		}
	}
	else
		Print("Memory stick: 8 MB could not be written\n");
	if (file >= 0)
		sceIoClose(file);
	sceIoRemove("psptest.tmp");
	free(memory);
}

int main()
{
	const int freeMemory = sceKernelTotalFreeMemSize(), freePiece = sceKernelMaxFreeMemSize();
	scePowerSetClockFrequency(333, 333, 166);
	s_file = fopen("result.txt", "w");
	pspDebugScreenInit();
	pspDebugScreenPrintf("Measuring, this takes about a minute. The picture flickers.\n");
	sceKernelDelayThread(1500000);
	Print("psptest 1, firmware %08x, processor %d MHz, bus %d MHz\n", sceKernelDevkitVersion(), scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
	Print("Memory left after the start: %d KB, largest piece %d KB, 1024 KB are kept from the heap\n", freeMemory / 1024, freePiece / 1024);
	int least = 0, most = 64 << 20;		// the largest that malloc can give
	while (most - least > 1024)
	{
		int middle = (least + most) / 2;
		void *volatile memory = malloc(middle);
		(memory ? least : most) = middle;
		free(memory);
	}
	Print("Largest piece of the heap: %d KB\n", least / 1024);
	void *extra = NULL;
	int extraSize = 0, result = sceKernelVolatileMemTryLock(0, &extra, &extraSize);
	Print("Extra memory: %08x, %d KB at %p\n", result, extraSize / 1024, extra);
	if (!result)
		sceKernelVolatileMemUnlock(0);

	s_pixels = Allocate<unsigned char>(512 * 1024);
	s_corners = Allocate<Corner>(1024);
	unsigned int random = 1;
	for (int i = 0; s_pixels && i < 512 * 1024; i++)
	{
		random = random * 1664525 + 1013904223;
		s_pixels[i] = random >> 16;
	}
	for (unsigned int &color : s_palette)
	{
		random = random * 1664525 + 1013904223;
		color = random | 0xFF000000;
	}
	sceGuInit();
	sceGuStart(GU_DIRECT, s_frame);
	sceGuDrawBuffer(GU_PSM_8888, (void *)0, ROW);
	sceGuDispBuffer(WIDTH, HEIGHT, (void *)0, ROW);
	sceGuDepthBuffer((void *)(ROW * HEIGHT * 4), ROW);
	sceGuOffset(2048 - WIDTH / 2, 2048 - HEIGHT / 2);
	sceGuViewport(2048, 2048, WIDTH, HEIGHT);
	sceGuDepthRange(65535, 0);
	sceGuScissor(0, 0, WIDTH, HEIGHT);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuDepthFunc(GU_GEQUAL);
	sceGuDisable(GU_CULL_FACE);
	sceGuShadeModel(GU_SMOOTH);
	sceGuFinish();
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	sceGuDisplay(GU_TRUE);
	if (s_pixels && s_corners && MakeTriangles())
	{
		TestTriangles();
		TestTextures();
		TestDraws();
	}
	free(s_shared);
	free(s_strips);
	free(s_triangles);
	free(s_stripIndices);
	free(s_triangleIndices);
	TestMemory();
	TestSound();
	TestCard();
	Print("Done\n");
	if (s_file)
		fclose(s_file);
	sceGuTerm();

	// Several pages, up and down
	pspDebugScreenInit();
	int top = 0, shown = -1;
	unsigned int last = ~0u;
	for (;;)
	{
		if (top != shown)
		{
			pspDebugScreenClear();
			int line = 0;
			for (const char *text = s_text; *text; line++)
			{
				const char *end = strchr(text, '\n');
				if (line >= top && line < top + 31)
					pspDebugScreenPrintf("%.*s\n", (int)(end - text) < 66 ? (int)(end - text) : 66, text);
				text = end + 1;
			}
			pspDebugScreenPrintf("\nUp/down: more. Cross: end. Also in result.txt next to the program");
			shown = top;
		}
		SceCtrlData pad;
		sceCtrlReadBufferPositive(&pad, 1);
		unsigned int pressed = pad.Buttons & ~last;
		last = pad.Buttons;
		if (pressed & PSP_CTRL_DOWN)
			top += 20;
		if ((pressed & PSP_CTRL_UP) && top)
			top -= 20;
		if (pressed & PSP_CTRL_CROSS)
			break;
	}
	sceKernelExitGame();
	return 0;
}
