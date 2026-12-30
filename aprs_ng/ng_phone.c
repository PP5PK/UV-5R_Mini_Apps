#include "ng_phone.h"

#define HEAD 5u
#define CALL (HEAD + 9u)
#define AGE_MAX 45u                      /* 3 minutes */

static int32_t number(const uint8_t *p)
{
	return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static int32_t minutes(int32_t v)        /* 1/100000 degree to 1/100 minute */
{
	return v < 0 ? -((-v * 3 + 25) / 50) : (v * 3 + 25) / 50;
}

static int is_mine(const uint8_t *call, unsigned n, const char *mine)
{
	unsigned i = 0;

	while (i < n && mine[i] && mine[i] != '-' && mine[i] == (char)call[i])
		i++;
	return i >= 3u && i == n && (!mine[i] || mine[i] == '-');
}

int ph_heard(const uint8_t *d, unsigned n, const char *mine, int32_t *lat, int32_t *lon)
{
	static const uint8_t WHO[HEAD] = { 0xFF, 0xFF, 'N', 'G', 1 };

	for (unsigned at = 0; at + 1u < n && d[at] && at + 1u + d[at] <= n; at += 1u + d[at]) {
		const uint8_t *p = d + at + 2u;
		unsigned len = d[at] - 1u, k = 0;
		int32_t a, b;

		if (d[at + 1u] != 0xFFu || len < CALL + 3u || len > CALL + 6u)
			continue;
		while (k < HEAD && p[k] == WHO[k])
			k++;
		if (k < HEAD)
			continue;
		if (!is_mine(p + CALL, len - CALL, mine))
			return PH_OTHER;
		a = number(p + HEAD + 1u);
		b = number(p + HEAD + 5u);
		if (p[HEAD] > AGE_MAX || a < -9000000 || a > 9000000 || b < -18000000 || b > 18000000 || (!a && !b))
			return PH_OLD;
		*lat = minutes(a);
		*lon = minutes(b);
		return PH_POSITION;
	}
	return PH_NONE;
}
