/* gcc -Wall -Wextra -fsanitize=address,undefined -o /tmp/ph -I.. phone_test.c ../ng_phone.c && /tmp/ph */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ng_phone.h"
static int done, bad; static uint32_t got_time;
static unsigned make(uint8_t *d, unsigned age, int32_t lat, int32_t lon, const char *call)
{
	unsigned c = (unsigned)strlen(call), n = 0;
	d[n++] = (uint8_t)(15 + c); d[n++] = 0xFF; d[n++] = 0xFF; d[n++] = 0xFF; d[n++] = 'N'; d[n++] = 'G'; d[n++] = 1; d[n++] = (uint8_t)age;
	for (int i = 0; i < 4; i++) d[n++] = (uint8_t)((uint32_t)lat >> 8 * i);
	for (int i = 0; i < 4; i++) d[n++] = (uint8_t)((uint32_t)lon >> 8 * i);
	memcpy(d + n, call, c); return n + c;
}
static void want(const char *w, const uint8_t *d, unsigned n, const char *mine, int r, int32_t lat, int32_t lon)
{
	int32_t a = 0, b = 0; uint32_t t = 9; uint8_t *copy = malloc(n + !n); memcpy(copy, d, n); int g = ph_heard(copy, n, mine, &a, &b, &t); free(copy); got_time = t; done++;
	if (g != r || (r == PH_POSITION && (a != lat || b != lon))) { bad++; printf("WRONG %s: %d %d %d\n", w, g, (int)a, (int)b); }
}
int main(void)
{
	uint8_t d[64]; unsigned n = make(d, 3, -2611167, -4980166, "PP5PK");
	printf("%u bytes:", n); for (unsigned i = 0; i < n; i++) printf(" %02X", d[i]); puts("");
	want("mine", d, n, "PP5PK-7", PH_POSITION, -156670, -298810); want("no SSID", d, n, "PP5PK", PH_POSITION, -156670, -298810); want("longer", d, n, "PP5PKA", PH_OTHER, 0, 0); want("shorter", d, n, "PP5P-7", PH_OTHER, 0, 0); want("none", d, n, "", PH_OTHER, 0, 0);
	for (unsigned k = 0; k < n; k++) want("cut", d, k, "PP5PK", PH_NONE, 0, 0);
	n = make(d, 45, 9000000, 18000000, "AB1CDE"); want("the end of the world", d, n, "AB1CDE-15", PH_POSITION, 540000, 1080000); want("31 at most", d, n <= 31 ? n : 0, "AB1CDE", PH_POSITION, 540000, 1080000);
	n = make(d, 46, 1, 1, "K1A"); want("old", d, n, "K1A", PH_OLD, 0, 0); n = make(d, 0, 0, 0, "K1A"); want("0, 0", d, n, "K1A", PH_OLD, 0, 0); n = make(d, 0, 9000001, 0, "K1A"); want("no such place", d, n, "K1A", PH_OLD, 0, 0); n = make(d, 0, (int32_t)0x80000000, 0, "K1A"); want("lowest", d, n, "K1A", PH_OLD, 0, 0);
	n = make(d, 0, 50, -50, "AB"); want("short callsign", d, n, "AB", PH_NONE, 0, 0); n = make(d, 0, 50, -50, "K1A"); d[6] = 2; want("version 2", d, n, "K1A", PH_NONE, 0, 0);
	{ uint8_t e[64] = { 2, 1, 6 }; n = make(e + 3, 0, 50, -50, "K1A") + 3; want("after others", e, n, "K1A", PH_POSITION, 3, -3); e[0] = 0; want("empty", e, n, "K1A", PH_NONE, 0, 0); }
	/* the clock, before or after it */
	{ uint8_t e[64] = { 7, 0xFF, 0xFE, 0xFF, 0x78, 0x56, 0x34, 0x6B }; n = make(e + 8, 0, 50, -50, "AB1CDE") + 8;
	  want("time first", e, n, "AB1CDE-7", PH_POSITION, 3, -3); if (got_time != 0x6B345678u) { bad++; puts("WRONG time"); } want("31 with the time", e, n <= 31 ? n : 0, "AB1CDE", PH_POSITION, 3, -3);
	  want("not my phone", e, n, "K1A", PH_OTHER, 0, 0); if (got_time) { bad++; puts("WRONG time of another"); }
	  uint8_t g[64]; n = make(g, 99, 50, -50, "K1A"); memcpy(g + n, e, 8); want("time after", g, n + 8, "K1A", PH_OLD, 0, 0); if (got_time != 0x6B345678u) { bad++; puts("WRONG time after"); }
	  want("cut in the time", g, n + 7, "K1A", PH_OLD, 0, 0); if (got_time) { bad++; puts("WRONG cut time"); } want("time alone", e, 8, "K1A", PH_NONE, 0, 0); if (got_time) { bad++; puts("WRONG time alone"); } }
	srand(4);
	for (int i = 0; i < 300000; i++) { uint8_t r[31]; unsigned l = (unsigned)rand() % 32; int32_t a, b; uint32_t t; if (rand() % 2) { l = make(r, (unsigned)rand() % 60, rand() - rand(), rand() - rand(), "K1A"); r[rand() % l] = (uint8_t)rand(); } else for (unsigned j = 0; j < l; j++) r[j] = (uint8_t)rand();
		uint8_t *c = malloc(l + 1); memcpy(c, r, l); c = realloc(c, l ? l : 1); int g = ph_heard(c, l, "K1A-9", &a, &b, &t); free(c); done++; if (g == PH_POSITION && (a < -540000 || a > 540000 || b < -1080000 || b > 1080000)) { bad++; puts("WRONG range"); } }
	printf("%d checks, %d wrong\n", done, bad); return bad != 0;
}
