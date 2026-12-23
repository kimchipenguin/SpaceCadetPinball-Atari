// Host check of atari/c2p.cpp against a plain bit-by-bit conversion.
#include "../atari/c2p.h"
#include <cstdio>
#include <cstdlib>
int main()
{
	srand(1);
	for (int n = 0; n < 100000; n++)
	{
		uint8_t px[16];
		for (auto& p : px) p = rand() & 0xff;
		uint16_t got[8], want[8] = {};
		c2p16(px, got);
		for (int plane = 0; plane < 8; plane++)
			for (int i = 0; i < 16; i++)
				if (px[i] & (1 << plane))
					want[plane] |= 0x8000 >> i;
		for (int k = 0; k < 8; k++)
			if (got[k] != want[k]) { printf("mismatch run %d plane %d: %04x %04x\n", n, k, got[k], want[k]); return 1; }
	}
	puts("c2p ok");
	return 0;
}
