#ifndef PORT_INCLUDE_OCCLUSION_H
#define PORT_INCLUDE_OCCLUSION_H

// The depth of the solid things for two options.
// Darker corners and places where things touch each other (OPTION_OCCLUSION). The solid things are drawn a second time, only their depth, and what the points around a
// pixel hide of its sky takes light away.
// Smoke and dust without hard edges where they touch the ground (OPTION_EDGES): the closer they are to what is behind them, the thinner.
// The numbers for the shaders, in their order (occlusion.glsl):
struct OcclusionValues
{
	float m_volume[4];	// half of the width and the height that the view sees at a distance of 1, then depth = m_volume[2] + m_volume[3] / distance
	float m_area[4];	// set by the renderer, as m_scale
	float m_look[4];	// meters around a place, strength, distance from which it fades, 1 / the length of that
	float m_scale[4];	// pixels of the picture for one of the depth, 1 / meters over which smoke fades (not by the renderer), 1 / width and 1 / height of the picture
};

class CameraView;
class SceneRenderer;
class ViewVolume;
void PortDrawDepth(SceneRenderer *renderer, CameraView **views, int numViews);			// the lists have to be filled. They stay so
bool PortHasDepth();								// of this picture
OcclusionValues PortGetDepthValues(const ViewVolume &volume);
void PortDrawOcclusion(SceneRenderer *renderer, CameraView **views, int numViews);		// after all that is solid
void PortSetDepthView(SceneRenderer *renderer, CameraView *view, int index);			// for the particles that are drawn next, NULL: without
void PortFadeParticles(bool on);
void PortSetShining(bool on, bool fades = false);		// OPTION_LAMPS: for flames, sparks and lamps. fades: also as PortFadeParticles

#endif
