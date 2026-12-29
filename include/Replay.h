// Recording and playback of a car: controls and movement, ten frames per second.
// File name: inferred (functions 0x433b00..0x434a29 share these buffers).
#ifndef REPLAY_H
#define REPLAY_H

#include <stdlib.h>
#include "Memory.h"
#include "Network.h"
#include "Ragdoll.h"
#ifdef __PSP__
#include "tempfile.h"		// port
#endif

class Car;

// name: inferred - what a recorder does, 0x433d70 stores a frame every 100 ms or moves the car along the stored ones
enum RecorderState
{
	RECORDER_OFF,
	RECORDER_RECORD,
	RECORDER_PLAY
};

#pragma pack(push, 1)
// name: inferred - movement of a car and its parts at one time, 0x433fd0 uses it with a step of 235 bytes
struct MotionFrame
{
	int m_time;				// +0x00
	unsigned char m_rotations[MAX_RAGDOLL_BODIES][5];	// +0x04, a PackedDirection and 16 bits for w
	unsigned char m_positions[MAX_RAGDOLL_BODIES][6];	// +0x3B, 17, 14 and 17 bits
	unsigned char m_speeds[MAX_RAGDOLL_BODIES][5];	// +0x7D, 14, 12 and 14 bits
	unsigned char m_angularSpeeds[MAX_RAGDOLL_BODIES][5];	// +0xB4, 14, 12 and 14 bits
};
#pragma pack(pop)

#ifdef __PSP__
// port: the frames of one car are in GetDataFile, two blocks of them in memory
template <class T, int BLOCK> class FrameFile
{
public:
	explicit FrameFile(int numFrames);
	~FrameFile();
	T *Get(int index);	// NULL when it cannot be read. Only valid until two others are asked for
	void SetChanged(int index)
	{
		const int slot = index / BLOCK & 1;
		m_isChanged[slot] = true;
		if (index % BLOCK == BLOCK - 1)		// full: written while the other one is in use
			StartWrite(slot);
	}

	// The blocks of several cars for the same time lie beside each other, and the file has its whole length before the race
	static void ReservePlaces(FrameFile *const *files, int numFiles);

private:
	void StartWrite(int slot);

	enum { EMPTY = 1 };			// with a place that was reserved, nothing is there yet
	T m_blocks[2][BLOCK];
	FileWrite m_writes[2];
	int m_loaded[2];			// number of the block, -1 for none
	bool m_isChanged[2];
	unsigned int *m_places;		// in the file
	int m_numBlocks;
};
typedef FrameFile<CarState, 32> ControlFrames;
typedef FrameFile<MotionFrame, 16> MotionFrames;
#endif

// name: inferred - frames of one car, recorded (mode 1) or played back
class ControlTrack
{
public:
	ControlTrack()
	{
		m_maxFrames = 0;
		m_numFrames = 0;
		m_frames = NULL;
		m_last = NULL;
		m_current = NULL;
		m_time = 0;
		m_mode = RECORDER_OFF;
#ifdef __PSP__
		m_index = -1;
		m_lastIndex = -1;
		m_lastTime = 0;
#endif
	}
	void Allocate();	// 0x00433d20
	void Update(Car *car, int time);	// 0x00433d70

	// name: inferred - inlined in 0x428e30
	void Start(int mode)
	{
		if (mode == RECORDER_RECORD)
		{
			m_current = NULL;
			m_last = NULL;
			m_numFrames = 0;
			m_time = 0;
#ifdef __PSP__
			m_lastIndex = -1;
#endif
		}
		m_current = m_frames;
#ifdef __PSP__
		m_index = m_frames ? 0 : -1;
#endif
		m_mode = mode;
		m_numFrames = 0;
	}
	void Stop() { m_mode = RECORDER_OFF; }

	int m_maxFrames;			// +0x00
	int m_numFrames;			// +0x04
#ifdef __PSP__
	ControlFrames *m_frames;	// port: with numbers instead of the pointers
	ControlFrames *m_last;		// not used
	ControlFrames *m_current;	// not used
	int m_index, m_lastIndex;	// -1: NULL
	int m_lastTime;				// of the frame before
#else
	CarState *m_frames;		// +0x08
	CarState *m_last;		// +0x0C
	CarState *m_current;	// +0x10
#endif
	int m_time;					// +0x14
	int m_mode;					// +0x18, a RecorderState

	static int s_firstBuffer;		// 0x006bff84
	static int s_maxFrames;			// 0x006bff88
	static int s_usedBuffers;		// 0x006bff8c
#ifdef __PSP__
	static PointerList<ControlFrames *> s_buffers;
#else
	static PointerList<CarState *> s_buffers;	// 0x006c0208
#endif
};

// name: inferred - same for the movement
class MotionTrack
{
public:
	MotionTrack()
	{
		m_maxFrames = 0;
		m_numFrames = 0;
		m_frames = NULL;
		m_last = NULL;
		m_current = NULL;
		m_time = 0;
		m_mode = RECORDER_OFF;
#ifdef __PSP__
		m_index = -1;
		m_lastIndex = -1;
		m_lastTime = 0;
#endif
	}
	void Allocate();	// 0x00433f80
	void Update(Ragdoll *ragdoll, int time);	// 0x00433fd0

	// name: inferred - inlined in 0x428e30
	void Start(int mode)
	{
		if (mode == RECORDER_RECORD)
		{
			m_current = NULL;
			m_last = NULL;
			m_numFrames = 0;
			m_time = 0;
#ifdef __PSP__
			m_lastIndex = -1;
#endif
		}
		m_current = m_frames;
#ifdef __PSP__
		m_index = m_frames ? 0 : -1;
#endif
		m_mode = mode;
		m_numFrames = 0;
	}
	void Stop() { m_mode = RECORDER_OFF; }

	int m_maxFrames;			// +0x00
	int m_numFrames;			// +0x04
#ifdef __PSP__
	MotionFrames *m_frames;		// port: as in ControlTrack
	MotionFrames *m_last;
	MotionFrames *m_current;
	int m_index, m_lastIndex, m_lastTime;
#else
	MotionFrame *m_frames;		// +0x08
	MotionFrame *m_last;		// +0x0C
	MotionFrame *m_current;		// +0x10
#endif
	int m_time;					// +0x14
	int m_mode;					// +0x18, a RecorderState

	static int s_firstBuffer;		// 0x006bff90
	static int s_maxFrames;			// 0x006bff94
	static int s_usedBuffers;		// 0x006bff98
#ifdef __PSP__
	static PointerList<MotionFrames *> s_buffers;
#else
	static PointerList<MotionFrame *> s_buffers;	// 0x006c0214
#endif
};

void AllocateReplayBuffers(int numControlBuffers, int controlSeconds, int numMotionBuffers, int motionSeconds);	// 0x00433b00
void FreeReplayBuffers();	// 0x00433c90

// name: inferred - releases the buffers from the given one on and empties the list, expanded twice in 0x433c90: once for each of the two lists,
// with the same instructions and the index in the register of a parameter
template <class T> inline void FreeBuffers(PointerList<T> &buffers, int first)
{
	int count = buffers.GetCount();
	for (; first < count; first++)
		free(buffers[first]);
	buffers.Clear();
}

#endif
