/* AX.25 frames out of the levels of one slicer: NRZI, flags, bit stuffing, FCS, and mending of the levels in doubt. */
#ifndef NG_HDLC_H
#define NG_HDLC_H

#include <stdint.h>

#define HD_MAX    330u                   /* bytes of a frame with its FCS: 10 addresses, 2, 256 of text, 2 */
#define HD_MIN    18u
#define HD_DOUBTS 16u                    /* of a frame, the first ones */
#define HD_SYNC   4u                     /* flags in a row that make a transmission: noise does not */

typedef struct {
	uint8_t  level, ones, flags;
	uint8_t  open;                       /* between two flags */
	uint8_t  synced;                     /* HD_SYNC flags were heard, and nothing impossible since */
	uint8_t  nd;
	uint16_t since;                      /* bits since the last flag */
	uint16_t bits;
	uint16_t doubt[HD_DOUBTS];           /* where in the frame */
	uint8_t  b[HD_MAX];
} Hdlc;

typedef enum { HD_NONE = 0, HD_FRAME, HD_MENDED, HD_BAD } HdEvent;

void     hd_init(Hdlc *h);
/* One symbol. mend: try the doubtful ones. HD_FRAME, HD_MENDED: h->b has *len bytes without the FCS, until the next call.
 * HD_BAD: a frame of whole bytes that ended with a flag, while synced, but with a wrong FCS. */
HdEvent  hd_symbol(Hdlc *h, unsigned level, unsigned doubt, int mend, unsigned *len);
uint16_t hd_fcs(const uint8_t *p, unsigned n);
/* Two or more good addresses, control and PID of an APRS frame, and a text without strange control characters. */
int      hd_is_aprs(const uint8_t *p, unsigned n);

#endif
