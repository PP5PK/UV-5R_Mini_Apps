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

typedef struct {                         /* what a message says, with PK_MESSAGE */
	char    text[68];
	char    no[6];                       /* its number, "" if it wants no answer; or the number that is answered. The newer
	                                      * numbers are AB} or AB}CD: the ACK repeats all of it */
	uint8_t reply;                       /* not a message but the answer to one: 1 ack, 2 rej */
} PkMessage;

/* f: a frame without its FCS. 0: not an APRS packet. */
int  pk_parse(const uint8_t *f, unsigned n, Packet *p, PkMessage *m);

/* The frequency that a beacon or a message gives to talk on: "146.520MHz T088 +060" as in the APRS frequency specification, also as the name of an
 * object; or in free text, "QRV 146.520". Frequencies in 10 Hz. 0: none, or only skip. */
typedef struct {
	uint32_t rx, tx;                     /* tx: 0 if it is the same */
	uint8_t  tone, both;                 /* CTCSS, the whole Hz, 0: none; both: on receive too */
} PkQsy;
int  pk_qsy(const char *name, const char *text, uint32_t skip, PkQsy *q);   /* name: of an object, or "" */

/* m between two positions, and which way b is from a: 0 north, 1 northeast ... 7 northwest */
uint32_t pk_distance(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2, unsigned *way);
extern const char PK_WAYS[8][10];

/* A Maidenhead locator of 6 or 8 characters: the middle of its square. 0: not one. */
int  pk_from_grid(const char *grid, int32_t *lat, int32_t *lon);
void pk_to_grid(char out[7], int32_t lat, int32_t lon);

#endif
