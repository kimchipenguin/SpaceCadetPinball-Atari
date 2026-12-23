// Chunky to planar, 16 pixels at a time: two 8x8 bit-matrix transposes
// (Hacker's Delight, transpose8rS32) and a byte interleave.
#include "c2p.h"
#include <cstring>

static inline uint32_t load32(const uint8_t* p)
{
	return (static_cast<uint32_t>(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

// x = rows 0..3, y = rows 4..7 (row 0 in the top byte); afterwards
// byte j holds column j (bit 7 - j of each row, row 0 in bit 7).
static inline void transpose8(uint32_t& x, uint32_t& y)
{
	uint32_t t;
	t = (x ^ (x >> 7)) & 0x00AA00AA; x = x ^ t ^ (t << 7);
	t = (y ^ (y >> 7)) & 0x00AA00AA; y = y ^ t ^ (t << 7);
	t = (x ^ (x >> 14)) & 0x0000CCCC; x = x ^ t ^ (t << 14);
	t = (y ^ (y >> 14)) & 0x0000CCCC; y = y ^ t ^ (t << 14);
	t = (x & 0xF0F0F0F0) | ((y >> 4) & 0x0F0F0F0F);
	y = ((x << 4) & 0xF0F0F0F0) | (y & 0x0F0F0F0F);
	x = t;
}

// u = a0 a1 a2 a3, v = b0 b1 b2 b3 -> hi = a3 b3 a2 b2, lo = a1 b1 a0 b0
static inline void interleave(uint32_t u, uint32_t v, uint32_t& hi, uint32_t& lo)
{
	uint32_t p = ((u & 0x00FF00FF) << 8) | (v & 0x00FF00FF); // a1 b1 a3 b3
	uint32_t q = (u & 0xFF00FF00) | ((v >> 8) & 0x00FF00FF); // a0 b0 a2 b2
	hi = (p << 16) | (q & 0xFFFF);
	lo = (p & 0xFFFF0000) | (q >> 16);
}

void c2p16(const uint8_t* src, uint16_t* dst)
{
#if defined(__m68k__)
	// Aligned big-endian loads on the Atari.
	uint32_t xa = reinterpret_cast<const uint32_t*>(src)[0];
	uint32_t ya = reinterpret_cast<const uint32_t*>(src)[1];
	uint32_t xb = reinterpret_cast<const uint32_t*>(src)[2];
	uint32_t yb = reinterpret_cast<const uint32_t*>(src)[3];
#else
	uint32_t xa = load32(src), ya = load32(src + 4), xb = load32(src + 8), yb = load32(src + 12);
#endif
	transpose8(xa, ya); // ya = bits 3..0 of pixels 0..7, xa = bits 7..4
	transpose8(xb, yb);
	uint32_t l0, l1, l2, l3;
	interleave(ya, yb, l0, l1); // planes 0,1 and 2,3
	interleave(xa, xb, l2, l3); // planes 4,5 and 6,7
	uint32_t out[4] = {l0, l1, l2, l3};
	for (int i = 0; i < 4; i++)
	{
		dst[i * 2] = static_cast<uint16_t>(out[i] >> 16);
		dst[i * 2 + 1] = static_cast<uint16_t>(out[i]);
	}
}
