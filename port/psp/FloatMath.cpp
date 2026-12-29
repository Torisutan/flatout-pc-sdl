// What floatmath.h needs and the vector unit does not have
#ifdef FAST_FLOATS
#include <math.h>
#include <cstring>

// The tangent of the angle, 0 to 1. The error is below 2e-7
static inline float AtanSeries(float x)
{
	const float z = x * x;
	return x + x * z * (-0.3333314528f + z * (0.1999355085f + z * (-0.1420889944f + z * (0.1065626393f + z * (-0.0752896400f + z * (0.0429096138f + z * (-0.0161657367f + z * 0.0028662257f)))))));
}

float PortAtan2(float y, float x)
{
	const float a = fabsf(x), b = fabsf(y);
	if (a == 0.0f && b == 0.0f)
		return signbit(x) ? copysignf(3.14159265f, y) : y;
	float angle = b > a ? 1.57079633f - AtanSeries(a / b) : AtanSeries(b / a);
	if (x < 0.0f)
		angle = 3.14159265f - angle;
	return copysignf(angle, y);
}

float PortAtan(float x)
{
	const float a = fabsf(x);
	return copysignf(a > 1.0f ? 1.57079633f - AtanSeries(1.0f / a) : AtanSeries(a), x);
}

float PortPow(float x, float y)
{
	if (y == 0.0f || x == 1.0f)
		return 1.0f;
	if (!(x > 0.0f))
		return x == 0.0f && y > 0.0f ? 0.0f : powf(x, y);
	float result;
	__asm__("mtv %1, S700\n" "mtv %2, S701\n" "vlog2.s S700, S700\n" "vmul.s S700, S700, S701\n" "vexp2.s S700, S700\n" "mfv %0, S700\n" : "=r"(result) : "r"(x), "r"(y));
	return result;
}
#endif
