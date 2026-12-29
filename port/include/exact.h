// The trigonometric functions as the x87 of the original calculates them. It rounds the result of + - * / and sqrt to single precision, but not that
// of sin, cos, atan and the like. When the next operation takes such a result out of the register, it calculates with all its bits:
// cos(x) * y is rounded once, not twice. When the result goes to memory first (a float in the source), it is rounded there.
#ifndef EXACT_H
#define EXACT_H
#include <math.h>
#ifdef FAST_FLOATS
#include "floatmath.h"
#else
#ifdef __PSP__
#include "fastmath.h"
#else
inline float ToFloat(double value) { return (float)value; }
inline double ToDouble(float value) { return value; }
#endif

struct Extended
{
	Extended() {}
	explicit Extended(double value) : m_value(value) {}
	operator float() const { return ToFloat(m_value); }
	Extended operator-() const { return Extended(-m_value); }
	double m_value;
};

// One rounding for each operation. Products of 53 and 24 bits are rounded to 53 bits first, this changes about one result in 2^29
#define EXTENDED_OPERATOR(op) \
	inline float operator op(const Extended &a, const Extended &b) { return ToFloat(a.m_value op b.m_value); } \
	inline float operator op(const Extended &a, double b) { return ToFloat(a.m_value op b); } \
	inline float operator op(double a, const Extended &b) { return ToFloat(a op b.m_value); } \
	inline float operator op(const Extended &a, int b) { return ToFloat(a.m_value op (double)b); } \
	inline float operator op(int a, const Extended &b) { return ToFloat((double)a op b.m_value); }
EXTENDED_OPERATOR(+)
EXTENDED_OPERATOR(-)
EXTENDED_OPERATOR(*)
EXTENDED_OPERATOR(/)
#undef EXTENDED_OPERATOR
#define EXTENDED_OPERATOR(op) \
	inline float operator op(const Extended &a, float b) { return ToFloat(a.m_value op ToDouble(b)); } \
	inline float operator op(float a, const Extended &b) { return ToFloat(ToDouble(a) op b.m_value); }
EXTENDED_OPERATOR(+)
EXTENDED_OPERATOR(-)
EXTENDED_OPERATOR(/)
#ifdef __PSP__
inline float operator*(const Extended &a, float b) { return FastMultiply(a.m_value, b); }
inline float operator*(float a, const Extended &b) { return FastMultiply(b.m_value, a); }
#else
EXTENDED_OPERATOR(*)
#endif
#undef EXTENDED_OPERATOR

inline Extended PortSin(double x) { return Extended(sin(x)); }
inline Extended PortCos(double x) { return Extended(cos(x)); }
#ifdef __PSP__
// Mostly the result becomes a float at once or is multiplied by one, and that has a shorter way with the same result, see fastmath.h
template <double (*FUNCTION)(float), float (*TIMES)(float, float)> struct Later
{
	explicit Later(float x) : m_x(x) {}
	operator float() const { return TIMES(m_x, 1.0f); }
	Extended Get() const { return Extended(FUNCTION(m_x)); }
	operator Extended() const { return Get(); }
	Extended operator-() const { return -Get(); }
	friend float operator*(const Later &a, float b) { return TIMES(a.m_x, b); }
	friend float operator*(float a, const Later &b) { return TIMES(b.m_x, a); }
#define LATER_OPERATOR(op, type) \
	friend float operator op(const Later &a, type b) { return a.Get() op b; } \
	friend float operator op(type a, const Later &b) { return a op b.Get(); }
#define LATER_OPERATORS(type) LATER_OPERATOR(+, type) LATER_OPERATOR(-, type) LATER_OPERATOR(/, type)
	LATER_OPERATORS(float) LATER_OPERATORS(double) LATER_OPERATORS(int) LATER_OPERATORS(const Extended &)
	LATER_OPERATOR(*, double) LATER_OPERATOR(*, int) LATER_OPERATOR(*, const Extended &)
#undef LATER_OPERATORS
#undef LATER_OPERATOR
	float m_x;
};
#define LATER_OPERATOR(op) \
	template <double (*F)(float), float (*T)(float, float), double (*G)(float), float (*U)(float, float)> \
	inline float operator op(const Later<F, T> &a, const Later<G, U> &b) { return a.Get() op b.Get(); }
LATER_OPERATOR(+)
LATER_OPERATOR(-)
LATER_OPERATOR(*)
LATER_OPERATOR(/)
#undef LATER_OPERATOR
typedef Later<FastSin, SinTimes> LaterSin;
typedef Later<FastCos, CosTimes> LaterCos;
typedef Later<FastAtan, AtanTimes> LaterAtan;
inline LaterSin PortSin(float x) { return LaterSin(x); }
inline LaterCos PortCos(float x) { return LaterCos(x); }
inline LaterAtan PortAtan(float x) { return LaterAtan(x); }
inline Extended PortAtan2(float y, float x) { return Extended(FastAtan2(y, x)); }
inline Extended PortPow(float x, float y) { return Extended(FastPow(x, y)); }
#endif
inline Extended PortTan(double x) { return Extended(tan(x)); }
inline Extended PortAtan(double x) { return Extended(atan(x)); }
inline Extended PortAtan2(double y, double x) { return Extended(atan2(y, x)); }
inline Extended PortAsin(double x) { return Extended(asin(x)); }
inline Extended PortPow(double x, double y) { return Extended(pow(x, y)); }
inline Extended PortExp(double x) { return Extended(exp(x)); }
inline Extended PortLog(double x) { return Extended(log(x)); }

// The registers of the x87 also hold numbers far below 1e-38, where single precision loses its bits and then gives 0. A sum of such numbers is
// calculated with all of them times SCALE_UP, which changes no bit, and the result times SCALE_DOWN: then it is rounded once, as when the x87 stores it
#define SCALE_UP 18446744073709551616.0f	// 2 ^ 64
#define SCALE_DOWN (1.0f / 18446744073709551616.0f)
#define NEEDS_SCALE(value) (fabsf(value) < 1e-18f)

// The game was built with /QIfist: a cast from float to an integer rounds to the nearest one (to the even one in the middle) and does not cut off.
// It stores 64 bits and takes the lower ones. Every such cast in the game code goes through this type: (int)(Rounded)value. tools/rounded.py finds
// casts that miss it, for instance after a sync with the decompilation
#ifdef __PSP__
struct Rounded
{
	explicit Rounded(float value) : m_value(value), m_isFloat(true) {}
	explicit Rounded(double value) : m_double(value), m_isFloat(false) {}
	template <class T> operator T() const
	{
		if (m_isFloat && m_value > -2147483648.0f && m_value < 2147483648.0f)
		{
			float bits;
			int result;
			__asm__("cvt.w.s %0, %1" : "=f"(bits) : "f"(m_value));
			__asm__("mfc1 %0, %1" : "=r"(result) : "f"(bits));
			return (T)result;
		}
		double value = m_isFloat ? (double)m_value : m_double;
		if (value > -2147483648.0 && value < 2147483647.0)
			return (T)FastRound(value);
		return value >= -9223372036854775808.0 && value < 9223372036854775808.0 ? (T)llrint(value) : (T)(-9223372036854775807LL - 1);
	}
	float m_value;
	double m_double;
	bool m_isFloat;
};
#else
struct Rounded
{
	explicit Rounded(double value) : m_value(value) {}
	template <class T> operator T() const
	{
		if (m_value > -2147483648.0 && m_value < 2147483647.0)
			return (T)(int)lrint(m_value);
		// The x87 stores 1 << 63 for what does not fit and for NaN. Other processors give something else
		return m_value >= -9223372036854775808.0 && m_value < 9223372036854775808.0 ? (T)llrint(m_value) : (T)(-9223372036854775807LL - 1);
	}
	double m_value;
};
#endif
#endif

#define LUA_ROUNDED (Rounded)
#define sinf(x) PortSin(x)
#define cosf(x) PortCos(x)
#define tanf(x) PortTan(x)
#define atanf(x) PortAtan(x)
#define atan2f(y, x) PortAtan2(y, x)
#define asinf(x) PortAsin(x)
#define powf(x, y) PortPow(x, y)
#define expf(x) PortExp(x)
#define logf(x) PortLog(x)
#define sin(x) PortSin(x)
#define cos(x) PortCos(x)
#define tan(x) PortTan(x)
#define pow(x, y) PortPow(x, y)
#endif
