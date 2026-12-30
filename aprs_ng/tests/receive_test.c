/* The whole receiver on a WAV of made-up packets, with the list of what was sent beside it (WAV name + ".sent").
 * gcc -O2 -o /tmp/rt -I.. receive_test.c ../afsk_rx.c ../ng_hdlc.c && /tmp/rt x.wav [mend 0/1] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "afsk_rx.h"
#include "ng_hdlc.h"
static struct { uint16_t n; uint8_t b[400]; char seen; } sent[3000];
int main(int c, char **v)
{
	static Afrx a; static Hdlc h[AF_SL]; char z[300]; int ns = 0, ok = 0, mended = 0, wrong = 0, heard = 0, mend = c < 3 || atoi(v[2]); long now = 0, last = -99999; int16_t b[32]; uint16_t n;
	snprintf(z, sizeof z, "%s.sent", v[1]);
	FILE *f = fopen(z, "rb"); if (!f) return 1;
	while (fread(&n, 2, 1, f) == 1) { sent[ns].n = n; if (fread(sent[ns++].b, 1, n, f) != n) return 1; } fclose(f);
	f = fopen(v[1], "rb"); fseek(f, 44, 0); af_init(&a); for (unsigned i = 0; i < AF_SL; i++) hd_init(&h[i]);
	while (fread(b, 2, 32, f) == 32) {
		int sync = 0;
		for (int i = 0; i < 32; i++) b[i] = (int16_t)(b[i] / 60 * 16);
		af_feed(&a, b, 32, 0); now += 32;
		for (unsigned i = 0; i < AF_SL; i++) { int s; unsigned len;
			while ((s = af_take(&a, i)) >= 0) { HdEvent e = hd_symbol(&h[i], s & AF_LEVEL, s & AF_DOUBT, mend, &len);
				if (e != HD_FRAME && e != HD_MENDED) continue;
				int k; for (k = 0; k < ns; k++) if (sent[k].n == len && !memcmp(sent[k].b, h[i].b, len)) break;
				if (k == ns) wrong++; else if (!sent[k].seen) { sent[k].seen = 1; ok++; mended += e == HD_MENDED; } }
			sync |= h[i].synced; }
		if (sync) { if (now - last > 7200) heard++; last = now; }
	}
	printf("%d sent, %d heard, %d decoded (%d mended), %d wrong\n", ns, heard, ok, mended, wrong); return 0;
}
