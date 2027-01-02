/* Codes as in www.aprs.org/symbols/symbolsX.txt; the names are ours, 15 characters at most. They are in text/symbols.txt. */
#include "ng_symbol.h"
#include "ng_text.h"

void sy_get(unsigned at, char *s)
{
	NgText t = { NG_SYMBOLS, 0, { 0 } };

	while (nt_line(&t, s) && at)
		at--;
}

int sy_find(char table, char code)
{
	NgText t = { NG_SYMBOLS, 0, { 0 } };
	char s[SY_ROOM];

	if (table != '/')
		table = '\\';
	for (int i = 0; nt_line(&t, s); i++)
		if (s[0] == table && s[1] == code)
			return i;
	return -1;
}

unsigned sy_letter(unsigned at, unsigned digit)
{
	static const char FIRST[] = "ADGJMPTW[";     /* of the keys 2 to 9; [ comes after Z */
	char lo, hi, c, s[SY_ROOM];

	if (digit < 2u || digit > 9u || at >= SY_COUNT)
		return at;
	lo = FIRST[digit - 2u];
	hi = FIRST[digit - 1u];
	sy_get(at, s);
	c = s[SY_AT];
	c = c >= lo && c < hi - 1 ? (char)(c + 1) : lo;
	for (unsigned round = 0; round < 2u; round++, c = lo) {
		NgText t = { NG_SYMBOLS, 0, { 0 } };

		for (unsigned i = 0; nt_line(&t, s); i++)
			if (s[SY_AT] >= c && s[SY_AT] < hi)
				return i;
	}
	return at;
}
