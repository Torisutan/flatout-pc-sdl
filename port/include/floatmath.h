// The other choice beside exact.h: everything in single precision (FAST_FLOATS in CMakeLists.txt, the default for the PSP). A race does not go the way of the
// original to the bit any more, but the processor of the PSP has no doubles, and doing them in software took a good part of each step.
// "double" in the code of the game means float with this, see compat.h
#ifndef FLOATMATH_H
#define FLOATMATH_H

typedef float Extended;
inline float ToFloat(float value) { return value; }
inline float ToDouble(float value) { return value; }

#ifdef __PSP__
// The vector unit has these functions, about 22 bits of the result are right. Each thread that calls them has to have the unit (port/src/Threads.cpp)
#define VECTOR_FUNCTION(name, lines) \
	inline float name(float x) \
	{ \
		float result; \
		__asm__(".set push\n.set noreorder\nmtv %1, S700\n" lines "mfv %0, S700\n.set pop\n" : "=r"(result) : "r"(x)); \
		return result; \
	}
VECTOR_FUNCTION(PortSin, "vcst.s S701, VFPU_2_PI\nvmul.s S700, S700, S701\nvsin.s S700, S700\n")
VECTOR_FUNCTION(PortCos, "vcst.s S701, VFPU_2_PI\nvmul.s S700, S700, S701\nvcos.s S700, S700\n")
VECTOR_FUNCTION(PortAsin, "vcst.s S701, VFPU_PI_2\nvasin.s S700, S700\nvmul.s S700, S700, S701\n")
VECTOR_FUNCTION(PortExp, "vcst.s S701, VFPU_LOG2E\nvmul.s S700, S700, S701\nvexp2.s S700, S700\n")
VECTOR_FUNCTION(PortLog, "vcst.s S701, VFPU_LN2\nvlog2.s S700, S700\nvmul.s S700, S700, S701\n")
#undef VECTOR_FUNCTION
inline float PortTan(float x) { return PortSin(x) / PortCos(x); }
float PortAtan(float x);		// port/psp/FloatMath.cpp
float PortAtan2(float y, float x);
float PortPow(float x, float y);
#else
inline float PortSin(float x) { return sinf(x); }
inline float PortCos(float x) { return cosf(x); }
inline float PortTan(float x) { return tanf(x); }
inline float PortAsin(float x) { return asinf(x); }
inline float PortExp(float x) { return expf(x); }
inline float PortLog(float x) { return logf(x); }
inline float PortAtan(float x) { return atanf(x); }
inline float PortAtan2(float y, float x) { return atan2f(y, x); }
inline float PortPow(float x, float y) { return powf(x, y); }
#endif

#define SCALE_UP 1.0f
#define SCALE_DOWN 1.0f
#define NEEDS_SCALE(value) false

// To the nearest, as in exact.h
struct Rounded
{
	explicit Rounded(float value) : m_value(value) {}
	template <class T> operator T() const
	{
		if (m_value > -2147483648.0f && m_value < 2147483648.0f)
		{
#ifdef __PSP__
			float bits;
			int result;
			__asm__("cvt.w.s %0, %1" : "=f"(bits) : "f"(m_value));
			__asm__("mfc1 %0, %1" : "=r"(result) : "f"(bits));
			return (T)result;
#else
			return (T)(int)lrintf(m_value);
#endif
		}
		return m_value >= -9223372036854775808.0f && m_value < 9223372036854775808.0f ? (T)(long long)m_value : (T)(-9223372036854775807LL - 1);
	}
	float m_value;
};
#endif
