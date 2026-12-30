/* What goes out: the frame, its bits as the two tones, and the texts of a position and a message. */
#ifndef NG_SEND_H
#define NG_SEND_H

#include <stdint.h>

#define SN_FRAME 140u
#define SN_INFO  84u
#define SN_HOPS  4u                      /* digipeaters in a path */
#define SN_PATH  (SN_HOPS * 10u)         /* room for them, a comma between two, and the 0 */

typedef struct {
	const uint8_t *f;
	uint16_t n, flags, at;               /* bytes in f; flags still to send; the byte that is on */
	uint8_t  bit, ones, tail, high;      /* high: 1200 Hz on now, else 2200 */
} Sender;

/* A path as typed, with spaces or commas, to one as "WIDE1-1,WIDE2-1"; "" for none. 0: not a path, and out is "". */
int      sn_path(char out[SN_PATH], const char *typed);
/* With its FCS; 0 if from is no callsign or info is too long. path: from sn_path. */
unsigned sn_frame(uint8_t f[SN_FRAME], const char *from, const char *path, const char *info);
void     sn_start(Sender *s, const uint8_t *f, unsigned n, unsigned flags);
int      sn_next(Sender *s);             /* the next 1/1200 s: 1 for 1200 Hz, 0 for 2200 Hz, -1 at the end */

/* info has room for SN_INFO; text and message up to 60 */
void sn_position(char *info, int32_t lat, int32_t lon, char table, char code, const char *text);
void sn_message(char *info, const char *to, const char *text, const char *no);   /* no: "" for none */

#endif
