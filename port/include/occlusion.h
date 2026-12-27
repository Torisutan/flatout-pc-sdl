#ifndef PORT_INCLUDE_OCCLUSION_H
#define PORT_INCLUDE_OCCLUSION_H

// Darker corners and places where things touch each other (OPTION_OCCLUSION). The solid things are drawn a second time, only their depth, and what the points around a
// pixel hide of its sky takes light away. The numbers for the shaders, in their order (occlusion.glsl):
struct OcclusionValues
{
	float m_volume[4];	// half of the width and the height that the view sees at a distance of 1, then depth = m_volume[2] + m_volume[3] / distance
	float m_area[4];	// set by the renderer, as m_scale
	float m_look[4];	// meters around a place, strength, distance from which it fades, 1 / the length of that
	float m_scale[4];
};

class CameraView;
class SceneRenderer;
void PortDrawDepth(SceneRenderer *renderer, CameraView **views, int numViews);			// the lists have to be filled. They stay so
void PortDrawOcclusion(SceneRenderer *renderer, CameraView **views, int numViews);		// after all that is solid

#endif
