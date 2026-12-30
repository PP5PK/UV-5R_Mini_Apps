/* The symbols of the APRS tables, by name. */
#ifndef NG_SYMBOL_H
#define NG_SYMBOL_H

typedef struct {
	char table, code;                    /* '/' the primary table, '\\' the alternate one, whose symbols take an overlay */
	char name[16];
} Symbol;
extern const Symbol SYMBOLS[];               /* in the order of the names */
extern const unsigned SYMBOL_COUNT;

/* Any other table is an overlay, 0-9 or A-Z, over a symbol of the alternate one. -1: it has no name here. */
int      sy_find(char table, char code);
/* Key 2 to 9 of a telephone: the first name with its next letter, from the one marked on. */
unsigned sy_letter(unsigned at, unsigned digit);

#endif
