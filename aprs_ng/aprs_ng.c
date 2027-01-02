/* APRS NG: APRS on the radio alone, for the Baofeng UV-5R Mini with Open UV-5R Mini 1.0.29 or newer. By PP5PK.
 *
 * It receives, lists stations and messages, alerts, answers with ACKs, and sends messages and beacons. The receiver's audio comes from inside the radio (no wire to solder). The capture interrupt only puts it in a
 * ring; the tones are decoded in the app's tick (afsk_rx.c, ng_hdlc.c), and ng_packet.c says what a packet means, ng_alert.c which
 * ones to tell about, ng_send.c makes the frames that go out. */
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
#include "ui/textentry.h"
#include "afsk_rx.h"
#include "ng_alert.h"
#include "ng_hdlc.h"
#include "ng_packet.h"
#include "ng_send.h"
#include "ng_symbol.h"
#include "ng_text.h"
#include "ng_phone.h"
#include "app/menu.h"
#include "radio/tones.h"
#include "store/calib.h"

#define APP_VERSION "1.21"
/* Systems from 1.0.29 on. Not with APP_SYSTEM: the Apps page reads only numbers there, and refuses the app on a 1.0.29a. This
 * name came with 1.0.29. */
#define APP_NEEDS   "SYS_FEATURE_RX_AUDIO"
#define APP_WARN    "Transmits by itself, open or as a mode: ACKs for the messages to you and, if you turn it on, beacons."
#define APP_MODES   "APRS"               /* its name in MODULATION and on the main screen; menu_row looks for MODE_TEXT */
#define MODE_TEXT   "APRS"
#define APP_BT      1                    /* so that the system leaves Bluetooth alone while the app is open: see bt_quiet() */

extern uint8_t gMonBt;                   /* BLUETOOTH in the radio's menu */

/* ------------------------------------------------------------------------------------------------ what is kept */
#define STATIONS  24u
#define MESSAGES  16u
#define CALLS     20u
#define SAVE_KEY  0x474E3035u            /* "50NG": the layout of Saved */
#define SAVE_11   0x474E3034u            /* 1.0 to 1.13: Saved without at */
#define KEPT_KEY  0x4B4E3042u

enum { MODE_FIX = 1, MODE_FLAT = 2, MODES = 4 };   /* STD, STD+, FLAT, FLAT+ */
static const char MODE_NAME[MODES][6] = { "STD", "STD+", "FLAT", "FLAT+" };

typedef struct {
	uint32_t freq;
	int32_t  lat, lon;
	uint8_t  has_pos, mode;
	uint8_t  rule;                       /* BEACON ALERT: AL_ALL ... */
	uint8_t  new_after;                  /* hours */
	uint16_t moved_by;                   /* 100 m */
	uint8_t  own, line;                  /* OWN BEACON; BEACON VIEW: only a line */
	uint8_t  bcn_time, msg_time;         /* which of BCN_S and MSG_S, with TIME_10 */
	uint8_t  calls, msgs;                /* how many there are of each */
	char     call[PK_CALL];              /* "" not set */
} Settings;
#define EVERY_MAX 180u                   /* minutes */
#define BCN_N 8u
#define MSG_N 6u
#define TIME_10 0x80u                    /* set with both, since 0.10 */
static const uint8_t BCN_S[BCN_N] = { 2, 3, 5, 7, 10, 15, 20, 30 }, MSG_S[MSG_N] = { 5, 10, 15, 30, 60, 0 };   /* 0: until a key */

#define TEXT_LEN  60u                    /* of a message typed here; APRS takes 67 */
#define BEACON_LEN 43u                   /* of the text with a position: the APRS limit */
#define REPLIES   6u
#define REPLY_LEN 17u

/* M_OLD: from before the radio was turned on, ms says nothing. M_OUT: sent by us, and M_ACKED, M_LOST or M_REJ how that ended */
enum { M_READ = 1, M_SHOWN = 2, M_OLD = 4, M_OUT = 8, M_ACKED = 16, M_LOST = 32, M_REJ = 64, M_ENDED = 112, M_BLN = 128 };   /* M_BLN: a bulletin, no is which */
typedef struct {
	uint32_t ms;
	char     call[PK_CALL], no[6], text[68];   /* who sent it, or who it is for */
	uint8_t  flags;
	uint8_t  tries;                      /* sent so many times */
	uint16_t sent_s;                     /* the last time, in seconds */
} Msg;
_Static_assert(sizeof(Msg) == 92u, "as 0.5 saved it");

typedef struct {                         /* what the flash keeps */
	Settings set;
	CallItem calls[CALLS];
	Msg      msgs[MESSAGES];             /* the newest first */
	struct {
		uint16_t no;                 /* of the last message sent */
		uint16_t delay;              /* TX DELAY, ms */
		uint8_t  symbol, path, spare, retry, low, table;   /* symbol: its code. table: / or \, or an overlay */
		char     text[BEACON_LEN + 1u];
		char     reply[REPLIES][REPLY_LEN + 1u];
	} tx;
	struct {
		uint32_t every;              /* BEACON: minutes; 0: only by key 1 */
		char     path[SN_PATH];      /* the one typed */
		uint8_t  no_bln, phone, miles, spare;   /* phone: a PH_ value; miles: and MPH and feet */
	} more;
	uint32_t at[MESSAGES];               /* when each message came or was written, by clock(); 0: not known */
} Saved;
_Static_assert(offsetof(Saved, more) == 1892u, "as 0.6 to 0.10 saved it");
_Static_assert(sizeof(Saved) <= 4076u, "one record of the system's store");

#define TIMES 15u                        /* three columns of five */
typedef struct {
	uint32_t ms;                         /* gAppsUptimeMs when it was last heard */
	uint32_t bcn_ms;                     /* and when with a beacon, if had_bcn */
	int32_t  ref_lat, ref_lon;           /* where it was at its last alert, if has_ref: MOVED BY counts from there */
	uint8_t  had_bcn, has_ref;
	uint32_t at[TIMES];                  /* gAppsUptimeMs of its last beacons, the newest first; 0: none */
	Packet   p;
} Station;

/* In the scratch RAM, which outlives the app: the system clears an app's own RAM each time one opens. What is not in the
 * flash yet is safe here too when the app closes. */
typedef struct {
	uint32_t key, stamp;                 /* stamp: gAppsUptimeMs then; later than now means that the radio started again */
	uint16_t sum, n;
	uint32_t unsaved;
	uint32_t saving;                     /* the mode ended by itself to be started again and save */
	uint32_t mode_ms, mode_freq;         /* when it last stopped as a mode of the main screen, 0: never; and where it was */
	uint32_t bcn_ms, bcn_sent;           /* when the last beacon went, if one did */
	struct { uint32_t is, ms; } gone[MESSAGES]; /* messages deleted here: what they were and when they came */
	uint32_t gone_at;
	uint32_t pos_ms;                     /* when the phone gave the position; 0: typed */
	uint32_t zero;                       /* the clock: what it was when gAppsUptimeMs was 0; 0: not set */
	Saved    v;
	Station  s[STATIONS];                /* the newest first */
} Kept;
_Static_assert(sizeof(Kept) <= 0x3000u, "what is kept and the scratch RAM");

/* ------------------------------------------------------------------------------------------------ while it is open */
#define BLOCKS 128u                      /* of 32 samples: 170 ms, for a tick that comes late */

typedef struct {
	int16_t  ring[BLOCKS][WIRE_BLOCK];
	uint8_t  lost[BLOCKS];               /* samples the system made up, in each */
	Afrx     af;
	Hdlc     hd[AF_SL];
	char     line[11][22], shown[11][22];
	uint16_t color[11], shown_color[11];
	TextEntry_t te;
	char     ty[TEXT_LEN + 8u];          /* the text typed */
	char     to[PK_CALL];                /* who the message typed is for */
	struct { char call[PK_CALL], no[6]; } ack[4];
	struct { char call[PK_CALL], no[6]; uint32_t ms; } acked[4];
	Packet   al;                         /* the beacon of the alert */
	char     note[22];                   /* a line for some seconds over the last one of a list */
	struct {
		char     t[22];
		uint16_t color;
		uint8_t  s;                  /* SAY_NOTICE or SAY_NEWS */
	} say[6];                            /* as a mode: what the main screen's last line shows, one after the other */
} Work;

enum { V_LIST, V_STATION, V_MSGS, V_MSG, V_SETUP, V_MODE, V_FREQ, V_TIME, V_LAT, V_LON, V_HOURS, V_KM, V_EVERY, V_CALL, V_GRID, V_ADD, V_OVER, V_TO,
	V_TEXT, V_BTEXT, V_PTEXT, V_RTEXT, V_CALLS, V_REPLY, V_REPLIES, V_LEVEL, V_HELP, V_SYMBOL, V_PATH, V_BT, V_BYE };
enum { PH_KEY, PH_OPENING, PH_BEACONS, PHONES };   /* when the phone is asked for the position, besides with key 5 */
enum { P_NONE, P_WIDE1, P_WIDE12, P_TYPED, PATHS };
#define BYE_MS 10000u                    /* then what is marked happens */
enum { NO_ALERT, A_BEACON, A_OWN, A_MSG };

static Work *s_w;
static Kept *s_list;
#define s_set (s_list->v.set)
#define s_tx (s_list->v.tx)
#define s_more (s_list->v.more)
static volatile uint32_t s_in, s_over;   /* blocks put in; blocks that found no room */
static volatile uint32_t s_out;
static int16_t  s_last_x;
static uint32_t s_filled_was;            /* the interrupt's */
static uint32_t s_over_was;
static bool     s_on;                    /* capturing */
static const char *s_why;                /* it does not receive because */
static bool     s_bt_link;               /* somebody was connected when it opened */
static uint8_t  s_view, s_sel_row;
static char     s_sel[PK_CALL];          /* the station marked: it stays marked when the list moves */
static bool     s_full, s_dirty;
#define s_save (s_list->unsaved)
static uint8_t  s_alert, s_al_why;       /* what is over the screen now, and for a beacon what al_decide said */
static uint32_t s_al_ms, s_note_ms;      /* since when */
static uint8_t  s_al_msg;                /* which message */
static uint8_t  s_bye_from;              /* the list where EXIT was pressed */
static uint32_t s_bye_ms;
static uint8_t  s_page, s_msg, s_call, s_call_top;
static bool     s_chat;                  /* key * on an open message: all of that station together; on an open station: its times */
static uint8_t  s_talk_top;              /* the oldest message that the conversation shows now */
static bool     s_note;
static bool     s_mode;                  /* no screen of its own: a mode of the main screen */
static uint8_t  s_sym;                   /* the symbol marked in the list, and the overlay for it, 0: none */
static char     s_overlay;
static int      s_mod_id, s_mod_ng;      /* MODULATION in the radio's menu, -1 not found, and our place among its choices */
static int      s_mod_row;               /* MODULATION, also when our mode is not to be told */
static bool     s_held;                  /* the system waits with writing its settings */
static bool     s_go;                    /* key 6 twice: to the other side as it closes */
static bool     s_mod_two;               /* an older APRS app offers a mode of the same name */
static bool     s_mod_on, s_keep;        /* the selected side has our mode; it shall have it after closing */
static bool     s_leave_set;             /* set MODULATION so in leave() */
static bool     s_bt_off;                /* BLUETOOTH was turned off here: end its link in leave() */
static uint32_t s_mode_freq, s_start_ms, s_change_ms, s_regs_ms;
static uint8_t  s_silent;
static bool     s_told;
static uint32_t s_notice_ms;             /* the notices come once more some time after this; 0: they have, or need not */
static uint8_t  s_note_s;                /* how long the note over a list stays */
static bool     s_ph, s_ph_open;         /* it listens for the phone; do so as the app has just opened */
static uint8_t  s_ph_heard;              /* the last PH_ of ph_heard in this time */
static uint32_t s_ph_ms, s_ph_for, s_ph_last;   /* since when, for how long; when it ended */
static uint32_t s_del_ms;                /* key 8 or 9 once: once more deletes; 0: not */
static uint8_t  s_del_key, s_path;       /* s_path: the row marked in V_PATH */
static uint8_t  s_says;                  /* how many wait in say[], with the one that is on */
static bool     s_saying;                /* say[0] is on, since s_say_ms */
static uint32_t s_say_ms, s_quiet_ms;    /* nothing is said in the first SAY_WAIT ms after s_quiet_ms */
enum { SAY_NOTICE = 3, SAY_NEWS = 8 };   /* seconds; news is a station or a message, and is cut to 3 when others wait */
/* The system says DW PAUSED at once and would leave it for 8 s; that is the first of our notices, so it gets its 3 s from there.
 * SAVED covers it where the mode was just chosen, so it is said again when that has gone. */
static uint8_t  s_dw;                    /* 1: it is on and to be said again, 2: it is on, 0: not, or no longer */
static uint32_t s_dw_ms;
#define DW_AGAIN 1200u
#define DW_END   3200u
#define DW_TEXT  "DW PAUSED: " MODE_TEXT
#define SAY_WAIT 1500u                   /* a change on the radio is followed by its own SAVED, for a second */
static uint8_t  s_big, s_rule;           /* the row with letters of double size, and the one with a line above it; 0: none */
static uint8_t  s_help, s_help_from;     /* the page, and the view that comes back */
static uint8_t  s_write_from, s_reply;   /* the view where the writing began; the quick reply marked */
static uint8_t  s_acks, s_acked_at;
static bool     s_bcn_now;               /* key 1 */
static uint16_t s_floor, s_rnd;          /* the RSSI of the empty channel; for the random waits */
static uint32_t s_floor_ms, s_busy_ms, s_slot_ms;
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

__attribute__((noinline)) static void listen_stop(void)
{
	if (s_on) {
		WIRE_Stop();
		line_close();
	}
	s_on = false;
}

/* As a mode the radio stays the system's. Its squelch mutes the chip's output, and we need that open; the loudspeaker is kept
 * off by line_keep. A narrow channel would cut the tones. */
static void mode_regs(void)
{
	uint16_t r = BK4819_ReadRegister(0x47u);

	if ((r & 0x0F00u) != 0x0100u)            /* the output: FM */
		BK4819_WriteRegister(0x47u, (uint16_t)((r & ~0x0F00u) | 0x0100u));
	if (gAppsUptimeMs - s_regs_ms >= 250u) {
		s_regs_ms = gAppsUptimeMs;
		if (BK4819_ReadRegister(0x43u) != 0x3028u)
			BK4819_WriteRegister(0x43u, 0x3028u);   /* wide */
	}
}

static void listen_start(void)
{
	listen_stop();
	s_why = 0;
	s_lo = 32767;
	s_hi = -32768;
	s_swing_n = 0;
	s_swing = SWING_NEW;
	if (s_mode) {
		s_regs_ms = gAppsUptimeMs - 250u;
		mode_regs();
	} else {
		RADIO_ProbeListen(s_set.freq);       /* wide FM, no tone squelch, audio open */
		GPIO_Write(PIN_LED_RX, false);       /* it lit the green LED for as long as the app is open */
	}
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

static char *put(char *o, const char *t);
static bool can_beacon(void);
static uint32_t beacon_in(void);

/* ------------------------------------------------------------------------------------------------ the list */
static uint16_t list_sum(void)
{
	uint32_t a = 1, b = 0;
	const uint8_t *p = (const uint8_t *)&s_list->v;

	for (unsigned i = sizeof(Saved) + s_list->n * sizeof(Station); i; i--) {
		a = (a + *p++) & 0xFFu;
		b = (b + a) & 0xFFu;
	}
	return (uint16_t)(b << 8 | a);
}

__attribute__((noinline)) static void seal(void)
{
	s_list->stamp = gAppsUptimeMs;
	s_list->sum = list_sum();
}

__attribute__((noinline)) static void changed(void)
{
	s_save = 1;
	s_change_ms = gAppsUptimeMs;
	s_dirty = true;
	seal();
}

__attribute__((noinline)) static bool same(const char *a, const char *b)
{
	for (; *a == *b; a++, b++)
		if (!*a)
			return true;
	return false;
}

__attribute__((noinline)) static unsigned length(const char *t)
{
	unsigned n = 0;

	while (t[n])
		n++;
	return n;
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

static bool deleting(void) { return s_del_ms && gAppsUptimeMs - s_del_ms < 5000u; }
static bool going(void) { return deleting() && s_del_key == 6u; }   /* key 6 once */
static void drop_msg(unsigned at, bool keep_out);
static void go(uint8_t view);
static unsigned bcn_secs(void) { return BCN_S[s_set.bcn_time & ~TIME_10]; }
static unsigned msg_secs(void) { return MSG_S[s_set.msg_time & ~TIME_10]; }

static bool typing(void)
{
	uint8_t v = s_view == V_HELP ? s_help_from : s_view;

	return (v >= V_FREQ && v <= V_RTEXT) || v == V_BYE;
}
   /* alerts wait */

static void alert(uint8_t what)
{
	s_del_ms = 0;
	s_alert = what;
	s_al_ms = gAppsUptimeMs;
	s_full = true;
	APP_Notify();                            /* the screen on, the green LED three times */
}

static void alert_end(void)
{
	s_alert = NO_ALERT;
	s_full = true;
}

static void note(const char *t);
static void note_beacon(const Packet *p, unsigned why);

static bool one_and_the_same(const Packet *a, const Packet *b)   /* the same beacon, by another way */
{
	return a->kind == b->kind && a->speed == b->speed && a->course == b->course && same(a->text, b->text)
	       && (!a->has_pos || (a->lat == b->lat && a->lon == b->lon));
}

/* s: the station with this beacon already in it. before: how it was, 0 if it was not in the list. */
static void beacon(Station *s, const Station *before, const Packet *p)
{
	uint32_t now = gAppsUptimeMs;
	unsigned way, why;
	bool seen = before && before->had_bcn, fresh, moved, again;

	fresh = !seen || now - before->bcn_ms >= s_set.new_after * 3600000u;
	again = seen && now - before->bcn_ms < 30000u && one_and_the_same(p, &before->p);
	moved = s->p.has_pos && s->has_ref && pk_distance(s->ref_lat, s->ref_lon, s->p.lat, s->p.lon, &way) >= s_set.moved_by * 100u;
	s->had_bcn = 1;
	s->bcn_ms = now;
	if (!again && p->kind != PK_STATUS) {    /* a digipeater's copy is not one more */
		for (unsigned i = TIMES - 1u; i; i--)
			s->at[i] = s->at[i - 1u];
		s->at[0] = now;
	}
	if (s_set.call[0] && same(p->call, s_set.call)) {
		if (s_mode && s_set.own && !again) {
			char t[22];

			put(put(t, p->via[0] ? "HEARD VIA " : "HEARD DIRECTLY"), p->via);
			note(t);
		} else if (s_set.own && !again && s_alert != A_MSG && !typing()) {
			s_w->al = *p;
			alert(A_OWN);
		}
		return;
	}
	why = al_decide(s_set.rule, al_listed(s_list->v.calls, s_set.calls, p->call), fresh, moved, again);
	if (s->p.has_pos && (!s->has_ref || why != AL_QUIET)) {
		s->ref_lat = s->p.lat;
		s->ref_lon = s->p.lon;
		s->has_ref = 1;
	}
	if (why == AL_QUIET || s_alert == A_MSG || typing())
		return;
	if (s_set.line || s_mode)
		note_beacon(&s->p, why);
	else {
		s_w->al = s->p;
		s_al_why = (uint8_t)why;
		alert(A_BEACON);
	}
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
		s[0] = was;
		s[0].p = n;
	} else {
		memset(&s[0], 0, sizeof s[0]);
		s[0].p = *p;
	}
	s[0].ms = gAppsUptimeMs;
	if (p->kind != PK_MESSAGE && p->kind != PK_OTHER)
		beacon(&s[0], known ? &was : 0, p);
	seal();
	s_dirty = true;
}

/* ------------------------------------------------------------------------------------------------ messages */
static unsigned unread(void)
{
	unsigned n = 0;

	for (unsigned i = 0; i < s_set.msgs; i++)
		n += !(s_list->v.msgs[i].flags & M_READ);
	return n;
}

/* ---- the clock: seconds since 1970 in the local time zone. The radio has none: the phone or the user sets it, and it is lost when the radio
 * goes off. */
static uint32_t clock_at(uint32_t ms) { return s_list->zero ? s_list->zero + ms / 1000u : 0; }   /* 0: not set */

static void clock_set(uint32_t t)
{
	if (t < 1767225600u)                     /* 2026: the phone has none either */
		return;
	s_list->zero = t - gAppsUptimeMs / 1000u;
	for (unsigned i = 0; i < s_set.msgs; i++)
		if (!s_list->v.at[i] && !(s_list->v.msgs[i].flags & M_OLD))
			s_list->v.at[i] = clock_at(s_list->v.msgs[i].ms);   /* they came before it was set */
	seal();
}

static unsigned month_days(unsigned m, bool leap) { return m == 1u ? 28u + leap : 30u + ((m + 1u + (m + 1u) / 8u) & 1u); }   /* m: from 0 */

static unsigned day_month(uint32_t t, unsigned *month)   /* the day, from 1; the month, from 0 */
{
	uint32_t d = t / 86400u, y = 2u;             /* 1970 is the second after a leap year */

	for (; d >= 365u + !(y % 4u); y++)
		d -= 365u + !(y % 4u);
	for (*month = 0; d >= month_days(*month, !(y % 4u)); ++*month)
		d -= month_days(*month, !(y % 4u));
	return d + 1u;
}

static char *put_2(char *o, unsigned v)
{
	*o++ = (char)('0' + v / 10u % 10u);
	*o++ = (char)('0' + v % 10u);
	*o = 0;
	return o;
}

static char *put_date(char *o, uint32_t t)   /* 31DEC */
{
	unsigned m, d = day_month(t, &m);

	o = put_2(o, d);
	for (unsigned i = 0; i < 3u; i++)
		*o++ = "JANFEBMARAPRMAYJUNJULAUGSEPOCTNOVDEC"[m * 3u + i];
	*o = 0;
	return o;
}

static char *put_hour(char *o, uint32_t t)   /* 14:32 */
{
	o = put_2(o, t / 3600u % 24u);
	*o++ = ':';
	return put_2(o, t / 60u % 60u);
}

static void put_when(char *o, uint32_t t)   /* the time if it is of today, or the day */
{
	uint32_t now = clock_at(gAppsUptimeMs);

	if (now && t / 86400u == now / 86400u)
		put_hour(o, t);
	else
		put_date(o, t);
}

static bool of_talk(unsigned i)              /* a message to or from the station of the one that is open */
{
	const Msg *m = s_list->v.msgs;

	return i < s_set.msgs && !(m[i].flags & M_BLN) && same(m[i].call, m[s_msg].call);
}

static bool talk(void) { return s_chat && of_talk(s_msg); }   /* they are shown as a conversation */

static Msg *add_msg(const char *call, const char *text, const char *no, uint8_t flags)
{
	Msg *m = s_list->v.msgs;
	unsigned last;

	s_del_ms = 0;                            /* they move: key 8 has to be pressed twice again */
	if (s_set.msgs < MESSAGES)
		last = s_set.msgs++;
	else
		for (last = MESSAGES - 1u; last && (m[last].flags & (M_OUT | M_ENDED)) == M_OUT; last--)
			;                            /* the oldest makes room, but not one that still waits for its ACK */
	for (unsigned i = last; i; i--) {
		m[i] = m[i - 1u];
		s_list->v.at[i] = s_list->v.at[i - 1u];
	}
	s_list->v.at[0] = clock_at(gAppsUptimeMs);
	memset(&m[0], 0, sizeof m[0]);
	put(m[0].call, call);
	put(m[0].text, text);
	put(m[0].no, no);
	m[0].flags = flags;
	m[0].ms = gAppsUptimeMs;
	if (s_msg < last && (s_view == V_MSG || s_view == V_REPLY || s_view == V_HELP || s_msg))   /* the one marked stays marked */
		s_msg++;
	if (s_view == V_MSG && of_talk(0) && talk())
		s_msg = 0;                       /* an open conversation goes on to its new message */
	if (s_alert == A_MSG && s_al_msg < last)
		s_al_msg++;
	changed();
	return m;
}

/* Every copy gets an ACK, as the one before may have been lost; but not each repeater's echo of one copy. */
static void ack(const char *call, const char *no)
{
	uint32_t now = gAppsUptimeMs;

	if (!no[0] || s_acks >= sizeof s_w->ack / sizeof s_w->ack[0])
		return;
	for (unsigned i = 0; i < s_acks; i++)
		if (same(s_w->ack[i].call, call) && same(s_w->ack[i].no, no))
			return;
	for (unsigned i = 0; i < 4u; i++)
		if (s_w->acked[i].call[0] && same(s_w->acked[i].call, call) && same(s_w->acked[i].no, no) && now - s_w->acked[i].ms < 15000u)
			return;
	put(s_w->ack[s_acks].call, call);
	put(s_w->ack[s_acks].no, no);
	s_acks++;
}

static uint32_t what_is(const char *call, const char *no, const char *text)
{
	const char *part[3] = { call, no, text };
	uint32_t h = 2166136261u;                /* FNV-1a */

	for (unsigned i = 0; i < 3u; i++) {
		for (const char *c = part[i]; *c; c++)
			h = (h ^ (uint8_t)*c) * 16777619u;
		h = (h ^ 1u) * 16777619u;
	}
	return h;
}

static void message(const char *from, const PkMessage *t)
{
	const Msg *m = s_list->v.msgs;
	uint32_t now = gAppsUptimeMs;

	ack(from, t->no);
	/* The sender did not get our ACK and says it again. A text with no number may be meant twice: a shorter time for it. */
	for (unsigned i = 0; i < s_set.msgs; i++)
		if (!(m[i].flags & (M_OLD | M_OUT)) && same(m[i].call, from) && same(m[i].no, t->no) && same(m[i].text, t->text)
		    && now - m[i].ms < (t->no[0] ? 3600000u : 600000u))
			return;
	for (unsigned i = 0; i < MESSAGES; i++)  /* nor does one deleted here come back that way */
		if (s_list->gone[i].is == what_is(from, t->no, t->text) && now - s_list->gone[i].ms < (t->no[0] ? 3600000u : 600000u))
			return;
	(void)add_msg(from, t->text, t->no, 0);
	if (s_mode) {                            /* opened, the app shows it as it does with any other */
		char b[22];

		put(put(b, "MSG FROM "), from);
		note(b);
		APP_Notify();                        /* and the envelope in the top bar until then */
	}
}

/* A bulletin is for everybody, wants no ACK, and is repeated for hours: it gives no alert, and a new text takes the place of the
 * one before. */
#define BULLETINS 4u                     /* so that they leave room for the messages */

static void bulletin(const char *from, const char *to, const char *text)
{
	Msg *m = s_list->v.msgs;
	unsigned n = 0, last = 0;
	int old = -1;
	char no[6];

	memset(no, 0, sizeof no);
	for (unsigned i = 0; i < sizeof no - 1u && to[3u + i]; i++)
		no[i] = to[3u + i];                  /* BLN1: 1, BLN1WX: 1WX */
	for (unsigned i = 0; i < MESSAGES; i++)
		if (s_list->gone[i].is == what_is(from, no, text))
			return;
	for (unsigned i = 0; i < s_set.msgs; i++) {
		if (!(m[i].flags & M_BLN))
			continue;
		n++;
		last = i;
		if (same(m[i].call, from) && same(m[i].no, no))
			old = (int)i;
	}
	if (old >= 0 && same(m[old].text, text)) {
		m[old].ms = gAppsUptimeMs;           /* not worth a writing to the flash */
		m[old].flags &= (uint8_t)~M_OLD;
		seal();
		return;
	}
	if (old < 0 && n >= BULLETINS)
		old = (int)last;
	if (old >= 0) {
		if (s_msg == old && (s_view == V_MSG || s_view == V_REPLY))
			go(V_MSGS);
		drop_msg((unsigned)old, false);
	}
	(void)add_msg(from, text, no, M_BLN | M_SHOWN);
}

/* ack: ACK or REJ for the one with this number, which may have a } after it */
static void answered(const char *from, const char *no, bool ack)
{
	for (unsigned i = 0; i < s_set.msgs; i++) {
		Msg *m = &s_list->v.msgs[i];
		unsigned k = 0;
		char t[22];

		while (m->no[k] && m->no[k] == no[k])
			k++;
		if (!(m->flags & M_OUT) || m->flags & (M_ACKED | M_REJ) || !k || m->no[k] || (no[k] && no[k] != '}') || !same(m->call, from))
			continue;
		m->flags = (uint8_t)((m->flags & ~M_LOST) | (ack ? M_ACKED : M_REJ));
		put(put(t, from), ack ? ": ACKED" : ": REJECTED");
		note(t);
		changed();
		return;
	}
}

/* Those that were not shown yet, the oldest first, when there is nothing being typed and none on the screen. */
static void show_alerts(void)
{
	uint32_t on = gAppsUptimeMs - s_al_ms;
	Msg *m = s_list->v.msgs;

	if (s_del_ms && gAppsUptimeMs - s_del_ms >= 5000u) {
		s_del_ms = 0;
		s_dirty = true;
	}

	if (s_alert == A_MSG && msg_secs() && on >= msg_secs() * 1000u)
		alert_end();                         /* nobody closed it: it stays NEW */
	else if ((s_alert == A_BEACON || s_alert == A_OWN) && on >= bcn_secs() * 1000u)
		alert_end();
	if (s_note && gAppsUptimeMs - s_note_ms >= s_note_s * 1000u) {
		s_note = false;
		s_dirty = true;
	}
	if (s_alert == A_MSG || typing())
		return;
	for (unsigned i = s_set.msgs; i--; )
		if (!(m[i].flags & M_SHOWN)) {
			m[i].flags |= M_SHOWN;
			s_al_msg = (uint8_t)i;
			alert(A_MSG);
			changed();
			return;
		}
}

/* ------------------------------------------------------------------------------------------------ receiving */
static uint16_t sum16(const uint8_t *b, unsigned n) { return (uint16_t)(hd_fcs(b, n) + n); }

static void frame(const uint8_t *b, unsigned n, bool mended)
{
	uint16_t sum = sum16(b, n);
	uint32_t now = gAppsUptimeMs;
	Packet p;
	PkMessage m;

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
	if (pk_parse(b, n, &p, &m)) {
		heard(&p);
		if (p.kind == PK_MESSAGE && s_set.call[0] && same(p.to, s_set.call)) {
			if (m.reply)
				answered(p.call, m.no, m.reply == 1u);
			else
				message(p.call, &m);
		} else if (p.kind == PK_MESSAGE && !m.reply && !s_more.no_bln && p.to[0] == 'B' && p.to[1] == 'L' && p.to[2] == 'N' && p.to[3]
			   && m.text[0] && !same(p.call, s_set.call))
			bulletin(p.call, p.to, m.text);
	}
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

#ifdef __clang__                         /* small before quick, but for what stands above: it hears */
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)
#endif

/* ------------------------------------------------------------------------------------------------ settings */
static const StorageFeature_t *store(void) { return (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1u); }

static const char REPLY_FIRST[REPLIES][REPLY_LEN + 1u] = { "OK", "QSL", "73", "ON MY WAY", "WAIT", "CALL YOU LATER" };

static void tx_first(Saved *v)               /* as it is before anybody chose something */
{
	memset(&v->tx, 0, sizeof v->tx);
	memset(&v->more, 0, sizeof v->more);
	v->tx.delay = 300;
	v->tx.table = '/';
	v->tx.symbol = '[';
	v->tx.path = P_WIDE12;
	v->tx.retry = 3;
	memcpy(v->tx.reply, REPLY_FIRST, sizeof REPLY_FIRST);
}

static void load(void)
{
	const StorageFeature_t *st = store();
	Saved *v = &s_list->v;

	if (!st || st->load(SAVE_KEY, v, sizeof *v) != sizeof *v) {
		tx_first(v);
		if (!st || st->load(SAVE_11, v, offsetof(Saved, at)) != offsetof(Saved, at))
			v->set.freq = 0;
	}
	if (!st || v->set.freq < 13000000u || v->set.freq > 17400000u || v->set.calls > CALLS || v->set.msgs > MESSAGES) {
		memset(v, 0, sizeof *v);
		tx_first(v);
		v->set.freq = 14557000u;
		v->set.mode = MODE_FLAT | MODE_FIX;
		v->set.new_after = 12;
		v->set.moved_by = 5;
		v->set.bcn_time = 2 | TIME_10;       /* 5 s */
		v->set.msg_time = 5 | TIME_10;       /* HOLD */
	}
	v->set.mode %= MODES;
	v->set.rule %= AL_RULES;
	v->set.bcn_time = (uint8_t)((v->set.bcn_time & ~TIME_10) % BCN_N | TIME_10);
	v->set.msg_time = (uint8_t)((v->set.msg_time & ~TIME_10) % MSG_N | TIME_10);
	v->set.call[PK_CALL - 1u] = 0;
	v->tx.path %= PATHS;
	v->more.phone %= PHONES;
	v->more.miles &= 1u;
	v->more.path[SN_PATH - 1u] = 0;
	{
		char p[SN_PATH];

		if (!sn_path(p, v->more.path) || (v->tx.path == P_TYPED && !p[0]))
			v->tx.path = P_WIDE12;
	}
	v->more.every = v->more.every > EVERY_MAX ? 0 : v->more.every;
	v->tx.retry = v->tx.retry > 5u ? 3u : v->tx.retry;
	v->tx.delay = v->tx.delay < 100u || v->tx.delay > 1000u ? 300u : v->tx.delay;
	for (unsigned i = 0; i < v->set.msgs; i++) {
		v->msgs[i].flags |= M_OLD;
		if ((v->msgs[i].flags & (M_OUT | M_ENDED)) == M_OUT)
			v->msgs[i].flags |= M_LOST;      /* the radio went off before its ACK came */
	}
}

static void save(bool now)                  /* writing holds the radio up: not during a packet */
{
	const StorageFeature_t *st = store();

	if (!s_save || (!now && (s_active || gAppsUptimeMs - s_key_ms < 1000u || gAppsUptimeMs - s_save_ms < 1000u)))
		return;
	s_save_ms = gAppsUptimeMs;
	if (!st || st->save(SAVE_KEY, &s_list->v, sizeof(Saved)) == sizeof(Saved))
		s_save = 0;                          /* else again in a second: the system takes one in 5 s */
}

/* ------------------------------------------------------------------------------------------------ texts */
__attribute__((noinline)) static char *put(char *o, const char *t)
{
	while (*t)
		*o++ = *t++;
	*o = 0;
	return o;
}

__attribute__((noinline)) static char *put_n(char *o, uint32_t v)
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

static char *put_km(char *o, uint32_t m)     /* or miles */
{
	if (s_more.miles)
		m = (uint32_t)((uint64_t)m * 1000000u / 1609344u);   /* 1/1000 mile */
	if (m < 9995u) {                         /* 0.85KM: a position in APRS is good to 20 m or so */
		m = (m + 5u) / 10u;
		o = put(put_n(o, m / 100u), ".");
		o = put_2(o, m % 100u);
	} else
		o = put_n(o, (m + 500u) / 1000u);
	if (s_more.miles)
		return put(o, m < 9999500u ? "MI" : "M");
	return put(o, m < 9999500u ? "KM" : "K");   /* 6 characters at most */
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
#define COLS 21u                             /* letters in a row of the screen */
#define L(r) s_w->line[(r) + 1]              /* row 0 to 9 under the title; line[0] is the title's right end */

static void ink(int r, uint16_t c) { s_w->color[r + 1] = c; }

static void tell(unsigned r, const char *t, uint16_t c)
{
	put(L(r), t);
	ink((int)r, c);
}

static void foot(const char *keys) { tell(9, keys, COLOR_DIM); }

static char *pick(unsigned r, bool on)       /* a row to choose: the one marked has a > and is green */
{
	ink((int)r, on ? COLOR_RX : COLOR_TEXT);
	return put(L(r), on ? ">" : " ");
}

static void page(unsigned n, unsigned r)     /* one of text/pages.txt, from row r on */
{
	NgText t = { NG_PAGES, 0, { 0 } };

	while (n)
		n -= nt_next(&t) == '\f';
	while (nt_line(&t, L(r++)) == '\n')
		;
}

/* ---- the last line of the main screen: the system has one place for it, and the last to speak takes it */
static void say_drop(unsigned at)
{
	s_says--;
	for (unsigned i = at; i < s_says; i++)
		s_w->say[i] = s_w->say[i + 1u];
	if (!at)
		s_saying = false;
}

/* Notices go before news, which may stay longer. */
static void say(const char *t, uint16_t color, uint8_t secs)
{
	unsigned room = sizeof s_w->say / sizeof s_w->say[0], at, n = 0;

	for (unsigned i = 0; i < s_says; i++)
		if (same(s_w->say[i].t, t))
			return;
	if (s_says == room) {                    /* the oldest news makes room, but not what is on */
		for (at = s_saying; at < room && s_w->say[at].s != SAY_NEWS; at++)
			;
		if (at == room)
			return;
		say_drop(at);
	}
	for (at = s_says; secs == SAY_NOTICE && at > (unsigned)s_saying && s_w->say[at - 1u].s == SAY_NEWS; at--)
		s_w->say[at] = s_w->say[at - 1u];
	while (n < sizeof s_w->say[0].t - 1u && t[n]) {
		s_w->say[at].t[n] = t[n];
		n++;
	}
	s_w->say[at].t[n] = 0;
	s_w->say[at].color = color;
	s_w->say[at].s = secs;
	s_says++;
}

static void say_tick(void)
{
	uint32_t now = gAppsUptimeMs;

	if (s_dw) {
		if (s_dw == 1u && now - s_dw_ms >= DW_AGAIN) {
			APP_ModeSay(DW_TEXT, COLOR_WARN);
			s_dw = 2;
		}
		if (now - s_dw_ms < DW_END)
			return;                      /* the others wait for its end */
		s_dw = 0;
		if (!s_says)
			APP_ModeSay("", COLOR_DIM);
	}
	if (s_saying && now - s_say_ms >= (s_says > 1u ? (unsigned)SAY_NOTICE : s_w->say[0].s) * 1000u) {
		if (s_says == 1u && s_w->say[0].s == SAY_NOTICE)
			APP_ModeSay("", COLOR_DIM);  /* the system would leave it for 8 s */
		say_drop(0);
	}
	if (!s_saying && s_says && now - s_quiet_ms >= SAY_WAIT) {
		APP_ModeSay(s_w->say[0].t, s_w->say[0].color);
		s_saying = true;
		s_say_ms = now;
	}
}

__attribute__((noinline)) static void note(const char *t)              /* the first COLS characters */
{
	unsigned n = 0;

	if (s_mode) {
		say(t, COLOR_INFO, SAY_NEWS);
		return;
	}
	while (n < COLS && t[n])
		n++;
	s_del_ms = 0;                            /* where it asks for the second press stands something else now */
	memcpy(s_w->note, t, n);
	s_w->note[n] = 0;
	s_note = true;
	s_note_s = 5;
	s_note_ms = gAppsUptimeMs;
	s_dirty = true;
}

static bool put_way(char *o, const Packet *p, bool way_too)   /* how far, if both positions are known */
{
	unsigned way;

	if (!p->has_pos || !s_set.has_pos)
		return false;
	o = put_km(o, pk_distance(s_set.lat, s_set.lon, p->lat, p->lon, &way));
	if (way_too)
		put(put(o, " "), PK_WAYS[way]);
	return true;
}

static void note_beacon(const Packet *p, unsigned why)
{
	char t[22], b[12], *o = put(t, why == AL_IS_NEW ? "NEW " : why == AL_HAS_MOVED ? "MOV " : "BCN ");

	if (!put_way(b, p, false))
		put(b, "--");
	put_right(put_col(o, p->call, 9), b, 8);
	note(t);
	s_note_s = (uint8_t)bcn_secs();
}

/* Pages H_ of text/pages.txt, of nine rows; title() has their names. A/B opens the one of the screen that is on. */
#define HELPS (H_MAIN + 1u)
static const char HELP_NAME[HELPS][10] = { "BEACONS", "A STATION", "MESSAGES", "A MESSAGE", "TYPING", "STATION", "ALERTS", "RADIO", "CLOCK", "PHONE GPS", "LEVEL",
	"MAIN SCR." };

static const char VIEW_NAME[V_BYE + 1u][12] = {
	[V_LIST] = "BEACONS", [V_STATION] = "STATION", [V_MSGS] = "MESSAGES", [V_MSG] = "MESSAGE", [V_MODE] = "RX MODE",
	[V_FREQ] = "FREQUENCY", [V_TIME] = "TIME", [V_LAT] = "LATITUDE", [V_LON] = "LONGITUDE", [V_HOURS] = "NEW AFTER", [V_KM] = "MOVED BY",
	[V_EVERY] = "INTERVAL", [V_PATH] = "PATH", [V_PTEXT] = "PATH", [V_CALL] = "MY CALLSIGN", [V_GRID] = "LOCATOR",
	[V_ADD] = "ADD CALL", [V_OVER] = "OVERLAY", [V_SYMBOL] = "SYMBOL", [V_BT] = "BLUETOOTH", [V_TO] = "MESSAGE TO",
	[V_BTEXT] = "BEACON TEXT", [V_RTEXT] = "REPLY", [V_REPLIES] = "REPLIES", [V_CALLS] = "CALL LIST", [V_LEVEL] = "LEVEL",
	[V_BYE] = "APRS NG" };

static const char *title(void)               /* 14 characters with what stands at its right: the battery is there too */
{
	switch (s_alert) {
	case A_BEACON: return s_al_why == AL_IS_NEW ? "NEW STATION" : s_al_why == AL_HAS_MOVED ? "IT MOVED" : "BEACON";
	case A_OWN:    return "MY BEACON";
	case A_MSG:    return "NEW MESSAGE";
	}
	if (s_view == V_TEXT || s_view == V_REPLY)
		return s_w->to;
	if (s_view == V_MSG && talk())
		return s_list->v.msgs[s_msg].call;
	return s_view == V_HELP ? HELP_NAME[s_help] : s_view == V_SETUP ? HELP_NAME[H_SETUP + s_page] : VIEW_NAME[s_view];
}

#define ROWS 7u

static uint8_t s_clock;                      /* the line that has the time at its right end, in a color of its own; 0: none */

static void say_state(int r)                 /* what is wrong, or that it listens */
{
	uint32_t pc = s_total > 24000u * 5u ? s_missing * 100u / s_total : 0;
	char *o;

	if (s_why) {
		tell(r, s_why, COLOR_WARN);
	} else if (s_ph) {
		uint32_t on = gAppsUptimeMs - s_ph_ms;

		put(put_n(put(L(r), "ASKING THE PHONE "), (s_ph_for - (on < s_ph_for ? on : s_ph_for) + 999u) / 1000u), "S");
		ink(r, COLOR_ACCENT);
	} else if (s_bt_link) {
		tell(r, "TURN BLUETOOTH OFF", COLOR_WARN);
	} else if (s_swing < SWING_MIN) {
		tell(r, "NO AUDIO INSIDE", COLOR_WARN);
	} else if (pc >= 3u) {
		o = put_n(put(L(r), "AUDIO LOST: "), pc);
		put(o, "%");
		ink(r, COLOR_WARN);
	} else {
		o = put_freq(put(L(r), s_active ? "BUSY " : "RX   "), s_set.freq);
		o = put(o, s_list->zero ? "    " : " ");   /* the time at the right end */
		s_clock = s_list->zero ? 9 : 0;
		if (s_clock)
			put_hour(o, clock_at(gAppsUptimeMs));
		else
			put(o, MODE_NAME[s_set.mode]);
		ink(r, s_active ? COLOR_RX : COLOR_DIM);
	}
}

static bool qsy_of(PkQsy *q)                 /* the frequency that the message or station marked gives, if it does */
{
	const Packet *p = &s_list->s[marked()].p;

	if (s_alert == A_MSG || s_view == V_MSGS || s_view == V_MSG) {
		unsigned i = s_alert == A_MSG ? s_al_msg : s_msg;

		return i < s_set.msgs && pk_qsy("", s_list->v.msgs[i].text, s_set.freq, q);
	}
	return s_list->n && pk_qsy(p->kind == PK_OBJECT ? p->call : "", p->text, s_set.freq, q);
}

static bool qsy_line(unsigned r)
{
	PkQsy q;

	if (!qsy_of(&q))
		return false;
	put_freq(put(L(r), "6 QSY "), q.rx);
	if (going()) {
		char *o = put(L(r), "6 AGAIN: GO TO ");

		*o++ = APP_Side() == 'A' ? 'B' : 'A';
		*o = 0;
	}
	ink((int)r, COLOR_ACCENT);
	return true;
}

/* the last three rows of both lists */
static void draw_foot(const char *keys)
{
	unsigned n = unread();

	if ((s_view != V_LIST || !n || going()) && qsy_line(7))
		;
	else if (n && s_view == V_LIST) {
		put(put_n(L(7), n), " NEW MSG: KEY *");
		ink(7, COLOR_ACCENT);
	} else if (!s_set.has_pos && s_list->n && s_view == V_LIST) {
		tell(7, "SET POSITION: KEY 0", COLOR_WARN);
	} else if (s_more.every && s_view == V_LIST) {
		if (!can_beacon())
			put(L(7), s_set.call[0] ? "BEACON: NO POSITION" : "BEACON: NO CALLSIGN");
		else
			put(put_n(put(L(7), "NEXT BEACON "), (beacon_in() + 59999u) / 60000u), "M");
		ink(7, can_beacon() ? COLOR_DIM : COLOR_WARN);
	}
	say_state(8);
	tell(9, s_note ? s_w->note : keys, s_note ? deleting() && !going() ? COLOR_WARN : COLOR_ACCENT : COLOR_DIM);
}

static uint8_t scrolled(uint8_t top, unsigned sel, unsigned rows)
{
	return (uint8_t)(sel < top ? sel : sel >= top + rows ? sel - rows + 1u : top);
}

static void big(unsigned r, const char *t, uint16_t color)   /* up to 10 characters; it takes the row under it too */
{
	tell(r, t, color);
	s_big = (uint8_t)(r + 1u);
}

/* COLS a row, broken at a space if there is one in its second half; returns the row after it */
static unsigned wrap(unsigned r, unsigned end, const char *t)
{
	unsigned n;

	for (; *t && r < end; r++) {
		for (n = 0; n < COLS && t[n]; n++)
			;
		if (t[n] && t[n] != ' ') {
			unsigned k = n;

			while (k > 10u && t[k - 1u] != ' ')
				k--;
			if (k > 10u)
				n = k;
		}
		memcpy(L(r), t, n);
		L(r)[n] = 0;
		t += n;
		while (*t == ' ')
			t++;
	}
	return r;
}

#define C_YELLOW 0xFF20u
#define C_ORANGE 0xFC00u
#define C_RED    0xF9E7u
#define C_NEW    0x2C1Fu                 /* a message not read yet: darker than COLOR_INFO, which is a read one */
#define C_GRAY   0xBE19u                 /* between COLOR_DIM and white */
#define C_LIST   0xDEFBu                 /* nearly white: a row of the list of beacons, whose callsign is green */

static uint16_t msg_ink(const Msg *m)        /* how it stands; words say it too */
{
	if (m->flags & M_OUT)
		return m->flags & M_ACKED ? COLOR_RX : m->flags & M_REJ ? C_RED : m->flags & M_LOST ? C_ORANGE : C_YELLOW;
	return m->flags & M_READ ? COLOR_INFO : C_NEW;
}

/* Both lists: the one that is marked is large, and under the line are those that follow it. */
static void cut_way(char *o)                 /* beside a time: NE, where there is no room for NORTHEAST */
{
	if (length(o) <= 15u)
		return;
	while (*o != ' ')
		o++;
	o[2] = o[6];
	o[3] = 0;
}

static void draw_list(void)
{
	unsigned sel = (unsigned)marked(), r;
	char b[24], *o;

	if (s_list->n) {
		const Station *s = &s_list->s[sel];

		put_n(put(put_n(L(-1), sel + 1u), "/"), s_list->n);
		big(0, s->p.call, COLOR_RX);
		if (put_way(b, &s->p, true))
			cut_way(b);
		else
			put(b, s->p.kind == PK_OBJECT ? "OBJECT" : "NO DISTANCE");
		o = put_col(L(2), b, 16);
		if (s_list->zero)
			put_when(b, clock_at(s->ms));
		else
			put_age(b, s->ms);
		put_right(o, b, 5);
		ink(2, C_GRAY);
		(void)wrap(3, 4, s->p.text);
		s_rule = 5;
	}
	for (r = 4; r < 7u && sel + r - 3u < s_list->n; r++) {
		const Station *s = &s_list->s[sel + r - 3u];

		o = put_col(L(r), s->p.call, 10);
		if (!put_way(b, &s->p, false))
			put(b, "--");
		o = put_right(o, b, 6);
		put_age(b, s->ms);
		put_right(o, b, 5);
		ink((int)r, C_LIST);
	}
	if (!s_list->n) {
		page(P_NO_STATION, 2);
		ink(4, COLOR_DIM);
		ink(6, COLOR_DIM);
	}
	draw_foot("0 SETUP | * MESSAGES");
}

static const char *msg_state(const Msg *m)
{
	if (m->flags & M_OUT)
		return m->flags & M_ACKED ? "ACKED" : m->flags & M_REJ ? "REJ" : m->flags & M_LOST ? "NOACK" : m->tries ? "SENT" : "WAIT";
	return !(m->flags & M_READ) ? "NEW" : m->flags & M_BLN ? "BLN" : "READ";
}

static void draw_msgs(void)
{
	char b[12], foot[22], *o;
	unsigned n = unread(), r;

	if (s_set.msgs && s_msg >= s_set.msgs)
		s_msg = (uint8_t)(s_set.msgs - 1u);
	if (s_set.msgs)
		put_n(put(put_n(L(-1), s_msg + 1u), "/"), s_set.msgs);
	for (r = 0; r < 4u && s_msg + r < s_set.msgs; r++) {
		const Msg *m = &s_list->v.msgs[s_msg + r];
		uint32_t at = s_list->v.at[s_msg + r];

		if (at)
			put_when(b, at);
		else if (m->flags & M_OLD)
			put(b, "--");
		else
			put_age(b, m->ms);
		if (r) {
			o = put_col(put_col(L(r + 4u), m->call, 10), msg_state(m), 5);
			put_right(o, b, (unsigned)(L(r + 4u) + COLS - o));
			ink((int)r + 4, msg_ink(m));
			continue;
		}
		big(0, m->call, msg_ink(m));
		o = put_col(L(2), !(m->flags & M_OUT) ? "" : m->flags & M_ACKED ? "SENT, ACKED" : m->flags & M_REJ ? "SENT, REFUSED" : m->flags & M_LOST ? "SENT, NO ACK" :
			    m->tries ? "SENT, WAITING" : "TO BE SENT", 0);
		if (!(m->flags & M_OUT))
			o = put(put(o, m->flags & M_BLN ? "BULLETIN, " : "RECEIVED, "), m->flags & M_READ ? "READ" : "NEW");
		while (o < L(2) + 16)
			*o++ = ' ';
		put_right(o, b, 5);
		ink(2, C_GRAY);                      /* as in the list of beacons */
		(void)wrap(3, 5, m->text);
		s_rule = 6;
	}
	if (!s_set.call[0]) {
		tell(s_set.msgs ? 7 : 2, "SET YOUR CALL: KEY 0", COLOR_WARN);
	} else if (!s_set.msgs) {
		page(P_NO_MESSAGE, 2);
	}
	if (n)
		put_n(put(b, "NEW: "), n);
	put(put(foot, n ? b : "0 SETUP"), " | * BEACONS");
	draw_foot(foot);
}

/* A conversation: the other station at the left, this one at the right, the one that is marked at the bottom and as many of those before it as fit. */
static void draw_talk(void)
{
	const Msg *m = s_list->v.msgs;
	unsigned end = qsy_line(8) || deleting() ? 8 : 9, r = 0, n = 0, at = 0, rows;
	char b[22], *o;

	for (unsigned i = 0; i < s_set.msgs; i++)
		if (of_talk(i)) {
			n++;
			at += i <= s_msg;
		}
	put_n(put(put_n(L(-1), at), "/"), n);
	for (unsigned i = s_msg; i < s_set.msgs; i++) {   /* written only to count their rows */
		if (!of_talk(i))
			continue;
		rows = 1u + wrap(0, 8, m[i].text);
		if (r + rows > end)
			break;
		r += rows;
		s_talk_top = (uint8_t)i;
	}
	for (unsigned i = 0; i < 8u; i++)
		L(i)[0] = 0;
	r = 0;
	for (unsigned i = s_talk_top + 1u; i-- > s_msg;) {
		uint32_t t = s_list->v.at[i];
		unsigned wide = 0, first = r + 1u;

		if (!of_talk(i))
			continue;
		if (t)
			put_when(b, t);
		else if (m[i].flags & M_OLD)
			put(b, "--");
		else
			put_age(b, m[i].ms);
		if (m[i].flags & M_OUT || !(m[i].flags & M_READ))
			put(put(b + length(b), " "), msg_state(&m[i]));
		put_right(L(r), b, m[i].flags & M_OUT ? COLS : 0);
		ink((int)r, msg_ink(&m[i]));
		r = wrap(first, end, m[i].text);
		if (!(m[i].flags & M_OUT))
			continue;
		for (unsigned k = first; k < r; k++)
			if (length(L(k)) > wide)
				wide = length(L(k));
		for (unsigned k = first; k < r; k++) {
			put(b, L(k));
			o = put_col(L(k), "", COLS - wide);
			put(o, b);
		}
	}
	if (going())
		tell(9, s_w->note, COLOR_ACCENT);
	else
		foot(m[s_msg].flags & M_OUT && m[s_msg].flags & (M_LOST | M_REJ) ? "MENU RESEND | EXIT" : "2 WRITE | MENU REPLY");
	if (deleting() && !going())
		tell(8, "8 AGAIN: DELETE IT", COLOR_WARN);
}

static void draw_msg(void)
{
	const Msg *m = &s_list->v.msgs[s_msg];
	uint32_t at = s_list->v.at[s_msg];
	unsigned r = 3;
	char b[16], *o;

	put_n(put(put_n(L(-1), s_msg + 1u), "/"), s_set.msgs);
	if (at) {                                /* the day and the time: 11 characters */
		put(m->flags & M_BLN ? put(b, "BLN") : b, m->flags & M_BLN ? m->no : !(m->flags & M_OUT) ? "RECEIVED" : m->tries ? "SENT TO" : "SEND TO");
		put_hour(put(put_date(put_col(L(0), b, 10), at), " "), at);
	} else {
		put(m->flags & M_BLN ? put(b, "BULLETIN ") : b, m->flags & M_BLN ? m->no : !(m->flags & M_OUT) ? "RECEIVED FROM" : m->tries ? "SENT TO" : "SEND TO");
		o = put_col(L(0), b, 16);
		b[0] = 0;
		if (!(m->flags & M_OLD))
			put_age(b, m->ms);
		put_right(o, b, 5);
	}
	ink(0, C_GRAY);                          /* as in the list */
	big(1, m->call, msg_ink(m));
	if (m->flags & M_OUT) {
		if (m->flags & M_ACKED)
			put(L(3), "ACKED");
		else if (m->flags & M_REJ)
			put(L(3), "REJECTED");
		else if (!m->tries)
			put(L(3), "TO BE SENT");
		else {
			o = put_n(put(L(3), "SENT "), m->tries);
			put(o, m->flags & M_LOST ? ", NO ACK" : ", WAITING ACK");
		}
		ink(3, msg_ink(m));
		r = 4;
	}
	(void)wrap(r, 8, m->text);
	if (deleting() && !going())
		tell(8, "8 AGAIN: DELETE IT", COLOR_WARN);
	else if (!qsy_line(8))
		tell(8, "2 WRITE  8 DELETE", COLOR_DIM);
	if (going())
		tell(9, s_w->note, COLOR_ACCENT);
	else
		tell(9, !(m->flags & M_OUT) ? "MENU REPLY|EXIT BACK" : m->flags & (M_LOST | M_REJ) ? "MENU RESEND | EXIT" : "UP/DN NEXT|EXIT BACK", COLOR_DIM);
}

/* what a packet says, from row r to row 8 */
static unsigned flow(unsigned r, const char *t)  /* on the same row if there is room */
{
	unsigned n = length(L(r));

	if (n && n + 2u + length(t) > (s_clock == r + 1u ? 15u : COLS)) {
		r++;
		n = 0;
	}
	put(put(L(r) + n, n ? "  " : ""), t);
	return r;
}

/* A station: its callsign in rows r and r + 1, what it sent, and in the last row how it came. */
static void draw_packet(const Packet *p, unsigned r, unsigned last)
{
	char b[24], *o;
	int sym;
	unsigned end;

	big(r, p->call, COLOR_RX);
	r += 2u;
	if (put_way(b, p, true)) {
		if (s_clock)
			cut_way(b);
		r = flow(r, b);
	}
	if (p->kind == PK_OBJECT)
		put(b, "OBJECT");
	else if (!p->has_pos)
		put(b, "NO POSITION");
	else if ((sym = sy_find(p->table, p->code)) >= 0) {
		sy_get((unsigned)sym, b);
		o = put(b, b + SY_AT);
		if (p->table != '/' && p->table != '\\') {
			*o++ = ' ';
			*o++ = p->table;
			*o = 0;
		}
	} else {
		o = put(b, "SYMBOL ");
		*o++ = p->table;
		*o++ = p->code;
		*o = 0;
	}
	r = flow(r, b);
	if (p->has_move && p->speed) {
		o = s_more.miles ? put(put_n(b, (p->speed * 6214u + 5000u) / 10000u), "MPH ") : put(put_n(b, p->speed), "KM/H ");
		put(o, PK_WAYS[(p->course * 2u + 45u) / 90u % 8u]);
		r = flow(r, b);
	}
	if (p->has_alt) {
		uint32_t alt = (uint32_t)(p->alt < 0 ? -p->alt : p->alt);

		o = put(b, "ALT ");
		if (p->alt < 0)
			*o++ = '-';
		put(put_n(o, s_more.miles ? (uint32_t)(((uint64_t)alt * 3281u + 500u) / 1000u) : alt), s_more.miles ? "FT" : "M");
		r = flow(r, b);
	}
	r++;
	end = wrap(r, last, p->text);            /* the text comes first; the coordinates and an empty row if there is room */
	if (end < last) {
		for (unsigned i = r; i < last; i++)
			L(i)[0] = 0;
		if (p->has_pos) {
			o = put_degrees(L(r), p->lat, false);
			put_degrees(put(o, " "), p->lon, true);
			ink((int)r++, COLOR_DIM);
			end++;
		}
		(void)wrap(end < last ? r + 1u : r, last, p->text);
	}
	if (p->via[0])
		put(put(L(last), p->kind == PK_OBJECT ? "FROM " : p->inet ? "IGATE " : "VIA "), p->via);
	else
		tell(last, "HEARD DIRECTLY", COLOR_DIM);
}

static void draw_station(void)
{
	const Station *s = &s_list->s[marked()];
	unsigned what;
	char b[8];

	if (!s_list->n)
		return;
	put_n(put(put_n(L(-1), marked() + 1u), "/"), s_list->n);
	if (s_chat) {
		big(0, s->p.call, COLOR_RX);
		tell(2, "LAST BEACONS", C_GRAY);
		for (unsigned i = 0; i < TIMES && s->at[i]; i++) {   /* down, then the next column */
			char *o = L(3u + i % 5u);

			if (s_list->zero && gAppsUptimeMs - s->at[i] < 86400000u)
				put_hour(b, clock_at(s->at[i]));
			else if (s_list->zero)
				put_date(b, clock_at(s->at[i]));
			else
				put_age(b, s->at[i]);
			put(put_col(o, o, i / 5u * 8u), b);
		}
		(void)qsy_line(8);
	} else {
		s_clock = 3;                     /* when it was heard, in the row under the callsign */
		draw_packet(&s->p, 0, qsy_line(8) ? 7 : 8);
		if (s_list->zero)
			put_when(b, clock_at(s->ms));
		else
			put_age(b, s->ms);
		put_right(put_col(L(2), L(2), 16), b, 5);
	}
	what = al_listed(s_list->v.calls, s_set.calls, s->p.call);
	tell(9, going() ? s_w->note : deleting() ? "8 AGAIN: DELETE IT" : what == AL_ALWAYS ? "2 WRITE | 4 ALWAYS" : what == AL_NEVER ? "2 WRITE | 4 NEVER" : "2 WRITE | 4 NORMAL", going() ? COLOR_ACCENT : deleting() ? COLOR_WARN : COLOR_DIM);
}

static bool stays(void) { return s_alert == A_MSG && !msg_secs(); }   /* HOLD */

static void draw_alert(void)                 /* any key closes it, MENU opens or answers; they are on it only if it stays */
{
	unsigned n = 0;
	const Msg *m = &s_list->v.msgs[s_al_msg];

	if (s_alert == A_MSG) {
		tell(0, "MESSAGE FROM", COLOR_DIM);
		big(1, m->call, C_NEW);
		if (wrap(4, 9, m->text) < 9u && stays())
			(void)qsy_line(8);
		for (unsigned i = 0; i < s_set.msgs; i++)
			n += !(s_list->v.msgs[i].flags & M_SHOWN);
		if (stays()) {
			if (n) {
				char b[9];

				put(put_n(b, n), " MORE");
				put_right(L(0) + 12, b, 9);
			}
			foot("2 WRITE | MENU REPLY");
		} else if (n) {
			put(put_n(L(9), n), " MORE AFTER THIS");
			ink(9, COLOR_DIM);
		}
	} else if (s_alert == A_OWN) {
		tell(0, s_w->al.via[0] ? "HEARD VIA" : "HEARD DIRECTLY", COLOR_DIM);
		if (s_w->al.via[0])
			big(1, s_w->al.via, COLOR_RX);
	} else
		draw_packet(&s_w->al, 0, 9);
}

static const uint8_t PAGE_ROWS[4] = { 8, 8, 8, 1 };
static const char PATH_NAME[P_TYPED][8] = { "NONE", "WIDE1-1", "WIDE1+2" };
static const char PATH_OF[P_TYPED][16] = { "", "WIDE1-1", "WIDE1-1,WIDE2-1" };
static const char RULE_NAME[AL_RULES][6] = { "ALL", "NEW", "MOVED", "OFF" };

/* >1 LABEL      VALUE */
static void setup_row(int at, unsigned r, const char *label, const char *value)
{
	char *o = put(put(put_n(pick((unsigned)at, r == s_sel_row), r + 1u), " "), label);

	put_right(o, value, (unsigned)(L(at) + COLS - o));
}

static void draw_setup(void)
{
	char b[14], far[SY_ROOM], *o;
	unsigned n;

	put(put_n(L(-1), s_page + 1u), "/4");
	if (s_page == 0) {
		setup_row(0, 0, "CALL", s_set.call[0] ? s_set.call : "NONE");
		put(b, s_set.has_pos ? "" : "NONE");
		if (s_set.has_pos && s_list->pos_ms)
			put_age(put(b, "GPS "), s_list->pos_ms);
		setup_row(1, 1, "POSITION", b);
		b[0] = 0;
		if (s_set.has_pos) {
			o = put_degrees(put(L(2), " "), s_set.lat, false);
			put_degrees(put(o, " "), s_set.lon, true);
			ink(2, COLOR_DIM);
			pk_to_grid(b, s_set.lat, s_set.lon);
		}
		setup_row(3, 2, "LOCATOR", b);
		{
			int sym = sy_find((char)s_tx.table, (char)s_tx.symbol);

			put(far, "?");
			if (sym >= 0) {
				sy_get((unsigned)sym, far);
				put(far, far + SY_AT);
			}
			memcpy(b, far, 11);
			b[11] = 0;
			if (s_tx.table != '/' && s_tx.table != '\\') {   /* the overlay before the name */
				for (unsigned i = 10; i >= 2u; i--)
					b[i] = b[i - 2u];
				b[0] = (char)s_tx.table;
				b[1] = ' ';
			}
			setup_row(4, 3, "SYMBOL", b);
		}
		memcpy(b, s_tx.text, 12);
		b[12] = 0;
		setup_row(5, 4, "TEXT", b[0] ? b : "NONE");
		if (s_more.every)
			put(put_n(b, s_more.every), " MIN");
		else
			put(b, "KEY 1");
		setup_row(6, 5, "BEACON", b);
		setup_row(7, 6, "PATH", s_tx.path != P_TYPED ? PATH_NAME[s_tx.path] : length(s_more.path) > 12u ? "TYPED" : s_more.path);
		setup_row(8, 7, "REPLIES", "");
	} else if (s_page == 1u) {
		setup_row(0, 0, "BEACONS", RULE_NAME[s_set.rule]);
		put(put_n(b, s_set.new_after), "H");
		setup_row(1, 1, "NEW AFTER", b);
		n = s_more.miles ? (s_set.moved_by * 1000u + 804u) / 1609u : s_set.moved_by;   /* tenths */
		o = put(put_n(far, n / 10u), ".");
		put(put_n(o, n % 10u), s_more.miles ? "MI" : "KM");
		setup_row(2, 2, "MOVED BY", far);
		setup_row(3, 3, "OWN BEACON", s_set.own ? "ON" : "OFF");
		put_n(b, s_set.calls);
		setup_row(4, 4, "CALL LIST", b);
		setup_row(5, 5, "BEACON VIEW", s_set.line ? "LINE" : "FULL");
		put(put_n(b, bcn_secs()), "S");
		setup_row(6, 6, "BEACON TIME", b);
		if (msg_secs())
			put(put_n(b, msg_secs()), "S");
		else
			put(b, "HOLD");
		setup_row(7, 7, "MSG TIME", b);
		if (s_sel_row == 0)
			switch (s_set.rule) {
			case AL_ALL: put(L(8), "EVERY BEACON"); break;
			case AL_NEW: put(put_n(put(L(8), "NOT HEARD FOR "), s_set.new_after), "H"); break;
			case AL_MOVED: put(put(L(8), "NEW OR MOVED "), far); break;
			default: put(L(8), "ONLY THE CALL LIST");
			}
		ink(8, COLOR_INFO);
	} else if (s_page == 3u) {
		put(b, "NOT SET");
		if (s_list->zero)
			put_hour(put(put_date(b, clock_at(gAppsUptimeMs)), " "), clock_at(gAppsUptimeMs));
		setup_row(0, 0, "TIME", b);
		page(P_CLOCK, 2);
	} else {
		setup_row(0, 0, "RX MODE", MODE_NAME[s_set.mode]);
		put_freq(b, s_set.freq);
		setup_row(1, 1, "FREQ", b);
		put_n(b, s_tx.retry);
		setup_row(2, 2, "MSG RETRY", b);
		put(put_n(b, s_tx.delay), "MS");
		setup_row(3, 3, "TX DELAY", b);
		setup_row(4, 4, "TX POWER", s_tx.low ? "LOW" : "HIGH");
		setup_row(5, 5, "UNITS", s_more.miles ? "MILES" : "KM");
		setup_row(6, 6, "BULLETINS", s_more.no_bln ? "OFF" : "ON");
		setup_row(7, 7, "PHONE GPS", s_more.phone == PH_KEY ? "KEY 5" : s_more.phone == PH_OPENING ? "OPENING" : "BEACONS");
	}
	if (s_page == 2u) {
		if (s_sel_row == 7u)
			put(L(8), s_more.phone == PH_KEY ? "ONLY WITH KEY 5" : s_more.phone == PH_OPENING ? "WHEN THE APP OPENS" : "BEFORE EACH BEACON");
		else if (s_sel_row == 5u)
			put(L(8), s_more.miles ? "MILES, MPH, FEET" : "KM, KM/H, METERS");
		else
			put(put(L(8), "APRS NG "), APP_VERSION);
		ink(8, s_sel_row == 7u || s_sel_row == 5u ? COLOR_INFO : COLOR_DIM);
	}
	foot("MENU CHANGE | * PAGE");
}

static void draw_calls(void)
{
	char *o;

	put(put_n(L(-1), s_set.calls), "/20");
	if (s_call >= s_set.calls)
		s_call = (uint8_t)(s_set.calls ? s_set.calls - 1u : 0u);
	s_call_top = scrolled(s_call_top, s_call, 8);
	for (unsigned r = 0; r < 8u && s_call_top + r < s_set.calls; r++) {
		const CallItem *c = &s_list->v.calls[s_call_top + r];
		bool on = s_call_top + r == s_call;

		o = put_col(pick(r, on), c->call, 12);
		put_right(o, c->what == AL_ALWAYS ? "ALWAYS" : "NEVER", 8);
	}
	if (!s_set.calls)
		put(L(2), "THE LIST IS EMPTY");
	put(L(8), "1 ADD     2 ANY SSID");
	put(L(9), "3 DELETE|MENU CHANGE");
	ink(8, COLOR_DIM);
	ink(9, COLOR_DIM);
}

static void draw_text(void)
{
	const TextEntry_t *t = &s_w->te;
	unsigned i = 0;

	put(L(-1), TEXT_ModeName(t));
	if (s_view <= V_TO) {
		TEXT_Line(t, L(2), 20);
		ink(2, COLOR_ACCENT);
		page((s_bad ? P_WRONG : P_HINT) + s_view - V_CALL, 4);
		if (s_bad)
			ink(4, COLOR_WARN);
	} else {
		for (unsigned r = 0; r < 4u && i <= t->len && i < t->max; r++) {
			unsigned n = 0;

			while (n < 20u && i < t->len)
				L(r)[n++] = t->buf[i++];
			if (n < 20u && i == t->len && i < t->max) {
				L(r)[n++] = '_';
				i++;
			}
			L(r)[n] = 0;
			ink((int)r, COLOR_ACCENT);
		}
		if (s_view == V_PTEXT) {
			tell(3, s_bad ? "NOT A PATH: 1 TO 4" : "AS WIDE1-1 WIDE2-1", s_bad ? COLOR_WARN : COLOR_TEXT);
			put(L(4), "KEY 0: A SPACE");
		}
		put_n(put(put_n(L(5), t->len), " OF "), t->max);
		ink(5, COLOR_DIM);
	}
	page(P_TYPE, 6);
	foot(s_view == V_TEXT ? "MENU SEND|EXIT BACK" : "MENU OK | EXIT BACK");
}

static void draw_replies(void)
{
	bool edit = s_view == V_REPLIES;

	for (unsigned r = 0; r < REPLIES + !edit; r++) {     /* before them, if it is to answer: a text of one's own */
		put(put(put_n(pick(r, r == s_reply), r + 1u), " "), edit ? s_tx.reply[r] : r ? s_tx.reply[r - 1u] : "WRITE A MESSAGE");
	}
	tell(9, edit ? "MENU CHANGE | EXIT" : "MENU PICK|EXIT BACK", COLOR_DIM);
}

/* The digits come in from the right, as on a calculator. */
static void draw_number(void)
{
	uint32_t v = 0;
	char *o = L(2);

	for (unsigned i = 0; i < s_typed; i++)
		v = v * 10u + (uint32_t)(s_type[i] - '0');
	if (s_view == V_KM) {
		o = put(put_n(o, v / 10u), ".");
		put(put_n(o, v % 10u), s_more.miles ? " MILES" : " KM");
	} else
		put(put_n(o, v), s_view == V_EVERY ? " MINUTES" : " HOURS");
	ink(2, COLOR_ACCENT);
	put(L(4), s_view == V_KM ? "0.1 TO 99.9" : s_view == V_EVERY ? "1 TO 180" : "1 TO 99");
	if (s_view == V_EVERY)
		put(L(5), "0: ONLY BY KEY 1");
	if (s_bad)
		ink(4, COLOR_WARN);
	if (s_view == V_KM)
		put(L(5), "5 IS 0.5, 12 IS 1.2");
	put(L(7), "* DELETES");
	foot("MENU OK | EXIT BACK");
}

static void draw_path(void)
{
	static const char T[PATHS][17] = { "NONE", "WIDE1-1", "WIDE1-1,WIDE2-1", "TYPE ANOTHER ONE" };

	put_n(put(L(-1), "NOW "), s_tx.path + 1u);
	for (unsigned i = 0; i < PATHS; i++) {
		put(put(put_n(pick(i, i == s_path), i + 1u), " "), T[i]);
	}
	for (unsigned i = 0, n = length(s_more.path); i < n; i += 20u) {
		memcpy(L(5u + i / 20u), s_more.path + i, n - i < 20u ? n - i : 20u);
		L(5u + i / 20u)[n - i < 20u ? n - i : 20u] = 0;
		ink((int)(5u + i / 20u), COLOR_INFO);
	}
	foot("MENU USE | EXIT BACK");
}

static void draw_mode(void)
{
	for (unsigned i = 0; i < MODES; i++) {
		char *o = put(put_n(pick(i, i == s_sel_row), i + 1u), " ");

		o = put(o, MODE_NAME[i]);
		if (i == s_set.mode)
			put(o, " (NOW)");
	}
	page(P_MODE + s_sel_row, 5);
	ink(5, COLOR_INFO);
	ink(6, COLOR_INFO);
	foot("MENU USE | EXIT BACK");
}

static void draw_typing(void)
{
	unsigned whole = s_view == V_LAT ? 2u : 3u, all = s_view == V_FREQ ? 6u : s_view == V_TIME ? 8u : whole + 4u;
	char *o = L(2);

	for (unsigned i = 0; i < all; i++) {
		if (s_view != V_TIME ? i == whole : i && !(i % 2u))
			*o++ = s_view != V_TIME ? '.' : "/ :"[i / 2u - 1u];
		*o++ = i < s_typed ? s_type[i] : '_';
	}
	*o = 0;
	if (s_view == V_FREQ)
		put(o, " MHZ");
	else if (s_view != V_TIME)
		put(o, s_view == V_LAT ? (s_neg ? " SOUTH" : " NORTH") : (s_neg ? " WEST" : " EAST"));
	ink(2, COLOR_ACCENT);
	if (s_bad) {
		tell(4, s_view == V_TIME ? "NO SUCH TIME" : s_view == V_FREQ ? "ONLY 130 TO 174" : s_view == V_LAT ? "0 TO 90 DEGREES" : "0 TO 180 DEGREES", COLOR_WARN);
	} else
		put(L(4), s_view == V_TIME ? "DAY/MONTH HOUR:MIN." : s_view == V_FREQ ? "TYPE 6 DIGITS" : "DECIMAL DEGREES");
	if (s_view >= V_LAT)
		put(L(6), s_view == V_LAT ? "UP/DOWN NORTH/SOUTH" : "UP/DOWN EAST/WEST");
	put(L(7), "* DELETES");
	foot("MENU OK | EXIT BACK");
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
	tell(2, "MODE  HEARD OK % FIX", COLOR_DIM);
	for (unsigned i = 0; i < MODES; i++) {
		unsigned pc = s_heard[i] ? s_ok[i] * 100u / s_heard[i] : 0;

		o = put_col(pick(3 + i, i == s_set.mode), MODE_NAME[i], 5);
		put_n(b, s_heard[i] > 999u ? 999u : s_heard[i]);
		o = put_right(o, b, 3);
		put_n(b, s_ok[i] > 999u ? 999u : s_ok[i]);
		o = put_right(o, b, 4);
		put_n(b, pc > 100u ? 100u : pc);
		o = put_right(o, b, 4);
		put_n(b, s_fix[i] > 99u ? 99u : s_fix[i]);
		put_right(o, b, 3);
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
	foot("1-4 MODE | * CLEAR");
}

static unsigned help_for(uint8_t view)
{
	switch (view) {
	case V_LIST:    return H_BEACONS;
	case V_STATION: return H_STATION;
	case V_MSGS:    return H_MSGS;
	case V_MSG:
	case V_REPLY:   return H_MSG;
	case V_SYMBOL:
	case V_PATH:
	case V_REPLIES: return H_SETUP;
	case V_CALLS:   return H_ALERTS;
	case V_MODE:    return H_RADIO;
	case V_LEVEL:   return H_LEVEL;
	case V_BT:      return H_MAIN;
	case V_SETUP:   return H_SETUP + s_page;
	default:        return H_WRITE;
	}
}

static void draw_help(void)
{
	put_n(put(put_n(L(-1), s_help + 1u), "/"), HELPS);
	page(s_help, 0);
	foot("UP/DOWN PAGE | EXIT");
}

static void draw_symbols(void)
{
	unsigned top = s_sym < 3u ? 0 : s_sym - 3u;
	char b[SY_ROOM], table, code, *o;
	bool alt;

	sy_get(s_sym, b);
	table = b[0];
	code = b[1];
	alt = table != '/';
	if (top + ROWS > SY_COUNT)
		top = SY_COUNT - ROWS;
	put_n(put(put_n(L(-1), s_sym + 1u), "/"), SY_COUNT);
	for (unsigned r = 0; r < ROWS; r++) {
		sy_get(top + r, b);
		o = put_col(pick(r, top + r == s_sym), b + SY_AT, 17);
		*o++ = b[0] != '/' && s_overlay ? s_overlay : b[0];
		*o++ = b[1];
		*o = 0;
	}
	if (alt) {
		o = put(L(7), "1 OVERLAY: ");
		if (s_overlay) {
			*o++ = s_overlay;
			*o = 0;
		} else
			put(o, "NONE");
	} else
		put(L(7), "OVERLAY: ONLY WITH \\");
	/* The radio's letters are all capitals, and V and v are two symbols. */
	o = put(L(8), "CODE ");
	*o++ = table;
	*o++ = code;
	put(o, code >= 'a' && code <= 'z' ? " SMALL LETTER" : "");
	put(L(9), "MENU OK | 2-9 LETTER");
	ink(7, alt ? COLOR_TEXT : COLOR_DIM);
	ink(8, COLOR_DIM);
	ink(9, COLOR_DIM);
}

static void draw_bt(void)
{
	page(P_BT, 0);
	ink(0, COLOR_WARN);
	foot("EXIT LEAVE IT ON");
}

static void draw_bye(void)
{
	unsigned n = 0, on = (gAppsUptimeMs - s_bye_ms) / 1000u;
	char *o;

	put(put_n(L(-1), on < BYE_MS / 1000u ? BYE_MS / 1000u - on : 1u), "S");
	tell(0, "AFTER CLOSING:", COLOR_ACCENT);
	put(pick(1, !s_keep), "1 STOP RECEIVING");
	if (s_mod_id >= 0) {
		put(pick(2, s_keep), "2 KEEP RECEIVING");
	} else if (s_mod_two) {
		put(L(2), "2 NO: TWO APRS APPS");    /* remove the older one from the radio */
		ink(2, COLOR_WARN);
	}
	if (s_keep) {
		o = put(L(4), "SIDE ");
		*o++ = APP_Side();
		put_freq(put(o, ": "), s_set.freq);
		put(L(5), "MODULATION: " MODE_TEXT);
		put(L(6), "THE SPEAKER IS OFF");
		if (gMonBt) {
			tell(7, "TURN BLUETOOTH OFF", COLOR_WARN);
		}
	} else {
		page(P_STOP, 4);
		for (unsigned i = 0; i < s_set.msgs; i++)
			n += (s_list->v.msgs[i].flags & (M_OUT | M_ENDED)) == M_OUT;
		if (n) {
			put(put_n(L(6), n), " MSG WITHOUT ACK");
			ink(6, COLOR_WARN);
		}
	}
	page(P_CLOSE, 8);
	ink(8, COLOR_DIM);
	ink(9, COLOR_DIM);
}

static void compose(void)
{
	for (unsigned r = 0; r < 11u; r++) {
		s_w->line[r][0] = 0;
		s_w->color[r] = COLOR_TEXT;
	}
	s_big = s_rule = 0;
	s_clock = 0;
	if (s_alert) {
		draw_alert();
		return;
	}
	switch (s_view) {
	case V_LIST:    draw_list(); break;
	case V_STATION: draw_station(); break;
	case V_MSGS:    draw_msgs(); break;
	case V_MSG:     (talk() ? draw_talk : draw_msg)(); break;
	case V_HOURS:
	case V_KM:
	case V_EVERY:   draw_number(); break;
	case V_PATH:    draw_path(); break;
	case V_CALL:
	case V_GRID:
	case V_ADD:
	case V_OVER:
	case V_TO:
	case V_TEXT:
	case V_BTEXT:
	case V_PTEXT:
	case V_RTEXT:   draw_text(); break;
	case V_SYMBOL:  draw_symbols(); break;
	case V_BT:      draw_bt(); break;
	case V_CALLS:   draw_calls(); break;
	case V_REPLY:
	case V_REPLIES: draw_replies(); break;
	case V_SETUP:   draw_setup(); break;
	case V_MODE:    draw_mode(); break;
	case V_FREQ:
	case V_TIME:
	case V_LAT:
	case V_LON:     draw_typing(); break;
	case V_LEVEL:   draw_level(); break;
	case V_BYE:     draw_bye(); break;
	default:        draw_help();
	}
}

/* The bottom row: each key brighter than what it does. Where the text has a |, which the radio's font does not have, what is before it goes to the left
 * end, what is after it to the right end, and a line between them. */
static void draw_keys(const char *t)
{
	char b[COLS + 1u], c[2] = "";
	unsigned l = 0, n = length(t), gap;
	bool key = true;

	while (l < n && t[l] != '|')
		l++;
	if (l < n) {
		const char *right = t + l + 1u;

		right += *right == ' ';
		l -= l && t[l - 1u] == ' ';
		gap = COLS - l - length(right);
		put(b, t);
		put_right(b + l, right, COLS - l);
	} else {
		put(b, t);
		gap = 0;
	}
	Print(9, b, COLOR_DIM);
	if (gap)
		ST7735S_FillRect((uint8_t)(1u + 6u * l + 3u * gap), 115, 1, 8, COLOR_TEXT);
	for (unsigned i = 0; b[i]; i++) {
		if (gap && i == l + gap)
			key = true;
		if (b[i] == ' ')
			key = false;
		else if (key) {
			c[0] = b[i];
			UI_PrintString(c, (uint8_t)(2u + 6u * i), 115, COLOR_TEXT, COLOR_BG, 1);
		}
	}
}

/* A drawn row takes time, so at most two a tick, and none while a packet comes in unless a key asks for it. */
static void draw(bool full)
{
	uint32_t now = gAppsUptimeMs, ms;
	unsigned left = 2;
	static uint8_t laid, bar;                /* s_big and s_rule as they are on the screen; how long the bar is */
	bool all = full || s_full;

	if (all || s_dirty || now - s_draw_ms >= 1000u) {
		compose();
		all |= laid != (uint8_t)(s_big << 4 | s_rule);
	}
	if (all) {
		Clear(title(), s_w->line[0]);
		memcpy(s_w->shown[0], s_w->line[0], sizeof s_w->shown[0]);
		for (unsigned r = 1; r < 11u; r++) {
			s_w->shown[r][0] = 0;
			s_w->shown_color[r] = COLOR_BG;
		}
		if (s_rule)
			ST7735S_FillRect(0, (uint8_t)(3u + 11u * s_rule), LCD_WIDTH, 1, COLOR_TEXT);
		laid = (uint8_t)(s_big << 4 | s_rule);
		bar = 0;
		s_full = false;
		s_dirty = true;
		s_draw_ms = now;
	} else if (s_dirty || now - s_draw_ms >= 1000u) {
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
		if (r == s_big) {
			char b[11];

			put_col(b, s_w->line[r], 10);
			UI_PrintString(b, 2, (uint8_t)(7u + 11u * r), s_w->color[r], COLOR_BG, 2);
			left--;
			continue;
		}
		if (r == 10u && (!s_alert || stays()) && s_w->color[r] == COLOR_DIM)
			draw_keys(s_w->line[r]);
		else if (r != s_big + 1u || !s_big)
			Print((int)r - 1, s_w->line[r], s_w->color[r]);
		if (s_w->color[r] == C_LIST && s_w->line[r][0]) {
			char b[11];

			memcpy(b, s_w->line[r], 10);
			b[10] = 0;
			UI_PrintString(b, 2, (uint8_t)(5u + 11u * r), COLOR_RX, COLOR_BG, 1);
		}
		if (r == s_clock)
			UI_PrintString(s_w->line[r] + 16, 98, (uint8_t)(5u + 11u * r), C_GRAY, COLOR_BG, 1);
		left--;
	}
	if (s_alert && (ms = (s_alert == A_MSG ? msg_secs() : bcn_secs()) * 1000u)) {   /* HOLD has no bar */
		uint32_t on = now - s_al_ms;
		uint8_t w = (uint8_t)(on < ms ? (ms - on) * 127u / ms + 1u : 1u);

		if (w > bar)
			ST7735S_FillRect(0, 126, w, 2, s_alert == A_MSG ? C_NEW : COLOR_RX);
		else if (w < bar)
			ST7735S_FillRect(w, 126, (uint8_t)(bar - w), 2, COLOR_BG);
		bar = w;
	}
}

/* ------------------------------------------------------------------------------------------------ sending */
/* RADIO_SendAfsk turns on the local monitor, and what that writes stops the modulation on a radio with an NRFB receiver chip: a bare
 * carrier goes out. RADIO_TxTone with its monitor off starts the same generator, and the two tones are written here. */
static bool send_tones(const uint8_t *f, unsigned n)
{
	const uint16_t word[2] = { (2200u * 1032444u + 50000u) / 100000u, (1200u * 1032444u + 50000u) / 100000u };
	uint32_t t0, tps = SYSTEM_TicksPerSec(), k = 0;
	Sender s;
	int v;

	if (!RADIO_TxTone(17, false))
		return false;
	sn_start(&s, f, n, (s_tx.delay * 3u + 19u) / 20u);   /* a flag takes 6.67 ms */
	BK4819_WriteRegister(0x72u, 0);
	t0 = SYSTEM_Raw();
	while ((v = sn_next(&s)) >= 0) {
		BK4819_WriteRegister(0x71u, word[v]);
		k++;
		while (SYSTEM_Raw() - t0 < k * (tps / 8u) / 150u)      /* k / 1200 s */
			;
		if (!(k & 63u))
			SYSTEM_WatchdogClear();
	}
	RADIO_TxToneOff();
	return true;
}

/* ------------------------------------------------------------------------------------------------ the phone's position */
/* Bluetooth costs samples, and with them packets: it is on only for a short time, until the phone was heard. The phone announces the
 * position four times a second, and the radio only listens: no pairing and no connection. */
#define PH_TIME 15000u

static void ph_stop(void)
{
	if (!s_ph)
		return;
	s_ph = false;
	s_ph_last = gAppsUptimeMs ? gAppsUptimeMs : 1u;
	s_dirty = true;
	listen_stop();                           /* the clock and the interrupts change under it */
	BT_LeScanStop();
	listen_start();
}

static bool ph_start(uint32_t ms)
{
	if (s_ph)
		return true;
	if (!(BT_Caps() & BT_CAP_LE_SCAN))
		return false;
	listen_stop();
	s_ph = BT_LeScanStart(false);
	listen_start();
	s_ph_ms = gAppsUptimeMs;
	s_ph_for = ms;
	s_ph_heard = PH_NONE;
	s_dirty = true;
	return s_ph;
}

static void ph_got(int32_t lat, int32_t lon, bool time)
{
	int32_t a = lat - s_set.lat, b = lon - s_set.lon;
	bool far = !s_set.has_pos || a > 5 || a < -5 || b > 5 || b < -5;   /* 100 m: worth a writing to the flash */

	s_set.lat = lat;
	s_set.lon = lon;
	s_set.has_pos = 1;
	s_list->pos_ms = gAppsUptimeMs ? gAppsUptimeMs : 1u;
	note(time ? "POSITION AND TIME" : "POSITION RECEIVED");
	if (far && !s_mode)                      /* a mode has to end to save: with the next message */
		changed();
	else
		seal();
}

static void ph_tick(void)
{
	uint32_t now = gAppsUptimeMs, every = s_more.every * 60000u, ms;
	int32_t lat, lon;
	uint32_t time;
	BT_LeReport_t r;

	if (!s_ph) {
		if (s_ph_open && !s_mode && s_view == V_LIST) {
			s_ph_open = false;
			if (s_more.phone == PH_OPENING && s_set.call[0] && (!s_list->pos_ms || now - s_list->pos_ms > 600000u))
				(void)ph_start(PH_TIME);
		}
		if (s_more.phone != PH_BEACONS || !every || !s_set.call[0] || !s_on || (s_mode && s_mode_freq != s_set.freq))
			return;
		ms = every / 4u < PH_TIME ? every / 4u : PH_TIME;   /* so that a short interval leaves time to receive */
		if (beacon_in() <= ms && (!s_ph_last || now - s_ph_last > every / 2u) && !s_active)
			(void)ph_start(ms);
		return;
	}
	for (unsigned i = 0; i < 16u && BT_LePoll(&r); i++) {
		int what = ph_heard(r.data, r.len, s_set.call, &lat, &lon, &time);

		clock_set(time);
		if (what == PH_POSITION) {
			ph_stop();
			ph_got(lat, lon, time != 0);
			return;
		}
		if (what)
			s_ph_heard = (uint8_t)what;
	}
	if (now - s_ph_ms > s_ph_for) {
		ph_stop();
		if (!s_mode)
			note(s_ph_heard == PH_OLD ? "PHONE: NO POSITION" : s_ph_heard == PH_OTHER ? "PHONE: ANOTHER CALL" : "NO PHONE HEARD");
	}
}

/* On the app's own frequency, whatever the main screen has; that comes back afterwards. */
static bool transmit(const char *info)
{
	uint8_t f[SN_FRAME];
	unsigned n = sn_frame(f, s_set.call, s_tx.path == P_TYPED ? s_more.path : PATH_OF[s_tx.path], info);
	Vfo_t was = gVfo;
	const char *why;
	bool ok = false;

	if (!n)
		return false;
	if (!s_mode && (s_view == V_LIST || s_view == V_MSGS) && !s_alert) {
		Print(8, "SENDING", COLOR_WARN);
		s_w->shown[9][0] = 0;
		s_w->shown_color[9] = COLOR_BG;
	}
	gVfo.freq = s_set.freq;
	gVfo.tx_freq = 0;
	gVfo.rx_only = gVfo.narrow = gVfo.wfm = false;
	gVfo.mod = MOD_FM;
	gVfo.tx_tone = 0;
	gVfo.ptt_id = 0;
	gVfo.power = s_tx.low ? POWER_LOW : POWER_HIGH;
	why = RADIO_TxRefusal();                 /* TX LOCK, the bands and the calibration are the radio's to judge */
	if (!why) {
		if (s_ph)
			BT_LeScanStop();
		listen_stop();
		BK4819_WriteRegister(0x2Bu, s_keep2b);
		ok = RADIO_StartTx();
		if (ok) {
			ok = send_tones(f, n);
			RADIO_EndTx();
		}
	}
	gVfo = was;
	if (!why) {
		if (s_mode)
			RADIO_Apply();                   /* the channel's own tones and width again */
		else
			RADIO_ProbeBegin();              /* the transmitter ended it */
		if (s_ph)
			s_ph = BT_LeScanStart(false);
		listen_start();
	}
	if (!ok)
		note(why ? why : "NOT SENT");
	s_dirty = true;
	return ok;
}

static bool channel_busy(void)
{
	uint32_t now = gAppsUptimeMs;
	uint16_t v = s_mode ? BK4819_GetRSSI() : RADIO_ProbeLevel();   /* half dB */

	if (!s_floor || v < s_floor)
		s_floor = v;
	else if (now - s_floor_ms >= 500u) {         /* the floor follows upwards slowly: 1 dB a second */
		s_floor++;
		s_floor_ms = now;
	}
	if (s_active || v > s_floor + 16u)
		s_busy_ms = now;
	return now - s_busy_ms < 200u;
}

static bool waiting(const Msg *m) { return (m->flags & (M_OUT | M_ENDED)) == M_OUT; }

static uint16_t seconds(void) { return (uint16_t)(gAppsUptimeMs / 1000u); }

/* The first try at once, the second 30 s later, the others 60 s. */
static bool due(const Msg *m)
{
	return !m->tries || (uint16_t)(seconds() - m->sent_s) >= (m->tries == 1u ? 30u : 60u);
}

static bool can_beacon(void) { return s_set.call[0] && s_set.has_pos; }

static uint32_t beacon_in(void)              /* ms until the next automatic one */
{
	uint32_t every = s_more.every * 60000u, gone = gAppsUptimeMs - s_list->bcn_ms;

	return !s_list->bcn_sent || gone >= every ? 0 : every - gone;
}

static void send_beacon(void)
{
	char info[SN_INFO];

	s_list->bcn_ms = gAppsUptimeMs;          /* refused too: again after its time, not at every tick */
	s_list->bcn_sent = 1;
	sn_position(info, s_set.lat, s_set.lon, (char)s_tx.table, (char)s_tx.symbol, s_tx.text);
	if (transmit(info))
		note("BEACON SENT");
	s_bcn_now = false;
}

static void send_msg(Msg *m)
{
	char info[SN_INFO];

	sn_message(info, m->call, m->text, m->no);
	m->sent_s = seconds();
	m->tries++;
	if (!transmit(info))
		m->flags |= M_LOST;                  /* MENU on it sends it again */
	changed();
}

/* One frame, if there is one to send and the channel has been free for a while. */
static void sending(void)
{
	uint32_t now = gAppsUptimeMs;
	Msg *m = 0;
	bool auto_bcn;
	char info[SN_INFO], t[12];

	if (!s_on || !s_set.call[0] || (s_mode && s_mode_freq != s_set.freq))
		return;                              /* as a mode only on the APRS frequency of the setup */
	for (unsigned i = s_set.msgs; i--; ) {   /* the oldest first */
		Msg *c = &s_list->v.msgs[i];

		if (!waiting(c) || !due(c))
			continue;
		if (c->tries > s_tx.retry) {
			c->flags |= M_LOST;
			put(put(info, c->call), ": NO ACK");
			note(info);
			changed();
		} else if (!m)
			m = c;
	}
	auto_bcn = s_more.every && can_beacon() && !beacon_in() && !s_ph;   /* the phone is being asked */
	if (channel_busy() || (!s_acks && !m && !s_bcn_now && !auto_bcn))
		return;
	/* The keys are not read while it sends. */
	if (now - s_key_ms < (typing() ? 3000u : 600u) || now - s_slot_ms < 100u)
		return;
	s_slot_ms = now;
	s_rnd = (uint16_t)(s_rnd * 25173u + 13849u + SYSTEM_Raw());
	if (s_rnd >> 14)                         /* 1 in 4, each 0.1 s: not all stations at once when the channel gets free */
		return;
	if (s_acks) {
		put(put(t, "ack"), s_w->ack[0].no);
		sn_message(info, s_w->ack[0].call, t, "");
		if (transmit(info)) {
			memcpy(s_w->acked[s_acked_at].call, s_w->ack[0].call, PK_CALL);
			memcpy(s_w->acked[s_acked_at].no, s_w->ack[0].no, 6);
			s_w->acked[s_acked_at].ms = gAppsUptimeMs;
			s_acked_at = (uint8_t)((s_acked_at + 1u) % 4u);
		}
		s_acks--;
		for (unsigned i = 0; i < s_acks; i++)
			s_w->ack[i] = s_w->ack[i + 1u];
	} else if (s_bcn_now)
		send_beacon();
	else if (m)
		send_msg(m);
	else
		send_beacon();
}

static uint8_t after_sending(void)           /* the conversation, if the writing began in it */
{
	return s_write_from == V_MSG && talk() ? V_MSG : V_MSGS;
}

static void send_text(const char *to, const char *text)
{
	char no[6];

	s_tx.no = (uint16_t)(s_tx.no % 999u + 1u);
	no[0] = 'N';
	no[1] = (char)('0' + s_tx.no / 100u);
	no[2] = (char)('0' + s_tx.no / 10u % 10u);
	no[3] = (char)('0' + s_tx.no % 10u);
	no[4] = 0;
	(void)add_msg(to, text, no, M_OUT | M_READ | M_SHOWN);
	s_msg = 0;
}

/* ------------------------------------------------------------------------------------------------ keys */
__attribute__((noinline)) static void go(uint8_t view)
{
	s_del_ms = 0;
	s_chat &= view > V_MSGS;                 /* V_LIST, V_STATION or V_MSGS */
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
	unsigned all = s_view == V_TIME ? 8u : s_view == V_LON ? 7u : 6u;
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
	} else if ((k == KEY_ACT_UP || k == KEY_ACT_DOWN) && s_view >= V_LAT)
		s_neg = !s_neg;
	else if (k == KEY_ACT_EXIT)
		go(V_SETUP);
	else if (k == KEY_ACT_MENU) {
		if (s_typed < (s_view < V_LAT ? all : s_view == V_LAT ? 2u : 3u)) {
			s_bad = true;
			return;
		}
		for (unsigned i = 0; i < all; i++)       /* decimals not typed are 0 */
			v = v * 10u + (i < s_typed ? (uint32_t)(s_type[i] - '0') : 0u);
		if (s_view == V_TIME) {
			unsigned day = v / 1000000u, month = v / 10000u % 100u - 1u, h = v / 100u % 100u, m;
			uint32_t t = 1798761600u;            /* 2027: the first such day from there on, as only 29 February needs the year */

			s_bad = month > 11u || !day || day > month_days(month, true) || h > 23u || v % 100u > 59u;
			if (s_bad)
				return;
			while (day_month(t, &m) != day || m != month)
				t += 86400u;
			clock_set(t + h * 3600u + v % 100u * 60u);
			changed();
			go(V_SETUP);
			return;
		}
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
			s_list->pos_ms = 0;
			changed();
			go(V_SETUP);
		}
	}
}

static void type_text(uint8_t view, const char *now)
{
	go(view);
	memset(s_w->ty, 0, sizeof s_w->ty);
	put(s_w->ty, now);
	TEXT_Start(&s_w->te, s_w->ty, view == V_GRID ? 8u : view == V_OVER ? 1u : view == V_TEXT ? TEXT_LEN : view == V_BTEXT ? BEACON_LEN : view == V_PTEXT ? SN_PATH - 1u : view == V_RTEXT ?
		   REPLY_LEN : PK_CALL - 1u, view <= V_TO ? TEXT_CALL : TEXT_FREE);
}

/* The quick replies, with one's own text after them. "": first ask who it is for. */
static void write_to(const char *call)
{
	s_write_from = s_view;
	if (!s_set.call[0]) {
		note("SET YOUR CALL: KEY 0");
		if (s_view == V_STATION)
			go(V_LIST);                  /* where the note is seen */
		return;
	}
	if (!call[0]) {
		type_text(V_TO, "");
		return;
	}
	put(s_w->to, call);
	s_reply = 0;                             /* MENU once more: write */
	go(V_REPLY);
}

static void number_key(KEY_Code_t k, int d)
{
	unsigned all = s_view == V_HOURS ? 2u : 3u;
	uint32_t v = 0;

	if (d >= 0) {
		if (s_typed < all && (d || s_typed))
			s_type[s_typed++] = (char)('0' + d);
		s_bad = false;
	} else if (k == KEY_STAR) {
		if (s_typed)
			s_typed--;
	} else if (k == KEY_ACT_EXIT)
		go(V_SETUP);
	else if (k == KEY_ACT_MENU) {
		for (unsigned i = 0; i < s_typed; i++)
			v = v * 10u + (uint32_t)(s_type[i] - '0');
		s_bad = s_view == V_EVERY ? v > EVERY_MAX : !v;
		if (s_bad)
			return;
		if (s_view == V_KM)
			s_set.moved_by = (uint16_t)(s_more.miles ? (v * 1609u + 500u) / 1000u : v);
		else if (s_view == V_EVERY)
			s_more.every = v;
		else
			s_set.new_after = (uint8_t)v;
		changed();
		go(V_SETUP);
	}
}

static int in_calls(const char *call)
{
	for (unsigned i = 0; i < s_set.calls; i++)
		if (same(s_list->v.calls[i].call, call))
			return (int)i;
	return -1;
}

static void drop_call(unsigned at)
{
	CallItem *c = s_list->v.calls;

	if (at >= s_set.calls)
		return;
	s_set.calls--;
	for (unsigned i = at; i < s_set.calls; i++)
		c[i] = c[i + 1u];
	memset(&c[s_set.calls], 0, sizeof c[0]);
	changed();
}

/* keep_out: if its sender repeats it, it does not come back */
static void drop_msg(unsigned at, bool keep_out)
{
	Msg *m = s_list->v.msgs;

	if (at >= s_set.msgs)
		return;
	if (keep_out && (m[at].flags & M_BLN || !(m[at].flags & (M_OLD | M_OUT)))) {
		s_list->gone[s_list->gone_at % MESSAGES].is = what_is(m[at].call, m[at].no, m[at].text);
		s_list->gone[s_list->gone_at % MESSAGES].ms = m[at].ms;
		s_list->gone_at++;
	}
	s_set.msgs--;
	for (unsigned i = at; i < s_set.msgs; i++) {
		m[i] = m[i + 1u];
		s_list->v.at[i] = s_list->v.at[i + 1u];
	}
	memset(&m[s_set.msgs], 0, sizeof m[0]);
	if (s_msg && (s_msg > at || s_msg >= s_set.msgs))
		s_msg--;
	if (s_al_msg > at)
		s_al_msg--;
	changed();
}

static void drop_station(int at)             /* heard again, it is a new one */
{
	Station *s = s_list->s;

	if (at < 0 || at >= (int)s_list->n)
		return;
	s_list->n--;
	for (unsigned i = (unsigned)at; i < s_list->n; i++)
		s[i] = s[i + 1u];
	memset(&s[s_list->n], 0, sizeof s[0]);
	s_sel[0] = 0;
	mark(at < (int)s_list->n ? at : (int)s_list->n - 1);
	seal();
	s_dirty = true;
}

/* 8 the one that is marked, 9 all of them; each only when pressed twice */
static void delete_key(int d)
{
	bool st = s_view == V_LIST || s_view == V_STATION, one = d == 8;

	if (!(st ? s_list->n : s_set.msgs) || (!one && s_view != V_LIST && s_view != V_MSGS))
		return;
	if (!deleting() || s_del_key != d) {
		if (st)
			mark(marked());              /* one heard now does not take its place */
		note(one ? "8 AGAIN: DELETE IT" : st ? "9 AGAIN: ALL BEACONS" : "9 AGAIN: ALL MSGS");
		s_del_ms = gAppsUptimeMs ? gAppsUptimeMs : 1u;
		s_del_key = (uint8_t)d;
		return;
	}
	if (one && st)
		drop_station(marked());
	else if (one)
		drop_msg(s_msg, true);
	else if (st)
		while (s_list->n)
			drop_station((int)s_list->n - 1);
	else
		while (s_set.msgs)
			drop_msg(s_set.msgs - 1u, true);
	if (s_view == V_STATION || s_view == V_MSG)
		go(st ? V_LIST : V_MSGS);
	note(one ? "DELETED" : "ALL DELETED");
}

static bool add_call(const char *call)
{
	int at = in_calls(call);

	if (at < 0 && s_set.calls >= CALLS)
		return false;
	if (at < 0) {
		at = s_set.calls++;
		put(s_list->v.calls[at].call, call);
	}
	s_list->v.calls[at].what = AL_ALWAYS;
	s_call = (uint8_t)at;
	changed();
	return true;
}

static void next_rule(const char *call)       /* key 4: normal, ALWAYS, NEVER, normal */
{
	int at = in_calls(call);
	char t[22];

	if (at < 0 && !add_call(call)) {
		note("CALL LIST IS FULL");
		return;
	}
	if (at >= 0 && s_list->v.calls[at].what == AL_ALWAYS)
		s_list->v.calls[at].what = AL_NEVER;
	else if (at >= 0)
		drop_call((unsigned)at);
	changed();
	put(put(put(t, call), ": "), at < 0 ? "ALWAYS" : in_calls(call) >= 0 ? "NEVER" : "NORMAL");
	note(t);
}

static void any_ssid(void)                   /* PP5ABC-7 or PP5ABC to PP5ABC* and back */
{
	char t[PK_CALL], *c = s_list->v.calls[s_call].call;
	unsigned n = 0;

	if (s_call >= s_set.calls)
		return;
	while (c[n] && c[n] != '-' && c[n] != '*')
		n++;
	if (n >= PK_CALL - 1u)                   /* the name of an object, with no room for a * */
		return;
	memset(t, 0, sizeof t);
	memcpy(t, c, n);
	if (c[n] != '*')
		t[n] = '*';
	else if (!al_is_call(t))                 /* PP5* has no other way to mean something */
		return;
	if (in_calls(t) >= 0)
		return;
	memcpy(c, t, sizeof t);
	changed();
}

static void text_key(KEY_Code_t k)
{
	char *t = s_w->ty;
	int32_t lat, lon;
	uint8_t back = s_view == V_ADD ? V_CALLS : s_view == V_RTEXT ? V_REPLIES : s_view == V_TO ? s_write_from : s_view == V_TEXT ? V_REPLY :
		       s_view == V_OVER ? V_SYMBOL : s_view == V_PTEXT ? V_PATH : V_SETUP;
	unsigned n;

	s_bad = false;
	switch (TEXT_Key(&s_w->te, k, gAppsUptimeMs)) {
	case TEXT_CANCEL:
		go(back);
		return;
	case TEXT_DONE:
		break;
	default:
		return;
	}
	for (n = length(t); n && t[n - 1u] == ' '; )
		t[--n] = 0;
	if (s_view == V_TO && n >= 2u) {         /* also a service, such as SMSGTE */
		put(s_w->to, t);
		s_reply = 0;
		go(V_REPLY);
		return;
	}
	if (s_view == V_TEXT && n) {
		send_text(s_w->to, t);
		back = after_sending();              /* how it goes is seen there */
	} else if (s_view == V_OVER && (!n || t[0] != '-')) {
		s_overlay = t[0];
		go(back);
		return;                              /* saved with the symbol */
	} else if (s_view == V_PTEXT) {
		char p[SN_PATH];

		if (!sn_path(p, t)) {
			s_bad = true;
			TEXT_Start(&s_w->te, t, s_w->te.max, (TextKind_t)s_w->te.kind);
			return;
		}
		memset(s_more.path, 0, sizeof s_more.path);
		put(s_more.path, p);
		s_tx.path = p[0] ? P_TYPED : P_NONE;
		back = V_SETUP;
	} else if (s_view == V_BTEXT)
		put(s_tx.text, t);
	else if (s_view == V_RTEXT)
		put(s_tx.reply[s_reply], n ? t : REPLY_FIRST[s_reply]);
	else if (s_view == V_CALL && (!n || al_is_call(t))) {
		memset(s_set.call, 0, sizeof s_set.call);
		put(s_set.call, t);
	} else if (s_view == V_GRID && pk_from_grid(t, &lat, &lon)) {
		s_set.lat = lat;
		s_set.lon = lon;
		s_set.has_pos = 1;
		s_list->pos_ms = 0;
	} else if (s_view == V_ADD && length(t) >= 2u) {
		if (!al_is_call(t) && length(t) < PK_CALL - 1u)
			put(t + length(t), "*");
		add_call(t);
	} else {
		s_bad = true;
		TEXT_Start(&s_w->te, t, s_w->te.max, (TextKind_t)s_w->te.kind);
		return;
	}
	changed();
	go(back);
}

static uint8_t s_level_from;

static void open_row(unsigned r)
{
	char b[12];

	if (r >= PAGE_ROWS[s_page])
		return;
	s_sel_row = (uint8_t)r;
	switch (s_page * 10u + r) {
	case 0: type_text(V_CALL, s_set.call); return;
	case 1:
		go(V_LAT);
		s_neg = !s_set.has_pos || s_set.lat < 0;
		return;
	case 2:
		b[0] = 0;
		if (s_set.has_pos)
			pk_to_grid(b, s_set.lat, s_set.lon);
		type_text(V_GRID, b);
		return;
	case 3: {
		int sym = sy_find((char)s_tx.table, (char)s_tx.symbol);

		s_sym = (uint8_t)(sym < 0 ? 0 : sym);
		s_overlay = s_tx.table == '/' || s_tx.table == '\\' ? 0 : (char)s_tx.table;
		go(V_SYMBOL);
		return;
	}
	case 4: type_text(V_BTEXT, s_tx.text); return;
	case 5: go(V_EVERY); return;
	case 6:
		go(V_PATH);
		s_path = s_tx.path;
		return;
	case 7:
		s_reply = 0;
		go(V_REPLIES);
		return;
	case 10: s_set.rule = (uint8_t)((s_set.rule + 1u) % AL_RULES); break;
	case 11: go(V_HOURS); return;
	case 12: go(V_KM); return;
	case 13: s_set.own = !s_set.own; break;
	case 14: go(V_CALLS); return;
	case 15: s_set.line = !s_set.line; break;
	case 16: s_set.bcn_time = (uint8_t)(((s_set.bcn_time & ~TIME_10) + 1u) % BCN_N | TIME_10); break;
	case 17: s_set.msg_time = (uint8_t)(((s_set.msg_time & ~TIME_10) + 1u) % MSG_N | TIME_10); break;
	case 20:
		go(V_MODE);
		s_sel_row = s_set.mode;
		return;
	case 21: go(V_FREQ); return;
	case 30: go(V_TIME); return;
	case 22: s_tx.retry = (uint8_t)((s_tx.retry + 1u) % 6u); break;
	case 23: s_tx.delay = (uint16_t)(s_tx.delay >= 600u ? 200u : s_tx.delay + 100u); break;
	case 24: s_tx.low = !s_tx.low; break;
	case 25: s_more.miles ^= 1u; break;
	case 26: s_more.no_bln = !s_more.no_bln; break;
	case 27: s_more.phone = (uint8_t)((s_more.phone + 1u) % PHONES); break;
	default: return;
	}
	changed();
}

static void setup_key(KEY_Code_t k, int d)
{
	if (k == KEY_ACT_EXIT)
		go(V_LIST);
	else if (k == KEY_STAR) {
		s_page = (uint8_t)((s_page + 1u) % 4u);
		s_sel_row = 0;
		s_full = true;
	} else if (k == KEY_ACT_UP)
		s_sel_row = (uint8_t)((s_sel_row + PAGE_ROWS[s_page] - 1u) % PAGE_ROWS[s_page]);
	else if (k == KEY_ACT_DOWN)
		s_sel_row = (uint8_t)((s_sel_row + 1u) % PAGE_ROWS[s_page]);
	else if (k == KEY_ACT_MENU || d >= 1)
		open_row(d >= 1 ? (unsigned)d - 1u : s_sel_row);
}

static void read_msg(unsigned i)
{
	if (i < s_set.msgs && !(s_list->v.msgs[i].flags & M_READ)) {
		s_list->v.msgs[i].flags |= M_READ;
		changed();
	}
}

__attribute__((noinline)) static uint8_t step(KEY_Code_t k, unsigned at, unsigned n)   /* UP or DOWN in a list of n, round its ends */
{
	return (uint8_t)(k == KEY_ACT_UP ? (at ? at - 1u : n - 1u) : at + 1u < n ? at + 1u : 0u);
}

static void write_now(void)                  /* the message that is open: a text of one's own at once, without the ready ones */
{
	write_to(s_list->v.msgs[s_msg].call);
	if (s_view == V_REPLY)                   /* there is a callsign to send with */
		type_text(V_TEXT, "");
}

static AppsResult_t qsy_key(void);
static void alert_key(KEY_Code_t k)
{
	uint8_t was = s_alert;
	PkQsy q;
	bool hop;

	if (gAppsUptimeMs - s_al_ms < 500u)      /* meant for the screen before */
		return;
	hop = was == A_MSG && k == KEY_6 && qsy_of(&q);   /* without a frequency it is a key as any other */
	alert_end();
	if (was == A_MSG) {
		read_msg(s_al_msg);
		if (k == KEY_ACT_MENU || k == KEY_2 || hop) {
			s_chat &= s_view == V_MSG && of_talk(s_al_msg);
			s_msg = s_al_msg;
			s_view = V_MSG;                  /* EXIT from the replies: the message */
			if (k == KEY_2)
				write_now();
			else if (hop)
				(void)qsy_key();
			else
				write_to(s_list->v.msgs[s_msg].call);
		}
	} else if (was == A_BEACON && k == KEY_ACT_MENU && find(s_w->al.call) >= 0) {
		mark(find(s_w->al.call));
		go(V_STATION);
	}
}

/* ---- the radio's own menu */
static const MenuFeature_t *menu(void) { return (const MenuFeature_t *)SYS_Feature(SYS_FEATURE_MENU, 1); }

static bool one_letter(const char *t) { return t[0] && !t[1]; }

/* The list setting of that name; with "" the one of the sides A and B; or with name 0 MODULATION, whatever the
 * language: AUTO, FM, AM, USB, then the modes of the apps (the keys' lists have the apps' names too). ng then gets our place in it.
 * -1: not there. */
static int menu_row(const char *name, int *ng)
{
	const MenuFeature_t *m = menu();
	SetRow_t r;
	char t[24];
	int id;

	for (int sec = 0; m && sec < m->sections(); sec++)
		for (int i = 0; (id = m->row(sec, i)) >= 0; i++) {
			if (!m->get(id, &r) || r.kind != SETK_LIST)
				continue;
			if (name) {
				if (*name ? same(r.name, name) : r.a == 2 && one_letter(m->option(id, 0, t)) && one_letter(m->option(id, 1, t)))
					return id;
				continue;
			}
			if (r.a < 5 || !same(m->option(id, 1, t), "FM") || !same(m->option(id, 3, t), "USB"))
				continue;
			*ng = 0;
			s_mod_row = id;
			for (int k = 4; k < r.a; k++)
				if (same(m->option(id, k, t), MODE_TEXT)) {
					s_mod_two = *ng != 0;
					*ng = k;
				}
			if (!*ng || s_mod_two)       /* another app's mode has the same name: which is ours cannot be told */
				return -1;
			s_mod_on = r.b == *ng;
			return id;
		}
	return -1;
}

static void mode_look(void)
{
	s_mod_on = s_mod_two = false;
	s_mod_row = -1;
	s_mod_id = menu_row(0, &s_mod_ng);
}

static AppsResult_t close_app(void)
{
	s_leave_set = s_mod_id >= 0 && (s_keep || s_mod_on);
	return APPS_EXIT;
}

/* After the receiver is the system's again: the selected side to our mode and frequency, or back to FM. */
static void mode_set(void)
{
	const MenuFeature_t *m = menu();
	char t[6];
	bool ok = true;

	if (!m || (s_keep == s_mod_on && (!s_keep || gVfo.freq == s_set.freq)))
		return;                              /* it is so already */
	if (s_keep && (gVfo.freq != s_set.freq || APP_ChannelMode()))
		ok = APP_TuneFreq(s_set.freq);       /* to the VFO from a memory channel, which would get the mode for good */
	put_n(t, s_keep ? (uint32_t)s_mod_ng : 1u);  /* 1: FM */
	if (!ok || m->put(s_mod_id, t))
		APP_ModeSay("MODE NOT CHANGED", COLOR_WARN);
}

/* ---- the frequency of a beacon on the other side */
static bool other_side(void)                 /* as the radio's key A/B does it; the receiver must be the system's */
{
	const MenuFeature_t *m = menu();
	int id = menu_row("", 0);

	return id >= 0 && !m->put(id, APP_Side() == 'A' ? "1" : "0");
}

/* The other side's VFO to q, simplex or as a repeater, in FM. A memory channel shown there stays as it is. Then back to this side. */
static bool qsy(const PkQsy *q)
{
	bool ok;

	listen_stop();
	RADIO_ProbeEnd();
	s_held = true;
	APP_HoldSaves(true);                     /* until it closes: writing would cost packets */
	ok = other_side();
	if (ok) {
		ok = APP_CopySave(q->rx, q->tone ? TONE_FromCtcss(q->tone * 10u + 4u) : 0, -1);   /* 088: 88.5 */
		if (ok) {
			mode_look();
			if (s_mod_row >= 0)
				(void)menu()->put(s_mod_row, "1");   /* no app's mode there */
			gVfo.mod = MOD_FM;
			gVfo.narrow = gVfo.wfm = false;
			gVfo.tx_freq = q->tx;
			if (!q->both)
				gVfo.rx_tone = 0;
		}
		ok = other_side() && ok;
	}
	RADIO_ProbeBegin();
	listen_start();
	return ok;
}

static AppsResult_t qsy_key(void)
{
	char t[22], *o = t;
	PkQsy q;

	if (going()) {
		s_go = true;
		s_leave_set = false;                 /* this side stays as it is */
		return APPS_EXIT;
	}
	s_del_ms = 0;
	if (s_list->n)
		mark(marked());                  /* one heard now does not take its place */
	if (!qsy_of(&q)) {
		note("NO FREQUENCY IN IT");
		return APPS_STAY;
	}
	if (!qsy(&q)) {
		note("NOT POSSIBLE NOW");
		return APPS_STAY;
	}
	*o++ = APP_Side() == 'A' ? 'B' : 'A';
	o = put_freq(put(o, " "), q.rx);
	if (q.tone)
		o = put_n(put(o, q.both ? " C" : " T"), q.tone);
	if (q.tx)
		put_n(put(o, q.tx > q.rx ? " +" : " -"), (q.tx > q.rx ? q.tx - q.rx : q.rx - q.tx) / 100u);
	note(t);
	s_del_ms = gAppsUptimeMs ? gAppsUptimeMs : 1u;
	s_del_key = 6;
	return APPS_STAY;
}

static AppsResult_t list_key(KEY_Code_t k, int d)   /* the keys that both lists have */
{
	if (k == KEY_ACT_EXIT) {
		s_bye_from = s_view;
		s_bye_ms = gAppsUptimeMs;
		mode_look();
		s_keep = s_mod_on;                   /* as it is now */
		go(V_BYE);
	} else if (k == KEY_STAR)
		go(s_view == V_LIST ? V_MSGS : V_LIST);
	else if (d == 0) {
		s_sel_row = s_page = 0;
		go(V_SETUP);
	} else if (d == 7) {
		s_level_from = s_view;
		go(V_LEVEL);
	} else if (d == 1) {
		s_bcn_now = can_beacon();
		note(s_bcn_now ? "BEACON: WAITING" : s_set.call[0] ? "SET POSITION: KEY 0" : "SET YOUR CALL: KEY 0");
	} else if (d == 5) {
		if (s_ph) {
			ph_stop();
			note("STOPPED");
		} else
			note(!s_set.call[0] ? "SET YOUR CALL: KEY 0" : ph_start(PH_TIME) ? "START APRS NG GPS" : "NO BLUETOOTH HERE");
	} else if (d == 2 && s_view == V_LIST && s_list->n)
		write_to(s_list->s[marked()].p.call);
	else if (d == 2 && s_view == V_MSGS && s_set.msgs)
		write_to(s_list->v.msgs[s_msg].call);
	else if (d == 3) {
		write_to("");
	}
	return APPS_STAY;
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k), i;
	bool move = k == KEY_ACT_UP || k == KEY_ACT_DOWN;
	char y[SY_ROOM];

	if (!s_w)
		return APPS_EXIT;
	if (KEY_IS_LONG(k))
		return APPS_STAY;
	s_key_ms = gAppsUptimeMs;
	s_dirty = true;
	if (s_alert) {
		alert_key(k);
		return APPS_STAY;
	}
	if (s_view == V_HELP && (k == KEY_ACT_EXIT || k == KEY_ACT_AB)) {
		s_view = s_help_from;                /* not go(): what was being typed is still there */
		s_full = true;
		return APPS_STAY;
	}
	if (k == KEY_ACT_AB && s_view != V_HELP && s_view != V_BYE) {
		s_del_ms = 0;
		s_help = (uint8_t)help_for(s_view);
		s_help_from = s_view;
		s_view = V_HELP;
		s_full = true;
		return APPS_STAY;
	}
	if ((d == 8 || d == 9) && (s_view == V_LIST || s_view == V_STATION || s_view == V_MSGS || s_view == V_MSG)) {
		delete_key(d);
		return APPS_STAY;
	}
	if (d == 6 && s_view <= V_MSG)
		return qsy_key();
	if (s_del_ms)
		s_note = false;
	s_del_ms = 0;
	switch (s_view) {
	case V_BYE:
		if (d == 1 || (d == 2 && s_mod_id >= 0)) {
			s_keep = d == 2;
			return close_app();
		}
		if (k == KEY_ACT_EXIT || k == KEY_ACT_MENU)
			return close_app();
		if (move) {
			s_keep = !s_keep && s_mod_id >= 0;
			s_bye_ms = gAppsUptimeMs;
		} else if (d == 0)
			go(s_bye_from);
		break;
	case V_BT:
		if (d == 1) {
			const MenuFeature_t *m = menu();
			int id = menu_row("BLUETOOTH", 0);

			if (m && id >= 0 && !m->put(id, "0")) {
				s_bt_off = true;
				note(s_bt_link ? "CLOSE AND OPEN AGAIN" : "BLUETOOTH IS OFF NOW");
			} else
				note("USE THE RADIO'S MENU");
			go(V_LIST);
		} else if (d == 2 || k == KEY_ACT_EXIT)
			go(V_LIST);
		break;
	case V_SYMBOL:
		if (k == KEY_ACT_EXIT)
			go(V_SETUP);
		else if (move)
			s_sym = step(k, s_sym, SY_COUNT);
		else if (d >= 2)
			s_sym = (uint8_t)sy_letter(s_sym, (unsigned)d);
		else if (d == 1 && (sy_get(s_sym, y), y[0] != '/')) {
			char t[2] = { s_overlay, 0 };

			type_text(V_OVER, t);
		} else if (k == KEY_ACT_MENU) {
			sy_get(s_sym, y);
			s_tx.symbol = (uint8_t)y[1];
			s_tx.table = (uint8_t)(y[0] != '/' && s_overlay ? s_overlay : y[0]);
			changed();
			go(V_SETUP);
		}
		break;
	case V_LIST:
		i = marked();
		if (move && s_list->n)
			mark(step(k, (unsigned)i, s_list->n));
		else if (k == KEY_ACT_MENU && s_list->n) {
			mark(i);
			go(V_STATION);
		} else if (d == 4 && s_list->n)
			next_rule(s_list->s[i].p.call);
		else
			return list_key(k, d);
		break;
	case V_MSGS:
		if (move && s_set.msgs)
			s_msg = step(k, s_msg, s_set.msgs);
		else if (k == KEY_ACT_MENU && s_set.msgs) {
			read_msg(s_msg);
			go(V_MSG);
		} else
			return list_key(k, d);
		break;
	case V_MSG:
		if (k == KEY_STAR) {                 /* not for a bulletin */
			s_chat = !s_chat && of_talk(s_msg);
			s_full = true;
			break;
		}
		if (talk()) {                        /* a key was pressed, so somebody has seen them */
			for (unsigned j = s_msg; j <= s_talk_top; j++)
				if (of_talk(j))
					read_msg(j);
			if (move) {                  /* the older ones are above */
				for (i = s_msg; (i += k == KEY_ACT_UP ? 1 : -1) >= 0 && i < s_set.msgs;)
					if (of_talk((unsigned)i)) {
						read_msg((unsigned)i);
						s_msg = (uint8_t)i;
						break;
					}
				break;
			}
		}
		if (move) {
			s_msg = step(k, s_msg, s_set.msgs);
			read_msg(s_msg);
			s_full = true;
		} else if (k == KEY_ACT_EXIT)
			go(V_MSGS);
		else if (d == 2)
			write_now();
		else if (k == KEY_ACT_MENU) {
			Msg *m = &s_list->v.msgs[s_msg];

			if (!(m->flags & M_OUT) || (talk() && !(m->flags & (M_LOST | M_REJ)))) {
				write_to(m->call);
			} else if (m->flags & (M_LOST | M_REJ)) {
				m->flags &= (uint8_t)~(M_ENDED | M_OLD);
				m->tries = 0;
				m->ms = gAppsUptimeMs;
				changed();
				if (!talk())
					go(V_MSGS);
			}
		}
		break;
	case V_REPLY:
		if (k == KEY_ACT_EXIT)
			go(s_write_from);
		else if (move)
			s_reply = step(k, s_reply, REPLIES + 1u);
		else if (k == KEY_ACT_MENU || (d >= 1 && d <= (int)REPLIES + 1)) {
			s_reply = d >= 1 ? (uint8_t)(d - 1) : s_reply;
			if (!s_reply)
				type_text(V_TEXT, "");
			else {
				send_text(s_w->to, s_tx.reply[s_reply - 1u]);
				go(after_sending());
			}
		}
		break;
	case V_REPLIES:
		if (k == KEY_ACT_EXIT)
			go(V_SETUP);
		else if (move)
			s_reply = step(k, s_reply, REPLIES);
		else if (k == KEY_ACT_MENU || (d >= 1 && d <= (int)REPLIES)) {
			s_reply = d >= 1 ? (uint8_t)(d - 1) : s_reply;
			type_text(V_RTEXT, s_tx.reply[s_reply]);
		}
		break;
	case V_STATION:
		i = marked();
		if (k == KEY_ACT_EXIT || !s_list->n)
			go(V_LIST);
		else if (d == 4)
			next_rule(s_list->s[i].p.call);
		else if (d == 2)
			write_to(s_list->s[i].p.call);
		else if (k == KEY_STAR) {
			mark(i);
			s_chat = !s_chat;
			s_full = true;
		} else if (move) {
			mark(step(k, (unsigned)i, s_list->n));
			s_full = true;
		}
		break;
	case V_SETUP:
		setup_key(k, d);
		break;
	case V_CALLS:
		if (k == KEY_ACT_EXIT)
			go(V_SETUP);
		else if (d == 1 && s_set.calls < CALLS)
			type_text(V_ADD, "");
		else if (!s_set.calls)
			break;
		else if (move)
			s_call = step(k, s_call, s_set.calls);
		else if (d == 2)
			any_ssid();
		else if (d == 3)
			drop_call(s_call);
		else if (k == KEY_ACT_MENU) {
			CallItem *c = &s_list->v.calls[s_call];

			c->what = c->what == AL_ALWAYS ? AL_NEVER : AL_ALWAYS;
			changed();
		}
		break;
	case V_CALL:
	case V_GRID:
	case V_ADD:
	case V_OVER:
	case V_TO:
	case V_TEXT:
	case V_BTEXT:
	case V_PTEXT:
	case V_RTEXT:
		text_key(k);
		break;
	case V_HOURS:
	case V_KM:
	case V_EVERY:
		number_key(k, d);
		break;
	case V_PATH:
		if (k == KEY_ACT_EXIT)
			go(V_SETUP);
		else if (move)
			s_path = step(k, s_path, PATHS);
		else if (k == KEY_ACT_MENU || (d >= 1 && d <= (int)PATHS)) {
			s_path = d >= 1 ? (uint8_t)(d - 1) : s_path;
			if (s_path == P_TYPED)
				type_text(V_PTEXT, s_more.path);
			else {
				s_tx.path = s_path;
				changed();
				go(V_SETUP);
			}
		}
		break;
	case V_MODE:
		if (move)
			s_sel_row = step(k, s_sel_row, MODES);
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
	case V_TIME:
	case V_LAT:
	case V_LON:
		typing_key(k, d);
		break;
	case V_LEVEL:
		if (k == KEY_ACT_EXIT)
			go(s_level_from);
		else if (d >= 1 && d <= 4)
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
		if (move)
			s_help = step(k, s_help, HELPS);
	}
	return APPS_STAY;
}

/* ------------------------------------------------------------------------------------------------ in and out */
static void release(void)
{
	free(s_w);
	s_w = 0;
}

static void mode_end(void)
{
	if (!s_w)
		return;
	listen_stop();
	if (s_ph)
		BT_LeScanStop();
	s_ph = false;
	s_list->mode_ms = gAppsUptimeMs ? gAppsUptimeMs : 1u;
	s_list->mode_freq = s_mode_freq;
	seal();
	BK4819_WriteRegister(0x2Bu, s_keep2b);
	RADIO_Apply();
	release();
}

static void mode_deaf(void)                  /* it tries again every 5 s, but says so only once */
{
	if (!s_told)
		say(gMonBt ? "TURN BLUETOOTH OFF" : "APRS: NO AUDIO", COLOR_WARN, SAY_NOTICE);
	s_told = true;
}

/* The input is lost when the radio goes to sleep with its screen, as the system then closes the DAC: opened again. */
static void mode_hears(void)
{
	bool lost = !(DAC_DRIVE & DRIVE_ON);

	if (s_swing != SWING_NEW && s_swing < SWING_MIN) {
		if (s_silent < 255u)
			s_silent++;
	} else
		s_silent = 0;
	if (!lost && s_on && s_silent < 200u)    /* 2 s: an open receiver always hisses */
		return;
	if (gAppsUptimeMs - s_start_ms < 5000u)
		return;
	s_start_ms = gAppsUptimeMs;
	s_silent = 0;
	listen_start();
	if (!s_on)
		mode_deaf();
}

static bool dual_watch(void)                 /* English menus only: with others the system's own notice is all there is */
{
	const MenuFeature_t *m = menu();
	int id = menu_row("WATCH MODE", 0);
	SetRow_t r;

	return id >= 0 && m->get(id, &r) && r.b == 2;   /* SINGLE VFO, SINGLE WATCH, DUAL WATCH */
}

static void mode_notice(bool dw)
{
	char t[22];

	if (dw && dual_watch())
		say(DW_TEXT, COLOR_WARN, SAY_NOTICE);
	if (gMonBt)
		say("TURN BLUETOOTH OFF", COLOR_WARN, SAY_NOTICE);
	if (s_mode_freq != s_set.freq) {
		put_freq(put(t, "RX ONLY, NOT "), s_set.freq);
		say(t, COLOR_WARN, SAY_NOTICE);
	}
}

static void mode_tick(bool run)
{
	uint32_t now = gAppsUptimeMs, len;

	if (!run)
		mode_end();
	if (!s_w)
		return;
	receive();
	/* An app cannot see whether the menu still covers the main screen after MODULATION was changed there. */
	if (s_notice_ms && !s_says && now - s_notice_ms >= 15000u) {
		s_notice_ms = 0;
		mode_notice(true);
	}
	say_tick();
	mode_hears();
	mode_regs();
	filters();
	ph_tick();
	sending();
	/* The system gives an app its place in the flash only while it opens. So for a new message the mode ends here, by giving the
	 * scratch RAM back, and the system starts it again at once: enter() then saves. */
	if (s_save && !s_ph && !s_active && !s_acks && (!s_says || now - s_change_ms > 60000u) && now - s_busy_ms > 500u && now - s_change_ms > 5000u && now - s_save_ms > 30000u) {
		s_save_ms = now;
		s_list->saving = 1;
		(void)SCRATCH_Get(&len);             /* mode_end has run when this returns: nothing of ours is left to touch */
	}
}

static void mode_start(void)
{
	/* started again where it was, as after saving: nothing to say. Another frequency starts it again too, and that is news. */
	bool on = s_list->mode_ms && gAppsUptimeMs - s_list->mode_ms < 5000u, again = on && s_list->mode_freq == gAppMode;

	s_mode_freq = gAppMode;
	s_start_ms = gAppsUptimeMs;
	s_keep2b = BK4819_ReadRegister(0x2Bu);
	if (s_save)
		save(true);
	s_save_ms = gAppsUptimeMs - (again ? 0 : 30000u);
	listen_start();
	/* Back on this side, the system has just said DW PAUSED. A little while after the last time that may be so too, or it was only a
	 * transmission: then it is not said again but ended in time. Another frequency alone brings none. */
	if (!s_list->saving && (!on || again) && dual_watch()) {
		s_dw = on ? 2 : 1;
		s_dw_ms = gAppsUptimeMs;
	}
	if (!again) {
		s_quiet_ms = gAppsUptimeMs;
		mode_notice(false);
		if (!on)
			s_notice_ms = gAppsUptimeMs ? gAppsUptimeMs : 1u;
	} else
		s_quiet_ms = gAppsUptimeMs - SAY_WAIT;
	s_list->saving = 0;
	if (!s_on)
		mode_deaf();
}

static void enter(void)
{
	uint32_t len = 0;
	uint8_t *ram = SCRATCH_Get(&len);

	bool bt = gMonBt != 0;

	s_mode = gAppMode != 0;
	if (!s_mode)
		bt_quiet();                          /* before malloc: a heap of Bluetooth's goes with it */
	s_w = (Work *)malloc(sizeof *s_w);
	if (!s_w)
		return;
	memset(s_w, 0, sizeof *s_w);
	s_list = (Kept *)(void *)ram;
	if (s_list->key != KEPT_KEY || s_list->n > STATIONS || s_list->sum != list_sum() || s_list->stamp > gAppsUptimeMs) {
		memset(s_list, 0, sizeof *s_list);
		s_list->key = KEPT_KEY;
		load();
		seal();
	}
	if (s_mode) {
		mode_start();
		return;
	}
	if (bt)
		s_view = V_BT;
	s_full = s_ph_open = true;
	s_key_ms = s_draw_ms = gAppsUptimeMs;
	RADIO_ProbeBegin();
	s_keep2b = BK4819_ReadRegister(0x2Bu);
	listen_start();
}

static void leave(void)
{
	if (!s_w)
		return;
	if (s_mode) {                            /* at once after enter */
		if (!APP_Background(mode_tick))
			mode_end();
		return;
	}
	listen_stop();
	if (s_ph)
		BT_LeScanStop();
	s_ph = false;
	TEXT_End();
	save(true);
	seal();                                  /* what the flash did not take goes on from here the next time */
	BK4819_WriteRegister(0x2Bu, s_keep2b);
	RADIO_ProbeEnd();
	if (s_held)
		APP_HoldSaves(false);
	if (s_leave_set)
		mode_set();
	if (s_go)
		(void)other_side();
	release();
	if (s_bt_off)
		BT_Init(0);                          /* last: a heap of Bluetooth's goes with it */
}

static AppsResult_t tick(bool full)
{
	if (!s_w) {
		if (full) {
			Clear("APRS NG", "");
			Print(3, "NO MEMORY", COLOR_WARN);
			Print(9, "EXIT BACK", COLOR_DIM);
		}
		return APPS_STAY;
	}
	receive();
	if (s_on)
		filters();
	show_alerts();
	ph_tick();
	sending();
	save(false);
	draw(full);
	return s_view == V_BYE && gAppsUptimeMs - s_bye_ms >= BYE_MS ? close_app() : APPS_STAY;
}

USER_APP_RX("APRS NG", enter, key, tick, leave,
	"A/B  HELP PAGES\n"
	"UP/DN  PICK\n"
	"MENU  OPEN\n"
	"EXIT  BACK, CLOSE\n"
	"*  OTHER LIST\n"
	"0  SETUP\n"
	"1  MY BEACON\n"
	"2  WRITE\n"
	"3  WRITE TO\n"
	"4  ALERT RULE\n"
	"5  PHONE GPS\n"
	"6  QSY\n"
	"7  LEVEL\n"
	"X2 8  DELETE\n"
	"X2 9  DELETE ALL\n"
	"KEYS OF THE LISTS. A/B EXPLAINS EACH SCREEN.");
#ifdef __clang__
#pragma clang attribute pop
#endif
