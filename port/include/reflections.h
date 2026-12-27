#ifndef PORT_INCLUDE_REFLECTIONS_H
#define PORT_INCLUDE_REFLECTIONS_H

class Scene;
class SceneRenderer;
class CameraView;
class Car;
// What is really around the cars in their paint and windows, instead of the picture of a landscape that each track has (OPTION_REFLECTIONS)
void PortDrawReflections(SceneRenderer *renderer, CameraView **views, Car **cars, int numViews);	// between SaveRenderTarget and RestoreRenderTarget. cars: that the views follow, NULL without
struct IDirect3DBaseTexture9;
IDirect3DBaseTexture9 *PortGetSurroundings(int view);		// the cube, NULL without
void PortFreeReflections(Scene *scene);		// the cars of the scene are gone already

#endif
