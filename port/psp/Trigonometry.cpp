// Sine, cosine and arc tangent of a float with integers. The PSP has no unit for doubles, and the functions of its library take the time of thousands of
// instructions. The results here have 60 exact bits before they are rounded to a double, so they are at least as close to the x87 as those of the library
#ifndef FAST_FLOATS
#include <cstdint>
#include <cstring>
#include <cmath>
#include "../include/fastmath.h"

typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t s64;

// The upper half of the product, up to 2 too small
static inline u64 Multiply(u64 a, u64 b)
{
	u32 a1 = a >> 32, a0 = (u32)a, b1 = b >> 32, b0 = (u32)b;
	u64 x = (u64)a1 * b0, y = (u64)a0 * b1;
	return (u64)a1 * b1 + (x >> 32) + (y >> 32);
}

static inline s64 MultiplySigned(s64 a, s64 b)
{
	int32_t a1 = a >> 32, b1 = b >> 32;
	s64 x = (s64)a1 * (u32)b, y = (s64)b1 * (u32)a;
	return (s64)a1 * b1 + (x >> 32) + (y >> 32);
}

static inline u32 MultiplyHigh(u32 a, u32 b) { return (u64)a * b >> 32; }

static inline int CountZeros(u64 value) { return value >> 32 ? __builtin_clz((u32)(value >> 32)) : 32 + __builtin_clz((u32)value); }

// mantissa * 2 ^ -scale, the mantissa is not 0
static inline double MakeDouble(bool isNegative, u64 mantissa, int scale)
{
	int zeros = CountZeros(mantissa);
	mantissa <<= zeros;
	scale += zeros;
	u64 bits = (mantissa >> 11) + (mantissa >> 10 & 1);		// the carry goes into the exponent, as it should
	bits += (u64)(u32)(1023 + 63 - scale - 1) << 52;
	bits |= (u64)isNegative << 63;
	double value;
	memcpy(&value, &bits, 8);
	return value;
}

static inline u32 GetBits(float value) { u32 bits; memcpy(&bits, &value, 4); return bits; }

// The angle is mantissa * 2 ^ -scale, not above pi / 4. The square of it with 64 bits behind the point
static inline u64 GetSquare(u64 mantissa, int scale)
{
	int shift = 2 * scale - 128;
	return shift < 64 ? Multiply(mantissa, mantissa) >> shift : 0;
}

static inline double SinSeries(bool isNegative, u64 mantissa, int scale)
{
	u64 z = GetSquare(mantissa, scale);
	u32 z1 = z >> 32;
	u32 t = 0xB092309Du - MultiplyHigh(z1, 0x00D73F9Fu);					// 1 / 13! with 64 bits
	u64 a = 0x0000006B99159FD5ull - MultiplyHigh(z1, t);					// 1 / 11!
	a = 0x00002E3BC74AAD8Eull - Multiply(z, a);								// 1 / 9!
	a = 0x000D00D00D00D00Dull - Multiply(z, a);
	a = 0x0222222222222222ull - Multiply(z, a);
	a = 0x2AAAAAAAAAAAAAABull - Multiply(z, a);
	return MakeDouble(isNegative, mantissa - Multiply(mantissa, Multiply(z, a)), scale);
}

static inline double CosSeries(bool isNegative, u64 mantissa, int scale)
{
	u64 z = GetSquare(mantissa, scale);
	u32 z1 = z >> 32;
	u32 t = 0x0C9CBA54u - MultiplyHigh(z1, 0x000D73FAu);					// 1 / 14! with 64 bits
	u64 a = 0x00000008F76C77FCull - MultiplyHigh(z1, t);					// 1 / 12!
	a = 0x0000049F93EDDE28ull - Multiply(z, a);
	a = 0x0001A01A01A01A02ull - Multiply(z, a);
	a = 0x005B05B05B05B05Bull - Multiply(z, a);
	a = 0x0AAAAAAAAAAAAAABull - Multiply(z, a);
	a = 0x8000000000000000ull - Multiply(z, a);
	a = Multiply(z, a);
	return a ? MakeDouble(isNegative, 0 - a, 64) : isNegative ? -1.0 : 1.0;
}

// Quarters: 0 for the sine, 1 for the cosine
static inline double Calculate(float x, u32 quarters)
{
	u32 bits = GetBits(x), size = bits & 0x7FFFFFFF;
	bool isNegative = bits >> 31;
	if (size < 0x3F490FDB)						// below pi / 4
	{
		if (size < 0x32000000)					// below 2 ^ -27
			return quarters ? 1.0 : ToDouble(x);
		u64 mantissa = (u64)((size & 0x7FFFFF) | 0x800000) << 40;
		int scale = 190 - (size >> 23);
		return quarters ? CosSeries(false, mantissa, scale) : SinSeries(isNegative, mantissa, scale);
	}
	if (size >= 0x49800000)						// from 2 ^ 20, and what is no number
		return quarters ? cos((double)x) : sin((double)x);
	// Times 2 / pi, 96 bits behind the point
	u32 m = (size & 0x7FFFFF) | 0x800000;
	u64 p = (u64)m * 0xFC2757D2u;
	u32 p0 = p;
	p = (u64)m * 0x4E441529u + (p >> 32);
	u32 p1 = p;
	p = (u64)m * 0xA2F9836Eu + (p >> 32);
	u32 p2 = p, p3 = p >> 32;
	int left = (int)(size >> 23) - 118;			// 8 to 28
	u32 whole = p3 >> (32 - left);
	u32 f2 = p3 << left | p2 >> (32 - left), f1 = p2 << left | p1 >> (32 - left), f0 = p1 << left | p0 >> (32 - left);
	bool isBefore = f2 >> 31;					// the next quarter is closer
	if (isBefore)
	{
		whole++;
		f0 = 0 - f0;
		f1 = ~f1 + (f0 == 0);
		f2 = ~f2 + (f0 == 0 && f1 == 0);
	}
	u64 fraction = (u64)f2 << 32 | f1;
	int zeros = CountZeros(fraction | 1);
	if (zeros)
		fraction = fraction << zeros | (zeros <= 32 ? (u64)f0 >> (32 - zeros) : (u64)f0 << (zeros - 32));
	u64 mantissa = Multiply(fraction, 0xC90FDAA22168C235ull);				// pi / 2 with 63 bits
	int scale = 63 + zeros;
	if (!(mantissa >> 63))
	{
		mantissa <<= 1;
		scale++;
	}
	// cos(-x) = cos(x), sin(-x) = -sin(x)
	u32 quarter = whole + quarters;
	bool flip = (quarter >> 1 & 1) != (quarters ? 0u : (u32)isNegative);
	return quarter & 1 ? CosSeries(flip, mantissa, scale) : SinSeries(flip != isBefore, mantissa, scale);
}

double FastSin(float x) { return Calculate(x, 0); }
double FastCos(float x) { return Calculate(x, 1); }

// atan(x) / x in 32 parts of 0 to 1. Polynomials around the middle of each, from -1 to 1, 63 bits behind the point
static const s64 s_atan[32][10] =
{
	{ 9222621546848873182ll, -1500760186153702ll, -749940518425922ll, 439421375690ll, 109663808070ll, -114840060ll, -19072169ll, 29040ll, 3608ll, -7ll },
	{ 9216625529503932383ll, -4491752793867700ll, -744685797364196ll, 1309109369313ll, 107383211011ll, -339670553ll, -18268727ll, 85054ll, 3352ll, -21ll },
	{ 9204675459706148320ll, -7451381047894954ll, -734285439163226ll, 2151718754065ll, 102917858617ll, -550296166ll, -16718661ll, 135090ll, 2868ll, -32ll },
	{ 9186854397628012827ll, -10359455978319885ll, -718953038439514ll, 2950455398273ll, 96452677226ll, -738356956ll, -14529563ll, 175868ll, 2205ll, -41ll },
	{ 9163284795869376773ll, -13196837958907910ll, -698997875503272ll, 3690320023019ll, 88248879301ll, -897034947ll, -11848619ll, 205056ll, 1431ll, -45ll },
	{ 9134126033554961311ll, -15945795601011278ll, -674812448572179ll, 4358651033668ll, 78626449167ll, -1021443563ll, -8847901ll, 221448ll, 618ll, -45ll },
	{ 9099571286566126971ll, -18590308851066279ll, -646857196856917ll, 4945514098733ll, 67943657475ll, -1108829457ll, -5708163ll, 225001ll, -163ll, -41ll },
	{ 9059843855468748738ll, -21116306974053870ll, -615643390079184ll, 5443922364952ll, 56575528076ll, -1158581361ll, -2603209ll, 216723ll, -852ll, -35ll },
	{ 9015193087333989141ll, -23511836139276688ll, -581715210539923ll, 5849886478151ll, 44893114669ll, -1172064015ll, 313372ll, 198452ll, -1407ll, -26ll },
	{ 8965890034133972009ll, -25767155381575423ll, -545632016108488ll, 6162307451566ll, 33245167345ll, -1152313467ll, 2917890ll, 172569ll, -1801ll, -17ll },
	{ 8912222989023010674ll, -27874763460648821ll, -507951659502014ll, 6382736439325ll, 21943344664ll, -1103641031ll, 5122055ll, 141701ll, -2030ll, -8ll },
	{ 8854493033477646905ll, -29829362320817440ll, -469215571031660ll, 6515032760779ll, 11251632560ll, -1031196216ll, 6874369ll, 108435ll, -2104ll, 0ll },
	{ 8793009714295114765ll, -31627765288964839ll, -429936112031958ll, 6564954830513ll, 1380142661ll, -940535011ll, 8157974ll, 75099ll, -2043ll, 7ll },
	{ 8728086951424067241ll, -33268759759462389ll, -390586497673350ll, 6539718280920ll, -7516959444ll, -837230907ll, 8985845ll, 43610ll, -1878ll, 11ll },
	{ 8660039257178157672ll, -34752934909035941ll, -351593390889043ll, 6447552224792ll, -15339961720ll, -726554266ll, 9394378ll, 15389ll, -1640ll, 15ll },
	{ 8589178326128001649ll, -36082485040041224ll, -313332098840955ll, 6297279220200ll, -22039309066ll, -613233371ll, 9436343ll, -8645ll, -1360ll, 16ll },
	{ 8515810034236383742ll, -37260998594772146ll, -276124169055260ll, 6097938037969ll, -27609339627ll, -501299558ll, 9174040ll, -28038ll, -1064ll, 16ll },
	{ 8440231866667187896ll, -38293241869567724ll, -240237087846867ll, 5858461664485ll, -32080869553ll, -394010171ll, 8673247ll, -42733ll, -775ll, 16ll },
	{ 8362730776917169877ll, -39184945144260388ll, -205885727999109ll, 5587416783033ll, -35513348528ll, -293837447ll, 7998328ll, -52975ll, -510ll, 14ll },
	{ 8283581465939530998ll, -39942597477552959ll, -173235171511705ll, 5292805723778ll, -37987172149ll, -202508411ll, 7208630ll, -59219ll, -277ll, 12ll },
	{ 8203045058922852229ll, -40573254927826307ll, -142404540140711ll, 4981927793797ll, -39596583767ll, -121080343ll, 6356138ll, -62048ll, -83ll, 10ll },
	{ 8121368149307910105ll, -41084365539454159ll, -113471494144911ll, 4661294046127ll, -40443448178ll, -50037451ll, 5484257ll, -62096ll, 71ll, 7ll },
	{ 8038782174251487819ll, -41483613155570786ll, -86477100967661ll, 4336587835030ll, -40632046406ll, 10603392ll, 4627481ll, -59993ll, 186ll, 5ll },
	{ 7955503082754251934ll, -41778781020832493ll, -61430824162121ll, 4012662761699ll, -40264932565ll, 61187313ll, 3811751ll, -56325ll, 267ll, 4ll },
	{ 7871731256673917568ll, -41977635240293890ll, -38315433524694ll, 3693569628263ll, -39439812992ll, 102323222ll, 3055250ll, -51611ll, 318ll, 2ll },
	{ 7787651645442604515ll, -42087827463195287ll, -17091686253380ll, 3382604570741ll, -38247353405ll, 134796940ll, 2369470ll, -46288ll, 344ll, 1ll },
	{ 7703434077109423651ll, -42116815650358391ll, 2297326631732ll, 3082371435360ll, -36769788373ll, 159497821ll, 1760373ll, -40708ll, 351ll, 0ll },
	{ 7619233710981575875ll, -42071801439896440ll, 19922235909672ll, 2794852531560ll, -35080194225ll, 177359424ll, 1229551ll, -35145ll, 343ll, -1ll },
	{ 7535191600332348173ll, -41959682422662357ll, 35863887276799ll, 2521483011424ll, -33242287063ll, 189313655ll, 775305ll, -29797ll, 324ll, -1ll },
	{ 7451435337127553985ll, -41787017549672660ll, 50210282173649ll, 2263225198285ll, -31310617148ll, 196257092ll, 393594ll, -24801ll, 299ll, -2ll },
	{ 7368079754290933385ll, -41560003893018085ll, 63053957444359ll, 2020640158971ll, -29331046105ll, 199027801ll, 78827ll, -20243ll, 270ll, -2ll },
	{ 7285227664530620426ll, -41284463046245864ll, 74489781306830ll, 1793954653028ll, -27341411006ll, 198390837ll, -175479ll, -16168ll, 239ll, -2ll },
};

static inline u64 GetAtanFactor(u64 x)
{
	const s64 *c = s_atan[x >> 59];
	s64 s = (s64)((x << 5) ^ 0x8000000000000000ull);
	int32_t s1 = s >> 32;
	int32_t t = (int32_t)c[9];
	t = (int32_t)c[8] + (int32_t)((s64)s1 * t >> 31);
	t = (int32_t)c[7] + (int32_t)((s64)s1 * t >> 31);
	s64 a = c[6] + ((s64)s1 * t >> 31);
	for (int i = 5; i > 0; i--)
		a = c[i] + (MultiplySigned(s, a) << 1);
	return (u64)c[0] + ((u64)MultiplySigned(s, a) << 1);
}

// 2 ^ 64 / part, where part is m with 23 bits behind the point and above 1
static inline u64 GetInverse(u32 m)
{
	float part;
	u32 partBits = (m & 0x7FFFFF) | 0x3F800000;
	memcpy(&part, &partBits, 4);
	u32 q = (GetBits(1.0f / part) & 0x7FFFFF) | 0x800000;			// 24 bits of it, now the missing ones
	int32_t error = (int32_t)((1ll << 47) - (s64)m * q);
	u32 square = (u64)((s64)error * error) >> 20;
	return ((u64)q << 40) + (u64)((s64)error * (s64)(int32_t)q >> 7) + ((u64)q * square >> 34);
}

double FastAtan(float x)
{
	u32 bits = GetBits(x), size = bits & 0x7FFFFFFF;
	bool isNegative = bits >> 31;
	if (size < 0x32000000 || size > 0x7F800000)		// below 2 ^ -27, or no number
		return x;
	int exponent = size >> 23;
	u32 m = (size & 0x7FFFFF) | 0x800000;
	if (exponent < 127)
	{
		int left = exponent - 86;					// 14 to 40
		return MakeDouble(isNegative, Multiply((u64)m << 40, GetAtanFactor((u64)m << left)), 189 - exponent);
	}
	if (size == 0x3F800000)
		return isNegative ? -0.78539816339744830962 : 0.78539816339744830962;
	// pi / 2 - atan(1 / x)
	exponent -= 127;
	if (exponent >= 64)
		return isNegative ? -1.57079632679489661923 : 1.57079632679489661923;
	u64 inverse;
	if (m == 0x800000)
		inverse = 1ull << (64 - exponent);
	else
		inverse = GetInverse(m) >> exponent;
	return MakeDouble(isNegative, 0xC90FDAA22168C235ull - Multiply(inverse, GetAtanFactor(inverse)), 63);
}

double FastAtan2(float y, float x)
{
	const u32 yBits = GetBits(y), xBits = GetBits(x), ySize = yBits & 0x7FFFFFFF, xSize = xBits & 0x7FFFFFFF;
	const int ey = ySize >> 23, ex = xSize >> 23;
	if (!ey || !ex || ey == 255 || ex == 255)		// zero, very small, or no number
		return atan2((double)y, (double)x);
	const bool isNegative = yBits >> 31, isLeft = xBits >> 31;
	if (ySize == xSize)
	{
		const double angle = isLeft ? 2.35619449019234492885 : 0.78539816339744830962;
		return isNegative ? -angle : angle;
	}
	// The smaller one divided by the larger one is ratio * 2 ^ -(63 + left), the ratio is above a half
	const bool isSteep = ySize > xSize;
	const u32 small = isSteep ? xSize : ySize, large = isSteep ? ySize : xSize;
	const int left = (int)(large >> 23) - (int)(small >> 23);
	const u32 divisor = (large & 0x7FFFFF) | 0x800000;
	u64 ratio = (u64)((small & 0x7FFFFF) | 0x800000) << 40;
	if (divisor != 0x800000)
		ratio = Multiply(ratio, GetInverse(divisor));
	const u64 angle = Multiply(ratio, GetAtanFactor(left ? left <= 64 ? ratio >> (left - 1) : 0 : ratio << 1));		// * 2 ^ -(62 + left)
	if (!isSteep && !isLeft)
		return MakeDouble(isNegative, angle, 62 + left);
	const u64 part = left < 64 ? angle >> left : 0, whole = isSteep ? 0x6487ED5110B4611Aull : 0xC90FDAA22168C235ull;	// pi / 2 or pi
	return MakeDouble(isNegative, isSteep && isLeft ? whole + part : whole - part, 62);
}

int FastRound(double x)
{
	u64 bits;
	memcpy(&bits, &x, 8);
	u32 high = bits >> 32;
	int exponent = (int)(high >> 20 & 0x7FF) - 1023;
	if (exponent < -1)
		return 0;
	u64 mantissa = (bits & 0xFFFFFFFFFFFFFull) | 0x10000000000000ull;
	int shift = 52 - exponent;						// 22 to 53
	u32 whole = shift < 53 ? (u32)(mantissa >> shift) : 0;
	u64 rest = mantissa << (64 - shift);
	if (rest > 0x8000000000000000ull || (rest == 0x8000000000000000ull && (whole & 1)))
		whole++;
	return high >> 31 ? -(int)whole : (int)whole;
}

// Rounded once, as the x87 does
float FastMultiply(double a, float b)
{
	u64 x;
	memcpy(&x, &a, 8);
	u32 y = GetBits(b), sign = ((u32)(x >> 32) ^ y) & 0x80000000;
	int ea = (int)(x >> 52 & 0x7FF), eb = y >> 23 & 0xFF, exponent = ea - 1023 + eb;
	if (((!(y << 1)) && ea != 0x7FF) || (!(x << 1) && eb != 0xFF))
	{
		// Times zero, more than 50 times in a step of a race
		float zero;
		memcpy(&zero, &sign, 4);
		return zero;
	}
	if (!ea || !eb || eb == 0xFF || ea == 0x7FF || exponent < 1 || exponent > 253)
		return (float)(a * (double)b);
	u64 m = (x & 0xFFFFFFFFFFFFFull) | 0x10000000000000ull;		// 53 bits
	u32 n = (y & 0x7FFFFF) | 0x800000;							// 24 bits
	u64 low = (u64)(u32)m * n, high = (u64)(u32)(m >> 32) * n + (low >> 32);	// 77 bits, the lowest 32 apart
	u32 rest = (u32)low;
	if (high >> 44)
		exponent++;
	else
	{
		high = high << 1 | rest >> 31;
		rest <<= 1;
	}
	u32 value = (u32)(high >> 21), half = (u32)high & 0x1FFFFF;		// 24 bits and what follows
	u32 result = ((u32)exponent << 23) + (value & 0x7FFFFF);
	if (half > 0x100000 || (half == 0x100000 && (rest || (value & 1))))
		result++;
	result |= sign;
	float product;
	memcpy(&product, &result, 4);
	return product;
}

// Most results become a float, alone or times another float, and 32 bits are enough to round them to its 24. The functions below calculate with 32 bits
// and look how far the product is from the middle between two floats. If it is too close, one time in 16, those above decide, so the result is the same

// mantissa * 2 ^ (exponent - 31) * factor. The highest bit of the mantissa is set, and it is wrong by MOST_WRONG at most
enum { MOST_WRONG = 4 };
static inline bool RoundProduct(float &product, u32 sign, u32 mantissa, int exponent, float factor)
{
	const u32 bits = GetBits(factor), size = bits >> 23 & 0xFF;
	exponent += (int)size;
	if (size - 1 >= 254 || (u32)(exponent - 2) >= 250)
		return false;
	u64 p = (u64)mantissa * ((bits & 0x7FFFFF) | 0x800000);
	if (p >> 55)
		exponent++;
	else
		p <<= 1;
	const u32 rest = (u32)p, wrong = (u32)MOST_WRONG << 25;
	if (rest - (0x80000000u - wrong) <= 2 * wrong)
		return false;
	const u32 result = (((u32)exponent << 23) + ((u32)(p >> 32) & 0x7FFFFF) + (rest >> 31)) | (sign ^ (bits & 0x80000000));
	memcpy(&product, &result, 4);
	return true;
}

// Quarters as in Calculate
static inline bool CalculateQuickly(float &product, float x, u32 quarters, float factor)
{
	const u32 bits = GetBits(x), size = bits & 0x7FFFFFFF;
	if (size - 0x32000000 >= 0x41800000 - 0x32000000)		// 2 ^ -27 to 16
		return false;
	u32 mantissa = (size & 0x7FFFFF) | 0x800000, quarter = quarters - 1;
	bool isBehind = true;
	int scale;
	if (size < 0x3F490FDB)						// below pi / 4
	{
		mantissa <<= 8;
		scale = 158 - (int)(size >> 23);
	}
	else
	{
		// The size of the angle is whole * pi / 2 - rest, with 58 bits behind the point
		float absolute;
		memcpy(&absolute, &size, 4);
		const u32 whole = (u32)(int)(absolute * 0.636619772f + 0.5f);
		s64 rest = (s64)(whole * 0x06487ED5110B4611ull - ((u64)mantissa << ((size >> 23) - 92)));
		isBehind = rest < 0;
		if (isBehind)
			rest = -rest;
		const int zeros = CountZeros((u64)rest | 1);
		mantissa = (u32)((u64)rest << zeros >> 32);
		scale = 26 + zeros;
		quarter += whole;
	}
	u32 sign = quarters ? 0 : bits & 0x80000000;
	sign ^= (quarter >> 1 & 1) << 31;
	const int shift = 2 * scale - 64;
	const u32 z = shift < 32 ? MultiplyHigh(mantissa, mantissa) >> shift : 0;
	if (quarter & 1)
	{
		sign ^= (u32)isBehind << 31;
		u32 a = 0x00002E3Cu - MultiplyHigh(z, 0x6B);
		a = 0x000D00D0u - MultiplyHigh(z, a);
		a = 0x02222222u - MultiplyHigh(z, a);
		a = 0x2AAAAAABu - MultiplyHigh(z, a);
		mantissa -= MultiplyHigh(mantissa, MultiplyHigh(z, a));
		if (!(mantissa >> 31))
		{
			mantissa <<= 1;
			scale++;
		}
		return RoundProduct(product, sign, mantissa, 31 - scale, factor);
	}
	u32 a = 0x000004A0u - MultiplyHigh(z, 9);
	a = 0x0001A01Au - MultiplyHigh(z, a);
	a = 0x005B05B0u - MultiplyHigh(z, a);
	a = 0x0AAAAAABu - MultiplyHigh(z, a);
	a = 0x80000000u - MultiplyHigh(z, a);
	a = MultiplyHigh(z, a);
	return RoundProduct(product, sign, a ? 0 - a : 0xFFFFFFFFu, -1, factor);
}

float SinTimes(float x, float factor)
{
	float product;
	return CalculateQuickly(product, x, 0, factor) ? product : FastMultiply(FastSin(x), factor);
}

float CosTimes(float x, float factor)
{
	float product;
	return CalculateQuickly(product, x, 1, factor) ? product : FastMultiply(FastCos(x), factor);
}

// The first numbers of s_atan with 32 bits. The very first is 2 smaller, so that no sum with it goes beyond 32 bits
static const struct { u32 m_first; int32_t m_others[4]; } s_shortAtan[32] =
{
	{ 4294617820u, { -698846, -349218, 205, 51 } },
	{ 4291825709u, { -2091635, -346771, 610, 50 } },
	{ 4286261024u, { -3469820, -341928, 1002, 48 } },
	{ 4277962445u, { -4823998, -334789, 1374, 45 } },
	{ 4266986994u, { -6145257, -325496, 1718, 41 } },
	{ 4253408887u, { -7425340, -314234, 2030, 37 } },
	{ 4237318079u, { -8656787, -301216, 2303, 32 } },
	{ 4218818553u, { -9833047, -286681, 2535, 26 } },
	{ 4198026418u, { -10948552, -270882, 2724, 21 } },
	{ 4175067895u, { -11998767, -254080, 2870, 15 } },
	{ 4150077230u, { -12980198, -236533, 2972, 10 } },
	{ 4123194624u, { -13890379, -218496, 3034, 5 } },
	{ 4094564223u, { -14727826, -200205, 3057, 1 } },
	{ 4064332206u, { -15491973, -181881, 3045, -4 } },
	{ 4032645029u, { -16183096, -163723, 3002, -7 } },
	{ 3999647836u, { -16802216, -145907, 2932, -10 } },
	{ 3965483063u, { -17351005, -128580, 2840, -13 } },
	{ 3930289236u, { -17831680, -111869, 2728, -15 } },
	{ 3894199979u, { -18246912, -95873, 2602, -17 } },
	{ 3857343209u, { -18599721, -80669, 2465, -18 } },
	{ 3819840522u, { -18893394, -66312, 2320, -18 } },
	{ 3781806747u, { -19131399, -52839, 2171, -19 } },
	{ 3743349656u, { -19317313, -40269, 2019, -19 } },
	{ 3704569807u, { -19454761, -28606, 1869, -19 } },
	{ 3665560510u, { -19547360, -17842, 1720, -18 } },
	{ 3626407890u, { -19598672, -7959, 1575, -18 } },
	{ 3587191029u, { -19612171, 1070, 1435, -17 } },
	{ 3547982178u, { -19591209, 9277, 1301, -16 } },
	{ 3508847021u, { -19539000, 16700, 1174, -15 } },
	{ 3469844971u, { -19458596, 23381, 1054, -15 } },
	{ 3431029503u, { -19352885, 29362, 941, -14 } },
	{ 3392448493u, { -19224576, 34687, 835, -13 } },
};

static inline bool CalculateAtanQuickly(float &product, float x, float factor)
{
	const u32 bits = GetBits(x), size = bits & 0x7FFFFFFF, sign = bits & 0x80000000;
	if (size - 0x32000000 >= 0x4B000000 - 0x32000000)		// 2 ^ -27 to 2 ^ 23
		return false;
	const int exponent = (int)(size >> 23) - 127;
	u32 mantissa = (size & 0x7FFFFF) | 0x800000, place;		// place: the smaller one of x and 1 / x
	if (exponent < 0)
	{
		mantissa <<= 8;
		place = exponent >= -32 ? mantissa >> (-1 - exponent) : 0;
	}
	else
	{
		if (mantissa == 0x800000)
			return false;
		float part;
		const u32 partBits = (size & 0x7FFFFF) | 0x3F800000;
		memcpy(&part, &partBits, 4);
		const u32 inverse = (GetBits(1.0f / part) & 0x7FFFFF) | 0x800000;
		const int32_t error = (int32_t)(0u - mantissa * inverse);		// 2 ^ 47 - the product, the rest is below 32 bits
		mantissa = (inverse << 8) + (int32_t)((s64)(int32_t)inverse * error >> 39);
		place = mantissa >> exponent;
	}
	const u32 index = place >> 27;
	const int32_t s = (int32_t)((place << 5) ^ 0x80000000);
	const int32_t *c = s_shortAtan[index].m_others;
	int32_t a = c[2] + (int32_t)((s64)s * c[3] >> 31);
	a = c[1] + (int32_t)((s64)s * a >> 31);
	a = c[0] + (int32_t)((s64)s * a >> 31);
	const u64 angle = (u64)mantissa * (s_shortAtan[index].m_first + (u32)(int32_t)((s64)s * a >> 31));
	if (exponent < 0)
		return angle >> 63 ? RoundProduct(product, sign, (u32)(angle >> 32), exponent, factor) : RoundProduct(product, sign, (u32)(angle >> 31), exponent - 1, factor);
	const u64 rest = 0xC90FDAA22168C235ull - (angle >> (exponent + 1));
	return rest >> 63 ? RoundProduct(product, sign, (u32)(rest >> 32), 0, factor) : RoundProduct(product, sign, (u32)(rest >> 31), -1, factor);
}

float AtanTimes(float x, float factor)
{
	float product;
	return CalculateAtanQuickly(product, x, factor) ? product : FastMultiply(FastAtan(x), factor);
}

// See fastmath.h. Another thread may come in between at any place: a result counts only when its x and y are the same before and after reading it, and while it is
// written x is one that is never looked for
double FastPow(float x, float y)
{
	enum { NUM = 8, NONE = 0x7FFFFFFF };
	static volatile struct { u32 m_x, m_y; double m_result; } s_last[NUM];
	static volatile unsigned int s_next;
	u32 a, b;
	__builtin_memcpy(&a, &x, 4);
	__builtin_memcpy(&b, &y, 4);
	if (a == NONE || !a)		// 0 also stands in the places not used yet
		return pow((double)x, (double)y);
	for (int i = 0; i < NUM; i++)
	{
		if (s_last[i].m_x != a || s_last[i].m_y != b)
			continue;
		const double result = s_last[i].m_result;
		if (s_last[i].m_x == a && s_last[i].m_y == b)
			return result;
	}
	const double result = pow((double)x, (double)y);
	const unsigned int next = s_next++ % NUM;
	s_last[next].m_x = NONE;
	s_last[next].m_y = b;
	s_last[next].m_result = result;
	s_last[next].m_x = a;
	return result;
}

// See fastmath.h
float ToFloat(double value)
{
	unsigned int bits[2];
	__builtin_memcpy(bits, &value, 8);
	const unsigned int low = bits[0], high = bits[1], sign = high & 0x80000000, size = high & 0x7FFFFFFF;
	unsigned int result;
	if (size - 0x38100000 < 0x0FE00000)			// a normal number as a float, too
	{
		result = ((size - 0x38000000) << 3) + (low >> 29);
		const unsigned int rest = low & 0x1FFFFFFF;
		if (rest > 0x10000000 || (rest == 0x10000000 && (result & 1)))
			result++;
	}
	else if (!(size | low))
		result = 0;
	else
		return (float)value;
	result |= sign;
	float rounded;
	__builtin_memcpy(&rounded, &result, 4);
	return rounded;
}

double ToDouble(float value)
{
	unsigned int from;
	__builtin_memcpy(&from, &value, 4);
	const unsigned int size = from & 0x7FFFFFFF;
	unsigned int bits[2] = { from << 29, from & 0x80000000 };
	if (size - 0x00800000 < 0x7F000000)
		bits[1] |= (size >> 3) + 0x38000000;
	else if (size)
		return (double)value;
	double result;
	__builtin_memcpy(&result, bits, 8);
	return result;
}
#endif
