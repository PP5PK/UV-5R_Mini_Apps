/* APRS station, position, bearing and messages from AX.25 frames (1.93-1.97). See aprspos.h. */
#include "aprspos.h"
#include "kiss.h"

#define H_PER_DEG 6000            /* hundredths of a minute in one degree */

static int digit(uint8_t c)
{
	return c >= '0' && c <= '9';
}

static char upcase(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

/* n decimal digits, spaces (position ambiguity) read as 0. -1 when a character is not allowed. */
static int digits(const uint8_t *p, unsigned n)
{
	int v = 0;
	unsigned i;

	for (i = 0; i < n; i++) {
		uint8_t c = p[i] == ' ' ? '0' : p[i];

		if (!digit(c))
			return -1;
		v = v * 10 + (c - '0');
	}
	return v;
}

/* Four base-91 characters. -1 when one is out of range. */
static int32_t base91(const uint8_t *p)
{
	int32_t v = 0;
	unsigned i;

	for (i = 0; i < 4u; i++) {
		if (p[i] < 33u || p[i] > 123u)
			return -1;
		v = v * 91 + (p[i] - 33);
	}
	return v;
}

/* Offset of the information field: past the addresses, control and PID. 0 when the frame is not UI. */
static unsigned info_at(const uint8_t *f, unsigned len)
{
	unsigned pos = 0;

	if (len < 16u)
		return 0;
	while (pos + 7u <= len && !(f[pos + 6u] & 1u)) {
		pos += 7u;
		if (pos > 7u * 10u)
			return 0;
	}
	pos += 7u;
	if (pos + 2u >= len || f[pos] != 0x03u || f[pos + 1u] != 0xF0u)
		return 0;
	return pos + 2u;
}

unsigned aprspos_source(const uint8_t *f, unsigned len, char *out)
{
	unsigned i, n = 0, ssid;

	out[0] = 0;
	if (len < 16u)
		return 0;
	for (i = 0; i < 6u; i++) {
		uint8_t c = (uint8_t)(f[7u + i] >> 1);

		if (c == ' ')
			break;
		if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
			return 0;
		out[n++] = (char)c;
	}
	if (!n)
		return 0;
	ssid = (f[13] >> 1) & 0x0Fu;
	if (ssid) {
		out[n++] = '-';
		if (ssid >= 10u)
			out[n++] = '1';
		out[n++] = (char)('0' + ssid % 10u);
	}
	out[n] = 0;
	return n;
}

/* "DDMM.hhN" + table + "DDDMM.hhW" + symbol */
static int plain(const uint8_t *p, unsigned n, int32_t *lat, int32_t *lon)
{
	int ld, lm, lh, od, om, oh;
	uint8_t q[19];
	unsigned i;

	if (n < 19u || p[4] != '.' || p[14] != '.')
		return 0;
	for (i = 0; i < 19u; i++)                  /* digits left out on purpose are spaces (2.32) */
		q[i] = p[i] == ' ' ? '0' : (uint8_t)upcase((char)p[i]);
	p = q;
	ld = digits(p, 2); lm = digits(p + 2, 2); lh = digits(p + 5, 2);
	od = digits(p + 9, 3); om = digits(p + 12, 2); oh = digits(p + 15, 2);
	if (ld < 0 || lm < 0 || lh < 0 || od < 0 || om < 0 || oh < 0)
		return 0;
	if ((p[7] != 'N' && p[7] != 'S') || (p[17] != 'E' && p[17] != 'W'))
		return 0;
	if (ld > 90 || lm > 59 || od > 180 || om > 59)
		return 0;
	*lat = ld * H_PER_DEG + lm * 100 + lh;
	*lon = od * H_PER_DEG + om * 100 + oh;
	if (p[7] == 'S')
		*lat = -*lat;
	if (p[17] == 'W')
		*lon = -*lon;
	return 1;
}

/* table + YYYY + XXXX (base 91) + symbol + cs + T */
static int compressed(const uint8_t *p, unsigned n, int32_t *lat, int32_t *lon)
{
	int32_t y, x;

	if (n < 13u)
		return 0;
	if (!(p[0] == '/' || p[0] == '\\' || (p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'j')))
		return 0;
	y = base91(p + 1);
	x = base91(p + 5);
	if (y < 0 || x < 0)
		return 0;
	/* lat = 90 - y / 380926 degrees, lon = -180 + x / 190463 degrees */
	*lat = 90 * H_PER_DEG - (int32_t)(((int64_t)y * H_PER_DEG + 190463) / 380926);
	*lon = -180 * H_PER_DEG + (int32_t)(((int64_t)x * H_PER_DEG + 95231) / 190463);
	return 1;
}

/* Mic-E: latitude in the destination address, longitude in the information field. */
static int mice(const uint8_t *f, const uint8_t *p, unsigned n, int32_t *lat, int32_t *lon)
{
	int d[6], north = 0, offset = 0, west = 0, i;
	int lon_deg, lon_min, lon_hun;

	if (n < 8u)
		return 0;
	for (i = 0; i < 6; i++) {
		uint8_t c = (uint8_t)(f[i] >> 1);
		int high;

		if (c >= '0' && c <= '9') { d[i] = c - '0'; high = 0; }
		else if (c >= 'A' && c <= 'J') { d[i] = c - 'A'; high = 0; }
		else if (c >= 'P' && c <= 'Y') { d[i] = c - 'P'; high = 1; }
		else if (c == 'K' || c == 'L' || c == 'Z') { d[i] = 0; high = c == 'Z'; }
		else return 0;
		if (i == 3) north = high;
		if (i == 4) offset = high;
		if (i == 5) west = high;
	}
	lon_deg = p[0] - 28;
	if (offset)
		lon_deg += 100;
	if (lon_deg >= 180 && lon_deg <= 189)
		lon_deg -= 80;
	else if (lon_deg >= 190 && lon_deg <= 199)
		lon_deg -= 190;
	lon_min = p[1] - 28;
	if (lon_min >= 60)
		lon_min -= 60;
	lon_hun = p[2] - 28;
	if (lon_deg < 0 || lon_deg > 179 || lon_min < 0 || lon_min > 59 || lon_hun < 0 || lon_hun > 99)
		return 0;
	if (d[0] * 10 + d[1] > 90 || d[2] * 10 + d[3] > 59)
		return 0;
	*lat = (d[0] * 10 + d[1]) * H_PER_DEG + (d[2] * 10 + d[3]) * 100 + d[4] * 10 + d[5];
	*lon = lon_deg * H_PER_DEG + lon_min * 100 + lon_hun;
	if (!north)
		*lat = -*lat;
	if (west)
		*lon = -*lon;
	return 1;
}

int aprspos_position(const uint8_t *f, unsigned len, int32_t *lat, int32_t *lon)
{
	unsigned at = info_at(f, len), n;
	const uint8_t *info, *p;

	if (!at)
		return 0;
	info = f + at;
	n = len - at;
	p = info + 1;
	switch (info[0]) {
	case '!': case '=': case '/': case '@':
		if (info[0] == '/' || info[0] == '@') {
			if (n < 8u)
				return 0;
			p += 7;                    /* timestamp */
			n -= 7u;
		}
		n -= 1u;
		if (digit(*p) || *p == ' ')
			return plain(p, n, lat, lon);
		return compressed(p, n, lat, lon);
	case 0x60: case '\'': case 0x1C: case 0x1D:
		return mice(f, p, n - 1u, lat, lon);
	default:
		return 0;
	}
}

/* cos(2*i degrees) * 256, i = 0..45 (i == 0 uses 256). */
static const uint8_t COS256[46] = {
	255, 255, 255, 255, 254, 252, 250, 248, 246, 243, 241, 237, 234, 230, 226, 222,
	217, 212, 207, 202, 196, 190, 184, 178, 171, 165, 158, 150, 143, 136, 128, 120,
	112, 104, 96, 88, 79, 71, 62, 53, 44, 36, 27, 18, 9, 0
};

/* cos(mean latitude) * 1024, linear interpolation between 2-degree entries. */
static uint32_t cos_mid(int32_t lat1, int32_t lat2)
{
	int32_t mid = lat1 + lat2;
	uint32_t idx, frac, c0, c1;

	if (mid < 0)
		mid = -mid;
	idx = (uint32_t)mid / (4u * H_PER_DEG);
	if (idx >= 45u)
		return 0;
	frac = (uint32_t)mid - idx * 4u * H_PER_DEG;
	c0 = idx ? (uint32_t)COS256[idx] : 256u;
	c1 = (uint32_t)COS256[idx + 1u];
	return (c0 * 4u) - (uint32_t)(((c0 - c1) * 4u * frac) / (4u * H_PER_DEG));
}

static uint32_t isqrt64(uint64_t v)
{
	uint64_t r = 0, bit = (uint64_t)1 << 62;

	while (bit > v)
		bit >>= 2;
	while (bit) {
		if (v >= r + bit) {
			v -= r + bit;
			r = (r >> 1) + bit;
		} else
			r >>= 1;
		bit >>= 2;
	}
	return (uint32_t)r;
}

uint32_t aprspos_distance_m(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2)
{
	int32_t dy = lat2 - lat1, dx = lon2 - lon1;
	uint32_t c = cos_mid(lat1, lat2), ym, xm;

	if (dx < 0)
		dx = -dx;
	if (dx > 180 * H_PER_DEG)
		dx = 360 * H_PER_DEG - dx;     /* across the date line */
	if (dy < 0)
		dy = -dy;
	/* one hundredth of a minute is 1.852 m */
	ym = (uint32_t)(((uint64_t)dy * 1852u + 50u) / 100u);
	xm = (uint32_t)(((uint64_t)dx * 1852u * c + 51200u) / 102400u);
	return isqrt64((uint64_t)xm * xm + (uint64_t)ym * ym);
}

unsigned aprspos_bearing(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2)
{
	int32_t dy = lat2 - lat1, dx = lon2 - lon1, sx;
	uint32_t ax, ay;

	if (dx > 180 * H_PER_DEG)
		dx -= 360 * H_PER_DEG;
	else if (dx < -180 * H_PER_DEG)
		dx += 360 * H_PER_DEG;
	while (dx > 200000 || dx < -200000 || dy > 200000 || dy < -200000) {
		dx >>= 2;
		dy >>= 2;
	}
	sx = (dx * (int32_t)cos_mid(lat1, lat2)) >> 10;
	ax = (uint32_t)(sx < 0 ? -sx : sx);
	ay = (uint32_t)(dy < 0 ? -dy : dy);
	/* 29/12 = 2.4167 ~ tan(67.5 deg) = 2.4142 (0.02 deg error), pure 32-bit math */
	if (ay * 12u >= ax * 29u)
		return dy >= 0 ? 0u : 4u;
	if (ax * 12u >= ay * 29u)
		return sx >= 0 ? 2u : 6u;
	if (sx >= 0)
		return dy >= 0 ? 1u : 3u;
	return dy >= 0 ? 7u : 5u;
}

const char *aprspos_bearing_str(unsigned dir)
{
	static const char DIRS[8][3] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };

	return DIRS[dir & 7u];
}

static unsigned put_uint(char *out, uint32_t v)
{
	char t[10];
	unsigned n = 0, k = 0;

	do {
		t[n++] = (char)('0' + v % 10u);
		v /= 10u;
	} while (v);
	while (n)
		out[k++] = t[--n];
	return k;
}

unsigned aprspos_format_distance(uint32_t m, int units, char *out)
{
	unsigned n;
	uint32_t t;
	char s0, s1 = 0;

	if (units == APRSPOS_MI || units == APRSPOS_NM) {
		uint32_t lim = (units == APRSPOS_NM) ? 186u : 161u;

		if (m < lim) {
			n = put_uint(out, (m * 3281u + 500u) / 1000u);
			s0 = 'F'; s1 = 'T';
			goto done;
		}
		t = (units == APRSPOS_NM) ? ((m * 10u + 926u) / 1852u)
					   : ((m * 10u + 805u) / 1609u);
		s0 = (units == APRSPOS_NM) ? 'N' : 'M';
		s1 = (units == APRSPOS_NM) ? 'M' : 'I';
	} else if (m < 1000u) {
		n = put_uint(out, m);
		s0 = 'M';
		goto done;
	} else {
		t = (m + 50u) / 100u;
		s0 = 'K'; s1 = 'M';
	}
	n = put_uint(out, t / 10u);
	out[n++] = '.';
	out[n++] = (char)('0' + t % 10u);
done:
	out[n++] = s0;
	if (s1)
		out[n++] = s1;
	out[n] = 0;
	return n;
}

unsigned aprspos_dist_bearing(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2, int units, char *out)
{
	uint32_t m = aprspos_distance_m(lat1, lon1, lat2, lon2);
	unsigned n = aprspos_format_distance(m, units, out);

	if (m > 0u) {
		const char *d = aprspos_bearing_str(aprspos_bearing(lat1, lon1, lat2, lon2));

		out[n++] = ' ';
		out[n++] = d[0];
		if (d[1])
			out[n++] = d[1];
		out[n] = 0;
	}
	return n;
}

unsigned aprspos_line(const uint8_t *f, unsigned len, int own_known, int32_t own_lat, int32_t own_lon,
		      int units, char *out)
{
	unsigned n = aprspos_source(f, len, out);
	int32_t lat, lon;

	if (!n)
		return 0;
	if (own_known && aprspos_position(f, len, &lat, &lon)) {
		char db[16];
		unsigned dn = aprspos_dist_bearing(own_lat, own_lon, lat, lon, units, db);
		unsigned i;

		if (n + 1u < 20u) {
			if (n + 1u + dn > 20u) {
				/* Drop trailing " <DIR>" if call + distance + bearing exceeds 20 chars. */
				while (dn > 0u && db[dn - 1u] != ' ')
					dn--;
				if (dn > 0u)
					dn--;
			}
			out[n++] = ' ';
			for (i = 0; i < dn && n < 20u; i++)
				out[n++] = db[i];
			out[n] = 0;
		}
	}
	return n;
}

/* Text as the radio can show it: UTF-8 letters with an accent become the plain letter, the rest that is not ASCII goes (2.31). */
static unsigned readable(const uint8_t *p, unsigned n, char *out, unsigned cap)
{
	/* U+00C0 to U+00DF; U+00E0 to U+00FF are the same letters, small */
	static const char L1[33] = "AAAAAA CEEEEIIII NOOOOO OUUUUY  ";
	unsigned i, k = 0;

	for (i = 0; i < n && k + 1u < cap; i++) {
		uint8_t c = p[i];

		if (c == 0xC3u && i + 1u < n && (p[i + 1u] & 0xC0u) == 0x80u) {
			c = (uint8_t)L1[p[++i] & 0x1Fu];
			if (c == ' ')
				continue;
		}
		if (c >= 0x20u && c < 0x7Fu)
			out[k++] = (char)c;
	}
	if (cap)
		out[k] = 0;
	return k;
}

/* A packet an IGate brings from the internet is inside its own: "}SOURCE>DEST,PATH:data" (third-party, 2.31). Puts the real
 * source in from and moves *info / *n to the data. 0: not a well-formed one. */
static int third_party(const uint8_t **info, unsigned *n, char *from)
{
	const uint8_t *p = *info;
	unsigned k = 0, i;

	for (i = 1u; i < *n && p[i] != '>'; i++) {
		if (k >= 9u || p[i] <= 0x20u || p[i] >= 0x7Fu || p[i] == ':')
			return 0;
		from[k++] = upcase((char)p[i]);
	}
	from[k] = 0;
	while (i < *n && p[i] != ':')
		i++;
	if (!k || i >= *n)
		return 0;
	*info = p + i + 1u;
	*n -= i + 1u;
	return 1;
}

int aprspos_msg_parse(const uint8_t *f, unsigned len, char *from, char *to,
		      char *text, unsigned text_cap, char *msgno, unsigned msgno_cap)
{
	unsigned at = info_at(f, len), n, i, tlen, k;
	const uint8_t *info, *body;

	from[0] = to[0] = 0;
	if (text_cap)
		text[0] = 0;
	if (msgno_cap)
		msgno[0] = 0;
	if (!at || !aprspos_source(f, len, from))
		return 0;
	info = f + at;
	n = len - at;
	if (info[0] == '}' && !third_party(&info, &n, from))
		return 0;
	if (n < 12u || info[0] != ':' || info[10] != ':')
		return 0;
	/* Addressee: 9 characters, trailing spaces trimmed. */
	k = 9u;
	while (k > 0u && info[k] == ' ')
		k--;
	if (!k)
		return 0;
	for (i = 0; i < k; i++)
		to[i] = upcase((char)info[1u + i]);
	to[k] = 0;
	body = info + 11u;
	tlen = n - 11u;
	while (tlen > 0u && (body[tlen - 1u] == '\r' || body[tlen - 1u] == '\n'))
		tlen--;
	/* Check for ack / rej before looking for {msgno. */
	for (i = 0; i < tlen && body[i] != ' '; i++)
		;
	if (tlen >= 4u && tlen <= 11u && i == tlen) {      /* one short word: a text may start with these letters too */
		char c0 = upcase((char)body[0]), c1 = upcase((char)body[1]), c2 = upcase((char)body[2]);

		if ((c0 == 'A' && c1 == 'C' && c2 == 'K') || (c0 == 'R' && c1 == 'E' && c2 == 'J')) {
			/* its number, up to a reply-ack's '}' */
			for (k = 0; 3u + k < tlen && body[3u + k] != '}' && k + 1u < msgno_cap; k++)
				msgno[k] = (char)body[3u + k];
			if (msgno_cap)
				msgno[k] = 0;
			if (text_cap > 1u) {
				text[0] = c0;
				text[1] = 0;
			}
			return 2;
		}
	}
	/* Optional trailing {msgno (1..5 characters). */
	for (i = tlen; i > 0u; i--) {
		if (body[i - 1u] == '{') {
			unsigned mlen = tlen - i;

			if (mlen >= 1u && mlen <= 5u) {
				for (k = 0; k < mlen && k + 1u < msgno_cap; k++)
					msgno[k] = (char)body[i + k];
				if (msgno_cap)
					msgno[k] = 0;
				tlen = i - 1u;
			}
			break;
		}
	}
	(void)readable(body, tlen, text, text_cap);
	return 1;
}

int aprspos_call_match(const char *addressee, const char *own_call)
{
	unsigned i = 0;

	if (!addressee || !own_call || !addressee[0] || !own_call[0])
		return 0;
	while (addressee[i] && own_call[i]) {
		if (upcase(addressee[i]) != upcase(own_call[i]))
			return 0;
		i++;
	}
	if (!addressee[i] && !own_call[i])
		return 1;
	/* Addressee without SSID matches own callsign with SSID (e.g. N0CALL matches N0CALL-9). */
	if (!addressee[i] && own_call[i] == '-')
		return 1;
	return 0;
}

static unsigned put_msg_hdr(const char *to, uint8_t *out, unsigned max)
{
	unsigned i = 0;

	if (!to || !to[0] || max < 11u)
		return 0;
	out[0] = ':';
	for (i = 0; i < 9u; i++) {
		if (to[i])
			out[1u + i] = (uint8_t)upcase(to[i]);
		else
			break;
	}
	while (i < 9u)
		out[1u + i++] = ' ';
	out[10] = ':';
	return 11u;
}

unsigned aprspos_build_msg_info(const char *to, const char *text, uint8_t *out, unsigned max)
{
	unsigned n = put_msg_hdr(to, out, max), i = 0;

	if (!n || !text)
		return 0;
	while (text[i] && n < max)
		out[n++] = (uint8_t)text[i++];
	return n;
}

unsigned aprspos_build_ack_info(const char *to, const char *msgno, uint8_t *out, unsigned max)
{
	unsigned n = put_msg_hdr(to, out, max), i = 0;

	if (!n || !msgno || !msgno[0] || n + 4u > max)
		return 0;
	out[n++] = 'a';
	out[n++] = 'c';
	out[n++] = 'k';
	while (msgno[i] && i < 5u && n < max)
		out[n++] = (uint8_t)msgno[i++];
	return n;
}

static int put_ax25_addr(uint8_t *out, const char *s, int last, int cmd)
{
	unsigned i = 0, ssid = 0;

	while (i < 6u && s[i] && s[i] != '-' && s[i] != ',') {
		out[i] = (uint8_t)(upcase(s[i]) << 1);
		i++;
	}
	if (!i)
		return 0;
	while (i < 6u)
		out[i++] = (uint8_t)(' ' << 1);
	while (*s && *s != '-' && *s != ',')
		s++;
	if (*s == '-') {
		s++;
		while (*s >= '0' && *s <= '9') {
			ssid = ssid * 10u + (unsigned)(*s - '0');
			s++;
		}
		if (ssid > 15u)
			return 0;
	}
	out[6] = (uint8_t)(0x60u | (cmd ? 0x80u : 0u) | (ssid << 1) | (last ? 1u : 0u));
	return 1;
}

unsigned aprspos_build_ui(uint8_t *out, unsigned max, const char *dst, const char *src, const char *path,
			  const uint8_t *info, unsigned info_len)
{
	unsigned n = 14u, i;
	uint16_t fcs;
	int no_path = !path || !path[0];

	if (max < 18u + info_len)
		return 0;
	if (!put_ax25_addr(out, dst, 0, 1))
		return 0;
	if (!put_ax25_addr(out + 7, src, no_path, 0))
		return 0;
	while (!no_path) {
		const char *next = path;

		while (*next && *next != ',')
			next++;
		if (n + 11u + info_len > max || n >= 70u)
			return 0;
		if (!put_ax25_addr(out + n, path, !*next, 0))
			return 0;
		n += 7u;
		path = *next ? next + 1 : next;
		no_path = !*path;
	}
	out[n++] = 0x03u;
	out[n++] = 0xF0u;
	for (i = 0; i < info_len; i++)
		out[n++] = info[i];
	fcs = kiss_fcs(out, n);
	out[n++] = (uint8_t)fcs;
	out[n++] = (uint8_t)(fcs >> 8);
	return n;
}

/* Where the free text of a position or status report starts in the frame, 0 if it has none. */
static unsigned comment_at(const uint8_t *f, unsigned len)
{
	unsigned at = info_at(f, len), p;

	if (!at)
		return 0;
	p = at + 1u;
	switch (f[at]) {
	case '>':
		return p;
	case 0x60: case '\'': case 0x1C: case 0x1D:
		p = at + 9u;
		return p <= len ? p : 0;
	case ';':
		p += 9u + 1u + 7u;
		break;
	case '/': case '@':
		p += 7u;
		break;
	case '!': case '=':
		break;
	default:
		return 0;
	}
	if (p >= len)
		return 0;
	p += digit(f[p]) || f[p] == ' ' ? 19u : 13u;
	return p <= len ? p : 0;
}

/* A report about the station itself or an object (position, status), not a message, an ack or telemetry (2.33). */
int aprspos_report(const uint8_t *f, unsigned len)
{
	return comment_at(f, len) != 0u;
}

/* The text that goes with a position, status or object report (2.31), without course, speed, altitude and telemetry. */
unsigned aprspos_comment(const uint8_t *f, unsigned len, char *out, unsigned cap)
{
	unsigned at = info_at(f, len), p = comment_at(f, len), i;

	if (cap)
		out[0] = 0;
	if (!p)
		return 0;
	if (f[at] == 0x60u || f[at] == '\'' || f[at] == 0x1Cu || f[at] == 0x1Du) {
		if (p < len && (f[p] == ' ' || f[p] == '>' || f[p] == ']' || f[p] == '`' || f[p] == '\''))
			p++;                       /* the kind of radio */
		if (p + 4u <= len && f[p + 3u] == '}')
			p += 4u;                   /* altitude */
	} else if (f[at] != '>') {
		if (p + 7u <= len && f[p + 3u] == '/' && digits(f + p, 3) >= 0 && digits(f + p + 4u, 3) >= 0)
			p += 7u;
		if (p < len && f[p] == '/' && p + 9u <= len && f[p + 1u] == 'A' && f[p + 2u] == '=')
			p += 9u;
	}
	while (p < len && (f[p] == ' ' || f[p] == '/'))
		p++;
	for (i = p; i < len && f[i] != '|' && f[i] != '\r' && f[i] != '\n'; i++)
		;
	if (f[at] == ';' && cap > 12u) {           /* an object: its name, then its text (2.32) */
		unsigned k = readable(f + at + 1u, 9u, out, 10u);

		while (k && out[k - 1u] == ' ')
			k--;
		out[k++] = ':';
		out[k++] = ' ';
		return k + readable(f + p, i - p, out + k, cap - k);
	}
	return readable(f + p, i - p, out, cap);
}

/* Another text in a position frame (no FCS). Returns the new length, 0 if it cannot be done. */
unsigned aprspos_set_comment(uint8_t *f, unsigned len, unsigned max, const char *text)
{
	unsigned at = info_at(f, len), p = comment_at(f, len);

	if (!p || f[at] == '>' || f[at] == ';')
		return 0;
	if (text[0] && f[at] != '!' && f[at] != '=' && f[at] != '/' && f[at] != '@' && p < max)
		f[p++] = ' ';                      /* Mic-E: the first character would be the kind of radio */
	while (*text && p < max)
		f[p++] = (uint8_t)*text++;
	return p;
}

/* A callsign to send with: letters and digits, both, up to 6, and an SSID of 1 to 15 or none. */
int aprspos_call_ok(const char *s)
{
	unsigned n = 0, let = 0, dig = 0, ssid = 0, k = 0;

	for (; *s && *s != '-'; s++, n++) {
		if (digit((uint8_t)*s))
			dig = 1;
		else if (*s >= 'A' && *s <= 'Z')
			let = 1;
		else
			return 0;
	}
	if (n < 3u || n > 6u || !let || !dig)
		return 0;
	if (!*s)
		return 1;
	for (s++; digit((uint8_t)*s) && k < 3u; s++, k++)
		ssid = ssid * 10u + (unsigned)(*s - '0');
	return !*s && k && k < 3u && ssid <= 15u;
}

/* Another source callsign in a frame. */
int aprspos_set_source(uint8_t *f, unsigned len, const char *call)
{
	if (len < 16u || !aprspos_call_ok(call))
		return 0;
	return put_ax25_addr(f + 7, call, f[13] & 1u, f[13] & 0x80u);
}

/* The packet inside an IGate's third-party packet, "}SOURCE>DEST,PATH:data", as a frame of its own without FCS and path
 * (2.32), so that everything here reads it as if heard direct. Returns its length, 0 if f is not one. */
unsigned aprspos_inner(const uint8_t *f, unsigned len, uint8_t *out, unsigned max)
{
	unsigned at = info_at(f, len), n, i, k;
	const uint8_t *info, *p;
	char src[10], dst[10];

	if (!at || f[at] != '}')
		return 0;
	info = p = f + at;
	n = len - at;
	if (!third_party(&info, &n, src) || !n || n + 16u > max)
		return 0;
	for (i = 1u; p[i] != '>'; i++)
		;
	for (i++, k = 0; p[i] != ',' && p[i] != ':' && k < 9u; i++)
		dst[k++] = (char)p[i];
	dst[k] = 0;
	for (i = 0; src[i] && src[i] != '-'; i++)
		;
	if (i > 6u || (src[i] && !digit((uint8_t)src[i + 1u])))
		return 0;                          /* a name of the internet, not a callsign */
	if (!put_ax25_addr(out, dst, 0, 1) || !put_ax25_addr(out + 7, src, 1, 0))
		return 0;
	out[14] = 0x03u;
	out[15] = 0xF0u;
	for (i = 0; i < n; i++)
		out[16u + i] = info[i];
	return 16u + n;
}

/* The data of a packet as it is, what can be shown of it. */
unsigned aprspos_raw(const uint8_t *f, unsigned len, char *out, unsigned cap)
{
	unsigned at = info_at(f, len);

	if (cap)
		out[0] = 0;
	return at ? readable(f + at, len - at, out, cap) : 0u;
}

static char *two(char *o, uint32_t v)
{
	*o++ = (char)('0' + v / 10u % 10u);
	*o++ = (char)('0' + v % 10u);
	return o;
}

static char *degrees(char *o, int32_t v, char plus, char minus)
{
	uint32_t a = (uint32_t)(v < 0 ? -v : v), m = a % (uint32_t)H_PER_DEG;

	o += put_uint(o, a / (uint32_t)H_PER_DEG);
	*o++ = ' ';
	o = two(o, m / 100u);
	*o++ = '.';
	o = two(o, m % 100u);
	*o++ = v < 0 ? minus : plus;
	return o;
}

/* "26 08.96S 49 48.74W", at most 20 characters and the 0. */
void aprspos_coords(int32_t lat, int32_t lon, char *out)
{
	out = degrees(out, lat, 'N', 'S');
	*out++ = ' ';
	*degrees(out, lon, 'E', 'W') = 0;
}

static uint8_t *pos_part(uint8_t *o, int32_t v, unsigned digits, char plus, char minus)
{
	uint32_t a = (uint32_t)(v < 0 ? -v : v), d = a / 6000u, m = a % 6000u;

	if (digits == 3u)
		*o++ = (uint8_t)('0' + d / 100u);
	*o++ = (uint8_t)('0' + d / 10u % 10u);
	*o++ = (uint8_t)('0' + d % 10u);
	*o++ = (uint8_t)('0' + m / 1000u);
	*o++ = (uint8_t)('0' + m / 100u % 10u);
	*o++ = '.';
	*o++ = (uint8_t)('0' + m / 10u % 10u);
	*o++ = (uint8_t)('0' + m % 10u);
	*o++ = (uint8_t)(v < 0 ? minus : plus);
	return o;
}

unsigned aprspos_build_pos(int32_t lat, int32_t lon, char icon, const char *text, uint8_t *out, unsigned max)
{
	uint8_t *o = out;
	unsigned n;

	if (max < 20u)
		return 0;
	*o++ = '=';
	o = pos_part(o, lat, 2, 'N', 'S');
	*o++ = '/';
	o = pos_part(o, lon, 3, 'E', 'W');
	*o++ = (uint8_t)icon;
	for (n = (unsigned)(o - out); *text; n++) {
		if (n >= max)
			return 0;
		*o++ = (uint8_t)*text++;
	}
	return n;
}

void aprspos_to_grid(int32_t lat, int32_t lon, char *out)
{
	uint32_t y = (uint32_t)(lat + 90 * 6000), x = (uint32_t)(lon + 180 * 6000);

	if (y >= 180u * 6000u)                     /* the pole and the date line belong to the last square */
		y = 180u * 6000u - 1u;
	if (x >= 360u * 6000u)
		x = 360u * 6000u - 1u;
	out[0] = (char)('A' + x / 120000u);
	out[1] = (char)('A' + y / 60000u);
	out[2] = (char)('0' + x / 12000u % 10u);
	out[3] = (char)('0' + y / 6000u % 10u);
	out[4] = (char)('A' + x % 12000u / 500u);
	out[5] = (char)('A' + y % 6000u / 250u);
	out[6] = 0;
}

int aprspos_from_grid(const char *g, int32_t *lat, int32_t *lon)
{
	unsigned n, x, y;

	for (n = 0; g[n]; n++) {
		char c = upcase(g[n]);

		if (n >= 8u || (n < 2u ? c < 'A' || c > 'R' : n < 4u || n > 5u ? c < '0' || c > '9' : c < 'A' || c > 'X'))
			return 0;
	}
	if (n != 6u && n != 8u)
		return 0;
	x = (unsigned)(upcase(g[0]) - 'A') * 120000u + (unsigned)(g[2] - '0') * 12000u + (unsigned)(upcase(g[4]) - 'A') * 500u;
	y = (unsigned)(upcase(g[1]) - 'A') * 60000u + (unsigned)(g[3] - '0') * 6000u + (unsigned)(upcase(g[5]) - 'A') * 250u;
	x += n == 8u ? (unsigned)(g[6] - '0') * 50u + 25u : 250u;
	y += n == 8u ? (unsigned)(g[7] - '0') * 25u + 12u : 125u;
	*lon = (int32_t)x - 180 * 6000;
	*lat = (int32_t)y - 90 * 6000;
	return 1;
}
