#ifndef PORT_INCLUDE_TEMPORAL_H
#define PORT_INCLUDE_TEMPORAL_H
#include <math.h>

// Edges and fine patterns that stay calm (OPTION_CALM). Each picture is drawn moved by a part of a pixel and mixed with those before it, which are read from where everything was then.
// A map tells that: the way of each pixel since the last picture, from the depth (occlusion.h) and the movement of the camera, and of what moves by itself from its matrix, now and before.
// The numbers for the shaders, in their order (temporal.glsl):
struct TemporalValues
{
	float m_before[16];	// for the last step the place of the picture that is made larger, set by the renderer. Else from a place in the view (-1 to 1, up is positive, and the depth) to that in the last picture, a vector times this as in Direct3D
	float m_area[4];	// set by the renderer: left, top, width and height of the view in pixels of the map, or of the picture for the last step
	float m_shift[4];	// by how much the picture is moved, as parts of the view, then the two numbers of the projection as in occlusion.h
	float m_look[4];	// 1 without a picture before, else 0. The others are set by the renderer: 1 / width and 1 / height of the picture, its pixels for one of the map
};

inline float GetCalmLevels(float sceneSize) { return -0.7f + (sceneSize < 1.0f ? logf(sceneSize) * 1.4427f : 0.0f); }	// added to the level of each texture: mixing takes the flicker away that comes with sharper ones

class CameraView;
class SceneRenderer;
float PortGetSceneSize();																// of the picture that is drawn, 1 or less
void PortBeginScene();																// before the first thing is drawn on the screen
void PortShiftPicture(CameraView **views, int numViews);								// when the volumes of the views are set
void PortTakeShiftBack(CameraView *view, int number);								// for what is drawn when the pictures are mixed
void PortDrawMotion(SceneRenderer *renderer, CameraView **views, int numViews);		// after the depth
bool PortHasMotion();																// whether the map is there for this picture
unsigned int PortGetPictureNumber();
bool PortGetLastPicture(int view, float *values);									// for ShadowValues::m_screen, false when the view has none
void PortMixPictures(SceneRenderer *renderer, CameraView **views, int numViews);	// when all is drawn but what is written on the picture

#endif
