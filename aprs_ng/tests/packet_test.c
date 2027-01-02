/* gcc -Wall -Wextra -o /tmp/pt -I.. packet_test.c ../ng_packet.c -lm && /tmp/pt */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ng_packet.h"

static int bad, done;
static uint8_t f[400];
static PkMessage m;

static unsigned adr(uint8_t *to, const char *c, int last, int used)
{
	unsigned i = 0, s = 0;
	for (; i < 6 && *c && *c != '-'; i++) to[i] = (uint8_t)(*c++ << 1);
	for (; i < 6; i++) to[i] = ' ' << 1;
	if (*c == '-') s = (unsigned)atoi(c + 1);
	to[6] = (uint8_t)(0x60 | s << 1 | last | (used ? 0x80 : 0));
	return 7;
}
static Packet go(const char *from, const char *to, const char *via, const char *info)
{
	static Packet p;
	unsigned n = adr(f, to, 0, 0);
	n += adr(f + n, from, !via, 0);
	if (via) n += adr(f + n, via, 1, 1);
	f[n++] = 3; f[n++] = 0xF0;
	memcpy(f + n, info, strlen(info)); n += (unsigned)strlen(info);
	if (!pk_parse(f, n, &p, &m)) memset(&p, 0, sizeof p);
	return p;
}
static void is(const char *what, long got, long want) { done++; if (got != want) { bad++; printf("WRONG %s: %ld, not %ld\n", what, got, want); } }
static void eq(const char *what, const char *got, const char *want) { done++; if (strcmp(got, want)) { bad++; printf("WRONG %s: '%s', not '%s'\n", what, got, want); } }

int main(void)
{
	Packet p = go("PP5ABC-9", "APRS", "PY5GHI-1", "!2606.75S/04948.10W>088/036/A=002690 indo para Curitiba");
	eq("call", p.call, "PP5ABC-9"); eq("via", p.via, "PY5GHI-1"); is("lat", p.lat, -156675); is("lon", p.lon, -298810);
	is("course", p.course, 88); is("speed", p.speed, 67); is("alt", p.alt, 820); eq("text", p.text, "INDO PARA CURITIBA"); is("car", p.code, '>');
	p = go("PP5PK-10", "APDW18", "WIDE2", "}PP5MFA-1>APRS,TCPIP,PP5PK-10*:=2607.00S/04949.00W#Repetidora S\xc3\xa3o Jos\xc3\xa9");
	eq("inner call", p.call, "PP5MFA-1"); eq("inner via", p.via, "PP5PK-10"); is("inet", p.inet, 1); is("inner lat", p.lat, -156700); eq("accents", p.text, "REPETIDORA SAO JOSE");
	p = go("N0CALL", "APRS", 0, "=/5L!!<*e7>7P[");                       /* the reference's own: 49.5 N, 72.75 W */
	is("packed lat", p.lat, 297000); is("packed lon", p.lon, -436500); is("packed course", p.course, 88); is("packed speed", p.speed, 67); eq("no via", p.via, "");
	p = go("N0CALL-7", "S32UVT", 0, "`(_fn\"Oj/]TEST=");                  /* the reference's own: 33 25.64 N, 112 07.74 W */
	is("mic-e lat", p.lat, 200564); is("mic-e lon", p.lon, -672774); is("mic-e speed", p.speed, 37); is("mic-e course", p.course, 251); is("mic-e symbol", p.code, 'j'); eq("mic-e text", p.text, "TEST=");
	p = go("PP5PK-10", "APDW18", 0, "}PY5CC-7>S32UVT,TCPIP,PP5PK-10*:`(_fn\"Oj/]\"4T}OLA");
	eq("inner mic-e", p.call, "PY5CC-7"); is("inner mic-e lat", p.lat, 200564); is("mic-e alt", p.alt, 61); eq("inner mic-e text", p.text, "OLA");
	p = go("N0CALL", "APRS", 0, ";LEADER   *092345z4903.50N/07201.75W>088/036");
	eq("object", p.call, "LEADER"); eq("object from", p.via, "N0CALL"); is("object lat", p.lat, 294350); is("object kind", p.kind, PK_OBJECT);
	p = go("N0CALL", "APRS", 0, ")AID #2!4903.50N/07201.75WA"); eq("item", p.call, "AID #2"); is("item lon", p.lon, -432175);
	p = go("N0CALL", "APRS", 0, "@092345z4903.50N/07201.75W_220/004g005t077"); is("weather", p.kind, PK_WEATHER); is("wind is no course", p.has_move, 0);
	p = go("PP5ABC", "APRS", 0, ":PP5PK-7  :CHEGO AS 18H{12"); is("message", p.kind, PK_MESSAGE); eq("to", p.to, "PP5PK-7"); eq("message text", p.text, "MESSAGE TO PP5PK-7");
	eq("what it says", m.text, "CHEGO AS 18H"); eq("its number", m.no, "12"); is("no answer", m.reply, 0);
	go("PP5ABC", "APRS", 0, ":PP5PK-7  :ack12"); is("ack", m.reply, 1); go("PP5ABC", "APRS", 0, ":PP5PK-7  :rejAB}"); is("rej", m.reply, 2); eq("of", m.no, "AB}");
	go("PP5ABC", "APRS", 0, ":PP5PK-7  :acknowledge all of it"); is("not an ack", m.reply, 0);
	go("PP5ABC", "APRS", 0, ":PP5PK-7  :OI{AB}CD"); eq("newer number", m.no, "AB}CD"); eq("its text", m.text, "OI");
	p = go("PP5PK-10", "APDW18", 0, "}PY2ZZ>APRS,TCPIP,PP5PK-10*::PP5PK-7  :Ol\xc3\xa1, tudo bem?{7"); eq("relayed from", p.call, "PY2ZZ"); eq("relayed to", p.to, "PP5PK-7"); eq("relayed text", m.text, "OLA, TUDO BEM?");
	p = go("PP5ABC", "APRS", 0, ">QRV 145.570"); is("status", p.kind, PK_STATUS); eq("status text", p.text, "QRV 145.570"); is("no position", p.has_pos, 0);
	p = go("PP5ABC", "APRS", 0, "!49  .  N/072  .  W-vague"); is("vague", p.lat, 294000);
	p = go("PP5ABC", "APRS", 0, "!9906.75S/04948.10W>x"); is("impossible", p.has_pos, 0);
	p = go("PP5PK-10", "APDW18", 0, "}no colon here"); eq("broken inner", p.call, "");

	/* the frequency in a beacon: rx, tx, tone (negative: on receive too) */
	{
		static const struct { const char *info; uint32_t rx, tx; int tone; } Q[] = {
			{ "!2607.00S/04950.00W>146.520MHz", 14652000, 0, 0 }, { "!2607.00S/04950.00W>146.610MHz T088 -060 Morro", 14661000, 14601000, 88 },
			{ "!2607.00S/04950.00W>439.250MHz C123 +500 R25k", 43925000, 44425000, -123 }, { "!2607.00S/04950.00W>146.52 MHz Toff +060", 14652000, 0, 0 },
			{ "!2607.00S/04950.00W>145.350MHz D023 -060", 14535000, 14475000, 0 }, { "!2607.00S/04950.00W>146.610MHz T300 T0888", 14661000, 0, 0 },
			{ "!2607.00S/04950.00W>MOVEL QRV 146.520", 14652000, 0, 0 }, { "!2607.00S/04950.00W>qrv 146,520.", 14652000, 0, 0 }, { "!2607.00S/04950.00W>QRV 146.520 T088 +060", 14652000, 0, 0 },
			{ "!2607.00S/04950.00W>APRS 145.570 VOZ 146.400", 14640000, 0, 0 }, { "!2607.00S/04950.00W>So 145.570", 0, 0, 0 }, { "!2607.00S/04950.00W>146.5125", 14651250, 0, 0 },
			{ "!2607.00S/04950.00W>146.512", 14651250, 0, 0 }, { "!2607.00S/04950.00W>IP 192.168.146.52", 0, 0, 0 }, { "!2607.00S/04950.00W>1146.520 146.5 146 146.", 0, 0, 0 },
			{ "!2607.00S/04950.00W>220.500 118.10 480.10 14 .52", 0, 0, 0 }, { ">QRV 438.500", 43850000, 0, 0 }, { "!2607.00S/04950.00W>", 0, 0, 0 },
			{ ";146.61-R *092345z2607.00S/04950.00WrT088 -060 Repetidora", 14661000, 14601000, 88 }, { ";REPETID  *092345z2607.00S/04950.00Wr146.610MHz T088", 14661000, 0, 88 } };
		for (unsigned i = 0; i < sizeof Q / sizeof Q[0]; i++) {
			PkQsy q; memset(&q, 0x55, sizeof q); p = go("PP5ABC", "APRS", 0, Q[i].info); int ok = pk_qsy(p.kind == PK_OBJECT ? p.call : "", p.text, 14557000, &q);
			is(Q[i].info, ok ? (long)q.rx : 0, Q[i].rx); if (ok) { is("tx", q.tx, Q[i].tx); is("tone", q.both ? -q.tone : q.tone, Q[i].tone); }
		}
	}

	/* distances against the sphere */
	srand(1);
	for (int i = 0; i < 20000; i++) {
		double la = rand() % 120 - 60 + rand() / (double)RAND_MAX, lo = rand() % 360 - 180 + rand() / (double)RAND_MAX, R = 6371000, k = M_PI / 180;
		double lb = la + (rand() / (double)RAND_MAX - .5) * 6, lp = lo + (rand() / (double)RAND_MAX - .5) * 6;
		double h = pow(sin((lb - la) * k / 2), 2) + cos(la * k) * cos(lb * k) * pow(sin((lp - lo) * k / 2), 2), d = 2 * R * asin(sqrt(h));
		unsigned w; double g = pk_distance((int32_t)(la * 6000), (int32_t)(lo * 6000), (int32_t)(lb * 6000), (int32_t)(lp * 6000), &w);
		done++;
		if (fabs(g - d) > d * .01 + 60) { bad++; printf("WRONG distance %.0f, not %.0f\n", g, d); }
	}
	unsigned w; pk_distance(-156675, -298810, -150675, -298810, &w); is("north", w, 0); pk_distance(-156675, -298810, -156675, -292810, &w); is("east", w, 2);
	pk_distance(-156675, -298810, -162675, -305810, &w); is("southwest", w, 5);

	/* locators */
	int32_t la, lo; char g[7];
	is("grid ok", pk_from_grid("GG53CV", &la, &lo), 1); is("grid lat", la, -156625 + 0); is("grid lon", lo, -298750);
	is("grid 8", pk_from_grid("GG53CV12", &la, &lo), 1); is("short", pk_from_grid("GG53", &la, &lo), 0); is("bad", pk_from_grid("GG5ZCV", &la, &lo), 0); is("over", pk_from_grid("SS53CV", &la, &lo), 0);
	pk_to_grid(g, -156675, -298810); eq("to grid", g, "GG53CV");
	for (int i = 0; i < 100000; i++) { pk_to_grid(g, rand() % 1080001 - 540000, rand() % 2160001 - 1080000); char h[7]; if (!pk_from_grid(g, &la, &lo)) { bad++; printf("WRONG grid %s\n", g); } else { pk_to_grid(h, la, lo); if (strcmp(g, h)) { bad++; printf("WRONG grid %s %s\n", g, h); } } done++; }

	/* anything at all must not make it write or read outside */
	for (int i = 0; i < 2000000; i++) {
		unsigned n = (unsigned)rand() % 120; uint8_t *b = malloc(n ? n : 1);
		for (unsigned k = 0; k < n; k++) b[k] = (uint8_t)(rand() & (k < 21 ? 0xFE : 0xFF));
		if (n > 24) { b[13] |= 1; b[16] = (uint8_t)"!=/@`';):>}"[rand() % 11]; if (rand() & 1) for (unsigned k = 17; k < n; k++) b[k] = (uint8_t)(" 0123456789.NSEW/>:}*_!-A="[rand() % 26]); }
		Packet q; PkMessage r; PkQsy y; pk_parse(b, n, &q, &r); if (pk_qsy(q.kind == PK_OBJECT ? q.call : "", q.text, 14557000, &y) && (y.rx < 13600000u || y.rx > 48000000u)) { bad++; puts("WRONG frequency"); } if (strlen(r.text) > 67 || strlen(r.no) > 5) { bad++; puts("WRONG message length"); }
		if (strlen(q.call) >= PK_CALL || strlen(q.via) >= PK_CALL || strlen(q.text) > PK_TEXT || strlen(q.to) >= PK_CALL) { bad++; puts("WRONG length"); }
		free(b);
	}
	printf("%d checks, %d wrong\n", done, bad);
	return bad != 0;
}
