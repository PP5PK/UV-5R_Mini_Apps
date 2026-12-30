/* The app's screens, keys, alerts and saved data on a PC, with the radio imitated. FW: a checkout of the firmware's source.
 * gcc -no-pie -g -fsanitize=address,undefined -I.. -I$FW/src -I$FW/src/driver -o /tmp/st screens_test.c ../ng_alert.c \
 *     ../ng_packet.c ../ng_hdlc.c ../afsk_rx.c $FW/src/ui/textentry.c && /tmp/st        (/tmp/st -v shows every screen) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../aprs_ng.c"

/* ---- the radio */
static uint8_t scratch[0x4000] __attribute__((aligned(8)));
static uint8_t flash[4096];
static uint32_t flash_key, flash_len, saves, flash_no;
static char scr[11][40];
static int bad, done, verbose, notified;
uint32_t gAppsUptimeMs = 5000;
uint8_t gMonBt;
BtLeStats_t gBtLe;
uint8_t *SCRATCH_Get(uint32_t *n) { *n = sizeof scratch; return scratch; }
static uint32_t f_load(uint32_t k, void *b, uint32_t n) { if (k != flash_key) return 0; n = n < flash_len ? n : flash_len; memcpy(b, flash, n); return n; }
static uint32_t f_save(uint32_t k, const void *b, uint32_t n) { if (flash_no || n > 4076) return 0; flash_key = k; flash_len = n; memcpy(flash, b, n); saves++; return n; }
static const StorageFeature_t STORE = { .size = sizeof(StorageFeature_t), .rev = 2, .load = f_load, .save = f_save };
const void *SYS_Feature(uint16_t id, uint16_t rev) { (void)rev; return id == SYS_FEATURE_STORE ? &STORE : 0; }
static void row(int r, const char *t, uint16_t c)
{
	(void)c;
	if (strlen(t) > 20) { bad++; printf("WRONG: %zu characters: %s\n", strlen(t), t); }
	for (const char *p = t; *p; p++) if (*p < ' ' || *p > '~' || (*p >= 'a' && *p <= 'z')) { bad++; printf("WRONG character in %s\n", t); break; }
	snprintf(scr[r + 1], sizeof scr[0], "%s", t);
}
void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; for (int i = 1; i < 11; i++) scr[i][0] = 0; }
void UI_TitleBar(const char *l, const char *r) { snprintf(scr[0], sizeof scr[0], "%-*s%s", (int)(20 - strlen(r)), l, r); if (strlen(l) + strlen(r) > 14) { bad++; printf("WRONG title %s\n", scr[0]); } }
uint8_t UI_PrintPadded(const char *t, uint8_t x, uint8_t y, uint16_t c, uint16_t bg, uint8_t n) { (void)x; (void)bg; (void)n; row((y - 16) / 11, t, c); return 0; }
void APP_Notify(void) { notified++; }
bool BT_IsConnected(void) { return false; }
void BT_Init(BT_ReceiveHandler_t on) { (void)on; }
uint16_t BK4819_ReadRegister(uint8_t r) { (void)r; return 0; }
void BK4819_WriteRegister(uint8_t r, uint16_t v) { (void)r; (void)v; }
void RADIO_ProbeBegin(void) {}
void RADIO_ProbeEnd(void) {}
void RADIO_ProbeListen(uint32_t f) { (void)f; }
bool FMRX_BeepPrepare(void) { DAC_DRIVE |= DRIVE_LET | DRIVE_ON; return true; }
bool WIRE_Start(WireTap_t t) { (void)t; return true; }
void WIRE_Stop(void) {}
uint16_t RADIO_ProbeLevel(void) { return 0; }
uint32_t WIRE_Filled(void) { return 0; }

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
static void see(const char *what, int r, const char *want) { show(what); done++; if (strncmp(scr[r], want, strlen(want))) { bad++; printf("WRONG %s: row %d is \"%s\", not \"%s\"\n", what, r, scr[r], want); } }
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
	s_view = s_alert = s_page = s_msg = s_msg_top = s_call = s_call_top = s_top = s_sel_row = 0;
	s_sel[0] = 0; s_note = s_active = false; memset(s_last_ms, 0, sizeof s_last_ms);
}
static void setting(void) { s_set.lat = -156677; s_set.lon = -298810; s_set.has_pos = 1; memcpy(s_set.call, "PP5PK-7", 8); changed(); run(6000); }

int main(int argc, char **argv)
{
	verbose = argc > 1 && !strcmp(argv[1], "-v");
	setvbuf(stdout, 0, _IONBF, 0);
	if (mmap((void *)0x1E0000, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED) { perror("mmap"); return 2; }
	/* what 0.4 saved comes along */
	RadioSet old = { 14439000, -156677, -298810, 1, MODE_FIX, { 0 } };
	flash_key = SAVE_OLD; flash_len = sizeof old; memcpy(flash, &old, sizeof old);
	open_it(); see("first", 0, "BEACONS"); is("0.4's frequency", s_set.freq, 14439000); is("0.4's mode", s_set.mode, MODE_FIX); is("0.4's position", s_set.lat, -156677);
	s_set.has_pos = 0; changed();
	keys("*"); see("messages, no call", 3, "SET YOUR CALL");
	keys("0"); see("setup", 1, ">1 CALL         NONE"); keys("1"); keys("7 7#5#7551#7"); see("typing the call", 3, "PP5PK-7"); keys("M"); see("typed", 1, ">1 CALL      PP5PK-7");
	keys("1****M"); see("wrong call", 5, "NOT A CALLSIGN"); keys("E"); see("kept", 1, ">1 CALL      PP5PK-7");
	keys("3"); keys("4#M"); see("wrong grid", 5, "NOT A LOCATOR"); keys("*4 4#53#222888"); see("grid", 3, "GG53CV"); keys("M"); see("grid set", 6, ">3 LOCATOR    GG53CV"); is("lat", s_set.lat, -156625);
	keys("2261116M0498017M"); is("lat typed", s_set.lat, -156670); see("position", 4, " 26.1117S 049.8017W");
	keys("*"); see("alerts", 1, ">1 BEACONS       ALL"); keys("3125"); see("km", 3, "12.5 KM"); keys("M"); see("km set", 3, ">3 MOVED BY   12.5KM"); keys("3M"); see("km 0", 5, "0.1 TO 99.9"); keys("5M"); is("0.5", s_set.moved_by, 5);
	keys("299M"); see("hours", 2, ">2 NEW AFTER     99H"); keys("212M4"); see("own", 4, ">4 OWN BEACON     ON"); keys("6"); see("line", 6, ">6 BEACON VIEW  LINE"); keys("67"); see("time", 7, ">7 BEACON TIME   10S"); keys("778"); see("msg time", 8, ">8 MSG TIME      10S"); keys("88"); is("hold", MSG_S[s_set.msg_time], 0);
	keys("1"); see("rule", 9, "NOT HEARD FOR 12H"); keys("1"); see("rule 2", 9, "NEW OR MOVED 0.5KM"); keys("1"); see("rule 3", 9, "ONLY THE CALL LIST"); keys("1");
	keys("5"); see("no calls", 3, "THE LIST IS EMPTY"); keys("17 999#5M"); see("add a beginning", 1, ">PY5*         ALWAYS"); keys("2"); see("stays", 1, ">PY5*"); keys("M"); see("never", 1, ">PY5*          NEVER");
	keys("17 7#5#222 22 2221#9M"); show("second call"); keys("2"); see("any", 2, ">PP5CBC*"); keys("2"); see("none", 2, ">PP5CBC "); keys("3"); is("one left", s_set.calls, 1); keys("3"); is("empty", s_set.calls, 0); keys("E*"); see("radio", 1, ">1 RX MODE      STD+");
	keys("1"); see("mode", 2, ">2 STD+ (NOW)"); keys("E3"); see("level", 0, "LEVEL"); keys("E"); see("back", 5, ">3 LEVEL"); keys("EH"); see("help", 0, "HELP"); keys("H");

	/* beacons */
	setting(); keys(""); see("list", 0, "BEACONS");
	hear("PY5ABC-9", "", "!2607.00S/04950.00W>INDO PARA CURITIBA COM O CARRO NOVO"); see("new", 0, "NEW STATION"); see("who", 1, "PY5ABC-9"); is("light", notified, 1);
	run(4000); see("gone", 0, "BEACONS"); see("listed", 1, ">PY5ABC-9");
	hear("PY5ABC-9", "PP5DIG-1", "!2607.00S/04950.00W>INDO PARA CURITIBA COM O CARRO NOVO"); is("the same, repeated", s_alert, NO_ALERT);
	hear("PY5ABC-9", "", "!2607.10S/04950.00W>OI"); see("small move", 0, "BEACON "); keys("M"); see("open", 0, "PY5ABC-9"); see("its rule", 10, "4 ALERT: NORMAL"); keys("4"); see("always", 10, "4 ALERT: ALWAYS"); keys("4"); see("never", 10, "4 ALERT: NEVER"); keys("E");
	hear("PY5ABC-9", "", "!2617.10S/04950.00W>OI"); is("never", s_alert, NO_ALERT); keys("4"); see("note", 10, "PY5ABC-9: NORMAL"); run(6000); see("note gone", 10, "0 SETUP");
	s_set.rule = AL_MOVED; s_set.line = 1;
	hear("PY5ABC-9", "", "!2607.12S/04950.00W>OI"); see("back near its last alert", 10, "0 SETUP"); hear("PY5ABC-9", "", "!2607.40S/04950.00W>OI"); see("0.56 km", 10, "MOV PY5ABC-9"); run(6000);
	for (int i = 0; i < 7; i++) { char t[60]; sprintf(t, "!2607.%02dS/04950.00W>OI", 45 + i * 5); hear("PY5ABC-9", "", t); if (i < 4) is("slowly", s_note, 0); } see("slowly adds up", 10, "MOV PY5ABC-9");
	s_set.rule = AL_NEW; hear("PP5XYZ-15", "", "!2615.00S/05210.00W-"); see("line", 10, "NEW PP5XYZ-15  236KM"); hear("PP5XYZ-15", "", "!2616.00S/05010.00W-"); run(6000);
	gAppsUptimeMs += 12u * 3600000u; hear("PP5XYZ-15", "", "!2616.00S/05010.00W-"); see("12 h later", 10, "NEW PP5XYZ-15"); run(6000);
	s_set.line = 0; s_set.rule = AL_OFF; hear("PP5NEW", "", "!2616.00S/05010.00W-"); is("off", s_alert, NO_ALERT);
	hear("PP5PK-7", "PP5DIG-1", "!2616.00S/05010.00W-"); see("mine", 0, "MY BEACON"); see("via", 1, "HEARD VIA PP5DIG-1"); keys("E"); see("closed", 0, "BEACONS"); s_set.rule = AL_ALL;

	/* messages */
	unsigned k = notified;
	hear("PP5DIG-1", "", "}PY5ABC-9>APRS,TCPIP,PP5DIG-1*::PP5PK-7  :Chego as 18h no clube, leva o cabo do radio e a antena nova ok{12"); see("message", 0, "MSG FOR YOU"); see("from", 1, "PY5ABC-9"); is("light", notified - k, 1);
	hear("PP5NEW", "", "!2617.00S/05010.00W-"); see("no beacon over it", 0, "MSG FOR YOU"); hear("PP5XYZ", "", ":PP5PK-7  :QSL, 73{3"); see("one more", 9, "1 MORE AFTER THIS"); run(60000); see("it stays", 1, "PY5ABC-9");
	keys("E"); see("the next", 1, "PP5XYZ"); run(600); keys("M"); see("opened", 0, "PP5XYZ"); see("text", 3, "QSL, 73"); keys("E"); see("both", 1, ">PP5XYZ    READ"); see("both", 3, " PY5ABC-9  READ");
	hear("PP5XYZ", "PP5DIG-1", ":PP5PK-7  :QSL, 73{3"); hear("PP5XYZ", "", ":PP5PK-9  :NOT ME{4"); hear("PP5XYZ", "", ":PP5PK-7  :ack5"); hear("PP5XYZ", "", ":PP5PK    :NOT ME"); is("only two", s_set.msgs, 2); is("nothing shown", s_alert, NO_ALERT);
	keys("*01"); hear("PP5XYZ", "", ":PP5PK-7  :WHILE TYPING"); see("waits", 0, "MY CALLSIGN"); keys("E"); see("then", 0, "MSG FOR YOU"); s_set.msg_time = 0; run(11000); see("10 s", 0, "STATION"); keys("E"); see("still new", 8, "1 NEW MSG: KEY *");
	keys("*"); see("new", 1, ">PP5XYZ    NEW"); keys("*");

	/* closed and opened again; then the radio off and on */
	run(6000); uint32_t was = saves; is("saved", s_save, 0); keys("E"); see("says so", 2, "CLOSING THE APP"); keys("D"); see("not after all", 0, "BEACONS"); keys("*E"); hear("PY5ABC-9", "", "!2607.00S/04950.00W>"); is("no alert over it", s_alert, NO_ALERT); is("still open", open_app, 1); run(1500); is("closed by itself", open_app, 0); fresh(); open_it(); keys("E"); keys("E"); is("closed", open_app, 0); is("nothing to write", saves, was); fresh(); open_it(); see("opened again", 0, "BEACONS"); is("stations", s_list->n, 5); is("messages", s_set.msgs, 3); is("no old alert", s_alert, NO_ALERT);
	flash_no = 1; hear("PP5XYZ", "", ":PP5PK-7  :NOT IN THE FLASH{8"); keys("E"); keys("EE"); flash_no = 0; fresh(); open_it(); is("kept without the flash", s_set.msgs, 4); run(6000); is("and written later", s_save, 0);
	keys("EE"); gAppsUptimeMs = 4000; fresh(); open_it(); is("off and on: stations", s_list->n, 0); is("messages", s_set.msgs, 4); keys("*"); see("no age", 1, ">PP5XYZ    READ   --"); is("call", same(s_set.call, "PP5PK-7"), 1); keys("*");

	/* full lists, then anything at all */
	for (int i = 0; i < 40; i++) { char a[12], t[40]; sprintf(a, "PP5%c%c-%d", 'A' + i % 7, 'A' + i % 11, i % 16); sprintf(t, ":PP5PK-7  :NUMBER %d{%d", i, i); hear(a, "", t); hear(a, "", "!2616.00S/05010.00W-"); keys("E"); }
	is("messages", s_set.msgs, MESSAGES); is("stations", s_list->n, STATIONS); while (s_alert) keys(" E"); s_view = V_LIST; keys("*"); show("full");
	while (s_set.calls < CALLS) { char a[10]; sprintf(a, "PU5A%c%c", 'A' + s_set.calls, 'B'); add_call(a); } s_view = V_LIST; s_sel[0] = 0; keys("4"); see("full list", 10, "CALL LIST IS FULL");
	srand(5);
	for (int i = 0; i < 60000; i++) {
		static const KEY_Code_t ALL[] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_STAR, KEY_HASH, KEY_ACT_MENU, KEY_ACT_MENU, KEY_ACT_EXIT, KEY_ACT_UP, KEY_ACT_DOWN, KEY_ACT_DOWN, KEY_ACT_AB };
		KEY_Code_t kk = ALL[rand() % (sizeof ALL / sizeof ALL[0])];
		if (kk == KEY_HASH && !gTextActive) continue;
		if (!open_app) { fresh(); open_it(); }
		press(kk);
		if (!open_app) continue;
		if (rand() % 6 == 0) { char a[12], t[90]; sprintf(a, "P%c5%c%c-%d", "PYU"[rand() % 3], 'A' + rand() % 3, 'A' + rand() % 3, rand() % 16); if (rand() % 2) sprintf(t, "!2%d%02d.%02dS/050%02d.00W>TEXT %d", rand() % 9, rand() % 60, rand() % 100, rand() % 60, rand()); else sprintf(t, ":%-9s:SOMETHING LONG ENOUGH TO TAKE SOME ROWS %d{%d", s_set.call, rand(), rand() % 99); hear(a, "", t); }
		if (s_set.calls > CALLS || s_set.msgs > MESSAGES || !s_set.new_after || !s_set.moved_by || s_set.freq < 13000000 || s_set.freq > 17400000) { bad++; puts("WRONG settings"); break; }
		if (s_list->sum != list_sum()) { bad++; printf("WRONG sum, view %d\n", s_view); break; }
	}
	printf("%d checks, %d wrong\n", done, bad);
	return bad != 0;
}
