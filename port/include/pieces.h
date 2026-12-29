#ifndef PORT_INCLUDE_PIECES_H
#define PORT_INCLUDE_PIECES_H

// port/game/Pieces.cpp: pieces that fly, bounce off the track and the cars and stay for a while (OPTION_PIECES). They read the simulation and never write
// to it, and have random numbers of their own, as the computer drivers use those of the particles of the game too.
#include "ParticleSystem.h"

class Car;
class CameraView;
struct Contact;

void PortThrowPieces(const Car *car, const Contact &contact);				// at the strongest contact of a car in this step
void PortThrowGlass(const Car *car, int window);
void PortThrowGravel(const Vector3 &position, const Vector3 &velocity, unsigned int color);		// from a wheel
void PortMovePieces(float time);
void PortMoveParticles(float time);				// those of the game, before their own step
void PortMarkParticles();						// after it
bool PortMovesParticles();
extern bool g_drawsPhysical;					// while a picture is drawn, not while the particles are counted
#ifdef __PSP__
template <class T> inline void PortPlace(const T *, float, Vector3 &) {}
#else
template <class T> inline void PortPlace(const T *particle, float back, Vector3 &position)
{
	const PhysicalPlace &place = particle->m_physical;
	if (g_drawsPhysical && place.m_markTime == particle->m_time && place.m_markX == particle->m_position.x)
		position = place.m_position + (place.m_before - place.m_position) * back;
}
#endif
Vector3 PortGetWind(const Car *car, float age);	// how far the flames on a car are blown
void PortDrawPieces(const CameraView *view, float back);					// back: the part of the last step that the picture has not reached yet

#endif
