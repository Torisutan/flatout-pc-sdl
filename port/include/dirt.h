#ifndef PORT_INCLUDE_DIRT_H
#define PORT_INCLUDE_DIRT_H

// Dirt and snow that stick to the cars during a race (OPTION_DIRT), only seen, never felt. Dirt.cpp counts how far the wheels roll over which ground, in the fixed steps of the race, and gives the shaders three pixel
// constants for what belongs to a car (GetDirt in surfaces.glsl). The game does not use these for cars: DIRT_CONSTANT up, + 1 forward, both with how far the middle of the bottom is from the origin of the world in that
// direction, + 2 the amounts of mud and snow, how much of the mud is sand, then the same distance to the side. A wheel has its own axes and its middle instead, as the mud turns with it, and there the third is
// -1 - sand, halved
enum { DIRT_CONSTANT = 3 };
typedef float DirtValues[3][4];
const float DIRT_SCALE = 1.0f / 4096.0f;		// for the distances, as constants only hold -1 to 1

struct Matrix;
class Car;
class Material;
void PortCleanCars();								// at the start of a race
void PortDirtyCar(const Car *car);					// in each step
void PortWashCar(const Car *car, float share);		// a wheel is in water in this step, 1 where it is deep
void PortFindDirtyCars();							// once for a picture
void PortUseDirt(bool on);							// whether what is drawn next can have dirt
void PortSetDirt(const Material *material);			// before something is drawn with it
void PortSetDirtPlace(const Matrix *place);			// then for each thing, where it is
bool PortGetDirt(const Material *material, const Matrix *thing, DirtValues &values);		// for path tracing: the same three constants, false when it belongs to no car or that is clean

#endif
