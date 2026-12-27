// port: draws the race at any time between two steps of the simulation. Not in the original, which draws only after a step of 10 ms.
#ifndef SMOOTH_H
#define SMOOTH_H

class CameraView;
class SceneNode;

extern bool g_smoothing;	// a race runs and is drawn between the steps
extern bool g_isBetweenSteps;	// such a picture is drawn that the original would not have

void StartSmoothing();
void StopSmoothing();
void SmoothNodeMoved(SceneNode *node);
void SmoothNodeGone(SceneNode *node);
void SmoothNodeJumps(SceneNode *node);				// it is put somewhere else in this step, without a way there
void SmoothViewJumps(const CameraView *view);		// the same for a cut to another camera
// After an update of the race: remembers where everything is and was before. Time that has passed, and how much of it in the race
void SmoothStep(CameraView **views, int numViews, unsigned int duration, unsigned int raceTime);
// The picture shows the moment one step ago: this part of a step has passed since the last one. Without it the picture shows the last step
void SetSmoothTime(float rest, unsigned int step);
void SetSmoothStill();
float GetSmoothDelay();		// seconds of the race
// Moves everything to that moment and back again. Between both nothing but drawing may happen
void BeginSmoothPicture();
void EndSmoothPicture();
const CameraView *GetExactView(const CameraView *view);	// the one of the simulation
void WaitForScreen();		// after a picture was shown
int GetNumTestPictures();	// FO_BETWEEN: a replay draws so many after each step, to see that they change nothing

#endif
