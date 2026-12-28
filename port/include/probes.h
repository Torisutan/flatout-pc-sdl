#ifndef PORT_INCLUDE_PROBES_H
#define PORT_INCLUDE_PROBES_H

#include <vector>

// How much light of the sky and of the ground gets to cars and loose things (OPTION_PROBES). In the game it is the same on the whole track, as the painted light of the track cannot shine on what moves. While a track is
// loaded, port/game/Probes.cpp collects its triangles, and port/src/LightProbes.cpp follows rays from places all over the ground through them, on all cores. What a thing gets is given to the shaders in three pixel
// constants (GetProbe in surfaces.glsl) as a part of what it would get in an open field, so nothing changes there.
enum { PROBE_CONSTANT = 8, NUM_PROBE_CONSTANTS = 3 };
const float PROBE_SCALE = 0.25f;		// constants only hold -1 to 1

struct ProbeTriangle
{
	float m_corners[3][3];
	float m_color[3];		// how much of the light it throws back
	float m_density;		// 1 stops all rays, 0 none
};
struct ProbeLight
{
	float m_sunDirection[3];	// to the sun
	float m_sun[3];				// how much more light than that of the sky it gives to what faces it
};
void PortStartProbes(std::vector<ProbeTriangle> &triangles, const ProbeLight &light);		// takes the triangles away. The work goes on in threads
void PortClearProbes();
// Rays to the sun for daylight.h, on all cores: each place has three numbers, and 1 comes back where the sun is seen
void PortStartSunRays(const std::vector<ProbeTriangle> &triangles);
void PortTraceSun(const float *direction, const std::vector<float> &places, std::vector<unsigned char> &seen);
void PortEndSunRays();
bool PortGetProbe(const float *place, float values[NUM_PROBE_CONSTANTS][4]);				// false: as in an open field, also while the threads are not done. A replay waits for them

class Scene;
class TrackObjects;
struct ModelBuffer;
struct Matrix;
void PortMakeProbes(const Scene *scene, TrackObjects *objects, const ModelBuffer *buffers, int numBuffers);
void PortCollectTriangles(TrackObjects *objects, const ModelBuffer *buffers, int numBuffers, std::vector<ProbeTriangle> &triangles);
void PortUseProbes(bool on);					// whether what is drawn next takes its light from them
void PortSetProbe(const Matrix *place);			// before something is drawn there, NULL for a place that is not known

#endif
