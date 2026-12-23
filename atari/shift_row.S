| void shift_row(const uint16_t* src, uint16_t* dst, long groups, long k)
|
| One screen row of 8 interleaved bitplanes (groups * 16 bytes), moved k pixels
| right (k = 1..15) or -k pixels left; black comes in at the open side.
| src may equal dst (each word is read before its place is written).

	.text
	.globl	_shift_row
	.even
_shift_row:
	movem.l	%d2-%d7/%a2-%a3,-(%sp)
	move.l	36(%sp),%a0		| src
	move.l	40(%sp),%a1		| dst
	move.l	44(%sp),%d6		| groups
	move.l	48(%sp),%d5		| k
	subq.l	#1,%d6
	bmi	9f
	moveq	#7,%d7			| plane counter
	tst.l	%d5
	bmi	5f

| --- right: out[g] = low word of (in[g-1]:in[g]) >> k
1:	move.l	%a0,%a2
	move.l	%a1,%a3
	moveq	#0,%d0			| high word: previous group (none yet)
	move.l	%d6,%d4
2:	move.w	(%a2),%d0
	lea	16(%a2),%a2
	move.l	%d0,%d1
	lsr.l	%d5,%d1
	move.w	%d1,(%a3)
	lea	16(%a3),%a3
	swap	%d0			| this group becomes the previous one
	dbra	%d4,2b
	addq.l	#2,%a0			| next plane
	addq.l	#2,%a1
	dbra	%d7,1b
	bra	9f

| --- left: out[g] = high word of (in[g]:in[g+1]) << k
5:	neg.l	%d5
6:	move.l	%a0,%a2
	move.l	%a1,%a3
	move.w	(%a2),%d0		| first group
	move.l	%d6,%d4
	bra	8f
7:	swap	%d0			| this group into the high word
	move.w	16(%a2),%d0		| next group
	lea	16(%a2),%a2
	move.l	%d0,%d1
	lsl.l	%d5,%d1
	swap	%d1
	move.w	%d1,(%a3)
	lea	16(%a3),%a3
8:	dbra	%d4,7b
	swap	%d0			| last group: nothing comes in from the right
	clr.w	%d0
	lsl.l	%d5,%d0
	swap	%d0
	move.w	%d0,(%a3)
	addq.l	#2,%a0
	addq.l	#2,%a1
	dbra	%d7,6b

9:	movem.l	(%sp)+,%d2-%d7/%a2-%a3
	rts
