| MIDI music player: Timer A interrupt (see midi_out.cpp; this file is midi_irq.S).
|
| The block from mo_block_start to mo_block_end is copied into global memory
| (it runs in interrupts while other processes are active under MiNT), so all
| references inside it are PC-relative.
|
| The timer runs only while needed: stopped and with an empty ring, the
| handler switches it off (plat_music_play / plat_music_stop switch it on).
|
| Each interrupt sends at most one byte from the ring to the MIDI ACIA (when
| it can take one) and, while playing, counts down to the next event. Event
| stream (built by midi_out.cpp), from mo_start on:
|   wait.w                    timer ticks to the first event
|   { len.b data[len] wait.w } ... wait = ticks to the next event (0: at once)
|   $ff                       end: go back to the start (the song loops)
| Words are big-endian and may sit at odd addresses.

	.equ	ACIA_CTRL, 0xfffffc04
	.equ	ACIA_DATA, 0xfffffc06
	.equ	MFP_ISRA, 0xfffffa0f

	.text
	.even
	.globl	_mo_block_start, _mo_block_end, _mo_handler
	.globl	_mo_ticks, _mo_sent, _mo_log, _mo_logmax, _mo_head, _mo_tail, _mo_playing, _mo_count, _mo_pos, _mo_start, _mo_ring

_mo_block_start:
	.ascii	"XBRA"
	.ascii	"SCPM"
	.long	0
_mo_handler:
	movem.l	%d0-%d2/%a0-%a2,-(%sp)
	lea	_mo_ticks(%pc),%a0
	addq.l	#1,(%a0)		| for the profile
	lea	_mo_ring(%pc),%a2
	| one byte from the ring
	moveq	#0,%d0
	move.b	_mo_head(%pc),%d0
	cmp.b	_mo_tail(%pc),%d0
	beq.s	1f
	btst	#1,ACIA_CTRL.w		| transmit register empty?
	beq.s	1f
	move.b	(%a2,%d0.w),ACIA_DATA.w
	move.l	_mo_log(%pc),%d1	| test log (MIDILOG.ON): tick and byte
	beq.s	8f
	move.l	_mo_sent(%pc),%d2
	cmp.l	_mo_logmax(%pc),%d2
	bcc.s	8f
	movea.l	%d1,%a1
	mulu.w	#5,%d2
	adda.l	%d2,%a1
	move.l	_mo_ticks(%pc),%d1
	move.b	%d1,3(%a1)
	lsr.l	#8,%d1
	move.b	%d1,2(%a1)
	lsr.l	#8,%d1
	move.b	%d1,1(%a1)
	lsr.l	#8,%d1
	move.b	%d1,(%a1)
	move.b	(%a2,%d0.w),4(%a1)
8:	lea	_mo_sent(%pc),%a0
	addq.l	#1,(%a0)
	lea	_mo_head(%pc),%a0
	addq.b	#1,(%a0)
1:	tst.b	_mo_playing(%pc)
	bne.s	7f
	move.b	_mo_head(%pc),%d0	| stopped: switch the timer off once
	cmp.b	_mo_tail(%pc),%d0	| the ring is empty
	bne.s	9f
	bclr	#5,0xfffffa07.w		| IERA: Timer A off
	bra.s	9f
7:	lea	_mo_count(%pc),%a1
	subq.l	#1,(%a1)
	bne.s	9f
	movea.l	_mo_pos(%pc),%a0
2:	moveq	#0,%d0
	move.b	(%a0)+,%d0		| event length
	cmp.b	#0xff,%d0
	bne.s	4f
	movea.l	_mo_start(%pc),%a0	| end of the song: loop
	bra.s	6f
4:	moveq	#0,%d1
	move.b	_mo_tail(%pc),%d1
	bra.s	5f
3:	move.b	(%a0)+,(%a2,%d1.w)	| into the ring (256 bytes, wraps)
	addq.b	#1,%d1
5:	dbra	%d0,3b
	lea	_mo_tail(%pc),%a1
	move.b	%d1,(%a1)
6:	moveq	#0,%d1			| wait to the next event
	move.b	(%a0)+,%d1
	lsl.w	#8,%d1
	move.b	(%a0)+,%d1
	tst.w	%d1
	beq.s	2b
	lea	_mo_count(%pc),%a1
	move.l	%d1,(%a1)
	lea	_mo_pos(%pc),%a1
	move.l	%a0,(%a1)
9:	movem.l	(%sp)+,%d0-%d2/%a0-%a2
	move.b	#0xdf,MFP_ISRA.w	| end of interrupt: clear in-service bit 5 (Timer A)
	rte

	.even
_mo_ticks:	.long	0		| interrupts so far (profile)
_mo_sent:	.long	0		| bytes sent (profile)
_mo_log:	.long	0		| test log buffer or 0
_mo_logmax:	.long	0		| entries it holds
_mo_count:	.long	0		| ticks to the next event
_mo_pos:	.long	0		| next event
_mo_start:	.long	0		| stream start (the first wait)
_mo_head:	.byte	0		| ring: next byte to send
_mo_tail:	.byte	0		| ring: next free place
_mo_playing:	.byte	0
	.even
_mo_ring:	.space	256
_mo_block_end:


| Termination vector (etv_term, plain TOS only): stops the timer when the
| program ends in any way (also after bombs), then chains on.
	.globl	_mo_term_stub, _mo_term_old
	.even
	.ascii	"XBRA"
	.ascii	"SCPM"
_mo_term_old:
	.long	0
_mo_term_stub:
	movem.l	%d0-%d7/%a0-%a6,-(%sp)
	jsr	_mo_kill_super
	movem.l	(%sp)+,%d0-%d7/%a0-%a6
	move.l	_mo_term_old,-(%sp)
	tst.l	(%sp)
	bne.s	1f
	addq.l	#4,%sp
1:	rts
