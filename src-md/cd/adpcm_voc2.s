    .text

| MIT License
|
| Copyright (c) 2025 Victor Luchits

| Permission is hereby granted, free of charge, to any person obtaining a copy
| of this software and associated documentation files (the "Software"), to deal
| in the Software without restriction, including without limitation the rights
| to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
| copies of the Software, and to permit persons to whom the Software is
| furnished to do so, subject to the following conditions:

| The above copyright notice and this permission notice shall be included in all
| copies or substantial portions of the Software.

| THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
| IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
| FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
| AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
| LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
| OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
| SOFTWARE.

| IMA ADPCM decode routine optimized for 68000
| It takes in a mono datastream encoded to 4-bit entries, and outputs a stream of signed 8-bit or 16-bit samples.
|
| Written by: Victor Luchits, 2025-12
| Based on prior work by Mikael Kalms

| void adpcm_load_bytes_fast_voc2(sfx_adpcm_t *adpcm, uint8_t *wptr, uint32_t len)|
|------------------------------------------------------------------------------------
| This will decode a number of samples from the input stream, to the output stream.
|
| The input should be length/2 bytes large.
|
.global adpcm_load_bytes_fast_voc2
adpcm_load_bytes_fast_voc2:
		movem.l	d2-d6/a2-a4,-(sp)

		move.l	36(sp),a0		| adpcm state pointer
		move.l	40(sp),a1		| write pointer
		move.l	44(sp),d6		| length in samples
		lsr.l	#2,d6
		subq.w	#1,d6

		move.l	0(a0),a3		| read pointer
		move.w	4(a0),d2		| index, 0-255
		move.w	6(a0),d5		| value

		lea	adpcm_voc2_steps_indices,a2
		lea	pcm_u8_to_sm_lut,a4

		moveq	#0,d1
		moveq	#12,d3			| 2-bit code * 4
		move.w	#255,d4

sampleVOC2Quad:
		move.b	(a3)+,d1		| 8

		move.b	d1,d0			| 4
		lsr.b	#4,d0			| 14
		and.w	d3,d0			| 4
		add.w	d2,d0			| 4
		add.b	3(a2,d0.w),d2	| 14		| next index, wraps at 256
		add.w	(a2,d0.w),d5	| 14		| value + delta
		cmp.w	d4,d5			| 4
		bhi.s	clampVOC20		| 8 (not taken)	| below 0 or above 255
clampVOC20Done:
		move.b	(a4,d5.w),(a1)	| 18

		move.b	d1,d0			| 4
		lsr.b	#2,d0			| 10
		and.w	d3,d0			| 4
		add.w	d2,d0			| 4
		add.b	3(a2,d0.w),d2	| 14		| next index, wraps at 256
		add.w	(a2,d0.w),d5	| 14		| value + delta
		cmp.w	d4,d5			| 4
		bhi.s	clampVOC21		| 8 (not taken)	| below 0 or above 255
clampVOC21Done:
		move.b	(a4,d5.w),2(a1)	| 22

		move.b	d1,d0			| 4
		and.w	d3,d0			| 4
		add.w	d2,d0			| 4
		add.b	3(a2,d0.w),d2	| 14		| next index, wraps at 256
		add.w	(a2,d0.w),d5	| 14		| value + delta
		cmp.w	d4,d5			| 4
		bhi.s	clampVOC22		| 8 (not taken)	| below 0 or above 255
clampVOC22Done:
		move.b	(a4,d5.w),4(a1)	| 22

		add.w	d1,d1			| 4
		add.w	d1,d1			| 4
		and.w	d3,d1			| 4
		add.w	d2,d1			| 4
		add.b	3(a2,d1.w),d2	| 14		| next index, wraps at 256
		add.w	(a2,d1.w),d5	| 14		| value + delta
		cmp.w	d4,d5			| 4
		bhi.s	clampVOC23		| 8 (not taken)	| below 0 or above 255
clampVOC23Done:
		move.b	(a4,d5.w),6(a1)	| 22

		addq.w	#8,a1			| 8
		dbf	d6,sampleVOC2Quad	| 10
								| = 346 per quad

		move.l	a3,0(a0)
		move.w	d2,4(a0)
		move.w	d5,6(a0)

		movem.l	(sp)+,d2-d6/a2-a4
		rts

clampVOC20:
		tst.w	d5				| 4			| negative, or above 255?
		spl	d5					| 4 or 6	| 4 if negative, 6 if above 255
		and.w	d4,d5			| 4			| 255 if too high, 0 if negative
		bra.s	clampVOC20Done	| 10
								| = 22 negative, 24 too high

clampVOC21:
		tst.w	d5				| 4			| negative, or above 255?
		spl	d5					| 4 or 6
		and.w	d4,d5			| 4			| 255 if too high, 0 if negative
		bra.s	clampVOC21Done	| 10
								| = 22 or 24

clampVOC22:
		tst.w	d5				| 4			| negative, or above 255?
		spl	d5					| 4 or 6
		and.w	d4,d5			| 4			| 255 if too high, 0 if negative
		bra.s	clampVOC22Done	| 10
								| = 22 or 24

clampVOC23:
		tst.w	d5				| 4			| negative, or above 255?
		spl	d5					| 4 or 6
		and.w	d4,d5			| 4			| 255 if too high, 0 if negative
		bra.s	clampVOC23Done	| 10
								| = 22 or 24
