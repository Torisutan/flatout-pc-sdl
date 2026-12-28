#ifndef TRACKLAMPS_H
#define TRACKLAMPS_H

// The lamps of the stadiums and streets shine when a race takes place at dusk or dawn (OPTION_DAYLIGHT, needs OPTION_LAMPS). The game has their posts, but no light for them: the glass is found by the part of the
// texture that is on it. Who knocks one over puts it out.
#include <vector>

struct PathLamp;
struct PathGlow;
class CameraView;
class TrackObjects;
struct Vector3;
struct LampValues;
struct ModelBuffer;
void PortFindTrackLamps(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers);	// while a track is loaded
void PortClearTrackLamps();		// before the track is deleted
void PortTakeAllTrackLamps(std::vector<PathLamp> &lamps);	// each glass by itself
void PortTakeTrackGlows(std::vector<PathGlow> &glows);
int PortTakeTrackLamps(const Vector3 &eye, LampValues *lamps);	// the nearest ones, how many
void PortDrawTrackLamps(const CameraView *view);				// their glare

#endif
