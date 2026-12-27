// qsort of the original's C library, step by step: which of two equal elements comes first is different in every system, and a comparison without a
// clear order (RaceMessages::Compare) has a result that depends on the steps. Compared with 0x5e7910 of the original: 180000 arrays, all steps equal
#include <stddef.h>

static void Exchange(char *a, char *b, size_t width)
{
	if (a == b)
		return;
	for (; width; width--, a++, b++)
	{
		char c = *a;
		*a = *b;
		*b = c;
	}
}
extern "C" void PortQsort(void *base, size_t count, size_t width, int (*compare)(const void *, const void *))
{
	if (count < 2 || !width)
		return;
	char *lows[30], *highs[30];
	int waiting = 0;
	char *low = (char *)base, *high = low + (count - 1) * width;
	for (;;)
	{
		size_t size = (high - low) / width + 1;
		if (size <= 8)
		{
			for (; high > low; high -= width)
			{
				char *largest = low;
				for (char *p = low + width; p <= high; p += width)
				{
					if (compare(p, largest) > 0)
						largest = p;
				}
				Exchange(largest, high, width);
			}
		}
		else
		{
			// The middle one of three divides
			char *middle = low + size / 2 * width;
			if (compare(low, middle) > 0)
				Exchange(low, middle, width);
			if (compare(low, high) > 0)
				Exchange(low, high, width);
			if (compare(middle, high) > 0)
				Exchange(middle, high, width);
			char *left = low, *right = high;
			for (;;)
			{
				if (middle > left)
				{
					do
						left += width;
					while (left < middle && compare(left, middle) <= 0);
				}
				if (middle <= left)
				{
					do
						left += width;
					while (left <= high && compare(left, middle) <= 0);
				}
				do
					right -= width;
				while (right > middle && compare(right, middle) > 0);
				if (left > right)
					break;
				Exchange(left, right, width);
				if (middle == right)
					middle = left;
			}
			// Those equal to the middle one are in their place
			right += width;
			if (middle < right)
			{
				do
					right -= width;
				while (right > middle && compare(right, middle) == 0);
			}
			if (middle >= right)
			{
				do
					right -= width;
				while (right > low && compare(right, middle) == 0);
			}
			// The larger part waits
			bool isLeftLarger = right - low >= high - left;
			char *largeLow = isLeftLarger ? low : left, *largeHigh = isLeftLarger ? right : high;
			if (largeLow < largeHigh)
			{
				lows[waiting] = largeLow;
				highs[waiting++] = largeHigh;
			}
			low = isLeftLarger ? left : low;
			high = isLeftLarger ? high : right;
			if (low < high)
				continue;
		}
		if (!waiting)
			return;
		waiting--;
		low = lows[waiting];
		high = highs[waiting];
	}
}
