// Doubles for processors that only have floats, port/psp/Trigonometry.cpp
#ifndef FASTMATH_H
#define FASTMATH_H
double FastSin(float x);
double FastCos(float x);
double FastAtan(float x);
double FastAtan2(float y, float x);
double FastPow(float x, float y);		// remembers the last results: the camera wants the same three in every step, and one takes 20000 clocks
int FastRound(double x);				// to the nearest, for less than 2 ^ 31
float FastMultiply(double a, float b);	// rounded once

// FastMultiply(FastSin(x), factor) and so on, but most of them with 32 bits
float SinTimes(float x, float factor);
float CosTimes(float x, float factor);
float AtanTimes(float x, float factor);

// Both conversions as the hardware of others does them. The functions of the library for this take 200 clocks, and a picture of a race has 2000 of them.
// Not inline: with more code a step takes longer
float ToFloat(double value);
double ToDouble(float value);
#endif
