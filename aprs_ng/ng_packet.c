#include "ng_packet.h"
#ifdef __clang__                         /* small before quick */
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)
#endif

const char PK_WAYS[8][10] = { "NORTH", "NORTHEAST", "EAST", "SOUTHEAST", "SOUTH", "SOUTHWEST", "WEST", "NORTHWEST" };

static int digit(unsigned c) { return c >= '0' && c <= '9'; }

/* ------------------------------------------------------------------------------------------------ text */
/* The letter under the accent, of U+00C0 to U+00FF */
static const char PLAIN[65] = "AAAAAAACEEEEIIIIDNOOOOOXOUUUUYTSAAAAAAACEEEEIIIIDNOOOOO/OUUUUYTY";

static void clean(char *to, unsigned room, const uint8_t *t, unsigned n)
{
	unsigned o = 0, i;

	for (i = 0; i < n && o < room; i++) {
		unsigned c = t[i];

		if (c == 0xC3u && i + 1u < n && t[i + 1u] >= 0x80u && t[i + 1u] < 0xC0u)
			c = (unsigned char)PLAIN[t[++i] - 0x80u];
		else if (c >= 0xC0u && (i + 1u >= n || (t[i + 1u] & 0xC0u) != 0x80u))
			c = (unsigned char)PLAIN[c - 0xC0u];        /* Latin-1 */
		else if (c >= 0x80u) {
			while (i + 1u < n && (t[i + 1u] & 0xC0u) == 0x80u)
				i++;
			c = '?';
		}
		if (c >= 'a' && c <= 'z')
			c -= 32u;
		if (c < ' ' || c == 0x7Fu)
			c = ' ';
		if (c == ' ' && (!o || to[o - 1u] == ' '))
			continue;
		to[o++] = (char)c;
	}
	while (o && to[o - 1u] == ' ')
		o--;
	to[o] = 0;
}

static void set_text(Packet *p, const uint8_t *t, unsigned n) { clean(p->text, PK_TEXT, t, n); }

static int alnum(unsigned c) { return (c | 32u) - 'a' < 26u || c - '0' < 10u; }

static void msg_number(char *to, unsigned room, const uint8_t *t, unsigned n)
{
	unsigned k = 0;

	while (k < n && k < room && (alnum(t[k]) || (t[k] == '}' && k))) {
		to[k] = (char)t[k];
		k++;
	}
	to[k] = 0;
}

/* the text{12, or ack12, or with the newer numbers the text{12}34 */
static void message(PkMessage *m, const uint8_t *t, unsigned n)
{
	unsigned at = 0, k = 3;

	while (n && (t[n - 1u] == '\r' || t[n - 1u] == '\n' || t[n - 1u] == ' '))
		n--;
	while (at < n && t[at] != '{')
		at++;
	clean(m->text, sizeof m->text - 1u, t, at);
	if (at < n)
		msg_number(m->no, sizeof m->no - 1u, t + at + 1u, n - at - 1u);
	else if (n >= 4u && n <= 8u && ((t[0] == 'a' && t[1] == 'c' && t[2] == 'k') || (t[0] == 'r' && t[1] == 'e' && t[2] == 'j'))) {
		while (k < n && (alnum(t[k]) || t[k] == '}'))
			k++;
		if (k < n)
			return;
		m->reply = t[0] == 'a' ? 1 : 2;
		msg_number(m->no, sizeof m->no - 1u, t + 3, n - 3u);
	}
}

/* ------------------------------------------------------------------------------------------------ positions */
static void moves(Packet *p, unsigned course, unsigned knots)
{
	p->course = (uint16_t)(course % 360u);
	p->speed = (uint16_t)((knots * 1852u + 500u) / 1000u);
	p->has_move = 1;
}

/* n digits, a space counting as 0 (a position made vague on purpose); -1: something else */
static int32_t number(const uint8_t *t, unsigned n)
{
	int32_t v = 0;

	while (n--) {
		unsigned c = *t++;

		if (c != ' ' && !digit(c))
			return -1;
		v = v * 10 + (c == ' ' ? 0 : (int32_t)(c - '0'));
	}
	return v;
}

static int symbol_ok(unsigned table)
{
	return table == '/' || table == '\\' || (table >= 'A' && table <= 'Z') || (table >= 'a' && table <= 'j') || digit(table);
}

static int plain_position(Packet *p, const uint8_t *t, unsigned n)   /* 2606.75S/04948.10W> */
{
	int32_t d, m, h;

	if (n < 19u || t[4] != '.' || t[14] != '.' || !symbol_ok(t[8]))
		return 0;
	d = number(t, 2), m = number(t + 2, 2), h = number(t + 5, 2);
	if (d < 0 || d > 90 || m < 0 || m > 59 || h < 0 || (t[7] != 'N' && t[7] != 'S'))
		return 0;
	p->lat = (d * 60 + m) * 100 + h;
	if (t[7] == 'S')
		p->lat = -p->lat;
	d = number(t + 9, 3), m = number(t + 12, 2), h = number(t + 15, 2);
	if (d < 0 || d > 180 || m < 0 || m > 59 || h < 0 || (t[17] != 'E' && t[17] != 'W'))
		return 0;
	p->lon = (d * 60 + m) * 100 + h;
	if (t[17] == 'W')
		p->lon = -p->lon;
	p->table = (char)t[8];
	p->code = (char)t[18];
	p->has_pos = 1;
	return 19;
}

static int packed_position(Packet *p, const uint8_t *t, unsigned n)  /* base 91: table, 4 + 4, code, course and speed, type */
{
	uint32_t lat = 0, lon = 0;

	if (n < 13u || !symbol_ok(t[0]) || digit(t[0]))
		return 0;
	for (unsigned i = 1; i < 9u; i++) {
		if (t[i] < 33u || t[i] > 123u)
			return 0;
		if (i < 5u)
			lat = lat * 91u + t[i] - 33u;
		else
			lon = lon * 91u + t[i] - 33u;
	}
	p->lat = 540000 - (int32_t)(((uint64_t)lat * 6000u + 190463u) / 380926u);
	p->lon = (int32_t)(((uint64_t)lon * 6000u + 95231u) / 190463u) - 1080000;
	if (p->lat < -540000 || p->lon > 1080000)
		return 0;
	p->table = (char)(t[0] >= 'a' && t[0] <= 'j' ? t[0] - 'a' + '0' : t[0]);
	p->code = (char)t[9];
	p->has_pos = 1;
	if (t[10] >= '!' && t[10] <= 'z' && t[11] >= '!' && ((t[12] - 33u) & 0x18u) != 0x10u) {
		uint32_t v = 65536u;                             /* 1.08 to the power of the second character, less 1 */

		for (unsigned i = t[11] - 33u; i; i--)
			v += v * 2u / 25u;
		moves(p, (t[10] - 33u) * 4u, (v - 65536u + 32768u) >> 16);
	}
	return 13;
}

/* What follows a position: course and speed, and somewhere /A= with the altitude in feet. */
static void comment(Packet *p, const uint8_t *t, unsigned n)
{
	uint8_t b[PK_TEXT + 40u];
	unsigned o = 0, i;

	if (p->code != '_' && n >= 7u && t[3] == '/' && !p->has_move) {
		int32_t c = number(t, 3), s = number(t + 4, 3);

		if (c >= 0 && c <= 360 && s >= 0) {
			if (digit(t[0]) && digit(t[4]))
				moves(p, (unsigned)c, (unsigned)s);
			t += 7;
			n -= 7u;
		}
	}
	for (i = 0; i < n && o < sizeof b; i++) {
		if (i + 9u <= n && t[i] == '/' && t[i + 1u] == 'A' && t[i + 2u] == '=') {
			unsigned neg = t[i + 3u] == '-';
			int32_t ft = number(t + i + 3u + neg, 6u - neg);

			if (ft >= 0) {
				p->alt = (ft * 3048 + 5000) / 10000;
				if (neg)
					p->alt = -p->alt;
				p->has_alt = 1;
				i += 8u;
				continue;
			}
		}
		b[o++] = t[i];
	}
	i = 0;
	while (i < o && (b[i] == '/' || b[i] == ' '))        /* left between the course and the text */
		i++;
	set_text(p, b + i, o - i);
}

static int position(Packet *p, const uint8_t *t, unsigned n)
{
	int used = plain_position(p, t, n);

	if (!used)
		used = packed_position(p, t, n);
	if (!used)
		return 0;
	if (p->code == '_') {
		p->kind = PK_WEATHER;
	}
	comment(p, t + used, n - (unsigned)used);
	return 1;
}

/* Mic-E: the latitude is in the destination address, the rest in 8 characters. */
static int mic_e(Packet *p, const char *dst, const uint8_t *t, unsigned n)
{
	int32_t v[6], d, m, h, s, c;
	unsigned i, k;

	if (n < 9u)
		return 0;
	for (i = 0; i < 6u; i++) {
		char x = dst[i];

		if (digit((unsigned char)x))
			v[i] = x - '0';
		else if (x >= 'A' && x <= 'J' && i < 3u)
			v[i] = x - 'A';
		else if (x >= 'P' && x <= 'Y')
			v[i] = x - 'P';
		else if ((x == 'K' && i < 3u) || x == 'L' || x == 'Z')
			v[i] = 0;
		else
			return 0;
	}
	if (v[0] * 10 + v[1] > 90 || v[2] > 5)
		return 0;
	p->lat = ((v[0] * 10 + v[1]) * 60 + v[2] * 10 + v[3]) * 100 + v[4] * 10 + v[5];
	if (dst[3] < 'P')
		p->lat = -p->lat;
	d = t[0] - 28 + (dst[4] >= 'P' ? 100 : 0);
	if (d >= 180 && d <= 189)
		d -= 80;
	else if (d >= 190 && d <= 199)
		d -= 190;
	m = t[1] - 28;
	if (m >= 60)
		m -= 60;
	h = t[2] - 28;
	if (d < 0 || d > 179 || m < 0 || m > 59 || h < 0 || h > 99)
		return 0;
	p->lon = (d * 60 + m) * 100 + h;
	if (dst[5] >= 'P')
		p->lon = -p->lon;
	s = (t[3] - 28) * 10 + (t[4] - 28) / 10;
	c = (t[4] - 28) % 10 * 100 + t[5] - 28;
	if (s >= 800)
		s -= 800;
	if (c >= 400)
		c -= 400;
	if (s >= 0 && c >= 0 && c <= 360 && (s || c))
		moves(p, (unsigned)c, (unsigned)s);
	p->code = (char)t[6];
	p->table = (char)t[7];
	p->has_pos = 1;
	p->kind = PK_POSITION;
	t += 8, n -= 8u;
	k = n && (*t == '>' || *t == ']' || *t == '`' || *t == '\'' || *t == ' ');   /* the kind of radio */
	t += k, n -= k;
	if (n >= 4u && t[3] == '}') {                        /* the altitude, base 91, 10 km down */
		p->alt = ((t[0] - 33) * 91 + t[1] - 33) * 91 + t[2] - 33 - 10000;
		p->has_alt = p->alt > -1000 && p->alt < 60000;
		t += 4, n -= 4u;
	}
	set_text(p, t, n);
	return 1;
}

/* ------------------------------------------------------------------------------------------------ the packet */
static unsigned copy_name(char *to, const uint8_t *t, unsigned n)
{
	unsigned o = 0;

	while (o < n && o < PK_CALL - 1u && t[o] > ' ' && t[o] < 0x7Fu) {
		to[o] = (char)(t[o] >= 'a' && t[o] <= 'z' ? t[o] - 32u : t[o]);
		o++;
	}
	to[o] = 0;
	return o;
}

static void information(Packet *p, PkMessage *m, const char *dst, const uint8_t *t, unsigned n)
{
	static const char TO[] = "MESSAGE TO ";
	uint8_t b[PK_TEXT + 20u];
	unsigned i, k;

	if (!n)
		return;
	switch (t[0]) {
	case '!':
	case '=':
		p->kind = PK_POSITION;
		if (!position(p, t + 1, n - 1u))
			set_text(p, t + 1, n - 1u);
		return;
	case '/':
	case '@':
		p->kind = PK_POSITION;
		if (n < 9u || !position(p, t + 8, n - 8u))
			set_text(p, t + 1, n - 1u);
		return;
	case '`':
	case '\'':
	case 0x1C:
	case 0x1D:
		mic_e(p, dst, t + 1, n - 1u);
		return;
	case ';':                                            /* an object: 9 characters, * or _, the time */
		if (n < 31u || (t[10] != '*' && t[10] != '_'))
			return;
		p->kind = PK_OBJECT;
		copy_name(p->via, (const uint8_t *)p->call, PK_CALL - 1u);
		for (i = 0, k = 9u; k && t[k] == ' '; k--)
			;
		for (; i < k; i++)
			p->call[i] = (char)(t[1u + i] >= 'a' && t[1u + i] <= 'z' ? t[1u + i] - 32u : t[1u + i]);
		p->call[i] = 0;
		position(p, t + 18, n - 18u);
		p->kind = PK_OBJECT;
		return;
	case ')':                                            /* an item: 3 to 9 characters, ! or _ */
		for (k = 1; k < n && k < 11u && t[k] != '!' && t[k] != '_'; k++)
			;
		if (k < 4u || k > 10u || k >= n)
			return;
		p->kind = PK_OBJECT;
		copy_name(p->via, (const uint8_t *)p->call, PK_CALL - 1u);
		for (i = 0; i < k - 1u; i++)
			p->call[i] = (char)(t[1u + i] >= 'a' && t[1u + i] <= 'z' ? t[1u + i] - 32u : t[1u + i]);
		p->call[i] = 0;
		position(p, t + k + 1u, n - k - 1u);
		p->kind = PK_OBJECT;
		return;
	case ':':
		if (n < 11u || t[10] != ':')
			return;
		p->kind = PK_MESSAGE;
		copy_name(p->to, t + 1, 9);
		for (i = 0; TO[i]; i++)
			b[i] = (uint8_t)TO[i];
		for (k = 0; p->to[k]; k++)
			b[i++] = (uint8_t)p->to[k];
		set_text(p, b, i);
		message(m, t + 11, n - 11u);
		return;
	case '>':
		p->kind = PK_STATUS;
		if (n >= 8u && t[7] == 'z' && number(t + 1, 6) >= 0)
			t += 7, n -= 7u;
		set_text(p, t + 1, n - 1u);
		return;
	default:
		set_text(p, t, n);
	}
}

/* }PP5ABC-9>APRS,TCPIP,PP5PK-10*:the packet itself. What is inside is about another station than the one we heard. */
static int third_party(Packet *p, PkMessage *m, const uint8_t *t, unsigned n)
{
	char dst[PK_CALL], outer[PK_CALL];
	unsigned at, k;

	for (at = 1; at < n && t[at] != '>'; at++)
		;
	if (at >= n || at < 4u || at > 10u)
		return 0;
	for (k = 0; k < PK_CALL; k++)
		outer[k] = p->call[k];
	copy_name(p->call, t + 1, at - 1u);
	k = ++at;
	while (at < n && t[at] != ':' && t[at] != ',')
		at++;
	for (unsigned i = 0; i < PK_CALL; i++)
		dst[i] = 0;
	copy_name(dst, t + k, at - k);
	while (at < n && t[at] != ':')
		at++;
	if (at >= n)
		return 0;
	for (k = 0; k < PK_CALL; k++)
		p->via[k] = outer[k];
	p->inet = 1;
	information(p, m, dst, t + at + 1u, n - at - 1u);
	return 1;
}

static void address(char *to, const uint8_t *f)
{
	unsigned o = 0, ssid = f[6] >> 1 & 15u;

	for (unsigned i = 0; i < 6u && f[i] >> 1 != ' '; i++)
		to[o++] = (char)(f[i] >> 1);
	if (ssid) {
		to[o++] = '-';
		if (ssid > 9u)
			to[o++] = '1';
		to[o++] = (char)('0' + ssid % 10u);
	}
	to[o] = 0;
}

int pk_parse(const uint8_t *f, unsigned n, Packet *p, PkMessage *m)
{
	char dst[PK_CALL];
	unsigned at = 14;

	for (unsigned i = 0; i < sizeof *p; i++)
		((uint8_t *)p)[i] = 0;
	for (unsigned i = 0; i < sizeof *m; i++)
		((uint8_t *)m)[i] = 0;
	if (n < 16u)
		return 0;
	for (unsigned i = 0; i < PK_CALL; i++)
		dst[i] = 0;
	address(dst, f);
	address(p->call, f + 7);
	if (!(f[13] & 1u))
		do {
			if (at + 9u > n)
				return 0;
			if (f[at + 6u] & 0x80u) {                    /* it went through this one: the last of them is who we hear */
				char c[PK_CALL];
				const char *w = "WIDE";
				unsigned k = 0;

				address(c, f + at);
				while (k < 4u && c[k] == w[k])
					k++;
				if (k < 4u)                              /* a used up WIDE2 names nobody */
					for (k = 0; k < PK_CALL; k++)
						p->via[k] = c[k];
			}
			at += 7u;
		} while (!(f[at - 1u] & 1u));
	at += 2u;
	if (at > n || !p->call[0])
		return 0;
	if (at < n && f[at] == '}')
		return third_party(p, m, f + at, n - at);
	information(p, m, dst, f + at, n - at);
	return 1;
}

/* ------------------------------------------------------------------------------------------------ distance */
/* 32768 * cos of every 5 degrees */
static const uint16_t COS5[19] = { 32768, 32643, 32270, 31651, 30792, 29698, 28378, 26842, 25102, 23170, 21063, 18795, 16384,
	13848, 11207, 8481, 5690, 2856, 0 };

/* The square root by Newton's steps, from above */
static uint32_t root(uint64_t v)
{
	uint64_t x = 1, next;

	if (!v)
		return 0;
	while (x * x < v && x < 0xFFFFFFFFull)
		x *= 2u;
	while ((next = (x + v / x) / 2u) < x)
		x = next;
	return (uint32_t)x;
}

static uint32_t size(int32_t v) { return (uint32_t)(v < 0 ? -v : v); }

/* On a flat map around the middle of the two: 1 % off at 1000 km, far more than radio needs. */
uint32_t pk_distance(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2, unsigned *way)
{
	int32_t dy = lat2 - lat1, dx = lon2 - lon1, mid = (lat1 + lat2) / 2;
	uint32_t c, k, ax, ay;

	if (dx > 1080000)
		dx -= 2160000;
	else if (dx < -1080000)
		dx += 2160000;
	if (mid < 0)
		mid = -mid;
	k = (uint32_t)mid / 30000u;
	if (k > 17u)
		k = 17u;
	c = COS5[k] - (COS5[k] - COS5[k + 1u]) * ((uint32_t)mid - k * 30000u) / 30000u;
	dx = (int32_t)((int64_t)dx * (int32_t)c / 32768);
	ay = size(dy);
	ax = size(dx);
	if (way) {                                           /* tan 22.5 degrees is 0.414 */
		unsigned north = dy >= 0, east = dx >= 0;

		if (ax * 1000ull < ay * 414ull)
			*way = north ? 0u : 4u;
		else if (ay * 1000ull < ax * 414ull)
			*way = east ? 2u : 6u;
		else
			*way = north ? (east ? 1u : 7u) : (east ? 3u : 5u);
	}
	return (uint32_t)((uint64_t)root((uint64_t)ax * ax + (uint64_t)ay * ay) * 1852u / 100u);
}

/* ------------------------------------------------------------------------------------------------ grid locator */
/* Two letters of 20 by 10 degrees, two digits of 2 by 1, two letters of 5 by 2.5 minutes, two digits of 30 by 15 seconds.
 * In 1/200 minutes, so that the middle of the smallest is a whole number. */
int pk_from_grid(const char *g, int32_t *lat, int32_t *lon)
{
	static const uint8_t MANY[4] = { 18, 10, 24, 10 };
	static const int32_t SIZE[4] = { 120000, 12000, 500, 50 };       /* of latitude; longitude is twice that */
	int32_t y = 0, x = 0;
	unsigned n = 0, i;

	while (g[n])
		n++;
	if (n != 6u && n != 8u)
		return 0;
	for (i = 0; i < n; i++) {
		unsigned pair = i / 2u, v = pair & 1u ? (unsigned)(g[i] - '0') : (unsigned)(g[i] - 'A');

		if (v >= MANY[pair])
			return 0;
		if (i & 1u)
			y += (int32_t)v * SIZE[pair];
		else
			x += (int32_t)v * SIZE[pair] * 2;
	}
	y += SIZE[n / 2u - 1u] / 2;
	x += SIZE[n / 2u - 1u];
	*lat = (y - 1080000) / 2;
	*lon = (x - 2160000) / 2;
	return 1;
}

void pk_to_grid(char out[7], int32_t lat, int32_t lon)
{
	uint32_t y = (uint32_t)(lat + 540000) * 2u, x = (uint32_t)(lon + 1080000) * 2u;

	y = y > 2159999u ? 2159999u : y;
	x = x > 4319999u ? 4319999u : x;
	out[0] = (char)('A' + x / 240000u);
	out[1] = (char)('A' + y / 120000u);
	out[2] = (char)('0' + x / 24000u % 10u);
	out[3] = (char)('0' + y / 12000u % 10u);
	out[4] = (char)('A' + x % 24000u / 1000u);
	out[5] = (char)('A' + y % 12000u / 500u);
	out[6] = 0;
}
#ifdef __clang__
#pragma clang attribute pop
#endif

static int three(const char *t)             /* exactly these three digits, or -1 */
{
	for (unsigned i = 0; i < 3u; i++)
		if (!digit((uint8_t)t[i]))
			return -1;
	return (int)number((const uint8_t *)t, 3);
}

static const char *pk_freq(const char *t, uint32_t skip, uint32_t *f)   /* the first one in t: what follows it, 0 if none */
{
	for (const char *s = t; *s; s++) {
		const char *e = s + 4;
		uint32_t k = 10000u;

		if (three(s) < 0 || (s[3] != '.' && s[3] != ',') || !digit((uint8_t)s[4]) || !digit((uint8_t)s[5]))
			continue;
		if (s > t && (digit((uint8_t)s[-1]) || s[-1] == '.'))
			continue;
		*f = (uint32_t)three(s) * 100000u;
		for (; digit((uint8_t)*e) && k; e++, k /= 10u)
			*f += (uint32_t)(*e - '0') * k;
		if (digit((uint8_t)*e) || (*e == '.' && digit((uint8_t)e[1])))
			continue;
		if (e == s + 7 && (e[-1] == '2' || e[-1] == '7'))
			*f += 50u;                   /* 146.512 is 146.5125 */
		if (*f != skip && ((*f >= 13600000u && *f <= 17400000u) || (*f >= 40000000u && *f <= 48000000u)))
			return e;
	}
	return 0;
}

int pk_qsy(const Packet *p, uint32_t skip, PkQsy *q)
{
	const char *e = p->kind == PK_OBJECT ? pk_freq(p->call, skip, &q->rx) : 0;

	q->tx = q->tone = q->both = 0;
	if (e)
		e = p->text;
	else {
		if (!(e = pk_freq(p->text, skip, &q->rx)))
			return 0;
		while (*e == ' ')
			e++;
		if (e[0] != 'M' || e[1] != 'H' || e[2] != 'Z')
			return 1;                    /* free text: what follows may be anything */
		e += 3;
	}
	for (;;) {                               /* T088 or C088, +060 or -060; others with three digits are left out */
		int v;
		char c;

		while (*e == ' ')
			e++;
		c = *e;
		if (!c || (v = three(e + 1)) < 0 || digit((uint8_t)e[4]))
			return 1;
		if (c == '+' || c == '-')
			q->tx = c == '+' ? q->rx + (uint32_t)v * 1000u : q->rx - (uint32_t)v * 1000u;
		else if ((c == 'T' || c == 'C') && v >= 67 && v <= 254) {
			q->tone = (uint8_t)v;
			q->both = c == 'C';
		} else if (c != 'D' && c != 'T')
			return 1;
		e += 4;
	}
}
