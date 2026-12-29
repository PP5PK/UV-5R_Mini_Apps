/* Bell 202 out of the receiver's audio. See afsk_rx.h. */
#include "afsk_rx.h"

/* One turn of 1200 Hz is 10 samples, eleven of 2200 Hz are 60. 1000 * cos; the sine is a quarter turn behind. */
static const int16_t C12[10] = { 1000, 809, 309, -309, -809, -1000, -809, -309, 309, 809 };
static const int16_t S12[10] = { 0, 588, 951, 951, 588, 0, -588, -951, -951, -588 };
static const int16_t COS60[60] = {
	1000, 995, 978, 951, 914, 866, 809, 743, 669, 588, 500, 407, 309, 208, 105, 0, -105, -208, -309, -407,
	-500, -588, -669, -743, -809, -866, -914, -951, -978, -995, -1000, -995, -978, -951, -914, -866, -809, -743, -669, -588,
	-500, -407, -309, -208, -105, 0, 105, 208, 309, 407, 500, 588, 669, 743, 809, 866, 914, 951, 978, 995 };
static const uint8_t WEIGHT[AF_SL] = { 6, 11, 16, 28, 48 };   /* of the high tone, in 16ths */

void af_init(Afrx *a)
{
	uint8_t *p = (uint8_t *)a;
	unsigned i;

	for (i = 0; i < sizeof *a; i++)
		p[i] = 0;
}

static int32_t mag(int32_t a, int32_t b)
{
	if (a < 0)
		a = -a;
	if (b < 0)
		b = -b;
	return a > b ? a + (b * 3 >> 3) : b + (a * 3 >> 3);
}

static void put(Afrx *a, unsigned k, unsigned v)
{
	uint32_t w = a->wr[k];
	uint8_t *b = &a->ring[k][w >> 2 & (AF_RING - 1u)];
	unsigned sh = (w & 3u) * 2u;

	*b = (uint8_t)((*b & ~(3u << sh)) | v << sh);
	a->wr[k] = w + 1u;
}

int af_take(Afrx *a, unsigned k)
{
	uint32_t r = a->rd[k], n = a->wr[k] - r;

	if (!n)
		return -1;
	if (n > AF_RING * 4u - 8u) {
		a->rd[k] = r + n;
		return -2;
	}
	a->rd[k] = r + 1u;
	return a->ring[k][r >> 2 & (AF_RING - 1u)] >> (r & 3u) * 2u & 3u;
}

unsigned af_level(Afrx *a)
{
	unsigned v = (unsigned)a->peak / 16u;

	a->peak = 0;
	return v;
}

/* One sample at 12 000 a second. */
static void sample(Afrx *a, int32_t v, int lost)
{
	int32_t y, q[4], m, s;
	unsigned k;

	/* High-pass, about 500 Hz: hum, tones below the voice and the capture's own drift. A lost sample is a silent one, and the
	 * filter goes on from where the audio comes back. */
	if (lost) {
		y = 0;
		a->hy = 0;
		a->lost_for = 11;
	} else {
		y = v - a->hx + a->hy - (a->hy >> 2);
		if (a->lost_for == 11u)
			y = 0;
		if (a->lost_for)
			a->lost_for--;
		y = y > 32000 ? 32000 : y < -32000 ? -32000 : y;
		a->hy = y;
		if (y > a->peak || -y > a->peak)
			a->peak = y < 0 ? -y : y;
	}
	a->hx = v;
	k = a->i60 * 11u % 60u;
	q[0] = y * C12[a->i10] >> 10;
	q[1] = y * S12[a->i10] >> 10;
	q[2] = y * COS60[k] >> 10;
	q[3] = y * COS60[k >= 15u ? k - 15u : k + 45u] >> 10;
	if (++a->i10 == 10u)
		a->i10 = 0;
	if (++a->i60 == 60u)
		a->i60 = 0;
	for (k = 0; k < 4u; k++) {
		a->s[k] += q[k] - a->p[k][a->at];
		a->p[k][a->at] = (int16_t)q[k];
	}
	if (++a->at == 10u)
		a->at = 0;
	m = mag(a->s[0], a->s[1]) * 16;
	s = mag(a->s[2], a->s[3]);
	for (k = 0; k < AF_SL; k++) {
		int32_t sw = s * WEIGHT[k], d = m - sw, was = a->pll[k];
		uint8_t l = d > 0;

		a->pll[k] = (int32_t)((uint32_t)was + 429496730u);   /* a tenth of a turn */
		if (was > 0 && a->pll[k] < 0)
			put(a, k, (l ? AF_LEVEL : 0u) | (a->lost_for || (d < 0 ? -d : d) < (m + sw) / 4 ? AF_DOUBT : 0u));
		if (l != a->lvl[k]) {
			a->lvl[k] = l;
			a->pll[k] -= a->pll[k] / 4;
		}
	}
}

void af_feed(Afrx *a, const int16_t *x, unsigned n, unsigned lost)
{
	unsigned i, from = n, to = n;

	/* The firmware repeats the last sample for those it lost, and its bass filter bends that a little: they are the run that
	 * changes least. */
	if (lost && n > 1u) {
		uint32_t best = 0xFFFFFFFFu, sum = 0;

		if (lost > n - 1u)
			lost = n - 1u;
		for (i = 1; i < n; i++) {
			int32_t d = x[i] - x[i - 1u];

			sum += (uint32_t)(d < 0 ? -d : d);
			if (i > lost) {
				d = x[i - lost] - x[i - lost - 1u];
				sum -= (uint32_t)(d < 0 ? -d : d);
			}
			if (i >= lost && sum < best) {
				best = sum;
				from = i - lost + 1u;
			}
		}
		to = from + lost;
	}
	for (i = 0; i < n; i++) {
		uint8_t l = i >= from && i < to;

		if (!a->half) {
			a->odd = x[i];
			a->odd_lost = l;
			a->half = 1;
			continue;
		}
		a->half = 0;
		sample(a, (a->odd + x[i]) / 2, l || a->odd_lost);
	}
}
