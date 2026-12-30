/* gcc -Wall -Wextra -o /tmp/at -I.. alert_test.c ../ng_alert.c && /tmp/at */
#include <stdio.h>
#include "ng_alert.h"
static int bad, done;
static void is(const char *w, unsigned got, unsigned want) { done++; if (got != want) { bad++; printf("WRONG %s: %u, not %u\n", w, got, want); } }
int main(void)
{
	const CallItem L[] = { { "PY5ABC-9", AL_ALWAYS }, { "PP5DEF", AL_ALWAYS }, { "PY5GHI*", AL_NEVER }, { "PY5GHI-1", AL_ALWAYS }, { "PY5*", AL_ALWAYS }, { "", AL_NEVER } };
	is("exact", al_listed(L, 6, "PY5ABC-9"), AL_ALWAYS); is("other SSID", al_listed(L, 4, "PP5DEF-7"), AL_NORMAL); is("star", al_listed(L, 6, "PY5GHI-9"), AL_NEVER);
	is("exact beats star", al_listed(L, 6, "PY5GHI-1"), AL_ALWAYS); is("bare under star", al_listed(L, 6, "PY5GHI"), AL_NEVER); is("shorter star", al_listed(L, 6, "PY5ZZ"), AL_ALWAYS); is("nobody", al_listed(L, 6, "PU5X"), AL_NORMAL); is("empty", al_listed(L, 0, "PU5X"), AL_NORMAL);
	is("all", al_decide(AL_ALL, 0, 0, 0, 0), AL_BEACON); is("all moved", al_decide(AL_ALL, 0, 0, 1, 0), AL_HAS_MOVED); is("new", al_decide(AL_NEW, 0, 1, 1, 0), AL_IS_NEW); is("not new", al_decide(AL_NEW, 0, 0, 1, 0), AL_QUIET);
	is("moved", al_decide(AL_MOVED, 0, 0, 1, 0), AL_HAS_MOVED); is("moved: new", al_decide(AL_MOVED, 0, 1, 0, 0), AL_IS_NEW); is("still", al_decide(AL_MOVED, 0, 0, 0, 0), AL_QUIET); is("off", al_decide(AL_OFF, 0, 1, 1, 0), AL_QUIET);
	is("always with off", al_decide(AL_OFF, AL_ALWAYS, 0, 0, 0), AL_BEACON); is("never with all", al_decide(AL_ALL, AL_NEVER, 1, 1, 0), AL_QUIET); is("again", al_decide(AL_ALL, AL_ALWAYS, 0, 0, 1), AL_QUIET);
	const char *yes[] = { "PP5PK", "PP5PK-7", "PP5PK-15", "K1A" }, *no[] = { "", "PP", "PPPPP", "12345", "PP5", "PP5PK-", "PP5PK-16", "PP5PK-0", "PP5PK-07", "PP5PKXX", "PP5 K", "PP5PK-1A" };
	for (unsigned i = 0; i < 4; i++) is(yes[i], (unsigned)al_is_call(yes[i]), 1);
	for (unsigned i = 0; i < 12; i++) is(no[i], (unsigned)al_is_call(no[i]), 0);
	printf("%d checks, %d wrong\n", done, bad); return bad != 0;
}
