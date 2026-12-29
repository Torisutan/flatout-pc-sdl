// The picture on the PSP. Its graphics chip has no shaders, but those of the game only do a few things: a color per vertex or light from above and from
// the sun, times a texture, sometimes doubled. The chip can do this by itself, so each shader is reduced to which of these it does.
//
// What the game fills only once is packed: models, and the track, which goes into a file. Other vertices stay where the game puts them and only change
// their order there: the chip wants the position last.
#include <pspgu.h>
#include <pspge.h>
#include <pspdisplay.h>
#include <pspkernel.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <map>
#include <memory>
#include <vector>
#include "pspvertices.h"
#include "sleep.h"
#include "voices.h"
#include "tempfile.h"
#include "../src/NullDevice.h"
#include "../src/Pictures.h"
#include "../src/Port.h"
#include "../src/PspPicture.h"
#include "../src/ShaderCode.h"
#include "../src/Window.h"

namespace
{

// As lrintf, which newlib does without the instruction for it
inline long ToNearest(float value)
{
	float bits;
	int result;
	__asm__("cvt.w.s %0, %1" : "=f"(bits) : "f"(value));
	__asm__("mfc1 %0, %1" : "=r"(result) : "f"(bits));
	return result;
}

enum { WIDTH = 480, HEIGHT = 272, ROW = 512, SCREEN_SIZE = ROW * HEIGHT * 2, LIST_SIZE = 256 << 10 };
unsigned int __attribute__((aligned(16))) s_list[LIST_SIZE / 4];

struct Counts { unsigned int m_pictures, m_draws, m_skipped, m_triangles, m_vertices, m_converted, m_flushes, m_clipped; unsigned long long m_waited; unsigned int m_loads, m_loaded, m_mostInPicture, m_pushed, m_plain, m_repeated; } s_counts;

// Vertices and indices that only exist until the list is drawn
enum { SPARE_SIZE = 192 << 10 };
char __attribute__((aligned(64))) s_spare[SPARE_SIZE];
UINT s_spareUsed;

// Three pictures: one is on the screen until the next blank, one waits for that blank, and the chip draws the third. With two it would draw what can be seen
enum { NUM_PICTURES = 3 };
int s_picture;						// the one that is drawn
int s_shown = NUM_PICTURES - 1;		// the one that was handed to the screen last
unsigned int s_shownAt[2];			// the number of the blank when the last one and the one before were handed over
volatile bool s_isPending;			// a whole picture is with the chip and nobody has waited for it
volatile bool s_isShown;
void Show()
{
	if (s_isShown)
		return;
	s_isShown = true;
	s_shownAt[1] = s_shownAt[0];
	s_shownAt[0] = sceDisplayGetVcount();
	s_shown = s_picture;
	sceDisplaySetFrameBuf((char *)sceGeEdramGetAddr() + s_picture * SCREEN_SIZE, ROW, PSP_DISPLAY_PIXEL_FORMAT_565, PSP_DISPLAY_SETBUF_NEXTFRAME);
}
// From the interrupt when the chip is done with a list
void ListDone(int)
{
	if (s_isPending)
		Show();
}
// The shadows of cars are drawn into textures, for which the chip needs its own memory. Behind the pictures and the depth 144 KB are for them: two textures of 128 and
// ten of 64 pixels, with 16 bits. They are only good for one picture, in which the first ones to be drawn get the large ones
// The rest, 816 KB, is for vertices: while the chip reads them from the memory of the processor, that one has to wait. On a PSP-1000 this was 8 ms of a picture
enum { TARGETS = SCREEN_SIZE * NUM_PICTURES + ROW * HEIGHT * 2, NUM_LARGE_TARGETS = 2, NUM_TARGETS = 12, LARGE_TARGET = 128, SMALL_TARGET = 64 };
enum { CHIP_ROOM = TARGETS + (NUM_LARGE_TARGETS * LARGE_TARGET * LARGE_TARGET + (NUM_TARGETS - NUM_LARGE_TARGETS) * SMALL_TARGET * SMALL_TARGET) * 2, CHIP_ROOM_SIZE = (2 << 20) - CHIP_ROOM };
int s_numTargets;
unsigned int s_targetPicture = 1;
const void *s_sent;		// the texture that the chip has. NULL after everything that can change what is there

// The game goes on while the chip draws the rest of a picture. Whatever touches memory that the chip may read, or draws again, comes here first
void FinishPicture();

// The processor keeps 16 KB of the program at hand, and Draw alone had almost as much. What it does not need for each draw is not put into it
#define APART __attribute__((noinline))
#define RARE __attribute__((noinline, cold))

// Hands over what is in the list, and waits until it is drawn
void Flush()
{
	if (s_isPending)
	{
		FinishPicture();
		return;
	}
	s_spareUsed = 0;
	s_sent = NULL;
	unsigned long long start = GetMachineClock();
	sceGuFinish();
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	sceGuStart(GU_DIRECT, s_list);
	s_counts.m_flushes++;
	s_counts.m_waited += GetMachineClock() - start;
}

// The vertices and indices of a track take 10 MB, but a picture needs less than one of it. So they are in a file, and only the pieces that were drawn last
// are in memory. The chip reads them until the picture is finished. Textures are there as well
// Vertices and their indices lie in turns in the file, so that what a draw needs is one read (see SimplifyParts in PspData.cpp). For all others they are one after
// the other: the vertices from m_start on, the indices behind them. Only who reads has to know where a cell is
struct Cells
{
	struct Cell { UINT m_vertices, m_indices; };		// where it starts, in bytes. The last one is the end of both
	std::vector<Cell> m_cells;
	UINT m_start = 0, m_indexStart = 0, m_size = 0;
	~Cells()
	{
		s_all.erase(std::remove(s_all.begin(), s_all.end(), this), s_all.end());
		if (m_size)
			GetTrackFile().Remove(m_start, m_size);
	}
	static UINT GetPlace(UINT offset)
	{
		for (const Cells *cells : s_all)
		{
			if (offset < cells->m_start || offset >= cells->m_start + cells->m_size)
				continue;
			const bool isIndex = offset >= cells->m_indexStart;
			const UINT inside = offset - (isIndex ? cells->m_indexStart : cells->m_start);
			const auto next = std::upper_bound(cells->m_cells.begin(), cells->m_cells.end() - 1, inside, [isIndex](UINT place, const Cell &cell) { return place < (isIndex ? cell.m_indices : cell.m_vertices); });
			return cells->m_start + inside + (isIndex ? next->m_vertices : (next - 1)->m_indices);
		}
		return offset;
	}
	static std::vector<Cells *> s_all;
};
std::vector<Cells *> Cells::s_all;

class PageFile
{
public:
	struct Piece
	{
		UINT m_offset = 0, m_size = 0;
		char *m_memory = NULL;
		unsigned int m_picture = 0;		// the last one that it was in
		unsigned int m_missing = 0;		// the last one that had no room for it
		Piece *m_before = NULL, *m_next = NULL;		// drawn before and after it, when it is in memory
		Piece *m_chain = NULL;		// see Get
		UINT m_user = 0;
		bool m_isListed = false;
		bool m_isMade = false;		// not from the file, see Get
		bool m_isFresh = false;		// was read ahead and nobody has got it yet
		FileRead m_read;
	};
	enum { NOWHERE = TempFile::NOWHERE, SMALLEST = 64 << 10, LEAST_ROOM = 1088 << 10, LARGEST_GAP = 160 << 10 };

	// Returns the place in the file, NOWHERE when it has to stay in memory
	UINT Write(const std::vector<char> &data, UINT smallest = SMALLEST)
	{
		if (data.size() < smallest)
			return NOWHERE;
		return GetTrackFile().Write(data.data(), data.size());
	}
	// True: it was read from the file again
	bool Use(Piece &piece, bool isAgain = false, bool isAhead = false)
	{
		bool isNew = !piece.m_memory;
		if (isNew)
		{
			if (piece.m_missing == m_picture && !isAgain)
				return false;		// all that is left is in this picture
			if (piece.m_isMade)
				FindChipRoom(piece);
			while (!piece.m_memory && m_used + piece.m_size > m_budget && m_oldest && m_oldest->m_picture != m_picture)
				Drop(*m_oldest);
			if (!piece.m_memory && !m_inRoom.Find(piece))
			{
				// Only the gap that a dropped one leaves can be large enough. To search all of them again each time took 90 ms for one large piece
				while (!piece.m_memory && m_oldest && m_oldest->m_picture != m_picture)
				{
					const int place = m_inRoom.Has(*m_oldest) ? m_inRoom.GetNumber(*m_oldest) : -1;
					Drop(*m_oldest);
					if (place >= 0)
						m_inRoom.PutInto(piece, place);
				}
			}
			if (!piece.m_memory)
				piece.m_memory = (char *)memalign(64, GetRoom(piece));
			if (!piece.m_memory)
			{
				// Without smaller textures in the next pictures everything would be read again for each of them
				piece.m_missing = m_picture;
				m_fullUntil = m_picture + 150;
				return false;
			}
			const bool isLater = isAhead && GetTrackFile().ReadLater(piece.m_read, Cells::GetPlace(piece.m_offset), piece.m_memory, piece.m_size, m_turn);
			if (!piece.m_isMade && !isLater && !GetTrackFile().Read(Cells::GetPlace(piece.m_offset), piece.m_memory, piece.m_size))
			{
				Free(piece);
				return false;
			}
			if (!piece.m_isMade && !isLater)
				sceKernelDcacheWritebackRange(piece.m_memory, piece.m_size);
			m_used += piece.m_size;
			s_counts.m_loads++;
			s_counts.m_loaded += piece.m_size;
		}
		else if (piece.m_picture != m_picture)
			Unlink(piece);
		if (isNew || piece.m_picture != m_picture)
		{
			piece.m_before = m_newest;
			piece.m_next = NULL;
			(m_newest ? m_newest->m_next : m_oldest) = &piece;
			m_newest = &piece;
			piece.m_picture = m_picture;
			m_inPicture += piece.m_size;
		}
		return isNew;
	}
	// For one that may still be on its way, see ReadAhead
	void UseRead(Piece &piece)
	{
		if (piece.m_read.m_state != FileRead::NONE)
		{
			const bool isRead = piece.m_read.Finish() || GetTrackFile().Read(Cells::GetPlace(piece.m_offset), piece.m_memory, piece.m_size);
			piece.m_read.m_state = FileRead::NONE;
			if (!isRead)
				Drop(piece);
		}
		Use(piece);
	}
	// Also takes the place of what was drawn in this picture. The chip must be done with it
	void MakeRoom(Piece &piece)
	{
		while (!piece.m_memory && m_oldest)
		{
			Drop(*m_oldest);
			Use(piece, true);
		}
	}
	void Drop(Piece &piece)
	{
		if (!piece.m_memory)
			return;
		Free(piece);
		Forget(piece);
	}
	void Forget(Piece &piece)
	{
		Unlink(piece);
		m_used -= piece.m_size;
		if (!piece.m_isListed)
			return;
		Piece **place = &GetList(piece.m_offset);
		while (*place != &piece)
			place = &(*place)->m_chain;
		*place = piece.m_chain;
		delete &piece;
	}
	// A part of a buffer in the file. There are thousands of them on a track, so only those in memory are known. A user has indices in an order of its own.
	// NULL: it cannot be read. isMade: whoever calls this fills it when it is new, and the offset only is a name for it
	char *Get(UINT offset, UINT size, UINT user, bool *isNew = NULL, bool isMade = false)
	{
		Piece *piece = GetList(offset);
		while (piece && (piece->m_offset != offset || piece->m_size != size || piece->m_user != user))
			piece = piece->m_chain;
		if (isNew)
			*isNew = !piece || piece->m_isFresh;
		if (piece)
		{
			piece->m_isFresh = false;
			if (piece->m_read.m_state != FileRead::NONE)
			{
				const bool isRead = piece->m_read.Finish() || GetTrackFile().Read(Cells::GetPlace(piece->m_offset), piece->m_memory, piece->m_size);
				piece->m_read.m_state = FileRead::NONE;
				if (!isRead)
				{
					Drop(*piece);
					return NULL;
				}
			}
			Use(*piece);
			return piece->m_memory;
		}
		piece = new Piece;
		piece->m_offset = offset;
		piece->m_size = size;
		piece->m_user = user;
		piece->m_isMade = isMade;
		Use(*piece);
		if (!piece->m_memory)
		{
			delete piece;
			return NULL;
		}
		piece->m_isListed = true;
		piece->m_chain = GetList(offset);		// not before Use, which can drop others of the list
		GetList(offset) = piece;
		return piece->m_memory;
	}
	// Lets a thread read it, while the game goes on until it needs it
	void ReadAhead(UINT offset, UINT size, UINT user)
	{
		if (Has(offset, size, user))
			return;
		Piece *piece = new Piece;
		piece->m_offset = offset;
		piece->m_size = size;
		piece->m_user = user;
		piece->m_isFresh = true;
		Use(*piece, false, true);
		if (!piece->m_memory)
		{
			delete piece;
			return;
		}
		piece->m_isListed = true;
		piece->m_chain = GetList(offset);
		GetList(offset) = piece;
	}
	bool Has(UINT offset, UINT size, UINT user)
	{
		Piece *piece = GetList(offset);
		while (piece && (piece->m_offset != offset || piece->m_size != size || piece->m_user != user))
			piece = piece->m_chain;
		return piece != NULL;
	}
	void Forget(UINT offset, UINT size, UINT user)
	{
		Piece *piece = GetList(offset);
		while (piece && (piece->m_offset != offset || piece->m_size != size || piece->m_user != user))
			piece = piece->m_chain;
		if (piece)
			Drop(*piece);
	}
	// For a buffer that goes away
	void DropParts(UINT offset, UINT size)
	{
		for (Piece *&list : m_lists)
			for (Piece *piece = list; piece; )
			{
				Piece *next = piece->m_chain;
				if (piece->m_offset >= offset && piece->m_offset < offset + size)
					Drop(*piece);
				piece = next;
			}
	}
	void DropParts(const std::vector<std::pair<UINT, UINT>> &parts)
	{
		UINT from = ~0u, to = 0;
		for (const std::pair<UINT, UINT> &part : parts)
		{
			from = min(from, part.first);
			to = max(to, part.first + part.second);
		}
		for (Piece *&list : m_lists)
			for (Piece *piece = list; piece; )
			{
				Piece *next = piece->m_chain;
				const UINT offset = piece->m_offset;
				bool isStale = false;
				for (size_t i = 0; i < parts.size() && !isStale && offset >= from && offset < to; i++)
					isStale = offset >= parts[i].first && offset < parts[i].first + parts[i].second;
				if (isStale)
					Drop(*piece);
				piece = next;
			}
	}
	// Gives memory back to the heap. False: all that is left there is in the picture that is drawn now
	bool DropOldest()
	{
		for (Piece *piece = m_oldest; piece && piece->m_picture != m_picture; piece = piece->m_next)
			if (!m_inRoom.Has(*piece) && !m_inChip.Has(*piece))
			{
				Drop(*piece);
				return true;
			}
		return false;
	}
	// There is room for a quarter more than a picture needs, or everything would be read again for each one. It gets smaller slowly.
	// The chip must be done with the picture
	void PictureDone()
	{
		// A picture that needs too much gets smaller textures instead of gaps
		m_isFull = m_picture < m_fullUntil || m_inPicture > (m_isFull ? m_room - (320 << 10) : m_room - (32 << 10));
		m_budget = max(max(m_room + (m_chip ? (UINT)CHIP_ROOM_SIZE : 0), m_inPicture / 4 * 5), m_budget - 4096);
		if (!IsAsleep())
			PushTogether();
		m_inRoom.CloseUp();
		m_inChip.CloseUp();
		m_picture++;
		s_counts.m_mostInPicture = max(s_counts.m_mostInPicture, m_inPicture);
		m_inPicture = 0;
	}

	bool m_isFull = false;
	unsigned int m_turn = 0;		// of what is read ahead now

	// Before the first picture, and after the PSP has slept: the extra memory is empty then, or it is not there any more
	RARE void FindRoom()
	{
		for (Places *places : { &m_inRoom, &m_inChip })
		{
			for (size_t i = places->m_pieces.size(); i-- > 0; )
				if (places->m_pieces[i])
					Drop(*places->m_pieces[i]);
			places->CloseUp();
		}
		char *extra = GetExtraMemory();
		m_chip = extra ? (char *)sceGeEdramGetAddr() + CHIP_ROOM : NULL;		// see FindPlain, without it there is nothing to put there
		m_isLarge = extra != NULL;
		if (!extra && !m_own)
			m_own = (char *)memalign(64, LEAST_ROOM);
		m_start = extra ? extra : m_own;
		m_room = extra ? (UINT)(EXTRA_MEMORY - VOICE_ROOM) : m_own ? (UINT)LEAST_ROOM : 0;
		m_budget = m_room + (m_chip ? (UINT)CHIP_ROOM_SIZE : 0);
		m_inRoom.m_start = m_start;
		m_inRoom.m_size = m_room;
		m_inChip.m_start = m_chip;
		m_inChip.m_size = m_chip ? (UINT)CHIP_ROOM_SIZE : 0;
		m_numSleeps = GetNumSleeps();
	}
	bool m_isLarge = false;
	unsigned int m_numSleeps = 0;

private:
	char *m_own = NULL;
	enum { NUM_LISTS = 256 };
	Piece *&GetList(UINT offset) { return m_lists[(offset ^ offset >> 8 ^ offset >> 16) % NUM_LISTS]; }
	static UINT GetRoom(const Piece &piece) { return (piece.m_size + 63) & ~63; }
	// Pieces come and go all the time. In the heap that leaves gaps that are too small after some minutes, so most of them are in a place of their own.
	// There are more than a thousand, and each new one looks for the first gap that is large enough. So where they are is in a list of its own, next to each
	// other: half as a number of 64 bytes from the start, half how many. One that went away leaves an entry without a size and a piece
	struct Places
	{
		char *m_start = NULL;
		UINT m_size = 0, m_numEmpty = 0;
		std::vector<unsigned int> m_spans;
		std::vector<Piece *> m_pieces;

		bool Has(const Piece &piece) const { return piece.m_memory >= m_start && piece.m_memory < m_start + m_size; }
		static UINT GetUnits(const Piece &piece) { return max(GetRoom(piece) >> 6, 1u); }
		int GetNumber(const Piece &piece) const
		{
			int number = std::lower_bound(m_spans.begin(), m_spans.end(), (unsigned int)(piece.m_memory - m_start) >> 6 << 16) - m_spans.begin();
			while (!m_pieces[number])
				number++;		// an empty one can have the same start
			return number;
		}
		// before: the entry behind the gap
		void Put(Piece &piece, size_t before, UINT start)
		{
			const unsigned int span = start << 16 | GetUnits(piece);
			piece.m_memory = m_start + (start << 6);
			size_t first = before;
			while (first > 0 && !m_pieces[first - 1])
				first--;
			if (first < before)		// the first empty one in the gap. The piece can reach over others behind it, which have to stay in order
			{
				m_spans[first] = span;
				m_pieces[first] = &piece;
				m_numEmpty--;
				for (size_t i = first + 1; i < before; i++)
					m_spans[i] = (start + (span & 0xFFFF)) << 16;
				return;
			}
			m_spans.insert(m_spans.begin() + before, span);
			m_pieces.insert(m_pieces.begin() + before, &piece);
		}
		bool Find(Piece &piece)
		{
			const UINT units = GetUnits(piece), number = m_spans.size();
			UINT start = 0;
			for (UINT i = 0; i < number; i++)
			{
				const unsigned int span = m_spans[i];
				if (!(span & 0xFFFF))
					continue;
				if ((span >> 16) >= start + units)
				{
					Put(piece, i, start);
					return true;
				}
				start = (span >> 16) + (span & 0xFFFF);
			}
			if ((m_size >> 6) < start + units)
				return false;
			Put(piece, number, start);
			return true;
		}
		// Into the gap around an empty entry, when it is large enough
		bool PutInto(Piece &piece, size_t empty)
		{
			size_t before = empty, behind = empty;
			while (before > 0 && !m_pieces[before - 1])
				before--;
			while (behind < m_pieces.size() && !m_pieces[behind])
				behind++;
			const UINT start = before ? (m_spans[before - 1] >> 16) + (m_spans[before - 1] & 0xFFFF) : 0, end = behind < m_spans.size() ? m_spans[behind] >> 16 : m_size >> 6;
			if (end < start + GetUnits(piece))
				return false;
			Put(piece, behind, start);
			return true;
		}
		void TakeOut(Piece &piece)
		{
			const int number = GetNumber(piece);
			m_spans[number] &= 0xFFFF0000;
			m_pieces[number] = NULL;
			m_numEmpty++;
		}
		void CloseUp()
		{
			if (!m_numEmpty)
				return;
			size_t to = 0;
			for (size_t i = 0; i < m_pieces.size(); i++)
				if (m_pieces[i])
				{
					m_spans[to] = m_spans[i];
					m_pieces[to++] = m_pieces[i];
				}
			m_spans.resize(to);
			m_pieces.resize(to);
			m_numEmpty = 0;
		}
	};
	static_assert(EXTRA_MEMORY - VOICE_ROOM < 4 << 20 && LEAST_ROOM < 4 << 20 && CHIP_ROOM_SIZE < 4 << 20, "a place has 16 bits");
	// What was not drawn for a second can go for it
	void FindChipRoom(Piece &piece)
	{
		if (!m_chip || m_inChip.Find(piece))
			return;
		for (Piece *oldest = m_oldest; oldest && oldest->m_picture + 30 <= m_picture; )
		{
			Piece *next = oldest->m_next;
			if (m_inChip.Has(*oldest))
			{
				const int place = m_inChip.GetNumber(*oldest);
				Drop(*oldest);
				if (m_inChip.PutInto(piece, place))
					return;
			}
			oldest = next;
		}
	}
	void Free(Piece &piece)
	{
		if (piece.m_read.m_state == FileRead::WAITING)
			piece.m_read.Finish();
		piece.m_read.m_state = FileRead::NONE;
		if (m_inRoom.Has(piece))
			m_inRoom.TakeOut(piece);
		else if (m_inChip.Has(piece))
			m_inChip.TakeOut(piece);
		else
			free(piece.m_memory);
		piece.m_memory = NULL;
	}
	// Makes one large gap out of small ones, when none is left between the pieces of the last picture
	void PushTogether()
	{
		UINT largest = 0, used = 0;
		char *start = m_start;
		for (const Piece *piece : m_inRoom.m_pieces)
		{
			if (!piece || piece->m_picture != m_picture)
				continue;
			largest = max(largest, (UINT)(piece->m_memory - start));
			start = piece->m_memory + GetRoom(*piece);
			used += GetRoom(*piece);
		}
		largest = max(largest, (UINT)(m_start + m_room - start));
		if (largest >= LARGEST_GAP || m_room - used < largest + (32 << 10))
			return;
		start = m_start;
		for (size_t i = 0; i < m_inRoom.m_pieces.size(); i++)
		{
			if (!m_inRoom.m_pieces[i])
				continue;
			Piece &piece = *m_inRoom.m_pieces[i];
			if (piece.m_picture != m_picture)
			{
				Drop(piece);
				continue;
			}
			if (piece.m_memory != start)
			{
				if (piece.m_read.m_state == FileRead::WAITING)
					piece.m_read.Finish();
				memmove(start, piece.m_memory, piece.m_size);
				sceKernelDcacheWritebackRange(start, piece.m_size);
				piece.m_memory = start;
				m_inRoom.m_spans[i] = (unsigned int)(start - m_start) >> 6 << 16 | Places::GetUnits(piece);
			}
			start += GetRoom(piece);
		}
		s_counts.m_pushed++;
	}
	void Unlink(Piece &piece)
	{
		(piece.m_before ? piece.m_before->m_next : m_oldest) = piece.m_next;
		(piece.m_next ? piece.m_next->m_before : m_newest) = piece.m_before;
	}
	char *m_start = NULL;		// the room
	UINT m_room = 0;
	char *m_chip = NULL;
	Places m_inRoom, m_inChip;
	UINT m_used = 0, m_inPicture = 0, m_budget = 0;
	unsigned int m_picture = 1, m_fullUntil = 0;
	Piece *m_oldest = NULL, *m_newest = NULL;
	Piece *m_lists[NUM_LISTS] = {};
} s_pages;
std::vector<std::pair<UINT, UINT>> s_stale;
// The copies of vertices that have changed, see FindPlain. To look for them takes as long for one part as for all, so it waits for the next draw
RARE void DropStale()
{
	s_pages.DropParts(s_stale);
	s_stale.clear();
}

void FinishPicture()
{
	if (!s_isPending)
		return;
	unsigned long long start = GetMachineClock();
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	Show();
	s_isPending = false;
	// The next one goes to where the one before the last was, which is on the screen until there was a blank after the last but one
	if (sceDisplayGetVcount() == s_shownAt[1])
		sceDisplayWaitVblankStart();
	s_picture = (s_picture + 1) % NUM_PICTURES;
	s_spareUsed = 0;
	s_numTargets = 0;
	s_targetPicture++;
	s_pages.PictureDone();
	PictureDrawn();
	sceGuStart(GU_DIRECT, s_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)(s_picture * SCREEN_SIZE), ROW);
	s_counts.m_flushes++;
	s_counts.m_waited += GetMachineClock() - start;
}

SceUID s_thread = -1;		// the one that draws

template <class T> struct Buffer : MemoryBuffer<T>
{
	explicit Buffer(UINT size) : MemoryBuffer<T>(size) {}
	~Buffer()
	{
		Flush();
		if (m_place == PageFile::NOWHERE)
			return;
		s_pages.DropParts(m_place, m_placeSize);
		if (!m_cells)		// they do it when both are gone
			GetTrackFile().Remove(m_place, m_placeSize);
	}
	HRESULT Lock(UINT offset, UINT size, void **data, DWORD flags)
	{
		if (m_place != PageFile::NOWHERE)
			return D3DERR_INVALIDCALL;
		FinishPicture();
		if ((flags & D3DLOCK_DISCARD) && m_used)
		{
			Flush();		// the chip may still read the old content
			m_used = false;
		}
		return MemoryBuffer<T>::Lock(offset, size, data, flags);
	}
	// Into the file, when it is large and does not change any more
	RARE void PutAway()
	{
		m_place = s_pages.Write(this->m_memory);
		if (m_place == PageFile::NOWHERE)
			return;
		m_placeSize = this->m_memory.size();
		std::vector<char>().swap(this->m_memory);
		this->m_changedFrom = ~0u;
		this->m_changedTo = 0;
	}
	bool m_used = false;
	UINT m_place = PageFile::NOWHERE, m_placeSize = 0;
	std::shared_ptr<Cells> m_cells;
};
struct IndexBuffer;
bool PutTogether(IndexBuffer &indices);
struct IndexBuffer : Buffer<IDirect3DIndexBuffer9>
{
	IndexBuffer(UINT size, DWORD usage) : Buffer(size), m_isDynamic(usage & D3DUSAGE_DYNAMIC) {}
	HRESULT Unlock()
	{
		if (!m_isDynamic && !m_memory.empty() && !m_changedFrom && m_changedTo >= m_memory.size())
		{
			if (!PutTogether(*this))
				PutAway();
			if (m_place == PageFile::NOWHERE)
				Share();
		}
		return D3D_OK;
	}
	// Equal cars have equal indices. One of them is enough
	struct Shared
	{
		std::vector<char> m_memory;
		std::map<unsigned long long, UINT> m_numLarge;		// by the first index and the count, for those that PutLargeFirst has put in order
	};
	void Share()
	{
		static std::vector<std::weak_ptr<Shared>> s_all;
		for (size_t i = 0; i < s_all.size(); )
		{
			std::shared_ptr<Shared> other = s_all[i].lock();
			if (!other)
			{
				s_all[i] = s_all.back();
				s_all.pop_back();
				continue;
			}
			if (other->m_numLarge.empty() && other->m_memory == m_memory)
				m_shared = other;
			i++;
		}
		if (!m_shared)
		{
			m_shared = std::make_shared<Shared>();
			m_shared->m_memory.swap(m_memory);
			sceKernelDcacheWritebackRange(m_shared->m_memory.data(), m_shared->m_memory.size());
			s_all.push_back(m_shared);
		}
		std::vector<char>().swap(m_memory);
		m_changedFrom = ~0u;
		m_changedTo = 0;
	}
	char *GetMemory() { return m_shared ? m_shared->m_memory.data() : m_memory.data(); }
	std::shared_ptr<Shared> m_shared;
	HRESULT Lock(UINT offset, UINT size, void **data, DWORD flags)
	{
		if (m_shared)
		{
			Flush();
			m_memory = m_shared->m_memory;		// it changes, the others do not
			m_shared.reset();
		}
		if (m_isDynamic && offset + size > m_memory.size() && !m_memory.empty())
		{
			Flush();		// the chip may still read the old place
			m_memory.resize(offset + size);
		}
		return Buffer::Lock(offset, size, data, flags);
	}
	bool m_isDynamic;
};
// A model that bends with bones: drivers and wipers. The chip takes up to eight bones for a draw, and every one of them takes time for each vertex. So the
// triangles are split into groups with few bones, with the weights in front of each vertex. The original has two bones and their weights in the color
struct Skin
{
	enum { FEW_BONES = 3, MOST_BONES = 8 };
	struct Group
	{
		std::vector<unsigned char> m_bones;
		UINT m_vertices, m_firstIndex, m_numIndices;		// place of the vertices in bytes
		int m_format;
		UINT GetSize() const { return ((m_bones.size() + 1) & ~1) + 14; }		// of a vertex
	};
	Skin(unsigned long long key, const KeptVertex *vertices, const unsigned short *indices, UINT count, bool isStrip);
	static unsigned int GetBones(const KeptVertex &vertex);
	void AddGroup(unsigned int bones, const KeptVertex *vertices, const unsigned short *indices, const std::vector<unsigned int> &triangles, std::vector<bool> &isDone, bool isStrip);
	unsigned long long m_key;
	std::vector<Group> m_groups;
	std::vector<char> m_vertices;
	std::vector<unsigned short> m_indices;		// of strips, only until the vertices are in their order
};
struct VertexBuffer : Buffer<IDirect3DVertexBuffer9>
{
	VertexBuffer(UINT size, DWORD usage, DWORD format) : Buffer(size), m_isDynamic(usage & D3DUSAGE_DYNAMIC), m_format(format) {}
	~VertexBuffer()
	{
		if (s_filling == this)
			s_filling = NULL;
		if (!m_skins.empty())
			Flush();		// the chip may still read them
		ForgetPlain();
		if (m_isJoined)
		{
			FinishPicture();
			s_pages.Forget((UINT)m_memory.data(), m_memory.size(), 1);
		}
		if (m_isKept)
			s_kept.erase(std::remove(s_kept.begin(), s_kept.end(), this), s_kept.end());
	}
	HRESULT Lock(UINT offset, UINT size, void **data, DWORD flags)
	{
		if (m_isShort)
		{
			static bool s_isTold;
			if (!s_isTold)
				fprintf(stderr, "a packed vertex buffer is changed again\n");
			s_isTold = true;
			return D3DERR_INVALIDCALL;
		}
		ForgetPlain();
		// When the next one is filled, the one before is complete. But the loading screen also draws while the game reads a file into this one
		if (!s_filling || !s_filling->m_isLocked)
		{
			if (s_filling && s_filling != this)
				s_filling->Pack();
			s_filling = m_isDynamic ? NULL : this;
		}
		m_isLocked = true;
		if (m_isDynamic && offset + size > m_memory.size() && !m_memory.empty())
		{
			Flush();		// the chip may still read the old place
			m_memory.resize(offset + size);
		}
		return Buffer::Lock(offset, size, data, flags);
	}
	HRESULT Unlock() { m_isLocked = false; return D3D_OK; }
	void Pack();
	void PutAway()
	{
		if (!m_ownIndices || !WriteTogether(*m_ownIndices))
			Buffer::PutAway();
	}
	RARE bool WriteTogether(IndexBuffer &indices);
	IndexBuffer *m_ownIndices = NULL;		// only while they are written, see Cells
	// Around the vertices of a draw, in the numbers that are in the buffer
	struct Box
	{
		unsigned long long m_key;
		float m_least[3], m_most[3];
		UINT m_firstGroup;		// ~0: they have not been needed yet
		UINT m_numLarge, m_first, m_number;		// the lowest number of a vertex, and how many of them there are up to the highest
		bool operator<(unsigned long long key) const { return m_key < key; }
	};
	std::vector<Box> m_boxes;		// in the order of their keys. Thousands on a track, so they must be small
	// Around every 16 triangles of the draws that reach over the edge of the picture
	enum { GROUP_SIZE = 16 };
	struct Group { float m_middle[3], m_radius; };
	std::vector<Group> m_groups;
	// After a dent
	void ForgetGroups()
	{
		m_groups.clear();
		for (Box &box : m_boxes)
			box.m_firstGroup = ~0u;
	}
	bool m_hasPlain = false;		// see FindPlain
	void ForgetPlain()		// those of a buffer in the file go away with it
	{
		if (!m_hasPlain || m_place != PageFile::NOWHERE)
			return;
		Flush();
		s_pages.DropParts((UINT)m_memory.data(), m_memory.size());
		m_hasPlain = false;
	}
	std::vector<Skin> m_skins;		// one for each draw of it, few
	static VertexBuffer *s_filling;
	bool m_isLocked = false;
	static std::vector<VertexBuffer *> s_kept;		// the parts of cars that get dents
	bool m_isDynamic, m_isShort = false;
	bool m_isKept = false, m_canBeKept = false;		// see KeepVertices
	bool m_isJoined = false;		// see JoinVertices
	DWORD m_format;
	float m_scale = 1.0f, m_start[3] = {}, m_coordinateScale = 1.0f, m_coordinateStart[2] = {}, m_secondScale = 1.0f;	// of short vertices
};

// See PortUseQuads. For one draw the buffer of the game looks like one with short vertices
struct Quads
{
	const QuadVertex *m_vertices;
	unsigned int m_count;
	float m_middle[3], m_reach;
} s_quads;
struct UseQuads
{
	explicit UseQuads(VertexBuffer &buffer) : m_buffer(s_quads.m_count ? &buffer : NULL)
	{
		if (!m_buffer)
			return;
		buffer.m_isShort = true;
		buffer.m_scale = s_quads.m_reach;
		memcpy(buffer.m_start, s_quads.m_middle, sizeof(buffer.m_start));
	}
	~UseQuads()
	{
		if (!m_buffer)
			return;
		m_buffer->m_isShort = false;
		m_buffer->m_scale = 1.0f;
		memset(m_buffer->m_start, 0, sizeof(m_buffer->m_start));
		s_quads.m_count = 0;
	}
	VertexBuffer *m_buffer;
};

enum ColorSource { COLOR_WHITE, COLOR_VERTEX, COLOR_TINTED, COLOR_CONSTANT, COLOR_LIT };

struct VertexShader : Counted<IDirect3DVertexShader9>
{
	explicit VertexShader(const ShaderCode &code)
	{
		for (const ShaderInstruction &instruction : code.m_instructions)
		{
			bool readsColor = false;
			int constant = -1;
			for (int i = 0; i < instruction.m_numSources; i++)
			{
				const ShaderSource &source = instruction.m_sources[i];
				m_isSkinned |= source.m_relative;
				readsColor |= source.m_file == FILE_INPUT && source.m_index == INPUT_COLOR;
				if (source.m_file == FILE_CONSTANT)
					constant = source.m_index;
				m_usesLight |= source.m_file == FILE_CONSTANT && source.m_index == 19;
				m_usesCamera |= source.m_file == FILE_CONSTANT && source.m_index == 8;
				m_usesColor |= source.m_file == FILE_INPUT && source.m_index == INPUT_COLOR;
			}
			if (instruction.m_file == FILE_COLOR && instruction.m_index == 0)
			{
				m_color = readsColor ? instruction.m_op == OP_MUL ? COLOR_TINTED : COLOR_VERTEX : m_usesLight ? COLOR_LIT : COLOR_CONSTANT;
				m_constant = constant;
			}
			if (instruction.m_file == FILE_COORDINATE && instruction.m_index == 0 && instruction.m_op == OP_ADD)
				m_offset = constant;
		}
	}
	ColorSource m_color = COLOR_WHITE;
	int m_constant = -1, m_offset = -1;
	bool m_isSkinned = false, m_usesLight = false, m_usesCamera = false, m_usesColor = false;
};

struct PixelShader : Counted<IDirect3DPixelShader9>
{
	explicit PixelShader(const ShaderCode &code)
	{
		bool usesSun = false;
		for (const ShaderInstruction &instruction : code.m_instructions)
		{
			m_hasTexture |= instruction.m_op == OP_TEX && instruction.m_index == 0;
			for (int i = 0; i < instruction.m_numSources; i++)
				usesSun |= instruction.m_sources[i].m_file == FILE_CONSTANT && instruction.m_sources[i].m_index == 2;
			m_isDoubled |= instruction.m_shift == 1;
		}
		m_isDoubled &= !usesSun;	// there the light was halved before
	}
	bool m_hasTexture = false, m_isDoubled = false;
};

unsigned int SwapColor(unsigned int color) { return (color & 0xFF00FF00) | (color >> 16 & 0xFF) | (color & 0xFF) << 16; }
unsigned int ToColor(const float *c)
{
	unsigned int color = 0;
	for (int i = 0; i < 4; i++)
		color |= (unsigned int)(max(0.0f, min(1.0f, c[i])) * 255.0f + 0.5f) << i * 8;
	return color;
}

// The chip keeps its states from one list to the next, and most draws want the same as the one before. The functions of the library send everything again, each
// through memory that is not cached. So these know what was sent last. Everything here must not be set by the library anywhere else
unsigned int s_words[256];		// for each command: the last word, 0 for none
inline void Send(unsigned int command, unsigned int value)
{
	const unsigned int word = command << 24 | (value & 0xFFFFFF);
	if (s_words[command] == word)
		return;
	s_words[command] = word;
	sceGuSendCommandi(command, value);
}
inline void SendFloat(unsigned int command, float value)
{
	unsigned int bits;
	memcpy(&bits, &value, 4);
	Send(command, bits >> 8);
}
inline void Switch(int state, bool on)
{
	enum { NUM = 15 };
	static const unsigned char s_commands[NUM] = { 0x22, 0x23, 0, 0x24, 0x21, 0x1D, 0x20, 0x1F, 0x1C, 0x1E, 0x17, 0x18, 0x19, 0x1A, 0x1B };
	Send(s_commands[state], on);
}
inline void SetAlphaFunc(int function, int value) { Send(0xDB, function | value << 8 | 0xFF0000); }
inline void SetBlendFunc(int source, int target, unsigned int sourceFixed, unsigned int targetFixed)
{
	Send(0xDF, source | target << 4);
	Send(0xE0, sourceFixed);
	Send(0xE1, targetFixed);
}
inline void SetDepthFunc(int function) { Send(0xDE, function); }
inline void SetDepthMask(bool isOff) { Send(0xE7, isOff); }
inline void SetFrontFace(int order) { Send(0x9B, order == GU_CW); }
inline void SetPixelMask(unsigned int mask)
{
	Send(0xE8, mask);
	Send(0xE9, mask >> 24);
}
inline void SetTexFunc(int function, bool isDoubled) { Send(0xC9, function | GU_TCC_RGBA << 8 | isDoubled << 16); }
inline void SetTexFilter(int smaller, int larger) { Send(0xC6, larger << 8 | smaller); }
inline void SetTexWrap(int u, int v) { Send(0xC7, v << 8 | u); }
inline void SetTexScale(float u, float v)
{
	SendFloat(0x48, u);
	SendFloat(0x49, v);
}
inline void SetTexOffset(float u, float v)
{
	SendFloat(0x4A, u);
	SendFloat(0x4B, v);
}
inline void SetTexMapMode(int mode, int source) { Send(0xC0, source << 8 | mode); }
inline void SetSunLight(int number, const ScePspFVector3 &direction)
{
	Send(0x5F + number, 0);
	SendFloat(0x63 + number * 3, direction.x);
	SendFloat(0x64 + number * 3, direction.y);
	SendFloat(0x65 + number * 3, direction.z);
}
inline void SetSunColor(int number, unsigned int color) { Send(0x90 + number * 3, color); }
inline void SetColorMaterial(int parts) { Send(0x53, parts); }
inline void SetColor(unsigned int color)
{
	Send(0x55, color);
	Send(0x58, color >> 24);
	Send(0x56, color);
	Send(0x57, color);
}
inline void SetAmbient(unsigned int color)
{
	Send(0x5C, color);
	Send(0x5D, color >> 24);
}


// The level of a texture that the chip gets, in its own format
struct Texture : MemoryTexture
{
	Texture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) : MemoryTexture(width, height, levels, usage, format, pool)
	{
		m_isTarget = usage & D3DUSAGE_RENDERTARGET;
		if (m_isTarget)
			m_levels.Get(0)->m_owner = this;
		// One of 2048 pixels is the map of a whole track, with the light and the color of the ground
		const UINT largest = max(width, height) >= 2048 ? LARGEST_MAP : LARGEST_TEXTURE;
		while (m_level + 1 < m_levels.m_count && max(m_levels.Get(m_level)->m_desc.Width, m_levels.Get(m_level)->m_desc.Height) > largest)
			m_level++;
	}
	~Texture()
	{
		if (s_filling == this)
			s_filling = NULL;
		if (m_width)
			Flush();
		TakeAway();
	}
	void TakeAway()
	{
		TakePiece(m_piece);
		TakePiece(m_plainPiece);
		TakePiece(m_smallPiece);
	}
	// The memory that the game fills is larger than what the chip gets, so only one texture at a time has it
	void StartFilling()
	{
		if (s_filling && s_filling != this)
			s_filling->Convert();
		s_filling = this;
		m_isReady = false;
		s_sent = NULL;
		std::vector<char>().swap(s_unused);
	}
	HRESULT GetSurfaceLevel(UINT level, IDirect3DSurface9 **surface)
	{
		if (level == m_level && !m_isTarget)
			StartFilling();
		return MemoryTexture::GetSurfaceLevel(level, surface);
	}
	HRESULT LockRect(UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
	{
		MemorySurface *surface = m_levels.Get(level);
		if (!surface)
			return D3DERR_INVALIDCALL;
		if (level == m_level)
		{
			if (!m_isTarget)
				StartFilling();
			return surface->LockRect(locked, rect, flags);
		}
		// Too large, or too small to be used. All rows go to the same place, as the largest ones take 4 MB
		s_unused.resize(max(s_unused.size(), (size_t)surface->m_pitch));
		locked->Pitch = 0;
		locked->pBits = s_unused.data() + (rect ? (surface->m_compressed ? rect->left / 4 : rect->left) * surface->m_unitSize : 0);
		return D3D_OK;
	}
	// Lets a thread read what Use will most likely want
	void ReadAhead()
	{
		if (m_isTarget || !m_isReady)
			return;
		PageFile::Piece &piece = s_pages.m_isFull && m_smallPiece.m_size ? m_smallPiece : m_wasPlain && m_plainPiece.m_size ? m_plainPiece : m_piece;
		if (piece.m_size && !piece.m_memory)
			s_pages.Use(piece, false, true);
	}
	bool Use(bool needsAlpha, bool isDisplay)
	{
		if (m_isTarget)
		{
			if (m_targetPicture != s_targetPicture)
				return false;
			s_sent = NULL;
			SetTexFilter(GU_LINEAR, GU_LINEAR);
			sceGuTexMode(GU_PSM_5650, 0, 0, 0);
			sceGuTexImage(0, m_width, m_width, m_width, (char *)sceGeEdramGetAddr() + m_targetPlace);
			return true;
		}
		if (!m_isReady && !Convert())
			return false;
		bool isSmall = s_pages.m_isFull && !isDisplay && m_smallPiece.m_size, isPlain = !isSmall && !needsAlpha && m_plainPiece.m_size;
		PageFile::Piece *large = isPlain ? &m_plainPiece : &m_piece;
		m_wasPlain = !needsAlpha;
		if (!isSmall && large->m_size)
		{
			s_pages.UseRead(*large);
			if (!large->m_memory && isDisplay)
			{
				// Text comes last, when the picture may have taken all room. What the chip has drawn already can go
				Flush();
				s_pages.MakeRoom(*large);
			}
			if (!large->m_memory)
			{
				// There is no gap of that size. A smaller one is better than nothing
				if (!m_smallPiece.m_size)
					return false;
				isSmall = true;
				isPlain = false;
			}
		}
		PageFile::Piece &piece = isSmall ? m_smallPiece : *large;
		if (isSmall)
		{
			s_pages.UseRead(piece);
			if (!piece.m_memory)
				return false;
		}
		const char *memory = piece.m_size ? piece.m_memory : m_data.data();
		if (s_sent == memory)
			return true;		// a new one empties the cache of the chip
		s_sent = memory;
		const bool hasPalette = m_format == GU_PSM_T4 || m_format == GU_PSM_T8;
		SetTexFilter(m_numLevels > 1 ? GU_LINEAR_MIPMAP_NEAREST : GU_LINEAR, GU_LINEAR);
		sceGuTexMode(isPlain ? GU_PSM_DXT1 : m_format, m_numLevels - 1, 0, hasPalette);
		if (!hasPalette)
		{
			const int width = m_width >> isSmall;
			sceGuTexImage(0, width, m_height >> isSmall, width, memory);
			return true;
		}
		for (int level = 0; level < m_numLevels; level++)
		{
			const int width = m_width >> level, height = m_height >> level;
			sceGuTexImage(level, width, height, GetLevelRow(m_format, width), memory);
			memory += GetLevelSize(m_format, width, height);
		}
		sceGuClutMode(GU_PSM_8888, 0, 255, 0);
		sceGuClutLoad(m_format == GU_PSM_T4 ? 2 : 32, memory);
		return true;
	}
	// Somewhere to draw to. False: it was not begun with a Clear in this picture, or there were too many
	bool FindTarget(bool isNew)
	{
		if (m_targetPicture == s_targetPicture)
			return true;
		if (!isNew || s_numTargets == NUM_TARGETS)
			return false;
		const int number = s_numTargets++, numSmall = number - NUM_LARGE_TARGETS;
		m_targetPicture = s_targetPicture;
		m_width = m_height = numSmall < 0 ? LARGE_TARGET : SMALL_TARGET;
		m_targetPlace = TARGETS + (numSmall < 0 ? number * LARGE_TARGET * LARGE_TARGET * 2 : NUM_LARGE_TARGETS * LARGE_TARGET * LARGE_TARGET * 2 + numSmall * SMALL_TARGET * SMALL_TARGET * 2);
		return true;
	}
	// The same blocks, only in another order
	bool IsKept(const MemorySurface &surface) const
	{
		const UINT width = surface.m_desc.Width, height = surface.m_desc.Height;
		return surface.m_compressed && max(width, height) <= (m_level ? LARGEST_MAP : LARGEST_TEXTURE) && min(width, height) >= 4;
	}
	bool ReadPicture(UINT level, ReadBytes read, void *file)
	{
		const MemorySurface *surface = m_levels.Get(level);
		if (level != m_level || m_isTarget || !surface->m_compressed || IsKept(*surface) || max(surface->m_desc.Width, surface->m_desc.Height) <= LARGEST_PICTURE)
			return false;
		if (s_filling && s_filling != this)
			s_filling->Convert();
		m_isReady = false;
		s_sent = NULL;
		std::vector<char>().swap(s_unused);
		return Convert(read, file);
	}
	// One that --psp-data has made
	void TakeReady(const ReadyPicture &ready, ReadBytes read, void *file)
	{
		if (s_filling && s_filling != this)
			s_filling->Convert();
		std::vector<char>().swap(s_unused);
		if (m_width)
			Flush();
		TakeAway();
		if (s_filling == this)
			s_filling = NULL;
		m_width = ready.m_width;
		m_height = ready.m_height;
		m_format = ready.m_format & 255;
		m_numLevels = max(ready.m_format >> 8, 1u);
		m_data.resize(ready.m_size);
		read(file, m_data.data(), ready.m_size);
		std::vector<char> small(ready.m_smallSize);
		if (!small.empty())
			read(file, small.data(), small.size());
		Keep(small);
	}
	// read: where the picture comes from, when it is not in the memory of the level
	bool Convert(ReadBytes read = NULL, void *file = NULL)
	{
		MemorySurface *surface = m_levels.Get(m_level);
		if (surface->m_memory.empty() && !read)
			return false;
		if (m_width)
			Flush();
		TakeAway();
		if (s_filling == this)
			s_filling = NULL;
		m_width = surface->m_desc.Width;
		m_height = surface->m_desc.Height;
		m_numLevels = 1;
		std::vector<char> small;
		if (IsKept(*surface))
		{
			m_data = surface->m_memory;
			m_format = surface->m_unitSize == 8 ? GU_PSM_DXT1 : surface->m_desc.Format == D3DFMT_DXT2 || surface->m_desc.Format == D3DFMT_DXT3 ? GU_PSM_DXT3 : GU_PSM_DXT5;
		}
		else
		{
			PackedPicture picture;
			ShrinkPicture(picture, surface->m_memory.data(), surface->m_desc.Format, surface->m_compressed, surface->m_pitch, m_width, m_height, read, file);
			m_data.swap(picture.m_data);
			small.swap(picture.m_small);
			m_width = picture.m_width;
			m_height = picture.m_height;
			m_format = picture.m_format;
		}
		std::vector<char>().swap(surface->m_memory);
		Keep(small);
		return true;
	}
	// Into the file, or in the order of the chip
	void Keep(std::vector<char> &small)
	{
		bool isInFile = m_data.size() >= SMALLEST_IN_FILE && m_data.size() < LARGEST_IN_FILE;
		std::vector<char> plain;
		if (isInFile && (m_format == GU_PSM_DXT3 || m_format == GU_PSM_DXT5))
			plain = LeaveOutAlpha(m_data);
		if (m_format >= GU_PSM_DXT1)
		{
			OrderBlocks(m_data, m_format);
			OrderBlocks(small, m_format);
		}
		OrderBlocks(plain, GU_PSM_DXT1);
		sceKernelDcacheWritebackRange(m_data.data(), m_data.size());
		m_isReady = true;
		// The map of the track is in every picture, and later there may be no room for it in one piece
		UINT place = !isInFile ? (UINT)PageFile::NOWHERE : s_pages.Write(m_data, SMALLEST_IN_FILE);
		if (place != PageFile::NOWHERE)
		{
			m_piece.m_offset = place;
			m_piece.m_size = m_data.size();
			std::vector<char>().swap(m_data);
			PutPiece(plain, m_plainPiece);
			PutPiece(small, m_smallPiece);
		}
	}

	static void PutPiece(const std::vector<char> &data, PageFile::Piece &piece)
	{
		UINT place = data.empty() ? (UINT)PageFile::NOWHERE : s_pages.Write(data, 0);
		if (place == PageFile::NOWHERE)
			return;
		piece.m_offset = place;
		piece.m_size = data.size();
	}
	static void TakePiece(PageFile::Piece &piece)
	{
		if (!piece.m_size)
			return;
		s_pages.Drop(piece);
		GetTrackFile().Remove(piece.m_offset, piece.m_size);
		piece.m_size = 0;
	}
	// The chip wants the parts of a block in another order
	static void OrderBlocks(std::vector<char> &data, int format)
	{
		const bool isShort = format == GU_PSM_DXT1;
		const size_t size = isShort ? 8 : 16;
		for (size_t i = 0; i + size <= data.size(); i += size)
		{
			unsigned int block[4], *to = (unsigned int *)&data[i];
			memcpy(block, to, size);
			const unsigned int *color = isShort ? block : block + 2;
			to[0] = color[1];
			to[1] = color[0];
			if (format == GU_PSM_DXT3)
			{
				to[2] = block[0];
				to[3] = block[1];
			}
			else if (!isShort)
			{
				to[2] = block[0] >> 16 | block[1] << 16;
				to[3] = block[1] >> 16 | block[0] << 16;
			}
		}
	}

	UINT m_level = 0;
	int m_width = 0, m_height = 0, m_format = 0, m_numLevels = 1;
	bool m_isTarget = false, m_isReady = false, m_isRaised = false;
	bool m_wasPlain = true;		// drawn without alpha the last time
	unsigned int m_targetPicture = 0, m_targetPlace = 0;		// see FindTarget
	std::vector<char> m_data;
	enum { SMALLEST_IN_FILE = 2 << 10, LARGEST_IN_FILE = 128 << 10 };
	PageFile::Piece m_piece;		// when it is in the file, with a size
	PageFile::Piece m_smallPiece;	// with half the width and height, for pictures that need too much memory
	PageFile::Piece m_plainPiece;	// the same without alpha, for what is drawn without it: the paint of cars, for example
	static Texture *s_filling;
	static std::vector<char> s_unused;		// a row for the levels that nobody needs
};
Texture *Texture::s_filling;
std::vector<char> Texture::s_unused;

// Where the values of a vertex are, and the order that the chip wants
// What a window shows of the sky, for each direction that it can have as the camera sees it. The chip finds the place from the normals. That is only exact in the
// middle of the picture. The color is already multiplied by the opacity, like the shader of the game does it: at least 0.375, more when seen from the side
struct Mirror
{
	enum { SIZE = 32, SKY = 16 };
	struct Point { float m_side, m_up, m_back; int m_opacity, m_sky, m_glass; };
	void Prepare()
	{
		for (int i = 0; i < SIZE * SIZE; i++)
		{
			float x = (i % SIZE + 0.5f) * 2.0f / SIZE - 1.0f, y = (i / SIZE + 0.5f) * 2.0f / SIZE - 1.0f;
			const float length = x * x + y * y, scale = length > 1.0f ? 1.0f / sqrtf(length) : 1.0f, z = length < 1.0f ? sqrtf(1.0f - length) : 0.0f;
			x *= scale;
			y *= scale;
			const float rest = 1.0f - z, opacity = 0.375f + 0.625f * rest * rest * rest * rest * rest;
			const Point point = { 2.0f * z * x, 2.0f * z * y, 2.0f * z * z - 1.0f, (int)(opacity * 256.0f), (int)(opacity * opacity * 256.0f), (int)(opacity * (1.0f - opacity) * 256.0f) };
			m_points[i] = point;
		}
		m_isReady = true;
	}
	// The axes of the camera in the world. Light: of the sun and from everywhere. Only every fourth row for a picture: a turn of the camera in the time of four is
	// less than a pixel here
	void Draw(MemoryCubeTexture &sky, const float *side, const float *up, const float *back, const float *sun, const float *light)
	{
		const bool isWhole = !m_isReady;
		if (!m_isReady)
			Prepare();
		m_row = (m_row + 1) % 4;
		const unsigned char *faces[6];
		for (int i = 0; i < 6; i++)
			faces[i] = (const unsigned char *)sky.m_levels.Get(0, i)->m_memory.data();
		static const float s_glass[3] = { 0.51f, 0.49f, 0.46f };		// the usual color of data/cars/shared/windows.dds
		int glass[3], shine[3];
		for (int i = 0; i < 3; i++)
		{
			glass[i] = (int)(min(light[i] + sun[i] * 0.5f, 1.0f) * s_glass[i] * 255.0f);
			shine[i] = (int)(min(sun[i], 1.0f) * 256.0f);
		}
		for (int i = 0; i < SIZE * SIZE; i++)
		{
			if (!isWhole && i / SIZE % 4 != m_row)
			{
				i += SIZE - 1;
				continue;
			}
			const Point &point = m_points[i];
			const float x = side[0] * point.m_side + up[0] * point.m_up + back[0] * point.m_back;
			const float y = side[1] * point.m_side + up[1] * point.m_up + back[1] * point.m_back;
			const float z = side[2] * point.m_side + up[2] * point.m_up + back[2] * point.m_back;
			const float farX = fabsf(x), farY = fabsf(y), farZ = fabsf(z);
			int face;
			float u, v, length;
			if (farX >= farY && farX >= farZ)
				face = x < 0.0f, length = farX, u = x < 0.0f ? z : -z, v = -y;
			else if (farY >= farZ)
				face = 2 + (y < 0.0f), length = farY, u = x, v = y < 0.0f ? -z : z;
			else
				face = 4 + (z < 0.0f), length = farZ, u = z < 0.0f ? -x : x, v = -y;
			const float scale = (SKY / 2 - 0.01f) / length;
			const unsigned char *color = faces[face] + ((int)(v * scale + SKY / 2) * SKY + (int)(u * scale + SKY / 2)) * 4;
			const int bright = color[3] * point.m_opacity >> 8;
			const int red = (color[2] * point.m_sky + glass[0] * point.m_glass + bright * shine[0]) >> 8;
			const int green = (color[1] * point.m_sky + glass[1] * point.m_glass + bright * shine[1]) >> 8;
			const int blue = (color[0] * point.m_sky + glass[2] * point.m_glass + bright * shine[2]) >> 8;
			m_pixels[i] = min(red, 255) | min(green, 255) << 8 | min(blue, 255) << 16 | min(point.m_opacity + color[3] / 2, 255) << 24;
		}
		sceKernelDcacheWritebackRange(m_pixels, sizeof(m_pixels));
	}
	alignas(64) unsigned int m_pixels[SIZE * SIZE];
	Point m_points[SIZE * SIZE];
	bool m_isReady = false;
	int m_row = 0;
	unsigned int m_picture = 0;		// that it was drawn for
};
Mirror s_mirror;

struct Layout
{
	int m_position = -1, m_normal = -1, m_color = -1, m_coordinate = -1, m_second = -1, m_size = 0, m_type = 0;
	bool m_isOnScreen = false;
};
int GetFloatFormat(const Layout &layout)
{
	return GU_VERTEX_32BITF | GU_TRANSFORM_3D | (layout.m_normal >= 0 ? GU_NORMAL_32BITF : 0) | (layout.m_color >= 0 ? GU_COLOR_8888 : 0) | (layout.m_coordinate >= 0 ? GU_TEXTURE_32BITF : 0);
}
Layout ReadLayout(const VertexDeclaration &declaration)
{
	Layout layout;
	for (const D3DVERTEXELEMENT9 &element : declaration.m_elements)
	{
		int size = element.Type == D3DDECLTYPE_FLOAT2 ? 8 : element.Type == D3DDECLTYPE_FLOAT3 ? 12 : element.Type == D3DDECLTYPE_FLOAT4 ? 16 : 4;
		layout.m_size = max(layout.m_size, element.Offset + size);
		if (element.Usage == D3DDECLUSAGE_POSITION)
			layout.m_position = element.Offset;
		else if (element.Usage == D3DDECLUSAGE_NORMAL)
			layout.m_normal = element.Offset;
		else if (element.Usage == D3DDECLUSAGE_COLOR)
			layout.m_color = element.Offset;
		else if (element.Usage == D3DDECLUSAGE_TEXCOORD && !element.UsageIndex)
			layout.m_coordinate = element.Offset;
		else if (element.Usage == D3DDECLUSAGE_TEXCOORD)
			layout.m_second = element.Offset;
		else
			layout.m_isOnScreen = true;
	}
	layout.m_type = GetFloatFormat(layout);
	return layout;
}

// What never changes gets 16 instead of 24 to 40 bytes for each vertex, with whole numbers for coordinates and position. False: it cannot.
// The coordinates in the light map go as a normal, from which the chip can make coordinates as well. The real normal is only for the shine of wet ground
struct ShortVertex { unsigned short m_u, m_v; unsigned int m_color; short m_position[4]; };
struct ShortLitVertex { unsigned short m_u, m_v; short m_second[3], m_position[3]; };
// Models have a normal and no light map: KeptVertex and KeptPlainVertex
bool IsModel(const Layout &layout) { return layout.m_second < 0 && layout.m_normal >= 0; }
int GetShortSize(const Layout &layout) { return !IsModel(layout) ? 16 : layout.m_color >= 0 ? sizeof(KeptVertex) : sizeof(KeptPlainVertex); }
int GetShortFormat(const Layout &layout)
{
	return GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D | (layout.m_second >= 0 ? GU_NORMAL_16BIT : (layout.m_normal >= 0 ? GU_NORMAL_8BIT : 0) | (layout.m_color >= 0 ? GU_COLOR_8888 : 0));
}
int GetShortPosition(const Layout &layout) { return layout.m_second >= 0 ? 10 : !IsModel(layout) ? 8 : layout.m_color >= 0 ? 12 : 8; }
void PackVertex(const VertexBuffer &buffer, const Layout &layout, const char *source, char *out)
{
	char from[64];
	memcpy(from, source, layout.m_size);
	const float *coordinates = (const float *)(from + layout.m_coordinate), *position = (const float *)(from + layout.m_position);
	unsigned short number[2];
	for (int k = 0; k < 2; k++)
		number[k] = (unsigned short)max(0.0f, min(65535.0f, (coordinates[k] - buffer.m_coordinateStart[k]) / buffer.m_coordinateScale * 32768.0f));
	short place[3];
	for (int k = 0; k < 3; k++)
		place[k] = (short)max(-32767L, min(32767L, ToNearest((position[k] - buffer.m_start[k]) / buffer.m_scale * 32768.0f)));
	if (layout.m_second >= 0)
	{
		const float *second = (const float *)(from + layout.m_second);
		*(ShortLitVertex *)out = { number[0], number[1], { (short)ToNearest(second[0] / buffer.m_secondScale * 32767.0f), (short)ToNearest(second[1] / buffer.m_secondScale * 32767.0f), 0 }, { place[0], place[1], place[2] } };
		return;
	}
	unsigned int color = layout.m_color >= 0 ? SwapColor(*(const unsigned int *)(from + layout.m_color)) : 0;
	if (!IsModel(layout))
	{
		*(ShortVertex *)out = { number[0], number[1], color, { place[0], place[1], place[2], 0 } };
		return;
	}
	signed char normal[3];
	for (int k = 0; k < 3; k++)
		normal[k] = (signed char)ToKept(((const float *)(from + layout.m_normal))[k], 127.0f, 127);
	if (layout.m_color >= 0)
		*(KeptVertex *)out = { number[0], number[1], color, { normal[0], normal[1], normal[2], 0 }, { place[0], place[1], place[2], 0 } };
	else
		*(KeptPlainVertex *)out = { number[0], number[1], { normal[0], normal[1], normal[2], 0 }, { place[0], place[1], place[2] } };
}
bool PackVertices(VertexBuffer &buffer, const Layout &layout)
{
	UINT count = buffer.m_memory.size() / layout.m_size;
	if (buffer.m_isDynamic || layout.m_coordinate < 0 || (layout.m_second < 0 && layout.m_color < 0 && layout.m_normal < 0) || buffer.m_changedFrom || !count)
		return false;
	const char *vertices = buffer.m_memory.data();
	float least[5], most[5], farthest = 0.001f;
	for (UINT i = 0; i < count; i++)
	{
		const float *position = (const float *)(vertices + i * layout.m_size + layout.m_position), *coordinates = (const float *)(vertices + i * layout.m_size + layout.m_coordinate);
		for (int k = 0; k < 5; k++)
		{
			float value = k < 3 ? position[k] : coordinates[k - 3];
			least[k] = i ? min(least[k], value) : value;
			most[k] = i ? max(most[k], value) : value;
		}
		if (layout.m_second >= 0)
		{
			const float *second = (const float *)(vertices + i * layout.m_size + layout.m_second);
			farthest = max(farthest, max(fabsf(second[0]), fabsf(second[1])));
		}
	}
	// Whole numbers are taken away, and added again by the chip, as not every texture repeats
	float first[2] = { floorf(least[3]), floorf(least[4]) }, range = max(most[3] - first[0], most[4] - first[1]);
	if (layout.m_second < 0 && !(range <= 128.0f))		// steps of an eighth of a pixel in a texture of 64
		return false;
	buffer.m_coordinateScale = max(range, 1.0f) * (32768.0f / 65535.0f);
	buffer.m_coordinateStart[0] = first[0];
	buffer.m_coordinateStart[1] = first[1];
	buffer.m_secondScale = farthest;
	for (int k = 0; k < 3; k++)
	{
		buffer.m_start[k] = (least[k] + most[k]) * 0.5f;
		buffer.m_scale = k ? max(buffer.m_scale, most[k] - least[k]) : max(most[k] - least[k], 0.001f);
	}
	buffer.m_scale *= 0.5f * (32768.0f / 32767.0f);
	bool isNear = IsModel(layout);
	for (int k = 0; k < 3; k++)
		isNear &= max(-least[k], most[k]) < KEPT_SCALE - 1;
	if (isNear)
	{
		// All with the same scale, for the dents
		buffer.m_scale = KEPT_SCALE;
		buffer.m_start[0] = buffer.m_start[1] = buffer.m_start[2] = 0.0f;
	}
	buffer.m_canBeKept = isNear;
	const int size = GetShortSize(layout);
	char *out = buffer.m_memory.data();
	for (UINT i = 0; i < count; i++, out += size)
		PackVertex(buffer, layout, vertices + i * layout.m_size, out);
	std::vector<char>(buffer.m_memory.begin(), buffer.m_memory.begin() + count * size).swap(buffer.m_memory);
	buffer.m_isShort = true;
	buffer.m_changedFrom = ~0u;
	buffer.m_changedTo = 0;
	s_counts.m_converted += count;
	sceKernelDcacheWritebackRange(buffer.m_memory.data(), buffer.m_memory.size());
	if (!isNear)
		buffer.PutAway();		// a model waits until it is drawn, see KeepVertices
	return true;
}
Layout ReadFormat(DWORD format)
{
	Layout layout;
	int count = (format & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
	layout.m_size = 12;
	layout.m_position = 0;
	if (format & D3DFVF_NORMAL)
	{
		layout.m_normal = layout.m_size;
		layout.m_size += 12;
	}
	if (format & D3DFVF_DIFFUSE)
	{
		layout.m_color = layout.m_size;
		layout.m_size += 4;
	}
	if (count > 0)
		layout.m_coordinate = layout.m_size;
	if (count > 1)
		layout.m_second = layout.m_size + 8;
	layout.m_size += count * 8;
	layout.m_type = GetFloatFormat(layout);
	return layout;
}
// As the chip reads them, when they cannot be packed
void PutInOrder(VertexBuffer &buffer, const Layout &layout)
{
	if (!buffer.m_used && PackVertices(buffer, layout))
		return;
	UINT size = layout.m_size, start = buffer.m_changedFrom / size * size, from = start, to = min(buffer.m_changedTo, (UINT)buffer.m_memory.size());
	buffer.m_changedFrom = ~0u;
	buffer.m_changedTo = 0;
	// The game writes leaves, plants and particles as the chip wants them, see LineBatch.h
	if (buffer.m_isDynamic && size == 24 && layout.m_position == 0 && layout.m_color == 12 && layout.m_coordinate == 16 && layout.m_normal < 0)
		from = to;
	for (UINT place = from; place + size <= to; place += size)
	{
		unsigned int vertex[16], *out = (unsigned int *)&buffer.m_memory[place];
		memcpy(vertex, out, size);
		if (layout.m_coordinate >= 0)
		{
			*out++ = vertex[layout.m_coordinate / 4];
			*out++ = vertex[layout.m_coordinate / 4 + 1];
		}
		if (layout.m_color >= 0)
			*out++ = SwapColor(vertex[layout.m_color / 4]);
		if (layout.m_normal >= 0)
		{
			memcpy(out, vertex + layout.m_normal / 4, 12);
			out += 3;
		}
		memcpy(out, vertex + layout.m_position / 4, 12);
		s_counts.m_converted++;
	}
	sceKernelDcacheWritebackRange(&buffer.m_memory[start], to - start);
}
VertexBuffer *VertexBuffer::s_filling;
std::vector<VertexBuffer *> VertexBuffer::s_kept;
void VertexBuffer::Pack()
{
	ForgetPlain();
	s_filling = NULL;
	if ((m_format & D3DFVF_POSITION_MASK) == D3DFVF_XYZ && m_changedTo >= m_memory.size())
	{
		const Layout layout = ReadFormat(m_format);
		if (!PackVertices(*this, layout) && !m_isDynamic && !m_changedFrom && layout.m_coordinate >= 0 && m_memory.size() >= PageFile::SMALLEST)
		{
			PutInOrder(*this, layout);
			PutAway();
		}
	}
}

bool VertexBuffer::WriteTogether(IndexBuffer &indices)
{
	const UINT size = m_isShort ? GetShortSize(ReadFormat(m_format)) : ReadFormat(m_format).m_size, numIndices = indices.m_memory.size() / 2;
	if (m_memory.size() < PageFile::SMALLEST)
		return false;
	std::shared_ptr<Cells> cells = std::make_shared<Cells>();
	const unsigned short *numbers = (const unsigned short *)indices.m_memory.data();
	for (UINT i = 0; i + 4 <= numIndices; i++)
		if (numbers[i] == 0xFFFF && numbers[i + 1] == 0xFFFF && numbers[i + 2] == 0xFFFF)
		{
			cells->m_cells.push_back({ numbers[i + 3] * size, i * 2 });
			i += 3;
		}
	const Cells::Cell end = { (UINT)m_memory.size(), (UINT)indices.m_memory.size() };
	cells->m_cells.push_back(end);
	for (UINT i = 1; i < cells->m_cells.size(); i++)
		if (cells->m_cells[i].m_vertices < cells->m_cells[i - 1].m_vertices || cells->m_cells[i].m_vertices > end.m_vertices)
			return false;
	const UINT start = GetTrackFile().Reserve(end.m_vertices + end.m_indices);
	if (start == PageFile::NOWHERE)
		return false;
	cells->m_start = start;
	cells->m_indexStart = start + end.m_vertices;
	cells->m_size = end.m_vertices + end.m_indices;
	// Not each cell alone, a write takes as long as a read
	enum { AT_ONCE = 64 << 10 };
	std::vector<char> together;
	together.reserve(AT_ONCE);
	UINT place = start;
	bool isWritten = true;
	auto put = [&](const char *data, UINT length)
	{
		while (length && isWritten)
		{
			const UINT now = min(length, (UINT)AT_ONCE - (UINT)together.size());
			together.insert(together.end(), data, data + now);
			data += now;
			length -= now;
			if (together.size() < AT_ONCE)
				continue;
			isWritten = GetTrackFile().WriteAt(place, together.data(), together.size());
			place += together.size();
			together.clear();
		}
	};
	for (UINT i = 0; i + 1 < cells->m_cells.size(); i++)
	{
		const Cells::Cell &cell = cells->m_cells[i], &next = cells->m_cells[i + 1];
		put(m_memory.data() + cell.m_vertices, next.m_vertices - cell.m_vertices);
		put(indices.m_memory.data() + cell.m_indices, next.m_indices - cell.m_indices);
	}
	if (!isWritten || (!together.empty() && !GetTrackFile().WriteAt(place, together.data(), together.size())))
		return false;		// all stays in memory
	Cells::s_all.push_back(cells.get());
	m_cells = indices.m_cells = cells;
	m_place = start;
	m_placeSize = end.m_vertices;
	indices.m_place = cells->m_indexStart;
	indices.m_placeSize = end.m_indices;
	std::vector<char>().swap(m_memory);
	std::vector<char>().swap(indices.m_memory);
	m_changedFrom = indices.m_changedFrom = ~0u;
	m_changedTo = indices.m_changedTo = 0;
	return true;
}
// The vertices come right before their indices. They wait in memory until the next ones are filled
bool PutTogether(IndexBuffer &indices)
{
	const unsigned short *numbers = (const unsigned short *)indices.m_memory.data();
	VertexBuffer *vertices = VertexBuffer::s_filling;
	if (!vertices || vertices->m_isLocked || indices.m_memory.size() < 8 || numbers[0] != 0xFFFF || numbers[1] != 0xFFFF || numbers[2] != 0xFFFF || numbers[3])
		return false;
	vertices->m_ownIndices = &indices;
	vertices->Pack();
	vertices->m_ownIndices = NULL;
	return indices.m_place != PageFile::NOWHERE;
}

// The color was turned around: the first bone and its weight are in the third and the second byte, the other bone and weight in the first and the fourth
unsigned int Skin::GetBones(const KeptVertex &vertex)
{
	const unsigned int color = vertex.m_color;
	return (color >> 8 & 0xFF ? 1u << (color >> 16 & 31) : 0) | (color >> 24 ? 1u << (color & 31) : 0);
}
void Skin::AddGroup(unsigned int bones, const KeptVertex *vertices, const unsigned short *indices, const std::vector<unsigned int> &triangles, std::vector<bool> &isDone, bool isStrip)
{
	const UINT step = isStrip ? 1 : 3, numTriangles = triangles.size();
	auto belongs = [&](UINT i) { return triangles[i] && !isDone[i] && !(triangles[i] & ~bones); };
	unsigned int used = 0;
	for (UINT i = 0; i < numTriangles; i++)
		used |= belongs(i) ? triangles[i] : 0;
	Group group;
	int places[32] = {};
	for (int i = 0; i < 32; i++)
		if (used >> i & 1)
		{
			places[i] = group.m_bones.size();
			group.m_bones.push_back(i);
		}
	const int numBones = group.m_bones.size(), start = (numBones + 1) & ~1, size = start + 14;
	group.m_vertices = m_vertices.size();
	group.m_firstIndex = m_indices.size();
	group.m_format = GU_WEIGHTS(numBones) | GU_WEIGHT_8BIT | GU_TEXTURE_16BIT | GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
	unsigned short largest = 0, numNumbers = 0;
	for (UINT i = 0; i < numTriangles * step + (isStrip ? 2 : 0); i++)
		largest = max(largest, indices[i]);
	std::vector<unsigned short> numbers(largest + 1, 0xFFFF);
	auto add = [&](unsigned short index)
	{
		if (numbers[index] == 0xFFFF)
		{
			numbers[index] = numNumbers++;
			const KeptVertex &from = vertices[index];
			m_vertices.resize(m_vertices.size() + size);
			char *out = &m_vertices[m_vertices.size() - size];
			const int first = ((from.m_color >> 8 & 0xFF) * 128 + 127) / 255;		// 128 is a whole one for the chip
			if (from.m_color >> 8 & 0xFF)
				out[places[from.m_color >> 16 & 31]] = (char)first;
			if (from.m_color >> 24)
				out[places[from.m_color & 31]] += (char)(128 - first);
			memcpy(out + start, &from.m_u, 4);
			memcpy(out + start + 4, from.m_normal, 4);
			memcpy(out + start + 8, from.m_position, 6);
		}
		m_indices.push_back(numbers[index]);
	};
	for (UINT i = 0; i < numTriangles; i++)
	{
		if (!belongs(i))
			continue;
		UINT last = i;
		for (UINT k = i + 1; isStrip && k < numTriangles && (belongs(k) || !triangles[k]); k++)
			last = triangles[k] ? k : last;
		// Behind the triangles that are there already, over ones without an area. Every second triangle of a strip is turned around
		if (m_indices.size() > group.m_firstIndex)
		{
			m_indices.push_back(m_indices.back());
			add(indices[i * step]);
		}
		if ((m_indices.size() - group.m_firstIndex & 1) != (isStrip ? i & 1 : 0))
			add(indices[i * step]);
		for (UINT k = i * step; k < last * step + 3; k++)
			add(indices[k]);
		for (UINT k = i; k <= last; k++)
			isDone[k] = true;
		i = last;
	}
	group.m_numIndices = m_indices.size() - group.m_firstIndex;
	m_groups.push_back(group);
}
Skin::Skin(unsigned long long key, const KeptVertex *vertices, const unsigned short *indices, UINT count, bool isStrip) : m_key(key)
{
	std::vector<unsigned int> triangles(count);		// the bones of each, 0: without an area
	std::map<unsigned int, UINT> left;
	std::vector<bool> isDone(count);
	unsigned int all = 0;
	for (UINT i = 0; i < count; i++)
	{
		const unsigned short *corners = indices + i * (isStrip ? 1 : 3);
		if (corners[0] == corners[1] || corners[1] == corners[2] || corners[0] == corners[2])
			continue;
		triangles[i] = GetBones(vertices[corners[0]]) | GetBones(vertices[corners[1]]) | GetBones(vertices[corners[2]]);
		if (!triangles[i])
			continue;
		all |= triangles[i];
		left[triangles[i]]++;
	}
	while (!left.empty())
	{
		// The few bones with the most triangles. When every triangle that is left has more of them: those of one triangle, at most six
		unsigned int best = left.begin()->first;
		UINT most = 0;
		const std::vector<std::pair<unsigned int, UINT>> kinds(left.begin(), left.end());		// next to each other, as this is done thousands of times
		for (int a = 0; a < 32; a++)
			for (int b = a; b < 32 && all >> a & 1; b++)
				for (int c = b; c < 32 && all >> b & 1; c++)
				{
					const unsigned int bones = 1u << a | 1u << b | 1u << c;
					if (bones & ~all)
						continue;
					UINT number = 0;
					for (const std::pair<unsigned int, UINT> &kind : kinds)
						number += kind.first & ~bones ? 0 : kind.second;
					if (number > most)
					{
						most = number;
						best = bones;
					}
				}
		AddGroup(best, vertices, indices, triangles, isDone, isStrip);
		for (std::map<unsigned int, UINT>::iterator i = left.begin(); i != left.end(); )
			i = i->first & ~best ? std::next(i) : left.erase(i);
	}
	// In the order of the strips, see FindPlain
	std::vector<char> plain;
	size_t size = 0;
	for (const Group &group : m_groups)
		size += group.m_numIndices * group.GetSize();
	plain.reserve(size);
	for (Group &group : m_groups)
	{
		const char *from = &m_vertices[group.m_vertices];
		group.m_vertices = plain.size();
		for (UINT i = 0; i < group.m_numIndices; i++)
		{
			const char *vertex = from + m_indices[group.m_firstIndex + i] * group.GetSize();
			plain.insert(plain.end(), vertex, vertex + group.GetSize());
		}
	}
	m_vertices.swap(plain);
	std::vector<unsigned short>().swap(m_indices);
	sceKernelDcacheWritebackRange(m_vertices.data(), m_vertices.size());
}

struct Declaration : VertexDeclaration
{
	explicit Declaration(const D3DVERTEXELEMENT9 *elements) : VertexDeclaration(elements), m_layout(ReadLayout(*this)) {}
	Layout m_layout;
};

int ToBlend(DWORD blend, bool isSource, unsigned int &fixed)
{
	fixed = 0;
	switch (blend)
	{
	case D3DBLEND_ONE: fixed = 0xFFFFFF; return GU_FIX;
	case D3DBLEND_SRCCOLOR: case D3DBLEND_DESTCOLOR: return isSource ? GU_DST_COLOR : GU_SRC_COLOR;
	case D3DBLEND_INVSRCCOLOR: case D3DBLEND_INVDESTCOLOR: return isSource ? GU_ONE_MINUS_DST_COLOR : GU_ONE_MINUS_SRC_COLOR;
	case D3DBLEND_SRCALPHA: return GU_SRC_ALPHA;
	case D3DBLEND_INVSRCALPHA: return GU_ONE_MINUS_SRC_ALPHA;
	case D3DBLEND_DESTALPHA: return GU_DST_ALPHA;
	case D3DBLEND_INVDESTALPHA: return GU_ONE_MINUS_DST_ALPHA;
	default: return GU_FIX;
	}
}
int ToTest(DWORD function)
{
	static const int s_tests[9] = { GU_ALWAYS, GU_NEVER, GU_LESS, GU_EQUAL, GU_LEQUAL, GU_GREATER, GU_NOTEQUAL, GU_GEQUAL, GU_ALWAYS };
	return s_tests[function < 9 ? function : 0];
}

struct GeDevice : NullDevice
{
	explicit GeDevice(const D3DPRESENT_PARAMETERS &parameters) : NullDevice(parameters)
	{
		m_screen = m_target;
		m_states[D3DRS_ZENABLE] = m_states[D3DRS_ZWRITEENABLE] = 1;
		m_states[D3DRS_COLORWRITEENABLE] = 15;
		m_states[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
		m_states[D3DRS_CULLMODE] = D3DCULL_CCW;
		m_states[D3DRS_SRCBLEND] = D3DBLEND_ONE;
		m_states[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
		m_states[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
		m_viewport = { 0, 0, parameters.BackBufferWidth, parameters.BackBufferHeight, 0.0f, 1.0f };
		m_viewportChanged = true;
		s_pages.FindRoom();
		sceGuInit();
		sceGuStart(GU_DIRECT, s_list);
		sceGuDrawBuffer(GU_PSM_5650, (void *)0, ROW);
		// The chip cuts off the bits that are left over, in each layer of a picture. With the matrix of the library, from -4 to 3, everything gets darker by 5 of 255,
		// from 0 to 7 brighter by 8. This one keeps the brightness, and its pattern is hardly seen
		static const ScePspIMatrix4 s_dither = { { -1, 1, 0, 2 }, { 2, 0, 3, 1 }, { 0, 2, -1, 1 }, { 3, 1, 2, 0 } };
		sceGuSetDither(&s_dither);
		sceGuEnable(GU_DITHER);
		sceGuDispBuffer(WIDTH, HEIGHT, (void *)(s_shown * SCREEN_SIZE), ROW);
		sceGuDepthBuffer((void *)(SCREEN_SIZE * NUM_PICTURES), ROW);
		sceGuOffset(2048 - WIDTH / 2, 2048 - HEIGHT / 2);
		sceGuDepthRange(0, 65535);
		sceGuEnable(GU_SCISSOR_TEST);
		sceGuEnable(GU_CLIP_PLANES);
		SetFrontFace(GU_CW);
		sceGuShadeModel(GU_SMOOTH);
		SetTexFilter(GU_LINEAR, GU_LINEAR);
		SetTexScale(1.0f, 1.0f);
		ScePspFMatrix4 identity = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
		sceGuSetMatrix(GU_MODEL, &identity);
		sceGuSetMatrix(GU_VIEW, &identity);
		sceGuSetMatrix(GU_TEXTURE, &identity);
		Flush();
		sceGuDisplay(GU_TRUE);
		sceGuSetCallback(GU_CALLBACK_FINISH, ListDone);
	}
	~GeDevice()
	{
		FinishPicture();
		sceGuFinish();
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
		sceGuTerm();
		g_pictureDevice = NULL;
	}

	HRESULT Present(const RECT *, const RECT *, HWND, const RGNDATA *)
	{
		FinishPicture();		// nothing was drawn since the last one
		m_canRepeat = false;
		s_isShown = false;
		s_isPending = true;
		sceGuFinish();
		static const bool isWanted = getenv("FLATOUT_STATS") != NULL;
		Counts &c = s_counts;
		if (++c.m_pictures == 50)
		{
			float part = 1.0f / c.m_pictures;
			if (isWanted)
				fprintf(stderr, "a picture: %.0f draws, %.0f left out, %.0f triangles, %.0f vertices put in order, %.0f triangles cut, %.1f times waited, %.2f ms, %.1f pieces loaded, %.0f KB, at most %u KB of them in a picture, %u times pushed together, %.0f triangles plain\n", c.m_draws * part, c.m_skipped * part,
					c.m_triangles * part, c.m_converted * part, c.m_clipped * part, c.m_flushes * part, c.m_waited * part * 0.001f, c.m_loads * part, c.m_loaded * part / 1024.0f, c.m_mostInPicture / 1024, c.m_pushed, c.m_plain * part);
			c = Counts();
		}
		return D3D_OK;
	}
	HRESULT GetFrontBufferData(UINT, IDirect3DSurface9 *surface)
	{
		D3DSURFACE_DESC desc;
		D3DLOCKED_RECT locked;
		surface->GetDesc(&desc);
		if (desc.Format != D3DFMT_A8R8G8B8 || FAILED(surface->LockRect(&locked, NULL, 0)))
			return D3DERR_INVALIDCALL;
		Flush();
		// Behind 0x40000000 is the same memory without cache
		const unsigned short *from = (const unsigned short *)((char *)sceGeEdramGetAddr() + s_shown * SCREEN_SIZE + 0x40000000);
		for (UINT y = 0; y < desc.Height; y++)
		{
			unsigned int *to = (unsigned int *)((char *)locked.pBits + y * locked.Pitch);
			for (UINT x = 0; x < desc.Width; x++)
			{
				const unsigned int color = from[y * HEIGHT / desc.Height * ROW + x * WIDTH / desc.Width], red = color & 31, green = color >> 5 & 63, blue = color >> 11;
				to[x] = 0xFF000000 | (red << 3 | red >> 2) << 16 | (green << 2 | green >> 4) << 8 | (blue << 3 | blue >> 2);
			}
		}
		return surface->UnlockRect();
	}

	HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9 **texture, HANDLE *)
	{
		*texture = new Texture(width, height, levels, usage, format, pool);
		return D3D_OK;
	}
	HRESULT CreateVertexBuffer(UINT size, DWORD usage, DWORD format, D3DPOOL, IDirect3DVertexBuffer9 **buffer, HANDLE *) { *buffer = new VertexBuffer(size, usage, format); return D3D_OK; }
	HRESULT CreateIndexBuffer(UINT size, DWORD usage, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9 **buffer, HANDLE *) { *buffer = new IndexBuffer(size, usage); return D3D_OK; }
	HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9 *elements, IDirect3DVertexDeclaration9 **declaration) { *declaration = new Declaration(elements); return D3D_OK; }
	HRESULT CreateVertexShader(const ShaderCode &code, IDirect3DVertexShader9 **shader) { *shader = new VertexShader(code); return D3D_OK; }
	HRESULT CreatePixelShader(const ShaderCode &code, IDirect3DPixelShader9 **shader) { *shader = new PixelShader(code); return D3D_OK; }
	HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9 *declaration) { m_canRepeat &= declaration == m_declaration; SetReference(m_declaration, (Declaration *)declaration); return D3D_OK; }
	HRESULT SetVertexShader(IDirect3DVertexShader9 *shader) { m_canRepeat &= shader == m_vertexShader; SetReference(m_vertexShader, (VertexShader *)shader); return D3D_OK; }
	HRESULT SetPixelShader(IDirect3DPixelShader9 *shader) { m_canRepeat &= shader == m_pixelShader; SetReference(m_pixelShader, (PixelShader *)shader); return D3D_OK; }
	HRESULT SetStreamSource(UINT, IDirect3DVertexBuffer9 *buffer, UINT offset, UINT stride)
	{
		m_canRepeat &= buffer == m_vertices && offset == m_offset;
		SetReference(m_vertices, (VertexBuffer *)buffer);
		m_offset = offset;
		m_stride = stride;
		return D3D_OK;
	}
	HRESULT SetIndices(IDirect3DIndexBuffer9 *buffer) { m_canRepeat &= buffer == m_indices; SetReference(m_indices, (IndexBuffer *)buffer); return D3D_OK; }
	HRESULT SetRenderTarget(DWORD, IDirect3DSurface9 *surface)
	{
		D3DSURFACE_DESC desc;
		m_canRepeat = false;
		SetReference(m_target, surface);
		surface->GetDesc(&desc);
		m_viewport = { 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
		m_viewportChanged = true;
		return D3D_OK;
	}
	HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value)
	{
		if (state < NUM_STATES && m_states[state] != value)
		{
			m_states[state] = value;
			m_statesChanged = true;
		}
		return D3D_OK;
	}
	HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value) { *value = state < NUM_STATES ? m_states[state] : 0; return D3D_OK; }
	HRESULT SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value)
	{
		if (!sampler && type < NUM_SAMPLER_STATES)
		{
			m_canRepeat &= m_sampler[type] == value;
			m_sampler[type] = value;
		}
		return D3D_OK;
	}
	HRESULT GetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD *value) { *value = !sampler && type < NUM_SAMPLER_STATES ? m_sampler[type] : 0; return D3D_OK; }
	HRESULT SetTexture(DWORD stage, IDirect3DBaseTexture9 *texture)
	{
		if (stage == 0 && texture != m_texture)
		{
			m_canRepeat = false;
			SetReference(m_texture, texture);
			m_hasPlainTexture = texture && texture->GetType() == D3DRTYPE_TEXTURE;
			m_usedMemory = NULL;
		}
		else if (stage == 1 && texture != m_second)
		{
			m_canRepeat = false;
			SetReference(m_second, texture);
			m_secondType = texture ? (int)texture->GetType() : 0;
		}
		return D3D_OK;
	}
	HRESULT SetVertexShaderConstantF(UINT first, const float *values, UINT count)
	{
		if (first >= NUM_CONSTANTS)
			return D3D_OK;
		const UINT size = min(count, NUM_CONSTANTS - first) * 16;
		if (first < 4 && memcmp(m_constants[first], values, min(size, (4 - first) * 16)))
			m_matrixChanged = true;
		m_colorsChanged |= first + count > 18 && first < 22;
		memcpy(m_constants[first], values, size);
		return D3D_OK;
	}
	HRESULT SetPixelShaderConstantF(UINT first, const float *values, UINT count)
	{
		if (first < 8)
			memcpy(m_pixelConstants[first], values, min(count, 8 - first) * 16);
		return D3D_OK;
	}

	Texture *GetTarget() const { return m_target != m_screen ? (Texture *)((MemorySurface *)m_target)->m_owner : NULL; }
	void UseViewport()
	{
		if (const Texture *target = GetTarget())
		{
			// Every time, as a new list starts with the picture. One pixel around it stays as it is when the game wants that, or the shadow would have no end
			const int size = target->m_width, edge = m_viewport.X ? 1 : 0;
			sceGuDrawBufferList(GU_PSM_5650, (void *)target->m_targetPlace, size);
			sceGuViewport(2048 - WIDTH / 2 + size / 2, 2048 - HEIGHT / 2 + size / 2, size - edge * 2, size - edge * 2);
			sceGuScissor(edge, edge, size - edge, size - edge);
			m_isOnTarget = true;
			return;
		}
		if (m_isOnTarget)
		{
			m_isOnTarget = false;
			sceGuTexSync();
			s_sent = NULL;
			sceGuTexFlush();		// the chip may still have what was in the same place in the last picture
			sceGuDrawBufferList(GU_PSM_5650, (void *)(s_picture * SCREEN_SIZE), ROW);
			m_viewportChanged = true;
		}
		if (!m_viewportChanged)
			return;
		m_viewportChanged = false;
		int x = m_viewport.X * WIDTH / m_parameters.BackBufferWidth, width = m_viewport.Width * WIDTH / m_parameters.BackBufferWidth;
		int y = m_viewport.Y * HEIGHT / m_parameters.BackBufferHeight, height = m_viewport.Height * HEIGHT / m_parameters.BackBufferHeight;
		sceGuViewport(2048 - WIDTH / 2 + x + width / 2, 2048 - HEIGHT / 2 + y + height / 2, width, height);
		sceGuScissor(x, y, x + width, y + height);
	}
	HRESULT Clear(DWORD, const RECT *, DWORD flags, D3DCOLOR color, float z, DWORD)
	{
		FinishPicture();
		if (m_target != m_screen && (!GetTarget() || !GetTarget()->FindTarget(true)))
			return D3D_OK;
		UseViewport();
		sceGuClearColor(SwapColor(color));
		sceGuClearDepth((int)(z * 65535.0f));
		sceGuClear((flags & D3DCLEAR_TARGET ? GU_COLOR_BUFFER_BIT : 0) | (flags & D3DCLEAR_ZBUFFER ? GU_DEPTH_BUFFER_BIT : 0));
		m_statesChanged = true;
		return D3D_OK;
	}
	void UseStates()
	{
		if (!m_statesChanged)
			return;
		m_statesChanged = false;
		Switch(GU_DEPTH_TEST, m_states[D3DRS_ZENABLE]);
		SetDepthFunc(ToTest(m_states[D3DRS_ZFUNC]));
		SetDepthMask(!m_states[D3DRS_ZWRITEENABLE] || !m_states[D3DRS_ZENABLE]);
		Switch(GU_CULL_FACE, m_states[D3DRS_CULLMODE] != D3DCULL_NONE);
		SetFrontFace(m_states[D3DRS_CULLMODE] == D3DCULL_CW ? GU_CCW : GU_CW);
		Switch(GU_BLEND, m_states[D3DRS_ALPHABLENDENABLE]);
		unsigned int sourceFixed, targetFixed;
		int source = ToBlend(m_states[D3DRS_SRCBLEND], true, sourceFixed), target = ToBlend(m_states[D3DRS_DESTBLEND], false, targetFixed);
		SetBlendFunc(source, target, sourceFixed, targetFixed);
		Switch(GU_ALPHA_TEST, m_states[D3DRS_ALPHATESTENABLE]);
		SetAlphaFunc(ToTest(m_states[D3DRS_ALPHAFUNC]), m_states[D3DRS_ALPHAREF] & 0xFF);
		DWORD written = m_states[D3DRS_COLORWRITEENABLE];
		SetPixelMask((written & 1 ? 0 : 0xFF) | (written & 2 ? 0 : 0xFF00) | (written & 4 ? 0 : 0xFF0000) | (written & 8 ? 0 : 0xFF000000));
	}
	// The matrix of the shader has the rows as constants, and a depth from 0 to 1. The chip wants the columns, and -1 to 1. It is sent when something is in the
	// picture
	void FindMatrix(const float *start)
	{
		const MatrixSource source = { m_vertices->m_isShort, { start[0], start[1], start[2] }, m_vertices->m_scale, m_viewport.Width, m_viewport.Height };
		if (!m_matrixChanged && source.IsSame(m_matrixSource))
			return;
		if (m_viewport.Width != m_matrixSource.m_width || m_viewport.Height != m_matrixSource.m_height)
		{
			// Direct3D has the middle of a pixel at whole numbers, the chip half a pixel further
			m_halfPixel[0] = 1.0f / m_viewport.Width;
			m_halfPixel[1] = 1.0f / m_viewport.Height;
		}
		m_matrixChanged = false;
		m_matrixSent = false;
		m_matrixSource = source;
		// C000 to C030: the rows of the shader, R200 to R203: the columns
		__asm__ volatile (
			"lv.q	C000, 0(%0)\n"
			"lv.q	C010, 16(%0)\n"
			"lv.q	C020, 32(%0)\n"
			"lv.q	C030, 48(%0)\n"
			"mtv	%1, S100\n"
			"mtv	%2, S101\n"
			"vscl.q	C110, C030, S100\n"
			"vscl.q	C120, C030, S101\n"
			"vadd.q	C200, C000, C110\n"
			"vsub.q	C210, C010, C120\n"
			"vadd.q	C220, C020, C020\n"
			"vsub.q	C220, C220, C030\n"
			"vmov.q	C230, C030\n"
			: : "r"(m_constants), "r"(m_halfPixel[0]), "r"(m_halfPixel[1]), "m"(m_constants));
		// Short positions are from -1 to 1 for the chip
		if (source.m_isShort)
			__asm__ volatile (
				"mtv	%0, S100\n"
				"mtv	%1, S101\n"
				"mtv	%2, S102\n"
				"mtv	%3, S103\n"
				"vscl.q	R300, R200, S100\n"
				"vscl.q	R301, R201, S101\n"
				"vscl.q	R302, R202, S102\n"
				"vadd.q	R203, R203, R300\n"
				"vadd.q	R203, R203, R301\n"
				"vadd.q	R203, R203, R302\n"
				"vscl.q	R200, R200, S103\n"
				"vscl.q	R201, R201, S103\n"
				"vscl.q	R202, R202, S103\n"
				: : "r"(source.m_start[0]), "r"(source.m_start[1]), "r"(source.m_start[2]), "r"(source.m_scale));
		__asm__ volatile (
			"sv.q	R200, 0(%1)\n"
			"sv.q	R201, 16(%1)\n"
			"sv.q	R202, 32(%1)\n"
			"sv.q	R203, 48(%1)\n"
			: "=m"(m_matrix) : "r"(&m_matrix));
	}
	void SendMatrix()
	{
		if (!m_matrixSent)
			sceGuSetMatrix(GU_PROJECTION, &m_matrix);
		m_matrixSent = true;
	}
	// What the matrix is made of, besides the constants
	struct MatrixSource
	{
		bool m_isShort;
		float m_start[3], m_scale;
		DWORD m_width, m_height;
		bool IsSame(const MatrixSource &other) const
		{
			return m_isShort == other.m_isShort && m_width == other.m_width && m_height == other.m_height && (!m_isShort || (m_scale == other.m_scale && m_start[0] == other.m_start[0] && m_start[1] == other.m_start[1] && m_start[2] == other.m_start[2]));
		}
	};
	// A direction of the world as the object sees it, so that the normals can stay as they are. NULL: up
	void UseLight(int number, const float *direction, const float *color)
	{
		ScePspFVector3 local = { 0.0f, 1.0f, 0.0f };
		if (direction)
			local = { direction[0], direction[1], direction[2] };		// bones already lead to the world
		for (int i = 0; i < 3 && !m_vertexShader->m_isSkinned; i++)
			(&local.x)[i] = direction ? m_constants[4][i] * direction[0] + m_constants[5][i] * direction[1] + m_constants[6][i] * direction[2] : m_constants[5][i];
		SetSunLight(number, local);
		if (m_colorsChanged)
			m_lightColors[number] = ToColor(color);
		SetSunColor(number, m_lightColors[number]);
		Switch(GU_LIGHT0 + number, true);
	}
	void UseColor(const VertexShader &shader)
	{
		bool isLit = shader.m_color == COLOR_LIT || shader.m_color == COLOR_TINTED;
		Switch(GU_LIGHTING, isLit);
		if (shader.m_color == COLOR_LIT)
		{
			SetColorMaterial(0);
			SetColor(0xFFFFFFFF);
			if (m_colorsChanged)
				m_ambient = ToColor(m_constants[19]) | 0xFF000000;
			SetAmbient(m_ambient);
			UseLight(0, NULL, m_constants[18]);
			UseLight(1, m_constants[20], m_constants[21]);
			m_colorsChanged = false;
		}
		else if (shader.m_color == COLOR_TINTED)
		{
			Switch(GU_LIGHT0, false);
			Switch(GU_LIGHT1, false);
			SetColorMaterial(GU_AMBIENT);
			SetAmbient(ToColor(m_constants[shader.m_constant]));
		}
		else
			SetColor(shader.m_color == COLOR_CONSTANT && shader.m_constant >= 0 ? ToColor(m_constants[shader.m_constant]) : 0xFFFFFFFF);
	}

	// The chip leaves out a triangle when a corner is more than 2048 pixels from the middle, as happens to the ground below the camera. These are cut
	// here at four planes a bit closer than that, and at the one in front of the camera
	// In the order for the vector unit. m_sides: the distances from the planes 1 to 4, m_front: from plane 0
	struct __attribute__((aligned(16))) Corner { float m_position[3], m_u, m_normal[3], m_v, m_sides[4], m_front; unsigned int m_color; };
	enum { NUM_PLANES = 5 };
	// In halves of the picture. It is less high than wide, so there is twice the room above and below: 2048 / 240 = 8.5, 2048 / 136 = 15
	static constexpr float LIMIT = 7.0f, LIMIT_Y = LIMIT * 2.0f, SEEN = 1.02f;
	static float GetDistance(const Corner &corner, int plane) { return plane ? corner.m_sides[plane - 1] : corner.m_front; }
	// Needs the registers of LoadPlanes
	static void SetDistances(Corner &corner)
	{
		__asm__ volatile (
			"lv.s	S110, 0(%0)\n"
			"lv.s	S111, 4(%0)\n"
			"lv.s	S112, 8(%0)\n"
			"vtfm4.q	C130, M000, C110\n"
			"vdot.q	S120, C100, C110\n"
			"sv.q	C130, 32(%0)\n"
			"sv.s	S120, 48(%0)\n"
			: : "r"(&corner) : "memory");
	}
	static void SetMix(Corner &result, const Corner &a, const Corner &b, float part)
	{
		__asm__ volatile (
			"lv.q	C300, 0(%1)\n"
			"lv.q	C600, 0(%2)\n"
			"lv.q	C310, 16(%1)\n"
			"lv.q	C610, 16(%2)\n"
			"lv.q	C320, 32(%1)\n"
			"lv.q	C620, 32(%2)\n"
			"mtv	%3, S700\n"
			"lv.s	S701, 48(%1)\n"
			"lv.s	S702, 48(%2)\n"
			"vsub.q	C600, C600, C300\n"
			"vsub.q	C610, C610, C310\n"
			"vsub.q	C620, C620, C320\n"
			"vsub.s	S702, S702, S701\n"
			"vscl.q	C600, C600, S700\n"
			"vscl.q	C610, C610, S700\n"
			"vscl.q	C620, C620, S700\n"
			"vmul.s	S702, S702, S700\n"
			"vadd.q	C300, C300, C600\n"
			"vadd.q	C310, C310, C610\n"
			"vadd.q	C320, C320, C620\n"
			"vadd.s	S701, S701, S702\n"
			"sv.q	C300, 0(%0)\n"
			"sv.q	C310, 16(%0)\n"
			"sv.q	C320, 32(%0)\n"
			"sv.s	S701, 48(%0)\n"
			: : "r"(&result), "r"(&a), "r"(&b), "r"(part) : "memory");
		unsigned int color = a.m_color;
		if (color != b.m_color)
		{
			const int share = (int)(part * 256.0f + 0.5f);
			const unsigned int from = a.m_color, to = b.m_color;
			color = 0;
			for (int i = 0; i < 32; i += 8)
				color |= (unsigned int)((int)(from >> i & 0xFF) + (((int)(to >> i & 0xFF) - (int)(from >> i & 0xFF)) * share + 128 >> 8)) << i;
		}
		result.m_color = color;
	}
	// Without the distances
	void ReadCorner(Corner &corner, const char *vertex, const Layout &layout) const
	{
		corner.m_u = corner.m_v = corner.m_normal[0] = corner.m_normal[1] = corner.m_normal[2] = 0.0f;
		corner.m_color = 0xFFFFFFFF;
		if (m_vertices->m_isShort)
		{
			const unsigned short *coordinates = (const unsigned short *)vertex;
			const short *position = (const short *)(vertex + GetShortPosition(layout)), *second = (const short *)(vertex + 4);
			corner.m_u = coordinates[0] / 32768.0f;
			corner.m_v = coordinates[1] / 32768.0f;
			for (int i = 0; i < 3; i++)
			{
				corner.m_position[i] = position[i] / 32768.0f;
				corner.m_normal[i] = layout.m_second >= 0 ? second[i] / 32768.0f : IsModel(layout) ? ((const signed char *)vertex)[GetShortPosition(layout) - 4 + i] / 128.0f : 0.0f;
			}
			if (layout.m_second < 0 && layout.m_color >= 0)
				memcpy(&corner.m_color, vertex + 4, 4);
		}
		else
		{
			if (layout.m_coordinate >= 0)
			{
				corner.m_u = ((const float *)vertex)[0];
				corner.m_v = ((const float *)vertex)[1];
				vertex += 8;
			}
			if (layout.m_color >= 0)
			{
				memcpy(&corner.m_color, vertex, 4);
				vertex += 4;
			}
			if (layout.m_normal >= 0)
			{
				memcpy(corner.m_normal, vertex, 12);
				vertex += 12;
			}
			memcpy(corner.m_position, vertex, 12);
		}
	}
	// The planes as vectors in the registers of the vector unit: the four at the sides in M000, the one in front in C100. Nothing else uses these registers
	void LoadPlanes() const
	{
		const float *m = &m_matrix.x.x;
		float __attribute__((aligned(16))) planes[5][4];
		for (int i = 0; i < 4; i++)
		{
			float x = m[i * 4], y = m[i * 4 + 1], w = m[i * 4 + 3] * LIMIT, wy = m[i * 4 + 3] * LIMIT_Y;
			planes[0][i] = w - x;
			planes[1][i] = w + x;
			planes[2][i] = wy - y;
			planes[3][i] = wy + y;
			planes[4][i] = m[i * 4 + 2] + m[i * 4 + 3];
		}
		__asm__ volatile (
			"lv.q	C000, 0(%0)\n"
			"lv.q	C010, 16(%0)\n"
			"lv.q	C020, 32(%0)\n"
			"lv.q	C030, 48(%0)\n"
			"lv.q	C100, 64(%0)\n"
			"vone.s	S113\n"
			: : "r"(planes), "m"(planes));
	}
	// The planes that a point is behind, as bits of GetPlaneBit
	static unsigned int GetPlaneBit(int plane) { return plane ? 0x80u << (plane - 1) * 8 : 0x40000000u; }
	static unsigned int FindPlanes(const char *position, bool isShort)
	{
		unsigned int sides, front;
		if (isShort)
		{
			const unsigned short *from = (const unsigned short *)position;
			__asm__ volatile (
				"mtv	%0, S120\n"
				"mtv	%1, S121\n"
				"vs2i.p	C130, C120\n"
				"vi2f.t	C110, C130, 31\n"
				: : "r"(from[0] | from[1] << 16), "r"((unsigned int)from[2]));
		}
		else
			__asm__ volatile (
				"lv.s	S110, 0(%0)\n"
				"lv.s	S111, 4(%0)\n"
				"lv.s	S112, 8(%0)\n"
				: : "r"(position), "m"(*(const float (*)[3])position));
		__asm__ volatile (
			"vtfm4.q	C130, M000, C110\n"
			"vdot.q	S120, C100, C110\n"
			"vi2c.q	S121, C130\n"		// the highest eight bits of each, with the signs
			"mfv	%1, S120\n"
			"mfv	%0, S121\n"
			: "=r"(sides), "=r"(front));
		return (sides & 0x80808080u) | (front >> 31) << 30;
	}
	enum Place { PLACE_INSIDE, PLACE_EDGE, PLACE_OUTSIDE };
	typedef VertexBuffer::Box Box;
	// How many triangles are large enough to reach from the picture to where the chip leaves them out. They are put first
	UINT PutLargeFirst(const Layout &layout, const char *vertices, int size, unsigned short *indices, UINT count) const
	{
		const float largest = 1.0f / (m_vertices->m_isShort ? m_vertices->m_scale : 1.0f);		// a meter
		UINT numLarge = 0;
		if (m_vertices->m_isShort)
		{
			// The same with the numbers as they are in memory: this is done during the race, for each part of the track that is seen for the first time
			const float limit = largest * 32768.0f * (largest * 32768.0f);
			vertices += GetShortPosition(layout);
			for (UINT i = 0; i + 3 <= count; i += 3)
			{
				const short *a = (const short *)(vertices + indices[i] * size), *b = (const short *)(vertices + indices[i + 1] * size), *c = (const short *)(vertices + indices[i + 2] * size);
				const float x[3] = { (float)(a[0] - b[0]), (float)(b[0] - c[0]), (float)(c[0] - a[0]) }, y[3] = { (float)(a[1] - b[1]), (float)(b[1] - c[1]), (float)(c[1] - a[1]) },
					z[3] = { (float)(a[2] - b[2]), (float)(b[2] - c[2]), (float)(c[2] - a[2]) };
				if (x[0] * x[0] + y[0] * y[0] + z[0] * z[0] <= limit && x[1] * x[1] + y[1] * y[1] + z[1] * z[1] <= limit && x[2] * x[2] + y[2] * y[2] + z[2] * z[2] <= limit)
					continue;
				for (int k = 0; k < 3; k++)
					std::swap(indices[i + k], indices[numLarge + k]);
				numLarge += 3;
			}
			sceKernelDcacheWritebackRange(indices, count * 2);
			return numLarge;
		}
		for (UINT i = 0; i + 3 <= count; i += 3)
		{
			float longest = 0.0f;
			for (int k = 0; k < 3; k++)
			{
				Corner a, b;
				ReadCorner(a, vertices + indices[i + k] * size, layout);
				ReadCorner(b, vertices + indices[i + (k + 1) % 3] * size, layout);
				float x = a.m_position[0] - b.m_position[0], y = a.m_position[1] - b.m_position[1], z = a.m_position[2] - b.m_position[2];
				longest = max(longest, x * x + y * y + z * z);
			}
			if (longest <= largest * largest)
				continue;
			for (int k = 0; k < 3; k++)
				std::swap(indices[i + k], indices[numLarge + k]);
			numLarge += 3;
		}
		sceKernelDcacheWritebackRange(indices, count * 2);
		return numLarge;
	}
	// Where the vertices and indices of a draw are. Those in the file are read when they are not in memory. False: that failed
	bool FindIndices(UINT firstIndex, int firstVertex, UINT count, unsigned short *&indices, bool &isNew)
	{
		if (m_indices->m_place == PageFile::NOWHERE)
			return true;
		indices = (unsigned short *)s_pages.Get(m_indices->m_place + firstIndex * 2, count * 2, firstVertex, &isNew);
		return indices != NULL;
	}
	bool FindVertices(const Box &box, const Layout &layout, int size, int firstVertex, const char *&vertices)
	{
		if (m_vertices->m_place == PageFile::NOWHERE)
			return true;
		const char *memory = s_pages.Get(m_vertices->m_place + (m_offset / layout.m_size + firstVertex + box.m_first) * size, box.m_number * size, 0);
		vertices = memory - box.m_first * size;
		return memory != NULL;
	}
	APART bool FindMemory(const Box &box, D3DPRIMITIVETYPE type, const Layout &layout, int size, UINT count, const char *&vertices, unsigned short *&indices, bool isIndexed, int firstVertex, UINT firstIndex)
	{
		bool isNew = false;
		if ((isIndexed && !FindIndices(firstIndex, firstVertex, count, indices, isNew)) || !FindVertices(box, layout, size, firstVertex, vertices))
			return false;
		if (isNew && type == D3DPT_TRIANGLELIST && box.m_numLarge && box.m_numLarge < count)
			PutLargeFirst(layout, vertices, size, indices, count);		// as they were before
		return true;
	}
	// The vertices of a draw one after the other, without indices. The chip reads single vertices three to five times slower than a row of them, and all
	// that time the processor waits for the memory as well: on a PSP-1000 its part of a picture took twice as long. NULL: there is no room for them
	const char *FindPlain(const Box &box, D3DPRIMITIVETYPE type, const Layout &layout, int size, UINT count, const char *&vertices, unsigned short *&indices, int firstVertex, UINT firstIndex)
	{
		const bool isInFile = m_vertices->m_place != PageFile::NOWHERE;
		const UINT name = isInFile ? m_vertices->m_place + (m_offset / layout.m_size + firstVertex + box.m_first) * size : (UINT)(vertices + box.m_first * size), user = firstIndex + 1;
		if (!s_pages.Has(name, count * size, user) && !FindMemory(box, type, layout, size, count, vertices, indices, true, firstVertex, firstIndex))
			return NULL;
		bool isNew;
		char *plain = s_pages.Get(name, count * size, user, &isNew, true);
		if (!plain || !isNew)
			return plain;
		CopyPlain(plain, size, count, vertices, indices);
		return plain;
	}
	RARE void CopyPlain(char *plain, int size, UINT count, const char *vertices, const unsigned short *indices)
	{
		m_vertices->m_hasPlain = true;
		char *to = plain;
		for (UINT i = 0; i < count; i++, to += size)
			memcpy(to, vertices + indices[i] * size, size);
		sceKernelDcacheWritebackRange(plain, count * size);
	}
	// The box of the vertices is only looked for once. NULL: they cannot be read
	Box *FindBox(D3DPRIMITIVETYPE type, const Layout &layout, const char *vertices, int size, unsigned short *indices, bool isIndexed, UINT count, int firstVertex, UINT firstIndex)
	{
		unsigned long long key = (unsigned long long)(isIndexed ? firstIndex + 1 : 0) << 40 ^ (unsigned long long)(unsigned int)firstVertex << 20 ^ count;
		std::vector<Box> &boxes = m_vertices->m_boxes;
		size_t number = std::lower_bound(boxes.begin(), boxes.end(), key) - boxes.begin();
		if (number < boxes.size() && boxes[number].m_key == key)
			return &boxes[number];
		return MakeBox(number, key, type, layout, vertices, size, indices, isIndexed, count, firstVertex, firstIndex);
	}
	RARE Box *MakeBox(size_t number, unsigned long long key, D3DPRIMITIVETYPE type, const Layout &layout, const char *vertices, int size, unsigned short *indices, bool isIndexed, UINT count, int firstVertex, UINT firstIndex)
	{
		std::vector<Box> &boxes = m_vertices->m_boxes;
		Box box;
		box.m_key = key;
		box.m_firstGroup = ~0u;
		bool isNew;
		if (isIndexed && !FindIndices(firstIndex, firstVertex, count, indices, isNew))
			return NULL;
		UINT last = indices ? 0 : count - 1;
		box.m_first = indices ? 65535 : 0;
		for (UINT i = 0; indices && i < count; i++)
		{
			box.m_first = min(box.m_first, (UINT)indices[i]);
			last = max(last, (UINT)indices[i]);
		}
		box.m_number = last - box.m_first + 1;
		if (!FindVertices(box, layout, size, firstVertex, vertices))
			return NULL;
		if (m_vertices->m_isShort)
		{
			const char *positions = vertices + GetShortPosition(layout);
			int least[3] = { 32767, 32767, 32767 }, most[3] = { -32768, -32768, -32768 };
			for (UINT i = 0; i < count; i++)
			{
				const short *position = (const short *)(positions + (indices ? indices[i] : i) * size);
				const int x = position[0], y = position[1], z = position[2];
				least[0] = min(least[0], x); most[0] = max(most[0], x);
				least[1] = min(least[1], y); most[1] = max(most[1], y);
				least[2] = min(least[2], z); most[2] = max(most[2], z);
			}
			for (int k = 0; k < 3; k++)
			{
				box.m_least[k] = least[k] / 32768.0f;
				box.m_most[k] = most[k] / 32768.0f;
			}
		}
		for (UINT i = 0; i < count && !m_vertices->m_isShort; i++)
		{
			Corner corner;
			ReadCorner(corner, vertices + (indices ? indices[i] : i) * size, layout);
			for (int k = 0; k < 3; k++)
			{
				box.m_least[k] = i ? min(box.m_least[k], corner.m_position[k]) : corner.m_position[k];
				box.m_most[k] = i ? max(box.m_most[k], corner.m_position[k]) : corner.m_position[k];
			}
		}
		if (!indices || type != D3DPT_TRIANGLELIST)
			box.m_numLarge = count;		// strips are cut as a whole
		else if (isIndexed && m_indices->m_shared)
		{
			// The first car puts them in order for all
			std::map<unsigned long long, UINT> &all = m_indices->m_shared->m_numLarge;
			std::map<unsigned long long, UINT>::iterator known = all.find((unsigned long long)firstIndex << 32 | count);
			if (known == all.end())
				known = all.insert(std::make_pair((unsigned long long)firstIndex << 32 | count, PutLargeFirst(layout, vertices, size, indices, count))).first;
			box.m_numLarge = known->second;
		}
		else
			box.m_numLarge = PutLargeFirst(layout, vertices, size, indices, count);
		if (boxes.size() == boxes.capacity())
			boxes.reserve(boxes.size() + 16 + boxes.size() / 8);
		return &*boxes.insert(boxes.begin() + number, box);
	}
	Place FindPlace(const Box &box) const
	{
		if (!m_matrix.x.w && !m_matrix.y.w && !m_matrix.z.w)
			return PLACE_INSIDE;
		// The distance of the middle of the box from each plane, against how far the box reaches towards it: the sum of the sizes of its sides times those
		// of the parts of the plane. The planes are the sum or the difference of w and another row of the matrix, for the limit of w times 7.
		// M400: left and right, top and bottom of the picture, C500 and C510: far and near, M600: where the chip leaves triangles out
		const float __attribute__((aligned(16))) places[8] =
		{
			(box.m_most[0] + box.m_least[0]) * 0.5f, (box.m_most[1] + box.m_least[1]) * 0.5f, (box.m_most[2] + box.m_least[2]) * 0.5f, 1.0f,
			(box.m_most[0] - box.m_least[0]) * 0.5f, (box.m_most[1] - box.m_least[1]) * 0.5f, (box.m_most[2] - box.m_least[2]) * 0.5f, 0.0f
		};
		const float limit = LIMIT;
		float outside, inside;		// the least of the distances
		__asm__ volatile (
			"lv.q	C200, 0(%2)\n"
			"lv.q	C210, 16(%2)\n"
			"lv.q	C220, 32(%2)\n"
			"lv.q	C230, 48(%2)\n"
			"lv.q	C300, 0(%3)\n"
			"lv.q	C310, 16(%3)\n"
			"mtv	%4, S320\n"
			"vsub.q	C400, R203, R200\n"
			"vadd.q	C410, R203, R200\n"
			"vsub.q	C420, R203, R201\n"
			"vadd.q	C430, R203, R201\n"
			"vsub.q	C500, R203, R202\n"
			"vadd.q	C510, R203, R202\n"
			"vscl.q	R203, R203, S320\n"
			"vsub.q	C600, R203, R200\n"
			"vadd.q	C610, R203, R200\n"
			"vadd.q	R203, R203, R203\n"		// LIMIT_Y
			"vsub.q	C620, R203, R201\n"
			"vadd.q	C630, R203, R201\n"
			"vtfm4.q	C700, M400, C300\n"
			"vabs.q	C400, C400\n"
			"vabs.q	C410, C410\n"
			"vabs.q	C420, C420\n"
			"vabs.q	C430, C430\n"
			"vtfm4.q	C710, M400, C310\n"
			"vadd.q	C730, C700, C710\n"
			"vdot.q	S720, C500, C300\n"
			"vdot.q	S721, C510, C300\n"
			"vabs.q	C500, C500\n"
			"vabs.q	C510, C510\n"
			"vdot.q	S722, C500, C310\n"
			"vdot.q	S723, C510, C310\n"
			"vadd.p	C700, C720, C722\n"
			"vmin.p	C730, C730, C732\n"
			"vmin.p	C730, C730, C700\n"
			"vmin.s	S730, S730, S731\n"
			"mfv	%0, S730\n"
			"vsub.s	S731, S721, S723\n"
			"vtfm4.q	C700, M600, C300\n"
			"vabs.q	C600, C600\n"
			"vabs.q	C610, C610\n"
			"vabs.q	C620, C620\n"
			"vabs.q	C630, C630\n"
			"vtfm4.q	C710, M600, C310\n"
			"vsub.q	C700, C700, C710\n"
			"vmin.p	C700, C700, C702\n"
			"vmin.s	S700, S700, S701\n"
			"vmin.s	S700, S700, S731\n"
			"mfv	%1, S700\n"
			: "=&r"(outside), "=&r"(inside) : "r"(&m_matrix), "r"(places), "r"(limit), "m"(m_matrix), "m"(places));
		if (outside < 0.0f)
			return PLACE_OUTSIDE;
		const bool isInside = inside >= 0.0f;
		return isInside || !box.m_numLarge ? PLACE_INSIDE : PLACE_EDGE;
	}
	typedef VertexBuffer::Group Group;
	enum { GROUP_SIZE = VertexBuffer::GROUP_SIZE };
	void FindGroups(Box &box, D3DPRIMITIVETYPE type, const char *vertices, int size, int place, const unsigned short *indices, UINT count)
	{
		const bool isShort = m_vertices->m_isShort, isStrip = type == D3DPT_TRIANGLESTRIP;
		std::vector<Group> &groups = m_vertices->m_groups;
		const UINT number = (count + GROUP_SIZE - 1) / GROUP_SIZE;
		if (groups.size() + number > groups.capacity())
			groups.reserve(groups.size() + number + groups.size() / 8);
		box.m_firstGroup = groups.size();
		for (UINT start = 0; start < count; start += GROUP_SIZE)
		{
			const UINT num = min(count - start, (UINT)GROUP_SIZE), first = isStrip ? start : start * 3, last = isStrip ? first + num + 2 : first + num * 3;
			float least[3], most[3], farthest = 0.0f;
			Group group;
			for (int pass = 0; pass < 2; pass++)
			{
				for (UINT i = first; i < last; i++)
				{
					const char *from = vertices + (indices ? indices[i] : i) * size + place;
					float distance = 0.0f;
					for (int k = 0; k < 3; k++)
					{
						const float x = isShort ? ((const short *)from)[k] * (1.0f / 32768.0f) : ((const float *)from)[k];
						if (pass)
							distance += (x - group.m_middle[k]) * (x - group.m_middle[k]);
						else
						{
							least[k] = i > first ? min(least[k], x) : x;
							most[k] = i > first ? max(most[k], x) : x;
						}
					}
					farthest = max(farthest, distance);
				}
				for (int k = 0; k < 3 && !pass; k++)
					group.m_middle[k] = (least[k] + most[k]) * 0.5f;
			}
			group.m_radius = sqrtf(farthest) * 1.001f;
			groups.push_back(group);
		}
	}
	// The planes for the groups: C200 to C230 are four a bit outside of the picture, the one in front and the four where the chip leaves triangles out are
	// those of LoadPlanes. C400, C410 and S420: their lengths
	void LoadGroupPlanes() const
	{
		const float *m = &m_matrix.x.x;
		float __attribute__((aligned(16))) planes[4][4], lengths[3][4] = {};
		for (int i = 0; i < 9; i++)
		{
			const int side = i < 4 ? i : i - 5;
			float plane[4];
			for (int k = 0; k < 4; k++)
				plane[k] = i == 4 ? m[k * 4 + 2] + m[k * 4 + 3] : m[k * 4 + 3] * (i < 4 ? SEEN : i < 7 ? LIMIT : LIMIT_Y) + (side & 1 ? 1.0f : -1.0f) * m[k * 4 + (side >> 1)];
			if (i < 4)
				memcpy(planes[i], plane, sizeof(plane));
			(i < 4 ? lengths[0][i] : i == 4 ? lengths[2][0] : lengths[1][i - 5]) = sqrtf(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
		}
		__asm__ volatile (
			"lv.q	C200, 0(%0)\n"
			"lv.q	C210, 16(%0)\n"
			"lv.q	C220, 32(%0)\n"
			"lv.q	C230, 48(%0)\n"
			"lv.q	C400, 0(%1)\n"
			"lv.q	C410, 16(%1)\n"
			"lv.q	C420, 32(%1)\n"
			"vone.s	S513\n"
			: : "r"(planes), "r"(lengths), "m"(planes), "m"(lengths));
	}
	static Place FindGroupPlace(const Group &group)
	{
		float outside, inside;		// the least of the distances
		__asm__ volatile (
			"lv.s	S510, 0(%2)\n"
			"lv.s	S511, 4(%2)\n"
			"lv.s	S512, 8(%2)\n"
			"lv.s	S520, 12(%2)\n"
			"vtfm4.q	C530, M200, C510\n"
			"vtfm4.q	C700, M000, C510\n"
			"vscl.q	C600, C400, S520\n"
			"vscl.q	C710, C410, S520\n"
			"vdot.q	S620, C100, C510\n"
			"vmul.s	S621, S420, S520\n"
			"vadd.q	C610, C530, C600\n"
			"vsub.q	C700, C700, C710\n"
			"vadd.s	S622, S620, S621\n"
			"vsub.s	S623, S620, S621\n"
			"vmin.p	C610, C610, C612\n"
			"vmin.p	C700, C700, C702\n"
			"vmin.s	S610, S610, S611\n"
			"vmin.s	S700, S700, S701\n"
			"vmin.s	S610, S610, S622\n"
			"vmin.s	S700, S700, S623\n"
			"mfv	%0, S610\n"
			"mfv	%1, S700\n"
			: "=&r"(outside), "=&r"(inside) : "r"(&group), "m"(group));
		return outside < 0.0f ? PLACE_OUTSIDE : inside >= 0.0f ? PLACE_INSIDE : PLACE_EDGE;
	}
	// Puts the triangles that can stay into a list of indices and the cut ones into new vertices. Groups that can stay as a whole are drawn from where they are
	struct Pieces
	{
		enum { MAX_RUNS = 128 };
		unsigned short *m_indices;
		char *m_vertices;
		UINT m_numIndices, m_numVertices, m_numRuns;
		int m_format;
		struct { UINT m_start, m_count; } m_runs[MAX_RUNS];		// in triangles
	};
	bool Cut(D3DPRIMITIVETYPE type, const Layout &layout, Box &box, const char *vertices, int size, const unsigned short *indices, UINT count, Pieces &pieces)
	{
		int newSize = (layout.m_coordinate >= 0 ? 8 : 0) + (layout.m_color >= 0 ? 4 : 0) + (layout.m_normal >= 0 || layout.m_second >= 0 ? 12 : 0) + 12;
		UINT indexSize = (count * 6 + 63) & ~63u;
		if (s_spareUsed + indexSize + 16384 > SPARE_SIZE)
			return false;
		pieces.m_indices = (unsigned short *)(s_spare + s_spareUsed);
		pieces.m_vertices = s_spare + s_spareUsed + indexSize;
		pieces.m_numIndices = pieces.m_numVertices = pieces.m_numRuns = 0;
		pieces.m_format = GU_VERTEX_32BITF | GU_TRANSFORM_3D | (layout.m_coordinate >= 0 ? GU_TEXTURE_32BITF : 0) | (layout.m_color >= 0 ? GU_COLOR_8888 : 0) | (layout.m_normal >= 0 || layout.m_second >= 0 ? GU_NORMAL_32BITF : 0);
		char *out = pieces.m_vertices, *end = s_spare + SPARE_SIZE - 3 * (3 + NUM_PLANES) * 48;
		const bool isShort = m_vertices->m_isShort;
		const int place = isShort ? GetShortPosition(layout) : (layout.m_coordinate >= 0 ? 8 : 0) + (layout.m_color >= 0 ? 4 : 0) + (layout.m_normal >= 0 ? 12 : 0);
		LoadPlanes();
		// Triangles next to each other have the same corners, so what was found last is kept
		enum { NUM_KNOWN = 64 };
		UINT known[NUM_KNOWN];
		unsigned int knownPlanes[NUM_KNOWN];
		memset(known, 0xFF, sizeof(known));
		const bool hasGroups = count > GROUP_SIZE / 2 && (type == D3DPT_TRIANGLESTRIP || type == D3DPT_TRIANGLELIST);
		if (hasGroups && box.m_firstGroup == ~0u)
			FindGroups(box, type, vertices, size, place, indices, count);
		unsigned int groupPlanes[GROUP_SIZE + 2];
		if (hasGroups)
			LoadGroupPlanes();
		for (UINT i = 0; i < count; i++)
		{
			if (hasGroups && i % GROUP_SIZE == 0)
			{
				Place where = FindGroupPlace(m_vertices->m_groups[box.m_firstGroup + i / GROUP_SIZE]);
				const UINT number = min(count - i, (UINT)GROUP_SIZE);
				if (where == PLACE_EDGE && type == D3DPT_TRIANGLESTRIP)
				{
					// The sphere reaches further than the corners. When they are all close enough, or all behind the same plane, the triangles need no look
					unsigned int crossed = 0, outside = ~0u;
					for (UINT k = 0; k < number + 2; k++)
					{
						groupPlanes[k] = FindPlanes(vertices + (indices ? indices[i + k] : i + k) * size + place, isShort);
						crossed |= groupPlanes[k];
						outside &= groupPlanes[k];
					}
					where = outside ? PLACE_OUTSIDE : crossed ? PLACE_EDGE : PLACE_INSIDE;
				}
				const bool follows = pieces.m_numRuns && pieces.m_runs[pieces.m_numRuns - 1].m_start + pieces.m_runs[pieces.m_numRuns - 1].m_count == i;
				if (where == PLACE_INSIDE && (follows || pieces.m_numRuns < Pieces::MAX_RUNS))
				{
					if (!follows)
					{
						pieces.m_runs[pieces.m_numRuns].m_start = i;
						pieces.m_runs[pieces.m_numRuns++].m_count = 0;
					}
					pieces.m_runs[pieces.m_numRuns - 1].m_count += number;
				}
				if (where == PLACE_OUTSIDE || (where == PLACE_INSIDE && (follows || pieces.m_runs[pieces.m_numRuns - 1].m_start == i)))
				{
					i += number - 1;
					continue;
				}
				if (where == PLACE_INSIDE)		// no room for another run
					memset(groupPlanes, 0, sizeof(groupPlanes));
			}
			UINT numbers[3] = { i * 3, i * 3 + 1, i * 3 + 2 };
			if (type == D3DPT_TRIANGLESTRIP)
			{
				numbers[0] = i + (i & 1);
				numbers[1] = i + 1 - (i & 1);
				numbers[2] = i + 2;
			}
			else if (type == D3DPT_TRIANGLEFAN)
			{
				numbers[0] = 0;
				numbers[1] = i + 1;
				numbers[2] = i + 2;
			}
			unsigned int crossed = 0, outside = ~0u;
			if (hasGroups && type == D3DPT_TRIANGLESTRIP)
			{
				const unsigned int *behind = groupPlanes + i % GROUP_SIZE;
				crossed = behind[0] | behind[1] | behind[2];
				outside = behind[0] & behind[1] & behind[2];
				if (outside)
					continue;
				for (int k = 0; k < 3 && indices; k++)
					numbers[k] = indices[numbers[k]];
			}
			else for (int k = 0; k < 3; k++)
			{
				if (indices)
					numbers[k] = indices[numbers[k]];
				const UINT number = numbers[k], slot = number % NUM_KNOWN;
				if (known[slot] != number)
				{
					known[slot] = number;
					knownPlanes[slot] = FindPlanes(vertices + number * size + place, isShort);
				}
				const unsigned int behind = knownPlanes[slot];
				crossed |= behind;
				outside &= behind;
			}
			if (outside)
				continue;
			if (!crossed && numbers[0] < 65536 && numbers[1] < 65536 && numbers[2] < 65536)
			{
				// Next to each other they are a row again, which the chip reads faster than indices. In a strip every second triangle is the other way round
				if (!indices && type != D3DPT_TRIANGLEFAN)
				{
					const bool follows = pieces.m_numRuns && pieces.m_runs[pieces.m_numRuns - 1].m_start + pieces.m_runs[pieces.m_numRuns - 1].m_count == i;
					if (follows)
					{
						pieces.m_runs[pieces.m_numRuns - 1].m_count++;
						continue;
					}
					if (pieces.m_numRuns < Pieces::MAX_RUNS && (type == D3DPT_TRIANGLELIST || !(i & 1)))
					{
						pieces.m_runs[pieces.m_numRuns].m_start = i;
						pieces.m_runs[pieces.m_numRuns++].m_count = 1;
						continue;
					}
				}
				for (int k = 0; k < 3; k++)
					pieces.m_indices[pieces.m_numIndices++] = numbers[k];
				continue;
			}
			// Each plane adds two corners at most. The lists tell which ones are left, in their order
			Corner corners[3 + NUM_PLANES * 2];
			const Corner *lists[2][3 + NUM_PLANES];
			int now = 0, num = 3, numCorners = 3;
			for (int k = 0; k < 3; k++)
			{
				const char *position = vertices + numbers[k] * size + place;
				for (int i = 0; i < 3; i++)
					corners[k].m_position[i] = isShort ? ((const short *)position)[i] * (1.0f / 32768.0f) : ((const float *)position)[i];
				SetDistances(corners[k]);
				lists[0][k] = &corners[k];
			}
			// Most of them are next to the picture as a whole, with a corner that is too far away. A bit more than the picture, as the chip rounds.
			// Sums and differences of the distances are the width and the place
			bool isSeen = true;
			const float *sa = corners[0].m_sides, *sb = corners[1].m_sides, *sc = corners[2].m_sides;
			const float wa = (sa[0] + sa[1]) * (SEEN / LIMIT), wb = (sb[0] + sb[1]) * (SEEN / LIMIT), wc = (sc[0] + sc[1]) * (SEEN / LIMIT);
			for (int axis = 0; axis < 4 && isSeen; axis += 2)
			{
				const float a = sa[axis + 1] - sa[axis], b = sb[axis + 1] - sb[axis], c = sc[axis + 1] - sc[axis];
				isSeen = !((a > wa && b > wb && c > wc) || (a < -wa && b < -wb && c < -wc));
			}
			if (!isSeen)
				continue;
			for (int k = 0; k < 3; k++)
				ReadCorner(corners[k], vertices + numbers[k] * size, layout);
			for (int plane = 0; plane < NUM_PLANES && num; plane++)
			{
				if (!(crossed & GetPlaneBit(plane)))
					continue;
				int left = 0;
				const float first = GetDistance(*lists[now][0], plane);
				float da = first;
				for (int k = 0; k < num; k++)
				{
					const bool isLast = k + 1 == num;
					const Corner &a = *lists[now][k], &b = *lists[now][isLast ? 0 : k + 1];
					const float db = isLast ? first : GetDistance(b, plane);
					if (da >= 0.0f && left < 3 + NUM_PLANES)
						lists[!now][left++] = &a;
					if ((da >= 0.0f) != (db >= 0.0f) && numCorners < 3 + NUM_PLANES * 2 && left < 3 + NUM_PLANES)
					{
						SetMix(corners[numCorners], a, b, da / (da - db));
						lists[!now][left++] = &corners[numCorners++];
					}
					da = db;
				}
				now = !now;
				num = left;
			}
			if (out >= end)
				return false;
			for (int k = 2; k < num; k++)
			{
				const Corner *triangle[3] = { lists[now][0], lists[now][k - 1], lists[now][k] };
				float *to = (float *)out;
				for (const Corner *corner : triangle)
				{
					if (layout.m_coordinate >= 0)
					{
						*to++ = corner->m_u;
						*to++ = corner->m_v;
					}
					if (layout.m_color >= 0)
						*(unsigned int __attribute__((may_alias)) *)to++ = corner->m_color;
					if (layout.m_normal >= 0 || layout.m_second >= 0)
					{
						*to++ = corner->m_normal[0];
						*to++ = corner->m_normal[1];
						*to++ = corner->m_normal[2];
					}
					*to++ = corner->m_position[0];
					*to++ = corner->m_position[1];
					*to++ = corner->m_position[2];
				}
				out = (char *)to;
				pieces.m_numVertices += 3;
			}
			s_counts.m_clipped++;
		}
		sceKernelDcacheWritebackRange(s_spare + s_spareUsed, out - (s_spare + s_spareUsed));
		s_spareUsed = (out - s_spare + newSize + 63) & ~63;
		return true;
	}

	// sceGuDrawArray tells the system every time how far the list is, which takes as long as the rest of it. Every eighth time is enough for the chip to have work,
	// and the end of the list does it as well
	// A strip needs a command of its own for each quad. They are always the same, so they are in a list that is called near its end
	void DrawQuads(int format)
	{
		static unsigned int __attribute__((aligned(64))) s_commands[MOST_QUADS + 1];
		enum { VERTEX_ADDRESS = 1, DRAW = 4, RETURN = 11, BASE = 16, VERTEX_TYPE = 18 };
		if (!s_commands[0])
		{
			for (int i = 0; i < MOST_QUADS; i++)
				s_commands[i] = DRAW << 24 | GU_TRIANGLE_STRIP << 16 | 4;
			s_commands[MOST_QUADS] = RETURN << 24;
			sceKernelDcacheWritebackRange(s_commands, sizeof(s_commands));
		}
		const unsigned int address = (unsigned int)s_quads.m_vertices;
		sceKernelDcacheWritebackRange(s_quads.m_vertices, s_quads.m_count * 4 * sizeof(QuadVertex));
		sceGuSendCommandi(VERTEX_TYPE, format & ~GU_INDEX_BITS);
		sceGuSendCommandi(BASE, address >> 8 & 0xF0000);
		sceGuSendCommandi(VERTEX_ADDRESS, address & 0xFFFFFF);
		sceGuCallList(s_commands + MOST_QUADS - s_quads.m_count);
	}
	void DrawArray(int type, int format, UINT count, const void *indices, const void *vertices)
	{
		if (++m_numSent % 8 == 0)
		{
			sceGuDrawArray(type, format, count, indices, vertices);
			return;
		}
		enum { VERTEX_ADDRESS = 1, INDEX_ADDRESS = 2, DRAW = 4, BASE = 16, VERTEX_TYPE = 18 };
		sceGuSendCommandi(VERTEX_TYPE, format);
		if (indices)
		{
			sceGuSendCommandi(BASE, (unsigned int)indices >> 8 & 0xF0000);
			sceGuSendCommandi(INDEX_ADDRESS, (unsigned int)indices & 0xFFFFFF);
		}
		sceGuSendCommandi(BASE, (unsigned int)vertices >> 8 & 0xF0000);
		sceGuSendCommandi(VERTEX_ADDRESS, (unsigned int)vertices & 0xFFFFFF);
		sceGuSendCommandi(DRAW, type << 16 | count);
	}
	unsigned int m_numSent = 0;

	void UseTexture(const Texture *texture)
	{
		// A shadow lies exactly on the ground, which has other triangles and rounded corners. With 16 bits of depth it has to be a bit nearer
		const int isRaised = !texture ? 0 : texture->m_isTarget ? 4 : texture->m_isRaised ? 16 : 0;
		if (isRaised != m_isRaised)
			sceGuDepthOffset(-isRaised);
		m_isRaised = isRaised;
		Switch(GU_TEXTURE_2D, texture != NULL);
		if (texture)
		{
			SetTexFunc(GU_TFX_MODULATE, m_pixelShader->m_isDoubled);
			SetTexWrap(m_sampler[D3DSAMP_ADDRESSU] == D3DTADDRESS_CLAMP ? GU_CLAMP : GU_REPEAT, m_sampler[D3DSAMP_ADDRESSV] == D3DTADDRESS_CLAMP ? GU_CLAMP : GU_REPEAT);
			const float *offset = m_vertexShader->m_offset >= 0 ? m_constants[m_vertexShader->m_offset] : NULL;
			float scale = m_vertices->m_isShort ? m_vertices->m_coordinateScale : 1.0f;
			SetTexScale(scale, scale);
			SetTexOffset(m_vertices->m_coordinateStart[0] + (offset ? offset[0] : 0.0f), m_vertices->m_coordinateStart[1] + (offset ? offset[1] : 0.0f));
		}
	}

	// What bends. NULL: it cannot be read
	const Skin *FindSkin(const Layout &layout, D3DPRIMITIVETYPE type, int firstVertex, UINT firstIndex, UINT count)
	{
		const unsigned long long key = (unsigned long long)firstIndex << 40 ^ (unsigned long long)(unsigned int)firstVertex << 20 ^ count;
		for (const Skin &skin : m_vertices->m_skins)
			if (skin.m_key == key)
				return &skin;
		const bool isStrip = type == D3DPT_TRIANGLESTRIP;
		const UINT numIndices = isStrip ? count + 2 : count * 3;
		const char *vertices = m_vertices->m_memory.data() + (m_offset / layout.m_size + firstVertex) * sizeof(KeptVertex);
		unsigned short *indices = (unsigned short *)m_indices->GetMemory() + firstIndex;
		bool isNew;
		if (!FindIndices(firstIndex, firstVertex, numIndices, indices, isNew))
			return NULL;
		Box box = {};
		box.m_first = 65535;
		for (UINT i = 0; i < numIndices; i++)
		{
			box.m_first = min(box.m_first, (UINT)indices[i]);
			box.m_number = max(box.m_number, (UINT)indices[i] + 1);
		}
		box.m_number -= box.m_first;
		const std::vector<unsigned short> own(indices, indices + numIndices);		// they may have to go for the vertices
		if (!FindVertices(box, layout, sizeof(KeptVertex), firstVertex, vertices))
			return NULL;
		m_vertices->m_skins.push_back(Skin(key, (const KeptVertex *)vertices, own.data(), count, isStrip));
		return &m_vertices->m_skins.back();
	}
	APART HRESULT DrawSkin(D3DPRIMITIVETYPE type, int firstVertex, UINT firstIndex, UINT count)
	{
		enum { SCREEN = 33, BONES = 37 };		// the first constants of the matrices
		const Layout &layout = m_declaration->m_layout;
		Texture *texture = m_pixelShader->m_hasTexture && m_texture && m_texture->GetType() == D3DRTYPE_TEXTURE ? (Texture *)m_texture : NULL;
		const Skin *skin = NULL;
		if ((texture || !m_pixelShader->m_hasTexture) && m_vertices->m_canBeKept && IsModel(layout) && layout.m_color >= 0 && (type == D3DPT_TRIANGLELIST || type == D3DPT_TRIANGLESTRIP))
			skin = FindSkin(layout, type, firstVertex, firstIndex, count);
		if (!skin)
		{
			s_counts.m_skipped++;
			return D3D_OK;
		}
		// The chip has 16 bits for a number. Counted from the first bone these are fine enough, wherever on the track the driver is
		const float middle[3] = { m_constants[BONES][3], m_constants[BONES + 1][3], m_constants[BONES + 2][3] };
		float object[4][4];
		memcpy(object, m_constants, sizeof(object));
		memcpy(m_constants, m_constants[SCREEN], sizeof(object));
		m_matrixChanged = true;
		FindMatrix(middle);
		memcpy(m_constants, object, sizeof(object));
		m_matrixChanged = true;		// for the next one
		const float scale = m_vertices->m_scale, radius = 2.0f / scale;
		Box box = {};
		for (int i = 0; i < 3; i++)
		{
			box.m_least[i] = -radius;
			box.m_most[i] = radius;
		}
		if (FindPlace(box) == PLACE_OUTSIDE)
			return D3D_OK;
		if (texture && !texture->Use(m_states[D3DRS_ALPHABLENDENABLE] || m_states[D3DRS_ALPHATESTENABLE], false))
		{
			s_counts.m_skipped++;
			return D3D_OK;
		}
		UseViewport();
		UseStates();
		SendMatrix();
		UseColor(*m_vertexShader);
		UseTexture(texture);
		for (const Skin::Group &group : skin->m_groups)
		{
			for (size_t i = 0; i < group.m_bones.size(); i++)
			{
				const UINT first = BONES + group.m_bones[i] * 4;
				ScePspFMatrix4 matrix = {};
				for (int k = 0; k < 3 && first + 3 <= NUM_CONSTANTS; k++)
				{
					(&matrix.x.x)[k] = m_constants[first + k][0];
					(&matrix.y.x)[k] = m_constants[first + k][1];
					(&matrix.z.x)[k] = m_constants[first + k][2];
					(&matrix.w.x)[k] = (m_constants[first + k][3] - middle[k]) / scale;
				}
				sceGuBoneMatrix(i, &matrix);
			}
			DrawArray(GU_TRIANGLE_STRIP, group.m_format, group.m_numIndices, NULL, &skin->m_vertices[group.m_vertices]);
			s_counts.m_triangles += group.m_numIndices - 2;
		}
		return D3D_OK;
	}

	// The next draw shows the sky in the windows of a car
	APART void UseMirror(MemoryCubeTexture &sky)
	{
		float axes[3][3], world[3][3];		// to the right, up and to the camera, as the car sees them and in the world
		for (int i = 0; i < 3; i++)
		{
			const float *row = m_constants[i == 2 ? 3 : i];
			const float scale = (i == 2 ? -1.0f : 1.0f) / sqrtf(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
			for (int j = 0; j < 3; j++)
				axes[i][j] = row[j] * scale;
			for (int j = 0; j < 3; j++)
				world[i][j] = m_constants[4 + j][0] * axes[i][0] + m_constants[4 + j][1] * axes[i][1] + m_constants[4 + j][2] * axes[i][2];
		}
		if (s_mirror.m_picture != s_targetPicture)
			s_mirror.Draw(sky, world[0], world[1], world[2], m_pixelConstants[2], m_constants[17]);
		s_mirror.m_picture = s_targetPicture;
		s_sent = NULL;
		SetTexFilter(GU_LINEAR, GU_LINEAR);
		sceGuTexMode(GU_PSM_8888, 0, 0, 0);
		sceGuTexImage(0, Mirror::SIZE, Mirror::SIZE, Mirror::SIZE, s_mirror.m_pixels);
		sceGuTexFlush();
		ScePspFMatrix4 matrix = { { axes[0][0] * 0.5f, axes[1][0] * 0.5f, 0, 0 }, { axes[0][1] * 0.5f, axes[1][1] * 0.5f, 0, 0 }, { axes[0][2] * 0.5f, axes[1][2] * 0.5f, 0, 0 }, { 0.5f, 0.5f, 1, 1 } };
		sceGuSetMatrix(GU_TEXTURE, &matrix);
		SetTexMapMode(GU_TEXTURE_MATRIX, GU_NORMAL);
		SetTexScale(1.0f, 1.0f);
		SetTexOffset(0.0f, 0.0f);
		SetTexWrap(GU_CLAMP, GU_CLAMP);
		SetTexFunc(GU_TFX_REPLACE, false);
		Switch(GU_LIGHTING, false);
		Switch(GU_ALPHA_TEST, false);
		Switch(GU_BLEND, true);
		SetBlendFunc(GU_FIX, GU_ONE_MINUS_SRC_ALPHA, 0xFFFFFF, 0);
	}
	// Things of the track come one after the other from the same buffer with the same material: only the place, the light and which triangles are new, all else
	// was looked at for the draw before. false: this one needs the long way
	bool DrawAgain(D3DPRIMITIVETYPE type, int firstVertex, UINT firstIndex, UINT count)
	{
		const bool isDisplay = !m_constants[3][0] && !m_constants[3][1] && !m_constants[3][2];
		if (m_statesChanged || m_viewportChanged || m_vertices->m_changedFrom < m_vertices->m_changedTo || m_indices->m_changedFrom < m_indices->m_changedTo
			|| (m_repeated.m_hasTexture && (s_sent != m_usedMemory || s_targetPicture != m_usedPicture || isDisplay != m_usedDisplay)))
			return false;
		if (++m_numRepeated % 4 == 0 && sceGuCheckList() > LIST_SIZE - 8192)
			return false;
		const Layout &layout = m_declaration->m_layout;
		const int size = m_repeated.m_size;
		int format = m_repeated.m_format;
		const UINT numVertices = type == D3DPT_TRIANGLELIST ? count * 3 : count + 2;
		unsigned short *indices = (unsigned short *)(m_indices->GetMemory() + firstIndex * 2);
		const char *vertices = m_vertices->m_memory.data() + m_offset / layout.m_size * size + firstVertex * size;
		FindMatrix(m_vertices->m_start);
		Box *box = FindBox(type, layout, vertices, size, indices, true, numVertices, firstVertex, firstIndex);
		if (!box)
			return false;
		const Place place = FindPlace(*box);
		if (place == PLACE_EDGE)
			return false;
		if (place == PLACE_INSIDE)
		{
			const char *plain = s_pages.m_isLarge ? FindPlain(*box, type, layout, size, numVertices, vertices, indices, firstVertex, firstIndex) : NULL;
			if (plain)
			{
				vertices = plain;
				indices = NULL;
				format &= ~GU_INDEX_BITS;
				s_counts.m_plain += count;
			}
			else if (m_repeated.m_isInFile && !FindMemory(*box, type, layout, size, numVertices, vertices, indices, true, firstVertex, firstIndex))
				return false;
			const bool hasMoved = !m_matrixSent;		// then the light comes from elsewhere, as the object sees it
			SendMatrix();
			if (layout.m_second < 0 && (hasMoved || m_colorsChanged || m_vertexShader->m_color != COLOR_LIT))
				UseColor(*m_vertexShader);
			DrawArray(type == D3DPT_TRIANGLELIST ? GU_TRIANGLES : GU_TRIANGLE_STRIP, format, numVertices, indices, vertices);
		}
		s_counts.m_triangles += count;
		s_counts.m_repeated++;
		return true;
	}
	HRESULT Draw(D3DPRIMITIVETYPE type, int firstVertex, UINT firstIndex, UINT count, bool isIndexed)
	{
		if (s_isPending)
			FinishPicture();
		if (!s_stale.empty())
			DropStale();
		if (IsAsleep())
			return D3D_OK;
		if (s_pages.m_numSleeps != GetNumSleeps())
		{
			Flush();
			s_pages.FindRoom();
			memset(s_words, 0, sizeof(s_words));
			m_statesChanged = true;
			m_canRepeat = false;
		}
		s_counts.m_draws++;
		static const bool isOff = getenv("FLATOUT_NOREPEAT") != NULL;
		if (m_canRepeat && !isOff && isIndexed && type == m_repeated.m_type && DrawAgain(type, firstVertex, firstIndex, count))
			return D3D_OK;
		const bool isTarget = m_target != m_screen;
		if ((isTarget && (!GetTarget() || !GetTarget()->FindTarget(false))) || !m_declaration || !m_vertices || !m_vertexShader || !m_pixelShader || (m_vertexShader->m_isSkinned && !isIndexed) || (isIndexed && !m_indices))
		{
			s_counts.m_skipped++;
			return D3D_OK;
		}
		// A shadow only takes the positions of what is there for another shader
		const Layout targetLayout = isTarget ? ReadFormat(m_vertices->m_format) : Layout(), &layout = isTarget ? targetLayout : m_declaration->m_layout;
		Texture *texture = m_pixelShader->m_hasTexture && m_hasPlainTexture ? (Texture *)m_texture : NULL;
		const bool needsAlpha = m_states[D3DRS_ALPHABLENDENABLE] || m_states[D3DRS_ALPHATESTENABLE];
		const bool isDisplay = !m_constants[3][0] && !m_constants[3][1] && !m_constants[3][2];		// text and gauges, they have to stay sharp
		if (layout.m_isOnScreen || (m_pixelShader->m_hasTexture && !texture))
		{
			s_counts.m_skipped++;
			return D3D_OK;
		}
		if (sceGuCheckList() > LIST_SIZE - 4096)
			Flush();
		if (m_vertices->m_changedFrom < m_vertices->m_changedTo)
			PutInOrder(*m_vertices, layout);
		if (!m_vertices->m_used && m_vertices->m_canBeKept && !m_vertices->m_isKept)
			m_vertices->PutAway();
		m_vertices->m_used = true;
		m_canRepeat = false;
		if (m_vertexShader->m_isSkinned)
			return DrawSkin(type, firstVertex, firstIndex, count);
		const UseQuads quads(*m_vertices);
		FindMatrix(m_vertices->m_start);
		static const int s_types[7] = { 0, GU_POINTS, GU_LINES, GU_LINE_STRIP, GU_TRIANGLES, GU_TRIANGLE_STRIP, GU_TRIANGLE_FAN };
		static const int s_perPrimitive[7] = { 0, 1, 2, 1, 3, 1, 1 }, s_more[7] = { 0, 0, 0, 1, 0, 2, 2 };
		UINT numVertices = count * s_perPrimitive[type] + s_more[type];
		s_counts.m_triangles += count;
		const void *indices = NULL;
		if (isIndexed)
		{
			indices = m_indices->GetMemory() + firstIndex * 2;		// of one in the file: see FindMemory
			if (m_indices->m_changedFrom < m_indices->m_changedTo)
			{
				sceKernelDcacheWritebackRange(&m_indices->m_memory[m_indices->m_changedFrom], m_indices->m_changedTo - m_indices->m_changedFrom);
				m_indices->m_changedFrom = ~0u;
				m_indices->m_changedTo = 0;
			}
			m_indices->m_used = true;
		}
		int size = m_vertices->m_isShort ? GetShortSize(layout) : layout.m_size;
		int format = m_vertices->m_isShort ? GetShortFormat(layout) : layout.m_type;
		const char *vertices = m_vertices->m_memory.data() + m_offset / layout.m_size * size + firstVertex * size;
		format |= isIndexed ? GU_INDEX_16BIT : 0;
		UINT numLarge = 0;
		Box *drawBox = NULL;
		Place place = PLACE_INSIDE;
		bool isInFile = m_vertices->m_place != PageFile::NOWHERE || (isIndexed && m_indices->m_place != PageFile::NOWHERE);
		if (isInFile || (type >= D3DPT_TRIANGLELIST && !m_vertices->m_isDynamic && (m_matrix.x.w || m_matrix.y.w || m_matrix.z.w)))
		{
			unsigned short *list = (unsigned short *)indices;
			Box *box = FindBox(type, layout, vertices, size, list, isIndexed, numVertices, firstVertex, firstIndex);
			if (!box)
			{
				s_counts.m_skipped++;
				return D3D_OK;
			}
			drawBox = box;
			numLarge = box->m_numLarge;
			if (type >= D3DPT_TRIANGLELIST)
				place = FindPlace(*box);
			if (place == PLACE_OUTSIDE)
				return D3D_OK;
			indices = list;
		}
		// Only now: not needed for the few that are outside of the picture (4 of 100 on track 1)
		if (texture && (!m_usedMemory || s_sent != m_usedMemory || needsAlpha != m_usedAlpha || isDisplay != m_usedDisplay || s_targetPicture != m_usedPicture))
		{
			if (!texture->Use(needsAlpha, isDisplay))
			{
				s_counts.m_skipped++;
				return D3D_OK;
			}
			m_usedMemory = s_sent;
			m_usedAlpha = needsAlpha;
			m_usedDisplay = isDisplay;
			m_usedPicture = s_targetPicture;
		}
		const char *plain = NULL;
		if (isIndexed && drawBox && type >= D3DPT_TRIANGLELIST && s_pages.m_isLarge && !m_indices->m_isDynamic && !m_vertices->m_isDynamic)
		{
			unsigned short *list = (unsigned short *)indices;
			const char *from = vertices;
			plain = FindPlain(*drawBox, type, layout, size, numVertices, from, list, firstVertex, firstIndex);
		}
		if (m_vertices->m_isJoined)
		{
			// Into the memory of the chip
			bool isNew;
			char *copy = s_pages.Get((UINT)vertices, numVertices * size, 1, &isNew, true);
			if (copy && isNew)
			{
				memcpy(copy, vertices, numVertices * size);
				sceKernelDcacheWritebackRange(copy, numVertices * size);
			}
			if (copy)
				vertices = copy;
		}
		if (plain)
		{
			vertices = plain;
			indices = NULL;
			format &= ~GU_INDEX_BITS;
			s_counts.m_plain += count;
		}
		else if (isInFile)
		{
			unsigned short *list = (unsigned short *)indices;
			if (!FindMemory(*drawBox, type, layout, size, numVertices, vertices, list, isIndexed, firstVertex, firstIndex))
			{
				s_counts.m_skipped++;
				return D3D_OK;
			}
			indices = list;
		}
		UseViewport();
		UseStates();
		SendMatrix();
		if (layout.m_second < 0)
			UseColor(*m_vertexShader);
		else
		{
			// The light is in the first texture. The color of the vertices is only the glare of the sun, which is added and left out here
			Switch(GU_LIGHTING, false);
			SetColor(0xFFFFFFFF);
		}
		UseTexture(texture);
		UINT numCut = numLarge == numVertices ? count : numLarge / 3;
		Pieces pieces;
		if (place == PLACE_EDGE && !Cut(type, layout, *drawBox, vertices, size, (const unsigned short *)indices, numCut, pieces))
		{
			Flush();
			if (!Cut(type, layout, *drawBox, vertices, size, (const unsigned short *)indices, numCut, pieces))
				place = PLACE_INSIDE;
		}
		auto draw = [&]()
		{
			if (s_quads.m_count)
			{
				DrawQuads(format);
				return;
			}
			if (place == PLACE_INSIDE)
			{
				DrawArray(s_types[type], format, numVertices, indices, vertices);
				return;
			}
			for (UINT i = 0; i < pieces.m_numRuns; i++)
			{
				const bool isStrip = type == D3DPT_TRIANGLESTRIP;
				const UINT start = pieces.m_runs[i].m_start * (isStrip ? 1 : 3), number = isStrip ? pieces.m_runs[i].m_count + 2 : pieces.m_runs[i].m_count * 3;
				DrawArray(s_types[type], format, number, indices ? (const unsigned short *)indices + start : NULL, indices ? vertices : vertices + start * size);
			}
			if (pieces.m_numIndices)
				DrawArray(GU_TRIANGLES, (format & ~GU_INDEX_BITS) | GU_INDEX_16BIT, pieces.m_numIndices, pieces.m_indices, vertices);
			if (numLarge < numVertices)
				DrawArray(GU_TRIANGLES, format, numVertices - numLarge, indices ? (const unsigned short *)indices + numLarge : NULL, indices ? vertices : vertices + numLarge * size);
			if (pieces.m_numVertices)
				DrawArray(GU_TRIANGLES, pieces.m_format, pieces.m_numVertices, NULL, pieces.m_vertices);
		};
		draw();
		if (isIndexed && !isTarget && drawBox && (type == D3DPT_TRIANGLELIST || type == D3DPT_TRIANGLESTRIP) && !m_vertices->m_isJoined && !m_vertices->m_isDynamic && !m_indices->m_isDynamic && m_vertexShader->m_offset < 0
			&& !(m_secondType == D3DRTYPE_CUBETEXTURE && m_vertexShader->m_usesCamera) && layout.m_second < 0)
		{
			m_canRepeat = true;
			m_repeated = { type, size, (m_vertices->m_isShort ? GetShortFormat(layout) : layout.m_type) | GU_INDEX_16BIT, texture != NULL, isInFile };
		}
		if (m_secondType == D3DRTYPE_CUBETEXTURE && m_vertexShader->m_usesCamera && !m_vertexShader->m_usesColor && layout.m_normal >= 0 && ((MemoryCubeTexture *)m_second)->m_levels.Get(0)->m_memory.size() == Mirror::SKY * Mirror::SKY * 4)
		{
			UseMirror(*(MemoryCubeTexture *)m_second);
			draw();
			SetTexMapMode(GU_TEXTURE_COORDS, GU_POSITION);
			m_statesChanged = true;
			s_counts.m_triangles += count;
		}
		if (m_secondType == D3DRTYPE_TEXTURE && layout.m_second >= 0 && m_vertices->m_isShort && ((Texture *)m_second)->Use(needsAlpha, isDisplay))
		{
			// Once more, times what the ground is made of
			float scale = m_vertices->m_secondScale * (32768.0f / 32767.0f);
			ScePspFMatrix4 matrix = { { scale, 0, 0, 0 }, { 0, scale, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 1, 1 } };
			sceGuSetMatrix(GU_TEXTURE, &matrix);
			SetTexMapMode(GU_TEXTURE_MATRIX, GU_NORMAL);
			SetTexScale(1.0f, 1.0f);
			SetTexOffset(0.0f, 0.0f);
			SetTexWrap(GU_REPEAT, GU_REPEAT);
			Switch(GU_BLEND, true);
			SetBlendFunc(GU_DST_COLOR, GU_FIX, 0, 0);
			SetDepthFunc(GU_EQUAL);
			draw();
			SetTexMapMode(GU_TEXTURE_COORDS, GU_POSITION);
			m_statesChanged = true;
			s_counts.m_triangles += count;
		}
		return D3D_OK;
	}
	HRESULT DrawPrimitive(D3DPRIMITIVETYPE type, UINT first, UINT count) { return Draw(type, first, 0, count, false); }
	HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, INT base, UINT, UINT, UINT first, UINT count) { return Draw(type, base, first, count, true); }

	enum { NUM_STATES = 256, NUM_SAMPLER_STATES = 16, NUM_CONSTANTS = 96 };
	DWORD m_states[NUM_STATES] = {}, m_sampler[NUM_SAMPLER_STATES] = {};
	bool m_statesChanged = true, m_viewportChanged = true, m_isOnTarget = false;
	bool m_canRepeat = false;		// only place, light and triangles can be others than for the last draw, see DrawAgain
	struct { D3DPRIMITIVETYPE m_type; int m_size, m_format; bool m_hasTexture, m_isInFile; } m_repeated = {};
	unsigned int m_numRepeated = 0;
	int m_isRaised = 0;
	alignas(16) float m_constants[NUM_CONSTANTS][4] = {};		// for the vector unit
	float m_pixelConstants[8][4] = {};
	IDirect3DSurface9 *m_screen;
	Declaration *m_declaration = NULL;
	VertexShader *m_vertexShader = NULL;
	PixelShader *m_pixelShader = NULL;
	VertexBuffer *m_vertices = NULL;
	IndexBuffer *m_indices = NULL;
	IDirect3DBaseTexture9 *m_texture = NULL, *m_second = NULL;
	// Four of five draws have the texture of the one before, and to look at it again takes long, as it is not in the cache
	bool m_hasPlainTexture = false, m_usedAlpha = false, m_usedDisplay = false;		// m_texture is a Texture. How the last draw used it
	int m_secondType = 0;			// D3DRESOURCETYPE of m_second
	const void *m_usedMemory = NULL;
	unsigned int m_usedPicture = 0;
	UINT m_offset = 0, m_stride = 0;
	MatrixSource m_matrixSource = {};
	bool m_matrixChanged = true, m_matrixSent = false, m_colorsChanged = true;
	unsigned int m_lightColors[2] = {}, m_ambient = 0;
	float m_halfPixel[2] = {};
	ScePspFMatrix4 m_matrix = {};	// that of the last draw, for the numbers in the buffer
};
}

// When there is no memory left, what was drawn before can be read from the file again
bool FreeOldSound();	// see SoundData.cpp
bool FreeOldPiece() { return s_thread >= 0 && sceKernelGetThreadId() == s_thread && (FinishPicture(), s_pages.DropOldest() || FreeOldSound()); }

// The vertices of a part that gets dents, see port/include/pspvertices.h
void *KeepVertices(IDirect3DVertexBuffer9 *source, DWORD format, UINT offset, const void *vertices, UINT size)
{
	VertexBuffer &buffer = *(VertexBuffer *)source;
	const Layout layout = ReadFormat(format);
	if (!HasPicture() || !IsModel(layout) || offset % layout.m_size || size % layout.m_size)
		return NULL;
	if (VertexBuffer::s_filling == &buffer)
		buffer.Pack();
	const UINT first = offset / layout.m_size, count = size / layout.m_size, shortSize = GetShortSize(layout);
	if (!buffer.m_isShort || !buffer.m_canBeKept || buffer.m_place != PageFile::NOWHERE || (first + count) * shortSize > buffer.m_memory.size())
		return NULL;
	char *kept = &buffer.m_memory[first * shortSize];
	FinishPicture();
	for (UINT i = 0; i < count; i++)
		PackVertex(buffer, layout, (const char *)vertices + i * layout.m_size, kept + i * shortSize);
	if (!buffer.m_isKept)
		VertexBuffer::s_kept.push_back(&buffer);
	buffer.m_isKept = true;
	KeptVerticesChanged(kept, count * shortSize);
	return kept;
}
void KeptVerticesChanged(const void *vertices, UINT size)
{
	sceKernelDcacheWritebackRange(vertices, size);
	for (VertexBuffer *buffer : VertexBuffer::s_kept)
	{
		if (vertices >= buffer->m_memory.data() && vertices < buffer->m_memory.data() + buffer->m_memory.size())
		{
			buffer->ForgetGroups();
			if (buffer->m_hasPlain)
				s_stale.push_back(std::make_pair((UINT)vertices, size));
		}
	}
}
void PortRaise(IDirect3DTexture9 *texture) { ((Texture *)texture)->m_isRaised = true; }
bool FindOutermost(IDirect3DVertexBuffer9 *source, unsigned int first, unsigned int count, const float (*directions)[3], float (*points)[3], float *most, int numDirections)
{
	const VertexBuffer &buffer = *(const VertexBuffer *)source;
	if (buffer.m_place != PageFile::NOWHERE || buffer.m_memory.empty())
		return false;
	const Layout layout = ReadFormat(buffer.m_format);
	const UINT size = buffer.m_isShort ? GetShortSize(layout) : layout.m_size, place = buffer.m_isShort ? GetShortPosition(layout) : 0;
	if (!size || (first + count) * size > buffer.m_memory.size())
		return false;
	const float scale = buffer.m_scale / 32768.0f;
	for (UINT i = first; i < first + count; i++)
	{
		const char *vertex = buffer.m_memory.data() + i * size + place;
		float point[3];
		for (int k = 0; k < 3; k++)
			point[k] = buffer.m_isShort ? ((const short *)vertex)[k] * scale : ((const float *)vertex)[k];
		for (int k = 0; k < numDirections; k++)
		{
			const float distance = point[0] * directions[k][0] + point[1] * directions[k][1] + point[2] * directions[k][2];
			if (distance <= most[k])
				continue;
			most[k] = distance;
			memcpy(points[k], point, sizeof(point));
		}
	}
	return true;
}
// Every strip has to begin at an even place, or its triangles would be the other way round
template <class Put, class Again> void AddToStrip(const JoinedPart &part, const unsigned short *indices, UINT &number, const Put &put, const Again &again)
{
	auto begin = [&](UINT index)
	{
		if (number)
		{
			again();
			put(index);
			if (number & 1)
				again();
		}
		put(index);
	};
	if (part.m_type == D3DPT_TRIANGLESTRIP)
	{
		begin(indices[0]);
		for (UINT k = 1; k < part.m_numIndices; k++)
			put(indices[k]);
		return;
	}
	UINT last[2] = { ~0u, ~0u };		// the end of the strip
	for (UINT k = 0; k + 3 <= part.m_numIndices; k += 3)
	{
		const unsigned short *t = indices + k;
		// Next to the one before: the edge has to be there the other way round, at the right turn of the strip
		int turn = -1;
		for (int r = 0; r < 3 && turn < 0 && k; r++)
			if ((number & 1) ? t[r] == last[1] && t[(r + 1) % 3] == last[0] : t[r] == last[0] && t[(r + 1) % 3] == last[1])
				turn = r;
		if (turn >= 0)
		{
			put(t[(turn + 2) % 3]);
			last[0] = last[1];
			last[1] = t[(turn + 2) % 3];
			continue;
		}
		begin(t[0]);
		put(t[1]);
		put(t[2]);
		last[0] = t[1];
		last[1] = t[2];
	}
}
bool CanJoinStill(IDirect3DVertexBuffer9 *source, DWORD format)
{
	const VertexBuffer &buffer = *(const VertexBuffer *)source;
	const Layout layout = ReadFormat(format);
	return buffer.m_isShort && !buffer.m_isDynamic && IsModel(layout) && layout.m_color < 0;
}
// They are lit here, as the chip would do it
unsigned int JoinStill(IDirect3DVertexBuffer9 *to, const JoinedPart *parts, const StillLight *lights, int count, const float *middle, float reach, const float *sun)
{
	VertexBuffer &target = *(VertexBuffer *)to;
	const VertexBuffer &source = *(const VertexBuffer *)parts[0].m_vertices;
	if (!target.m_memory.empty())
	{
		FinishPicture();
		if (target.m_isJoined)
			s_pages.Forget((UINT)target.m_memory.data(), target.m_memory.size(), 1);
	}
	static std::vector<ShortVertex> s_joined;
	static std::vector<unsigned short> s_indices;
	s_joined.clear();
	UINT number = 0;
	const float scale = 32767.0f / reach;
	for (int i = 0; i < count; i++)
	{
		const JoinedPart &part = parts[i];
		const IndexBuffer &indexBuffer = *(const IndexBuffer *)part.m_indices;
		const unsigned short *from = (const unsigned short *)((IndexBuffer *)part.m_indices)->GetMemory() + part.m_firstIndex;
		if (indexBuffer.m_place != PageFile::NOWHERE)
			from = (const unsigned short *)s_pages.Get(indexBuffer.m_place + part.m_firstIndex * 2, part.m_numIndices * 2, 0x40000000);	// not those of a draw, which puts them into another order
		if (!from)
			return 0;
		s_indices.assign(from, from + part.m_numIndices);		// they may have to go for the vertices
		const UINT least = *std::min_element(s_indices.begin(), s_indices.end()), most = *std::max_element(s_indices.begin(), s_indices.end());
		const UINT size = sizeof(KeptPlainVertex);
		const char *vertices = source.m_memory.data() + part.m_firstVertex * size;
		if (source.m_place != PageFile::NOWHERE)
		{
			vertices = s_pages.Get(source.m_place + (part.m_firstVertex + least) * size, (most - least + 1) * size, 0);
			if (!vertices)
				return 0;
			vertices -= least * size;
		}
		const float *m = part.m_matrix;
		const float (*light)[3] = lights[i].m_colors;
		const float unit = source.m_scale / 32768.0f;
		auto put = [&](UINT index)
		{
			const KeptPlainVertex &vertex = *(const KeptPlainVertex *)(vertices + index * size);
			float place[3], normal[3];
			for (int k = 0; k < 3; k++)
				place[k] = vertex.m_position[k] * unit + source.m_start[k];
			for (int k = 0; k < 3; k++)
				normal[k] = (vertex.m_normal[0] * m[k] + vertex.m_normal[1] * m[4 + k] + vertex.m_normal[2] * m[8 + k]) * (1.0f / 127.0f);
			ShortVertex out;
			out.m_u = vertex.m_u;
			out.m_v = vertex.m_v;
			for (int k = 0; k < 3; k++)
				out.m_position[k] = (short)max(-32767L, min(32767L, ToNearest((place[0] * m[k] + place[1] * m[4 + k] + place[2] * m[8 + k] + m[12 + k] - middle[k]) * scale)));
			out.m_position[3] = 0;
			const float up = max(0.0f, normal[1]), straight = max(0.0f, normal[0] * sun[0] + normal[1] * sun[1] + normal[2] * sun[2]);
			out.m_color = 0xFF000000;
			for (int k = 0; k < 3; k++)
				out.m_color |= (unsigned int)(min(1.0f, light[0][k] + light[1][k] * up + light[2][k] * straight) * 255.0f + 0.5f) << k * 8;
			s_joined.push_back(out);
			number++;
		};
		auto again = [&]() { const ShortVertex last = s_joined.back(); s_joined.push_back(last); number++; };
		AddToStrip(part, s_indices.data(), number, put, again);
	}
	if (number > 65535)
		return 0;
	const char *start = (const char *)s_joined.data();
	std::vector<char>(start, start + number * sizeof(ShortVertex)).swap(target.m_memory);
	sceKernelDcacheWritebackRange(target.m_memory.data(), target.m_memory.size());
	target.m_isShort = target.m_isJoined = true;
	target.m_canBeKept = false;
	target.m_scale = reach * (32768.0f / 32767.0f);
	memcpy(target.m_start, middle, sizeof(target.m_start));
	target.m_format = STILL_FORMAT;
	target.m_coordinateScale = source.m_coordinateScale;
	target.m_coordinateStart[0] = source.m_coordinateStart[0];
	target.m_coordinateStart[1] = source.m_coordinateStart[1];
	target.m_changedFrom = ~0u;
	target.m_changedTo = 0;
	target.m_boxes.clear();
	target.m_groups.clear();
	return number;
}
bool CanJoinVertices(IDirect3DVertexBuffer9 *source)
{
	const VertexBuffer &buffer = *(const VertexBuffer *)source;
	return buffer.m_isShort && buffer.m_canBeKept && buffer.m_place == PageFile::NOWHERE;
}
// A car is made again every 20 pictures or so, 3000 vertices in one picture. KeptPlainVertex as numbers of 16 bits, it begins at any even place
struct PlainHalves
{
	unsigned short m_u, m_v, m_normal[2];
	short m_position[3];
};
static __forceinline void TurnVertex(const PlainHalves &from, PlainHalves &to, const int *move)
{
	int x, y, z, normal;
	__asm__ volatile (
		"mtv	%4, S400\n"
		"mtv	%5, S401\n"
		"mtv	%6, S430\n"
		"vs2i.p	C410, C400\n"
		"vc2i.s	C430, S430\n"
		"vi2f.t	C410, C410, 16\n"
		"vi2f.t	C430, C430, 24\n"
		"vtfm3.t	C420, E500, C410\n"
		"vtfm3.t	C400, E500, C430\n"
		"vf2in.t	C420, C420, 0\n"
		"vadd.t	C400, C400, C530\n"		// a half, as the last step cuts off
		"vf2iz.q	C400, C400, 24\n"
		"vi2c.q	S430, C400\n"
		"mfv	%0, S420\n"
		"mfv	%1, S421\n"
		"mfv	%2, S422\n"
		"mfv	%3, S430\n"
		: "=&r"(x), "=&r"(y), "=&r"(z), "=&r"(normal)
		: "r"((from.m_position[0] & 0xFFFF) | from.m_position[1] << 16), "r"((int)from.m_position[2]), "r"(from.m_normal[0] | from.m_normal[1] << 16));
	to.m_u = from.m_u;
	to.m_v = from.m_v;
	to.m_normal[0] = (unsigned short)normal;
	to.m_normal[1] = (unsigned short)((normal >> 16 & 0xFF) | (from.m_normal[1] & 0xFF00));
	to.m_position[0] = (short)(x + move[0]);
	to.m_position[1] = (short)(y + move[1]);
	to.m_position[2] = (short)(z + move[2]);
}
unsigned int JoinVertices(IDirect3DVertexBuffer9 *to, DWORD format, const JoinedPart *parts, int count)
{
	VertexBuffer &target = *(VertexBuffer *)to;
	const VertexBuffer &source = *(const VertexBuffer *)parts[0].m_vertices;
	const Layout layout = ReadFormat(format);
	const UINT size = GetShortSize(layout), place = GetShortPosition(layout), normalPlace = place - 4;
	FinishPicture();
	if (!target.m_memory.empty() && target.m_isJoined)
		s_pages.Forget((UINT)target.m_memory.data(), target.m_memory.size(), 1);
	// How many there will be at most: two or three more to get from one strip to the next, and each triangle of a list can be a strip
	UINT most = 0;
	for (int i = 0; i < count; i++)
		most += parts[i].m_type == D3DPT_TRIANGLESTRIP ? parts[i].m_numIndices + 3 : parts[i].m_numIndices * 2;
	static std::vector<char> s_joined;
	s_joined.resize(most * size);
	char *const start = s_joined.data(), *out = start;
	UINT number = 0;
	for (int i = 0; i < count; i++)
	{
		const JoinedPart &part = parts[i];
		if (((IndexBuffer *)part.m_indices)->m_place != PageFile::NOWHERE)
			return 0;
		const unsigned short *indices = (const unsigned short *)((IndexBuffer *)part.m_indices)->GetMemory() + part.m_firstIndex;
		const char *vertices = source.m_memory.data() + part.m_firstVertex * size;
		const float *m = part.m_matrix;
		const float scale = 32768.0f / KEPT_SCALE;
		const bool isTurned = fabsf(m[0] - 1.0f) + fabsf(m[5] - 1.0f) + fabsf(m[10] - 1.0f) > 0.0001f;
		const int move[3] = { (int)ToNearest(m[12] * scale), (int)ToNearest(m[13] * scale), (int)ToNearest(m[14] * scale) };
		static const bool isOld = getenv("FLATOUT_SLOWJOIN") != NULL;
		if (size == sizeof(PlainHalves) && place == 8 && !isOld)
		{
			PlainHalves *next = (PlainHalves *)out, *const first = next;
			const PlainHalves *const all = (const PlainHalves *)vertices;
			auto again = [&]() { next[0] = next[-1]; next++; };
			UINT done = number;
			if (!isTurned)
				AddToStrip(part, indices, done, [&](UINT index)
				{
					const PlainHalves &from = all[index];
					*next = from;
					next->m_position[0] = (short)(from.m_position[0] + move[0]);
					next->m_position[1] = (short)(from.m_position[1] + move[1]);
					next->m_position[2] = (short)(from.m_position[2] + move[2]);
					next++;
					done++;
				}, [&]() { again(); done++; });
			else
			{
				float __attribute__((aligned(16))) rows[4][4] = { { m[0], m[1], m[2], 0.0f }, { m[4], m[5], m[6], 0.0f }, { m[8], m[9], m[10], 0.0f }, { 0.5f, 0.5f, 0.5f, 0.0f } };
				__asm__ volatile (
					"lv.q	C500, 0(%0)\n"
					"lv.q	C510, 16(%0)\n"
					"lv.q	C520, 32(%0)\n"
					"lv.q	C530, 48(%0)\n"
					"vzero.s	S403\n"
					: : "r"(rows), "m"(rows));
				AddToStrip(part, indices, done, [&](UINT index) { TurnVertex(all[index], *next, move); next++; done++; }, [&]() { again(); done++; });
			}
			number = done;
			out += (next - first) * sizeof(PlainHalves);
			continue;
		}
		auto put = [&](UINT index)
		{
			const char *from = vertices + index * size;
			memcpy(out, from, size);
			const short *position = (const short *)(from + place);
			short *newPosition = (short *)(out + place);
			if (!isTurned)
				for (int k = 0; k < 3; k++)
					newPosition[k] = position[k] + move[k];
			else
			{
				const signed char *normal = (const signed char *)(from + normalPlace);
				signed char *newNormal = (signed char *)(out + normalPlace);
				for (int k = 0; k < 3; k++)
				{
					newPosition[k] = (short)ToNearest(position[0] * m[k] + position[1] * m[4 + k] + position[2] * m[8 + k]) + move[k];
					newNormal[k] = (signed char)max(-127L, min(127L, ToNearest(normal[0] * m[k] + normal[1] * m[4 + k] + normal[2] * m[8 + k])));
				}
			}
			out += size;
			number++;
		};
		auto again = [&]() { memcpy(out, out - size, size); out += size; number++; };
		AddToStrip(part, indices, number, put, again);
	}
	if (number > 65535)
		return 0;
	std::vector<char>(start, out).swap(target.m_memory);
	sceKernelDcacheWritebackRange(target.m_memory.data(), target.m_memory.size());
	target.m_isShort = target.m_isJoined = true;
	target.m_canBeKept = false;
	target.m_scale = KEPT_SCALE;
	target.m_format = format;
	target.m_coordinateScale = source.m_coordinateScale;
	target.m_coordinateStart[0] = source.m_coordinateStart[0];
	target.m_coordinateStart[1] = source.m_coordinateStart[1];
	target.m_changedFrom = ~0u;
	target.m_changedTo = 0;
	target.m_boxes.clear();
	target.m_groups.clear();
	return number;
}
void GetKeptCoordinates(IDirect3DVertexBuffer9 *source, const void *vertex, float *coordinates)
{
	const VertexBuffer &buffer = *(const VertexBuffer *)source;
	for (int i = 0; i < 2; i++)
		coordinates[i] = buffer.m_coordinateStart[i] + ((const unsigned short *)vertex)[i] / 32768.0f * buffer.m_coordinateScale;
}

void PortUseQuads(const QuadVertex *vertices, unsigned int count, const float *middle, float reach)
{
	if (!HasPicture())
		return;
	s_quads.m_vertices = vertices;
	s_quads.m_count = min(count, (unsigned int)MOST_QUADS);
	memcpy(s_quads.m_middle, middle, sizeof(s_quads.m_middle));
	s_quads.m_reach = reach;
}

// What a draw will need that was not in the last picture. Its vertices are guessed when it is new: those that it says it has
void PortReadAhead(const AheadDraw &draw, IDirect3DBaseTexture9 *texture, unsigned int turn)
{
	static const bool isOff = getenv("FLATOUT_NOREADAHEAD") != NULL;
	static const int s_perPrimitive[7] = { 0, 1, 2, 1, 3, 1, 1 }, s_more[7] = { 0, 0, 0, 1, 0, 2, 2 };
	const VertexBuffer &vertices = *(const VertexBuffer *)draw.m_vertices;
	const IndexBuffer &indices = *(const IndexBuffer *)draw.m_indices;
	const bool hasVertices = vertices.m_place != PageFile::NOWHERE, hasIndices = indices.m_place != PageFile::NOWHERE;
	if (isOff || s_thread < 0 || s_isPending || IsAsleep() || s_pages.m_numSleeps != GetNumSleeps())
		return;
	s_pages.m_turn = turn;
	if (texture && texture->GetType() == D3DRTYPE_TEXTURE)
		((Texture *)texture)->ReadAhead();
	if (!hasVertices && !hasIndices)
		return;
	const Layout layout = ReadFormat(vertices.m_format);
	const UINT size = vertices.m_isShort ? GetShortSize(layout) : layout.m_size, count = draw.m_numPrimitives * s_perPrimitive[draw.m_type] + s_more[draw.m_type];
	const unsigned long long key = (unsigned long long)(draw.m_firstIndex + 1) << 40 ^ (unsigned long long)draw.m_firstVertex << 20 ^ count;
	const std::vector<VertexBuffer::Box> &boxes = vertices.m_boxes;
	const auto box = std::lower_bound(boxes.begin(), boxes.end(), key);
	const bool isKnown = box != boxes.end() && box->m_key == key;
	const UINT first = isKnown ? box->m_first : draw.m_leastVertex, number = isKnown ? box->m_number : draw.m_numVertices, place = vertices.m_place + (draw.m_firstVertex + first) * size;
	if (hasVertices && s_pages.m_isLarge && s_pages.Has(place, count * size, draw.m_firstIndex + 1))
		return;		// see FindPlain
	if (hasIndices)
		s_pages.ReadAhead(indices.m_place + draw.m_firstIndex * 2, count * 2, draw.m_firstVertex);
	if (hasVertices)
		s_pages.ReadAhead(place, number * size, 0);
}

bool PortReadPicture(IDirect3DTexture9 *texture, unsigned int level, ReadBytes read, void *file)
{
	// Without a picture the textures are those of the device that draws nothing
	return s_thread >= 0 && ((Texture *)texture)->ReadPicture(level, read, file);
}

bool PortTakesPictures() { return s_thread >= 0; }
void PortTakePicture(IDirect3DTexture9 *texture, const ReadyPicture &ready, ReadBytes read, void *file) { ((Texture *)texture)->TakeReady(ready, read, file); }

IDirect3DDevice9 *CreateGlDevice(HWND, const D3DPRESENT_PARAMETERS &parameters)
{
	s_thread = sceKernelGetThreadId();
	return new GeDevice(parameters);
}
IDirect3DDevice9 *CreateGpuDevice(const D3DPRESENT_PARAMETERS &parameters) { return CreateNullDevice(NULL, parameters); }
bool OpenGpuWindow(SDL_Window *) { return false; }
bool SetGpuVsync(bool) { return false; }
void CloseGpuWindow() {}
