/* KISS from the phone, and the frames to send. See kiss.h. */
#include "kiss.h"

#include <stddef.h>

void *memcpy(void *to, const void *from, size_t n);

void kiss_init(Kiss *k)
{
	unsigned i;

	for (i = 0; i < sizeof *k; i++)
		((uint8_t *)k)[i] = 0;
	k->txdelay_ms = 300;                                   /* KISS 30 x 10 ms, as in aprs-pro */
	k->persist = 63;
	k->slot_ms = 100;                                      /* KISS 10 x 10 ms */
}

void kiss_parser_reset(Kiss *k)
{
	k->in = k->got = k->esc = k->over = k->bad = 0;
	k->n = 0;
}

uint16_t kiss_fcs(const uint8_t *p, unsigned n)
{
	uint16_t crc = 0xFFFFu;

	while (n--) {
		crc ^= *p++;
		for (int b = 0; b < 8; b++)
			crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0x8408u) : (uint16_t)(crc >> 1);
	}
	return (uint16_t)~crc;
}

static void finish(Kiss *k, KissData_t data, void *user)
{
	if (k->got && k->cmd == KISS_DATA && !k->bad && !k->esc && !k->over && k->n >= KISS_PAYLOAD_MIN)
		data(user, k->buf, k->n);
}

/* Queue one air frame (payload + FCS). Returns 0 when the queue is full. */
int kiss_queue(Kiss *k, const uint8_t *frame, unsigned n)
{
	uint8_t slot;

	if (k->qn >= KISS_AIR_SLOTS || n > KISS_AIR_MAX)
		return 0;
	slot = (uint8_t)((k->qh + k->qn) % KISS_AIR_SLOTS);
	memcpy(k->q[slot], frame, n);
	k->qlen[slot] = (uint16_t)n;
	k->qn++;
	return 1;
}

static void byte_in(Kiss *k, uint8_t b, KissData_t data, void *user)
{
	if (b == KISS_FEND) {
		if (k->in)
			finish(k, data, user);
		k->in = 1;
		k->got = k->esc = k->over = k->bad = 0;
		k->n = 0;
		return;
	}
	if (!k->in)
		return;
	if (!k->got) {
		k->cmd = (uint8_t)(b & 0x0Fu);
		k->got = 1;
		return;
	}
	if (b == KISS_FESC) {
		k->esc = 1;
		return;
	}
	if (k->esc) {
		if (b == KISS_TFEND)
			b = KISS_FEND;
		else if (b == KISS_TFESC)
			b = KISS_FESC;
		else
			k->bad = 1;
		k->esc = 0;
	}
	if (k->cmd != KISS_DATA)
		return;
	if (k->n >= KISS_PAYLOAD_MAX)
		k->over = 1;
	else
		k->buf[k->n++] = b;
}

void kiss_write(Kiss *k, const uint8_t *p, unsigned n, KissData_t data, void *user)
{
	while (n--)
		byte_in(k, *p++, data, user);
}

int kiss_pending(const Kiss *k)
{
	return k->qn;
}

unsigned kiss_take(Kiss *k, uint8_t *out, unsigned max)
{
	unsigned n;

	if (!k->qn)
		return 0;
	n = k->qlen[k->qh];
	if (n > max)
		return 0;
	memcpy(out, k->q[k->qh], n);
	k->qh = (uint8_t)((k->qh + 1u) % KISS_AIR_SLOTS);
	k->qn--;
	return n;
}

unsigned kiss_preamble_flags(uint16_t txdelay_ms)
{
	unsigned pre = ((uint32_t)txdelay_ms * 3u + 19u) / 20u;

	if (pre < 8u)
		pre = 8u;
	if (pre > 150u)
		pre = 150u;
	return pre;
}

int kiss_csma(const Kiss *k, int carrier, uint32_t now, uint32_t start,
              uint32_t *next, int roll)
{
	uint16_t slot = k->slot_ms ? k->slot_ms : 10u;

	if (carrier) {
		/* Busy: the slot timer starts again when the channel goes idle (aprs-pro kiss_ready). */
		*next = now + slot;
		return 0;
	}
	if ((int32_t)(now - *next) < 0)
		return 0;                          /* idle, but this slot has not passed yet */
	*next = now + slot;
	/* KISS: P(transmit) = (p + 1) / 256, so p = 255 always sends and p = 0 sends on 1 roll in 256 */
	if ((unsigned)(roll & 255) <= k->persist)
		return 1;
	/* Safety net: a clear channel for 10 s sends anyway, so persistence 0 cannot hold a frame. */
	return (uint32_t)(now - start) >= 10000u;
}
