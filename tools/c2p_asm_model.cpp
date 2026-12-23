// C model of atari/c2p_row.S, step by step, checked against the plain conversion.
#include <cstdio>
#include <cstdint>
#include <cstdlib>
static uint32_t swp(uint32_t x) { return (x << 16) | (x >> 16); }
static uint32_t ld(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void model(const uint8_t* s, uint16_t* o)
{
	uint32_t d[4] = {ld(s), ld(s + 4), ld(s + 8), ld(s + 12)}, t;
	for (auto& x : d) { t = ((x >> 7) ^ x) & 0x00AA00AA; x ^= t; x ^= t << 7; }
	for (auto& x : d) { t = ((swp(x) << 2) ^ x) & 0x0000CCCC; x ^= t; t = swp(t) >> 2; x ^= t; }
	t = ((d[1] >> 4) ^ d[0]) & 0x0F0F0F0F; d[0] ^= t; d[1] ^= t << 4;
	t = ((d[3] >> 4) ^ d[2]) & 0x0F0F0F0F; d[2] ^= t; d[3] ^= t << 4;
	t = ((d[3] >> 8) ^ d[1]) & 0x00FF00FF; d[1] ^= t; d[3] ^= t << 8;
	t = ((d[2] >> 8) ^ d[0]) & 0x00FF00FF; d[0] ^= t; d[2] ^= t << 8;
	o[0] = d[3]; o[1] = d[1]; o[2] = d[3] >> 16; o[3] = d[1] >> 16;
	o[4] = d[2]; o[5] = d[0]; o[6] = d[2] >> 16; o[7] = d[0] >> 16;
}
int main()
{
	srand(2);
	for (int n = 0; n < 100000; n++)
	{
		uint8_t px[16]; for (auto& p : px) p = rand();
		uint16_t got[8], want[8] = {};
		model(px, got);
		for (int pl = 0; pl < 8; pl++) for (int i = 0; i < 16; i++) if (px[i] & (1 << pl)) want[pl] |= 0x8000 >> i;
		for (int k = 0; k < 8; k++) if (got[k] != want[k]) { printf("bad %d plane %d %04x %04x\n", n, k, got[k], want[k]); return 1; }
	}
	puts("asm model ok");
}
