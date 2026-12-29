// port/game/CarBatches.cpp: on the PSP a car is drawn in a few pieces instead of all its nodes
#ifndef CARBATCHES_H
#define CARBATCHES_H
#ifdef __PSP__
class CameraView;
class Car;
struct DrawList;
// In SceneNode::m_flags. A node in a batch is not in NodeList. NODE_IS_LISTED: it would be there without the batch, and comes back when it leaves it
enum { NODE_IN_BATCH = 0x40000000, NODE_IS_LISTED = 0x20000000 };
extern unsigned int g_numDents;			// goes up when the vertices of a part change
void DrawCarBatches(const CameraView *view, DrawList *lists);
void ForgetCarBatch(Car *car);			// before it goes away
#endif
#endif
