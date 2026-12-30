#include "ng_alert.h"

unsigned al_listed(const CallItem *list, unsigned n, const char *call)
{
	unsigned best = 0, what = AL_NORMAL;

	for (unsigned i = 0; i < n; i++) {
		const char *c = list[i].call;
		unsigned k = 0;

		while (c[k] && c[k] == call[k])
			k++;
		if (!c[k] && !call[k] && k)
			return list[i].what;
		if (c[k] == '*' && !c[k + 1u] && k >= best) {
			best = k;
			what = list[i].what;
		}
	}
	return what;
}

unsigned al_decide(unsigned rule, unsigned listed, int fresh, int moved, int again)
{
	int yes = rule == AL_ALL || (rule == AL_NEW && fresh) || (rule == AL_MOVED && (fresh || moved));

	if (listed != AL_NORMAL)
		yes = listed == AL_ALWAYS;
	if (!yes || again)
		return AL_QUIET;
	return fresh ? AL_IS_NEW : moved ? AL_HAS_MOVED : AL_BEACON;
}

int al_is_call(const char *c)
{
	unsigned n = 0, digits = 0, ssid = 0;

	for (; c[n] && c[n] != '-'; n++) {
		if (c[n] >= '0' && c[n] <= '9')
			digits++;
		else if (c[n] < 'A' || c[n] > 'Z')
			return 0;
	}
	if (n < 3u || n > 6u || !digits || c[n - 1u] < 'A')
		return 0;
	if (!c[n])
		return 1;
	c += n + 1u;
	for (n = 0; c[n]; n++) {
		if (c[n] < '0' || c[n] > '9' || n > 1u)
			return 0;
		ssid = ssid * 10u + (unsigned)(c[n] - '0');
	}
	return n && c[0] != '0' && ssid <= 15u;
}
