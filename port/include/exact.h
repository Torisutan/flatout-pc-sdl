// The trigonometric functions as the x87 of the original calculates them. It rounds the result of + - * / and sqrt to single precision, but not that
// of sin, cos, atan and the like. When the next operation takes such a result out of the register, it calculates with all its bits:
// cos(x) * y is rounded once, not twice. When the result goes to memory first (a float in the source), it is rounded there.
#ifndef EXACT_H
#define EXACT_H
#include <math.h>

struct Extended
{
	Extended() {}
	explicit Extended(double value) : m_value(value) {}
	operator float() const { return (float)m_value; }
	Extended operator-() const { return Extended(-m_value); }
	double m_value;
};

// One rounding for each operation. Products of 53 and 24 bits are rounded to 53 bits first, this changes about one result in 2^29
#define EXTENDED_OPERATOR(op) \
	inline float operator op(const Extended &a, const Extended &b) { return (float)(a.m_value op b.m_value); } \
	inline float operator op(const Extended &a, float b) { return (float)(a.m_value op (double)b); } \
	inline float operator op(float a, const Extended &b) { return (float)((double)a op b.m_value); } \
	inline float operator op(const Extended &a, double b) { return (float)(a.m_value op b); } \
	inline float operator op(double a, const Extended &b) { return (float)(a op b.m_value); } \
	inline float operator op(const Extended &a, int b) { return (float)(a.m_value op (double)b); } \
	inline float operator op(int a, const Extended &b) { return (float)((double)a op b.m_value); }
EXTENDED_OPERATOR(+)
EXTENDED_OPERATOR(-)
EXTENDED_OPERATOR(*)
EXTENDED_OPERATOR(/)
#undef EXTENDED_OPERATOR

inline Extended PortSin(double x) { return Extended(sin(x)); }
inline Extended PortCos(double x) { return Extended(cos(x)); }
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
