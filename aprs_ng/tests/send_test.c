/* What is sent, heard by the receiver itself and read again.
 * gcc -Wall -Wextra -o /tmp/sn -I.. send_test.c ../ng_send.c ../ng_hdlc.c ../afsk_rx.c ../ng_packet.c -lm && /tmp/sn */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "afsk_rx.h"
#include "ng_hdlc.h"
#include "ng_packet.h"
#include "ng_send.h"
static int done, bad;
static Afrx a; static Hdlc h[AF_SL];
static Packet p; static PkMessage m; static uint8_t got[400]; static unsigned gn;
static double ph, frac; static int16_t b[32]; static unsigned bn;
static void sample(double v) { b[bn++] = (int16_t)(v * 6000 + rand() % 400 - 200); if (bn < 32) return; bn = 0; af_feed(&a, b, 32, 0);
	for (unsigned i = 0; i < AF_SL; i++) { int s; unsigned len; while ((s = af_take(&a, i)) >= 0) if (hd_symbol(&h[i], (unsigned)s & AF_LEVEL, (unsigned)s & AF_DOUBT, 0, &len) == HD_FRAME) { memcpy(got, h[i].b, len); gn = len; } } }
static int air(const uint8_t *f, unsigned n, unsigned flags) { Sender s; int v; unsigned bits = 0; gn = 0; sn_start(&s, f, n, flags);
	while ((v = sn_next(&s)) >= 0) { bits++; for (frac += 24000.0 / 1200; frac >= 1; frac--) { ph += 2 * M_PI * (v ? 1200 : 2200) / 24000; sample(sin(ph)); } }
	for (int i = 0; i < 2400; i++) sample(0);
	done++; if (gn != n - 2 || memcmp(got, f, gn)) { bad++; printf("WRONG: %u bytes sent, %u heard\n", n - 2, gn); return 0; } return pk_parse(got, gn, &p, &m) ? (int)bits : 0; }
static void eq(const char *w, const char *g, const char *x) { done++; if (strcmp(g, x)) { bad++; printf("WRONG %s: \"%s\", not \"%s\"\n", w, g, x); } }
static void is(const char *w, long g, long x) { done++; if (g != x) { bad++; printf("WRONG %s: %ld, not %ld\n", w, g, x); } }
static const char *const PATHS[5] = { "", "WIDE1-1", "WIDE1-1,WIDE2-1", "PP5DIG-1,WIDE1-1,WIDE2-15", "PP5ABC-15,PP5ABD-14,WIDE12-13,WIDE23-12" };
static void path(const char *typed, const char *want) { char o[SN_PATH]; int k = sn_path(o, typed); done++; if (k != (want != 0) || strcmp(o, want ? want : "")) { bad++; printf("WRONG path %s: %d %s\n", typed, k, o); } }
int main(void)
{
	path("", ""); path("  ", ""); path("WIDE1-1", "WIDE1-1"); path(" WIDE1-1  WIDE2-1 ", "WIDE1-1,WIDE2-1"); path("PP5DIG,WIDE2-2", "PP5DIG,WIDE2-2"); path("PP5DIG-0", "PP5DIG-0");
	path("PP5ABC-15,PP5ABD-14,WIDE12-13,WIDE23-12", "PP5ABC-15,PP5ABD-14,WIDE12-13,WIDE23-12"); path("AA,BB,CC,DD,EE", 0); path("WIDE2-16", 0); path("WIDE2-", 0); path("WIDE2-1-1", 0); path("-1", 0); path("PP5ABCD", 0); path("W", 0); path("WIDE1.1", 0); path("WIDE2-001", 0);
	{ uint8_t g[SN_FRAME]; unsigned z = sn_frame(g, "PP5PK-7", "PP5DIG-1,WIDE12-13", "X"); is("length", z, 7 * 4 + 2 + 1 + 2); is("first", g[14] >> 1, 'P'); is("its SSID", g[20] >> 1 & 15, 1); is("more", g[20] & 1, 0); is("second", g[21] >> 1, 'W'); is("SSID", g[27] >> 1 & 15, 13); is("last", g[27] & 1, 1); is("from is not", g[13] & 1, 0); }
	uint8_t f[SN_FRAME]; char i[SN_INFO + 80]; unsigned n;
	af_init(&a); for (unsigned k = 0; k < AF_SL; k++) hd_init(&h[k]);
	sn_position(i, -156677, -298810, '/', '>', "UV-5R MINI"); eq("position", i, "=2606.77S/04948.10W>UV-5R MINI");
	n = sn_frame(f, "PP5PK-7", "WIDE1-1,WIDE2-1", i); is("sent", air(f, n, 45) > 0, 1); eq("from", p.call, "PP5PK-7"); is("lat", p.lat, -156677); is("lon", p.lon, -298810); eq("text", p.text, "UV-5R MINI"); eq("not digipeated", p.via, "");
	sn_position(i, 5, 1079999, '/', '-', ""); eq("north east", i, "=0000.05N/17959.99E-");
	sn_message(i, "PY5ABC-9", "OI", "N012"); eq("message", i, ":PY5ABC-9 :OI{N012"); n = sn_frame(f, "PP5PK-7", "WIDE1-1", i); air(f, n, 45); eq("to", p.to, "PY5ABC-9"); eq("text", m.text, "OI"); eq("number", m.no, "N012");
	sn_message(i, "PY5ABC-15", "ackAB}CD", ""); eq("ack", i, ":PY5ABC-15:ackAB}CD"); n = sn_frame(f, "K1A", "", i); air(f, n, 1); is("is an ack", m.reply, 1); eq("of", m.no, "AB}CD");
	is("no callsign", sn_frame(f, "", "", "X"), 0); memset(i, 'A', 84); i[84] = 0; is("too long", sn_frame(f, "PP5PK", "", i), 0);
	for (int k = 0; k < 400; k++) { char c[12], t[61]; int l = rand() % 61; for (int j = 0; j < l; j++) t[j] = " ABCXYZ0189.,-/?!'+#*()=:;@&%\"<>$_"[rand() % 34]; t[l] = 0; sprintf(c, "PP5%c%c-%d", 'A' + rand() % 26, 'A' + rand() % 26, 1 + rand() % 15);
		sn_message(i, "PP5PK-15", t, k % 3 ? "N999" : ""); n = sn_frame(f, c, PATHS[k % 5], i); is("fits", n > 0 && n <= SN_FRAME, 1); air(f, n, 20 + rand() % 60); eq("from", p.call, c); }
	printf("%d checks, %d wrong\n", done, bad); return bad != 0;
}
