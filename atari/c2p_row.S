| void c2p_row(const uint8_t* src, uint16_t* dst, long groups)
|
| Chunky to 8 interleaved bitplanes, 16 pixels per pass. Same steps as
| c2p.cpp (two 8x8 bit transposes and a byte merge), written so the loop
| (232 bytes) fits in the 256-byte instruction cache of the 68030.
| src must be 4-byte aligned; dst gets groups * 16 bytes.

	.text
	.globl	_c2p_row
	.even
_c2p_row:
	movem.l	%d2-%d7,-(%sp)
	move.l	28(%sp),%a0		| src
	move.l	32(%sp),%a1		| dst
	move.l	36(%sp),%d7		| groups
	subq.l	#1,%d7
	bmi	9f
	move.l	#0x00AA00AA,%d6
	move.l	#0x0000CCCC,%d5
	.balignw 16,0x4e71		| pad with nops (zero words would decode as ori.b)
1:
	movem.l	(%a0)+,%d0-%d3		| d0/d1 = pixels 0-7, d2/d3 = pixels 8-15

	| 8x8 transpose, step 1: t = (x ^ (x >> 7)) & 0x00AA00AA; x ^= t ^ (t << 7)
	move.l	%d0,%d4
	lsr.l	#7,%d4
	eor.l	%d0,%d4
	and.l	%d6,%d4
	eor.l	%d4,%d0
	lsl.l	#7,%d4
	eor.l	%d4,%d0
	move.l	%d1,%d4
	lsr.l	#7,%d4
	eor.l	%d1,%d4
	and.l	%d6,%d4
	eor.l	%d4,%d1
	lsl.l	#7,%d4
	eor.l	%d4,%d1
	move.l	%d2,%d4
	lsr.l	#7,%d4
	eor.l	%d2,%d4
	and.l	%d6,%d4
	eor.l	%d4,%d2
	lsl.l	#7,%d4
	eor.l	%d4,%d2
	move.l	%d3,%d4
	lsr.l	#7,%d4
	eor.l	%d3,%d4
	and.l	%d6,%d4
	eor.l	%d4,%d3
	lsl.l	#7,%d4
	eor.l	%d4,%d3

	| step 2: t = (x ^ (x >> 14)) & 0x0000CCCC; x ^= t ^ (t << 14)
	| (x >> 14 via swap + lsl #2, t << 14 via swap + lsr #2: the mask hides the difference)
	move.l	%d0,%d4
	swap	%d4
	lsl.l	#2,%d4
	eor.l	%d0,%d4
	and.l	%d5,%d4
	eor.l	%d4,%d0
	swap	%d4
	lsr.l	#2,%d4
	eor.l	%d4,%d0
	move.l	%d1,%d4
	swap	%d4
	lsl.l	#2,%d4
	eor.l	%d1,%d4
	and.l	%d5,%d4
	eor.l	%d4,%d1
	swap	%d4
	lsr.l	#2,%d4
	eor.l	%d4,%d1
	move.l	%d2,%d4
	swap	%d4
	lsl.l	#2,%d4
	eor.l	%d2,%d4
	and.l	%d5,%d4
	eor.l	%d4,%d2
	swap	%d4
	lsr.l	#2,%d4
	eor.l	%d4,%d2
	move.l	%d3,%d4
	swap	%d4
	lsl.l	#2,%d4
	eor.l	%d3,%d4
	and.l	%d5,%d4
	eor.l	%d4,%d3
	swap	%d4
	lsr.l	#2,%d4
	eor.l	%d4,%d3

	| step 3: swap nibbles between the halves: x = [x.hi:y.hi], y = [x.lo:y.lo]
	move.l	%d1,%d4
	lsr.l	#4,%d4
	eor.l	%d0,%d4
	and.l	#0x0F0F0F0F,%d4
	eor.l	%d4,%d0
	lsl.l	#4,%d4
	eor.l	%d4,%d1
	move.l	%d3,%d4
	lsr.l	#4,%d4
	eor.l	%d2,%d4
	and.l	#0x0F0F0F0F,%d4
	eor.l	%d4,%d2
	lsl.l	#4,%d4
	eor.l	%d4,%d3
	| now byte j of d0/d1 (pixels 0-7) and d2/d3 (8-15) = bit 7-j of all 8 pixels

	| byte merge: d1 = a4 b4 a6 b6, d3 = a5 b5 a7 b7 (bits 3..0)
	move.l	%d3,%d4
	lsr.l	#8,%d4
	eor.l	%d1,%d4
	and.l	#0x00FF00FF,%d4
	eor.l	%d4,%d1
	lsl.l	#8,%d4
	eor.l	%d4,%d3
	| d0 = a0 b0 a2 b2, d2 = a1 b1 a3 b3 (bits 7..4)
	move.l	%d2,%d4
	lsr.l	#8,%d4
	eor.l	%d0,%d4
	and.l	#0x00FF00FF,%d4
	eor.l	%d4,%d0
	lsl.l	#8,%d4
	eor.l	%d4,%d2

	move.w	%d3,(%a1)+		| plane 0 (a7 b7)
	move.w	%d1,(%a1)+		| plane 1 (a6 b6)
	swap	%d3
	swap	%d1
	move.w	%d3,(%a1)+		| plane 2
	move.w	%d1,(%a1)+		| plane 3
	move.w	%d2,(%a1)+		| plane 4 (a3 b3)
	move.w	%d0,(%a1)+		| plane 5
	swap	%d2
	swap	%d0
	move.w	%d2,(%a1)+		| plane 6
	move.w	%d0,(%a1)+		| plane 7
	dbra	%d7,1b
2:
9:	movem.l	(%sp)+,%d2-%d7
	rts
