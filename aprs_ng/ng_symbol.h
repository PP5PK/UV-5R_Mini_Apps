/* The symbols of the APRS tables, by name. */
#ifndef NG_SYMBOL_H
#define NG_SYMBOL_H

#define SY_COUNT 144u
#define SY_NAME  16u                     /* room for a name and its 0 */

/* The one at this place, in the order of the names: [0] is its table, '/' the primary one or '\\' the alternate one, whose symbols take an
 * overlay, and [1] its code. name: for its name, or 0. */
const char *sy_get(unsigned at, char *name);
/* Any other table is an overlay, 0-9 or A-Z, over a symbol of the alternate one. -1: it has no name here. */
int         sy_find(char table, char code);
/* Key 2 to 9 of a telephone: the first name with its next letter, from the one marked on. */
unsigned    sy_letter(unsigned at, unsigned digit);

#endif
