/* What an APRS packet says: who, where, how fast and which text. Written from the APRS Protocol Reference 1.0.1 and 1.2. */
#ifndef NG_PACKET_H
#define NG_PACKET_H

#include <stdint.h>

#define PK_CALL 10u                      /* PP5ABC-15 and its 0; an object's name is as long */
#define PK_TEXT 58u

enum { PK_OTHER = 0, PK_POSITION, PK_OBJECT, PK_STATUS, PK_MESSAGE, PK_WEATHER };

typedef struct {
	char    call[PK_CALL];               /* the station it is about, or the object */
	char    via[PK_CALL];                /* who we heard it from, "" if from the station itself */
	uint8_t kind;
	uint8_t has_pos, has_move, has_alt;
	uint8_t inet;                        /* an IGate brought it from the internet (third party) */
	char    table, code;                 /* the symbol */
	int32_t lat, lon;                    /* 1/100 minutes, north and east positive */
	uint16_t speed, course;              /* km/h, degrees */
	int32_t alt;                         /* m */
	char    to[PK_CALL];                 /* a message's addressee */
	char    text[PK_TEXT + 1u];          /* capitals, as the radio's font has no others */
} Packet;

/* f: a frame without its FCS. 0: not an APRS packet. */
int  pk_parse(const uint8_t *f, unsigned n, Packet *p);
/* The symbol in words, or 0. */
const char *pk_symbol(char table, char code);

/* m between two positions, and which way b is from a: 0 north, 1 northeast ... 7 northwest */
uint32_t pk_distance(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2, unsigned *way);
extern const char *const PK_WAYS[8];

#endif
