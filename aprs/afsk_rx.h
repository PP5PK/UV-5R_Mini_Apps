/* Bell 202 (1200 / 2200 Hz, 1200 bits/s) out of the receiver's audio, for RX INPUT = AUDIO (0.3).
 *
 * No radio in here: the app feeds it from the capture interrupt and takes the bits out in its tick; the PC test does both.
 * 24 000 samples a second are halved to 12 000, 10 a bit. Two correlators one bit long give the strength of each tone.
 * AF_SL slicers compare the two with other weights of the high one, as stations send it louder or weaker, and each has a
 * bit clock of its own. What comes out is a level (1 the low tone, 0 the high one) and if it is in doubt. */
#ifndef APRS_AFSK_RX_H
#define APRS_AFSK_RX_H

#include <stdint.h>

#define AF_SL    5u
#define AF_RING  256u                    /* bytes, 4 symbols each: 0.85 s */
#define AF_LEVEL 1u
#define AF_DOUBT 2u

typedef struct {
	int32_t  odd, hx, hy;
	uint8_t  half, i10, i60, at;
	uint8_t  odd_lost;
	uint8_t  lost_for;                   /* samples of the correlators' ten that were lost, as a countdown */
	int16_t  p[4][10];
	int32_t  s[4];
	int32_t  pll[AF_SL];
	uint8_t  lvl[AF_SL];
	int32_t  peak;                       /* loudest since af_level() */
	volatile uint32_t wr[AF_SL];         /* symbols written and read */
	uint32_t rd[AF_SL];
	uint8_t  ring[AF_SL][AF_RING];
} Afrx;

void af_init(Afrx *a);
/* Samples as the firmware's capture gives them. lost: how many of these it had to make up (the interrupt came late). */
void af_feed(Afrx *a, const int16_t *x, unsigned n, unsigned lost);
/* The next symbol of a slicer, AF_LEVEL and AF_DOUBT; -1: none; -2: symbols were lost, start over. */
int  af_take(Afrx *a, unsigned sl);
/* The loudest sample since the last call, in steps of the converter. */
unsigned af_level(Afrx *a);

#endif
