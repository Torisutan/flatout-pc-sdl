// Do sin, cos and the like of this system give the same results in the simulation as those of another one? The game rounds them to single precision, so
// a different last bit of 53 rarely matters. Prints one hash for each 4096 values of each function, compare the output of two systems with diff:
//   c++ -O1 -fno-builtin -ffp-contract=off -o math tools/trace/math.cpp && ./math > here.txt
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t s_state = 1;

// From -range to range, all sizes of numbers equally often
static double Next(float range)	// a float as a double, sin(float) would be another function
{
	s_state ^= s_state << 13;
	s_state ^= s_state >> 7;
	s_state ^= s_state << 17;
	float value = ldexpf((float)(s_state >> 40) / 16777216.0f * range, -(int)(s_state % 12));
	return (double)(s_state & 0x1000 ? -value : value);
}

int main()
{
	const char *const names[] = { "sin", "cos", "tan", "atan", "atan2", "asin", "pow", "exp", "log", "fmod" };
	for (int function = 0; function < 10; function++)
	{
		for (int block = 0; block < 512; block++)
		{
			uint64_t hash = 14695981039346656037ull;
			for (int i = 0; i < 4096; i++)
			{
				double result = 0.0;
				switch (function)
				{
				case 0: result = sin(Next(10.0f)); break;
				case 1: result = cos(Next(10.0f)); break;
				case 2: result = tan(Next(2.0f)); break;
				case 3: result = atan(Next(100.0f)); break;
				case 4: { double y = Next(100.0f); result = atan2(y, Next(100.0f)); break; }
				case 5: result = asin(Next(1.0f)); break;
				case 6: { double x = fabs(Next(100.0f)); result = pow(x, Next(4.0f)); break; }
				case 7: result = exp(Next(20.0f)); break;
				case 8: result = log(fabs(Next(1000.0f)) + 1e-6); break;
				case 9: { double x = Next(1000.0f); result = fmod(x, fabs(Next(10.0f)) + 0.001); break; }
				}
				float rounded = (float)result;
				uint32_t bits;
				memcpy(&bits, &rounded, 4);
				hash = (hash ^ bits) * 1099511628211ull;
			}
			printf("%s %d %016llx\n", names[function], block, (unsigned long long)hash);
		}
	}
	return 0;
}
