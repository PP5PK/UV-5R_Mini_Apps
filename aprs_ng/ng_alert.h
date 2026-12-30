/* Which beacons are worth telling about: the general rule, and the list of callsigns that overrides it. */
#ifndef NG_ALERT_H
#define NG_ALERT_H

#include <stdint.h>
#include "ng_packet.h"

enum { AL_ALL, AL_NEW, AL_MOVED, AL_OFF, AL_RULES };              /* BEACON ALERT */
enum { AL_NORMAL, AL_ALWAYS, AL_NEVER };                         /* what the list says of a callsign */
enum { AL_QUIET, AL_IS_NEW, AL_HAS_MOVED, AL_BEACON };           /* al_decide: no alert, or what to call it */

typedef struct {
	char    call[PK_CALL];               /* PY5GHI* is for all that begin so */
	uint8_t what;                        /* AL_ALWAYS or AL_NEVER */
} CallItem;

/* An exact callsign wins over a *, a longer * over a shorter one. */
unsigned al_listed(const CallItem *list, unsigned n, const char *call);
/* fresh: not heard for NEW AFTER. moved: MOVED BY or more from where it was at its last alert. again: the same packet once
 * more, by another way. */
unsigned al_decide(unsigned rule, unsigned listed, int fresh, int moved, int again);

/* A whole callsign, which ends in a letter, with an SSID of 1 to 15 or none */
int al_is_call(const char *call);

#endif
