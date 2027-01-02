/* The app's screens, keys, alerts and saved data on a PC, with the radio imitated. FW: a checkout of the firmware's source.
 * gcc -no-pie -g -fsanitize=address,undefined -I.. -I$FW/src -I$FW/src/driver -o /tmp/st screens_test.c ../ng_alert.c \
 *     ../ng_packet.c ../ng_hdlc.c ../afsk_rx.c ../ng_phone.c ../ng_send.c ../ng_symbol.c ../ng_text.c $FW/src/ui/textentry.c && /tmp/st        (/tmp/st -v shows every screen) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../aprs_ng.c"
static int bad, done, verbose, notified;

/* ---- the radio */
static uint8_t scratch[0x4000] __attribute__((aligned(8)));
static uint8_t flash[4096];
static uint32_t flash_key, flash_len, saves, flash_no;
static char scr[11][40];
uint32_t gAppsUptimeMs = 5000;
uint8_t gMonBt;
BtLeStats_t gBtLe;
static void end_bg(void);
uint8_t *SCRATCH_Get(uint32_t *n) { end_bg(); *n = sizeof scratch; return scratch; }
static uint32_t f_load(uint32_t k, void *b, uint32_t n) { if (k != flash_key) return 0; n = n < flash_len ? n : flash_len; memcpy(b, flash, n); return n; }
static uint32_t f_save(uint32_t k, const void *b, uint32_t n) { if (flash_no || n > 4076) return 0; flash_key = k; flash_len = n; memcpy(flash, b, n); saves++; return n; }
static const StorageFeature_t STORE = { .size = sizeof(StorageFeature_t), .rev = 2, .load = f_load, .save = f_save };
/* the radio's menu: a key's list with our name in it, MODULATION, BLUETOOTH */
static int set_at[5] = { 0, 1, 1, 1 }, puts_n, tuned; static bool no_menu; static const char *put_refused;
static const char *OPT[5][6] = { { "NONE", "FM", "LAMP", "SCAN", "APRS NG" }, { "AUTO", "FM", "AM", "USB", "NXDN48", "APRS" }, { "OFF", "ON" }, { "SINGLE VFO", "SINGLE WATCH", "DUAL WATCH" }, { "A", "B" } };
static int m_sections(void) { return 2; }
static int m_row(int s, int r) { return s == 0 ? (r == 0 ? 10 : -1) : r < 4 ? 11 + r : -1; }
static bool m_get(int id, SetRow_t *o) { static const char *const N[5] = { "= PRESS", "MODULATION", "BLUETOOTH", "WATCH MODE", "A/B" }; static const int A[5] = { 5, 6, 2, 3, 2 }; o->name = N[id - 10]; o->kind = SETK_LIST; o->a = A[id - 10]; o->b = set_at[id - 10]; return true; }
static const char *m_option(int id, int k, char *b) { snprintf(b, 24, "%s", OPT[id - 10][k]); return b; }
static void swap_sides(int to);
static const char *m_put(int id, const char *v) { if (put_refused) return put_refused; if (s_on) { bad++; if (id == 11 || id == 14) puts("WRONG: the receiver is still ours"); else bad--; } set_at[id - 10] = atoi(v); puts_n++; if (id == 14) swap_sides(atoi(v)); if (id == 12) gMonBt = (uint8_t)atoi(v); return 0; }
static const MenuFeature_t MENU = { .size = sizeof(MenuFeature_t), .rev = 2, .sections = m_sections, .row = m_row, .get = m_get, .option = m_option, .put = m_put };
const void *SYS_Feature(uint16_t id, uint16_t rev) { (void)rev; return id == SYS_FEATURE_STORE ? (const void *)&STORE : id == SYS_FEATURE_MENU && !no_menu ? (const void *)&MENU : 0; }
static int side; char APP_Side(void) { return side ? 'B' : 'A'; }
static bool on_channel;
bool APP_ChannelMode(void) { return on_channel; }
static void row(int r, const char *t, uint16_t c)
{
	(void)c;
	if (strlen(t) > 21) { bad++; printf("WRONG: %zu characters: %s\n", strlen(t), t); }
	for (const char *p = t; *p; p++) if (*p < ' ' || *p > '~' || (*p >= 'a' && *p <= 'z' && s_view != V_SYMBOL)) { bad++; printf("WRONG character in %s\n", t); break; }
	snprintf(scr[r + 1], sizeof scr[0], "%s", t);
}
static int bar_w;
static int clocks;
uint8_t UI_PrintString(const char *t, uint8_t x, uint8_t y, uint16_t c, uint16_t bg, uint8_t k) { char b[24]; int n = snprintf(b, sizeof b, "%s", t); (void)bg; if (k == 1 && n == 5) { clocks++; if (x != 98 || (y != 104 && y != 38) || c != C_GRAY || strncmp(scr[(y - 5) / 11] + 16, t, 5)) { bad++; printf("WRONG clock %s\n", t); } return 0; } if (k == 1 && n == 10) { if (strncmp(scr[(y - 5) / 11], t, 10)) { bad++; printf("WRONG over the row: %s\n", t); } return 0; } if (k == 1) { if (n != 1 || y != 115 || scr[10][(x - 2) / 6] != t[0]) { bad++; printf("WRONG key %s\n", t); } return 0; } if (n > 10 || k != 2) { bad++; printf("WRONG: large: %s\n", t); } while (n && b[n - 1] == ' ') b[--n] = 0; row((y - 18) / 11, b, c); return 0; }
void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c) { (void)x; (void)w; (void)c; if (y + h > 128 || x + w > 128) { bad++; puts("WRONG: off the screen"); } if (y == 126) { bar_w = x ? x : w; return; } if (h == 1) return; if (w == 1) { if (y != 115 || h != 8 || scr[10][(x - 4) / 6] != ' ') { bad++; puts("WRONG: a line over a letter"); } scr[10][(x - 4) / 6] = '|'; return; } bar_w = 0; for (int i = 1; i < 11; i++) scr[i][0] = 0; }
void UI_TitleBar(const char *l, const char *r) { snprintf(scr[0], sizeof scr[0], "%-*s%s", (int)(20 - strlen(r)), l, r); if (strlen(l) + strlen(r) > 14) { bad++; printf("WRONG title %s\n", scr[0]); } }
uint8_t UI_PrintPadded(const char *t, uint8_t x, uint8_t y, uint16_t c, uint16_t bg, uint8_t n) { (void)x; (void)bg; (void)n; row((y - 16) / 11, t, c); return 0; }
void APP_Notify(void) { notified++; }
static bool bt_scan; static int bt_starts; static BT_LeReport_t bt_q; static bool bt_has;
bool BT_IsConnected(void) { return false; }
uint8_t BT_Caps(void) { return BT_CAP_LE_SCAN; }
bool BT_LeScanStart(bool a) { if (a) { bad++; puts("WRONG: it asks for more"); } bt_scan = true; bt_has = false; bt_starts++; gBtLe.step = 6; return true; }
void BT_LeScanStop(void) { bt_scan = false; gBtLe.step = 0; }
bool BT_LePoll(BT_LeReport_t *o) { if (!bt_scan || !bt_has) return false; *o = bt_q; bt_has = false; return true; }
void BT_Init(BT_ReceiveHandler_t on) { (void)on; }
uint16_t BK4819_ReadRegister(uint8_t r) { (void)r; return 0; }
/* the transmitter: the tones back to bits, the bits to the frame, and of the frame what it says */
Vfo_t gVfo = { .freq = 43000000, .mod = MOD_AM, .tx_tone = 1000, .rx_only = true, .power = POWER_LOW };
/* the two sides: what is not shown is kept here */
static Vfo_t other; static int other_mod = 1; static bool other_ch, on_channel_, copy_no; static int held;
static void swap_sides(int to) { if (to == side) return; side = to; Vfo_t v = gVfo; gVfo = other; other = v; int m = set_at[1]; set_at[1] = other_mod; other_mod = m; on_channel_ = on_channel; on_channel = other_ch; other_ch = on_channel_; }
void APP_HoldSaves(bool on) { held = on; }
uint16_t TONE_FromCtcss(uint32_t t) { return t == 884 ? 885 : t == 1234 ? 1230 : 0; }
bool APP_CopySave(uint32_t f, uint16_t tone, int ch) { if (copy_no) return false; if (ch != -1 || s_on) { bad++; puts("WRONG copy"); } on_channel = false; gVfo.freq = f; gVfo.tx_freq = 0; gVfo.rx_only = false; gVfo.rx_tone = gVfo.tx_tone = tone; return true; }
static char sent[200], sent_from[8]; static unsigned sents, sent_path; static bool on_air; static const char *refusal; static uint32_t raw; static uint16_t rssi = 60;
static uint8_t air[200]; static unsigned air_n, air_bits, air_ones, air_byte; static int air_was = 1; static bool air_in;
static void air_bit(int one)
{
	if (one) { if (++air_ones > 6) air_in = false; }
	else {
		unsigned ones = air_ones;
		air_ones = 0;
		if (ones == 6) { if (air_in && air_n > 17) { unsigned at = 14; while (!(air[at - 1] & 1)) at += 7; sent_path = at / 7 - 2; sents++;
				if (hd_fcs(air, air_n - 2) != (air[air_n - 2] | air[air_n - 1] << 8)) { bad++; puts("WRONG FCS"); }
				for (int i = 0; i < 6; i++) { sent_from[i] = (char)(air[7 + i] >> 1); }
				snprintf(sent, sizeof sent, "%.*s", (int)(air_n - at - 4), (char *)air + at + 2); }
			air_in = true; air_n = air_bits = air_byte = 0; return; }
		if (ones == 5) return;
	}
	if (!air_in) return;
	air_byte |= (unsigned)one << air_bits;
	if (++air_bits == 8) { if (air_n < sizeof air) air[air_n++] = (uint8_t)air_byte; air_bits = air_byte = 0; }
}
void BK4819_WriteRegister(uint8_t r, uint16_t v) { if (r != 0x71 || !on_air) return; int high = v < 18000; air_bit(high == air_was); air_was = high; }
bool APP_TuneFreq(uint32_t f) { gVfo.freq = f; tuned++; return true; }
const char *RADIO_TxRefusal(void) { return refusal; }
bool RADIO_StartTx(void) { if (gVfo.freq != s_set.freq || gVfo.rx_only || gVfo.tx_tone || gVfo.mod != MOD_FM || s_on) { bad++; puts("WRONG state to transmit in"); } on_air = true; air_in = false; air_ones = 0; return true; }
void RADIO_EndTx(void) { on_air = false; }
bool RADIO_TxTone(uint8_t c, bool m) { if (c != 17 || m) { bad++; puts("WRONG tone"); } return on_air; }
void RADIO_TxToneOff(void) {}
uint32_t SYSTEM_Raw(void) { return raw += 977; }
uint32_t SYSTEM_TicksPerSec(void) { return 240000; }
void SYSTEM_WatchdogClear(void) {}
void RADIO_ProbeBegin(void) {}
void RADIO_ProbeEnd(void) {}
void RADIO_ProbeListen(uint32_t f) { (void)f; }
bool FMRX_BeepPrepare(void) { DAC_DRIVE |= DRIVE_LET | DRIVE_ON; return true; }
uint32_t gAppMode; static char said[24]; static void (*bg)(bool); static int applied;
void APP_ModeSay(const char *t, uint16_t c) { (void)c; if (strlen(t) > 21) { bad++; printf("WRONG: long for the main screen: %s\n", t); } snprintf(said, sizeof said, "%s", t); }
bool APP_Background(void (*t)(bool)) { bg = t; return true; }
void RADIO_Apply(void) { applied++; }
uint16_t BK4819_GetRSSI(void) { return rssi; }
bool WIRE_Start(WireTap_t t) { (void)t; return true; }
void WIRE_Stop(void) {}
uint16_t RADIO_ProbeLevel(void) { return rssi; }
uint32_t WIRE_Filled(void) { return 0; }

static void end_bg(void) { void (*t)(bool) = bg; bg = 0; if (t) t(false); }

/* ---- the hand */
static bool open_app;
static void run(uint32_t ms)
{
	for (uint32_t t = 0; t < ms; t += 20) {
		gAppsUptimeMs += 20;
		if (open_app && APP_USER.tick(false) == APPS_EXIT) { APP_USER.leave(); open_app = false; }
	}
}
static void press(KEY_Code_t k) { if (APP_USER.key(k) == APPS_EXIT) { APP_USER.leave(); open_app = false; } else run(200); }
static void open_it(void) { APP_USER.enter(); APP_USER.tick(true); open_app = true; run(300); }
/* 0-9 * #, M MENU, E EXIT, U D, H help; a space waits more than a second */
static void keys(const char *k)
{
	static const KEY_Code_t N[10] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9 };

	for (; *k; k++)
		if (*k == ' ') run(1100);
		else press(*k >= '0' && *k <= '9' ? N[*k - '0'] : *k == '*' ? KEY_STAR : *k == '#' ? KEY_HASH : *k == 'M' ? KEY_ACT_MENU
			: *k == 'E' ? KEY_ACT_EXIT : *k == 'U' ? KEY_ACT_UP : *k == 'D' ? KEY_ACT_DOWN : KEY_ACT_AB);
}
static void show(const char *what)
{
	run(300);
	if (!verbose) return;
	printf("---- %s\n", what);
	for (int i = 0; i < 11; i++) printf("|%-20s|\n", scr[i]);
}
/* the bottom row without its spaces: its two halves go to the ends */
static bool starts(const char *is, const char *want, bool loose) { for (;; is++, want++) { while (loose && *is == ' ') is++; while (loose && *want == ' ') want++; if (!*want) return true; if (*is != *want) return false; } }
static void see(const char *what, int r, const char *want) { show(what); done++; if (!starts(scr[r], want, r == 10)) { bad++; printf("WRONG %s: row %d is \"%s\", not \"%s\"\n", what, r, scr[r], want); } }
static void is(const char *what, long got, long want) { done++; if (got != want) { bad++; printf("WRONG %s: %ld, not %ld\n", what, got, want); } }
static unsigned adr(uint8_t *f, const char *c, int last)
{
	unsigned s = 0, i = 0;
	for (; i < 6; i++) f[i] = (uint8_t)((*c && *c != '-' ? *c++ : ' ') << 1);
	if (*c == '-') s = (unsigned)atoi(c + 1);
	f[6] = (uint8_t)(0x60 | s << 1 | (unsigned)last);
	return 7;
}
static void hear(const char *from, const char *digi, const char *info)
{
	uint8_t f[400];
	unsigned n = adr(f, "APRS", 0);
	n += adr(f + n, from, !*digi);
	if (*digi) { n += adr(f + n, digi, 1); f[n - 1] |= 0x80; }
	f[n++] = 3; f[n++] = 0xF0;
	memcpy(f + n, info, strlen(info));
	frame(f, n + (unsigned)strlen(info), false);
	run(2000);
}
static void fresh(void)                      /* the system clears the app's RAM when it opens */
{
	s_go = s_held = false; s_del_ms = 0;
	s_view = s_alert = s_page = s_msg = s_call = s_call_top = s_sel_row = 0;
	s_sel[0] = 0; s_note = s_active = s_bcn_now = s_told = s_leave_set = s_bt_off = s_keep = s_mod_on = false; s_notice_ms = 0; s_says = 0; s_saying = false; s_dw = 0; s_change_ms = s_save_ms = 0; s_acks = 0; s_floor = 0; memset(s_last_ms, 0, sizeof s_last_ms);
}
static void setting(void) { s_set.lat = -156677; s_set.lon = -298810; s_set.has_pos = 1; memcpy(s_set.call, "PP5PK-7", 8); changed(); run(6000); }

static void PHONE(const char *call, unsigned age, int32_t lat, int32_t lon)
{
	unsigned c = (unsigned)strlen(call); uint8_t *d = bt_q.data; memset(&bt_q, 0, sizeof bt_q);
	uint8_t h[8] = { (uint8_t)(15 + c), 0xFF, 0xFF, 0xFF, 'N', 'G', 1, (uint8_t)age }; memcpy(d, h, 8); memcpy(d + 8, &lat, 4); memcpy(d + 12, &lon, 4); memcpy(d + 16, call, c); bt_q.len = (uint8_t)(16 + c); bt_has = true;
}
int main(int argc, char **argv)
{
	verbose = argc > 1 && !strcmp(argv[1], "-v");
	setvbuf(stdout, 0, _IONBF, 0);
	if (mmap((void *)0x1E0000, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED) { perror("mmap"); return 2; }
	open_it(); see("first", 0, "BEACONS"); is("the frequency at first", s_set.freq, 14557000); s_set.freq = 14439000; s_set.mode = MODE_FIX;
	s_set.has_pos = 0; changed();
	keys("*"); see("messages, no call", 3, "SET YOUR CALL");
	keys("0"); see("setup", 1, ">1 CALL          NONE"); keys("1"); keys("7 7#5#7551#7"); see("typing the call", 3, "PP5PK-7"); keys("M"); see("typed", 1, ">1 CALL       PP5PK-7");
	keys("1****M"); see("wrong call", 5, "NOT A CALLSIGN"); keys("E"); see("kept", 1, ">1 CALL       PP5PK-7");
	keys("3"); keys("4#M"); see("wrong grid", 5, "NOT A LOCATOR"); keys("*4 4#53#222888"); see("grid", 3, "GG53CV"); keys("M"); see("grid set", 4, ">3 LOCATOR     GG53CV"); is("lat", s_set.lat, -156625);
	keys("2261116M0498017M"); is("lat typed", s_set.lat, -156670); see("position", 3, " 26.1117S 049.8017W");
	keys("*"); see("alerts", 1, ">1 BEACONS        ALL"); keys("3125"); see("km", 3, "12.5 KM"); keys("M"); see("km set", 3, ">3 MOVED BY    12.5KM"); keys("3M"); see("km 0", 5, "0.1 TO 99.9"); keys("5M"); is("0.5", s_set.moved_by, 5);
	keys("299M"); see("hours", 2, ">2 NEW AFTER      99H"); keys("212M4"); see("own", 4, ">4 OWN BEACON      ON"); keys("6"); see("line", 6, ">6 BEACON VIEW   LINE"); keys("67"); see("time", 7, ">7 BEACON TIME     7S"); keys("7"); see("time", 7, ">7 BEACON TIME    10S"); keys("7"); see("time", 7, ">7 BEACON TIME    15S"); keys("7"); see("time", 7, ">7 BEACON TIME    20S"); keys("7"); see("time", 7, ">7 BEACON TIME    30S"); keys("7"); see("time", 7, ">7 BEACON TIME     2S"); keys("7"); see("time", 7, ">7 BEACON TIME     3S"); keys("7"); see("time", 7, ">7 BEACON TIME     5S");
	keys("8"); see("msg time", 8, ">8 MSG TIME        5S"); keys("8"); see("msg", 8, ">8 MSG TIME       10S"); keys("8"); see("msg", 8, ">8 MSG TIME       15S"); keys("8"); see("msg", 8, ">8 MSG TIME       30S"); keys("8"); see("msg", 8, ">8 MSG TIME       60S"); keys("8"); see("hold", 8, ">8 MSG TIME      HOLD"); is("hold", msg_secs(), 0);
	keys("1"); see("rule", 9, "NOT HEARD FOR 12H"); keys("1"); see("rule 2", 9, "NEW OR MOVED 0.5KM"); keys("1"); see("rule 3", 9, "ONLY THE CALL LIST"); keys("1");
	keys("5"); see("no calls", 3, "THE LIST IS EMPTY"); keys("17 999#5M"); see("add a beginning", 1, ">PY5*          ALWAYS"); keys("2"); see("stays", 1, ">PY5*"); keys("M"); see("never", 1, ">PY5*           NEVER");
	keys("17 7#5#222 22 2221#9M"); show("second call"); keys("2"); see("any", 2, ">PP5CBC*"); keys("2"); see("none", 2, ">PP5CBC "); keys("3"); is("one left", s_set.calls, 1); keys("3"); is("empty", s_set.calls, 0); keys("E*"); see("radio", 1, ">1 RX MODE       STD+");
	keys("1"); see("mode", 2, ">2 STD+ (NOW)"); keys("E6"); see("units", 6, ">6 UNITS        MILES"); see("which", 9, "MILES, MPH, FEET"); show("UNITS"); keys("6"); see("units", 6, ">6 UNITS           KM"); see("which", 9, "KM, KM/H, METERS"); keys("E7"); see("level", 0, "LEVEL"); keys("E"); see("back", 0, "BEACONS"); keys("H"); see("help", 0, "BEACONS         1/12"); keys("H");

	unsigned nfb;
	/* beacons */
	setting(); keys(""); see("list", 0, "BEACONS");
	hear("PY5ABC-9", "", "!2607.00S/04950.00W>INDO PARA CURITIBA COM O CARRO NOVO"); see("new", 0, "NEW STATION"); see("who", 1, "PY5ABC-9"); is("light", notified, 1);
	run(4000); see("gone", 0, "BEACONS"); see("listed", 1, "PY5ABC-9");
	hear("PY5ABC-9", "PP5DIG-1", "!2607.00S/04950.00W>INDO PARA CURITIBA COM O CARRO NOVO"); is("the same, repeated", s_alert, NO_ALERT);
	hear("PY5ABC-9", "", "!2607.10S/04950.00W>OI"); see("small move", 0, "BEACON "); keys("M"); see("open", 1, "PY5ABC-9"); see("its rule", 10, "2 WRITE | 4 NORMAL"); keys("4"); see("always", 10, "2 WRITE | 4 ALWAYS"); keys("4"); see("never", 10, "2 WRITE | 4 NEVER"); keys("E");
	hear("PY5ABC-9", "", "!2617.10S/04950.00W>OI"); is("never", s_alert, NO_ALERT); keys("4"); see("note", 10, "PY5ABC-9: NORMAL"); run(6000); see("note gone", 10, "0 SETUP");
	s_set.rule = AL_MOVED; s_set.line = 1;
	hear("PY5ABC-9", "", "!2607.12S/04950.00W>OI"); see("back near its last alert", 10, "0 SETUP"); hear("PY5ABC-9", "", "!2607.40S/04950.00W>OI"); see("0.56 km", 10, "MOV PY5ABC-9"); run(6000);
	for (int i = 0; i < 7; i++) { char t[60]; sprintf(t, "!2607.%02dS/04950.00W>OI", 45 + i * 5); hear("PY5ABC-9", "", t); if (i < 4) is("slowly", s_note, 0); } see("slowly adds up", 10, "MOV PY5ABC-9");
	s_set.rule = AL_NEW; hear("PP5XYZ-15", "", "!2615.00S/05210.00W-"); see("line", 10, "NEW PP5XYZ-15   236KM"); hear("PP5XYZ-15", "", "!2616.00S/05010.00W-"); run(6000);
	gAppsUptimeMs += 12u * 3600000u; hear("PP5XYZ-15", "", "!2616.00S/05010.00W-"); see("12 h later", 10, "NEW PP5XYZ-15"); run(6000);
	s_set.line = 0; s_set.rule = AL_OFF; hear("PP5NEW", "", "!2616.00S/05010.00W-"); is("off", s_alert, NO_ALERT);
	hear("PP5PK-7", "PP5DIG-1", "!2616.00S/05010.00W-"); see("mine", 0, "MY BEACON"); see("via", 1, "HEARD VIA"); see("via", 2, "PP5DIG-1"); keys("E"); see("closed", 0, "BEACONS"); s_set.rule = AL_ALL;

	/* messages */
	unsigned k = notified;
	hear("PP5DIG-1", "", "}PY5ABC-9>APRS,TCPIP,PP5DIG-1*::PP5PK-7  :Chego as 18h no clube, leva o cabo do radio e a antena nova ok{12"); see("message", 0, "NEW MESSAGE"); see("from", 1, "MESSAGE FROM"); see("from", 2, "PY5ABC-9"); is("light", notified - k, 1);
	hear("PP5NEW", "", "!2617.00S/05010.00W-"); see("no beacon over it", 0, "NEW MESSAGE"); hear("PP5XYZ", "", ":PP5PK-7  :QSL, 73{3"); see("one more", 1, "MESSAGE FROM   1 MORE"); see("keys", 10, "2 WRITE | MENU REPLY"); s_set.msg_time = 1; s_full = true; see("no keys if it closes", 10, "1 MORE AFTER THIS"); see("no keys if it closes", 1, "MESSAGE FROM"); is("nothing after it", scr[1][12], 0); s_set.msg_time = 5; s_full = true; run(60000); see("it stays", 2, "PY5ABC-9");
	keys("E"); see("the next", 2, "PP5XYZ"); run(600); keys("M"); see("reply", 0, "PP5XYZ"); see("quick", 1, ">1 WRITE A MESSAGE"); see("quick", 2, " 2 OK"); see("last", 7, " 7 CALL YOU LATER"); keys("M"); see("write by MENU", 0, "PP5XYZ"); see("write", 10, "MENU SEND"); keys("E"); see("back to the replies", 1, ">1 WRITE A MESSAGE"); keys("E"); see("and to the message", 4, "QSL, 73"); keys("EMM"); see("from the list", 1, ">1 WRITE A MESSAGE"); keys("1"); see("write by 1", 10, "MENU SEND"); keys("EU"); see("up", 7, ">7 CALL YOU LATER"); keys("DM"); see("write", 10, "MENU SEND"); keys("EE"); see("opened", 4, "QSL, 73"); see("keys", 9, "2 WRITE  8 DELETE"); keys("2"); see("at once", 0, "PP5XYZ"); see("at once", 10, "MENU SEND"); keys("EE"); see("back in the message", 4, "QSL, 73"); keys("E"); see("both", 1, "PP5XYZ"); see("both", 3, "RECEIVED, READ"); see("both", 6, "PY5ABC-9  READ");
	hear("PP5XYZ", "PP5DIG-1", ":PP5PK-7  :QSL, 73{3"); hear("PP5XYZ", "", ":PP5PK-9  :NOT ME{4"); hear("PP5XYZ", "", ":PP5PK-7  :ack5"); hear("PP5XYZ", "", ":PP5PK    :NOT ME"); is("only two", s_set.msgs, 2); is("nothing shown", s_alert, NO_ALERT);
	keys("*01"); hear("PP5XYZ", "", ":PP5PK-7  :WHILE TYPING"); see("waits", 0, "MY CALLSIGN"); keys("E"); see("then", 0, "NEW MESSAGE"); s_set.msg_time = 1; run(11000); see("10 s", 0, "STATION"); keys("E"); see("still new", 8, "1 NEW MSG: KEY *");
	keys("*"); see("new", 0, "MESSAGES         1/3"); see("new", 1, "PP5XYZ"); see("new", 3, "RECEIVED, NEW"); see("how many", 10, "NEW: 1 | * BEACONS"); show("new in the list"); keys("D"); see("the second", 0, "MESSAGES         2/3"); keys("U"); keys("*");

	/* sending */
	keys("E"); s_alert = 0; s_view = V_LIST; s_set.rule = AL_OFF; s_set.own = 0; s_set.msg_time = 5; changed(); run(20000);
	is("acks", sents > 0, 1); k = sents; hear("PY5ABC-9", "", ":PP5PK-7  :OI{AB}"); run(5000); see("ack", 0, "NEW MESSAGE"); is("one ack", sents - k, 1); is("it says", strcmp(sent, ":PY5ABC-9 :ackAB}"), 0); is("from me", strcmp(sent_from, "PP5PK "), 0); is("path", sent_path, 2);
	hear("PY5ABC-9", "PP5DIG-1", ":PP5PK-7  :OI{AB}"); run(5000); is("not to the echo", sents - k, 1); run(15000); hear("PY5ABC-9", "", ":PP5PK-7  :OI{AB}"); run(5000); is("again later", sents - k, 2);
	k = sents; run(600); keys("M2"); see("sent list", 0, "MESSAGES"); see("sent", 3, "TO BE SENT"); run(6000); see("sent", 3, "SENT, WAITING"); is("says", strcmp(sent, ":PY5ABC-9 :OK{N001"), 0); hear("PY5ABC-9", "", ":PP5PK-7  :ackN001"); see("acked", 3, "SENT, ACKED"); see("note", 10, "PY5ABC-9: ACKED"); run(100000); is("once", sents - k, 1);
	k = sents; keys("2"); see("the replies here too", 2, " 2 OK"); keys("E"); see("back", 0, "MESSAGES"); keys("2M3 3#3M"); run(4000); is("to the one", strcmp(sent, ":PY5ABC-9 :DD3{N002"), 0); run(31000); is("30 s", sents - k, 2); run(50000); is("not yet", sents - k, 2); run(130000); is("3 more", sents - k, 4); run(60000); see("no ack", 3, "SENT, NO ACK"); is("no more", sents - k, 4);
	keys("M"); see("detail", 1, "SENT TO"); see("detail", 2, "PY5ABC-9"); see("detail", 4, "SENT 4, NO ACK"); see("again", 10, "MENU RESEND"); keys("M"); run(5000); is("again", sents - k, 5); hear("PY5ABC-9", "", ":PP5PK-7  :HELLO{XY}"); hear("PY5ABC-9", "", ":PP5PK-7  :ackN002}"); see("their message", 0, "NEW MESSAGE"); run(600); keys("E"); is("and their ack", s_list->v.msgs[1].flags & M_ACKED, M_ACKED); run(5000); is("its ack", strcmp(sent, ":PY5ABC-9 :ackXY}"), 0);
	refusal = "NO TX: BAND LOCKED BY THE LAW"; keys("3"); see("to whom", 0, "MESSAGE TO"); keys("7 7#5#99M"); see("replies to another", 0, "PP5X"); keys("M9M"); run(5000); see("refused", 1, "PP5X"); see("refused", 3, "SENT, NO ACK"); refusal = 0; is("mine back", gVfo.freq, 43000000); is("mode back", gVfo.mod, MOD_AM);
	keys("*"); k = sents; rssi = 120; run(1000); keys("1"); run(5000); is("busy", sents, k); see("waits", 9, "RX"); rssi = 60; run(5000); is("beacon", sents - k, 1); is("says", strncmp(sent, "=2606.77S/04948.10W[", 20), 0);
	keys("04"); see("symbols", 0, "SYMBOL"); see("walking", 4, ">WALKING"); see("its code", 4, ">WALKING          /["); keys("2"); see("A", 1, ">ADVISORY"); keys("22"); see("C", 4, ">CAMPING"); keys("DDD"); see("car", 4, ">CAR              \\>"); see("may have one", 8, "1 OVERLAY: NONE"); keys("1#7M"); see("overlay", 4, ">CAR              7>"); keys("M"); see("set", 5, ">4 SYMBOL       7 CAR"); k = sents; keys("E1"); run(5000); is("sent", strncmp(sent, "=2606.77S704948.10W>", 20), 0); keys("04U"); see("other", 4, ">CAR              />"); see("no overlay", 8, "OVERLAY: ONLY"); keys("M"); keys("5"); see("text of the beacon", 0, "BEACON TEXT"); keys("4 4 4M"); keys("6"); see("how often", 3, "0 MINUTES"); see("limits", 5, "1 TO 180"); show("INTERVAL"); keys("181M"); see("too much", 5, "1 TO 180"); is("too much", s_more.every, 0); is("still there", s_view, V_EVERY); keys("***0M"); see("off", 7, ">6 BEACON       KEY 1"); keys("6180M"); see("the most", 7, ">6 BEACON     180 MIN"); keys("61M"); see("the least", 7, ">6 BEACON       1 MIN"); k = sents; run(8000); run(185000); is("every minute", sents - k >= 3 && sents - k <= 4, 1); keys("6M"); is("empty is off", s_more.every, 0); keys("615M"); run(8000); see("station page", 7, ">6 BEACON      15 MIN"); see("text", 6, " 5 TEXT           GGG"); see("symbol", 5, " 4 SYMBOL         CAR"); k = sents; run(780000); is("not yet", sents, k); run(130000); is("by itself", sents - k, 1); is("says", strcmp(sent, "=2606.77S/04948.10W>GGG"), 0);
	keys("7"); see("paths", 3, ">3 WIDE1-1,WIDE2-1"); show("PATH"); keys("1"); see("path", 8, ">7 PATH          NONE"); keys("72"); see("path", 8, ">7 PATH       WIDE1-1"); k = sents; keys("EE0"); s_view = V_SETUP; s_page = 0;
	keys("74"); see("typing", 4, "AS WIDE1-1 WIDE2-1"); keys("9444"); keys("3 33"); keys("#1#11#1#"); keys("0"); show("typing a path"); keys("7 7#5#3444 4M"); see("typed", 8, ">7 PATH         TYPED"); is("typed", strcmp(s_more.path, "WIDE1-1,PP5DIG"), 0); s_view = V_LIST; run(1000); k = sents; keys("1"); run(6000); is("sent", sents - k, 1); is("by two", sent_path, 2); is("the second", air[21] >> 1, 'P'); s_view = V_SETUP; keys("7"); see("what it is", 6, "WIDE1-1,PP5DIG"); see("marked", 4, ">4 TYPE"); show("PATH typed");
	keys("M#1#1M"); see("wrong", 4, "NOT A PATH: 1 TO 4"); show("wrong path"); keys("E"); is("as it was", strcmp(s_more.path, "WIDE1-1,PP5DIG"), 0); keys("4"); keys("****************************************M"); see("emptied", 8, ">7 PATH          NONE"); is("none", s_tx.path, P_NONE); keys("8"); see("replies", 1, ">1 OK"); keys("22M"); see("edited", 2, ">2 QSLA"); keys("2****M"); see("first again", 2, ">2 QSL"); keys("E**345"); see("radio page", 3, " 3 MSG RETRY        4"); see("delay", 4, " 4 TX DELAY     400MS"); see("power", 5, ">5 TX POWER       LOW"); keys("E"); for (unsigned i = 0; i < s_set.msgs; i++) s_list->v.msgs[i].flags |= M_READ; run(6000); see("next", 8, "NEXT BEACON 1"); keys("*"); show("messages"); keys("*");
	s_more.every = 0; changed(); s_set.msgs = 3; changed(); run(8000);

	/* closed and opened again; then the radio off and on */
	run(6000); uint32_t was = saves; run(2000); is("saved", s_save, 0); keys("E"); see("says so", 1, "AFTER CLOSING:"); see("stop", 2, ">1 STOP"); keys("0"); see("not after all", 0, "BEACONS"); keys("*E"); hear("PY5ABC-9", "", "!2607.00S/04950.00W>"); is("no alert over it", s_alert, NO_ALERT); is("still open", open_app, 1); run(8500); is("closed by itself", open_app, 0); fresh(); open_it(); keys("E"); keys("E"); is("closed", open_app, 0); is("nothing to write", saves, was); fresh(); open_it(); see("opened again", 0, "BEACONS");  is("messages", s_set.msgs, 3); is("no old alert", s_alert, NO_ALERT);
	flash_no = 1; hear("PP5XYZ", "", ":PP5PK-7  :NOT IN THE FLASH{8"); keys("E"); keys("EE"); flash_no = 0; fresh(); open_it(); is("kept without the flash", s_set.msgs, 4); run(6000); is("and written later", s_save, 0);
	keys("EE"); gAppsUptimeMs = 4000; fresh(); open_it(); is("off and on: stations", s_list->n, 0); is("messages", s_set.msgs, 4); keys("*"); see("no age", 3, "RECEIVED, READ     --"); is("call", same(s_set.call, "PP5PK-7"), 1); keys("*");

	/* what 1.13 saved */
	keys("EE"); { static uint8_t was13[4096]; Saved *v = (Saved *)flash; v->set.msg_time |= TIME_10; v->set.bcn_time |= TIME_10; v->tx.path = 1; v->tx.delay = 400; v->more.every = 30; v->more.miles = 1; v->msgs[0].flags = M_READ; flash_key = SAVE_11; flash_len = offsetof(Saved, at); memcpy(was13, flash, flash_len); memset(flash + flash_len, 0xFF, sizeof *v - flash_len);
	memset(scratch, 0, sizeof scratch); fresh(); open_it(); is("1.13's messages", s_set.msgs, 4); is("its 30 min", s_more.every, 30); is("its path", s_tx.path, 1); is("its delay", s_tx.delay, 400); is("its miles", s_more.miles, 1);
	for (int q = 0; q < 4; q++) { ((Saved *)was13)->msgs[q].flags = s_list->v.msgs[q].flags; is("old", s_list->v.msgs[q].flags & M_OLD, M_OLD); is("no time yet", s_list->v.at[q], 0); } is("all of it", memcmp(was13, &s_list->v, offsetof(Saved, at)), 0); }
	s_more.miles = 0; s_more.every = 0; changed(); run(20000); is("saved anew", flash_key == SAVE_KEY && flash_len == sizeof(Saved), 1); while (s_alert) keys(" E"); keys("0**"); see("bulletins", 7, " 7 BULLETINS       ON"); show("RADIO page"); keys("7"); see("bulletins", 7, ">7 BULLETINS      OFF"); keys("7E");
	s_set.bcn_time = 4 | TIME_10; s_set.msg_time = 3 | TIME_10; s_tx.delay = 300; changed(); keys("EE"); if (open_app) { APP_USER.leave(); open_app = false; } seal(); fresh(); open_it(); is("10 s", bcn_secs(), 10); is("30 s", msg_secs(), 30); s_set.msg_time = 5 | TIME_10;

	/* deleted */
	{ keys("E"); s_view = V_LIST; unsigned n = s_set.msgs; hear("PP5XYZ", "", ":PP5PK-7  :DELETE ME{77"); keys("E"); hear("PP5XYZ", "", ":PP5PK-7  :KEEP ME{78"); keys("E"); s_msg = 0; keys("*DM"); see("the one", 4, "DELETE ME"); see("how", 9, "2 WRITE  8 DELETE"); show("open message"); keys("8"); see("sure", 9, "8 AGAIN: DELETE IT"); show("asks"); is("not yet", s_set.msgs, n + 2);
	run(5200); see("in time", 9, "2 WRITE  8 DELETE"); keys("8"); is("once more", s_set.msgs, n + 2); keys("U"); see("another", 4, "KEEP ME"); see("not this", 9, "2 WRITE  8 DELETE"); keys("D8"); hear("PP5XYZ", "", ":PP5PK-7  :THIRD{79"); keys("E"); see("still the one", 4, "DELETE ME"); keys("8"); is("asks again", s_set.msgs, n + 3); keys("8"); is("deleted", s_set.msgs, n + 2); see("says", 10, "DELETED"); show("deleted");
	for (unsigned i = 0; i < s_set.msgs; i++) is("the others are there", same(s_list->v.msgs[i].text, "DELETE ME"), 0);
	run(20000); k = sents; hear("PP5XYZ", "", ":PP5PK-7  :DELETE ME{77"); is("does not come back", s_set.msgs, n + 2); run(5000); is("but gets its ack", sents - k, 1); hear("PP5XYZ", "", ":PP5PK-7  :DELETE ME{80"); is("another does", s_set.msgs, n + 3); keys("E");
	keys("E"); s_view = V_MSGS; while (s_set.msgs) { s_msg = s_set.msgs - 1; keys("M88"); } see("empty", 0, "MESSAGES"); show("no messages"); see("how to", 5, "3 WRITE A MESSAGE"); keys("8M"); is("none", s_set.msgs, 0); s_view = V_LIST; run(9000); }

	/* deleted from the lists */
	{ keys("E"); s_alert = 0; s_view = V_LIST; s_set.rule = AL_OFF; s_list->n = 0; s_sel[0] = 0; seal(); for (int i = 0; i < 5; i++) { char a[12]; sprintf(a, "PP5AA%c", 'A' + i); hear(a, "", "!2616.00S/05010.00W-"); }
	is("five", s_list->n, 5); keys("8"); see("asks", 10, "8 AGAIN: DELETE IT"); show("list asks"); hear("PP5ZZ", "", "!2616.00S/05010.00W-"); see("not the new one", 1, "PP5AAE"); see("with the next", 5, "PP5AAD"); keys("8"); is("one less", s_list->n, 5); is("that one", find("PP5AAE"), -1); see("the next", 1, "PP5AAD"); see("says", 10, "DELETED"); keys("8D8"); is("moved between", s_list->n, 5); keys("8"); is("deleted", find("PP5AAC"), -1); keys("8"); run(5300); see("no longer", 10, "0 SETUP"); keys("8"); is("too late", s_list->n, 4); keys("9"); see("asks", 10, "9 AGAIN: ALL BEACONS"); is("not 8 and 9", s_list->n, 4); run(5300); keys("M8"); see("open", 10, "8 AGAIN: DELETE IT"); keys("9"); is("only in the list", s_list->n, 4); keys("8"); run(300); keys("8"); is("open one deleted", s_list->n, 3); see("back", 0, "BEACONS"); keys("99"); is("all", s_list->n, 0); see("says", 10, "ALL DELETED"); show("no stations"); keys("8899M"); is("nothing to do", s_list->n, 0);
	hear("PP5AAA", "", "!2616.00S/05010.00W-"); is("comes back", s_list->n, 1);
	for (int i = 0; i < 5; i++) { char t[40]; sprintf(t, ":PP5PK-7  :TEXT %d{%d", i, 20 + i); hear("PP5XYZ", "", t); keys(" E"); } s_view = V_MSGS; s_msg = 0; keys("8"); see("asks", 10, "8 AGAIN: DELETE IT"); show("messages ask"); keys("8"); is("one less", s_set.msgs, 4); see("next", 4, "TEXT 3"); keys("88"); is("two", s_set.msgs, 3); keys("9"); see("asks", 10, "9 AGAIN: ALL MSGS"); hear("PP5XYZ", "", ":PP5PK-7  :NOT SEEN YET{40"); keys(" E"); s_view = V_MSGS; keys("9"); is("one came: asks again", s_set.msgs, 4); keys("9"); is("all", s_set.msgs, 0); run(16000); for (int i = 0; i < 5; i++) { char t[40]; sprintf(t, ":PP5PK-7  :TEXT %d{%d", i, 20 + i); hear("PP5XYZ", "", t); } is("none comes back", s_set.msgs, 0);
	/* bulletins */
	run(16000); k = sents; nfb = notified; hear("PY5ABC", "", ":BLN1     :NET TODAY 20:00 ON 145.570"); is("a bulletin", s_set.msgs, 1); is("no alert", s_alert, NO_ALERT); is("no light", notified, nfb); keys("8"); run(5300); see("new", 3, "BULLETIN, NEW"); show("bulletin"); hear("PY5ABC", "", ":BLN1     :NET TODAY 20:00 ON 145.570"); is("once", s_set.msgs, 1); keys("M"); see("which", 1, "BULLETIN 1        NOW"); show("open bulletin"); keys("E"); see("read", 3, "BULLETIN, READ"); hear("PY5ABC", "", ":BLN1     :NET TODAY 21:00"); is("in its place", s_set.msgs, 1); see("new again", 3, "BULLETIN, NEW"); hear("PY5ABC", "", ":BLN2WXYZ9:RAIN"); hear("PY5DEF", "", ":BLN1     :OTHER"); hear("PY5DEF", "", ":BLNQ     :THREE"); is("four", s_set.msgs, 4); hear("PY5DEF", "", ":BLN5     :FIVE"); is("no more than four", s_set.msgs, 4); hear("PP5PK-7", "PP5DIG-1", ":BLN7     :MINE"); is("not my own", s_set.msgs, 4); run(5000); is("no ack", sents, k);
	s_msg = 0; keys("88"); is("deleted", s_set.msgs, 3); gAppsUptimeMs += 3u * 3600000u; hear("PY5DEF", "", ":BLN5     :FIVE"); is("does not come back in hours", s_set.msgs, 3); s_more.no_bln = 1; hear("PY5DEF", "", ":BLN6     :SIX"); is("off", s_set.msgs, 3); s_more.no_bln = 0; keys("99"); is("empty", s_set.msgs, 0); s_set.rule = AL_ALL; s_view = V_LIST; run(9000); }

	/* the phone's position */
	{ s_alert = 0; s_view = V_LIST; s_set.rule = AL_OFF; s_set.has_pos = 1; s_set.lat = -156677; s_set.lon = -298810; s_more.every = 0; int st = bt_starts; keys("5"); see("asks", 9, "ASKING THE PHONE 15S"); see("says", 10, "START APRS NG GPS"); show("asking the phone"); is("on", bt_scan, 1); is("hears meanwhile", s_on, 1); run(4500); see("counts", 9, "ASKING THE PHONE 10S");
	PHONE("PP5XYZ", 0, 100000, 100000); run(100); is("another's", s_set.lat, -156677); PHONE("PP5PK", 0, -2650000, -4990000); run(300); see("got it", 10, "POSITION RECEIVED"); is("lat", s_set.lat, -159000); is("lon", s_set.lon, -299400); is("off at once", bt_scan, 0); is("one start", bt_starts - st, 1); is("receives", s_on, 1); keys("0"); see("where it is from", 2, " 2 POSITION   GPS NOW"); show("STATION with the phone"); keys("E");
	keys("5"); run(16000); see("nobody", 10, "NO PHONE HEARD"); is("off", bt_scan, 0); keys("5"); PHONE("PP5XYZ", 0, 100000, 100000); run(16000); see("another's", 10, "PHONE: ANOTHER CALL"); keys("5"); PHONE("PP5PK", 200, 100000, 100000); run(16000); see("too old", 10, "PHONE: NO POSITION"); is("as it was", s_set.lat, -159000); keys("5"); run(1000); keys("5"); is("stopped by the key", bt_scan, 0); see("says so", 10, "STOPPED");
	keys("5"); k = sents; keys("1"); run(4000); is("a beacon meanwhile", sents - k, 1); is("on again after it", bt_scan, 1); keys("5");
	keys("0**8"); see("row", 8, ">8 PHONE GPS  OPENING"); see("what", 9, "WHEN THE APP OPENS"); show("RADIO, phone"); keys("8"); see("row", 8, ">8 PHONE GPS  BEACONS"); keys("E"); s_more.every = 10; s_list->bcn_sent = 1; s_list->bcn_ms = gAppsUptimeMs; s_ph_last = 0; k = sents; st = bt_starts; run(580000); is("not yet", bt_scan, 0); run(10000); is("a little before", bt_scan, 1); run(25000); is("off", bt_scan, 0); is("one beacon", sents - k, 1); is("one start", bt_starts - st, 1); run(560000); is("none between", bt_starts - st, 1); for (int q = 0; q < 200 && !bt_scan; q++) run(500); PHONE("PP5PK", 0, 100000, 200000); run(40000); is("the second", sents - k, 2); is("with the phone's", strncmp(sent, "=0100.00N/00200.00E", 19), 0); is("off", bt_scan, 0);
	s_more.every = 1; run(600000); is("each minute", sents - k >= 11 && sents - k <= 13, 1); s_more.every = 0; run(20000); s_more.phone = PH_OPENING; s_list->pos_ms = 0; changed(); run(8000); keys("EE"); if (open_app) { APP_USER.leave(); open_app = false; } fresh(); open_it(); is("asks as it opens", bt_scan, 1); APP_USER.leave(); open_app = false; is("off when it closes", bt_scan, 0); fresh(); open_it(); keys("5"); s_more.phone = PH_KEY; s_list->pos_ms = 0; s_set.lat = -156677; s_set.lon = -298810; changed(); run(8000); }
	/* key 2 on a new message */
	{ s_alert = 0; s_view = V_LIST; hear("PY5TWO", "", ":PP5PK-7  :ANSWER ME{81"); run(6000); see("new", 0, "NEW MESSAGE"); keys("2"); see("writes at once", 0, "PY5TWO"); see("writes at once", 10, "MENU SEND"); is("read", s_list->v.msgs[0].flags & M_READ, M_READ); keys("5M"); run(8000); is("sent", strncmp(sent, ":PY5TWO   :J{", 13), 0); if (strncmp(sent, ":PY5TWO   :J{", 13)) puts(sent); is("no ready one", s_view, V_MSGS);
	hear("PY5TWO", "", ":PP5PK-7  :AGAIN{82"); run(700); keys("2E"); see("the answers", 1, ">1 WRITE A MESSAGE"); keys("E"); see("the message", 2, "PY5TWO"); keys("E"); hear("PY5TWO", "", "!2616.00S/05010.00W-"); while (s_alert) keys(" E"); while (s_set.msgs) drop_msg(0, false); s_list->n = 0; seal(); s_view = V_LIST; run(9000); }
	/* the clock */
	{ s_alert = 0; s_view = V_LIST; while (s_set.msgs) drop_msg(0, false);
	s_list->n = 0; s_list->zero = 0; hear("PY5CLK", "", ":PP5PK-7  :BEFORE IT{91"); keys("E"); is("no time", s_list->v.at[0], 0); keys("*"); see("age", 3, "RECEIVED, READ    NOW");
	hear("PP5PK-12", "", "!2616.00S/05010.00W-"); if (s_alert) keys("E"); keys("E"); if (s_view == V_BYE) keys("0"); s_view = V_LIST; s_dirty = true; run(300); keys("0***"); see("page", 0, "CLOCK"); see("none", 1, ">1 TIME       NOT SET"); show("CLOCK"); keys("H"); see("help", 1, "1 DAY AND TIME"); keys("E1"); see("typing", 3, "__/__ __:__"); keys("3112"); show("typing the time"); keys("M"); see("all of it", 5, "NO SUCH TIME"); keys("2360M"); see("60 minutes", 5, "NO SUCH TIME"); keys("**59M"); see("set", 1, ">1 TIME   31DEC 23:59");
	is("seconds", clock_at(gAppsUptimeMs) / 60, 1830297540u / 60); is("the one before", s_list->v.at[0] / 60, clock_at(s_list->v.msgs[0].ms) / 60); keys("E"); see("the time", 9, "RX   144.390    23:59"); is("in its color", clocks > 0, 1); is("heard", scr[3][18] == ':', 1); show("list with the time"); keys("M"); see("station", 0, "STATION"); is("its time", !strncmp(scr[3] + 16, "23:5", 4), 1); is("in its color too", clocks > 1, 1); show("station with its time"); keys("E*"); see("row", 3, "RECEIVED, READ  23:5"); keys("M"); see("open", 1, "RECEIVED  31DEC 23:5"); show("message with its time"); keys("E");
	hear("PY5ABC-13", "", ":PP5PK-7  :NINE LETTERS{92"); keys("E"); hear("PY5ABC-13", "", ":PP5PK-7  :THE LAST{93"); keys("E"); s_list->v.msgs[1].flags = M_OUT | M_ACKED | M_SHOWN | M_READ; s_list->v.msgs[2].flags = M_OUT | M_ACKED | M_SHOWN | M_READ; while (s_alert) keys(" E"); s_msg = 0; s_view = V_MSGS; s_dirty = true; run(1300); see("nine", 6, "PY5ABC-13 ACKED 2"); is("with its colon", scr[6][18], ':'); see("six", 7, "PY5CLK    ACKED 23:5"); show("messages with their times");
	run(120000); see("a new day", 9, "RX   144.390    00:0"); see("yesterday", 3, "RECEIVED, READ  31DEC"); is("gray as in the beacons", s_w->color[3], C_GRAY); is("its text white", s_w->color[4], COLOR_TEXT); see("yesterday", 7, "PY5CLK    ACKED 31DEC"); show("the day after"); changed(); run(20000); uint32_t t = s_list->v.at[0], t2 = s_list->v.at[2]; drop_msg(1, false); is("they move along", s_list->v.at[1], t2); keys("EE"); if (open_app) { APP_USER.leave(); open_app = false; }
	memset(scratch, 0, sizeof scratch); fresh(); open_it(); is("the clock is lost", s_list->zero, 0); is("their times are not", s_list->v.at[0], t); keys("*"); see("the day", 3, "RECEIVED, READ  31DEC"); keys("M"); see("and the time", 1, "RECEIVED  31DEC 23:5"); keys("EE"); s_list->zero = 0;
	unsigned mo; is("29 February", day_month(1835395200u, &mo), 29); is("2028", mo, 1); is("1 March", day_month(1835481600u, &mo), 1); is("1 January 2026", day_month(1767225600u, &mo) + mo * 100, 1); is("31 December 2026", day_month(1798675200u, &mo) + mo * 100, 1131);
	for (uint32_t q = 0, d = 0, m = 12; q < 22000; q++) { unsigned m2, d2 = day_month(1767225600u + q * 86400u, &m2); if (!(d2 == d + 1 && m2 == m) && !(d2 == 1 && (m2 == m + 1 || m2 == 0) && (q == 0 || d >= 28))) { bad++; printf("WRONG day %u\n", q); break; } d = d2; m = m2; }
	while (s_set.msgs) drop_msg(0, false);
	s_list->n = 0; seal(); s_view = V_LIST; run(9000); }
	/* the colors of the messages */
	{ static const struct { uint8_t f; uint16_t c; } C[] = { { M_OUT | M_READ, C_YELLOW }, { M_OUT | M_READ | M_ACKED, COLOR_RX }, { M_OUT | M_READ | M_LOST, C_ORANGE }, { M_OUT | M_READ | M_REJ, C_RED }, { 0, C_NEW }, { M_READ, COLOR_INFO }, { M_BLN, C_NEW }, { M_BLN | M_READ | M_OLD, COLOR_INFO } };
	for (unsigned q = 0; q < sizeof C / sizeof C[0]; q++) { Msg m; memset(&m, 0, sizeof m); m.flags = C[q].f; is("color", msg_ink(&m), C[q].c); } }
	s_view = V_LIST; run(9000);
	/* miles */
	{ char o[24]; Packet p; s_view = V_LIST; s_more.miles = 1; for (int q = 1; q <= 999; q++) { char t[8]; sprintf(t, "%d", q); s_set.moved_by = 1; s_page = 1; go(V_KM); for (char *c = t; *c; c++) (void)number_key(KEY_1, *c - '0'); number_key(KEY_ACT_MENU, -1); char w[24]; sprintf(w, "%d.%dMI", q / 10, q % 10); int g = (int)((s_set.moved_by * 1000u + 804u) / 1609u); if (g != q) is(w, g, q); } is("MOVED BY in miles", s_set.moved_by, 1607);
	s_view = V_SETUP; s_sel_row = 2; see("row", 3, ">3 MOVED BY    99.9MI"); s_set.rule = AL_MOVED; s_sel_row = 0; changed(); see("longest", 9, "NEW OR MOVED 99.9MI"); s_set.rule = AL_OFF; s_view = V_LIST;
	put_km(o, 1609); is("1.00MI", strcmp(o, "1.00MI"), 0); put_km(o, 0); is("0.00MI", strcmp(o, "0.00MI"), 0); put_km(o, 40234); is("25MI", strcmp(o, "25MI"), 0); put_km(o, 20015000); is("the far side", strcmp(o, "12437M"), 0); for (uint32_t m = 0; m < 20100000; m += 377) { put_km(o, m); if (strlen(o) > 6) { is(o, 1, 0); break; } }
	memset(&p, 0, sizeof p); put(p.call, "PY5ABC"); p.has_pos = p.has_move = p.has_alt = 1; p.table = '/'; p.code = '>'; p.lat = -159000; p.lon = -299400; p.speed = 100; p.course = 90; p.alt = 1000; s_list->s[0].p = p; s_list->n = 1; s_sel[0] = 0; seal(); keys("M"); show("in miles"); int sp = 0, al = 0; for (int r = 1; r < 10; r++) { sp += strstr(scr[r], "62MPH EAS") != 0; al += strstr(scr[r], "ALT 3281FT") != 0; } is("MPH", sp, 1); is("feet", al, 1); keys("E"); s_more.miles = 0; s_set.moved_by = 5; s_list->n = 0; seal(); keys("E"); s_view = V_LIST; }
	/* cards */
	{ s_view = V_LIST; s_set.rule = AL_ALL; s_set.line = 0; hear("PY5LT-9", "PP5DIG-1", "!2523.10S/04947.50W>090/038/A=003000MOVEL A CAMINHO DE CURITIBA QRV 146.520"); run(100); int full = bar_w; show("beacon card"); see("call", 1, "PY5LT-9"); see("way", 3, "81KM NORTH  CAR"); see("speed", 4, "70KM/H EAST"); see("text", 8, "CURITIBA QRV 146.520"); see("who brought it", 10, "VIA PP5DIG-1"); is("bar", full > 95, 1); s_al_ms = gAppsUptimeMs - bcn_secs() * 500u; run(40); is("half of it", bar_w > 58 && bar_w < 68, 1); run(20000); is("gone", s_alert, NO_ALERT);
	hear("PY5LT-9", "", "!2523.10S/04947.50W>090/038/A=003000A LONG TEXT OF FIFTY SIX LETTERS THAT NEEDS ALL ROWS HERE"); run(100); show("crowded card"); see("direct", 10, "HEARD DIRECTLY"); keys("E"); keys("M"); show("station"); see("station", 1, "PY5LT-9"); keys("E");
	hear("PP5DIG-1", "", "}PY5FAR-9>APRS,TCPIP,PP5DIG-1*:!2523.10S/04947.50W-PELA INTERNET"); run(100); show("by an IGate"); see("IGate", 10, "IGATE PP5DIG-1"); keys("E"); hear("PP5MFA", "", ":PP5PK-7  :BOM DIA DANIEL, TUDO CERTO COM O RADIO NOVO?{91"); s_set.msg_time = 1; run(100); is("its bar", bar_w > 95, 1); show("message card"); s_set.msg_time = 5; keys(" E"); keys("*"); show("list of messages"); s_msg = 0; keys("M"); show("message opened"); keys("E*"); s_set.rule = AL_OFF; show("list of stations"); s_list->n = 0; seal(); while (s_set.msgs) drop_msg(0, false); s_view = V_LIST; run(9000); }
	/* help */
	{ NgText t = { NG_PAGES, 0, { 0 } }; int pages = 0; for (char c; (c = nt_next(&t)) != 0; ) pages += c == '\f'; is("pages", pages, P_WRONG_TO + 1); char n1[SY_ROOM], n2[SY_ROOM]; for (int q = 0; q < (int)SY_COUNT; q++) { sy_get((unsigned)q, n1); is("found again", sy_find(n1[0], n1[1]), q); if (q) is("in their order", strcmp(n2 + SY_AT, n1 + SY_AT) <= 0, 1); memcpy(n2, n1, sizeof n2); } }
	{ s_view = V_LIST; keys("H"); see("help", 0, "BEACONS"); for (unsigned q = 0; q < HELPS; q++) { show("help page"); see("foot", 10, "UP/DOWN PAGE | EXIT"); is("no page is empty", scr[4][0] != 0, 1); keys("D"); } see("round", 0, "BEACONS"); keys("H"); see("back", 0, "BEACONS"); see("back", 9, "RX"); keys("0*H"); see("its own", 0, "ALERTS"); keys("E"); see("the same page", 0, "ALERTS"); see("the same page", 1, ">1 BEACONS"); keys("E0"); keys("1****#12H"); see("typing", 0, "TYPING"); keys("345M"); keys("E"); see("what was typed", 3, "PP512_"); keys("EE"); s_view = V_LIST; }

	/* as a mode of the main screen */
	keys("EE"); if (open_app) { APP_USER.leave(); open_app = false; } s_mode = false; flash_no = 0; s_set.rule = AL_ALL; seal();
	#define MODE(f) do { fresh(); gAppMode = f; APP_USER.enter(); APP_USER.leave(); gAppMode = 0; } while (0)
	#define GO(t) for (uint32_t z = 0; z < (t); z += 10) { gAppsUptimeMs += 10; if (bg) bg(true); else MODE(14439000); }
	run(10000); set_at[3] = 2; gMonBt = 1; said[0] = 0; MODE(14557000);
	GO(1000); is("the system's own", said[0], 0); GO(300); is("again after SAVED", strcmp(said, "DW PAUSED: APRS"), 0); GO(1800); is("DW still", strcmp(said, "DW PAUSED: APRS"), 0); GO(200); is("then Bluetooth at 3.2 s", strcmp(said, "TURN BLUETOOTH OFF"), 0);
	GO(2800); is("3 s", strcmp(said, "TURN BLUETOOTH OFF"), 0); GO(300); is("elsewhere", strcmp(said, "RX ONLY, NOT 144.390"), 0); GO(3000); is("then nothing", said[0], 0); GO(4000); is("still nothing", said[0], 0); GO(3000); is("once more", strcmp(said, "DW PAUSED: APRS"), 0); GO(60000); is("and no more", said[0], 0);
	gMonBt = 0; end_bg(); snprintf(said, sizeof said, "DW PAUSED: APRS"); gAppsUptimeMs += 2000; MODE(14557000); GO(3000); is("back soon: still there", strcmp(said, "DW PAUSED: APRS"), 0); GO(300); is("and ended", said[0], 0);
	gMonBt = 0; set_at[3] = 1; end_bg(); MODE(14558000); GO(1600); is("another frequency", strcmp(said, "RX ONLY, NOT 144.390"), 0); GO(3000); is("3 s", said[0], 0); GO(30000); is("once", said[0], 0); end_bg(); MODE(14558000); GO(4000); is("saving is no news", said[0], 0);
	end_bg(); MODE(14439000); GO(2000); is("runs", bg != 0, 1); is("quiet", said[0], 0);
	say("PY5AAA", 0, SAY_NEWS); GO(20); say("PY5BBB", 0, SAY_NEWS); say("A NOTICE", 0, SAY_NOTICE); GO(100); is("what is on stays", strcmp(said, "PY5AAA"), 0); GO(3000); is("a notice before news", strcmp(said, "A NOTICE"), 0); GO(3000); is("news last", strcmp(said, "PY5BBB"), 0); GO(7000); is("and longer", strcmp(said, "PY5BBB"), 0); GO(2000); is("empty", s_says, 0);
	for (int q = 0; q < 12; q++) { char t[12]; sprintf(t, "PY5B%d", q); say(t, 0, SAY_NEWS); } is("not too many", s_says, 6); GO(40000);
	uint8_t fr[200]; gVfo.freq = 14439000; k = sents; unsigned nf = notified; was = saves; int had = s_set.msgs;
	#define AIR(from, info) do { unsigned n = adr(fr, "APRS", 0); n += adr(fr + n, from, 1); fr[n++] = 3; fr[n++] = 0xF0; memcpy(fr + n, info, strlen(info)); frame(fr, n + (unsigned)strlen(info), false); } while (0)
	AIR("PY5ABC-9", "!2607.00S/04950.00W>"); GO(20); is("says who", strncmp(said + 4, "PY5ABC-9 ", 9), 0); is("no light for it", notified, nf); GO(2000);
	AIR("PY5ABC-9", ":PP5PK-7  :IN THE MODE{77"); GO(3000); is("message", strcmp(said, "MSG FROM PY5ABC-9"), 0); is("light", notified - nf, 1); is("no text drawn", strncmp(said, "MSG", 3), 0); GO(5000); is("acked", strcmp(sent, ":PY5ABC-9 :ack77"), 0); is("one", sents - k, 1); is("radio put back", applied > 0, 1); is("mine back", gVfo.freq, 14439000);
	GO(12000); is("written by itself", saves > was, 1); is("still runs", bg != 0, 1); is("kept", s_set.msgs, had + 1 > (int)MESSAGES ? (int)MESSAGES : had + 1); is("written", s_save, 0);
	s_more.phone = PH_BEACONS; s_more.every = 10; s_list->bcn_sent = 1; s_list->bcn_ms = gAppsUptimeMs - 590000u; s_ph_last = 0; GO(1000); is("the mode asks too", bt_scan, 1); PHONE("PP5PK", 1, -2650000, -4990000); GO(500); is("position", strcmp(said, "POSITION RECEIVED"), 0); is("off", bt_scan, 0); is("runs on", bg != 0 && s_on, 1); s_more.every = 0; s_more.phone = PH_KEY; s_list->pos_ms = 0; GO(9000);
	AIR("PY5ABC-9", ":PP5PK-7  :ANOTHER IN THE MODE{78"); GO(9000); if (!s_w) MODE(14439000);
	(void)ph_start(5000); is("on", bt_scan, 1);
	end_bg(); is("Bluetooth off with the mode", bt_scan, 0); is("let go", s_w == 0 && !s_on, 1); fresh(); open_it(); see("shown when opened", 0, "NEW MESSAGE"); run(600); keys("E"); see("and the one before", 0, "NEW MESSAGE"); keys(" E"); set_at[1] = 5; keys("E"); see("goes on", 3, ">2 KEEP RECEIVING"); see("where", 5, "SIDE A: 144.390"); puts_n = tuned = 0; keys("E"); is("nothing to change", puts_n + tuned, 0);
	fresh(); open_it(); keys("E1"); is("stopped", set_at[1], 1); is("closed", open_app, 0); fresh(); open_it(); gVfo.freq = 43000000; keys("ED"); see("chosen", 3, ">2 KEEP"); keys("M"); is("mode on", set_at[1], 5); is("tuned", gVfo.freq, 14439000);
	set_at[1] = 1; on_channel = true; tuned = 0; fresh(); open_it(); keys("E2"); is("off the channel first", tuned, 1); on_channel = false; fresh(); open_it(); keys("EU"); run(12000); is("by itself", open_app, 0); is("what was marked", set_at[1], 1); fresh(); open_it(); put_refused = "typing"; said[0] = 0; keys("E2"); is("says that it was refused", strcmp(said, "MODE NOT CHANGED"), 0); put_refused = 0;
	OPT[1][4] = "APRS"; fresh(); open_it(); keys("E"); see("two of that name", 3, "2 NO: TWO APRS APPS"); keys("2"); is("nothing", open_app, 1); keys("E"); OPT[1][4] = "NXDN48";
	no_menu = true; fresh(); open_it(); keys("E"); see("no choice", 3, ""); keys("2"); is("nothing", open_app, 1); keys("E"); is("closed", open_app, 0); no_menu = false;
	gMonBt = 1; fresh(); open_it(); see("bluetooth", 1, "BLUETOOTH IS ON."); hear("PY5ABC-9", "", "!2607.00S/04950.00W>"); keys("E"); keys("2"); is("stays on", gMonBt, 1); keys("ED"); see("warns", 8, "TURN BLUETOOTH OFF"); keys("0EE"); fresh(); open_it(); keys("1"); see("off", 10, "BLUETOOTH IS OFF NOW"); is("off", set_at[2], 0); keys("EE"); fresh(); open_it(); see("no more", 0, "BEACONS");

	/* the frequency of a beacon on the other side */
	while (s_list->n) drop_station(0);
	s_more.every = 0; s_set.freq = 14557000; set_at[1] = 1; side = 0; gVfo = (Vfo_t){ .freq = 14557000, .mod = MOD_FM }; Vfo_t mine = gVfo;
	hear("PY5QSY-9", "", "!2607.00S/04950.00W>QRV 146.520"); keys("E"); while (unread()) { s_list->v.msgs[0].flags |= M_READ; drop_msg(0, false); }
	see("offers", 8, "6 QSY 146.520"); other = (Vfo_t){ .freq = 43000000, .mod = MOD_AM, .narrow = true, .tx_tone = 1000, .rx_tone = 1000, .tx_freq = 43500000 }; other_ch = true; other_mod = 4; puts_n = 0;
	keys("6"); see("says so", 10, "B 146.520"); see("and again", 8, "6 AGAIN: GO TO B"); is("this side", side, 0); is("its VFO", !memcmp(&gVfo, &mine, sizeof mine), 1); is("its mode", set_at[1], 1); is("hears", s_on, 1); is("held", held, 1);
	is("tuned", other.freq, 14652000); is("simplex", other.tx_freq, 0); is("no tone", other.tx_tone + other.rx_tone, 0); is("FM", other.mod == MOD_FM && !other.narrow, 1); is("no mode there", other_mod, 1); is("off the channel", other_ch, 0);
	run(6000); see("over", 8, "6 QSY 146.520"); keys("6M"); is("another key", going(), 0); see("open", 9, "6 QSY 146.520"); see("open", 10, "2 WRITE | 4"); keys("6"); see("open too", 10, "B 146.520"); see("open too", 9, "6 AGAIN: GO TO B"); is("still open", open_app, 1);
	set_at[1] = 5; keys("6"); is("closed", open_app, 0); is("there", side, 1); is("on it", gVfo.freq, 14652000); is("in FM", set_at[1], 1); is("the other as it was", other_mod, 5); is("saves", held, 0); is("not sent", on_air, 0);
	fresh(); open_it(); keys("6"); see("from B", 10, "A 146.520"); keys("1"); is("no more", going(), 0); keys("E1"); is("stays on B", side, 1); set_at[1] = 1;
	fresh(); open_it(); hear("PY5QSY-9", "", "!2607.00S/04950.00W>146.610MHz T088 -060"); keys("E6"); see("repeater", 10, "A 146.610 T88 -600"); is("its shift", other.tx_freq, 14601000); is("its tone", other.tx_tone, 885); is("open on receive", other.rx_tone, 0);
	keys(" "); hear("PY5QSY-9", "", "!2607.00S/04950.00W>439.250MHz C123 +500"); keys("E6"); see("both ways", 10, "A 439.250 C123 +5000"); is("tone", other.rx_tone, 1230); is("tx", other.tx_freq, 44425000);
	keys(" "); hear("PY5QSY-9", "", "!2607.00S/04950.00W>NOTHING HERE"); keys("E"); see("no offer", 8, ""); is("none", scr[8][0], 0); was = (uint32_t)puts_n; keys("6"); see("none", 10, "NO FREQUENCY IN IT"); is("nothing done", puts_n - was, 0); keys("6"); is("not closed", open_app, 1);
	hear("PY5QSY-9", "", "!2607.00S/04950.00W>QRV 146.520"); keys("E"); copy_no = true; keys("6"); see("refused", 10, "NOT POSSIBLE NOW"); is("back here", side, 1); keys("6"); is("not closed", open_app, 1); copy_no = false; put_refused = "typing"; keys("6"); see("refused", 10, "NOT POSSIBLE NOW"); is("hears", s_on, 1); put_refused = 0;
	keys("*6"); is("none in the messages", going(), 0); keys("E1"); side = 0; fresh(); open_it();

	{ static const struct { uint32_t m; const char *t; } D[] = { { 0, "0.00KM" }, { 4, "0.00KM" }, { 18, "0.02KM" }, { 85, "0.09KM" }, { 850, "0.85KM" }, { 994, "0.99KM" }, { 995, "1.00KM" }, { 4350, "4.35KM" },
		{ 9994, "9.99KM" }, { 9995, "10KM" }, { 10499, "10KM" }, { 81200, "81KM" }, { 1234000, "1234KM" }, { 12345000, "12345K" } };
	char t[22]; for (unsigned i = 0; i < sizeof D / sizeof *D; i++) { put_km(t, D[i].m); is(D[i].t, strcmp(t, D[i].t), 0); if (strcmp(t, D[i].t)) puts(t); } }
	{ char w[22] = "123KM SOUTHWEST"; cut_way(w); is("whole if there is room", strcmp(w, "123KM SOUTHWEST"), 0); strcpy(w, "1234KM SOUTHWEST"); cut_way(w); is("SW", strcmp(w, "1234KM SW"), 0); strcpy(w, "19999KM NORTHEAST"); cut_way(w); is("NE", strcmp(w, "19999KM NE"), 0); }
	{ draw_keys("2 WRITE | 4 NORMAL"); is("to both ends", strcmp(scr[10], "2 WRITE  |   4 NORMAL"), 0); draw_keys("MENU REPLY|EXIT BACK"); is("no spaces in it", strcmp(scr[10], "MENU REPLY| EXIT BACK"), 0);
	draw_keys("2 WRITE | MENU REPLY"); is("with spaces", strcmp(scr[10], "2 WRITE |  MENU REPLY"), 0); draw_keys("NO LINE HERE"); is("as it is", strcmp(scr[10], "NO LINE HERE"), 0); s_full = true; }
	/* the times of the last beacons */
	{ while (s_alert) keys(" E"); s_view = V_LIST; s_list->n = 0; s_list->zero = 0; s_set.rule = AL_OFF; s_set.freq = 14439000; seal();
	hear("PY5TIM-13", "", "!2607.00S/04950.00W>FIRST"); hear("PY5TIM-13", "PP5DIG-1", "!2607.00S/04950.00W>FIRST"); keys("M"); see("as it was", 3, "4"); keys("*"); see("its times", 0, "STATION          1/1"); see("its times", 1, "PY5TIM-13"); see("its times", 3, "LAST BEACONS"); see("one, not the copy", 4, "NOW"); is("one, not the copy", s_list->s[0].at[1], 0); is("the next row", scr[5][0], 0); show("one beacon, no clock");
	for (int q = 0; q < 17; q++) { char t[60]; run(600000); sprintf(t, "!2607.00S/04950.00W>NUMBER %d", q); hear("PY5TIM-13", "", t); }
	hear("PY5TIM-13", "", ">STATUS ONLY"); run(300); show("15 beacons, no clock"); see("ages, not of the status", 4, "NOW     50M     1H"); see("the last", 8, "40M     1H      2H"); clock_set(1830297540u - 7200u); s_dirty = true; show("15 beacons"); is("five, a gap", scr[4][7] == ' ' && scr[4][2] == ':' && scr[4][18] == ':', 1); is("no more rows", scr[9][0], 0); see("keys as before", 10, "2 WRITE | 4 NORMAL");
	keys("*"); see("back", 9, "HEARD DIRECTLY"); keys("*"); run(90000000); show("the day before"); see("its day", 4, "31DEC"); hear("PY5QSY-9", "", "!2607.00S/04950.00W>QRV 146.520"); hear("PY5TIM-13", "", "!2607.00S/04950.00W>AGAIN"); keys("D"); see("the next one's", 1, "PY5QSY-9"); see("the next one's", 3, "LAST BEACONS"); see("QSY too", 9, "6 QSY 146.520"); show("times with QSY"); keys("E"); see("the list", 0, "BEACONS"); keys("M"); is("as always", s_chat, 0);
	keys("*"); hear("PY5MSG", "", ":PP5PK-7  :HI{55"); run(600); keys("ME"); see("alone", 0, "MESSAGE "); keys("E"); while (s_set.msgs) drop_msg(0, false); s_view = V_LIST; s_list->n = 0; s_list->zero = 0; seal(); }
	/* a conversation */
	{ while (s_alert) keys(" E"); s_view = V_LIST; while (s_set.msgs) drop_msg(0, false); s_list->zero = 0; clock_set(1830297540u - 7200u); s_set.msg_time = 5; changed(); run(200);
	hear("PP5XYZ", "", ":PP5PK-7  :Bom dia, tudo certo por ai?{1"); run(600); keys("M"); keys("E"); see("one way only", 0, "MESSAGE "); see("as before", 2, "PP5XYZ"); show("one way"); keys("*"); see("one way too", 0, "PP5XYZ           1/1"); keys("*"); see("and back", 0, "MESSAGE "); keys("2*");
	keys("EE"); see("the message yet", 0, "MESSAGE "); keys("24M"); see("the list, as before", 0, "MESSAGES         1/2"); keys("M"); see("alone by itself", 0, "MESSAGE          1/2"); see("with its state", 1, "SEN"); keys("*"); is("in it", s_view, V_MSG); see("is one now", 0, "PP5XYZ           1/2"); see("its time", 1, "21:59"); see("no state", 1, "21:59"); is("no state if read", scr[1][5], 0); see("text", 2, "BOM DIA, TUDO CERTO"); show("conversation of two");
	hear("PP5XYZ", "", ":PP5PK-7  :ackN010"); char no[40]; sprintf(no, ":PP5PK-7  :ack%s", s_list->v.msgs[0].no); hear("PP5XYZ", "", no); run(300);
	hear("PP5OUT", "", ":PP5PK-7  :OF ANOTHER{5"); run(600); keys("E"); see("still it", 0, "PP5XYZ           1/2"); hear("PP5XYZ", "", ":PP5PK-7  :Vamos no 146.520?{2"); see("alert over it", 0, "NEW MESSAGE"); run(600); keys("E"); see("the new one", 0, "PP5XYZ           1/3"); see("QSY", 9, "6 QSY 146.520"); show("conversation with QSY");
	is("not the other's", s_set.msgs, 4); keys("U"); see("the one before", 0, "PP5XYZ           2/3"); keys("UUU"); see("stops at the first", 0, "PP5XYZ           3/3"); show("conversation, first"); keys("DDDDD"); see("and at the last", 0, "PP5XYZ           1/3");
	for (int q = 0; q < 4; q++) { char t[110]; sprintf(t, ":PP5PK-7  :%d LONG TEXT WITH SIXTY SEVEN LETTERS WHICH IS THE MOST THERE CAN BE%d{9%d", q, q, q); hear("PP5XYZ", "", t); run(600); keys("E"); } show("conversation, long ones"); see("the last", 0, "PP5XYZ           1/7");
	s_set.msg_time = 1; hear("PP5XYZ", "", ":PP5PK-7  :nobody is looking{77"); run(70000); is("the alert closed", s_alert, NO_ALERT); is("is new yet", s_list->v.msgs[0].flags & M_READ, 0); show("conversation, new one"); keys("E"); is("over", s_chat, 0); is("seen with a key", s_list->v.msgs[0].flags & M_READ, M_READ); keys("M"); see("alone again", 0, "MESSAGE  "); keys("*8"); see("asks", 9, "8 AGAIN: DELETE IT"); show("conversation, delete"); k = s_set.msgs; keys("8"); is("one less", k - s_set.msgs, 1); see("to the list", 0, "MESSAGES"); keys("M*2"); keys("4M"); is("back in it after sending", s_view == V_MSG && s_chat, 1); hear("PP5OUT", "", ":PP5PK-7  :ANOTHER ONE{6"); run(600); keys("ME"); see("the other alone", 0, "MESSAGE  "); see("the other alone", 2, "PP5OUT"); keys("E"); s_set.msg_time = 5;
	while (s_set.msgs) drop_msg(0, false);
	s_view = V_LIST; s_list->zero = 0; seal(); }

	/* QSY from a message */
	{ while (s_alert) keys(" E"); s_view = V_LIST; while (s_set.msgs) drop_msg(0, false); s_list->n = 0; s_list->zero = 0; run(6000); s_set.freq = 14557000; side = 0; set_at[1] = 1; gVfo = (Vfo_t){ .freq = 14557000, .mod = MOD_FM }; other = (Vfo_t){ .freq = 43000000, .mod = MOD_FM }; other_ch = false; other_mod = 1;
	hear("PY5HOP", "", ":PP5PK-7  :Vamos no 146.520?{71"); see("the alert", 1, "MESSAGE FROM"); see("has it", 9, "6 QSY 146.520"); see("and its keys", 10, "2 WRITE | MENU REPLY"); show("message with a frequency"); s_set.msg_time = 1; s_full = true; see("not if it closes", 9, ""); is("not if it closes", scr[9][0], 0); s_set.msg_time = 5; run(600);
	keys("6"); see("opened", 0, "MESSAGE"); see("opened", 2, "PY5HOP"); see("tuned", 10, "B 146.520"); see("again", 9, "6 AGAIN: GO TO B"); show("tuned from the alert"); is("the other side", other.freq, 14652000); is("read", s_list->v.msgs[0].flags & M_READ, M_READ); is("this side", side, 0); is("hears", s_on, 1);
	run(6000); see("offers", 9, "6 QSY 146.520"); see("its keys", 10, "MENU REPLY|EXIT"); keys("8"); see("delete first", 9, "8 AGAIN: DELETE IT"); keys("6"); see("then tuned", 10, "B 146.520"); keys("U"); is("another key", going(), 0);
	keys("E"); see("the list", 0, "MESSAGES"); see("the list", 8, "6 QSY 146.520"); show("list of messages with QSY"); hear("PY5HOP", "", ":PP5PK-7  :repetidora 146.610MHz T088 -060{72"); run(600); keys("E"); see("as a repeater", 8, "6 QSY 146.610"); keys("6"); see("as a repeater", 10, "B 146.610 T88 -600"); is("its shift", other.tx_freq, 14601000); is("its tone", other.tx_tone, 885);
	run(6000); hear("PY5HOP", "", ":PP5PK-7  :nothing in it{73"); is("none on the alert", scr[9][0], 0); run(600); k = other.freq; keys("6"); is("closes as any key", s_view == V_MSGS && !s_alert, 1); is("not tuned", other.freq, k); see("no offer", 0, "MESSAGES"); keys("6"); see("says so", 10, "NO FREQUENCY IN IT"); run(6000);
	for (int q = 0; q < 3; q++) { char t[60]; sprintf(t, ":PP5PK-7  :number %d{8%d", q, q); hear("PY5MANY", "", t); run(600); keys("E"); } s_msg = 4; s_dirty = true; run(300); see("under the line", 8, "6 QSY 146.610"); see("the next one", 6, "PY5HOP"); keys("66"); is("closed", open_app, 0); is("there", side, 1); is("on it", gVfo.freq, 14661000);
	side = 0; fresh(); open_it(); while (s_set.msgs) drop_msg(0, false); s_list->n = 0; seal(); run(9000); }
	/* full lists, then anything at all */
	for (int i = 0; i < 40; i++) { char a[12], t[40]; sprintf(a, "PP5%c%c-%d", 'A' + i % 7, 'A' + i % 11, i % 16); sprintf(t, ":PP5PK-7  :NUMBER %d{%d", i, i); hear(a, "", t); hear(a, "", "!2616.00S/05010.00W-"); keys("E"); }
	is("messages", s_set.msgs, MESSAGES); is("stations", s_list->n, STATIONS); while (s_alert) keys(" E"); s_view = V_LIST; keys("*"); show("full");
	while (s_set.calls < CALLS) { char a[10]; sprintf(a, "PU5A%c%c", 'A' + s_set.calls, 'B'); add_call(a); } s_view = V_LIST; s_sel[0] = 0; keys("4"); see("full list", 10, "CALL LIST IS FULL");
	s_set.calls = 0; add_call("REPEATER1"); s_view = V_CALLS; s_call = 0; keys("2"); see("no room for a *", 1, ">REPEATER1"); is("still a name", length(s_list->v.calls[0].call), 9); s_view = V_LIST; while (s_set.calls < CALLS) { char a[10]; sprintf(a, "PU5A%c%c", 'A' + s_set.calls, 'B'); add_call(a); }
	srand(argc > 2 ? atoi(argv[2]) : 5);
	for (int i = 0; i < 60000; i++) {
		static const KEY_Code_t ALL[] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_STAR, KEY_HASH, KEY_ACT_MENU, KEY_ACT_MENU, KEY_ACT_EXIT, KEY_ACT_UP, KEY_ACT_DOWN, KEY_ACT_DOWN, KEY_ACT_AB };
		KEY_Code_t kk = ALL[rand() % (sizeof ALL / sizeof ALL[0])];
		if (kk == KEY_HASH && !gTextActive) continue;
		if (!open_app) { fresh(); open_it(); }
		press(kk);
		if (!open_app) continue;
		if (rand() % 6 == 0) { char a[12], t[90]; sprintf(a, "P%c5%c%c-%d", "PYU"[rand() % 3], 'A' + rand() % 3, 'A' + rand() % 3, rand() % 16); if (rand() % 2) sprintf(t, "!2%d%02d.%02dS/050%02d.00W>%s %d", rand() % 9, rand() % 60, rand() % 100, rand() % 60, rand() % 3 ? "TEXT" : "146.610MHZ T088 +999", rand()); else if (rand() % 3 == 0) sprintf(t, ":BLN%-6d:BULLETIN %d", rand() % 12, rand() % 5); else sprintf(t, ":%-9s:SOMETHING LONG ENOUGH TO TAKE SOME ROWS %d{%d", s_set.call, rand(), rand() % 99); hear(a, "", t); }
		if (s_set.calls > CALLS || s_set.msgs > MESSAGES || !s_set.new_after || !s_set.moved_by || s_more.every > EVERY_MAX || s_tx.path >= PATHS || (s_tx.path == P_TYPED && !s_more.path[0]) || s_msg > MESSAGES || s_set.freq < 13000000 || s_set.freq > 17400000) { bad++; puts("WRONG settings"); break; }
		if (s_list->sum != list_sum()) { bad++; printf("WRONG sum, view %d\n", s_view); break; }
	}
	printf("%d checks, %d wrong\n", done, bad);
	return bad != 0;
}
