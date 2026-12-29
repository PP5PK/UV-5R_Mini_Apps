// APRS on the radio alone: stations, beacons and messages. A phone can give the position over Bluetooth LE.
/*
 * By PP5PK, https://github.com/PP5PK/UV-5R_Mini_Apps. 0.1 went on from his APRS KISS 2.40, which is based on APRS KISS 2.0
 * by @runestone74, https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps. Versions from 1.0 to 2.41 in the comments are those of
 * APRS KISS; its 2.41 was never out and is 0.1 here.
 *
 * 0.3: the radio works alone. It is not a TNC any more: what is heard does not go to the phone, and what the phone sends is
 * never transmitted. Bluetooth is there for one thing, the phone's position, and can be off; the position can be typed as
 * coordinates or as a grid locator. The app makes its own beacon from the callsign, the position, a symbol and a text.
 *
 * Using it on the radio:
 * MENU -> APPS -> APRS.
 * Keep MODULATION on FM. Set to this app, the system starts the app again a few seconds after EXIT.
 * The keys are on the first page of the help (A/B). The setup (*) has two pages: the station (callsign, position, symbol, text,
 * beacon, replies, units, Bluetooth) and the radio (input, tones, filter, mute, transmit timing, Bluetooth address).
 * EXIT: with the auto beacon ready to send or RX TEST running, the app goes on in the background (sending only on the
 * frequency it was left on); otherwise it closes. A message says which.
 *
 * Receive has two inputs (0.3):
 * CHIP   the radio chip's own modem. It has no 1200/2200 Hz mode, only two that are near: 11 % of 255 transmissions decoded
 *        on one NRFB V0.05. The channel is on the speaker.
 * AUDIO  the receiver's audio, decoded here (afsk_rx.c). Needs the system's RX AUDIO input (after 1.0.28), without which the
 *        chip goes on. The speaker is silent, as the input borrows the sound output; so it is used only with the app on
 *        the screen, and in the background the chip takes over. Bluetooth makes the system lose samples: best with it off.
 *
 * The phone:
 * The radio shows up as UV5RKISS, with the BLE KISS service that aprs.fi documents (hessu/aprs-specs BLE-KISS-API):
 *   00000001-ba2a-46c9-ae49-01b0961f68bb  service
 *   00000002-ba2a-46c9-ae49-01b0961f68bb  TX, phone writes
 *   00000003-ba2a-46c9-ae49-01b0961f68bb  RX, phone subscribes (nothing is sent there since 0.3)
 * so APRSdroid (na7q) gives the position by sending its beacon. Only the position is taken from that frame, and the
 * callsign if none is set here. Pairing is rejected, so that it connects without the radio's passkey.
 *
 * Known limits: ATT MTU 23, one 27-byte packet per PDU; transmitting blocks the main loop for its duration; half duplex, 1200
 * bits/s only, no FX.25.
 */
#include "app/userapp.h"
#include "bt/bt.h"
#include "driver/bk4819.h"
#include "radio/ax25.h"
#include "radio/fskrx.h"
#include "aprspos.h"
#include "store/name.h"
#include "ui/textentry.h"
#include "kiss.h"
#include "gatt_kiss.h"
#include "afsk_rx.h"
#include "driver/wire.h"

#define APP_MODE 1
#define APP_BT 1
#define APP_VERSION "0.4"
#define APP_SYSTEM "1.0.27"
#define APP_NEEDS "BT_Raw"

#define RING 1024u

/* Receive (2.10). The BK4819's modem runs its bit clock free from the sync it found, often in noise, so at one sample a
 * bit its samples land anywhere in the packet's bits and almost nothing decodes. For 1200/2200 the chip only samples, at
 * 2400 (two samples a bit), in ~2 kB windows synced on the AX.25 flags; one of the two sample streams is then near the
 * middle of the bits and both are decoded here (NRZI, flags, bit stuffing, FCS). The method, the register values and
 * the window handling are those of TNC BLE 0.6 by @jpontius (KD8IAY); its FX.25 repair is left out.
 *
 * 2.11: a frame with one bad sample is mended (dx_mend). 1200/2400 is gone.
 * 2.23: a choice of receive filters again, the firmware's own (1) unless another is chosen.
 * 2.12: the receive filters and the gain are left as the firmware sets them. Without de-emphasis, without any filter and
 * with less gain it decoded the same (839 transmissions on one NRFB V0.05). */
#define RX_SETS     4u
#define RX_TONES    4u                       /* the chip's FFSK modes, 1200/1800 and 1200/2400, each as made and with the other's filter */
#define TEST_SLOT   60000u                   /* RX TEST: one choice of tones is on this long */
#define TEST_LATE   15000u                   /* and at most this much longer on a channel that is never quiet */
#define TEST_MIN    100u                     /* transmissions each must have heard before one is called the best */
#define TEST_CAP    4000u                    /* enough: the counts stop here */
#define RX_KINDS    (RX_SETS * RX_TONES)
#define DX_GAP      1u                       /* dx_mend: more samples in a row gain nothing, only wrong packets */
#define DX_MAX      (KISS_PAYLOAD_MAX + 2u)  /* longest frame kept, FCS included */
#define DX_MIN      18u                      /* two addresses, control, one byte, FCS */
#define DX_SYNC     0xFFFCu                  /* two flags at 2 samples a bit */
#define DX_CLOCK    24778u                   /* REG_72: bit clock at 2400 */
#define DX_WINDOW   0x00E0u                  /* REG_5D bits 7-5: the longest window */
#define DX_DUP_MS   3000u                    /* the other stream's copy of a frame comes within this */
#define DX_HOLD_MS  700u                     /* no drawing this long after the last flags (a packet is on) ... */
#define DX_HOLD_MAX 5000u                    /* ... but never held longer than this */
#define DX_HEARD    3u                       /* flag pairs in a row that count as a transmission heard */
#define DOUBTS 24u                           /* doubtful levels kept a frame, for dx_mend_doubt() */
typedef struct {
	uint8_t  lvl, ones, ok, pairs;
	uint8_t  nd;
	uint16_t doubt[DOUBTS];              /* the bits they belong to */
	uint16_t nb;                         /* bits collected since the last flag */
	uint8_t  buf[DX_MAX];
} Dx;
#define MODE_KEY 0x41504B31u
#define BYE_MS   5000u                   /* the message on EXIT stays this long; EXIT again skips it */
#define STEP_TYPED 250u                  /* UP / DOWN beside a typed frequency: 2.5 kHz */
#define ENTRY_N  8u                      /* digits of a typed frequency, as on the main screen: 145.57000 */
#define ENTRY_MS 15000u                  /* a half-typed frequency is dropped after this long */

/* Official 2 m / 70 cm APRS frequencies (1200 baud), in frequency order, with a short region tag (1.96).
 * Sources: Wikipedia "Automatic Packet Reporting System" frequency list, aprs.world country table (July 2026),
 * ARISS current status (ISS APRS on 437.825 MHz). Frequencies are in 10 Hz units, as gVfo.freq. */
typedef struct {
	uint32_t hz;
	char     tag[8];
} AprsFreq_t;

static const AprsFreq_t APRS_FREQS[] = {
	{ 14439000u, "NA/SEA" },   /* North America, Colombia, Chile, Indonesia, Malaysia, Singapore, Thailand */
	{ 14457500u, "NZ" },       /* New Zealand */
	{ 14462000u, "KR" },       /* South Korea */
	{ 14464000u, "CN/TW" },    /* China, Taiwan, Hong Kong (1200 baud); Japan uses it for 9600 baud */
	{ 14466000u, "JP" },       /* Japan, 1200 baud */
	{ 14480000u, "EU/AF" },    /* Europe, Africa, Russia, Middle East */
	{ 14493000u, "AR/UY" },    /* Argentina, Uruguay, Paraguay, Panama */
	{ 14517500u, "AU" },       /* Australia */
	{ 14552500u, "TH" },       /* Thailand, also in use beside 144.390 */
	{ 14557000u, "BR" },       /* Brazil */
	{ 14582500u, "SAT" },      /* APRS satellites, formerly the ISS */
	{ 43782500u, "ISS" },      /* ISS APRS, 70 cm */
};
#define APRS_NFREQ (sizeof APRS_FREQS / sizeof APRS_FREQS[0])

/* Index of the preset the radio is on, or -1. */
static int preset_of(uint32_t hz)
{
	unsigned i;

	for (i = 0; i < APRS_NFREQ; i++)
		if (APRS_FREQS[i].hz == hz)
			return (int)i;
	return -1;
}

enum { RK_ACL = 1, RK_UP = 2, RK_DOWN = 3 };
enum { BYE_CLOSE = 1, BYE_BEACON, BYE_TEST };
enum { IN_CHIP, IN_AUDIO };                  /* the receive input (0.3) */
enum { POS_NONE, POS_PHONE, POS_TYPED };     /* where the own position is from */
enum { BLE_OFF, BLE_ON, BLE_ONCE };          /* BLE_ONCE: off when the phone has given a position */
enum { VIEW_MAIN = 0, VIEW_HELP = 1, VIEW_STA = 2, VIEW_MSG = 3, VIEW_SET = 4, VIEW_TEST = 5,
       VIEW_ONE = 6, VIEW_REPLY = 7, VIEW_TYPE = 8, VIEW_READ = 9,
       VIEW_STATUS = 10, VIEW_POP = 11, VIEW_POS = 12 };   /* the numbers, and what was just heard (2.41) */
#define POP_BEACON 8000u                 /* a beacon stays on the whole screen this long, */
#define POP_MSG    20000u                /* a message this long */
#define POP_AGAIN  300000u               /* and the same station not again before this */   /* one station, the replies, a text being typed (2.31), one message */
enum { TY_TO, TY_TEXT, TY_CALL, TY_BCN, TY_GRID, TY_REPLY };   /* what is typed; TY_REPLY + 0 to 4 a quick reply */
enum { OUT_NONE, OUT_WAIT, OUT_ACK, OUT_REJ, OUT_LOST };
#define STA_MAX 8u
#define MSG_MAX 8u
#define TEXT_MAX  60u                    /* a message typed here; APRS takes 67 */
#define BTEXT_MAX 43u                    /* the text with a position: the APRS limit */
#define REPLIES   5u
#define REPLY_MAX 17u                    /* fits a line after the mark and its number */
#define OUT_TRIES 4u

typedef struct {
	char     call[10];
	uint32_t ms;
	int32_t  lat, lon;
	uint8_t  has_pos;
	char     text[64];                 /* what came with its position or status (2.31) */
	uint32_t pop_ms;                   /* when it had the screen last (2.41), 0 never */
	char     raw[64];                  /* the start of its last packet, shown if there is no text (2.32) */
} Station;

/* A message, received or sent from here, newest first (2.33: one list). */
enum { MSG_IN, MSG_SENT };
typedef struct {
	char     call[10];                 /* the other station */
	char     to[10];                   /* received: the callsign it was for */
	char     text[68];
	char     msgno[6];
	uint32_t ms;                       /* received or written */
	uint32_t sent_ms;                  /* sent: the last try */
	uint8_t  kind, unread, state, tries;
} Msg;

typedef struct {
	Kiss     kiss;
	KissGatt gatt;
	uint8_t  adv[31];
	uint8_t  adv_len;
	volatile uint32_t rr, rw;
	uint8_t  ring[RING];
	volatile uint8_t lost;
	volatile uint8_t down_pending;
	volatile uint16_t down_handle;
	volatile uint8_t done;
	uint8_t  sent, slack, up, modem, bt_ok, warn;
	uint16_t handle;
	uint8_t  l2[64];
	uint8_t  l2n;
	uint8_t  pend[27];
	uint8_t  pend_n;
	uint16_t pend_cid;
	uint8_t  scratch[KISS_AIR_MAX];    /* shared off-stack frame buffer */
	char     last[22];
	char     why[22];
	uint16_t nrx, ntx, ndeny;
	uint32_t csma_next, csma_start, tx_ms;
	char     shown[9][22];
	char     shown_right[8];
	uint8_t  addrmode;                 /* gBtRaw.addr: 0 private, 1 static random, 2 public (static-addr branch) */
	uint8_t  own_known;                /* own position: a POS_ value, 0 none */
	uint32_t pos_ms;                   /* when the phone gave it, 0 not since the app opened */
	uint8_t  icon;                     /* the symbol, an ICONS number */
	uint8_t  ble, ble_done;            /* a BLE_ value; BLE_ONCE has had its position */
	uint32_t ble_ms;                   /* when that was */
	uint8_t  gps;                      /* the phone connected now has given a position */
	uint8_t  rxin, audio;              /* the input chosen, an IN_ value; the audio input runs now */
	uint8_t  au_fail;                  /* it did not start: the chip until it is chosen again */
	uint8_t  own47;                    /* the receive audio is held open */
	uint8_t  au_level;                 /* how loud the last transmission, in converter steps / 4 */
	uint32_t au_ms;
	Afrx     af;
	uint8_t  pe_fmt, pe_fld, pe_bad;   /* coordinates being typed: 0 decimal, 1 minutes; latitude, longitude */
	uint8_t  pe_n[2], pe_neg[2];
	char     pe[2][8];
	int32_t  own_lat, own_lon;          /* own position, hundredths of a minute */
	uint8_t  own_dirty;                /* own position, RX mode or units not saved yet */
	uint8_t  units;                    /* distance units: 0 km, 1 mi, 2 NM (1.94) */
	uint8_t  last_frame[KISS_PAYLOAD_MAX]; /* last heard frame shown on line 5, to draw it again in other units */
	uint16_t last_len;                 /* its length, 0 none or not shown as station and distance */
	uint8_t  view;                     /* active view: main, help, stations, messages (1.97) */
	uint8_t  page;                     /* page of the help (2.16) */
	uint8_t  set_row;                  /* row of the setup screen (2.16) */
	uint8_t  ed_on, ed_n;              /* its value is being changed (2.27), digits typed so far */
	uint8_t  ed_bad;                   /* MENU found it out of range */
	uint16_t ed_val;                   /* the new value, or the option's place in its list */
	uint16_t set_txd, set_slot;        /* the user's transmit settings; the phone's KISS commands change w->kiss only */
	uint8_t  set_p;
	uint8_t  view_drawn;               /* which view is currently on screen */
	uint8_t  view_dirty;               /* redraw active sub-view */
	uint32_t view_ms;                  /* last time a sub-view was drawn */
	char     own_call[10];
	uint8_t  bcn_mode;                 /* auto-beacon: 0 OFF, 1 10M, 2 15M, 3 30M */
	uint32_t bcn_ms;                   /* last auto-beacon timestamp */
	uint32_t ack_ms;                   /* last auto-ACK timestamp */
	Station  sta[STA_MAX];             /* last 8 unique heard stations */
	uint8_t  nsta;
	Msg      msgs[MSG_MAX];
	uint8_t  nmsg;
	uint16_t nother;                   /* messages heard for other calls, and the last of those (2.31) */
	char     other[10];
	uint8_t  msg_sel;                  /* selected message in VIEW_MSG */
	char     bcn_text[BTEXT_MAX + 1u];
	char     reply[REPLIES][REPLY_MAX + 1u];
	char     sta_sel[10];              /* the station marked */
	uint16_t out_no;                   /* the number of the last message sent from here */
	TextEntry_t te;                    /* typing: the firmware's own service (ui/textentry.h) */
	char     out_new[10];              /* to whom the text being typed goes */
	char     ty[TEXT_MAX + 1u];
	uint8_t  ty_what, ty_from, ty_bad;
	Dx       dx[AF_SL];                /* the chip's two sample streams (2.10), or the slicers of the audio (0.3) */
	uint8_t  dx_ph;                    /* which stream the next sample goes to */
	uint8_t  pop_msg, pop_w;           /* on the whole screen now: a message or a beacon; the width of its bar */
	uint32_t pop_ms;
	char     pop_call[10];
	uint8_t  news;                     /* a message came while in the background */
	uint32_t why_ms;                   /* when the notice was given */
	char     home[9][22];              /* the main screen as drawn, and its colors */
	uint16_t home_c[9];
	uint8_t  shown_warn;               /* w->warn as drawn on line 6 */
	uint16_t dx_last;                  /* FCS of the last frame passed on, and when */
	uint32_t dx_ms;
	uint16_t dx_words, dx_syncs;       /* FSKRX_Stat() counts already seen */
	uint32_t dx_win, dx_quiet;         /* window start, last carrier */
	uint32_t dx_flag_ms, dx_on_ms;     /* last flag pair; start of the transmission it belongs to */
	uint8_t  dx_on;                    /* this transmission is counted in nheard */
	uint16_t nheard[RX_KINDS + 1u];    /* transmissions with AX.25 flags heard, decoded or not, by rx_kind() */
	uint16_t nok[RX_KINDS + 1u];              /* packets decoded, by rx_kind() */
	uint16_t keep2b;                   /* REG_2B as the firmware had it */
	uint8_t  own2b;                    /* it is changed now */
	uint8_t  rxset;                    /* the filter: 0 A to 3 D */
	uint8_t  rxtone;                   /* the chip's tones, a TONE_TAG number (2.28) */
	uint8_t  mute, muted;              /* no sound on the APRS frequency (2.30); REG_48 is ours now */
	uint8_t  test_on, test_back;       /* RX TEST runs (2.29); the tones to go back to */
	uint8_t  test_sel;                 /* the line marked on its screen */
	uint16_t test_n[RX_TONES];         /* transmissions heard and packets decoded with each */
	uint16_t test_ok[RX_TONES];
	uint32_t test_ms, test_slot;       /* start of the test, of the current minute */
	uint32_t test_shown;               /* minutes as drawn */
	uint16_t nbad, nmend;              /* frames of a whole number of bytes with a bad FCS; frames mended */
	uint8_t  ent_on, ent_n;            /* a frequency is being typed (2.12), digits so far */
	char     ent[ENTRY_N];
	uint8_t  manual;                   /* the frequency was typed: UP / DOWN step 2.5 kHz, not the presets (2.13) */
	uint8_t  bye;                      /* EXIT was pressed: a BYE_ value, 0 not */
	uint8_t  bye_drawn;
	uint32_t bye_ms;
	uint8_t  behind;                   /* in the background: sends on home_freq only (2.14) */
	uint32_t home_freq;                /* the frequency the app was left on */
	uint32_t key_ms;                   /* last key */
	uint16_t dx_rssi;                  /* raw RSSI of the last one */
} Work;

static Work   *s_w;
static uint8_t s_mode;

_Static_assert(sizeof(Work) > 1024, "Work must be larger than the Bluetooth-heap filler");

/* BTRAM is 0x3000..0xC000 (src/firmware.ld). A block there is wiped the next time Bluetooth starts.
 * The block we keep has to land on the FM heap, which outlives that. */
static int in_btram(const void *p)
{
	uintptr_t a = (uintptr_t)p;

	return a >= 0x3000u && a < 0xC000u;
}

static Work *alloc_work(void)
{
	void *pad[40];
	int n = 0, i;
	Work *w;

	for (i = 0; i < 40; i++) {
		void *p = malloc(1024);

		if (!p)
			break;
		if (!in_btram(p)) {
			free(p);
			break;
		}
		pad[n++] = p;
	}
	w = malloc(sizeof *w);
	for (i = 0; i < n; i++)
		free(pad[i]);
	if (w && in_btram(w)) {
		free(w);
		return 0;
	}
	return w;
}

static __attribute__((noinline)) char *ps(char *o, const char *s)
{
	return Put(o, s);
}

static __attribute__((noinline)) char *pi(char *o, int v)
{
	return PutInt(o, v);
}

/* 10 Hz units, three decimals and more only when they are not zero: 145.570, 145.5725 */
static char *put_freq(char *o, uint32_t f)
{
	uint32_t d = 10000u;

	o = pi(o, (int)(f / 100000u));
	*o++ = '.';
	for (; d; d /= 10u)
		if (d >= 100u || f % (d * 10u))
			*o++ = (char)('0' + f / d % 10u);
	*o = 0;
	return o;
}

#define COLOR_NOTICE RGB565(255, 230, 0)     /* yellow: the line of notices */
#define COLOR_FILTER RGB565(180, 185, 195)   /* light gray: the filter line, between the white text and the dim footer */
#define COLOR_WAIT   RGB565(255, 140, 0)     /* orange: no phone yet */

static __attribute__((noinline)) void clr(const char *l, const char *r)
{
	Clear(l, r);
	/* The link state (link_name) in a color of its own: GPS green, LINK light blue, WAIT orange, NO BT red. */
	if (r[0])
		UI_TitleRight(r, r[0] == 'N' ? COLOR_TX : r[0] == 'W' ? COLOR_WAIT : r[0] == 'G' ? COLOR_RX : COLOR_INFO);
}

static void set_text(char *dst, unsigned cap, const char *src)
{
	unsigned i = 0;

	if (!src)
		src = "";
	while (src[i] && i + 1u < cap) {
		dst[i] = src[i];
		i++;
	}
	while (i < cap)
		dst[i++] = 0;
}

static __attribute__((noinline)) void say(Work *w, const char *s, uint8_t warn)
{
	w->warn = warn;
	w->why_ms = gAppsUptimeMs;
	set_text(w->why, sizeof w->why, s);
}

static __attribute__((noinline)) char *kv(char *o, char k, int v)
{
	*o++ = ' ';
	*o++ = k;
	return pi(o, v);
}

static int same(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return *a == *b;
}

static __attribute__((noinline)) void upstr(char *s)
{
	while (*s) {
		if (*s >= 'a' && *s <= 'z')
			*s = (char)(*s - 32);
		s++;
	}
}

static const char ADDR_TAG[3][8] = { "PRIVATE", "STATIC", "PUBLIC" };
static const char UNIT_TAG[3][3] = { "KM", "MI", "NM" };

static int ring_put(Work *w, uint8_t kind, const uint8_t *p, unsigned n)
{
	uint32_t rw = w->rw, rr = w->rr;
	unsigned i;

	if (n > 31u || (uint32_t)(rw - rr) + 2u + n > RING) {
		w->lost = 1;
		return 0;
	}
	w->ring[rw++ & (RING - 1u)] = kind;
	w->ring[rw++ & (RING - 1u)] = (uint8_t)n;
	for (i = 0; i < n; i++)
		w->ring[rw++ & (RING - 1u)] = p[i];
	w->rw = rw;
	return 1;
}

/* The stored length, or 0 when the ring is empty. A record that does not fit sets kind to 0. */
static unsigned ring_get(Work *w, uint8_t *kind, uint8_t *buf, unsigned max)
{
	uint32_t rr = w->rr, rw = w->rw;
	unsigned n, i;

	if (rr == rw)
		return 0;
	*kind = w->ring[rr++ & (RING - 1u)];
	n = w->ring[rr++ & (RING - 1u)];
	for (i = 0; i < n; i++) {
		uint8_t b = w->ring[rr++ & (RING - 1u)];

		if (i < max)
			buf[i] = b;
	}
	w->rr = rr;
	if (n > max) {
		w->lost = 1;
		*kind = 0;
		return 1;
	}
	return n;
}

static bool on_acl(const uint8_t *p, uint16_t size)
{
	Work *w = gBtRaw.own;

	if (!w)
		return true;
	if (size < 4u || size > 31u) {
		w->lost = 1;
		return true;
	}
	ring_put(w, RK_ACL, p, size);
	return true;
}

static bool on_evt(const uint8_t *p, uint16_t n)
{
	Work *w = gBtRaw.own;

	if (!w || !n)
		return false;
	if (p[0] == 0x13 && n >= 3u) {
		unsigned i, c = p[2];

		for (i = 0; i < c && 7u + 4u * i <= n; i++) {
			const uint8_t *e = p + 3 + 4 * i;
			uint16_t h = (uint16_t)((e[0] | (e[1] & 0x0Fu) << 8));

			if (w->up && h == w->handle)
				w->done = (uint8_t)(w->done + e[2]);
		}
		return true;
	}
	if (p[0] == 0x05 && n >= 6u) {
		uint8_t b[2];

		b[0] = p[3];
		b[1] = p[4];
		if (!ring_put(w, RK_DOWN, b, 2)) {
			w->down_handle = (uint16_t)((p[3] | (p[4] << 8)) & 0x0FFFu);
			w->down_pending = 1;
		}
		return true;
	}
	if (p[0] == 0x3E && n >= 7u && p[2] == 0x01) {
		uint8_t b[4];

		if (p[3])
			return true;                                 /* the link was not made */
		b[0] = p[3];
		b[1] = p[4];
		b[2] = p[5];
		b[3] = p[6];
		ring_put(w, RK_UP, b, 4);
		return true;
	}
	return false;
}

/* The phone's side needs Bluetooth now. */
static int ble_wanted(const Work *w)
{
	return w->ble == BLE_ON || (w->ble == BLE_ONCE && !w->ble_done);
}

/* The top right: nothing with Bluetooth off, else how far the phone is. */
static const char *link_name(const Work *w)
{
	if (!ble_wanted(w) && !w->bt_ok)
		return "";
	if (!w->bt_ok)
		return "NO BT";
	if (!w->up)
		return "WAIT";
	return w->gps ? "GPS" : "LINK";
}

static int room(Work *w)
{
	uint8_t out = (uint8_t)(w->sent - w->done);

	if (w->slack > out)
		w->slack = out;
	if ((uint8_t)(out - w->slack) < 4u)
		return 1;
	if ((uint32_t)(gAppsUptimeMs - w->tx_ms) <= 1000u)
		return 0;
	w->slack++;
	w->tx_ms = gAppsUptimeMs;
	return 1;
}

static int send_l2(Work *w, uint16_t cid, const uint8_t *payload, unsigned n)
{
	uint8_t pkt[31];
	unsigned total = 4u + n;

	if (!w->up || n > 23u || total > 27u || !room(w))
		return 0;
	pkt[0] = (uint8_t)w->handle;
	pkt[1] = (uint8_t)((w->handle >> 8) & 0x0Fu);          /* first packet, not flushable, as the firmware sends */
	pkt[2] = (uint8_t)total;
	pkt[3] = 0;
	pkt[4] = (uint8_t)n;
	pkt[5] = (uint8_t)(n >> 8);
	pkt[6] = (uint8_t)cid;
	pkt[7] = (uint8_t)(cid >> 8);
	if (n)
		memcpy(pkt + 8, payload, n);
	le_hci_send_acl_packet(pkt, (uint16_t)(4u + total));
	w->sent++;
	w->tx_ms = gAppsUptimeMs;
	return 1;
}

static void queue_or_send(Work *w, uint16_t cid, const uint8_t *p, unsigned n)
{
	if (!n || n > sizeof w->pend || w->pend_n)
		return;
	if (send_l2(w, cid, p, n))
		return;
	memcpy(w->pend, p, n);
	w->pend_n = (uint8_t)n;
	w->pend_cid = cid;
}

static int flush_pend(Work *w)
{
	if (!w->pend_n)
		return 1;
	if (!send_l2(w, w->pend_cid, w->pend, w->pend_n))
		return 0;
	w->pend_n = 0;
	return 1;
}

/* A frame of the phone's APRS app: only its position is used, and its callsign if there is none here yet. It is not sent. */
static void phone_frame(void *user, const uint8_t *frame, unsigned n)
{
	Work *w = user;
	int32_t lat, lon;
	char call[10];

	if (!aprspos_position(frame, n, &lat, &lon)) {
		say(w, "PHONE TX IS NOT USED", 1);
		return;
	}
	if (!w->own_call[0] && aprspos_source(frame, n, call)) {
		set_text(w->own_call, sizeof w->own_call, call);
		w->own_dirty = 1;
	}
	/* Kept when it moved, not each time: the storage wears out. */
	if (w->own_known != POS_PHONE || aprspos_distance_m(w->own_lat, w->own_lon, lat, lon) >= 200u)
		w->own_dirty = 1;
	if (!w->gps)
		say(w, "POSITION FROM PHONE", 0);
	w->own_lat = lat;
	w->own_lon = lon;
	w->own_known = POS_PHONE;
	w->pos_ms = gAppsUptimeMs ? gAppsUptimeMs : 1u;
	w->gps = 1;
	w->view_dirty = 1;
	if (w->ble == BLE_ONCE && !w->ble_done) {
		w->ble_done = 1;
		w->ble_ms = gAppsUptimeMs;
	}
}

static void on_phone(void *user, const uint8_t *p, unsigned n)
{
	Work *w = user;

	if (w && n)
		kiss_write(&w->kiss, p, n, phone_frame, w);
}

static void l2_in(Work *w, const uint8_t *f, unsigned n)
{
	uint16_t cid, len;
	uint8_t rsp[23];
	int rn;

	if (n < 4u)
		return;
	len = (uint16_t)(f[0] | f[1] << 8);
	cid = (uint16_t)(f[2] | f[3] << 8);
	if (4u + len > n || len > 60u)
		return;
	f += 4;
	if (cid == 4u) {
		rn = kiss_gatt_att(&w->gatt, f, len, rsp, sizeof rsp, on_phone, w);
		if (rn > 0)
			queue_or_send(w, 4, rsp, (unsigned)rn);
	} else if (cid == 6u) {
		uint8_t fail[2] = { 5, 5 };

		queue_or_send(w, 6, fail, 2);
	} else if (cid == 5u && len >= 1u && !(f[0] & 1u)) {
		uint8_t rej[6] = { 1, len >= 2u ? f[1] : 0, 2, 0, 0, 0 };

		queue_or_send(w, 5, rej, 6);
	}
}

static void acl_in(Work *w, const uint8_t *p, unsigned n)
{
	uint16_t handle = (uint16_t)((p[0] | p[1] << 8) & 0x0FFFu);
	uint16_t flags = (uint16_t)(p[1] & 0x30u);
	uint16_t len = (uint16_t)(p[2] | p[3] << 8);
	const uint8_t *pl = p + 4;

	if (!w->up || handle != w->handle)
		return;
	if (4u + len > n) {
		w->l2n = 0;
		return;
	}
	if (flags == 0x10u) {
		if (!w->l2n || (unsigned)w->l2n + len > sizeof w->l2) {
			w->l2n = 0;
			return;
		}
		memcpy(w->l2 + w->l2n, pl, len);
		w->l2n = (uint8_t)(w->l2n + len);
	} else {
		if (len > sizeof w->l2) {
			w->l2n = 0;
			return;
		}
		memcpy(w->l2, pl, len);
		w->l2n = (uint8_t)len;
	}
	if (w->l2n >= 4u) {
		unsigned want = 4u + (w->l2[0] | (w->l2[1] << 8));

		if (w->l2n >= want) {
			l2_in(w, w->l2, w->l2n);
			w->l2n = 0;
		}
	}
}

static void link_down(Work *w, uint16_t handle)
{
	handle = (uint16_t)(handle & 0x0FFFu);
	if (w->up && handle != w->handle)
		return;
	w->up = 0;
	w->gatt.cccd = 0;
	w->pend_n = 0;
	w->l2n = 0;
	gBtRaw.links = 0;
	if (gBtRaw.acl == on_acl)
		BT_Raw(true);
}

static void link_up(Work *w, uint16_t handle, uint8_t role)
{
	static const uint8_t ask[12] = { 0x12, 1, 8, 0, 24, 0, 40, 0, 0, 0, 0x90, 0x01 };

	handle = (uint16_t)(handle & 0x0FFFu);
	if (role != 1u) {
		ll_hci_disconnect(handle, 0x13);
		return;
	}
	if (w->up) {
		/* Replace a stale handle instead of rejecting the new connection. */
		if (w->handle != handle)
			ll_hci_disconnect(w->handle, 0x13);
		w->up = 0;
		w->gatt.cccd = 0;
		w->pend_n = 0;
		w->l2n = 0;
		gBtRaw.links = 0;
	}
	w->handle = handle;
	w->sent = w->done = w->slack = 0;
	w->l2n = 0;
	w->pend_n = 0;
	w->gps = 0;
	w->gatt.cccd = 0;
	w->gatt.mtu = KISS_ATT_MTU;
	kiss_parser_reset(&w->kiss);
	w->up = 1;
	gBtRaw.links = 1;
	w->tx_ms = gAppsUptimeMs;
	queue_or_send(w, 5, ask, sizeof ask);
}

static void pump_in(Work *w)
{
	if (w->down_pending) {
		uint16_t h = w->down_handle;

		w->down_pending = 0;
		link_down(w, h);
	}
	if (w->lost) {
		w->lost = 0;
		w->l2n = 0;
	}
	if (!flush_pend(w))
		return;
	for (;;) {
		uint8_t kind, buf[31];
		unsigned n;

		if (w->pend_n)
			break;
		n = ring_get(w, &kind, buf, sizeof buf);
		if (!n)
			break;
		if (kind == RK_ACL)
			acl_in(w, buf, n);
		else if (kind == RK_UP)
			link_up(w, (uint16_t)(buf[1] | buf[2] << 8), buf[3]);
		else if (kind == RK_DOWN)
			link_down(w, (uint16_t)(buf[0] | buf[1] << 8));
	}
}

static __attribute__((noinline)) int queue_tx(Work *w, const uint8_t *frame, unsigned n, const char *ok_msg)
{
	if (!kiss_queue(&w->kiss, frame, n)) {
		say(w, "TX QUEUE FULL", 1);
		return 0;
	}
	if (ok_msg)
		say(w, ok_msg, 0);
	return 1;
}

/* Beacons, acknowledgements and messages wait in a queue for a clear channel, with the persistence and slot time of the
 * setup (1.98). */
static __attribute__((noinline)) int tx_ui(Work *w, const uint8_t *info, unsigned ilen, const char *ok_msg)
{
	uint8_t txf[128];
	unsigned tlen = ilen ? AX25_BuildUi(txf, sizeof txf, "APZUV5", w->own_call, "WIDE1-1,WIDE2-1", info, ilen) : 0u;

	return tlen ? queue_tx(w, txf, tlen, ok_msg) : 0;
}

/* The main screen is free for what was just heard: not in a menu, not typing, not leaving, not in the background. */
static int pop_free(const Work *w)
{
	return (w->view == VIEW_MAIN || w->view == VIEW_POP) && !w->ent_on && !w->bye && !w->behind;
}

static void pop_show(Work *w, int msg)
{
	w->pop_msg = (uint8_t)msg;
	w->pop_ms = gAppsUptimeMs;
	w->view = VIEW_POP;
	w->view_dirty = 1;
}

static int is_mine(const Work *w, const char *call)
{
	return same(call, w->own_call);
}

static __attribute__((noinline)) void record_station(Work *w, const uint8_t *frame, unsigned len)
{
	char call[10], text[64];
	int32_t lat = 0, lon = 0;
	int has_pos;
	unsigned idx;
	Station s;

	/* Stations that only pass messages have no position and no text: not in this list (2.33). */
	if (!aprspos_report(frame, len) || !aprspos_source(frame, len, call))
		return;
	has_pos = aprspos_position(frame, len, &lat, &lon);
	for (idx = 0; idx < w->nsta; idx++) {
		unsigned k = 0;
		while (w->sta[idx].call[k] == call[k] && call[k])
			k++;
		if (w->sta[idx].call[k] == call[k])
			break;
	}
	if (idx == w->nsta) {
		if (w->nsta < STA_MAX)
			w->nsta++;
		idx = w->nsta - 1u;
		memset(&s, 0, sizeof s);
	} else {
		s = w->sta[idx];
	}
	while (idx > 0u) {
		w->sta[idx] = w->sta[idx - 1u];
		idx--;
	}
	set_text(s.call, sizeof s.call, call);
	s.ms = gAppsUptimeMs;
	if (has_pos) {
		s.lat = lat;
		s.lon = lon;
		s.has_pos = 1;
	}
	if (aprspos_comment(frame, len, text, sizeof text)) {
		upstr(text);
		set_text(s.text, sizeof s.text, text);
	}
	(void)aprspos_raw(frame, len, s.raw, sizeof s.raw);
	upstr(s.raw);
	/* A message is not covered by a beacon, nor is what the keys are doing. */
	if (pop_free(w) && !(w->view == VIEW_POP && w->pop_msg) && !is_mine(w, call) &&
	    (uint32_t)(gAppsUptimeMs - w->key_ms) >= 1500u && (!s.pop_ms || (uint32_t)(gAppsUptimeMs - s.pop_ms) >= POP_AGAIN)) {
		s.pop_ms = gAppsUptimeMs;
		set_text(w->pop_call, sizeof w->pop_call, call);
		pop_show(w, 0);
	}
	w->sta[0] = s;
	if (!w->sta_sel[0] && w->view == VIEW_ONE)
		set_text(w->sta_sel, sizeof w->sta_sel, s.call);
	if (w->view == VIEW_STA || w->view == VIEW_ONE)
		w->view_dirty = 1;
}

static __attribute__((noinline)) void msg_ack(Work *w, const char *from, const char *msgno)
{
	if (msgno[0] && (uint32_t)(gAppsUptimeMs - w->ack_ms) >= 3000u) {
		uint8_t info[24];
		unsigned ilen = aprspos_build_ack_info(from, msgno, info, sizeof info);

		if (ilen) {
			w->ack_ms = gAppsUptimeMs;
			tx_ui(w, info, ilen, 0);
		}
	}
}

/* Room for a new message at the top. The oldest goes, but not one still being sent or being read. */
static Msg *msg_add(Work *w, unsigned kind, const char *call, const char *text)
{
	int open = w->view == VIEW_MSG || w->view == VIEW_READ || w->view == VIEW_REPLY || w->view == VIEW_TYPE ||
		   (w->view == VIEW_POP && w->pop_msg);
	unsigned i, last;
	Msg *m;

	if (w->nmsg < MSG_MAX) {
		last = w->nmsg++;
	} else {
		for (last = MSG_MAX - 1u; last > 0u; last--)
			if (w->msgs[last].state != OUT_WAIT && !(open && last == w->msg_sel))
				break;
		if (!last)
			last = MSG_MAX - 1u;
	}
	for (i = last; i > 0u; i--)
		w->msgs[i] = w->msgs[i - 1u];
	if (open && w->nmsg > 1u && w->msg_sel < last)
		w->msg_sel++;                      /* the marked one stays marked */
	m = &w->msgs[0];
	memset(m, 0, sizeof *m);
	m->kind = (uint8_t)kind;
	set_text(m->call, sizeof m->call, call);
	set_text(m->text, sizeof m->text, text);
	m->ms = gAppsUptimeMs;
	w->view_dirty = 1;
	return m;
}

static void msg_del(Work *w, unsigned at)
{
	unsigned i;

	if (at >= w->nmsg)
		return;
	w->nmsg--;
	for (i = at; i < w->nmsg; i++)
		w->msgs[i] = w->msgs[i + 1u];
	if (w->msg_sel >= w->nmsg)
		w->msg_sel = w->nmsg ? (uint8_t)(w->nmsg - 1u) : 0u;
}

/* Messages typed here or picked from the quick replies (2.31): numbered, and sent again after 25, 50 and 100 s until the
 * other side acknowledges them. */
static __attribute__((noinline)) void out_put(Work *w, Msg *m)
{
	char t[TEXT_MAX + 8u];
	uint8_t info[TEXT_MAX + 20u];

	ps(ps(ps(t, m->text), "{"), m->msgno);
	m->sent_ms = gAppsUptimeMs;
	m->tries++;
	tx_ui(w, info, aprspos_build_msg_info(m->call, t, info, sizeof info), "MESSAGE SENT");
	w->view_dirty = 1;
}

static void out_start(Work *w, Msg *m)
{
	char *o = m->msgno;

	w->out_no = (uint16_t)((w->out_no + 1u) % 1000u);
	*o++ = 'K';                                /* not a number another app with this callsign would use */
	*o++ = (char)('0' + w->out_no / 100u);
	*o++ = (char)('0' + w->out_no / 10u % 10u);
	*o++ = (char)('0' + w->out_no % 10u);
	*o = 0;
	m->tries = 0;
	m->state = OUT_WAIT;
	out_put(w, m);
}

static void out_send(Work *w, const char *to, const char *text)
{
	out_start(w, msg_add(w, MSG_SENT, to, text));
	w->msg_sel = 0;
}

static void out_tick(Work *w)
{
	unsigned i;

	for (i = 0; i < w->nmsg; i++) {
		Msg *m = &w->msgs[i];

		if (m->state != OUT_WAIT || (uint32_t)(gAppsUptimeMs - m->sent_ms) < 12500u << (m->tries < 3u ? m->tries : 3u))
			continue;
		if (m->tries < OUT_TRIES) {
			out_put(w, m);
		} else {
			m->state = OUT_LOST;
			say(w, "NOT DELIVERED", 1);
			w->view_dirty = 1;
		}
	}
}

/* An ack or a refusal, also one that comes after the last try. */
static void out_acked(Work *w, const char *from, const char *msgno, int ack)
{
	unsigned i;

	for (i = 0; i < w->nmsg; i++) {
		Msg *m = &w->msgs[i];

		if ((m->state == OUT_WAIT || m->state == OUT_LOST) && same(m->call, from) && same(m->msgno, msgno)) {
			char b[24];

			m->state = ack ? OUT_ACK : OUT_REJ;
			ps(ps(b, ack ? "ACK FROM " : "REFUSED "), from);
			say(w, b, !ack);
			w->view_dirty = 1;
		}
	}
}

static __attribute__((noinline)) void handle_msg(Work *w, const uint8_t *frame, unsigned len)
{
	char from[10], to[10], text[68], msgno[6];
	unsigned i;
	int kind = aprspos_msg_parse(frame, len, from, to, text, sizeof text, msgno, sizeof msgno);
	int own = kind && w->own_call[0] && aprspos_call_match(to, w->own_call);
	Msg *m;

	if (kind == 2 && own)
		out_acked(w, from, msgno, text[0] == 'A');
	if (kind != 1)
		return;
	if (!own) {
		w->nother++;
		set_text(w->other, sizeof w->other, to);
		if (w->view == VIEW_MSG)
			w->view_dirty = 1;
		return;
	}
	upstr(text);
	/* The same one again, digipeated or sent anew as our ack was lost: it is acknowledged, not listed twice (2.31). */
	for (i = 0; i < w->nmsg; i++) {
		m = &w->msgs[i];
		if (m->kind != MSG_SENT && same(m->call, from) && same(m->msgno, msgno) && same(m->text, text) &&
		    (uint32_t)(gAppsUptimeMs - m->ms) < (msgno[0] ? 1800000u : 60000u))
			break;
	}
	if (i == w->nmsg) {
		char b[24];

		m = msg_add(w, MSG_IN, from, text);
		set_text(m->to, sizeof m->to, to);
		set_text(m->msgno, sizeof m->msgno, msgno);
		m->unread = 1;
		ps(ps(b, "MSG FROM "), from);
		say(w, b, 0);
		if (pop_free(w)) {
			w->msg_sel = 0;
			pop_show(w, 1);
		}
		w->news = w->behind;
		APP_Notify();                      /* the screen's light, the green LED, and in the background the envelope */
	}
	msg_ack(w, from, msgno);
}

static void heard(Work *w, const uint8_t *frame, unsigned len)
{
	char text[80];
	unsigned in;
	const uint8_t *f = frame;              /* what the screens show */
	unsigned flen = len;

	w->nrx++;
	/* Line 5: source callsign and distance. A frame without a valid source keeps the old TNC2 text. */
	record_station(w, frame, len);
	/* From an IGate: the station whose packet it carries is the one to show (2.32). */
	in = aprspos_inner(frame, len, w->scratch, sizeof w->scratch);
	if (in) {
		f = w->scratch;
		flen = in;
		record_station(w, f, flen);
	}
	w->last_len = 0;
	if (aprspos_line(f, flen, w->own_known, w->own_lat, w->own_lon, w->units, text)) {
		if (flen <= sizeof w->last_frame) {
			memcpy(w->last_frame, f, flen);
			w->last_len = (uint16_t)flen;
		}
		set_text(w->last, sizeof w->last, text);
	} else {
		set_text(w->last, sizeof w->last, "AX.25 FRAME");
	}
	handle_msg(w, frame, len);
	if (s_mode)
		APP_ModeSay(w->last, COLOR_RX);
}

static void dx_reset(Work *w)
{
	unsigned i;

	for (i = 0; i < AF_SL; i++) {
		w->dx[i].ones = 0;
		w->dx[i].ok = 0;
		w->dx[i].pairs = 0;
		w->dx[i].nb = 0;
	}
	w->dx_ph = 0;
}

/* The receive filters. REG_2B turns the receive audio filters off (bit 10 the 300 Hz high-pass, 9 the 3 kHz low-pass,
 * 8 the de-emphasis); REG_58 bits 9-8 are the FSK receive gain, 3 in the firmware's value. */
static const uint16_t SET_2B[RX_SETS]  = { 0x0000u, 0x0100u, 0x0700u, 0x0000u };
static const uint16_t SET_58[RX_SETS]  = { 0x0300u, 0x0300u, 0x0300u, 0x0100u };
static const char     SET_TAG[RX_SETS][10] = { "1 NORMAL", "2 NO DEEM", "3 FLAT", "4 LOW" };

/* The chip has no Bell 202 (1200/2200 Hz) mode: 2200 is between the 1800 and the 2400 of the two it has. REG_58 bits
 * 12-10 are the RX mode, 3-1 the filter of the chip's modem: 1 goes with 1200/1800, 3 with 1200/2400. The other
 * two (+) swap the filters, to be tried (2.29). It has nothing to do with the channel being wide or narrow. */
static const uint16_t TONE_58[RX_TONES] = { 7u << 10 | 1u << 1, 4u << 10 | 3u << 1, 7u << 10 | 3u << 1, 4u << 10 | 1u << 1 };
static const char     TONE_TAG[RX_TONES][12] = { "1200/1800", "1200/2400", "1200/1800+", "1200/2400+" };

static unsigned rx_kind(const Work *w)
{
	return w->audio ? RX_KINDS : w->rxset + RX_SETS * w->rxtone;
}

static void rx_filters(Work *w, int on)
{
	uint16_t off = w->audio ? 0x0700u : SET_2B[w->rxset];   /* the audio input decodes best without any (0.3) */

	if (on && off) {
		uint16_t now = BK4819_ReadRegister(0x2Bu), want;

		if (!w->own2b)
			w->keep2b = now;
		w->own2b = 1;
		want = (uint16_t)((w->keep2b & ~0x0700u) | off);
		if (now != want)
			BK4819_WriteRegister(0x2Bu, want);
	} else if (w->own2b) {
		BK4819_WriteRegister(0x2Bu, w->keep2b);
		w->own2b = 0;
	}
}

/* The receiver's audio as samples (0.3). It is the system's RX AUDIO feature, new after 1.0.28: declared here, as an app built
 * for 1.0.27 does not find it in the system's headers. */
#define RXA_FEATURE 0xD519u
typedef struct {
	uint16_t size, rev;
	bool (*start)(WireTap_t tap);
	bool (*internal)(void);
} RxaFeature_t;

static const RxaFeature_t *rxa(void)
{
	const RxaFeature_t *f = (const RxaFeature_t *)SYS_Feature(RXA_FEATURE, 1);

	return f && f->size >= sizeof *f && f->start ? f : 0;
}

/* In the capture's interrupt, 32 samples at a time. */
static void au_tap(const int16_t *x, uint32_t n)
{
	static uint32_t was;
	uint32_t f = WIRE_Filled();
	Work *w = s_w;

	if (w)
		af_feed(&w->af, x, n, f >= was ? f - was : 0u);
	was = f;
}

/* REG_48 bits 9-0 at the highest for the converter; the speaker is off meanwhile. REG_47 bits 11-8: the FM audio stays on
 * with the squelch closed, so that no packet loses its start. The system writes both anew at times. */
static void au_hold(Work *w)
{
	uint16_t v = BK4819_ReadRegister(0x47u);

	if ((v & 0x0F00u) != 0x0100u) {
		BK4819_WriteRegister(0x47u, (uint16_t)((v & ~0x0F00u) | 0x0100u));
		w->own47 = 1;
	}
	if (BK4819_ReadRegister(0x48u) != 0xB3BFu)
		BK4819_WriteRegister(0x48u, 0xB3BFu);
}

static void vol_back(void)
{
	unsigned v = gVfo.volume, g = v > 15u ? 63u : v * 4u + (v ? 3u : 0u);

	BK4819_WriteRegister(0x48u, (uint16_t)((0xB00Fu | g << 4) & 0xB3FFu));
}

static void mute_set(Work *w, int on);

/* The input to use now: the audio only with the app on the screen, as it takes the speaker. */
static int au_wanted(const Work *w)
{
	return w->rxin == IN_AUDIO && !w->behind && !w->au_fail && rxa() != 0;
}

/* Start the receiver. SetSync(0, 0) gives the firmware its own sync words back. */
static void rx_start(Work *w)
{
	const FskRxStat_t *st;

	dx_reset(w);
	w->dx_win = w->dx_quiet = SYSTEM_Ms();
	if (au_wanted(w)) {
		mute_set(w, 0);
		af_init(&w->af);
		if (rxa()->start(au_tap)) {
			w->audio = w->modem = 1;
			rx_filters(w, 1);
			au_hold(w);
			return;
		}
		w->au_fail = 1;
		say(w, "AUDIO INPUT IS TAKEN", 1);
	}
	rx_filters(w, 1);
	FSKRX_Start(0);
	FSKRX_SetSync(DX_SYNC, DX_SYNC);
	st = FSKRX_Stat();
	if (st) {
		w->dx_words = st->words;
		w->dx_syncs = st->syncs;
	}
	w->modem = 1;
}

static void rx_stop(Work *w)
{
	if (w->audio) {
		WIRE_Stop();
		w->audio = 0;
		if (w->own47 && !RADIO_Carrier())
			BK4819_WriteRegister(0x47u, (uint16_t)(BK4819_ReadRegister(0x47u) & ~0x0F00u));
		w->own47 = 0;
		vol_back();
	} else if (w->modem) {
		FSKRX_Stop();
	}
	w->modem = 0;
	rx_filters(w, 0);
}

static void test_reset(Work *w)
{
	memset(w->test_n, 0, sizeof w->test_n);
	memset(w->test_ok, 0, sizeof w->test_ok);
	w->test_ms = w->test_slot = SYSTEM_Ms();
	w->view_dirty = 1;
}

static void rx_choose(Work *w, unsigned set, unsigned tone)
{
	if (w->test_on && set != w->rxset)         /* counts with another filter don't compare */
		test_reset(w);
	rx_stop(w);
	w->rxset = (uint8_t)(set % RX_SETS);
	w->rxtone = (uint8_t)(tone % RX_TONES);
	w->own_dirty = 1;                          /* saved when the storage allows it */
	rx_start(w);
}

/* RX TEST (2.29): the four choices of tones take turns, a minute each, and count what they hear and decode. Only between
 * transmissions, so that none is cut. It goes on with the screen left and in the background. */
static void test_start(Work *w)
{
	w->test_on = 1;
	w->test_back = w->rxtone;
	w->test_sel = 0;
	test_reset(w);
}

static void test_end(Work *w, unsigned tone)
{
	w->test_on = 0;
	rx_choose(w, w->rxset, tone);
}

/* Not on another frequency behind the main screen, and not for ever. */
static int test_counts(const Work *w)
{
	return w->test_on && !(w->behind && gVfo.freq != w->home_freq) && w->test_n[w->rxtone] < TEST_CAP;
}

static void test_tick(Work *w)
{
	uint32_t now = SYSTEM_Ms(), on = now - w->test_slot;

	if (!w->test_on || !w->modem || on < TEST_SLOT || now - w->dx_flag_ms < 1000u)
		return;
	if (on < TEST_SLOT + TEST_LATE && (w->dx_on || RADIO_Carrier()))
		return;
	rx_stop(w);
	w->rxtone = (uint8_t)((w->rxtone + 1u) % RX_TONES);
	w->test_slot = now;
	w->dx_on = 0;
	w->view_dirty = 1;
	rx_start(w);
}

static unsigned test_good(const Work *w, unsigned t)
{
	return w->test_ok[t] < w->test_n[t] ? w->test_ok[t] : w->test_n[t];
}

/* The tones in order, the one that decodes the largest part first. */
static void test_order(const Work *w, uint8_t *o)
{
	unsigned i, k;

	for (i = 0; i < RX_TONES; i++) {
		for (k = i; k; k--) {
			unsigned a = o[k - 1u];
			uint32_t was = (uint32_t)test_good(w, a) * (w->test_n[i] ? w->test_n[i] : 1u);
			uint32_t is = (uint32_t)test_good(w, i) * (w->test_n[a] ? w->test_n[a] : 1u);

			if (was >= is)
				break;
			o[k] = (uint8_t)a;
		}
		o[k] = (uint8_t)i;
	}
}

/* 0: too few heard yet; 1: the first two are too close, the difference may be chance; 2: the first is the best (the
 * difference is over two standard deviations, and it decoded no fewer packets than any other: a choice that only hears
 * fewer transmissions is not better). */
static int test_verdict(const Work *w, const uint8_t *o)
{
	uint64_t n1 = w->test_n[o[0]], n2 = w->test_n[o[1]], k1 = test_good(w, o[0]), k2 = test_good(w, o[1]), d;
	unsigned i;

	for (i = 0; i < RX_TONES; i++)
		if (w->test_n[i] < TEST_MIN)
			return 0;
	for (i = 1; i < RX_TONES; i++)
		if (test_good(w, o[i]) > k1)
			return 1;
	d = k1 * n2 - k2 * n1;
	return d * d * (n1 + n2) > 4u * (k1 + k2) * (n1 + n2 - k1 - k2) * n1 * n2 ? 2 : 1;
}

/* The firmware writes its own bit clock and window at every arm: put ours in and restart the FIFO. Once they are
 * set this does nothing until the next arm, so it never cuts a window. */
static void rx_patch(const Work *w)
{
	uint16_t r5d, r59, r58 = BK4819_ReadRegister(BK4819_REG_58);

	if (!(r58 & 1u))
		return;
	r5d = BK4819_ReadRegister(BK4819_REG_5D);
	if ((r5d & DX_WINDOW) == DX_WINDOW && BK4819_ReadRegister(BK4819_REG_72) == DX_CLOCK)
		return;
	r59 = (uint16_t)(BK4819_ReadRegister(BK4819_REG_59) & 0x00FFu);
	BK4819_WriteRegister(BK4819_REG_58, (uint16_t)((r58 & ~0x1F0Eu) | SET_58[w->rxset] | TONE_58[w->rxtone]));
	BK4819_WriteRegister(BK4819_REG_72, DX_CLOCK);
	BK4819_WriteRegister(BK4819_REG_5D, (uint16_t)(r5d | DX_WINDOW));
	BK4819_WriteRegister(BK4819_REG_59, (uint16_t)(0x4000u | r59));
	BK4819_WriteRegister(BK4819_REG_59, (uint16_t)(0x1000u | r59));
}

static void dx_heard(Work *w)
{
	if (w->dx_on)
		return;
	w->dx_on = 1;
	w->nheard[rx_kind(w)]++;
	if (test_counts(w)) {
		w->test_n[w->rxtone]++;
		w->view_dirty = 1;
	}
	w->dx_rssi = RADIO_Rssi();
}

/* Two flags back to back: a preamble or a frame's end. A few pairs in a row don't happen in noise. */
static void dx_pair(Work *w, Dx *x)
{
	uint32_t now = SYSTEM_Ms();

	if (!w->dx_on && now - w->dx_flag_ms > 1000u)
		w->dx_on_ms = now;
	w->dx_flag_ms = now;
	if (x->pairs < DX_HEARD)
		x->pairs++;
	if (x->pairs == DX_HEARD)
		dx_heard(w);
}

/* Is it an APRS frame: 2 to 10 addresses of capitals, digits and spaces, a UI frame without layer 3, text? */
static int dx_sane(const uint8_t *b, unsigned n)
{
	unsigned i, k = 0;

	do {
		if (k + 7u > n || k >= 70u)
			return 0;
		for (i = 0; i < 6u; i++) {
			uint8_t c = b[k + i] >> 1;

			if ((b[k + i] & 1u) || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' '))
				return 0;
		}
		k += 7u;
	} while (!(b[k - 1u] & 1u));
	if (k < 14u || k + 2u >= n || (b[k] & 0xEFu) != 0x03u || b[k + 1u] != 0xF0u)
		return 0;
	for (k += 2u; k < n; k++)
		if (b[k] < 0x1Cu && b[k] != 9u && b[k] != 10u && b[k] != 13u)
			return 0;
	return 1;
}

static uint16_t dx_step(uint16_t c)
{
	return (c & 1u) ? (uint16_t)(c >> 1 ^ 0x8408u) : (uint16_t)(c >> 1);
}

/* A bad FCS. One wrong sample makes the two data bits beside it wrong (NRZI). The FCS is linear: its error tells where such a pair is. Mended only if the result is an APRS frame, as
 * about 1 in 15 broken frames fits by chance. Returns 1 when mended. */
static int dx_mend(uint8_t *b, unsigned n, uint16_t err)
{
	unsigned gap, bits = (n - 2u) * 8u;    /* the data; an error in the FCS itself is left */

	for (gap = 1; gap <= DX_GAP; gap++) {
		uint16_t q = 0x8408u;              /* the FCS error of a wrong last data bit */
		unsigned i, at;

		for (i = 0; i < gap; i++)
			q = dx_step(q);
		q ^= 0x8408u;                      /* and of the pair that ends with it */
		for (at = bits - 1u; at >= gap; at--, q = dx_step(q)) {
			unsigned a = at - gap;

			if (q != err)
				continue;
			b[at >> 3] ^= (uint8_t)(1u << (at & 7u));
			b[a >> 3] ^= (uint8_t)(1u << (a & 7u));
			if (dx_sane(b, n - 2u))
				return 1;
			b[at >> 3] ^= (uint8_t)(1u << (at & 7u));
			b[a >> 3] ^= (uint8_t)(1u << (a & 7u));
		}
	}
	return 0;
}

/* What a wrong level does to the FCS: the level of bit p makes p and p + 1 wrong. bits: the data, before the FCS. */
static uint16_t dx_wrong(unsigned p, unsigned bits)
{
	uint16_t e = 0;
	unsigned q, i;

	for (q = p; q < p + 2u && q < bits + 16u; q++) {
		uint16_t c = 0x8408u;

		if (q >= bits) {
			e ^= (uint16_t)(1u << (q - bits));
			continue;
		}
		for (i = q; i + 1u < bits; i++)
			c = dx_step(c);
		e ^= c;
	}
	return e;
}

static void dx_flip(uint8_t *b, unsigned p, unsigned n)
{
	unsigned q;

	for (q = p; q < p + 2u && q < n * 8u; q++)
		b[q >> 3] ^= (uint8_t)(1u << (q & 7u));
}

/* The audio input knows which levels were in doubt, by lost samples or two tones as strong (0.3): only those are tried, one
 * or two of them. That fits by chance far less often than trying all. */
static int dx_mend_doubt(Dx *x, unsigned n, uint16_t err)
{
	uint16_t e[DOUBTS];
	unsigned i, k;

	for (i = 0; i < x->nd; i++)
		e[i] = dx_wrong(x->doubt[i], (n - 2u) * 8u);
	for (i = 0; i < x->nd; i++)
		for (k = i; k < x->nd; k++) {
			if ((k == i ? e[i] : e[i] ^ e[k]) != err)
				continue;
			dx_flip(x->buf, x->doubt[i], n);
			if (k != i)
				dx_flip(x->buf, x->doubt[k], n);
			if (dx_sane(x->buf, n - 2u))
				return 1;
			dx_flip(x->buf, x->doubt[i], n);
			if (k != i)
				dx_flip(x->buf, x->doubt[k], n);
		}
	return 0;
}

static void dx_frame(Work *w, Dx *x, unsigned n)
{
	uint32_t now = SYSTEM_Ms();
	uint16_t f, g;
	int mended = 0;

	if (n < DX_MIN)
		return;
	f = kiss_fcs(x->buf, n - 2u);
	g = (uint16_t)(x->buf[n - 2u] | x->buf[n - 1u] << 8);
	if (f != g) {
		if (!w->dx_on)
			return;                    /* noise */
		if (!(w->audio ? dx_mend_doubt(x, n, (uint16_t)(f ^ g)) : dx_mend(x->buf, n, (uint16_t)(f ^ g)))) {
			if (!w->audio || x == &w->dx[AF_SL / 2u])   /* one of the slicers speaks for all */
				w->nbad++;
			return;
		}
		mended = 1;
		f = kiss_fcs(x->buf, n - 2u);
	}
	if (f == w->dx_last && now - w->dx_ms < DX_DUP_MS)
		return;                            /* the other stream's copy */
	w->dx_last = f;
	w->dx_ms = now;
	dx_heard(w);
	w->nok[rx_kind(w)]++;
	if (test_counts(w)) {
		w->test_ok[w->rxtone]++;
		w->view_dirty = 1;
	}
	if (mended)
		w->nmend++;
	heard(w, x->buf, n - 2u);
}

static void dx_bit(Work *w, Dx *x, unsigned bit)
{
	if (!bit && x->ones == 5u) {               /* a stuffed 0 */
		x->ones = 0;
		return;
	}
	if (!bit && x->ones == 6u) {               /* a flag: what came before it is a frame, if it fits */
		if (x->ok && x->nb == 7u)
			dx_pair(w, x);
		else
			x->pairs = 0;
		if (x->ok && x->nb > 7u && !((x->nb - 7u) & 7u))
			dx_frame(w, x, (x->nb - 7u) >> 3);
		x->ok = 1;
		x->nb = 0;
		x->nd = 0;
		x->ones = 0;
		return;
	}
	if (!bit) {
		x->ones = 0;
	} else if (++x->ones >= 7u) {              /* 7 ones: not a frame, wait for a flag */
		x->ones = 7;
		x->ok = 0;
	}
	if (!x->ok)
		return;
	if (x->nb >= DX_MAX * 8u + 7u) {           /* 7 more: the closing flag's first bits */
		x->ok = 0;
		return;
	}
	if (x->nb < DX_MAX * 8u) {
		if (!(x->nb & 7u))
			x->buf[x->nb >> 3] = 0;
		x->buf[x->nb >> 3] |= (uint8_t)(bit << (x->nb & 7u));
	}
	x->nb++;
}

/* 16 samples: the low byte came first, its high bit first. NRZI: no change of tone is a 1. */
static void dx_word(Work *w, uint16_t v)
{
	unsigned i;

	v = (uint16_t)(v << 8 | v >> 8);
	for (i = 0; i < 16u; i++) {
		uint8_t lvl = (uint8_t)(v >> (15u - i) & 1u);
		Dx *x = &w->dx[w->dx_ph];
		unsigned bit = lvl == x->lvl;

		w->dx_ph ^= 1u;
		x->lvl = lvl;
		dx_bit(w, x, bit);
	}
}

/* A long frame has no flags inside: while the carrier stays on it is still the same transmission. */
static void dx_over(Work *w, uint32_t now)
{
	if (now - w->dx_flag_ms > 3500u || (now - w->dx_flag_ms > 1000u && now - w->dx_quiet > 100u))
		w->dx_on = 0;
}

/* Decode what the capture interrupt has put by (0.3). */
static void au_poll(Work *w)
{
	uint32_t now;
	unsigned k;

	for (k = 0; k < AF_SL; k++) {
		Dx *x = &w->dx[k];
		int v;

		while ((v = af_take(&w->af, k)) != -1) {
			unsigned bit = (unsigned)v & AF_LEVEL;

			if (v == -2) {                 /* the main loop was held up for too long */
				x->ones = x->ok = x->pairs = 0;
				x->nb = 0;
				continue;
			}
			if (v & AF_DOUBT && x->ok && x->nd < DOUBTS)
				x->doubt[x->nd++] = x->nb;
			dx_bit(w, x, bit == x->lvl);       /* NRZI: no change of tone is a 1 */
			x->lvl = (uint8_t)bit;
		}
	}
	now = SYSTEM_Ms();
	if (RADIO_Carrier())
		w->dx_quiet = now;
	dx_over(w, now);
	if (now - w->au_ms >= 1000u) {
		k = af_level(&w->af) / 4u;
		if (w->dx_on)                      /* of a transmission, not of the noise after it */
			w->au_level = (uint8_t)(k > 255u ? 255u : k);
		w->au_ms = now;
	}
	rx_filters(w, 1);
	au_hold(w);
}

/* Decode the words the chip delivered since the last call. */
static void dx_poll(Work *w)
{
	const FskRxStat_t *st = FSKRX_Stat();
	uint16_t v[FSKRX_RAW];
	uint32_t now = SYSTEM_Ms();
	unsigned n, d, i;

	if (!st)
		return;
	if (st->syncs != w->dx_syncs) {            /* a new window: the samples start over */
		w->dx_syncs = st->syncs;
		w->dx_win = now;
		dx_reset(w);
	}
	d = (uint16_t)(st->words - w->dx_words);
	w->dx_words = st->words;
	if (d) {
		n = FSKRX_Raw(v);
		if (d > n) {                       /* fell behind: what is left does not join on */
			dx_reset(w);
			d = n;
		}
		for (i = n - d; i < n; i++)
			dx_word(w, v[i]);
	}
	/* Decoding took time and may have set dx_flag_ms: with the older time the differences below would wrap around, and the
	 * transmission would end in its middle, to be counted again, not mended and drawn over (0.2). */
	now = SYSTEM_Ms();
	/* A window ends after 6.8 s wherever it is, maybe in a packet: start an old one again in a quiet moment. */
	if (RADIO_Carrier())
		w->dx_quiet = now;
	dx_over(w, now);
	if (now - w->dx_win >= 5000u && now - w->dx_quiet >= 300u && now - w->dx_flag_ms >= 1000u)
		rx_start(w);
	rx_filters(w, 1);                          /* RADIO_Apply may have written it */
	rx_patch(w);
}

/* A packet is coming in: drawing takes long enough for the chip's FIFO to overflow. The audio comes by interrupt. */
static int rx_busy(const Work *w)
{
	uint32_t now = SYSTEM_Ms();

	return !w->audio && w->dx_on && now - w->dx_flag_ms < 3000u && now - w->dx_on_ms < DX_HOLD_MAX &&
	       (now - w->dx_flag_ms < DX_HOLD_MS || RADIO_Carrier());
}

static void poll_rx(Work *w)
{
	const uint8_t *f;

	if (!w->modem)
		return;
	if (w->audio) {
		au_poll(w);
		return;
	}
	(void)FSKRX_Poll(&f);                      /* moves the chip's FIFO into FSKRX_Raw() */
	dx_poll(w);
}

/* Workaround for NRFB (BK4819 REG_00 = 0x4829), as in RNS TNC, TNC BLE and APRS: RADIO_SendAfsk turns on the local
 * monitor (BK4819_TxMonitor), whose REG_48 = 0xB8A2 write kills the tone modulation, so only a bare carrier goes out.
 * RADIO_TxTone(17, false) starts the same single-tone generator with the monitor off; Bell 202 (1200/2200 Hz,
 * 1200 baud) is then keyed on REG_71/REG_72 with the core's HDLC, NRZI and timing rules. Nothing is heard locally. */
#define AFSK_MARK_HZ    1200u
#define AFSK_SPACE_HZ   2200u
#define AFSK_POST_FLAGS 3u

typedef struct {
	uint32_t t0, tps, bits;            /* start, timer ticks per second, bits sent so far */
	uint16_t mark, space;
	uint8_t  level;                    /* NRZI line level: 1 mark, 0 space */
} Afsk;

static uint16_t afsk_word(uint32_t hz)
{
	return (uint16_t)((hz * 1032444u + 50000u) / 100000u);
}

/* One data bit: a 0 changes the tone, a 1 keeps it. Returns when its 1/1200 s is over. */
static void afsk_bit(Afsk *a, unsigned bit)
{
	if (!bit)
		a->level ^= 1u;
	BK4819_WriteRegister(BK4819_REG_71, a->level ? a->mark : a->space);
	a->bits++;
	while (SYSTEM_Raw() - a->t0 < a->bits * (a->tps / 8u) / 150u)
		;
	if (!(a->bits & 63u))
		SYSTEM_WatchdogClear();
}

static void afsk_flags(Afsk *a, unsigned n)
{
	unsigned i;

	while (n--)
		for (i = 0; i < 8u; i++)
			afsk_bit(a, (0x7Eu >> i) & 1u);
}

static __attribute__((noinline)) int send_afsk(const uint8_t *frame, unsigned len, unsigned pre)
{
	Afsk a;
	unsigned i, k, ones = 0;

	if (!RADIO_TxTone(17, false))
		return 0;
	a.mark = afsk_word(AFSK_MARK_HZ);
	a.space = afsk_word(AFSK_SPACE_HZ);
	a.tps = SYSTEM_TicksPerSec();
	a.bits = 0;
	a.level = 1;
	BK4819_WriteRegister(BK4819_REG_72, 0);
	a.t0 = SYSTEM_Raw();
	afsk_flags(&a, pre ? pre : 1u);
	for (i = 0; i < len; i++) {
		for (k = 0; k < 8u; k++) {
			unsigned bit = (frame[i] >> k) & 1u;

			afsk_bit(&a, bit);
			ones = bit ? ones + 1u : 0u;
			if (ones == 5u) {          /* bit stuffing */
				afsk_bit(&a, 0);
				ones = 0;
			}
		}
	}
	afsk_flags(&a, AFSK_POST_FLAGS);
	RADIO_TxToneOff();
	return 1;
}

/* Transmit one AX.25 frame (FCS already appended) through the radio's own TX checks. */
/* MUTE (2.30): the chip's audio gain (REG_48 bits 9-4) at 0, as volume 0 has it, while the radio is on the APRS frequency.
 * The modem is before it. The firmware writes the register anew when it tunes, so another VFO is never muted; the value
 * put back is its BK4819_SetVolume(). Not in a transmission: the register takes part in the tones on NRFB. */
static void mute_set(Work *w, int on)
{
	uint16_t now;

	if (!on && !w->muted)
		return;
	now = BK4819_ReadRegister(0x48u);
	if (on) {
		if (now & 0x03F0u)
			BK4819_WriteRegister(0x48u, (uint16_t)(now & ~0x03F0u));
	} else if (!(now & 0x03F0u)) {
		vol_back();
	}
	w->muted = (uint8_t)(on != 0);
}

static void mute_tick(Work *w)
{
	if (w->audio)                              /* silent already, and the register is the converter's */
		return;
	mute_set(w, w->mute && RADIO_State() != RADIO_TX && !(w->behind && gVfo.freq != w->home_freq));
}

static int tx_frame(Work *w, const uint8_t *frame, unsigned n, const char *ok_msg)
{
	const char *why;
	unsigned pre;
	uint16_t tone;
	uint8_t pid;
	int ok;

	APP_OwnSide();
	why = RADIO_TxRefusal();
	if (why) {
		w->ndeny++;
		say(w, why, 1);
		return 0;
	}
	/* Behind the main screen the VFO may be on a repeater by now: nothing goes out there by itself. */
	if (w->behind && gVfo.freq != w->home_freq) {
		w->ndeny++;
		say(w, "OTHER FREQUENCY", 1);
		return 0;
	}
	pre = kiss_preamble_flags(w->kiss.txdelay_ms);
	tone = gVfo.tx_tone;
	pid = gVfo.ptt_id;
	rx_stop(w);
	mute_set(w, 0);
	gVfo.tx_tone = 0;
	gVfo.ptt_id = 0;
	ok = RADIO_StartTx();
	if (ok) {
		ok = send_afsk(frame, n, pre);
		RADIO_EndTx();
	}
	gVfo.tx_tone = tone;
	gVfo.ptt_id = pid;
	rx_start(w);
	if (ok) {
		w->ntx++;
		w->warn = 0;
		if (ok_msg)
			say(w, ok_msg, 0);
	} else {
		w->ndeny++;
		why = RADIO_TxRefusal();
		say(w, why ? why : "TX REFUSED", 1);
	}
	return ok;
}

/* The symbols of the setup, in the main table. */
#define ICONS 6u
static const char ICON_CODE[ICONS + 1u] = "[>-b;s";
static const char ICON_TAG[ICONS][8] = { "WALKING", "CAR", "HOUSE", "BIKE", "CAMPING", "BOAT" };

static int bcn_ready(const Work *w)
{
	return w->own_call[0] && w->own_known;
}

static void send_beacon(Work *w, const char *ok_msg)
{
	uint8_t info[BTEXT_MAX + 24u];

	if (!bcn_ready(w)) {
		say(w, w->own_call[0] ? "NO POSITION: * AND 2" : "NO CALLSIGN: * AND 1", 1);
		return;
	}
	tx_ui(w, info, aprspos_build_pos(w->own_lat, w->own_lon, ICON_CODE[w->icon % ICONS], w->bcn_text, info, sizeof info), ok_msg);
}

static const uint8_t BCN_MIN[4] = { 0u, 10u, 15u, 30u };

static void try_beacon(Work *w)
{
	if (!w->bcn_mode || !bcn_ready(w))
		return;
	if ((uint32_t)(gAppsUptimeMs - w->bcn_ms) < (uint32_t)BCN_MIN[w->bcn_mode & 3u] * 60000u)
		return;
	w->bcn_ms = gAppsUptimeMs;
	send_beacon(w, "AUTO BEACON");
}

static void try_tx(Work *w)
{
	unsigned n;

	if (!kiss_pending(&w->kiss)) {
		w->csma_start = 0;
		return;
	}
	if (!w->csma_start) {
		w->csma_start = gAppsUptimeMs ? gAppsUptimeMs : 1u;
		w->csma_next = w->csma_start;
	}
	APP_OwnSide();
	if (!kiss_csma(&w->kiss, RADIO_Carrier() ? 1 : 0, gAppsUptimeMs, w->csma_start, &w->csma_next, Random(256)))
		return;
	n = kiss_take(&w->kiss, w->scratch, sizeof w->scratch);
	w->csma_start = 0;
	if (!n)
		return;
	pump_in(w);
	tx_frame(w, w->scratch, n, "SENT");
	pump_in(w);
}

static void work(Work *w)
{
	pump_in(w);
	mute_tick(w);
	poll_rx(w);
	test_tick(w);
	try_tx(w);
	try_beacon(w);
	out_tick(w);
	(void)flush_pend(w);
}

/* Bluetooth off, or back to the system. */
static void disarm(Work *w)
{
	gBtRaw.acl = 0;
	gBtRaw.evt = 0;
	gBtRaw.adv = 0;
	gBtRaw.adv_len = 0;
	gBtRaw.ver = 0;
	gBtRaw.links = 0;
	gBtRaw.own = 0;
	w->down_pending = 0;
	if (w->up) {
		ll_hci_disconnect(w->handle, 0x13);
		w->up = 0;
		w->gatt.cccd = 0;
	}
	w->gps = 0;
	BT_Raw(false);
	w->bt_ok = 0;
}

static void shut(Work *w)
{
	if (gBtRaw.own == w)
		disarm(w);
	mute_set(w, 0);
	rx_stop(w);
	FSKRX_SetSync(0, 0);                       /* the firmware's own sync words, for the next app */
}

static int arm(Work *w)
{
	gBtRaw.adv = w->adv;
	gBtRaw.adv_len = w->adv_len;
	gBtRaw.addr = w->addrmode;
	gBtRaw.ver = 1;
	gBtRaw.acl = on_acl;
	gBtRaw.evt = on_evt;
	gBtRaw.own = w;
	gBtRaw.links = w->up ? 1u : 0u;
	if (!(BT_Caps() & BT_CAP_LE_DATA)) {
		w->bt_ok = 0;
		say(w, "NO BLE", 1);
		return 0;
	}
	w->bt_ok = BT_Raw(true) ? 1u : 0u;
	if (!w->bt_ok)
		say(w, "BT FAILED", 1);
	return w->bt_ok;
}

static void ensure(Work *w)
{
	if (ble_wanted(w)) {
		if (gBtRaw.acl != on_acl || gBtRaw.own != w)
			arm(w);
	} else if (gBtRaw.own == w && (!w->ble_done || (uint32_t)(gAppsUptimeMs - w->ble_ms) >= 3000u)) {
		disarm(w);                         /* after the answer to the phone has gone out */
		if (w->ble == BLE_ONCE)
			say(w, "GOT POS., BT IS OFF", 0);
		w->view_dirty = 1;
	}
	if (w->modem && w->audio != au_wanted(w))
		rx_stop(w);
	if (!w->modem)
		rx_start(w);
}

static const StorageFeature_t *store(void)
{
	const StorageFeature_t *s = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, APPDATA_FEATURE_REV);

	if (!s || s->size < sizeof *s || !s->load || !s->save)
		return 0;
	return s;
}

/* The transmit settings (2.16). The defaults are Direwolf's: TXDELAY 30, PERSIST 63, SLOTTIME 10 (10 ms units). */
#define TXD_MIN  100u
#define TXD_MAX  1000u                   /* kiss_preamble_flags sends 1 s at most */
#define TXD_STEP 50u
#define SLOT_MIN 10u
#define SLOT_MAX 500u
#define P_STEP   16u
#define P_MIN    15u
#define TXD_DEF  300u
#define P_DEF    63u
#define SLOT_DEF 100u

static void set_apply(Work *w)
{
	w->kiss.txdelay_ms = w->set_txd;
	w->kiss.persist = w->set_p;
	w->kiss.slot_ms = w->set_slot;
}

static unsigned set_step(unsigned v, int up, unsigned step, unsigned lo, unsigned hi)
{
	if (up)
		return v + step > hi ? hi : v + step;
	if (v <= lo)                               /* a smaller one can be typed */
		return v;
	return v < lo + step ? lo : v - step;
}

static const char REPLY_DEF[REPLIES][REPLY_MAX + 1u] = { "OK", "QSL", "73", "ON MY WAY", "WAIT" };

static void set_default(Work *w)
{
	w->set_txd = TXD_DEF;
	w->set_p = P_DEF;
	w->set_slot = SLOT_DEF;
	memcpy(w->reply, REPLY_DEF, sizeof w->reply);
}

/* The record of the app's storage (0.3), under MODE_KEY:
 *   0 REC_MARK  1 input << 4 | tones << 2 | filter  2 from where the position is  3-6 latitude  7-10 longitude
 *   11 units | mute << 4  12 auto beacon  13 symbol  14 Bluetooth  15 TX delay / 10 ms  16 persistence  17 slot / 10 ms
 *   18-26 callsign, then the beacon's text and the five replies, a length and the characters each.
 * Until 0.2 the first byte was 0x10 to 0x1F and the beacon was the phone's frame: load_old() takes over what is in it. */
#define REC_MARK 0x31u
#define REC_TEXT 27u
#define REC_MAX  (REC_TEXT + 1u + BTEXT_MAX + REPLIES * (REPLY_MAX + 1u))
#define OLD_FRAME 128u                       /* the longest frame of the old record */
#define OLD_MAX  (13u + OLD_FRAME + 4u + 20u + REPLIES * 19u)
_Static_assert(REC_MAX <= APPDATA_CAPACITY, "what an app may keep");
_Static_assert(REC_MAX <= KISS_AIR_MAX && OLD_MAX <= KISS_AIR_MAX, "the record is put together in scratch");

static void put32(uint8_t *p, int32_t v)
{
	memcpy(p, &v, 4);
}

static int32_t get32(const uint8_t *p)
{
	int32_t v;

	memcpy(&v, p, 4);
	return v;
}

static int pos_ok(int32_t lat, int32_t lon)
{
	return lat >= -90 * 6000 && lat <= 90 * 6000 && lon >= -180 * 6000 && lon <= 180 * 6000;
}

/* A length and that many characters, into dst of cap bytes. Returns where the next one starts, 0 if the record ends. */
static unsigned get_text(const uint8_t *m, unsigned at, unsigned n, char *dst, unsigned cap)
{
	unsigned i, k;

	if (at >= n || at + 1u + m[at] > n)
		return 0;
	k = m[at];
	for (i = 0; i < cap; i++)
		dst[i] = i < k && i + 1u < cap ? (char)m[at + 1u + i] : 0;
	return at + 1u + k;
}

static void load_replies(Work *w, const uint8_t *m, unsigned at, unsigned n)
{
	unsigned i;

	for (i = 0; i < REPLIES && at && at < n; i++)
		if (m[at])
			at = get_text(m, at, n, w->reply[i], sizeof w->reply[i]);
		else
			at++;
}

static void load_call(Work *w, const uint8_t *m)
{
	char c[10];

	memcpy(c, m, 9);
	c[9] = 0;
	if (aprspos_call_ok(c))
		set_text(w->own_call, sizeof w->own_call, c);
}

static void load_times(Work *w, const uint8_t *q)
{
	if (q[0] >= TXD_MIN / 10u && q[0] <= TXD_MAX / 10u && q[2] >= SLOT_MIN / 10u && q[2] <= SLOT_MAX / 10u) {
		w->set_txd = (uint16_t)(q[0] * 10u);
		w->set_p = q[1];
		w->set_slot = (uint16_t)(q[2] * 10u);
		set_apply(w);
	}
}

/* A record of 0.1 or 0.2: 10 bytes of position, units, beacon time, the phone's beacon, 0x5A and the times, 0x5B and what was
 * typed here. */
static void load_old(Work *w, const uint8_t *m, uint32_t n)
{
	unsigned at;

	w->rxset = m[0] & 3u;
	w->rxtone = m[0] >> 2 & 3u;
	if (n < 13u)
		return;
	if (m[1] == 1u && pos_ok(get32(m + 2), get32(m + 6))) {
		w->own_lat = get32(m + 2);
		w->own_lon = get32(m + 6);
		w->own_known = POS_PHONE;
	}
	w->units = (m[10] & 3u) % 3u;
	w->mute = m[10] >> 4 & 1u;
	w->bcn_mode = m[11] & 3u;
	at = 13u + m[12];
	if (m[12] > OLD_FRAME || at + 4u > n)
		return;
	if (m[12]) {
		char c[10];

		if (aprspos_source(m + 13, m[12], c))
			set_text(w->own_call, sizeof w->own_call, c);
		(void)aprspos_comment(m + 13, m[12], w->bcn_text, sizeof w->bcn_text);
		upstr(w->bcn_text);
	}
	if (m[at] != 0x5Au)
		return;
	load_times(w, m + at + 1u);
	at += 4u;
	if (at + 11u > n || m[at] != 0x5Bu)
		return;
	if (m[at + 1u] & 1u)
		load_call(w, m + at + 2u);
	load_replies(w, m, at + 11u, n);
}

static void load_mode(Work *w)
{
	const StorageFeature_t *s = store();
	uint8_t *m = w->scratch;
	uint32_t n;

	if (!s)
		return;
	n = s->load(MODE_KEY, m, KISS_AIR_MAX < APPDATA_CAPACITY ? KISS_AIR_MAX : APPDATA_CAPACITY);
	if (n && (m[0] & 0xF0u) == 0x10u) {
		load_old(w, m, n);
		return;
	}
	if (n < REC_TEXT || m[0] != REC_MARK)
		return;
	w->rxset = m[1] & 3u;
	w->rxtone = m[1] >> 2 & 3u;
	w->rxin = m[1] >> 4 & 1u;
	if (m[2] <= POS_TYPED && pos_ok(get32(m + 3), get32(m + 7))) {
		w->own_known = m[2];
		w->own_lat = get32(m + 3);
		w->own_lon = get32(m + 7);
	}
	w->units = (m[11] & 3u) % 3u;
	w->mute = m[11] >> 4 & 1u;
	w->bcn_mode = m[12] & 3u;
	w->icon = m[13] % ICONS;
	w->ble = m[14] % 3u;
	load_times(w, m + 15);
	load_call(w, m + 18);
	load_replies(w, m, get_text(m, REC_TEXT, n, w->bcn_text, sizeof w->bcn_text), n);
}

static unsigned put_text(uint8_t *m, unsigned at, const char *t)
{
	unsigned k;

	for (k = 0; t[k]; k++)
		m[at + 1u + k] = (uint8_t)t[k];
	m[at] = (uint8_t)k;
	return at + 1u + k;
}

/* Returns 1 when saved. A save can be refused by the 5 s gap between saves; then it is tried later. */
static int save_mode(Work *w)
{
	const StorageFeature_t *s = store();
	uint8_t *m = w->scratch;
	unsigned i, len;

	if (!s)
		return 1;
	m[0] = REC_MARK;
	m[1] = (uint8_t)(w->rxset | (w->test_on ? w->test_back : w->rxtone) << 2 | w->rxin << 4);
	m[2] = w->own_known;
	put32(m + 3, w->own_lat);
	put32(m + 7, w->own_lon);
	m[11] = (uint8_t)(w->units | w->mute << 4);
	m[12] = w->bcn_mode;
	m[13] = w->icon;
	m[14] = w->ble;
	m[15] = (uint8_t)(w->set_txd / 10u);
	m[16] = w->set_p;
	m[17] = (uint8_t)(w->set_slot / 10u);
	memcpy(m + 18, w->own_call, 9);
	len = put_text(m, REC_TEXT, w->bcn_text);
	for (i = 0; i < REPLIES; i++)
		len = put_text(m, len, w->reply[i]);
	return s->save(MODE_KEY, m, len) == len;
}

/* Save a changed own position, RX mode or units once the storage allows it. Only in the foreground:
 * the storage refuses writes from a background tick. */
static void save_later(Work *w)
{
	if (w->own_dirty && save_mode(w))
		w->own_dirty = 0;
}

static void line_put(char dst[22], const char *src)
{
	int i = 0;

	while (src[i] && i < 20) {
		dst[i] = src[i];
		i++;
	}
	while (i < 22)
		dst[i++] = 0;
}

static int same_bytes(const void *a, const void *b, unsigned n)
{
	const uint8_t *x = a, *y = b;

	while (n--)
		if (*x++ != *y++)
			return 0;
	return 1;
}

static int same_screen(const Work *w, char lines[9][22], const char *right)
{
	char tag[8];

	set_text(tag, sizeof tag, right);
	return same_bytes(w->shown_right, tag, sizeof tag) &&
	       same_bytes(w->shown, lines, sizeof w->shown);
}

static __attribute__((noinline)) char *put_age(char *o, uint32_t ms)
{
	uint32_t s = (uint32_t)(gAppsUptimeMs - ms) / 1000u;
	const char *u = "S";

	if (s >= 86400u) {
		s /= 86400u;
		u = "D";
	} else if (s >= 3600u) {
		s /= 3600u;
		u = "H";
	} else if (s >= 60u) {
		s /= 60u;
		u = "'";                           /* minutes: M is meters here (2.33) */
	}
	return ps(pi(o, (int)s), u);
}

static unsigned unread_count(const Work *w)
{
	unsigned i, c = 0;

	for (i = 0; i < w->nmsg; i++)
		if (w->msgs[i].unread)
			c++;
	return c;
}

static __attribute__((noinline)) void pr(int r, const char *t, uint16_t c)
{
	Print(r, t, c);
}

static const char BCN_TAG[4][4] = { "OFF", "10M", "15M", "30M" };

/* The help (2.16): the keys, the station, what the screens show, the counters and the settings of the radio. */
#define HELP_PAGES 8u
#define HELP_ROWS  9u
static const char HELP[HELP_PAGES - 1u][HELP_ROWS][22] = {
	{
		"1 SEND BEACON",
		"2 NEXT PRESET",
		"3 TYPE A FREQUENCY",
		"UP/DN PRESET OR 2.5K",
		"4 STATIONS HEARD",
		"5 AUTO BEACON",
		"6 MESSAGES",
		"7 STATUS: NUMBERS",
		"* SETUP: THE REST",
	},
	{
		"TO START, IN SETUP:",
		" 1 YOUR CALLSIGN",
		" 2 YOUR POSITION",
		"THE POSITION IS",
		" TYPED, OR IT COMES",
		" FROM APRSDROID BY",
		" BLUETOOTH (8 BT).",
		"NOTHING ELSE OF THE",
		" PHONE IS USED.",
	},
	{
		"TOP RIGHT: THE PHONE",
		" WAIT NOT CONNECTED",
		" LINK CONNECTED",
		" GPS GAVE A POSITION",
		" EMPTY: BT IS OFF",
		"W/N WIDE OR NARROW",
		"BCN AUTO BEACON TIME",
		"BEACONS SHOW 8 S,",
		"MESSAGES 20 S",
	},
	{
		"6 MESSAGES. SENT:",
		" TX1/4 YELLOW: TRIES",
		" ACK GREEN: ARRIVED",
		" NOACK ORANGE",
		"NEW: NOT READ YET",
		"4 STATIONS WITH A",
		" POSITION OR A TEXT",
		"",
		"",
	},
	{
		"STATUS, KEY 7:",
		"DENY  TX REFUSED",
		"ERR   BAD READINGS",
		"FIX   REPAIRED",
		"HEARD SIGNALS WITH",
		" DATA, % DECODED,",
		" LEVEL OF LAST ONE",
		"LOST  AUDIO THAT",
		" BLUETOOTH COST",
	},
	{
		"INPUT (SETUP, A/B):",
		"CHIP  THE RADIO CHIP",
		" DECODES. IT IS WEAK",
		" AT IT. WITH SOUND.",
		"AUDIO THE APP DOES.",
		" NO SOUND. BEST WITH",
		" BT OFF. ONLY WITH",
		" THE APP ON SCREEN,",
		" ELSE CHIP GOES ON.",
	},
	{
		"TONES, FILTER, MUTE:",
		" INPUT CHIP ONLY",
		"APRS IS 1200/2200HZ,",
		" THE CHIP HAS ONLY",
		" TWO THAT ARE NEAR",
		"TXD  LEAD-IN, MS",
		"P    CHANCE TO SEND",
		"SLOT TIME BETWEEN",
		"     TRIES, MS",
	},
};

static __attribute__((noinline)) void draw_help(Work *w)
{
	char b[40];
	unsigned r;

	clr("HELP", link_name(w));
	if (w->page < HELP_PAGES - 1u) {
		for (r = 0; r < HELP_ROWS; r++)
			pr((int)r, HELP[w->page][r], COLOR_TEXT);
	} else {
		pr(0, "VERSION " APP_VERSION, COLOR_RX);
		pr(2, "BY PP5PK", COLOR_TEXT);
		pr(4, "FROM APRS KISS BY", COLOR_FILTER);
		pr(5, "@RUNESTONE74, IN", COLOR_FILTER);
		pr(6, "UV-5R-MINI-APPS", COLOR_FILTER);
	}
	ps(ps(pi(b, (int)w->page + 1), "/8"), "  A/B NEXT  EXIT");
	pr(9, b, COLOR_DIM);
}

/* The setup (2.24). UP / DOWN and MENU, or the row's number, open one; its value is then stepped or typed and only MENU puts it
 * in (2.27). EXIT drops the change, and leaves from the list. An open row has a screen of its own that says what it does (2.28).
 * 0.3: the first page is the station, all it takes to go on the air; the second the radio. */
enum { SET_CALL, SET_POS, SET_ICON, SET_BTEXT, SET_BEACON, SET_QUICK, SET_UNITS, SET_BLE,
       SET_INPUT, SET_TONES, SET_FILTER, SET_MUTE, SET_TXD, SET_P, SET_SLOT, SET_ADDR, SET_RESTART,
       SET_ROWS, SET_PAGE2 = SET_INPUT,
       SET_REPLY = SET_ROWS, SET_ALL = SET_REPLY + REPLIES };       /* the quick replies: a screen of their own */

static const char SET_NAME[SET_ROWS][11] = {
	"CALL", "POS.", "SYMBOL", "TEXT", "BEACON", "REPLIES", "UNITS", "BT",
	"INPUT", "TONES", "FILTER", "MUTE", "TXD", "P", "SLOT", "BT ADDR", "BT RESTART" };
static const char BLE_TAG[3][5] = { "OFF", "ON", "ONCE" };

static unsigned set_first(unsigned row)
{
	return row < SET_PAGE2 ? 0u : row < SET_ROWS ? SET_PAGE2 : SET_REPLY;
}

static unsigned set_end(unsigned row)
{
	return row < SET_PAGE2 ? SET_PAGE2 : row < SET_ROWS ? SET_ROWS : SET_ALL;
}

/* How many options a row has, 0: a number, or not a value. */
static unsigned set_count(unsigned row)
{
	switch (row) {
	case SET_ICON:   return ICONS;
	case SET_BEACON: return 4;
	case SET_UNITS:
	case SET_BLE:
	case SET_ADDR:   return 3;
	case SET_INPUT:
	case SET_MUTE:   return 2;
	case SET_TONES:  return RX_TONES + 1u;     /* and RX TEST */
	case SET_FILTER: return RX_SETS;
	default:         return 0;
	}
}

static int set_number(unsigned row)
{
	return row == SET_TXD || row == SET_P || row == SET_SLOT;
}

static int set_valued(unsigned row)
{
	return set_count(row) || set_number(row);
}

static unsigned set_get(const Work *w, unsigned row)
{
	switch (row) {
	case SET_TXD:    return w->set_txd;
	case SET_P:      return w->set_p;
	case SET_SLOT:   return w->set_slot;
	case SET_FILTER: return w->rxset;
	case SET_TONES:  return w->test_on ? RX_TONES : w->rxtone;
	case SET_BEACON: return w->bcn_mode & 3u;
	case SET_UNITS:  return w->units % 3u;
	case SET_ADDR:   return 2u - w->addrmode % 3u;   /* PUBLIC first */
	case SET_MUTE:   return w->mute;
	case SET_ICON:   return w->icon % ICONS;
	case SET_BLE:    return w->ble % 3u;
	case SET_INPUT:  return w->rxin;
	default:         return 0;
	}
}

static unsigned set_def(unsigned row)
{
	return row == SET_TXD ? TXD_DEF : row == SET_P ? P_DEF : row == SET_SLOT ? SLOT_DEF : row == SET_BLE ? BLE_ON : 0u;
}

/* The value or the option x of a row, as the list and the row's own screen show it. */
static char *set_value(char *o, unsigned row, unsigned x)
{
	switch (row) {
	case SET_TXD:
	case SET_SLOT:   return ps(pi(o, (int)x), " MS");
	case SET_P:
		o = pi(o, (int)x);
		return x < 256u ? ps(pi(ps(o, x < 255u ? " (" : "("), (int)((x + 1u) * 100u / 256u)), "%)") : o;
	case SET_FILTER: return ps(o, SET_TAG[x % RX_SETS]);
	case SET_TONES:  return ps(o, x < RX_TONES ? TONE_TAG[x] : "RX TEST");
	case SET_BEACON: return ps(o, BCN_TAG[x & 3u]);
	case SET_UNITS:  return ps(o, UNIT_TAG[x % 3u]);
	case SET_ADDR:   return ps(o, ADDR_TAG[2u - x % 3u]);
	case SET_ICON:   return ps(o, ICON_TAG[x % ICONS]);
	case SET_BLE:    return ps(o, BLE_TAG[x % 3u]);
	case SET_INPUT:  return ps(o, x ? "AUDIO" : "CHIP");
	default:         return ps(o, x ? "ON" : "OFF");
	}
}

/* Its number on its page and its name, up to a column. */
static char *set_name(char *o, unsigned row, unsigned width)
{
	char *from = o;

	o = ps(ps(pi(o, (int)(row - set_first(row)) + 1), " "), SET_NAME[row]);
	while (o < from + width)
		*o++ = ' ';
	*o = 0;
	return o;
}

/* What an option does, two lines. */
static const char (*set_says(unsigned row, unsigned x))[22]
{
	static const char ICON[1][2][22] = { { "HOW THE MAPS OF THE", "OTHERS SHOW YOU." } };
	static const char BCN[2][2][22] = { { "NO BEACON BY ITSELF.", "KEY 1 SENDS ONE." }, { "SENDS YOUR POSITION", "BY ITSELF." } };
	static const char UNIT[3][2][22] = { { "KILOMETERS, TO THE", "STATIONS HEARD." }, { "MILES, TO THE", "STATIONS HEARD." },
		{ "NAUTICAL MILES, TO", "THE STATIONS HEARD." } };
	static const char BLE[3][2][22] = { { "NO PHONE. TYPE YOUR", "POSITION IN ROW 2." }, { "THE PHONE GIVES THE", "POSITION, EACH TIME." },
		{ "OFF AS SOON AS THE", "PHONE GAVE A POS." } };
	static const char INPUT[2][2][22] = { { "THE RADIO CHIP", "DECODES. WITH SOUND." }, { "THE APP DECODES.", "THE SPEAKER IS MUTE." } };
	static const char TONES[RX_TONES + 1u][2][22] = { { "THE DEFAULT. APRS IS", "1200/2200, NEAR IT." },
		{ "THE OTHER PAIR THAT", "THE CHIP HAS." }, { "AS 1, BUT WITH THE", "FILTER OF 2." }, { "AS 2, BUT WITH THE", "FILTER OF 1." },
		{ "COMPARES THE FOUR BY", "TURNS, AN HOUR OR +." } };
	static const char FILTER[RX_SETS][2][22] = { { "THE RADIO'S OWN", "FILTERS AND GAIN." }, { "WITHOUT DE-EMPHASIS:", "THE HIGH TONE STAYS." },
		{ "WITHOUT ANY AUDIO", "FILTER." }, { "THE RADIO'S FILTERS,", "LESS GAIN." } };
	static const char ADDR[3][2][22] = { { "ALWAYS THE SAME.", "FOR APRSDROID." }, { "RANDOM, BUT IT STAYS", "THE SAME." },
		{ "CHANGES BY ITSELF", "FROM TIME TO TIME." } };
	static const char MUTE[2][2][22] = { { "THE APRS FREQUENCY", "SOUNDS AS USUAL." }, { "APRS IS SILENT, THE", "OTHER VFO SOUNDS." } };

	switch (row) {
	case SET_ICON:   return ICON[0];
	case SET_BEACON: return BCN[x != 0u];
	case SET_UNITS:  return UNIT[x];
	case SET_BLE:    return BLE[x];
	case SET_INPUT:  return INPUT[x];
	case SET_TONES:  return TONES[x];
	case SET_FILTER: return FILTER[x];
	case SET_ADDR:   return ADDR[x];
	default:         return MUTE[x];
	}
}

/* An open row, all of them alike (2.40): its name; the options as a numbered list or the number with its range; what it
 * is, down to the footer. A number marks an option or is typed, UP / DOWN move or step, 0 is the default, MENU takes it.
 * RX TEST is not a choice of tones but starts something: apart, in another color. */
static __attribute__((noinline)) void draw_open(Work *w)
{
	static const char NUM[3][4][22] = {        /* bottom-aligned */
		{ "TIME THE RADIO SENDS", "BEFORE DATA. MORE IF", "OTHERS MISS YOUR", "PACKETS." },
		{ "CHANCE TO SEND IN", "EACH SLOT, WHEN THE", "CHANNEL IS FREE.", "LESS IF IT IS BUSY." },
		{ "", "", "TIME BETWEEN TRIES", "ON A FREE CHANNEL." },
	};
	static const char RANGE[3][22] = { " FROM 100 TO 1000", " FROM 1 TO 255", " FROM 10 TO 500" };
	unsigned row = w->set_row, i, n = set_count(row), now = set_get(w, row);
	const char (*says)[22];
	char b[48];

	ps(set_name(b, row, 11), "0=DEFAULT");
	pr(0, b, COLOR_NOTICE);
	pr(9, row == SET_TONES && w->ed_val == RX_TONES ? "MENU START EXIT BACK" : "MENU OK  EXIT CANCEL", COLOR_DIM);
	if (!n) {
		if (w->ed_n)
			ps(pi(ps(b, ">"), w->ed_val), "_");
		else
			(void)set_value(ps(b, ">"), row, w->ed_val);
		pr(1, b, COLOR_RX);
		(void)set_value(ps(b, " NOW "), row, now);
		pr(2, b, COLOR_TEXT);
		pr(3, w->ed_bad ? " OUT OF RANGE" : RANGE[row - SET_TXD], w->ed_bad ? COLOR_TX : COLOR_TEXT);
		pr(4, " UP/DN STEP  * ERASE", COLOR_DIM);
		for (i = 0; i < 4u; i++)
			pr((int)i + 5, NUM[row - SET_TXD][i], COLOR_FILTER);
		return;
	}
	for (i = 0; i < n; i++) {
		int test = row == SET_TONES && i == RX_TONES, marked = i == w->ed_val;
		char *o = ps(b, marked ? ">" : " ");

		if (row != SET_FILTER)             /* its names have their number */
			o = ps(pi(o, (int)i + 1), " ");
		o = set_value(o, row, i);
		if (i == now)
			ps(o, " (NOW)");
		pr((int)i + (test ? 2 : 1), b, marked ? COLOR_RX : test ? COLOR_WAIT : COLOR_TEXT);
	}
	if (row == SET_BEACON && !bcn_ready(w)) {
		pr(6, w->own_call[0] ? "NO POSITION YET" : "NO CALLSIGN YET", COLOR_WAIT);
	} else if (row == SET_ADDR) {
		pr(6, "A CHANGE DISCONNECTS", COLOR_WAIT);
	} else if (row == SET_BLE && w->rxin == IN_AUDIO) {
		pr(5, "INPUT AUDIO HEARS", COLOR_WAIT);
		pr(6, "BETTER WITH BT OFF", COLOR_WAIT);
	} else if (row == SET_INPUT && !rxa()) {
		pr(4, w->ed_bad ? "NOT IN THIS SYSTEM:" : "FOR AUDIO:", w->ed_bad ? COLOR_TX : COLOR_WAIT);
		pr(5, "IT NEEDS A SYSTEM", COLOR_WAIT);
		pr(6, "AFTER 1.0.28", COLOR_WAIT);
	} else if (row == SET_INPUT && w->ed_val == IN_AUDIO) {
		pr(4, "ONLY WITH THE APP", COLOR_WAIT);
		pr(5, "ON SCREEN. BEST WITH", COLOR_WAIT);
		pr(6, "BT OFF.", COLOR_WAIT);
	} else if (row == SET_MUTE) {              /* the audio input is silent by itself */
		pr(5, "FOR INPUT CHIP ONLY", COLOR_WAIT);
	} else if (row == SET_TONES && w->ed_bad) {
		pr(5, "TEST: INPUT CHIP", COLOR_TX);
	}
	says = set_says(row, w->ed_val);
	pr(7, says[0], COLOR_FILTER);
	pr(8, says[1], COLOR_FILTER);
}

/* Where the position is from, up to 9 characters. */
static char *pos_from(const Work *w, char *o)
{
	if (w->own_known != POS_PHONE)
		return ps(o, w->own_known ? "TYPED" : "NOT SET");
	o = ps(o, "PHONE");
	return w->pos_ms ? put_age(ps(o, " "), w->pos_ms) : o;
}

/* The position (0.3): what it is, and the ways to give one. */
static __attribute__((noinline)) void draw_pos_row(Work *w)
{
	static const char WAY[3][22] = { "TYPE COORDINATES", "TYPE A GRID LOCATOR", "FORGET IT" };
	unsigned i;
	char b[48];

	(void)pos_from(w, ps(b, "2 POS.     "));
	pr(0, b, COLOR_NOTICE);
	if (w->own_known) {
		aprspos_coords(w->own_lat, w->own_lon, b);
		pr(1, b, COLOR_TEXT);
		aprspos_to_grid(w->own_lat, w->own_lon, ps(b, "GRID "));
		pr(2, b, COLOR_TEXT);
	}
	for (i = 0; i < 3u; i++) {
		ps(ps(pi(ps(b, i == w->ed_val ? ">" : " "), (int)i + 1), " "), WAY[i]);
		if (i == 1u)                       /* 21 with the mark */
			ps(b, i == w->ed_val ? ">2 TYPE GRID LOCATOR" : " 2 TYPE GRID LOCATOR");
		pr((int)i + 4, b, i == w->ed_val ? COLOR_RX : COLOR_TEXT);
	}
	pr(7, w->ble ? "A POSITION FROM THE" : "OR FROM THE PHONE:", COLOR_FILTER);
	pr(8, w->ble ? "PHONE REPLACES IT." : "ROW 8, BT ON.", COLOR_FILTER);
	pr(9, "MENU OK    EXIT BACK", COLOR_DIM);
}

/* "LAT 26.1125 S", or "LAT 26 06.75 S" */
static void pos_line(const Work *w, unsigned f, char *o)
{
	unsigned i, deg = f ? 3u : 2u;

	o = ps(ps(o, f == w->pe_fld ? ">" : " "), f ? "LON " : "LAT ");
	for (i = 0; i < deg + 4u; i++) {
		if (i == deg)
			*o++ = w->pe_fmt ? ' ' : '.';
		if (w->pe_fmt && i == deg + 2u)
			*o++ = '.';
		*o++ = i < w->pe_n[f] ? w->pe[f][i] : '_';
	}
	ps(ps(o, " "), f ? (w->pe_neg[1] ? "W" : "E") : w->pe_neg[0] ? "S" : "N");
}

static __attribute__((noinline)) void draw_pos(Work *w)
{
	char b[32];
	unsigned f;

	clr("POSITION", w->pe_fmt ? "MIN" : "DEG");
	pr(0, w->pe_fmt ? "DEGREES AND MINUTES" : "DECIMAL, AS IN MAPS", COLOR_NOTICE);
	for (f = 0; f < 2u; f++) {
		pos_line(w, f, b);
		pr((int)f + 2, b, f == w->pe_fld ? COLOR_RX : COLOR_TEXT);
	}
	pr(5, !w->pe_bad ? "" : w->pe_bad == 1u ? "OUT OF RANGE" : w->pe_fld ? "DEGREES: 3 DIGITS" : "DEGREES: 2 DIGITS", COLOR_TX);
	pr(6, w->pe_fld ? "UP/DN  EAST OR WEST" : "UP/DN  NORTH / SOUTH", COLOR_DIM);
	pr(7, "* ERASE", COLOR_DIM);
	pr(8, w->pe_fmt ? "A/B  DECIMAL" : "A/B  WITH MINUTES", COLOR_DIM);
	pr(9, w->pe_fld ? "MENU OK    EXIT DROP" : "MENU NEXT  EXIT DROP", COLOR_DIM);
}

static __attribute__((noinline)) void draw_set(Work *w)
{
	static const char AGAIN[3][22] = { "ENDS THE CONNECTION", "AND WAITS FOR THE", "PHONE AGAIN." };
	unsigned r, first = set_first(w->set_row), end = set_end(w->set_row);
	char b[64];

	clr(first == 0u ? "SETUP(1/2)" : first == SET_PAGE2 ? "SETUP(2/2)" : "REPLIES", link_name(w));   /* 10 characters leave room for the link's 4 */
	if (w->ed_on && w->set_row == SET_QUICK) {   /* 0 on it: asked first, five texts would be gone (2.40) */
		pr(0, "6 QUICK REPLIES", COLOR_WAIT);
		pr(2, "ALL FIVE BACK TO THE", COLOR_TEXT);
		pr(3, "DEFAULT?", COLOR_TEXT);
		pr(7, "THE ONES YOU WROTE", COLOR_FILTER);
		pr(8, "WILL BE LOST.", COLOR_FILTER);
		pr(9, "MENU YES     EXIT NO", COLOR_DIM);
		return;
	}
	if (w->ed_on && w->set_row == SET_RESTART) {
		pr(0, "9 BT RESTART", COLOR_WAIT);
		if (!w->ble)
			pr(2, "BT IS OFF (PAGE 1)", COLOR_WAIT);
		for (r = 0; r < 3u; r++)
			pr((int)r + 6, AGAIN[r], COLOR_FILTER);
		pr(9, "MENU START EXIT BACK", COLOR_DIM);
		return;
	}
	if (w->ed_on && w->set_row == SET_POS) {
		draw_pos_row(w);
		return;
	}
	if (w->ed_on) {
		draw_open(w);
		return;
	}
	for (r = first; r < end; r++) {
		char line[22], *o = b;

		*o++ = r == w->set_row ? '>' : ' ';
		if (r >= SET_REPLY) {
			ps(ps(pi(o, (int)(r - first) + 1), " "), w->reply[r - SET_REPLY]);
		} else {
			o = set_name(o, r, r == SET_RESTART || r == SET_QUICK ? 0u : r == SET_TONES && w->rxtone > 1u ? 9u : 10u);
			if (r == SET_CALL)
				ps(o, w->own_call[0] ? w->own_call : "NOT SET");
			else if (r == SET_POS)
				(void)pos_from(w, o);
			else if (r == SET_BTEXT)
				ps(o, w->bcn_text[0] ? w->bcn_text : "NONE");
			else if (set_valued(r))
				(void)set_value(o, r, set_get(w, r));
		}
		line_put(line, b);
		pr((int)(r - first), line, r == w->set_row ? COLOR_RX : COLOR_TEXT);
	}
	pr(9, first == SET_REPLY ? "0 DEFAULT  EXIT BACK" : "0 DEFAULT   A/B PAGE", COLOR_DIM);
}

static __attribute__((noinline)) void draw_test(Work *w, int anew)
{
	uint8_t o[RX_TONES];
	unsigned i;
	char b[48], *q;
	int v;

	test_order(w, o);
	if (anew)
		clr("RX TEST", link_name(w));
	for (i = 0; i < RX_TONES; i++) {
		unsigned t = o[i], n = w->test_n[t], pc = n ? test_good(w, t) * 100u / n : 0u;

		q = ps(ps(ps(ps(b, t == w->test_sel ? ">" : " "), TONE_TAG[t]), t < 2u ? " " : ""), pc < 10u ? "  " : pc < 100u ? " " : "");
		q = ps(pi(q, (int)pc), "% ");
		pi(q, (int)n);
		pr((int)i, b, t == w->test_sel ? COLOR_RX : COLOR_TEXT);
	}
	v = test_verdict(w, o);
	if (v == 2)
		ps(ps(b, "BEST: "), TONE_TAG[o[0]]);
	pr(5, v == 2 ? b : v ? "TOO CLOSE TO SAY" : "NOT ENOUGH HEARD YET", v == 2 ? COLOR_RX : COLOR_NOTICE);
	ps(ps(b, "NOW: "), TONE_TAG[w->rxtone]);
	pr(6, b, COLOR_FILTER);
	ps(pi(ps(b, "TIME: "), (int)w->test_shown), " MIN");
	pr(7, b, COLOR_FILTER);
	pr(8, "MENU USE  0 STOP", COLOR_DIM);
	pr(9, "EXIT: IT GOES ON", COLOR_DIM);
}

/* A text over n rows of 20 characters, from row r. */
static void pr_wrap(int r, int n, const char *t, uint16_t c)
{
	char line[22];

	for (; n > 0; n--, r++) {
		unsigned k = 0;

		while (k < 20u && *t)
			line[k++] = *t++;
		line[k] = 0;
		pr(r, line, c);
	}
}

/* The same, broken between words, or anywhere if it does not fit so (2.33). */
static void pr_words(int r, int n, const char *t, uint16_t c)
{
	int draw, rows = 0;

	for (draw = 0; draw < 2; draw++) {
		const char *p = t;

		for (rows = 0; *p && rows <= n; rows++) {
			char line[22];
			unsigned k = 0, cut = 0, i;

			while (*p == ' ')
				p++;
			while (k < 20u && p[k]) {
				if (p[k] == ' ')
					cut = k;
				k++;
			}
			if (p[k] && p[k] != ' ' && cut)
				k = cut;
			for (i = 0; i < k; i++)
				line[i] = p[i];
			line[k] = 0;
			if (draw)
				pr(r + rows, line, c);
			p += k;
		}
		if (!draw && rows > n) {
			pr_wrap(r, n, t, c);
			return;
		}
	}
}

/* The marked station: it moves in the list as others are heard. */
static unsigned sta_index(const Work *w)
{
	unsigned i;

	for (i = 0; i < w->nsta; i++)
		if (same(w->sta[i].call, w->sta_sel))
			return i;
	return 0;
}

static char *sta_dist(const Work *w, const Station *st, char *o)
{
	if (w->own_known && st->has_pos) {
		*o++ = ' ';
		o += aprspos_dist_bearing(w->own_lat, w->own_lon, st->lat, st->lon, w->units, o);
	}
	return o;
}

/* A line of a list: the mark, left, a middle that ends in column 16, a right that ends in column 20. */
static void put_cols(char *b, int marked, const char *left, const char *mid, const char *right)
{
	unsigned i, n;

	b[0] = marked ? '>' : ' ';
	for (i = 1; i < 20u; i++)
		b[i] = *left ? *left++ : ' ';
	b[20] = 0;
	for (n = 0; mid[n]; n++)
		;
	if (n && n < 16u && b[15u - n] == ' ')
		for (i = 0; i < n; i++)
			b[16u - n + i] = mid[i];
	for (n = 0; right[n]; n++)
		;
	for (i = 0; i < n && n <= 4u; i++)
		b[20u - n + i] = right[i];
}

/* A station in a list. The distance without direction, and from 10 on without decimals: its own screen has it all. */
static void sta_row(const Work *w, const Station *st, int marked, char *b)
{
	char d[24], a[12];
	unsigned i, k;

	*sta_dist(w, st, d) = 0;
	for (i = 1; d[0] && d[i] && d[i] != ' '; i++)
		if (d[i] == '.' && i > 2u)
			for (k = i; (d[k] = d[k + 2u]) != 0; k++)
				;
	if (d[0])
		d[i] = 0;
	put_age(a, st->ms);
	put_cols(b, marked, st->call, d[0] ? d + 1 : "", a);
}

static __attribute__((noinline)) void draw_stations(Work *w)
{
	unsigned r, at = sta_index(w);
	char b[24];

	clr("STATIONS", link_name(w));
	if (!w->nsta)
		pr(3, "NO STATIONS YET", COLOR_DIM);
	for (r = 0; r < w->nsta; r++) {
		sta_row(w, &w->sta[r], r == at, b);
		pr((int)r, b, r == at ? COLOR_RX : COLOR_TEXT);
	}
	if (w->nsta)
		pr(8, "MENU OPEN   * DELETE", COLOR_DIM);
	pr(9, w->nsta ? "0 WRITE    EXIT BACK" : "EXIT BACK", COLOR_DIM);
}

/* One station and what it says (2.31). */
static __attribute__((noinline)) void draw_one(Work *w)
{
	const Station *st = &w->sta[sta_index(w)];
	char b[48], line[22];

	clr("STATION", link_name(w));
	put_age(ps(ps(b, st->call), " "), st->ms);
	pr(0, b, COLOR_RX);
	if (st->has_pos) {
		aprspos_coords(st->lat, st->lon, b);
		pr(1, b, COLOR_FILTER);
		*sta_dist(w, st, b) = 0;
		line_put(line, w->own_known ? b + 1 : "OWN POS. UNKNOWN");
		pr(2, line, COLOR_FILTER);
	} else {
		pr(1, "NO POSITION SENT YET", COLOR_FILTER);
	}
	if (st->text[0]) {
		pr_words(4, 4, st->text, COLOR_TEXT);
	} else {
		pr(3, "NO TEXT. PACKET:", COLOR_DIM);
		pr_wrap(4, 3, st->raw, COLOR_DIM);
	}
	pr(8, "UP/DN NEXT  * DELETE", COLOR_DIM);
	pr(9, "0 WRITE    EXIT BACK", COLOR_DIM);
}

static uint16_t msg_color(const Msg *m)
{
	if (m->kind != MSG_SENT)
		return m->unread ? COLOR_INFO : COLOR_TEXT;
	return m->state == OUT_ACK ? COLOR_RX : m->state == OUT_WAIT ? COLOR_NOTICE : m->state == OUT_LOST ? COLOR_WAIT : COLOR_TX;
}

/* The list (2.33): who, received or sent from here, and how long ago. Sent ones have the color of their
 * fate: yellow under way, green acknowledged, orange no ack after the last try, red refused. Unread ones are blue and say NEW
 * instead (0.2). */
static __attribute__((noinline)) void draw_messages(Work *w)
{
	char b[48], a[12], t[6];
	unsigned r;

	clr("MESSAGES", link_name(w));
	for (r = 0; r < w->nmsg; r++) {
		const Msg *m = &w->msgs[r];

		put_age(a, m->ms);
		if (m->kind == MSG_SENT)           /* in words too: colors alone are not for everyone (2.36) */
			ps(t, m->state == OUT_ACK ? "ACK" : m->state == OUT_LOST ? "NOACK" : m->state == OUT_REJ ? "REJ" : "TX1/4");
		if (m->kind == MSG_SENT && m->state == OUT_WAIT)
			t[2] = (char)('0' + m->tries);
		put_cols(b, r == w->msg_sel, m->call, m->kind == MSG_SENT ? t : m->unread ? "NEW" : "IN", a);
		pr((int)r, b, msg_color(m));
	}
	if (!w->nmsg) {
		pr(0, "NO MESSAGES YET", COLOR_TEXT);
		if (w->own_call[0]) {
			ps(ps(b, "FOR "), w->own_call);
			pr(2, b, COLOR_RX);
		} else {
			pr(2, "NO CALLSIGN YET:", COLOR_WARN);
			pr(3, "* SETUP, 1", COLOR_WARN);
		}
		pi(ps(b, "FOR OTHERS: "), w->nother);
		pr(5, b, COLOR_FILTER);
		if (w->nother) {
			ps(ps(b, "LAST TO "), w->other);
			pr(6, b, COLOR_FILTER);
		}
	}
	if (w->nmsg)
		pr(8, "MENU OPEN   * DELETE", COLOR_DIM);
	pr(9, "0 NEW      EXIT BACK", COLOR_DIM);
}

/* One message, and what can be done with it. */
static __attribute__((noinline)) void draw_read(Work *w)
{
	Msg *m = &w->msgs[w->msg_sel];
	char b[48];
	int sent = m->kind == MSG_SENT;

	m->unread = 0;
	clr(sent ? "SENT" : "RECEIVED", link_name(w));
	put_age(ps(ps(ps(b, sent ? "TO " : "FROM "), m->call), " "), m->ms);
	pr(0, b, COLOR_RX);
	if (!sent) {
		ps(ps(b, "TO "), m->to);
		pr(1, b, COLOR_FILTER);
	} else {
		if (m->state == OUT_WAIT)
			ps(ps(pi(ps(b, "SENDING, "), m->tries), " OF 4"), "");
		else
			ps(b, m->state == OUT_ACK ? "DELIVERED" : m->state == OUT_REJ ? "REFUSED BY IT" : "NOT DELIVERED");
		pr(1, b, msg_color(m));
	}
	pr_words(3, 5, m->text, COLOR_TEXT);
	pr(8, !sent ? "MENU REPLY  * DELETE" : m->state == OUT_LOST || m->state == OUT_REJ ? "MENU RESEND * DELETE" :
	   "MENU WRITE  * DELETE", COLOR_DIM);
	pr(9, "0 NEW      EXIT BACK", COLOR_DIM);
}

static __attribute__((noinline)) void draw_reply(Work *w)
{
	char b[32];
	unsigned i;

	clr("REPLY", link_name(w));
	ps(ps(b, "TO "), w->msgs[w->msg_sel].call);
	pr(0, b, COLOR_RX);
	for (i = 0; i < REPLIES; i++) {
		ps(ps(pi(b, (int)i + 1), " "), w->reply[i]);
		pr((int)i + 2, b, COLOR_TEXT);
	}
	pr(7, "6 TYPE A TEXT", COLOR_NOTICE);
	pr(9, "1-6 PICK   EXIT BACK", COLOR_DIM);
}

/* A text being typed (2.31): the firmware's keypad letters, as on an old phone. */
static __attribute__((noinline)) void draw_type(Work *w)
{
	char b[TEXT_MAX + 4u];
	char *o;

	switch (w->ty_what) {
	case TY_TO:   clr("NEW MESSAGE", TEXT_ModeName(&w->te)); pr(0, "TO WHICH CALLSIGN?", COLOR_RX); break;
	case TY_TEXT: clr("MESSAGE", TEXT_ModeName(&w->te)); ps(ps(b, "TO "), w->out_new); pr(0, b, COLOR_RX); break;
	case TY_CALL: clr("CALLSIGN", TEXT_ModeName(&w->te)); pr(0, "YOURS, WITH SSID", COLOR_RX); break;
	case TY_BCN:  clr("BEACON", TEXT_ModeName(&w->te)); pr(0, "TEXT OF THE BEACON", COLOR_RX); break;
	case TY_GRID: clr("LOCATOR", TEXT_ModeName(&w->te)); pr(0, "6 OR 8, AS GG53CV", COLOR_RX); break;
	default:
		clr("REPLIES", TEXT_ModeName(&w->te));
		pi(ps(b, "QUICK REPLY "), w->ty_what - TY_REPLY + 1);
		pr(0, b, COLOR_RX);
		break;
	}
	o = ps(b, w->ty);
	if (w->te.len < w->te.max)
		ps(o, "_");
	pr_wrap(1, 3, b, COLOR_TEXT);
	if (w->ty_bad) {
		pr(4, w->ty_what == TY_CALL ? "NOT A CALLSIGN" : w->ty_what == TY_GRID ? "NOT A LOCATOR" : "NOTHING TYPED", COLOR_WARN);
	} else {
		pi(ps(pi(b, w->te.len), "/"), w->te.max);
		pr(4, b, COLOR_FILTER);
	}
	pr(5, "2=ABC 3=DEF... AGAIN", COLOR_DIM);
	pr(6, "FOR THE NEXT LETTER", COLOR_DIM);
	pr(7, "0 SPACE  F ABC/123", COLOR_DIM);
	pr(8, "* ERASE  UP/DN SIGNS", COLOR_DIM);
	pr(9, w->ty_what == TY_TEXT ? "MENU SEND  EXIT DROP" : "MENU OK    EXIT DROP", COLOR_DIM);
}

static void entry_text(const Work *w, char *o);

/* The next line of a text, at most 20 characters, broken between words where it can be. */
static void next_line(const char **t, char *line)
{
	const char *p = *t;
	unsigned k = 0, cut = 0, i;

	while (*p == ' ')
		p++;
	for (; k < 20u && p[k]; k++)
		if (p[k] == ' ')
			cut = k;
	if (p[k] && p[k] != ' ' && cut)
		k = cut;
	for (i = 0; i < k; i++)
		line[i] = p[i];
	line[k] = 0;
	*t = p + k;
}

/* The main screen (2.41): the last station heard with its text, the two before it, and new messages or a notice. The
 * numbers that were here are on key 7. */
static __attribute__((noinline)) void draw_home(Work *w, int force)
{
	static const uint8_t Y[9] = { 14, 28, 47, 57, 66, 79, 89, 102, 118 };
	char l[9][22], b[48];
	uint16_t c[9] = { COLOR_ACCENT, COLOR_RX, COLOR_TEXT, COLOR_FILTER, COLOR_FILTER, COLOR_DIM, COLOR_DIM, COLOR_NOTICE, COLOR_DIM };
	const char *right = link_name(w);
	const Station *st[3] = { 0, 0, 0 };
	unsigned i, n = 0, u = unread_count(w);
	int p = preset_of(gVfo.freq);

	memset(l, 0, sizeof l);
	/* The frequency; the auto beacon, or the width of the channel and where in the world it is for APRS. */
	ps(put_freq(l[0], gVfo.freq), "MHZ");
	if (w->bcn_mode)
		ps(ps(b, "BCN"), BCN_TAG[w->bcn_mode & 3u]);
	else
		ps(ps(b, gVfo.narrow ? "N " : "W "), p >= 0 ? APRS_FREQS[p].tag : "");
	for (i = 0; l[0][i]; i++)
		;
	for (n = 0; b[n]; n++)
		;
	if (i + 1u + n <= 20u) {
		while (i + n < 20u)
			l[0][i++] = ' ';
		ps(l[0] + i, b);
	}
	/* Its own beacons, digipeated, are not news. */
	for (i = 0, n = 0; i < w->nsta && n < 3u; i++)
		if (!is_mine(w, w->sta[i].call))
			st[n++] = &w->sta[i];
	if (st[0]) {
		const char *t = st[0]->text;

		ps(l[1], st[0]->call);
		*sta_dist(w, st[0], b) = 0;
		for (i = 0; i < 20u; i++)
			l[2][i] = ' ';
		for (i = 0; b[0] && b[i + 1u] && i < 15u; i++)
			l[2][i] = b[i + 1u];
		put_age(b, st[0]->ms);
		for (i = 0; b[i]; i++)
			;
		ps(l[2] + 20u - i, b);
		next_line(&t, l[3]);
		next_line(&t, l[4]);
	} else {
		ps(l[1], "LISTENING");
		c[1] = COLOR_DIM;
		ps(l[2], "NO STATION YET");
	}
	for (i = 1; i < 3u; i++)
		if (st[i])
			sta_row(w, st[i], 0, l[4u + i]);
	if (w->ent_on) {
		entry_text(w, b);
		line_put(l[7], b);
	} else if (w->why[0] && (uint32_t)(gAppsUptimeMs - w->why_ms) < (w->warn ? 10000u : 6000u) && w->why_ms) {
		line_put(l[7], w->why);
		if (w->warn)
			c[7] = COLOR_TX;
	} else if (u) {
		ps(pi(l[7], (int)u), u > 1u ? " NEW MESSAGES" : " NEW MESSAGE");
		c[7] = COLOR_INFO;
	} else if (!bcn_ready(w)) {
		ps(l[7], w->own_call[0] ? "SET POS.: * THEN 2" : "SET CALL: * THEN 1");
	} else if (w->test_on || w->mute) {
		ps(ps(l[7], w->test_on ? "RX TEST " : ""), w->mute ? "MUTE" : "");
		c[7] = COLOR_FILTER;
	}
	ps(l[8], w->ent_on ? "MENU OK  * DEL" : "A/B HELP     * SETUP");
	{
		char tag[8];

		set_text(tag, sizeof tag, right);
		if (!same_bytes(w->shown_right, tag, sizeof tag))
			force = 1;
	}
	if (force) {
		clr("APRS", right);
		set_text(w->shown_right, sizeof w->shown_right, right);
		ST7735S_FillRect(0, 25, LCD_WIDTH, 1, COLOR_FAINT);
		ST7735S_FillRect(0, 76, LCD_WIDTH, 1, COLOR_FAINT);
		ST7735S_FillRect(0, 99, LCD_WIDTH, 1, COLOR_FAINT);
	}
	for (i = 0; i < 9u; i++) {
		if (!force && c[i] == w->home_c[i] && same_bytes(w->home[i], l[i], 22))
			continue;                  /* only what changed */
		if (i == 1u) {
			line_put(b, l[1]);
			for (n = 0; b[n]; n++)
				;
			while (n < 10u)
				b[n++] = ' ';
			b[10] = 0;
			UI_PrintString(b, 2, Y[1], c[1], COLOR_BG, 2);
		} else {
			UI_PrintPadded(l[i], 2, Y[i], c[i], COLOR_BG, 21);
		}
	}
	memcpy(w->home, l, sizeof w->home);
	memcpy(w->home_c, c, sizeof w->home_c);
}

/* What was just heard has the whole screen for a while (2.41); the bar at the bottom is the time left. */
static void pop_bar(Work *w)
{
	uint32_t all = w->pop_msg ? POP_MSG : POP_BEACON, on = gAppsUptimeMs - w->pop_ms;
	uint8_t x = on < all ? (uint8_t)((all - on) * LCD_WIDTH / all) : 0u;

	if (x + 1u < w->pop_w || x > w->pop_w) {
		ST7735S_FillRect(x, 125, (uint8_t)(LCD_WIDTH - x), 2, COLOR_BG);
		w->pop_w = x;
	}
}

static __attribute__((noinline)) void draw_pop(Work *w)
{
	char b[48];

	clr(w->pop_msg ? "MESSAGE" : "BEACON", link_name(w));
	if (w->pop_msg) {
		const Msg *m = &w->msgs[w->msg_sel];

		UI_PrintString(m->call, 2, 18, COLOR_INFO, COLOR_BG, 2);
		ps(ps(b, "TO "), m->to);
		pr(2, b, COLOR_FILTER);
		pr_words(4, 4, m->text, COLOR_TEXT);
		pr(9, "MENU REPLY EXIT HIDE", COLOR_DIM);
	} else {
		const Station *st;

		set_text(w->sta_sel, sizeof w->sta_sel, w->pop_call);
		st = &w->sta[sta_index(w)];
		UI_PrintString(st->call, 2, 18, COLOR_RX, COLOR_BG, 2);
		*sta_dist(w, st, b) = 0;
		pr(2, b[0] ? b + 1 : "", COLOR_TEXT);
		if (st->has_pos) {
			aprspos_coords(st->lat, st->lon, b);
			pr(3, b, COLOR_FILTER);
		}
		pr_words(5, 4, st->text, COLOR_TEXT);
		pr(9, "MENU OPEN  EXIT HIDE", COLOR_DIM);
	}
	ST7735S_FillRect(0, 125, LCD_WIDTH, 2, w->pop_msg ? COLOR_INFO : COLOR_RX);
	w->pop_w = LCD_WIDTH;
	pop_bar(w);
}

static void draw(Work *w, int force)
{
	char b[40], lines[9][22];
	char *o;
	const char *right = link_name(w);
	int r;

	if (w->view == VIEW_TEST && w->test_shown != (SYSTEM_Ms() - w->test_ms) / 60000u) {
		w->test_shown = (SYSTEM_Ms() - w->test_ms) / 60000u;
		w->view_dirty = 1;
	}
	if (w->view == VIEW_MAIN) {
		draw_home(w, force || w->view_drawn != VIEW_MAIN);
		w->view_drawn = VIEW_MAIN;
		return;
	}
	if (w->view != VIEW_STATUS) {
		int aged = (w->view == VIEW_STA || w->view == VIEW_MSG || w->view == VIEW_ONE || w->view == VIEW_READ) &&
			   (uint32_t)(gAppsUptimeMs - w->view_ms) >= 5000u;

		if (force || w->view_drawn != w->view || w->view_dirty || aged) {
			if (w->view == VIEW_POP)
				draw_pop(w);
			else if (w->view == VIEW_HELP)
				draw_help(w);
			else if (w->view == VIEW_SET)
				draw_set(w);
			else if (w->view == VIEW_TEST)
				draw_test(w, force || w->view_drawn != w->view);
			else if (w->view == VIEW_STA)
				draw_stations(w);
			else if (w->view == VIEW_ONE)
				draw_one(w);
			else if (w->view == VIEW_READ)
				draw_read(w);
			else if (w->view == VIEW_REPLY)
				draw_reply(w);
			else if (w->view == VIEW_TYPE)
				draw_type(w);
			else if (w->view == VIEW_POS)
				draw_pos(w);
			else
				draw_messages(w);
			w->view_drawn = w->view;
			w->view_dirty = 0;
			w->view_ms = gAppsUptimeMs;
		} else if (w->view == VIEW_POP) {
			pop_bar(w);
		}
		return;
	}
	if (w->view_drawn != VIEW_STATUS) {
		w->view_drawn = VIEW_STATUS;
		force = 1;
	}
	memset(lines, 0, sizeof lines);
	o = put_freq(b, gVfo.freq);
	o = ps(o, gVfo.narrow ? "MHZ N" : "MHZ W");
	{
		int p = preset_of(gVfo.freq);

		if (p >= 0) {
			*o++ = ' ';
			ps(o, APRS_FREQS[p].tag);
		}
	}
	line_put(lines[0], b);
	o = ps(b, w->audio ? "INPUT AUDIO" : "RX");
	if (!w->audio)                             /* no room for HZ after a + */
		o = ps(ps(o, TONE_TAG[w->rxtone]), w->rxtone < 2u ? "HZ" : "");
	if (w->bcn_mode)
		ps(ps(o, " BCN"), BCN_TAG[w->bcn_mode & 3u]);
	line_put(lines[1], b);
	if (w->audio) {                            /* how loud the last transmission was, and what the system had to make up */
		uint32_t n = WIRE_Count(), f = WIRE_Filled();

		while (n > 4000000u) {
			n >>= 1;
			f >>= 1;
		}
		f = n ? f * 1000u / n : 0u;
		o = pi(ps(b, "LEVEL "), (int)w->au_level * 4);
		o = pi(ps(o, " LOST "), (int)(f / 10u));
		*o++ = '.';
		*o++ = (char)('0' + f % 10u);
		ps(o, "%");
	} else {
		o = ps(b, "FILTER ");
		o = ps(o, SET_TAG[w->rxset]);
		if (o + (w->test_on ? 5 : 0) + (w->mute ? 5 : 0) > b + 20) {   /* no room for its whole name */
			o = b + 8;
			*o = 0;
		}
		if (w->test_on)
			o = ps(o, " TEST");
		if (w->mute)
			ps(o, " MUTE");
	}
	line_put(lines[2], b);
	o = pi(ps(b, "TXD"), w->kiss.txdelay_ms);
	o = kv(o, 'P', w->kiss.persist);
	pi(ps(o, " SLOT"), w->kiss.slot_ms);
	line_put(lines[3], b);
	o = pi(ps(b, "RX "), w->nrx);
	o = pi(ps(o, " TX "), w->ntx);
	pi(ps(o, " DENY "), w->ndeny);
	line_put(lines[4], b);
	o = pi(ps(b, "ERR "), w->nbad);           /* bad FCS, mended (2.11) */
	pi(ps(o, " FIX "), w->nmend);
	line_put(lines[5], b);
	line_put(lines[6], w->last[0] ? w->last : "NO STATION YET");
	{
		unsigned u = unread_count(w);

		if (u && (!w->why[0] || (w->why[0] == 'R' && w->why[1] == 'E' && w->why[2] == 'A'))) {
			o = ps(b, "MSG ");
			o = pi(o, (int)u);
			ps(o, " (6 TO READ)");
			line_put(lines[7], b);
		} else {
			line_put(lines[7], w->why[0] ? w->why : "READY");
		}
	}
	/* Transmissions heard, how many of them were decoded (both with this filter and these tones), and the level of the last one heard. */
	o = pi(ps(b, "HEARD "), w->nheard[rx_kind(w)]);
	if (w->nheard[rx_kind(w)]) {
		unsigned pc = (unsigned)w->nok[rx_kind(w)] * 100u / w->nheard[rx_kind(w)];

		o = ps(pi(ps(o, " "), (int)(pc > 100u ? 100u : pc)), "%");
	}
	if (w->dx_rssi)
		ps(pi(ps(o, " "), (int)(w->dx_rssi / 2u) - 160), "DBM");
	line_put(lines[8], b);
	if (!force && same_screen(w, lines, right) && w->shown_warn == w->warn)
		return;
	{
		char tag[8];

		set_text(tag, sizeof tag, right);
		if (!same_bytes(w->shown_right, tag, sizeof tag))
			force = 1;
	}
	if (force)
		clr("STATUS", right);
	for (r = 0; r < 9; r++) {
		uint16_t color = COLOR_TEXT;

		if (!force && same_bytes(w->shown[r], lines[r], 22) && !(r == 7 && w->shown_warn != w->warn))
			continue;                  /* only what changed: a whole screen takes ~80 ms */

		if (r == 0)
			color = COLOR_ACCENT;      /* blue */
		else if (r == 2)
			color = COLOR_FILTER;
		else if (r == 6)
			color = COLOR_RX;
		else if (r == 7)
			color = w->warn ? COLOR_TX : COLOR_NOTICE;   /* a refusal is red */
		pr(r, lines[r], color);
	}
	if (force)
		pr(9, "0 CLEAR    EXIT BACK", COLOR_DIM);
	w->shown_warn = w->warn;
	memcpy(w->shown, lines, sizeof w->shown);
	set_text(w->shown_right, sizeof w->shown_right, right);
}

static __attribute__((noinline)) void rx_setup(Work *w)
{
	gVfo.mod = MOD_FM;
	gVfo.narrow = false;
	gVfo.rx_tone = 0;
	gVfo.tx_tone = 0;
	gVfo.ptt_id = 0;
	RADIO_Apply();
	rx_stop(w);
	rx_start(w);
}

static void tune(Work *w, uint32_t hz)
{
	if (!APP_TuneFreq(hz)) {
		say(w, "OUT OF RANGE", 1);
		return;
	}
	gVfo.rx_only = false;
	gVfo.wfm = false;
	gVfo.tx_freq = 0;
	rx_setup(w);
	w->warn = 0;
	{
		char b[22];
		int p = preset_of(hz);
		char *q = ps(put_freq(b, hz), "MHZ");

		if (p >= 0) {
			*q++ = ' ';
			ps(q, APRS_FREQS[p].tag);
		}
		set_text(w->why, sizeof w->why, b);
	}
}

/* The next preset above / below the current frequency, wrapping around. A frequency that is
 * not a preset steps to the nearest preset in that direction. */
static void step_preset(Work *w, int up)
{
	uint32_t f = gVfo.freq;
	unsigned i, n = APRS_NFREQ;

	w->manual = 0;
	if (up) {
		for (i = 0; i < n && APRS_FREQS[i].hz <= f; i++)
			;
		tune(w, APRS_FREQS[i < n ? i : 0].hz);
	} else {
		for (i = n; i > 0 && APRS_FREQS[i - 1].hz >= f; i--)
			;
		tune(w, APRS_FREQS[i > 0 ? i - 1 : n - 1].hz);
	}
}

/* UP / DOWN: the presets, or 2.5 kHz up or down when the frequency was typed (2.13). */
static void step_freq(Work *w, int up)
{
	if (w->manual)
		tune(w, up ? gVfo.freq + STEP_TYPED : gVfo.freq - STEP_TYPED);
	else
		step_preset(w, up);
}

/* FM, wide, no tones, no PTT-ID, as OpenUV's built-in APRS app sets them when it opens, then the FSK
 * receiver is started again. Starting it programs the modem anew and empties its RX FIFO, so a narrow
 * channel, a CTCSS/DCS tone or a half-read packet cannot keep it from receiving. */

static void behind(bool run)
{
	if (!s_w)
		return;
	if (!run) {
		shut(s_w);
		return;
	}
	ensure(s_w);
	work(s_w);
}

static void enter(void)
{
	s_mode = gAppMode ? 1u : 0u;
	if (s_w)
	{
		s_w->ent_on = s_w->bye = s_w->behind = 0;
		if (s_w->news) {                   /* opened for the message that came meanwhile */
			s_w->news = 0;
			s_w->view = VIEW_MSG;
			s_w->msg_sel = 0;
			s_w->view_dirty = 1;
		}
	}
	if (!s_w) {
		Work *w = alloc_work();

		if (!w)
			return;
		memset(w, 0, sizeof *w);
		kiss_init(&w->kiss);
		kiss_gatt_init(&w->gatt, gRadioName);
		w->adv_len = (uint8_t)kiss_adv(w->adv);
		w->addrmode = 2;
		w->ble = BLE_ON;
		set_text(w->why, sizeof w->why, "READY");
		set_default(w);
		w->out_no = (uint16_t)(Random(256) * 3u);  /* not the numbers of the last time, which the others may still know */
		load_mode(w);
		w->bcn_ms = gAppsUptimeMs;
		s_w = w;
	}
	if (s_w) {
		if (preset_of(gVfo.freq) < 0)
			s_w->manual = 1;
		rx_setup(s_w);
	}
}

static void type_start(Work *w, unsigned what, const char *text)
{
	static const uint8_t MAX[6] = { 9u, TEXT_MAX, 9u, BTEXT_MAX, 8u, REPLY_MAX };
	unsigned kind = what < TY_REPLY ? what : TY_REPLY;

	set_text(w->ty, MAX[kind] + 1u, text);
	w->ty_what = (uint8_t)what;
	w->ty_bad = 0;
	if (w->view != VIEW_TYPE)
		w->ty_from = w->view;
	w->view = VIEW_TYPE;
	w->view_dirty = 1;
	TEXT_Start(&w->te, w->ty, MAX[kind], kind == TY_TO || kind == TY_CALL || kind == TY_GRID ? TEXT_CALL : TEXT_FREE);
}

/* A position given here. The phone's next one takes its place. */
static void pos_typed(Work *w, int32_t lat, int32_t lon)
{
	w->own_lat = lat;
	w->own_lon = lon;
	w->own_known = POS_TYPED;
	w->own_dirty = 1;
	say(w, "POSITION SET", 0);
}

/* A message to that callsign, or to one typed first. */
static void write_to(Work *w, const char *to)
{
	if (!w->own_call[0]) {                     /* nothing is sent without one */
		say(w, "SET YOUR CALL FIRST", 1);
		type_start(w, TY_CALL, "");
		return;
	}
	set_text(w->out_new, sizeof w->out_new, to);
	type_start(w, to[0] ? TY_TEXT : TY_TO, "");
}

/* MENU: takes the text in. 0: it stays on the screen. */
static int type_done(Work *w)
{
	unsigned n = w->te.len;

	while (n && w->ty[n - 1u] == ' ')
		w->ty[--n] = 0;
	switch (w->ty_what) {
	case TY_TO:
		if (!n)
			return 0;
		set_text(w->out_new, sizeof w->out_new, w->ty);
		type_start(w, TY_TEXT, "");
		return 1;
	case TY_TEXT:
		if (!n)
			return 0;
		out_send(w, w->out_new, w->ty);
		w->msg_sel = 0;
		w->ty_from = VIEW_MSG;             /* its fate shows there */
		break;
	case TY_CALL:
		if (n && !aprspos_call_ok(w->ty))
			return 0;
		set_text(w->own_call, sizeof w->own_call, w->ty);
		break;
	case TY_BCN:
		set_text(w->bcn_text, sizeof w->bcn_text, w->ty);
		break;
	case TY_GRID: {
		int32_t lat, lon;

		if (!aprspos_from_grid(w->ty, &lat, &lon))
			return 0;
		pos_typed(w, lat, lon);
		break;
	}
	default:
		set_text(w->reply[w->ty_what - TY_REPLY], REPLY_MAX + 1u, n ? w->ty : REPLY_DEF[w->ty_what - TY_REPLY]);
		break;
	}
	if (w->ty_what != TY_TEXT)
		w->own_dirty = 1;
	w->view = w->ty_from;
	return 1;
}

static void type_key(Work *w, KEY_Code_t k)
{
	w->ty_bad = 0;
	w->view_dirty = 1;
	switch (TEXT_Key(&w->te, k, gAppsUptimeMs)) {
	case TEXT_DONE:
		if (!type_done(w)) {
			TEXT_Start(&w->te, w->ty, w->te.max, (TextKind_t)w->te.kind);
			w->ty_bad = 1;
		}
		break;
	case TEXT_CANCEL:
		w->view = w->ty_from;
		break;
	default:
		break;
	}
}

static int key_digit(KEY_Code_t k);

/* Typing the position (0.3): two digits of latitude or three of longitude, then four, as a decimal fraction or as minutes. */
static void pos_open(Work *w)
{
	w->view = VIEW_POS;
	w->pe_fld = w->pe_bad = w->pe_n[0] = w->pe_n[1] = 0;
	w->pe_neg[0] = w->own_known ? w->own_lat < 0 : 1u;
	w->pe_neg[1] = w->own_known ? w->own_lon < 0 : 1u;
}

/* The field in hundredths of a minute; what was not typed is zero. Sets pe_bad. */
static int32_t pos_field(Work *w, unsigned f)
{
	unsigned i, deg = f ? 3u : 2u, d = 0;
	int32_t frac = 0, v;

	if (w->pe_n[f] < deg) {
		w->pe_bad = 2;
		return 0;
	}
	for (i = 0; i < deg + 4u; i++) {
		int c = i < w->pe_n[f] ? w->pe[f][i] - '0' : 0;

		if (i < deg)
			d = d * 10u + (unsigned)c;
		else
			frac = frac * 10 + c;
	}
	if (w->pe_fmt && frac >= 6000)
		w->pe_bad = 1;
	v = (int32_t)d * 6000 + (w->pe_fmt ? frac : (frac * 3 + 2) / 5);
	if (v > (f ? 180 : 90) * 6000)
		w->pe_bad = 1;
	return w->pe_neg[f] ? -v : v;
}

static void pos_key(Work *w, KEY_Code_t k)
{
	unsigned f = w->pe_fld, max = f ? 7u : 6u;
	int dig = key_digit(k);

	w->view_dirty = 1;
	w->pe_bad = 0;
	if (k == KEY_EXIT) {
		w->view = VIEW_SET;
	} else if (k == KEY_AB) {                  /* the same digits would mean another place */
		w->pe_fmt = !w->pe_fmt;
		w->pe_fld = w->pe_n[0] = w->pe_n[1] = 0;
	} else if (k == KEY_UP || k == KEY_DOWN) {
		w->pe_neg[f] = !w->pe_neg[f];
	} else if (k == KEY_STAR) {
		if (w->pe_n[f])
			w->pe_n[f]--;
		else
			w->pe_fld = 0;             /* back to the latitude */
	} else if (dig >= 0 && w->pe_n[f] < max) {
		w->pe[f][w->pe_n[f]++] = (char)('0' + dig);
	} else if (k == KEY_MENU) {
		int32_t v = pos_field(w, f);

		if (w->pe_bad)
			return;
		if (!f) {
			w->pe_fld = 1;
			return;
		}
		pos_typed(w, pos_field(w, 0), v);
		w->view = VIEW_SET;
	}
}

static __attribute__((noinline)) void drop_link(Work *w)
{
	if (w->up) {
		uint16_t h = w->handle;

		w->up = 0;
		w->gatt.cccd = 0;
		gBtRaw.links = 0;
		ll_hci_disconnect(h, 0x13);
	}
}

/* Typing a frequency: eight digits as on the main screen (14557000 = 145.57000), and it is tuned; MENU takes fewer (the rest are zeros). */
static void entry_done(Work *w)
{
	uint32_t f = 0;
	unsigned i;

	w->ent_on = 0;
	if (w->ent_n < 3u) {
		say(w, "3 DIGITS OR MORE", 1);
		return;
	}
	for (i = 0; i < ENTRY_N; i++)
		f = f * 10u + (i < w->ent_n ? (unsigned)(w->ent[i] - '0') : 0u);
	tune(w, f);
	if (gVfo.freq == f)                        /* not out of range */
		w->manual = 1;
}

static void entry_key(Work *w, KEY_Code_t k)
{
	static const uint8_t DIGIT[10] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9 };
	unsigned i;

	if (k == KEY_EXIT) {
		w->ent_on = 0;
	} else if (k == KEY_MENU) {
		entry_done(w);
	} else if (k == KEY_STAR) {
		if (w->ent_n)
			w->ent_n--;
	} else {
		for (i = 0; i < 10u; i++)
			if (k == DIGIT[i] && w->ent_n < ENTRY_N) {
				w->ent[w->ent_n++] = (char)('0' + i);
				if (w->ent_n == ENTRY_N)
					entry_done(w);
				break;
			}
	}
}

/* "FREQ 145.57___" */
static void entry_text(const Work *w, char *o)
{
	unsigned i;

	o = ps(o, "FREQ ");
	for (i = 0; i < ENTRY_N; i++) {
		if (i == 3u)
			*o++ = '.';
		*o++ = i < w->ent_n ? w->ent[i] : '_';
	}
	*o = 0;
}

static void choose_beacon(Work *w, unsigned mode)
{
	w->bcn_mode = (uint8_t)(mode % 4u);
	w->bcn_ms = gAppsUptimeMs;
	w->own_dirty = 1;
}

static void choose_units(Work *w, unsigned units)
{
	char text[22];

	w->units = (uint8_t)(units % 3u);
	w->own_dirty = 1;
	if (w->last_len && aprspos_line(w->last_frame, w->last_len, w->own_known, w->own_lat, w->own_lon, w->units, text))
		set_text(w->last, sizeof w->last, text);
}

static void choose_addr(Work *w, unsigned mode)
{
	w->addrmode = (uint8_t)(mode % 3u);
	if (gBtRaw.own == w) {
		drop_link(w);
		disarm(w);                         /* ensure() puts it on again */
	}
}

static int key_digit(KEY_Code_t k)
{
	static const uint8_t DIGIT[10] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9 };
	int i;

	for (i = 0; i < 10; i++)
		if (k == DIGIT[i])
			return i;
	return -1;
}

/* Put a value in. 0: out of range, nothing changed. A value that is there already changes nothing: the receiver and the
 * Bluetooth link go on. */
static int set_put(Work *w, unsigned row, unsigned v)
{
	switch (row) {
	case SET_TXD:
		if (v < TXD_MIN || v > TXD_MAX)
			return 0;
		w->set_txd = (uint16_t)(v / 10u * 10u);    /* KISS counts in 10 ms */
		break;
	case SET_P:
		if (!v || v > 255u)
			return 0;
		w->set_p = (uint8_t)v;
		break;
	case SET_SLOT:
		if (v < SLOT_MIN || v > SLOT_MAX)
			return 0;
		w->set_slot = (uint16_t)(v / 10u * 10u);
		break;
	default:
		if (v >= set_count(row))
			return 0;
		if (v == set_get(w, row))
			return 1;
		if (row == SET_TONES) {
			if (v == RX_TONES) {
				if (w->rxin == IN_AUDIO)   /* the test is of the chip */
					return 0;
				test_start(w);
				w->view = VIEW_TEST;
			} else {
				test_end(w, v);
			}
			return 1;
		}
		if (row == SET_FILTER) {
			rx_choose(w, v, w->rxtone);
		} else if (row == SET_BEACON) {
			choose_beacon(w, v);
		} else if (row == SET_UNITS) {
			choose_units(w, v);
		} else if (row == SET_ADDR) {
			choose_addr(w, 2u - v);
		} else if (row == SET_INPUT) {
			if (v == IN_AUDIO && !rxa())
				return 0;
			if (w->test_on)
				test_end(w, w->test_back);
			w->rxin = (uint8_t)v;      /* ensure() changes over */
			w->au_fail = 0;
		} else if (row == SET_BLE) {
			w->ble = (uint8_t)v;
			w->ble_done = 0;
		} else if (row == SET_ICON) {
			w->icon = (uint8_t)v;
		} else {
			w->mute = (uint8_t)v;
		}
		w->own_dirty = 1;
		return 1;
	}
	set_apply(w);
	w->own_dirty = 1;
	return 1;
}

static void set_open(Work *w, unsigned row)
{
	w->set_row = (uint8_t)row;
	if (!set_valued(row)) {
		if (row == SET_CALL) {
			type_start(w, TY_CALL, w->own_call);
		} else if (row == SET_BTEXT) {
			type_start(w, TY_BCN, w->bcn_text);
		} else if (row == SET_QUICK) {
			w->set_row = SET_REPLY;
		} else if (row == SET_RESTART || row == SET_POS) {
			w->ed_on = 1;
			w->ed_val = 0;
		} else if (row >= SET_REPLY) {
			type_start(w, TY_REPLY + row - SET_REPLY, w->reply[row - SET_REPLY]);
		}
		return;
	}
	if (row == SET_TONES && w->test_on) {      /* it runs: its screen */
		w->view = VIEW_TEST;
		return;
	}
	w->ed_on = 1;
	w->ed_n = w->ed_bad = 0;
	w->ed_val = (uint16_t)set_get(w, row);
}

static void set_step_val(Work *w, int up)
{
	unsigned v = w->ed_val, n = set_count(w->set_row);

	if (n)
		up = !up;                          /* lists: UP goes to the line above */
	if (n)
		v = (v + (up ? 1u : n - 1u)) % n;
	else if (w->set_row == SET_TXD)
		v = set_step(v, up, TXD_STEP, TXD_MIN, TXD_MAX);
	else if (w->set_row == SET_SLOT)
		v = set_step(v, up, 10u, SLOT_MIN, SLOT_MAX);
	else
		v = set_step(v, up, P_STEP, P_MIN, 255u);
	w->ed_val = (uint16_t)v;
	w->ed_n = 0;
}

/* 0 on a text: none, or the app's own replies. */
static void text_default(Work *w, unsigned row)
{
	if (row == SET_BTEXT)
		w->bcn_text[0] = 0;
	else if (row == SET_QUICK)                 /* all five */
		memcpy(w->reply, REPLY_DEF, sizeof w->reply);
	else if (row >= SET_REPLY)
		set_text(w->reply[row - SET_REPLY], REPLY_MAX + 1u, REPLY_DEF[row - SET_REPLY]);
	else
		return;
	w->own_dirty = 1;
}

/* Keys in the list. Returns 1 when the setup is left. */
static int set_list_key(Work *w, KEY_Code_t k, int dig)
{
	unsigned first = set_first(w->set_row), n = set_end(w->set_row) - first;
	int replies = first == SET_REPLY;

	if (k == KEY_STAR || (k == KEY_EXIT && !replies))
		return 1;
	if (k == KEY_EXIT || (k == KEY_AB && replies))
		w->set_row = SET_QUICK;
	else if (k == KEY_UP || k == KEY_DOWN)
		w->set_row = (uint8_t)(first + (w->set_row - first + (k == KEY_UP ? n - 1u : 1u)) % n);
	else if (k == KEY_AB)
		w->set_row = first ? 0u : SET_PAGE2;
	else if (k == KEY_MENU)
		set_open(w, w->set_row);
	else if (dig == 0 && w->set_row == SET_QUICK)
		w->ed_on = 1;                      /* asks first */
	else if (dig == 0 && set_valued(w->set_row))
		(void)set_put(w, w->set_row, set_def(w->set_row));
	else if (dig == 0)
		text_default(w, w->set_row);
	else if (dig > 0 && dig <= (int)n)
		set_open(w, first + (unsigned)dig - 1u);
	return 0;
}

/* The position's row: a way to give one, or none any more. */
static void pos_row_key(Work *w, KEY_Code_t k, int dig)
{
	if (k == KEY_EXIT) {
		w->ed_on = 0;
	} else if (k == KEY_UP || k == KEY_DOWN) {
		w->ed_val = (uint16_t)((w->ed_val + (k == KEY_UP ? 2u : 1u)) % 3u);
	} else if (dig >= 1 && dig <= 3) {
		w->ed_val = (uint16_t)(dig - 1);
	} else if (k == KEY_MENU && w->ed_val == 0u) {
		pos_open(w);
	} else if (k == KEY_MENU && w->ed_val == 1u) {
		type_start(w, TY_GRID, "");
	} else if (k == KEY_MENU) {
		w->own_known = POS_NONE;
		w->own_dirty = 1;
	}
}

/* Returns 1 when the setup is left. */
static int set_key(Work *w, KEY_Code_t k)
{
	int dig = key_digit(k), up = k == KEY_UP;

	if (!w->ed_on)
		return set_list_key(w, k, dig);
	if (w->set_row == SET_POS) {
		pos_row_key(w, k, dig);
		return 0;
	}
	if (w->set_row == SET_QUICK) {
		if (k == KEY_MENU)
			text_default(w, SET_QUICK);
		if (k == KEY_MENU || k == KEY_EXIT)
			w->ed_on = 0;
		return 0;
	}
	if (w->set_row == SET_RESTART) {
		if (k == KEY_MENU && w->ble) {
			w->ble_done = 0;
			drop_link(w);
			if (arm(w))
				say(w, "WAITING FOR PHONE", 0);
		}
		if (k == KEY_MENU || k == KEY_EXIT)
			w->ed_on = 0;
		return 0;
	}
	w->ed_bad = 0;
	if (k == KEY_EXIT) {
		w->ed_on = 0;
	} else if (k == KEY_MENU) {
		if (set_put(w, w->set_row, w->ed_val))
			w->ed_on = 0;
		else
			w->ed_bad = 1;
	} else if (k == KEY_UP || k == KEY_DOWN) {
		set_step_val(w, up);
	} else if (dig == 0 && (set_count(w->set_row) || !w->ed_n)) {
		w->ed_val = (uint16_t)set_def(w->set_row);   /* no value starts with 0: the default, for MENU to take (2.39) */
	} else if (set_count(w->set_row)) {
		if (dig > 0 && dig <= (int)set_count(w->set_row))
			w->ed_val = (uint16_t)(dig - 1);
	} else if (k == KEY_STAR) {
		if (w->ed_n) {
			w->ed_val /= 10u;
			w->ed_n--;
		}
	} else if (dig >= 0 && w->ed_n < 4u) {
		w->ed_val = (uint16_t)((w->ed_n ? w->ed_val * 10u : 0u) + (unsigned)dig);
		w->ed_n++;
	}
	return 0;
}

static void sta_del(Work *w, unsigned at)
{
	unsigned i;

	w->nsta--;
	for (i = at; i < w->nsta; i++)
		w->sta[i] = w->sta[i + 1u];
	if (at >= w->nsta && at)
		at--;
	set_text(w->sta_sel, sizeof w->sta_sel, w->nsta ? w->sta[at].call : "");
}

/* Keys in the messages: the list, one of them, the replies to it. */
static void msg_keys(Work *w, KEY_Code_t k, int dig, int up, int move)
{
	Msg *m = w->nmsg ? &w->msgs[w->msg_sel] : 0;

	if (w->view == VIEW_REPLY) {
		if (dig >= 1 && dig <= (int)REPLIES && w->own_call[0]) {
			char to[10];

			set_text(to, sizeof to, m->call);
			out_send(w, to, w->reply[dig - 1]);
			w->view = VIEW_MSG;
		} else if (dig >= 1 && dig <= 6) {
			w->view = VIEW_READ;
			write_to(w, m->call);
		} else if (k == KEY_EXIT || k == KEY_AB) {
			w->view = VIEW_READ;
		}
		return;
	}
	if (k == KEY_EXIT || k == KEY_AB || dig == 6) {
		w->view = w->view == VIEW_READ && dig != 6 ? VIEW_MSG : VIEW_MAIN;
	} else if (dig == 0) {
		write_to(w, "");
	} else if (m && move) {
		w->msg_sel = (uint8_t)((w->msg_sel + (up ? w->nmsg - 1u : 1u)) % w->nmsg);
	} else if (m && k == KEY_STAR) {
		msg_del(w, w->msg_sel);
		w->view = VIEW_MSG;
	} else if (m && k == KEY_MENU) {
		if (w->view == VIEW_MSG) {
			w->view = VIEW_READ;
		} else if (m->kind != MSG_SENT) {
			w->view = VIEW_REPLY;
		} else if (m->state == OUT_LOST || m->state == OUT_REJ) {
			out_start(w, m);
		} else {
			write_to(w, m->call);
		}
	}
}

/* Keys in the help, the stations and the messages. EXIT goes back one screen, not out of the app. */
static void sub_key(Work *w, KEY_Code_t k)
{
	int dig = key_digit(k), up = k == KEY_UP, move = up || k == KEY_DOWN;
	unsigned i;

	w->view_dirty = 1;
	if (w->view == VIEW_MSG || w->view == VIEW_READ || w->view == VIEW_REPLY) {
		msg_keys(w, k, dig, up, move);
		return;
	}
	if (w->view == VIEW_STATUS) {
		if (k == KEY_EXIT || k == KEY_AB || dig == 7) {
			w->view = VIEW_MAIN;
		} else if (dig == 0) {
			w->nrx = w->ntx = w->ndeny = w->nbad = w->nmend = 0;
			memset(w->nheard, 0, sizeof w->nheard);
			memset(w->nok, 0, sizeof w->nok);
			say(w, "CLEARED", 0);
		}
		return;
	}
	if (k == KEY_EXIT || k == KEY_AB) {
		w->view = w->view == VIEW_ONE ? VIEW_STA : VIEW_MAIN;
		return;
	}
	if (w->view == VIEW_STA || w->view == VIEW_ONE) {
		if (dig == 4)
			w->view = VIEW_MAIN;
		if (!w->nsta)
			return;
		i = sta_index(w);
		if (k == KEY_STAR) {
			sta_del(w, i);
			w->view = VIEW_STA;
			return;
		}
		if (move)
			i = (i + (up ? w->nsta - 1u : 1u)) % w->nsta;
		set_text(w->sta_sel, sizeof w->sta_sel, w->sta[i].call);
		if (k == KEY_MENU)
			w->view = VIEW_ONE;
		else if (dig == 0)
			write_to(w, w->sta[i].call);
	}
}

/* MENU: the marked tones from now on. 0: as before the test. EXIT: the test goes on. */
static void test_key(Work *w, KEY_Code_t k)
{
	uint8_t o[RX_TONES];
	unsigned i;

	if (k == KEY_UP || k == KEY_DOWN) {
		test_order(w, o);
		for (i = 0; i < RX_TONES && o[i] != w->test_sel; i++)
			;
		w->test_sel = o[(i + (k == KEY_UP ? RX_TONES - 1u : 1u)) % RX_TONES];
	} else if (k == KEY_MENU || k == KEY_0) {
		test_end(w, k == KEY_MENU ? w->test_sel : w->test_back);
		say(w, k == KEY_MENU ? "TONES CHOSEN" : "TEST STOPPED", 0);
		w->view = VIEW_MAIN;
	} else if (k == KEY_EXIT) {
		say(w, "TEST GOES ON", 0);
		w->view = VIEW_MAIN;
	}
	w->view_dirty = 1;
}

static AppsResult_t key(KEY_Code_t k)
{
	if (s_w)
		s_w->key_ms = gAppsUptimeMs;
	if (s_w && s_w->bye)                       /* the message is up: EXIT skips it, other keys do nothing */
		return k == KEY_EXIT ? APPS_EXIT : APPS_STAY;
	if (s_w && s_w->ent_on) {
		if (!KEY_IS_LONG(k))
			entry_key(s_w, k);
		return APPS_STAY;
	}
	/* The help's first page lists the keys: they work from there too (2.27), and what they do shows on the main screen. */
	if (s_w && s_w->view == VIEW_HELP && !s_w->page && !KEY_IS_LONG(k) && ((key_digit(k) >= 0 && k != KEY_0 && k != KEY_8 && k != KEY_9) || k == KEY_STAR))
		s_w->view = VIEW_MAIN;
	if (s_w && s_w->view == VIEW_HELP && !KEY_IS_LONG(k) && k != KEY_EXIT) {
		if (k == KEY_AB || k == KEY_DOWN)
			s_w->page = (uint8_t)((s_w->page + 1u) % HELP_PAGES);
		else if (k == KEY_UP)
			s_w->page = (uint8_t)((s_w->page + HELP_PAGES - 1u) % HELP_PAGES);
		s_w->view_dirty = 1;
		return APPS_STAY;
	}
	if (s_w && s_w->view == VIEW_TYPE) {
		if (!KEY_IS_LONG(k))
			type_key(s_w, k);
		return APPS_STAY;
	}
	if (s_w && s_w->view == VIEW_POS) {
		if (!KEY_IS_LONG(k))
			pos_key(s_w, k);
		return APPS_STAY;
	}
	if (s_w && s_w->view == VIEW_TEST) {
		if (!KEY_IS_LONG(k))
			test_key(s_w, k);
		return APPS_STAY;
	}
	if (s_w && s_w->view == VIEW_SET && !KEY_IS_LONG(k)) {
		if (set_key(s_w, k))
			s_w->view = VIEW_MAIN;
		s_w->view_dirty = 1;
		return APPS_STAY;
	}
	if (s_w && s_w->view == VIEW_POP && !KEY_IS_LONG(k)) {
		s_w->view = VIEW_MAIN;             /* another key does what it does there */
		s_w->view_dirty = 1;
		if (k == KEY_EXIT)
			return APPS_STAY;
		if (k == KEY_MENU) {
			if (s_w->pop_msg) {
				s_w->msgs[s_w->msg_sel].unread = 0;
				s_w->view = VIEW_REPLY;
			} else {
				s_w->view = VIEW_ONE;
			}
			return APPS_STAY;
		}
	}
	if (s_w && s_w->view != VIEW_MAIN && !KEY_IS_LONG(k)) {
		sub_key(s_w, k);
		return APPS_STAY;
	}
	if (k == KEY_EXIT) {
		if (!s_w)
			return APPS_EXIT;
		/* An automatic beacon that can go out, or RX TEST, goes on in the background; otherwise the app closes (0.3). */
		s_w->bye = s_w->bcn_mode && bcn_ready(s_w) ? BYE_BEACON : s_w->test_on ? BYE_TEST : BYE_CLOSE;
		s_w->bye_drawn = 0;
		s_w->bye_ms = gAppsUptimeMs;
		return APPS_STAY;
	}
	if (!s_w || KEY_IS_LONG(k))
		return APPS_STAY;
	switch (k) {
	case KEY_AB:
		s_w->view = VIEW_HELP;
		s_w->page = 0;
		break;
	case KEY_1:
		send_beacon(s_w, "BEACON QUEUED");
		break;
	case KEY_2:
		step_preset(s_w, 1);
		break;
	case KEY_3:
		s_w->ent_on = 1;
		s_w->ent_n = 0;
		break;
	case KEY_4:
		s_w->view = VIEW_STA;
		s_w->sta_sel[0] = 0;
		s_w->view_dirty = 1;
		break;
	case KEY_6:
		s_w->view = VIEW_MSG;
		s_w->msg_sel = 0;
		s_w->view_dirty = 1;
		break;
	case KEY_5: {
		char b[16];

		choose_beacon(s_w, s_w->bcn_mode + 1u);
		ps(ps(b, "BEACON "), BCN_TAG[s_w->bcn_mode]);
		say(s_w, b, 0);
		break;
	}
	case KEY_7:
		s_w->view = VIEW_STATUS;
		break;
	case KEY_MENU: {                           /* the station on the screen */
		unsigned i;

		for (i = 0; i < s_w->nsta && is_mine(s_w, s_w->sta[i].call); i++)
			;
		if (i < s_w->nsta) {
			set_text(s_w->sta_sel, sizeof s_w->sta_sel, s_w->sta[i].call);
			s_w->view = VIEW_ONE;
			s_w->view_dirty = 1;
		}
		break;
	}
	case KEY_STAR:
		s_w->view = VIEW_SET;
		s_w->set_row = s_w->ed_on = 0;
		break;
	case KEY_UP:
		step_freq(s_w, 1);
		break;
	case KEY_DOWN:
		step_freq(s_w, 0);
		break;
	default:
		break;
	}
	return APPS_STAY;
}

static void draw_bye(Work *w)
{
	char b[24];

	clr("APRS", "");
	if (w->bye == BYE_CLOSE) {
		pr(3, "CLOSING THE APP", COLOR_TEXT);
		if (w->bcn_mode) {                 /* on, but it has nothing to send */
			pr(5, "BEACON NOT SENT:", COLOR_WARN);
			pr(6, w->own_call[0] ? "NO POSITION" : "NO CALLSIGN", COLOR_WARN);
		} else {
			pr(5, "WITH AUTO BEACON ON", COLOR_DIM);
			pr(6, "(KEY 5) IT GOES ON", COLOR_DIM);
			pr(7, "IN THE BACKGROUND", COLOR_DIM);
		}
	} else {
		if (w->bye == BYE_BEACON)
			ps(ps(b, "AUTO BEACON "), BCN_TAG[w->bcn_mode & 3u]);
		else
			ps(b, "RX TEST IS ON");
		pr(3, b, COLOR_RX);
		if (w->test_on && w->bye != BYE_TEST)
			pr(4, "RX TEST IS ON", COLOR_RX);
		pr(5, "GOING ON IN THE", COLOR_TEXT);
		pr(6, "BACKGROUND", COLOR_TEXT);
		if (w->audio)
			pr(7, "INPUT THERE: CHIP", COLOR_FILTER);
		put_freq(ps(b, "TX ONLY ON "), gVfo.freq);
		pr(8, b, COLOR_DIM);
	}
	w->bye_drawn = 1;
}

static AppsResult_t tick(bool full)
{
	if (!s_w) {
		if (full) {
			clr("APRS", "");
			pr(3, "NO MEMORY", COLOR_WARN);
		}
		return APPS_STAY;
	}
	ensure(s_w);
	work(s_w);
	save_later(s_w);
	if (s_w->bye) {
		if (full || !s_w->bye_drawn)
			draw_bye(s_w);
		return (uint32_t)(gAppsUptimeMs - s_w->bye_ms) >= BYE_MS ? APPS_EXIT : APPS_STAY;
	}
	if (s_w->ent_on && (uint32_t)(gAppsUptimeMs - s_w->key_ms) >= ENTRY_MS)
		s_w->ent_on = 0;
	if (s_w->view == VIEW_POP && (uint32_t)(gAppsUptimeMs - s_w->pop_ms) >= (s_w->pop_msg ? POP_MSG : POP_BEACON))
		s_w->view = VIEW_MAIN;
	/* Someone is using the keys: the screen follows them, packet or not. */
	if (full || !rx_busy(s_w) || (uint32_t)(gAppsUptimeMs - s_w->key_ms) < 1000u)
		draw(s_w, full);
	return APPS_STAY;
}

/* Closed only when EXIT was pressed without an automatic beacon. Any other way out (the system starting the app again behind
 * another one, MODULATION set to it) goes on in the background as before. */
static void leave(void)
{
	Work *w = s_w;

	if (!w)
		return;
	TEXT_End();
	if (w->view == VIEW_TYPE || w->view == VIEW_POS)
		w->view = w->view == VIEW_TYPE ? w->ty_from : VIEW_SET;
	w->home_freq = gVfo.freq;
	w->behind = 1;
	if (w->bye != BYE_CLOSE && APP_Background(behind))
		return;
	shut(w);
	s_w = 0;
	free(w);
}

/* The system's help (the lamp key held) is a table: one key a line, two spaces, up to 11 characters. */
USER_APP_RX("APRS", enter, key, tick, leave,
	"1  SEND BEACON\n"
	"2  NEXT PRESET\n"
	"3  TYPE FREQ.\n"
	"UP/DN  PRESET/2.5K\n"
	"4  STATIONS\n"
	"5  AUTO BEACON\n"
	"6  MESSAGES\n"
	"7  STATUS\n"
	"*  SETUP\n"
	"A/B  MORE HELP\n"
	"EXIT  LEAVE");
