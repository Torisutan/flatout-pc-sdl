// port/game/StillObjects.cpp: on the PSP the things of the track that stand still are drawn together
#ifndef STILLOBJECTS_H
#define STILLOBJECTS_H
#ifdef __PSP__
class CameraView;
class Model;
class TrackModel;
class TrackObjects;
struct DrawList;
void BeginStillObjects(const CameraView *view, DrawList *lists);		// before the nodes of a picture
bool DrawStillObject(TrackModel *node, const CameraView *view, DrawList *lists);		// false: the node has to draw itself
void ListStillObjects(TrackObjects *objects);
void ForgetStillObjects();		// before the nodes go away
#endif
#endif
