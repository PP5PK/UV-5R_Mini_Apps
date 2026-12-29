/* Bell 202 (1200 / 2200 Hz, 1200 bits/s) out of the receiver's audio, for RX INPUT = AUDIO (0.3).
 *
 * No radio in here: the app feeds it from the capture interrupt and takes the bits out in its tick; the PC test does both.
 * 24 000 samples a second are halved to 12 000, 10 a bit. Each tone is mixed down to zero and smoothed over 18 samples, which
 * gives its strength. AF_SL slicers compare the two with other weights of the high one, as stations send it louder or weaker,
 * and each has a bit clock of its own, set by where between two samples the tones crossed. What comes out is a level (1 the low tone, 0 the high one) and if it is in doubt. */
#ifndef APRS_AFSK_RX_H
#define APRS_AFSK_RX_H

#include <stdint.h>

#define AF_SL    8u
#define AF_RING  128u                    /* bytes, 4 symbols each: 0.42 s */
#define AF_TAPS  18u
#define AF_LEVEL 1u
#define AF_DOUBT 2u

typedef struct {
	int32_t  odd, hx, hy;
	uint8_t  half, i10, i60, at;
	uint8_t  odd_lost;
	uint8_t  lost_for;                   /* how long ago samples were lost, as a countdown */
	int16_t  p[4][AF_TAPS * 2u];         /* twice, so that the last 18 are always in a row */
	int32_t  pll[AF_SL], was[AF_SL];     /* bit clocks; the comparison at the sample before */
	uint8_t  lvl[AF_SL], lock[AF_SL];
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
