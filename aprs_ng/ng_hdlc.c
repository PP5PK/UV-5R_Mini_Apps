#include "ng_hdlc.h"

static uint16_t shift(uint16_t c)
{
	return (uint16_t)(c & 1u ? c >> 1 ^ 0x8408u : c >> 1);
}

uint16_t hd_fcs(const uint8_t *p, unsigned n)
{
	uint16_t c = 0xFFFFu;

	while (n--) {
		c ^= *p++;
		for (unsigned i = 0; i < 8u; i++)
			c = shift(c);
	}
	return (uint16_t)~c;
}

void hd_init(Hdlc *h)
{
	uint8_t *p = (uint8_t *)h;

	for (unsigned i = 0; i < sizeof *h; i++)
		p[i] = 0;
}

static int call_letter(unsigned c)
{
	return c - 'A' < 26u || c - '0' < 10u || c == ' ';
}

int hd_is_aprs(const uint8_t *p, unsigned n)
{
	unsigned at = 0, count = 0;

	for (;;) {
		if (at + 7u > n || count == 10u)
			return 0;
		for (unsigned i = 0; i < 6u; i++) {
			unsigned c = p[at + i];

			if (c & 1u || !call_letter(c >> 1))
				return 0;
		}
		at += 7u;
		count++;
		if (p[at - 1u] & 1u)
			break;
	}
	if (count < 2u || at + 3u > n || (p[at] & 0xEFu) != 0x03u || p[at + 1u] != 0xF0u)
		return 0;
	for (at += 2u; at < n; at++)
		if (p[at] < 0x1Cu && p[at] != '\t' && p[at] != '\n' && p[at] != '\r')
			return 0;
	return 1;
}

/* A wrong level spoils two NRZI bits, its own and the next. */
static void flip(Hdlc *h, unsigned at)
{
	for (unsigned i = at; i < at + 2u && i < h->bits; i++)
		h->b[i >> 3] ^= (uint8_t)(1u << (i & 7u));
}

/* The FCS is linear: each wrong bit changes it by a value that depends only on how far from the end it is. So walk back from
 * the last data bit once, note what each doubtful level would do, and look for one or two that explain the error. */
static int mend(Hdlc *h, unsigned n, uint16_t error)
{
	uint16_t does[HD_DOUBTS], v = 0x8408u;
	unsigned data = (n - 2u) * 8u, i, k;

	if (!h->nd)
		return 0;
	for (k = 0; k < h->nd; k++) {
		does[k] = 0;
		for (i = h->doubt[k]; i < h->doubt[k] + 2u; i++)
			if (i >= data && i < data + 16u)
				does[k] ^= (uint16_t)(1u << (i - data));
	}
	for (i = data; i-- > 0;) {
		for (k = 0; k < h->nd; k++)
			if (h->doubt[k] == i || h->doubt[k] + 1u == i)
				does[k] ^= v;
		v = shift(v);
	}
	for (i = 0; i < h->nd; i++)
		for (k = i; k < h->nd; k++) {
			if ((k == i ? does[i] : (uint16_t)(does[i] ^ does[k])) != error)
				continue;
			flip(h, h->doubt[i]);
			if (k != i)
				flip(h, h->doubt[k]);
			if (hd_is_aprs(h->b, n - 2u))
				return 1;
			flip(h, h->doubt[i]);
			if (k != i)
				flip(h, h->doubt[k]);
		}
	return 0;
}

static HdEvent ended(Hdlc *h, int try, unsigned *len)
{
	/* the flag's first seven bits, up to its last 1, were taken for data */
	unsigned bits = h->bits, n;
	uint16_t error;

	if (bits < HD_MIN * 8u + 7u || (bits - 7u) & 7u)
		return HD_NONE;
	h->bits = (uint16_t)(bits - 7u);
	n = h->bits >> 3;
	error = (uint16_t)(hd_fcs(h->b, n - 2u) ^ (h->b[n - 2u] | h->b[n - 1u] << 8));
	*len = n - 2u;
	if (!error)
		return hd_is_aprs(h->b, n - 2u) ? HD_FRAME : HD_NONE;
	while (h->nd && h->doubt[h->nd - 1u] >= h->bits)
		h->nd--;
	if (try && mend(h, n, error))
		return HD_MENDED;
	return h->synced ? HD_BAD : HD_NONE;
}

HdEvent hd_symbol(Hdlc *h, unsigned level, unsigned doubt, int try, unsigned *len)
{
	unsigned bit = level == h->level;    /* NRZI: no change is a 1 */
	HdEvent e = HD_NONE;

	h->level = (uint8_t)level;
	if (h->since < 0xFFFFu)
		h->since++;
	if (!bit) {
		unsigned ones = h->ones;

		h->ones = 0;
		if (ones == 5u)
			return HD_NONE;              /* a stuffed bit */
		if (ones == 6u) {                /* a flag */
			if (h->open)
				e = ended(h, try, len);
			h->flags = (uint8_t)(h->since == 8u ? h->flags < 255u ? h->flags + 1u : 255u : 1u);
			if (h->flags >= HD_SYNC)
				h->synced = 1;
			h->since = 0;
			h->open = 1;
			h->bits = 0;
			h->nd = 0;
			return e;
		}
	} else if (++h->ones >= 7u) {        /* never in a frame */
		h->ones = 7u;
		h->open = h->synced = h->flags = 0;
		return HD_NONE;
	}
	if (!h->open)
		return HD_NONE;
	if (h->bits >= HD_MAX * 8u) {
		h->open = h->synced = 0;
		return HD_NONE;
	}
	if (doubt && h->nd < HD_DOUBTS)
		h->doubt[h->nd++] = h->bits;
	if (!(h->bits & 7u))
		h->b[h->bits >> 3] = 0;
	h->b[h->bits >> 3] |= (uint8_t)(bit << (h->bits & 7u));
	h->bits++;
	return HD_NONE;
}
