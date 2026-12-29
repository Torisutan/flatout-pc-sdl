// File name: inferred (functions 0x433b00..0x434a29 in address order).
#include <stdlib.h>
#include "Car.h"
#include "FloatToInt.h"
#include "PackedVector.h"
#include "Replay.h"
#include "VectorTools.h"
#ifdef __PSP__
#include "tempfile.h"
#endif

int ControlTrack::s_firstBuffer;
int ControlTrack::s_maxFrames;
int ControlTrack::s_usedBuffers;
#ifdef __PSP__
PointerList<ControlFrames *> ControlTrack::s_buffers(8);
#else
PointerList<CarState *> ControlTrack::s_buffers(8);
#endif
int MotionTrack::s_firstBuffer;
int MotionTrack::s_maxFrames;
int MotionTrack::s_usedBuffers;
#ifdef __PSP__
PointerList<MotionFrames *> MotionTrack::s_buffers(8);
#else
PointerList<MotionFrame *> MotionTrack::s_buffers(8);
#endif

#ifdef __PSP__	// port
template <class T, int BLOCK> FrameFile<T, BLOCK>::FrameFile(int numFrames)
{
	m_numBlocks = (numFrames + BLOCK - 1) / BLOCK;
	m_places = new unsigned int[m_numBlocks];
	for (int i = 0; i < m_numBlocks; i++)
		m_places[i] = TempFile::NOWHERE;
	m_loaded[0] = m_loaded[1] = -1;
	m_isChanged[0] = m_isChanged[1] = false;
}
template <class T, int BLOCK> FrameFile<T, BLOCK>::~FrameFile()
{
	m_writes[0].Finish();
	m_writes[1].Finish();
	for (int i = 0; i < m_numBlocks; i++)
		if (m_places[i] != TempFile::NOWHERE)
			GetDataFile().Remove(m_places[i] & ~EMPTY, sizeof(m_blocks[0]));
	delete[] m_places;
}
template <class T, int BLOCK> void FrameFile<T, BLOCK>::ReservePlaces(FrameFile *const *files, int numFiles)
{
	if (numFiles <= 0)
		return;
	const unsigned int size = (sizeof(files[0]->m_blocks[0]) + 63) & ~63;
	const int numBlocks = files[0]->m_numBlocks;
	const unsigned int start = GetDataFile().ReserveWritten(size * numBlocks * numFiles);
	if (start == TempFile::NOWHERE)
		return;		// each block gets its place when it is written
	for (int i = 0; i < numBlocks; i++)
		for (int j = 0; j < numFiles; j++)
			files[j]->m_places[i] = (start + (i * numFiles + j) * size) | EMPTY;
}
template <class T, int BLOCK> void FrameFile<T, BLOCK>::StartWrite(int slot)
{
	m_writes[slot].Finish();
	unsigned int &place = m_places[m_loaded[slot]];
	if (place == TempFile::NOWHERE)
		place = GetDataFile().Reserve(sizeof(m_blocks[slot]));
	if (place == TempFile::NOWHERE)
		return;
	place &= ~EMPTY;
	GetDataFile().WriteLater(m_writes[slot], place, m_blocks[slot], sizeof(m_blocks[slot]));
	m_isChanged[slot] = false;
}
template <class T, int BLOCK> T *FrameFile<T, BLOCK>::Get(int index)
{
	int number = index / BLOCK, slot = number & 1;
	if (!m_writes[slot].Finish())
		return NULL;
	if (m_loaded[slot] != number)
	{
		if (m_isChanged[slot])
		{
			StartWrite(slot);
			if (m_isChanged[slot] || !m_writes[slot].Finish())
				return NULL;
		}
		m_loaded[slot] = number;
		if (m_places[number] != TempFile::NOWHERE && !(m_places[number] & EMPTY) && !GetDataFile().Read(m_places[number], m_blocks[slot], sizeof(m_blocks[slot])))
		{
			m_loaded[slot] = -1;
			return NULL;
		}
	}
	return &m_blocks[slot][index % BLOCK];
}
#endif

// FUNCTION: FLATOUT 0x00433b00
// name: inferred - ten frames per second for every buffer, adds the buffers that are missing
void AllocateReplayBuffers(int numControlBuffers, int controlSeconds, int numMotionBuffers, int motionSeconds)
{
	int i;
	int controlFrames = controlSeconds * 10;
	ControlTrack::s_maxFrames = controlFrames;
	ControlTrack::s_usedBuffers = 0;
	int motionFrames = motionSeconds * 10;
	MotionTrack::s_maxFrames = motionFrames;
	MotionTrack::s_usedBuffers = 0;
#ifdef __PSP__
	const int oldControl = ControlTrack::s_buffers.GetCount(), oldMotion = MotionTrack::s_buffers.GetCount();
#endif
	for (i = ControlTrack::s_buffers.GetCount(); i < numControlBuffers; i++)
#ifdef __PSP__
		ControlTrack::s_buffers.Add(new ControlFrames(controlFrames));	// port
#else
		ControlTrack::s_buffers.Add((CarState *)malloc(controlFrames * sizeof(CarState)));
#endif
	for (i = MotionTrack::s_buffers.GetCount(); i < numMotionBuffers; i++)
#ifdef __PSP__
		MotionTrack::s_buffers.Add(new MotionFrames(motionFrames));	// port
#else
		MotionTrack::s_buffers.Add((MotionFrame *)malloc(motionFrames * sizeof(MotionFrame)));
#endif
#ifdef __PSP__
	if (ControlTrack::s_buffers.GetCount() > oldControl)
		ControlFrames::ReservePlaces(&ControlTrack::s_buffers[oldControl], ControlTrack::s_buffers.GetCount() - oldControl);
	if (MotionTrack::s_buffers.GetCount() > oldMotion)
		MotionFrames::ReservePlaces(&MotionTrack::s_buffers[oldMotion], MotionTrack::s_buffers.GetCount() - oldMotion);
#endif
}

// FUNCTION: FLATOUT 0x00433c90
// name: inferred - releases all buffers and empties both lists
void FreeReplayBuffers()
{
#ifdef __PSP__	// port
	for (int i = ControlTrack::s_firstBuffer; i < ControlTrack::s_buffers.GetCount(); i++)
		delete ControlTrack::s_buffers[i];
	ControlTrack::s_buffers.Clear();
	for (int i = MotionTrack::s_firstBuffer; i < MotionTrack::s_buffers.GetCount(); i++)
		delete MotionTrack::s_buffers[i];
	MotionTrack::s_buffers.Clear();
#else
	FreeBuffers(ControlTrack::s_buffers, ControlTrack::s_firstBuffer);
	FreeBuffers(MotionTrack::s_buffers, MotionTrack::s_firstBuffer);
#endif
}

// FUNCTION: FLATOUT 0x00433d20
// name: inferred - takes the next free buffer when the track has none
void ControlTrack::Allocate()
{
	if (!m_frames && s_usedBuffers < s_buffers.GetCount())
	{
		m_frames = s_buffers[s_usedBuffers++];
		m_current = m_frames;
		m_maxFrames = s_maxFrames;
		m_numFrames = 0;
	}
}

#ifdef __PSP__	// port: the frames are in a file
// As the original below, with the number of a frame instead of its address
void ControlTrack::Update(Car *car, int time)
{
	if (m_mode == RECORDER_OFF || time < 0)
		return;
	if (m_mode == RECORDER_RECORD)
	{
		if (!m_frames)
		{
			Allocate();
			m_numFrames = 0;
		}
		if (!m_frames || m_numFrames >= m_maxFrames)
			return;
		int lastTime = m_numFrames ? m_lastTime : time - 100;
		if (time - lastTime < 100 && !car->m_unk1E34)
			return;
		CarState *frame = m_frames->Get(m_numFrames);
		if (!frame)
		{
			m_maxFrames = m_numFrames;		// the file is full
			return;
		}
		car->WriteState(frame);
		frame->m_time = time;
		m_frames->SetChanged(m_numFrames);
		m_lastTime = time;
		m_lastIndex = m_numFrames++;
		m_time = time;
	}
	else
	{
		if (!m_frames)
			return;
		if (m_index < 0)
			m_index = 0;
		CarState *next = NULL;
		while (m_index + 1 <= m_lastIndex && (next = m_frames->Get(m_index + 1)) && next->m_time <= time)
		{
			m_index++;
			next = NULL;
		}
		CarState *frame = m_frames->Get(m_index);	// in the other block, when the next one is in a new one
		if (!frame)
			return;
		if (frame->m_isInWorld)
		{
			car->Unk42c400(true);
			if (frame->m_time == time)
				car->ReadState(frame);
			else if (next)
			{
				float part = (float)(time - frame->m_time) / (next->m_time - frame->m_time);
				float steering = frame->m_steering * (1.0f / 127.0f);
				float throttle = UnpackUnit(frame->m_throttle);
				car->m_throttle = (UnpackUnit(next->m_throttle) - throttle) * part + throttle;
				float brake = UnpackUnit(frame->m_brake);
				car->SetBrake((UnpackUnit(next->m_brake) - brake) * part + brake);
				float value = UnpackUnit(frame->m_unk6);
				car->m_unk12B4 = (UnpackUnit(next->m_unk6) - value) * part + value;
				car->m_steering = (next->m_steering * (1.0f / 127.0f) - steering) * part + steering;
			}
			else
				m_index = -1;
		}
		else
			car->Unk42c400(false);
	}
}
#else
// FUNCTION: FLATOUT 0x00433d70
// name: inferred - records the controls of the car every tenth of a second or gives it the recorded ones
void ControlTrack::Update(Car *car, int time)
{
	if (m_mode == RECORDER_OFF || time < 0)
		return;
	if (m_mode == RECORDER_RECORD)
	{
		if (!m_frames)
		{
			Allocate();
			m_current = m_frames;
			m_numFrames = 0;
		}
		int numFrames = m_numFrames;
		if (numFrames >= m_maxFrames)
			return;
		int lastTime = time - 100;
		CarState *frame = m_current;
		if (frame != m_frames)
			lastTime = frame[-1].m_time;
		if (time - lastTime < 100 && !car->m_unk1E34)
			return;
		car->WriteState(frame);
		frame->m_time = time;
		m_last = frame;
		m_current = frame + 1;
		m_numFrames = numFrames + 1;
		m_time = time;
	}
	else
	{
		if (!m_current)
		{
			m_current = m_frames;
			if (!m_current)
				return;
		}
		CarState *next = m_current + 1;
		while (next <= m_last && next->m_time <= time)
		{
			m_current = next;
			next++;
		}
		if (next > m_last)
			next = NULL;
		CarState *frame = m_current;
		if (frame->m_isInWorld)
		{
			car->Unk42c400(true);
			if (frame->m_time == time)
				car->ReadState(frame);
			else if (next)
			{
				float part = (float)(time - frame->m_time) / (next->m_time - frame->m_time);
				float steering = frame->m_steering * (1.0f / 127.0f);
				float throttle = UnpackUnit(frame->m_throttle);
				car->m_throttle = (UnpackUnit(next->m_throttle) - throttle) * part + throttle;
				float brake = UnpackUnit(frame->m_brake);
				car->SetBrake((UnpackUnit(next->m_brake) - brake) * part + brake);
				float value = UnpackUnit(frame->m_unk6);
				car->m_unk12B4 = (UnpackUnit(next->m_unk6) - value) * part + value;
				car->m_steering = (next->m_steering * (1.0f / 127.0f) - steering) * part + steering;
			}
			else
				m_current = NULL;
		}
		else
			car->Unk42c400(false);
	}
}
#endif

// FUNCTION: FLATOUT 0x00433f80
// name: inferred - takes the next free buffer when the track has none
void MotionTrack::Allocate()
{
	if (!m_frames && s_usedBuffers < s_buffers.GetCount())
	{
		m_frames = s_buffers[s_usedBuffers++];
		m_current = m_frames;
		m_maxFrames = s_maxFrames;
		m_numFrames = 0;
	}
}

// FUNCTION: FLATOUT 0x00433fd0
// name: inferred - records the bodies of the driver every tenth of a second or puts them where they were recorded
void MotionTrack::Update(Ragdoll *ragdoll, int time)
{
	if (m_mode == RECORDER_OFF || time < 0)
		return;
	if (m_mode == RECORDER_RECORD)
	{
		if (!m_frames)
		{
			Allocate();
			m_current = m_frames;
			m_numFrames = 0;
		}
		if (!ragdoll->m_isSimulated || m_numFrames >= m_maxFrames)
			return;
		int lastTime = time - 100;
#ifdef __PSP__	// port: with the number of a frame, see ControlTrack::Update
		if (!m_frames)
			return;
		if (m_numFrames)
			lastTime = m_lastTime;
#else
		MotionFrame *frame = m_current;
		if (frame != m_frames)
			lastTime = frame[-1].m_time;
#endif
		if (time - lastTime < 100)
			return;
#ifdef __PSP__
		MotionFrame *frame = m_frames->Get(m_numFrames);
		if (!frame)
		{
			m_maxFrames = m_numFrames;
			return;
		}
#endif
		int numBodies = ragdoll->m_numBodies;
		RigidBody *body = ragdoll->m_bodies;
		for (int i = 0; i < numBodies; i++, body++)
		{
			unsigned char *bytes = frame->m_rotations[i];
			Vector3 axis(body->m_rotation.x, body->m_rotation.y, body->m_rotation.z);
			float length = axis.Length();
			axis *= 1.0f / length;
			((PackedDirection *)bytes)->Pack(axis);
			SET_BITS(bytes, 24, 16, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_rotation.w, -1.0f, 1.0f) * 65535.0f, 65535.0f))
			SET_BITS(frame->m_positions[i], 0, 17, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_matrix.m[3][0], -500.0f, 500.0f) * 131071.0f, 131071.0f))
			SET_BITS(frame->m_positions[i], 17, 14, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_matrix.m[3][1], -50.0f, 150.0f) * 16383.0f, 16383.0f))
			SET_BITS(frame->m_positions[i], 31, 17, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_matrix.m[3][2], -500.0f, 500.0f) * 131071.0f, 131071.0f))
			SET_BITS(frame->m_speeds[i], 0, 14, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_speed.x, -100.0f, 100.0f) * 16383.0f, 16383.0f))
			SET_BITS(frame->m_speeds[i], 14, 12, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_speed.y, -100.0f, 100.0f) * 4095.0f, 4095.0f))
			SET_BITS(frame->m_speeds[i], 26, 14, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_speed.z, -100.0f, 100.0f) * 16383.0f, 16383.0f))
			SET_BITS(frame->m_angularSpeeds[i], 0, 14, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_unk120.x, -20.0f, 20.0f) * 16383.0f, 16383.0f))
			SET_BITS(frame->m_angularSpeeds[i], 14, 12, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_unk120.y, -20.0f, 20.0f) * 4095.0f, 4095.0f))
			SET_BITS(frame->m_angularSpeeds[i], 26, 14, LIMIT_TO_BITS(RANGE_TO_UNIT(body->m_unk120.z, -20.0f, 20.0f) * 16383.0f, 16383.0f))
		}
#ifdef __PSP__
		frame->m_time = time;
		m_frames->SetChanged(m_numFrames);
		m_lastTime = time;
		m_lastIndex = m_numFrames;
#else
		m_current->m_time = time;
		m_last = m_current;
		m_current++;
#endif
		m_time = time;
		m_numFrames++;
	}
	else
	{
#ifdef __PSP__
		if (!m_frames)
			return;
		if (m_index < 0)
			m_index = 0;
		MotionFrame *next = NULL;
		while (m_index + 1 <= m_lastIndex && (next = m_frames->Get(m_index + 1)) && next->m_time <= time)
		{
			m_index++;
			next = NULL;
		}
		MotionFrame *frame = m_frames->Get(m_index);
		if (!frame)
			return;
#else
		if (!m_current)
		{
			m_current = m_frames;
			if (!m_current)
				return;
		}
		MotionFrame *next = m_current + 1;
		while (next <= m_last && next->m_time <= time)
		{
			m_current = next;
			next++;
		}
		if (next > m_last)
			next = NULL;
		MotionFrame *frame = m_current;
#endif
		if (frame->m_time == time)
		{
			int numBodies = ragdoll->m_numBodies;
			RigidBody *body = ragdoll->m_bodies;
			for (int i = 0; i < numBodies; i++, body++)
			{
				Quaternion rotation;
				Vector3 axis;
				((const PackedDirection *)frame->m_rotations[i])->Unpack(axis);
				float w = BitsToUnit<16>(GetBits<24, 16>(frame->m_rotations[i]));
				w = w * 2.0f - 1.0f;
				float scale = sqrtf(1.0f - w * w);
				rotation.x = axis.x * scale;
				rotation.y = axis.y * scale;
				rotation.z = axis.z * scale;
				rotation.w = w;
				body->SetRotation(rotation);
				Vector3 position;
				position.z = BitsToUnit<17>(GetBits<31, 17>(frame->m_positions[i]));
				position.y = BitsToUnit<14>(GetBits<17, 14>(frame->m_positions[i]));
				position.x = BitsToUnit<17>(GetBits<0, 17>(frame->m_positions[i]));
				position.x = UnitToRange(position.x, -500.0f, 500.0f);
				position.y = UnitToRange(position.y, -50.0f, 150.0f);
				position.z = UnitToRange(position.z, -500.0f, 500.0f);
				body->SetPosition(position);
				Vector3 speed;
				speed.z = BitsToUnit<14>(GetBits<26, 14>(frame->m_speeds[i]));
				speed.y = BitsToUnit<12>(GetBits<14, 12>(frame->m_speeds[i]));
				speed.x = BitsToUnit<14>(GetBits<0, 14>(frame->m_speeds[i]));
				speed.x = UnitToRange(speed.x, -100.0f, 100.0f);
				speed.y = UnitToRange(speed.y, -100.0f, 100.0f);
				speed.z = UnitToRange(speed.z, -100.0f, 100.0f);
				body->m_speed = speed;
				Vector3 angularSpeed;
				angularSpeed.z = BitsToUnit<14>(GetBits<26, 14>(frame->m_angularSpeeds[i]));
				angularSpeed.y = BitsToUnit<12>(GetBits<14, 12>(frame->m_angularSpeeds[i]));
				angularSpeed.x = BitsToUnit<14>(GetBits<0, 14>(frame->m_angularSpeeds[i]));
				angularSpeed.x = UnitToRange(angularSpeed.x, -20.0f, 20.0f);
				angularSpeed.y = UnitToRange(angularSpeed.y, -20.0f, 20.0f);
				angularSpeed.z = UnitToRange(angularSpeed.z, -20.0f, 20.0f);
				body->m_unk120 = angularSpeed;
			}
		}
#ifdef __PSP__
		else if (!next)
			m_index = -1;
#else
		else if (!next)
			m_current = NULL;
#endif
	}
}
