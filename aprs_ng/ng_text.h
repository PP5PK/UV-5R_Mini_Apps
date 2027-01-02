/* The fixed texts, packed. Made by text/pack.py: change text/pages.txt and text/symbols.txt, or this in the script. */
#ifndef NG_TEXT_H
#define NG_TEXT_H

#include <stdint.h>

/* the pages, in the order of pages.txt */
enum {
	H_BEACONS,
	H_STATION,
	H_MSGS,
	H_MSG,
	H_WRITE,
	H_SETUP,
	H_ALERTS,
	H_RADIO,
	H_CLOCK,
	H_PHONE,
	H_LEVEL,
	H_MAIN,
	P_BT,
	P_NO_STATION,
	P_NO_MESSAGE,
	P_CLOCK,
	P_STOP,
	P_CLOSE,
	P_TYPE,
	P_MODE,
	P_MODE_1,
	P_MODE_2,
	P_MODE_3,
	P_HINT,
	P_HINT_GRID,
	P_HINT_ADD,
	P_HINT_OVER,
	P_HINT_TO,
	P_WRONG,
	P_WRONG_GRID,
	P_WRONG_ADD,
	P_WRONG_OVER,
	P_WRONG_TO,
};
#define NG_DEPTH 12u

typedef struct {
	const uint8_t *at;
	uint8_t n, wait[NG_DEPTH];
} NgText;                                    /* { NG_PAGES } or { NG_SYMBOLS } starts at the first character */

extern const uint8_t NG_PAGES[], NG_SYMBOLS[];
char nt_next(NgText *t);                     /* 0: the end */
char nt_line(NgText *t, char *line);         /* up to what is returned: \n, \f at the end of a page, or 0 */

#endif
