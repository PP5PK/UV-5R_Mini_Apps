#include "ng_send.h"
#include "ng_hdlc.h"

#define FLAGS_AFTER 3u

static char *add(char *o, const char *t)
{
	while (*t)
		*o++ = *t++;
	*o = 0;
	return o;
}

/* ------------------------------------------------------------------------------------------------ the frame */
static uint8_t *address(uint8_t *f, const char *call, unsigned c_bit, unsigned last)
{
	unsigned i, ssid = 0;

	for (i = 0; i < 6u; i++)
		*f++ = (uint8_t)((*call && *call != '-' && *call != ',' ? *call++ : ' ') << 1);
	if (*call == '-')
		while (*++call >= '0' && *call <= '9')
			ssid = ssid * 10u + (unsigned)(*call - '0');
	*f++ = (uint8_t)(c_bit << 7 | 0x60u | (ssid & 15u) << 1 | last);
	return f;
}

int sn_path(char out[SN_PATH], const char *typed)
{
	const char *t = typed;
	char *o = out;
	unsigned hops = 0;

	for (;;) {
		unsigned n = 0, ssid = 0, digits = 0;

		while (*t == ' ' || *t == ',')
			t++;
		if (!*t)
			break;
		if (++hops > SN_HOPS)
			goto wrong;
		if (hops > 1u)
			*o++ = ',';
		for (; (*t >= 'A' && *t <= 'Z') || (*t >= '0' && *t <= '9'); n++) {
			if (n == 6u)
				goto wrong;
			*o++ = *t++;
		}
		if (*t == '-') {
			for (*o++ = *t++; *t >= '0' && *t <= '9'; digits++) {
				if (digits == 2u)
					goto wrong;
				ssid = ssid * 10u + (unsigned)(*t - '0');
				*o++ = *t++;
			}
			if (!digits || ssid > 15u)
				goto wrong;
		}
		if (n < 2u || (*t && *t != ' ' && *t != ','))
			goto wrong;
	}
	*o = 0;
	return 1;
wrong:
	out[0] = 0;
	return 0;
}

unsigned sn_frame(uint8_t f[SN_FRAME], const char *from, const char *path, const char *info)
{
	uint8_t *o = f;
	unsigned n = 0, sum;

	while (info[n])
		n++;
	if (!from[0] || !n || n >= SN_INFO)
		return 0;
	o = address(o, "APZNG", 1u, 0);          /* APZ: programs without an identifier of their own */
	o = address(o, from, 0, !path[0]);
	for (n = 0; *path && n < SN_HOPS; n++) {
		const char *next = path;

		while (*next && *next != ',')
			next++;
		o = address(o, path, 0, !*next || n == SN_HOPS - 1u);
		path = *next ? next + 1 : next;
	}
	*o++ = 0x03;
	*o++ = 0xF0;
	while (*info)
		*o++ = (uint8_t)*info++;
	sum = hd_fcs(f, (unsigned)(o - f));
	*o++ = (uint8_t)sum;
	*o++ = (uint8_t)(sum >> 8);
	return (unsigned)(o - f);
}

/* ------------------------------------------------------------------------------------------------ its bits */
void sn_start(Sender *s, const uint8_t *f, unsigned n, unsigned flags)
{
	s->f = f;
	s->n = (uint16_t)n;
	s->flags = (uint16_t)(flags ? flags : 1u);
	s->at = 0;
	s->bit = s->ones = s->tail = 0;
	s->high = 1;
}

int sn_next(Sender *s)
{
	unsigned one;

	if (s->flags) {
		one = 0x7Eu >> s->bit & 1u;
		if (++s->bit == 8u) {
			s->bit = 0;
			s->flags--;
		}
	} else if (s->ones == 5u) {              /* five ones in a row are followed by a 0 that does not count */
		one = 0;
		s->ones = 0;
	} else if (s->at < s->n) {
		one = (unsigned)s->f[s->at] >> s->bit & 1u;
		s->ones = (uint8_t)(one ? s->ones + 1u : 0u);
		if (++s->bit == 8u) {
			s->bit = 0;
			s->at++;
		}
	} else if (!s->tail) {
		s->tail = 1;
		s->flags = FLAGS_AFTER;
		return sn_next(s);
	} else
		return -1;
	if (!one)
		s->high ^= 1u;
	return s->high;
}

/* ------------------------------------------------------------------------------------------------ what it says */
static char *angle(char *o, int32_t v, unsigned degrees, char plus, char minus)
{
	uint32_t a = (uint32_t)(v < 0 ? -v : v), d = a / 6000u, m = a % 6000u;

	if (degrees == 3u)
		*o++ = (char)('0' + d / 100u);
	*o++ = (char)('0' + d / 10u % 10u);
	*o++ = (char)('0' + d % 10u);
	*o++ = (char)('0' + m / 1000u);
	*o++ = (char)('0' + m / 100u % 10u);
	*o++ = '.';
	*o++ = (char)('0' + m / 10u % 10u);
	*o++ = (char)('0' + m % 10u);
	*o++ = v < 0 ? minus : plus;
	return o;
}

void sn_position(char *info, int32_t lat, int32_t lon, char table, char code, const char *text)
{
	char *o = info;

	*o++ = '=';                              /* a position without time, of a station that takes messages */
	o = angle(o, lat, 2, 'N', 'S');
	*o++ = table;
	o = angle(o, lon, 3, 'E', 'W');
	*o++ = code;
	add(o, text);
}

void sn_message(char *info, const char *to, const char *text, const char *no)
{
	char *o = info;

	*o++ = ':';
	o = add(o, to);
	while (o < info + 10)
		*o++ = ' ';
	*o++ = ':';
	o = add(o, text);
	if (no[0]) {
		*o++ = '{';
		add(o, no);
	}
}
