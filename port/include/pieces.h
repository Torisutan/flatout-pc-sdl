#ifndef PORT_INCLUDE_PIECES_H
#define PORT_INCLUDE_PIECES_H

// port/game/Pieces.cpp: pieces that fly, bounce off the track and the cars and stay for a while (OPTION_PIECES). They read the simulation and never write
// to it, and have random numbers of their own, as the computer drivers use those of the particles of the game too.
class Car;
class CameraView;
struct Contact;
struct Vector3;

void PortThrowPieces(const Car *car, const Contact &contact);				// at the strongest contact of a car in this step
void PortThrowGlass(const Car *car, int window);
void PortThrowGravel(const Vector3 &position, const Vector3 &velocity, unsigned int color);		// from a wheel
void PortMovePieces(float time);
void PortDrawPieces(const CameraView *view, float back);					// back: the part of the last step that the picture has not reached yet

#endif
