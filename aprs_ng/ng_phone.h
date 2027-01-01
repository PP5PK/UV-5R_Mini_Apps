/* The position that the APRS NG app on a phone announces over Bluetooth LE, for whoever listens: no pairing and no connection.
 * In the announcement's manufacturer data, numbers with their low byte first:
 *
 *   FF FF        company 0xFFFF: none
 *   4E 47 01     "NG", version 1
 *   age          of the position, in 4 s; 255: older than 17 min, or none yet
 *   lat, lon     4 bytes each: 1/100000 degree, north and east positive
 *   callsign     whose position it is, 3 to 6 characters without the SSID
 *
 * and, since 1.1 of that app, in manufacturer data of its own in the same announcement, before or after that:
 *
 *   FE FF        company 0xFFFE: none
 *   time         4 bytes: seconds since 1970 on the phone's clock, in its time zone */
#ifndef NG_PHONE_H
#define NG_PHONE_H

#include <stdint.h>

enum { PH_NONE, PH_POSITION, PH_OLD, PH_OTHER };     /* PH_OTHER: for another callsign */

/* d: an announcement's n bytes. mine: my callsign, whatever its SSID. lat, lon: 1/100 minutes, only with PH_POSITION. time: 0 if it is not
 * there, or not from my phone. */
int ph_heard(const uint8_t *d, unsigned n, const char *mine, int32_t *lat, int32_t *lon, uint32_t *time);

#endif
