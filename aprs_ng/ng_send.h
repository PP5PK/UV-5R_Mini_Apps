/* What goes out: the frame, its bits as the two tones, and the texts of a position and a message. */
#ifndef NG_SEND_H
#define NG_SEND_H

#include <stdint.h>

#define SN_FRAME 140u
#define SN_INFO  84u
enum { SN_DIRECT, SN_WIDE1, SN_WIDE12, SN_PATHS };

typedef struct {
	const uint8_t *f;
	uint16_t n, flags, at;               /* bytes in f; flags still to send; the byte that is on */
	uint8_t  bit, ones, tail, high;      /* high: 1200 Hz on now, else 2200 */
} Sender;

/* With its FCS; 0 if from is no callsign or info is too long. */
unsigned sn_frame(uint8_t f[SN_FRAME], const char *from, unsigned path, const char *info);
void     sn_start(Sender *s, const uint8_t *f, unsigned n, unsigned flags);
int      sn_next(Sender *s);             /* the next 1/1200 s: 1 for 1200 Hz, 0 for 2200 Hz, -1 at the end */

/* info has room for SN_INFO; text and message up to 60 */
void sn_position(char *info, int32_t lat, int32_t lon, char table, char code, const char *text);
void sn_message(char *info, const char *to, const char *text, const char *no);   /* no: "" for none */

#endif
