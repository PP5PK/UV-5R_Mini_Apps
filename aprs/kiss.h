/* The phone's side of KISS, and the queue of frames to send with its channel access. No radio and no Bluetooth in here.
 * Since 0.3 the phone only gives its position: its frames are read, never sent, and its KISS settings are ignored.
 */
#ifndef APRS_KISS_KISS_H
#define APRS_KISS_KISS_H

#include <stdint.h>

#define KISS_FEND  0xC0u
#define KISS_FESC  0xDBu
#define KISS_TFEND 0xDCu
#define KISS_TFESC 0xDDu

#define KISS_DATA     0x00u
#define KISS_PAYLOAD_MAX 330u                              /* bytes before the FCS (full AX.25 v2.2) */
#define KISS_PAYLOAD_MIN 15u                               /* two addresses + control (AX.25 S/U frames) */
#define KISS_AIR_MAX     (KISS_PAYLOAD_MAX + 2u)
#define KISS_AIR_SLOTS   4u
typedef void (*KissData_t)(void *user, const uint8_t *frame, unsigned n);   /* a frame of the phone, without FCS */

typedef struct {
	uint16_t txdelay_ms;
	uint8_t  persist;
	uint16_t slot_ms;
	uint8_t  in, got, esc, over, bad;
	uint8_t  cmd;
	uint16_t n;
	uint8_t  buf[KISS_AIR_MAX];                        /* the phone's frame being read */
	uint8_t  qh, qn;
	uint16_t qlen[KISS_AIR_SLOTS];
	uint8_t  q[KISS_AIR_SLOTS][KISS_AIR_MAX];
} Kiss;

void     kiss_init(Kiss *k);
void     kiss_parser_reset(Kiss *k);
uint16_t kiss_fcs(const uint8_t *p, unsigned n);
/* Bytes from the phone; data gets each whole frame. */
void     kiss_write(Kiss *k, const uint8_t *p, unsigned n, KissData_t data, void *user);
int      kiss_pending(const Kiss *k);
/* Queue one air frame (payload + FCS), for frames this app builds itself. 0 if the queue is full. */
int      kiss_queue(Kiss *k, const uint8_t *frame, unsigned n);
/* One queued air frame, including FCS. 0 if the queue is empty or max is short. */
unsigned kiss_take(Kiss *k, uint8_t *out, unsigned max);
/* Flags before the frame. 1 flag is 8 bits at 1200 bit/s, about 6.7 ms. */
unsigned kiss_preamble_flags(uint16_t txdelay_ms);
/* 1: key the transmitter. roll is 0..255. *next is the following CSMA check. */
int      kiss_csma(const Kiss *k, int carrier, uint32_t now, uint32_t start,
                   uint32_t *next, int roll);

#endif
