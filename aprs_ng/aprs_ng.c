/* APRS NG: APRS on the radio alone, for the Baofeng UV-5R Mini with Open UV-5R Mini 1.0.29 or newer. By PP5PK.
 *
 * 0.1 receives. The receiver's audio comes from inside the radio (no wire to solder). The capture interrupt only puts it in a
 * ring; the tones are decoded in the app's tick (afsk_rx.c, ng_hdlc.c), and ng_packet.c says what a packet means. */
#include "app/userapp.h"
#include "app/scratch.h"
#include "board.h"
#include "bsp/ac695n.h"
#include "bt/bt.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/wire.h"
#include "platform/jl_sdk/bt_le.h"
#include "platform/jl_sdk/fmrx.h"
#include "afsk_rx.h"
#include "ng_hdlc.h"
#include "ng_packet.h"

#define APP_VERSION "0.4"
/* Systems from 1.0.29 on. Not with APP_SYSTEM: the Apps page reads only numbers there, and refuses the app on a 1.0.29a. This
 * name came with 1.0.29. */
#define APP_NEEDS   "SYS_FEATURE_RX_AUDIO"
#define APP_BT      1                    /* so that the system leaves Bluetooth alone while the app is open: see bt_quiet() */

extern uint8_t gMonBt;                   /* BLUETOOTH in the radio's menu */

/* ------------------------------------------------------------------------------------------------ what is kept */
#define STATIONS  24u
#define SAVE_KEY  0x474E3031u            /* "10NG": the layout of Settings */
#define LIST_KEY  0x4C4E3031u

enum { MODE_FIX = 1, MODE_FLAT = 2, MODES = 4 };   /* STD, STD+, FLAT, FLAT+ */
static const char MODE_NAME[MODES][6] = { "STD", "STD+", "FLAT", "FLAT+" };

typedef struct {
	uint32_t freq;                       /* 10 Hz */
	int32_t  lat, lon;                   /* 1/100 minutes */
	uint8_t  has_pos, mode, spare[2];
} Settings;

typedef struct {
	uint32_t ms;                         /* gAppsUptimeMs when it was last heard */
	Packet   p;
} Station;

/* In the scratch RAM, which outlives the app: the system clears an app's own RAM each time one opens. */
typedef struct {
	uint32_t key;
	uint16_t sum, n;
	Station  s[STATIONS];                /* the newest first */
} List;
_Static_assert(sizeof(List) <= 0x3000u, "the list and the scratch RAM");

/* ------------------------------------------------------------------------------------------------ while it is open */
#define BLOCKS 128u                      /* of 32 samples: 170 ms, for a tick that comes late */

typedef struct {
	int16_t  ring[BLOCKS][WIRE_BLOCK];
	uint8_t  lost[BLOCKS];               /* samples the system made up, in each */
	Afrx     af;
	Hdlc     hd[AF_SL];
	char     line[11][22], shown[11][22];
	uint16_t color[11], shown_color[11];
} Work;

enum { V_LIST, V_STATION, V_SETUP, V_MODE, V_FREQ, V_LAT, V_LON, V_LEVEL, V_HELP };

static Work *s_w;
static List *s_list;
static Settings s_set;
static volatile uint32_t s_in, s_over;   /* blocks put in; blocks that found no room */
static volatile uint32_t s_out;
static int16_t  s_last_x;
static uint32_t s_filled_was;            /* the interrupt's */
static uint32_t s_over_was;
static bool     s_on;                    /* capturing */
static const char *s_why;                /* it does not receive because */
static bool     s_bt_link;               /* somebody was connected when it opened */
static uint8_t  s_view, s_top, s_sel_row;
static char     s_sel[PK_CALL];          /* the station marked: it stays marked when the list moves */
static bool     s_full, s_dirty, s_save;
static uint32_t s_key_ms, s_draw_ms, s_save_ms;
static char     s_type[8];
static uint8_t  s_typed;
static bool     s_neg, s_bad;
static int32_t  s_new_lat;
static uint16_t s_keep2b;

/* counters, for each mode */
static uint16_t s_heard[MODES], s_ok[MODES], s_fix[MODES], s_err;
static uint32_t s_active_ms;             /* the last time a transmission was on */
static bool     s_active, s_counted;
#define SWING_NEW 0xFFFFu                /* not measured yet */
#define SWING_MIN 20u                    /* an open receiver always hisses: less than this is no audio */
static int16_t  s_lo, s_hi;
static uint16_t s_swing, s_swing_n;      /* the audio now, top to bottom, in converter steps: measured 4 times a second */
static uint16_t s_level, s_peak, s_last_sum[4];
static uint32_t s_last_ms[4], s_level_ms, s_total, s_missing;
static int16_t  s_dbm;
static uint8_t  s_last_at;

/* ------------------------------------------------------------------------------------------------ capture */
/* The receiver's audio and the right output of the sound converter (DAC) are one line inside the radio, and the measuring
 * converter (ADC) can look at that line: its channel 15, by a switch. So the DAC lets go of the line and the ADC samples it.
 * What was learned by others: the line by cvhviz (Bandit), the switch in the firmware's fm_glue.c and wire.c, and by OK1CDJ
 * that on an NRFB radio only bit 21 may go off: the audio then rests in the middle, at 414 of 1023, and with bit 25 off too
 * it rests at 987 and its upper half is cut off, which is how the system's own RX AUDIO has it.
 *
 * NG 0.1 and 0.2 asked the system for this input. In AUTO it first has to look if there is a wire, and it does not look while
 * an app has the receiver (RADIO_ProbeBegin), so it took the pin of a wire that is not there. Now the app sets it up. */
#define ADC_CTRL   REG32(0x001E3100u)
#define DAC_DRIVE  REG32(0x001E19C4u)
#define DAC_SWITCH REG32(0x001E19ECu)    /* bits 24-30: what goes to channel 15 */
#define SWITCH_ALL (0x7Fu << 24)
#define SWITCH_R   (0x71u << 24)         /* the right output and nothing else */
#define DRIVE_LET  (1u << 21)
#define DRIVE_ON   (1u << 25)
#define ADC_LINE   0x0F4Au               /* channel 15, as fast as wire.c has it */
/* three other blocks that can put something on channel 15, each with its bit; and bit 0 of register 4 in the power domain */
#define OTHERS 3u
static volatile uint32_t *const OTHER[OTHERS] = { &REG32(0x001E0044u), &REG32(0x001E1910u), &REG32(0x001E1964u) };
static const uint32_t OTHER_BIT[OTHERS] = { 1u << 18, 1u << 6, 1u << 19 };
static uint32_t s_was_switch;
static uint8_t  s_was_other;             /* a bit for each that was on; bit 7: the one in the power domain */

static bool on_line(void) { return (ADC_CTRL >> 8 & 15u) == 15u; }

static void look_at_line(void)
{
	ADC_CTRL = ADC_LINE;
	ADC_CTRL |= 0x10u;
	ADC_CTRL |= 0x40u;                       /* the first conversion; wire.c's interrupt starts the others */
}

static void line_open(void)
{
	s_was_switch = DAC_SWITCH & SWITCH_ALL;
	s_was_other = 0;
	if (P33_Read(4) & 1u) {
		s_was_other = 0x80u;
		P33_Write(4, (uint8_t)(P33_Read(4) & ~1u));
	}
	for (unsigned i = 0; i < OTHERS; i++)
		if (*OTHER[i] & OTHER_BIT[i]) {
			s_was_other |= (uint8_t)(1u << i);
			*OTHER[i] &= ~OTHER_BIT[i];
		}
	DAC_SWITCH = (DAC_SWITCH & ~SWITCH_ALL) | SWITCH_R;
	DAC_DRIVE &= ~DRIVE_LET;
}

static void line_close(void)
{
	DAC_DRIVE |= DRIVE_LET;
	DAC_SWITCH = (DAC_SWITCH & ~SWITCH_ALL) | s_was_switch;
	for (unsigned i = 0; i < OTHERS; i++)
		if (s_was_other & 1u << i)
			*OTHER[i] |= OTHER_BIT[i];
	if (s_was_other & 0x80u)
		P33_Write(4, (uint8_t)(P33_Read(4) | 1u));
}

/* The system may have opened the output again, and turned the loudspeaker's amplifier on for a key's beep. */
static void line_keep(void)
{
	if (DAC_DRIVE & DRIVE_LET)
		DAC_DRIVE &= ~DRIVE_LET;
	GPIO_Write(PIN_SPEAKER_AMP, false);
}

/* In the capture interrupt: nothing but copying. A sample not taken in time is lost. The battery is measured with the same
 * converter, and wire.c then turns it to the wire's pin: such a block is not ours, and the converter is turned back. */
static void captured(const int16_t *x, uint32_t n)
{
	uint32_t f = WIRE_Filled(), lost = f - s_filled_was;
	bool ours = on_line();

	s_filled_was = f;
	if (!ours) {
		look_at_line();
		lost = n;
	}
	while (n >= WIRE_BLOCK) {
		uint32_t in = s_in;

		if (in - s_out >= BLOCKS)
			s_over++;
		else {
			int16_t *to = s_w->ring[in % BLOCKS];

			for (unsigned i = 0; i < WIRE_BLOCK; i++)
				to[i] = ours ? x[i] : s_last_x;
			s_w->lost[in % BLOCKS] = (uint8_t)(lost > WIRE_BLOCK - 1u ? WIRE_BLOCK - 1u : lost);
			s_last_x = to[WIRE_BLOCK - 1u];
			s_in = in + 1u;
		}
		lost = lost > WIRE_BLOCK - 1u ? lost - (WIRE_BLOCK - 1u) : 0;
		x += WIRE_BLOCK;
		n -= WIRE_BLOCK;
	}
}

/* REG_2B bits 10, 9, 8: the receive high-pass, low-pass and de-emphasis off */
static void filters(void)
{
	uint16_t want = (uint16_t)(s_set.mode & MODE_FLAT ? s_keep2b | 0x0700u : s_keep2b);

	if (BK4819_ReadRegister(0x2Bu) != want)
		BK4819_WriteRegister(0x2Bu, want);
}

static void decoder_reset(void)
{
	s_out = s_in;
	af_init(&s_w->af);
	for (unsigned i = 0; i < AF_SL; i++)
		hd_init(&s_w->hd[i]);
	s_active = false;
	s_peak = 0;
}

static void listen_stop(void)
{
	if (s_on) {
		WIRE_Stop();
		line_close();
	}
	s_on = false;
}

static void listen_start(void)
{
	listen_stop();
	s_why = 0;
	s_lo = 32767;
	s_hi = -32768;
	s_swing_n = 0;
	s_swing = SWING_NEW;
	RADIO_ProbeListen(s_set.freq);           /* wide FM, no tone squelch, audio open */
	GPIO_Write(PIN_LED_RX, false);           /* it lit the green LED for as long as the app is open */
	filters();
	decoder_reset();
	s_filled_was = 0;
	s_last_x = 0;
	/* the DAC must be open, for key beeps and not for the FM radio; opening it under Bluetooth can restart the radio */
	if ((!(DAC_DRIVE & (DRIVE_LET | DRIVE_ON)) && gBtLe.step) || !FMRX_BeepPrepare() ||
	    (DAC_DRIVE & (DRIVE_LET | DRIVE_ON)) != (DRIVE_LET | DRIVE_ON) || !WIRE_Start(captured)) {
		s_why = "AUDIO INPUT IS TAKEN";
		return;
	}
	line_open();                             /* the first block still is the pin's, and turns the converter */
	s_on = true;
	line_keep();
}

/* The system's Bluetooth link holds the interrupts, and samples are lost: on our radio almost nothing was decoded with it on.
 * It starts again by itself when the app closes. A connected phone or PC is not cut off, only told about. */
static void bt_quiet(void)
{
	s_bt_link = false;
	if (!gMonBt)
		return;
	if (BT_IsConnected())
		s_bt_link = true;
	else
		BT_Init(0);
}

/* ------------------------------------------------------------------------------------------------ the list */
static uint16_t list_sum(void)
{
	uint32_t a = 1, b = 0;
	const uint8_t *p = (const uint8_t *)s_list->s;

	for (unsigned i = s_list->n * sizeof(Station); i; i--) {
		a = (a + *p++) & 0xFFu;
		b = (b + a) & 0xFFu;
	}
	return (uint16_t)(b << 8 | a);
}

static bool same(const char *a, const char *b)
{
	for (; *a == *b; a++, b++)
		if (!*a)
			return true;
	return false;
}

static int find(const char *call)
{
	for (unsigned i = 0; i < s_list->n; i++)
		if (same(s_list->s[i].p.call, call))
			return (int)i;
	return -1;
}

static int marked(void)
{
	int i = s_sel[0] ? find(s_sel) : -1;

	return i < 0 ? 0 : i;
}

static void mark(int i)
{
	if (i >= 0 && i < (int)s_list->n)
		memcpy(s_sel, s_list->s[i].p.call, sizeof s_sel);
}

static void heard(const Packet *p)
{
	int at = find(p->call);
	bool known = at >= 0;
	Station was, *s = s_list->s;

	if (known)
		was = s[at];
	else
		at = s_list->n < STATIONS ? s_list->n++ : (int)STATIONS - 1;
	for (int i = at; i > 0; i--)
		s[i] = s[i - 1];
	if (known) {   /* what this packet does not say is still true */
		Packet n = *p;

		if (!n.has_pos && was.p.has_pos) {
			n.has_pos = 1;
			n.lat = was.p.lat, n.lon = was.p.lon;
			n.table = was.p.table, n.code = was.p.code;
			n.has_alt = was.p.has_alt, n.alt = was.p.alt;
		}
		if (!n.text[0])
			memcpy(n.text, was.p.text, sizeof n.text);
		s[0].p = n;
	} else
		s[0].p = *p;
	s[0].ms = gAppsUptimeMs;
	s_list->sum = list_sum();
	s_dirty = true;
}

/* ------------------------------------------------------------------------------------------------ receiving */
static uint16_t sum16(const uint8_t *b, unsigned n) { return (uint16_t)(hd_fcs(b, n) + n); }

static void frame(const uint8_t *b, unsigned n, bool mended)
{
	uint16_t sum = sum16(b, n);
	uint32_t now = gAppsUptimeMs;
	Packet p;

	for (unsigned i = 0; i < 4u; i++)        /* the other slicers have it too */
		if (s_last_sum[i] == sum && s_last_ms[i] && now - s_last_ms[i] < 1500u)
			return;
	s_last_sum[s_last_at] = sum;
	s_last_ms[s_last_at] = now ? now : 1u;
	s_last_at = (s_last_at + 1u) & 3u;
	if (!s_counted) {
		s_counted = true;
		s_ok[s_set.mode]++;
		if (mended)
			s_fix[s_set.mode]++;
	}
	if (pk_parse(b, n, &p))
		heard(&p);
	s_dirty = true;
}

static void swing(const int16_t *x)
{
	for (unsigned i = 0; i < WIRE_BLOCK; i++) {
		s_lo = x[i] < s_lo ? x[i] : s_lo;
		s_hi = x[i] > s_hi ? x[i] : s_hi;
	}
	if (++s_swing_n >= WIRE_RATE / WIRE_BLOCK / 4u) {
		s_swing = (uint16_t)((s_hi - s_lo) / 16);
		s_swing_n = 0;
		s_lo = 32767;
		s_hi = -32768;
	}
}

static void receive(void)
{
	uint32_t now = gAppsUptimeMs, over;
	bool fresh = s_out != s_in;

	if (!s_on)
		return;
	line_keep();
	for (unsigned k = 0; k < 48u && s_out != s_in; k++, s_out++) {
		unsigned lost = s_w->lost[s_out % BLOCKS], len;
		bool good = false;

		af_feed(&s_w->af, s_w->ring[s_out % BLOCKS], WIRE_BLOCK, lost);
		s_total += WIRE_BLOCK;
		s_missing += lost;
		swing(s_w->ring[s_out % BLOCKS]);
		for (unsigned i = 0; i < AF_SL; i++) {
			int v;

			while ((v = af_take(&s_w->af, i)) >= 0) {
				HdEvent e = hd_symbol(&s_w->hd[i], (unsigned)v & AF_LEVEL, (unsigned)v & AF_DOUBT, s_set.mode & MODE_FIX, &len);

				if (e == HD_BAD && i == AF_SL / 2u)
					s_err++;
				if (e == HD_MENDED)
					good = true;
				if (e == HD_FRAME || e == HD_MENDED) {
					if (!s_active) {         /* fewer flags than HD_SYNC before it */
						s_active = true;
						s_counted = false;
						s_heard[s_set.mode]++;
					}
					s_active_ms = now;
					frame(s_w->hd[i].b, len, good);
				}
				good = false;
			}
		}
	}
	over = s_over - s_over_was;
	if (over) {                              /* the tick came later than the ring is long */
		s_over_was += over;
		s_total += over * WIRE_BLOCK;
		s_missing += over * WIRE_BLOCK;
	}
	if (s_total > 24000u * 120u) {           /* LOST is of about the last two minutes */
		s_total /= 2u;
		s_missing /= 2u;
	}
	for (unsigned i = 0; i < AF_SL && fresh; i++)
		if (s_w->hd[i].synced) {
			if (!s_active) {
				s_active = true;
				s_counted = false;
				s_heard[s_set.mode]++;
				s_dbm = (int16_t)(RADIO_ProbeLevel() / 2 - 160);
				(void)af_level(&s_w->af);
				s_peak = 0;
			}
			s_active_ms = now;
			break;
		}
	if (s_active && now - s_level_ms >= 100u) {
		unsigned v = af_level(&s_w->af);

		s_level_ms = now;
		if (now - s_active_ms < 20u && v > s_peak)
			s_peak = (uint16_t)v;
	}
	if (s_active && now - s_active_ms > 300u) {
		s_active = false;
		s_level = s_peak;
		s_dirty = true;
	}
}

/* ------------------------------------------------------------------------------------------------ settings */
static const StorageFeature_t *store(void) { return (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1u); }

static void load(void)
{
	const StorageFeature_t *st = store();

	if (st && st->load(SAVE_KEY, &s_set, sizeof s_set) == sizeof s_set && s_set.freq >= 13000000u && s_set.freq <= 17400000u)
		s_set.mode %= MODES;
	else {
		memset(&s_set, 0, sizeof s_set);
		s_set.freq = 14557000u;
		s_set.mode = MODE_FLAT | MODE_FIX;
	}
}

static void changed(void)
{
	s_save = true;
	s_dirty = true;
}

static void save(bool now)                  /* writing holds the radio up: not during a packet */
{
	const StorageFeature_t *st = store();

	if (!s_save || (!now && (s_active || gAppsUptimeMs - s_key_ms < 1000u || gAppsUptimeMs - s_save_ms < 1000u)))
		return;
	s_save_ms = gAppsUptimeMs;
	if (!st || st->save(SAVE_KEY, &s_set, sizeof s_set) == sizeof s_set)
		s_save = false;                      /* else again in a second: the system takes one in 5 s */
}

/* ------------------------------------------------------------------------------------------------ texts */
static char *put(char *o, const char *t)
{
	while (*t)
		*o++ = *t++;
	*o = 0;
	return o;
}

static char *put_n(char *o, uint32_t v)
{
	char b[11];
	unsigned n = 0;

	do
		b[n++] = (char)('0' + v % 10u);
	while (v /= 10u);
	while (n)
		*o++ = b[--n];
	*o = 0;
	return o;
}

/* text at the right end of a field of w */
static char *put_right(char *o, const char *t, unsigned w)
{
	unsigned n = 0;

	while (t[n])
		n++;
	while (n < w--)
		*o++ = ' ';
	return put(o, t);
}

static char *put_col(char *o, const char *t, unsigned w)   /* at its left end */
{
	char *e = put(o, t);

	while (e < o + w)
		*e++ = ' ';
	*e = 0;
	return e;
}

static char *put_age(char *o, uint32_t ms)
{
	uint32_t m = (gAppsUptimeMs - ms) / 60000u;

	if (!m)
		return put(o, "NOW");
	if (m < 60u)
		return put(put_n(o, m), "M");
	if (m < 60u * 24u)
		return put(put_n(o, m / 60u), "H");
	return put(put_n(o, m / 1440u), "D");
}

static char *put_km(char *o, uint32_t m)
{
	if (m < 9950u) {
		m = (m + 50u) / 100u;
		o = put_n(o, m / 10u);
		*o++ = '.';
		*o++ = (char)('0' + m % 10u);
	} else
		o = put_n(o, (m + 500u) / 1000u);
	return put(o, "KM");
}

static char *put_freq(char *o, uint32_t f)
{
	o = put_n(o, f / 100000u);
	*o++ = '.';
	for (uint32_t k = 10000u; k >= 100u; k /= 10u)
		*o++ = (char)('0' + f / k % 10u);
	*o = 0;
	return o;
}

/* 26.1125S, 049.8017W: degrees with four decimals, as the maps on a phone have them */
static char *put_degrees(char *o, int32_t v, bool lon)
{
	uint32_t all = (uint32_t)(v < 0 ? -v : v), d = all / 6000u, f = (all % 6000u * 10000u + 3000u) / 6000u;

	if (f > 9999u)
		d++, f = 0;
	if (lon)
		*o++ = (char)('0' + d / 100u);
	*o++ = (char)('0' + d / 10u % 10u);
	*o++ = (char)('0' + d % 10u);
	*o++ = '.';
	for (uint32_t k = 1000u; k; k /= 10u)
		*o++ = (char)('0' + f / k % 10u);
	*o++ = lon ? (v < 0 ? 'W' : 'E') : (v < 0 ? 'S' : 'N');
	*o = 0;
	return o;
}

/* ------------------------------------------------------------------------------------------------ screens */
#define L(r) s_w->line[(r) + 1]              /* row 0 to 9 under the title; line[0] is the title's right end */

static void ink(int r, uint16_t c) { s_w->color[r + 1] = c; }

static const char *title(void)
{
	switch (s_view) {
	case V_LIST:    return "BEACONS";
	case V_STATION: return s_list->n ? s_list->s[marked()].p.call : "STATION";
	case V_SETUP:   return "SETUP";
	case V_MODE:    return "RX MODE";
	case V_FREQ:    return "FREQUENCY";
	case V_LAT:     return "LATITUDE";
	case V_LON:     return "LONGITUDE";
	case V_LEVEL:   return "LEVEL";
	default:        return "HELP";
	}
}

#define ROWS 7u

static void say_state(int r)                 /* what is wrong, or that it listens */
{
	uint32_t pc = s_total > 24000u * 5u ? s_missing * 100u / s_total : 0;
	char *o;

	if (s_why) {
		put(L(r), s_why);
		ink(r, COLOR_WARN);
	} else if (s_bt_link) {
		put(L(r), "TURN BLUETOOTH OFF");
		ink(r, COLOR_WARN);
	} else if (s_swing < SWING_MIN) {
		put(L(r), "NO AUDIO INSIDE");
		ink(r, COLOR_WARN);
	} else if (pc >= 3u) {
		o = put_n(put(L(r), "AUDIO LOST: "), pc);
		put(o, "%");
		ink(r, COLOR_WARN);
	} else {
		o = put_freq(put(L(r), s_active ? "BUSY " : "RX   "), s_set.freq);
		put(put(o, " "), MODE_NAME[s_set.mode]);
		ink(r, s_active ? COLOR_RX : COLOR_DIM);
	}
}

static void draw_list(void)
{
	int sel = marked();
	char b[12], *o;

	if (s_list->n) {
		o = put_n(L(-1), (uint32_t)sel + 1u);
		put_n(put(o, "/"), s_list->n);
	}
	if (sel < s_top)
		s_top = (uint8_t)sel;
	if (sel >= s_top + (int)ROWS)
		s_top = (uint8_t)(sel - (int)ROWS + 1);
	for (unsigned r = 0; r < ROWS && s_top + r < s_list->n; r++) {
		const Station *s = &s_list->s[s_top + r];
		unsigned way;

		o = put(L(r), (int)(s_top + r) == sel ? ">" : " ");
		o = put_col(o, s->p.call, 9);
		if (s->p.has_pos && s_set.has_pos)
			put_km(b, pk_distance(s_set.lat, s_set.lon, s->p.lat, s->p.lon, &way));
		else
			put(b, "--");
		o = put_right(o, b, 6);
		put_age(b, s->ms);
		put_right(o, b, 4);
		ink((int)r, (int)(s_top + r) == sel ? COLOR_RX : COLOR_TEXT);
	}
	if (!s_list->n) {
		put(L(2), "NO STATION YET");
		put(L(4), "WAITING FOR PACKETS");
		ink(4, COLOR_DIM);
	} else if (!s_set.has_pos) {
		put(L(7), "POSITION: KEYS 0 3");
		ink(7, COLOR_WARN);
	}
	say_state(8);
	put(L(9), "MENU OPEN    0 SETUP");
	ink(9, COLOR_DIM);
}

static void draw_station(void)
{
	const Station *s = &s_list->s[marked()];
	const Packet *p = &s->p;
	const char *name;
	unsigned way, r = 0, at, n;
	char *o;

	if (!s_list->n)
		return;
	put_age(L(-1), s->ms);
	if (p->kind == PK_OBJECT)
		put(L(r), "OBJECT");
	else if (!p->has_pos)
		put(L(r), "NO POSITION");
	else if ((name = pk_symbol(p->table, p->code)))
		put(L(r), name);
	else {
		o = put(L(r), "SYMBOL ");
		*o++ = p->table;
		*o++ = p->code;
		*o = 0;
	}
	ink((int)r++, COLOR_ACCENT);
	if (p->has_pos && s_set.has_pos) {
		o = put_km(L(r), pk_distance(s_set.lat, s_set.lon, p->lat, p->lon, &way));
		put(put(o, "  "), PK_WAYS[way]);
		r++;
	}
	if (p->has_pos) {
		o = put_degrees(L(r), p->lat, false);
		put_degrees(put(o, " "), p->lon, true);
		ink((int)r++, COLOR_DIM);
	}
	if (p->has_move && p->speed) {
		o = put(put_n(L(r), p->speed), "KM/H TO ");
		put(o, PK_WAYS[(p->course * 2u + 45u) / 90u % 8u]);
		r++;
	}
	if (p->has_alt) {
		o = put(L(r), "ALTITUDE ");
		if (p->alt < 0)
			*o++ = '-';
		put(put_n(o, (uint32_t)(p->alt < 0 ? -p->alt : p->alt)), "M");
		r++;
	}
	if (p->via[0]) {
		put(put(L(r), p->kind == PK_OBJECT ? "FROM " : p->inet ? "IGATE " : "VIA "), p->via);
		ink((int)r++, COLOR_DIM);
	}
	for (at = 0; p->text[at] && r < 9u; r++) {   /* 20 a row, broken at a space if there is one in its second half */
		for (n = 0; n < 20u && p->text[at + n]; n++)
			;
		if (p->text[at + n] && p->text[at + n] != ' ') {
			unsigned k = n;

			while (k > 10u && p->text[at + k - 1u] != ' ')
				k--;
			if (k > 10u)
				n = k;
		}
		memcpy(L(r), &p->text[at], n);
		L(r)[n] = 0;
		at += n;
		while (p->text[at] == ' ')
			at++;
	}
	put(L(9), "UP/DOWN    EXIT BACK");
	ink(9, COLOR_DIM);
}

static void draw_setup(void)
{
	char *o;

	for (unsigned r = 0; r < 4u; r++) {
		o = put(L(r * 2), r == s_sel_row ? ">" : " ");
		o = put(put_n(o, r + 1u), " ");
		switch (r) {
		case 0: put(put(o, "RX MODE  "), MODE_NAME[s_set.mode]); break;
		case 1: put_freq(put(o, "FREQ  "), s_set.freq); break;
		case 2:
			put(o, s_set.has_pos ? "MY POSITION" : "MY POSITION: NONE");
			if (s_set.has_pos) {
				o = put_degrees(put(L(5), " "), s_set.lat, false);
				put_degrees(put(o, " "), s_set.lon, true);
				ink(5, COLOR_DIM);
			}
			break;
		default: put(o, "LEVEL, COUNTERS");
		}
		ink((int)r * 2, r == s_sel_row ? COLOR_RX : COLOR_TEXT);
	}
	put(put(L(8), "APRS NG "), APP_VERSION);
	ink(8, COLOR_DIM);
	put(L(9), "MENU OPEN  EXIT BACK");
	ink(9, COLOR_DIM);
}

static void draw_mode(void)
{
	static const char *const SAYS[MODES][2] = {
		{ "THE RADIO'S FILTERS", "NO MENDING" }, { "THE RADIO'S FILTERS", "MENDS PACKETS" },
		{ "FILTERS OFF", "NO MENDING" }, { "FILTERS OFF", "MENDS PACKETS" } };

	for (unsigned i = 0; i < MODES; i++) {
		char *o = put(L(i), i == s_sel_row ? ">" : " ");

		o = put(put_n(o, i + 1u), " ");
		o = put(o, MODE_NAME[i]);
		if (i == s_set.mode)
			put(o, " (NOW)");
		ink((int)i, i == s_sel_row ? COLOR_RX : COLOR_TEXT);
	}
	put(L(5), SAYS[s_sel_row][0]);
	put(L(6), SAYS[s_sel_row][1]);
	ink(5, COLOR_INFO);
	ink(6, COLOR_INFO);
	put(L(9), "MENU USE   EXIT BACK");
	ink(9, COLOR_DIM);
}

static void draw_typing(void)
{
	unsigned whole = s_view == V_LAT ? 2u : 3u, all = s_view == V_FREQ ? 6u : whole + 4u;
	char *o = L(2);

	for (unsigned i = 0; i < all; i++) {
		if (i == whole)
			*o++ = '.';
		*o++ = i < s_typed ? s_type[i] : '_';
	}
	*o = 0;
	if (s_view == V_FREQ)
		put(o, " MHZ");
	else
		put(o, s_view == V_LAT ? (s_neg ? " SOUTH" : " NORTH") : (s_neg ? " WEST" : " EAST"));
	ink(2, COLOR_ACCENT);
	if (s_bad) {
		put(L(4), s_view == V_FREQ ? "ONLY 130 TO 174" : s_view == V_LAT ? "0 TO 90 DEGREES" : "0 TO 180 DEGREES");
		ink(4, COLOR_WARN);
	} else
		put(L(4), s_view == V_FREQ ? "TYPE 6 DIGITS" : "DECIMAL DEGREES");
	if (s_view != V_FREQ)
		put(L(6), s_view == V_LAT ? "UP/DOWN NORTH/SOUTH" : "UP/DOWN EAST/WEST");
	put(L(7), "* DELETES");
	put(L(9), "MENU OK    EXIT BACK");
	ink(9, COLOR_DIM);
}

static void draw_level(void)
{
	char b[12], *o;
	uint32_t t = s_total ? (uint32_t)((uint64_t)s_missing * 1000u / s_total) : 0;

	o = put_n(put(L(0), "LEVEL "), s_level);
	o = put_n(put(o, " LOST "), t / 10u);
	*o++ = '.';
	*o++ = (char)('0' + t % 10u);
	put(o, "%");
	if (t >= 30u)
		ink(0, COLOR_WARN);
	o = put(L(1), "SIGNAL ");
	if (s_dbm) {
		if (s_dbm < 0)
			*o++ = '-';
		put(put_n(o, (uint32_t)(s_dbm < 0 ? -s_dbm : s_dbm)), "DBM");
	} else
		put(o, "--");
	put(L(2), "MODE  HEARD OK % FIX");
	ink(2, COLOR_DIM);
	for (unsigned i = 0; i < MODES; i++) {
		unsigned pc = s_heard[i] ? s_ok[i] * 100u / s_heard[i] : 0;

		o = put(L(3 + i), i == s_set.mode ? ">" : " ");
		o = put_col(o, MODE_NAME[i], 5);
		put_n(b, s_heard[i] > 999u ? 999u : s_heard[i]);
		o = put_right(o, b, 3);
		put_n(b, s_ok[i] > 999u ? 999u : s_ok[i]);
		o = put_right(o, b, 4);
		put_n(b, pc > 100u ? 100u : pc);
		o = put_right(o, b, 4);
		put_n(b, s_fix[i] > 99u ? 99u : s_fix[i]);
		put_right(o, b, 3);
		ink(3 + (int)i, i == s_set.mode ? COLOR_RX : COLOR_TEXT);
	}
	o = put_n(put(L(7), "BAD "), s_err);
	o = put(o, "  AUDIO ");
	if (s_swing == SWING_NEW)
		put(o, "--");
	else
		put_n(o, s_swing);
	if (s_swing < SWING_MIN)
		ink(7, COLOR_WARN);
	say_state(8);
	put(L(9), "1-4 MODE  * CLEAR");
	ink(9, COLOR_DIM);
}

static void draw_help(void)
{
	static const char *const T[] = { "UP/DOWN  PICK", "MENU     OPEN", "0        SETUP", "7        LEVEL",
		"EXIT     CLOSE", "", "THE SPEAKER IS OFF", "WHILE IT LISTENS.", "", "EXIT BACK" };

	for (unsigned r = 0; r < sizeof T / sizeof T[0]; r++)
		put(L(r), T[r]);
	ink(9, COLOR_DIM);
}

static void compose(void)
{
	for (unsigned r = 0; r < 11u; r++) {
		s_w->line[r][0] = 0;
		s_w->color[r] = COLOR_TEXT;
	}
	switch (s_view) {
	case V_LIST:    draw_list(); break;
	case V_STATION: draw_station(); break;
	case V_SETUP:   draw_setup(); break;
	case V_MODE:    draw_mode(); break;
	case V_FREQ:
	case V_LAT:
	case V_LON:     draw_typing(); break;
	case V_LEVEL:   draw_level(); break;
	default:        draw_help();
	}
}

/* A drawn row takes time, so at most two a tick, and none while a packet comes in unless a key asks for it. */
static void draw(bool full)
{
	uint32_t now = gAppsUptimeMs;
	unsigned left = 2;

	if (full || s_full) {
		compose();
		Clear(title(), s_w->line[0]);
		memcpy(s_w->shown[0], s_w->line[0], sizeof s_w->shown[0]);
		for (unsigned r = 1; r < 11u; r++) {
			s_w->shown[r][0] = 0;
			s_w->shown_color[r] = COLOR_BG;
		}
		s_full = false;
		s_dirty = true;
		s_draw_ms = now;
	} else if (s_dirty || now - s_draw_ms >= 1000u) {
		compose();
		s_dirty = false;
		s_draw_ms = now;
	}
	if (s_active && now - s_active_ms < 100u && now - s_key_ms > 1000u)
		return;
	if (!same(s_w->shown[0], s_w->line[0])) {
		memcpy(s_w->shown[0], s_w->line[0], sizeof s_w->shown[0]);
		UI_TitleBar(title(), s_w->line[0]);
		left--;
	}
	for (unsigned r = 1; r < 11u && left; r++) {
		if (same(s_w->shown[r], s_w->line[r]) && (!s_w->line[r][0] || s_w->shown_color[r] == s_w->color[r]))
			continue;
		memcpy(s_w->shown[r], s_w->line[r], sizeof s_w->shown[r]);
		s_w->shown_color[r] = s_w->color[r];
		Print((int)r - 1, s_w->line[r], s_w->color[r]);
		left--;
	}
}

/* ------------------------------------------------------------------------------------------------ keys */
static void go(uint8_t view)
{
	s_view = view;
	s_typed = 0;
	s_bad = false;
	s_full = true;
}

static void set_mode(unsigned m)
{
	if (m >= MODES || m == s_set.mode)
		return;
	s_set.mode = (uint8_t)m;
	s_active = false;                        /* what comes from here on counts for the new one */
	for (unsigned i = 0; i < AF_SL; i++)
		hd_init(&s_w->hd[i]);
	filters();
	changed();
}

static void typing_key(KEY_Code_t k, int d)
{
	unsigned all = s_view == V_LON ? 7u : 6u;
	uint32_t v = 0;
	int32_t p;

	s_dirty = true;
	if (d >= 0) {
		if (s_typed < all)
			s_type[s_typed++] = (char)('0' + d);
		s_bad = false;
	} else if (k == KEY_STAR) {
		if (s_typed)
			s_typed--;
		s_bad = false;
	} else if ((k == KEY_ACT_UP || k == KEY_ACT_DOWN) && s_view != V_FREQ)
		s_neg = !s_neg;
	else if (k == KEY_ACT_EXIT)
		go(V_SETUP);
	else if (k == KEY_ACT_MENU) {
		if (s_typed < (s_view == V_FREQ ? 6u : s_view == V_LAT ? 2u : 3u)) {
			s_bad = true;
			return;
		}
		for (unsigned i = 0; i < all; i++)       /* decimals not typed are 0 */
			v = v * 10u + (i < s_typed ? (uint32_t)(s_type[i] - '0') : 0u);
		if (s_view == V_FREQ) {
			if (v < 130000u || v > 174000u) {
				s_bad = true;
				return;
			}
			s_set.freq = v * 100u;
			changed();
			listen_start();
			go(V_SETUP);
			return;
		}
		if (v > (s_view == V_LAT ? 900000u : 1800000u)) {
			s_bad = true;
			return;
		}
		p = (int32_t)((v * 6u + 5u) / 10u);      /* 1/10000 degrees to 1/100 minutes */
		if (s_neg)
			p = -p;
		if (s_view == V_LAT) {
			s_new_lat = p;
			go(V_LON);
			s_neg = !s_set.has_pos || s_set.lon < 0;
		} else {
			s_set.lat = s_new_lat;
			s_set.lon = p;
			s_set.has_pos = 1;
			changed();
			go(V_SETUP);
		}
	}
}

static void open_row(unsigned r)
{
	s_sel_row = (uint8_t)r;
	if (r == 0u) {
		go(V_MODE);
		s_sel_row = s_set.mode;
	} else if (r == 1u)
		go(V_FREQ);
	else if (r == 2u) {
		go(V_LAT);
		s_neg = !s_set.has_pos || s_set.lat < 0;
	} else
		go(V_LEVEL);
}

static uint8_t s_level_from;

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k), i;

	if (!s_w)
		return APPS_EXIT;
	if (KEY_IS_LONG(k))
		return APPS_STAY;
	s_key_ms = gAppsUptimeMs;
	s_dirty = true;
	switch (s_view) {
	case V_LIST:
		if (k == KEY_ACT_EXIT)
			return APPS_EXIT;
		i = marked();
		if (k == KEY_ACT_UP)
			mark(i ? i - 1 : (int)s_list->n - 1);
		else if (k == KEY_ACT_DOWN)
			mark(i + 1 < (int)s_list->n ? i + 1 : 0);
		else if (k == KEY_ACT_MENU && s_list->n) {
			mark(i);
			go(V_STATION);
		} else if (d == 0) {
			s_sel_row = 0;
			go(V_SETUP);
		} else if (d == 7) {
			s_level_from = V_LIST;
			go(V_LEVEL);
		} else if (k == KEY_ACT_AB)
			go(V_HELP);
		break;
	case V_STATION:
		i = marked();
		if (k == KEY_ACT_EXIT || !s_list->n)
			go(V_LIST);
		else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
			mark(k == KEY_ACT_UP ? (i ? i - 1 : (int)s_list->n - 1) : (i + 1 < (int)s_list->n ? i + 1 : 0));
			s_full = true;
		}
		break;
	case V_SETUP:
		if (k == KEY_ACT_EXIT)
			go(V_LIST);
		else if (k == KEY_ACT_UP)
			s_sel_row = (uint8_t)((s_sel_row + 3u) % 4u);
		else if (k == KEY_ACT_DOWN)
			s_sel_row = (uint8_t)((s_sel_row + 1u) % 4u);
		else if (k == KEY_ACT_MENU || (d >= 1 && d <= 4)) {
			s_level_from = V_SETUP;
			open_row(d > 0 ? (unsigned)d - 1u : s_sel_row);
		}
		break;
	case V_MODE:
		if (k == KEY_ACT_UP)
			s_sel_row = (uint8_t)((s_sel_row + 3u) % 4u);
		else if (k == KEY_ACT_DOWN)
			s_sel_row = (uint8_t)((s_sel_row + 1u) % 4u);
		else if (d >= 1 && d <= 4)
			s_sel_row = (uint8_t)(d - 1);
		else if (k == KEY_ACT_MENU || k == KEY_ACT_EXIT) {
			if (k == KEY_ACT_MENU)
				set_mode(s_sel_row);
			s_sel_row = 0;
			go(V_SETUP);
		}
		break;
	case V_FREQ:
	case V_LAT:
	case V_LON:
		typing_key(k, d);
		break;
	case V_LEVEL:
		if (k == KEY_ACT_EXIT) {
			go(s_level_from);
			s_sel_row = 3;
		} else if (d >= 1 && d <= 4)
			set_mode((unsigned)d - 1u);
		else if (k == KEY_STAR) {
			memset(s_heard, 0, sizeof s_heard);
			memset(s_ok, 0, sizeof s_ok);
			memset(s_fix, 0, sizeof s_fix);
			s_err = 0;
			s_total = s_missing = 0;
		}
		break;
	default:
		if (k == KEY_ACT_EXIT || k == KEY_ACT_AB)
			go(V_LIST);
	}
	return APPS_STAY;
}

/* ------------------------------------------------------------------------------------------------ in and out */
static void enter(void)
{
	uint32_t len = 0;
	uint8_t *ram = SCRATCH_Get(&len);

	bt_quiet();                              /* before malloc: a heap of Bluetooth's goes with it */
	s_w = (Work *)malloc(sizeof *s_w);
	if (!s_w)
		return;
	memset(s_w, 0, sizeof *s_w);
	s_list = (List *)(void *)ram;
	if (s_list->key != LIST_KEY || s_list->n > STATIONS || s_list->sum != list_sum()) {
		memset(s_list, 0, sizeof *s_list);
		s_list->key = LIST_KEY;
		s_list->sum = list_sum();
	}
	load();
	s_full = true;
	s_key_ms = s_draw_ms = gAppsUptimeMs;
	RADIO_ProbeBegin();
	s_keep2b = BK4819_ReadRegister(0x2Bu);
	listen_start();
}

static void leave(void)
{
	if (!s_w)
		return;
	listen_stop();
	save(true);
	BK4819_WriteRegister(0x2Bu, s_keep2b);
	RADIO_ProbeEnd();
	free(s_w);
	s_w = 0;
}

static AppsResult_t tick(bool full)
{
	if (!s_w) {
		if (full) {
			Clear("APRS NG", "");
			Print(3, "NOT ENOUGH MEMORY", COLOR_WARN);
			Print(9, "EXIT BACK", COLOR_DIM);
		}
		return APPS_STAY;
	}
	receive();
	if (s_on)
		filters();
	save(false);
	draw(full);
	return APPS_STAY;
}

USER_APP_RX("APRS NG", enter, key, tick, leave,
	"UP/DN  PICK\n"
	"MENU  OPEN\n"
	"0  SETUP\n"
	"7  LEVEL\n"
	"A/B  HELP\n"
	"EXIT  CLOSE");
