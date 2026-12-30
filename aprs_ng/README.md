# APRS NG

APRS on the radio alone, for the Baofeng UV-5R Mini with [Open UV-5R Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini)
**1.0.29 or newer**. By PP5PK.

Version 0.5 receives: a list of the stations heard, with distance, direction, speed and text, a list of the messages for you, and
alerts for both. It does not transmit yet, so nobody gets an ACK from it. It decodes the receiver's own audio, inside the radio, so
there is no wire to solder.

**Turn BLUETOOTH off in the radio's menu.** The system's Bluetooth link takes audio samples away, and few packets are left.
The app stops the link while it is open, but not when a phone or PC is connected: then the screen says `TURN BLUETOOTH OFF`.

The speaker is silent while the app is open.

## Keys

| Key | Beacons and messages | A station | Setup |
| --- | --- | --- | --- |
| UP / DOWN | pick one | the next one | pick a row |
| MENU | open it | | change the row |
| `*` | beacons or messages | | next page |
| 4 | beacons: the station's alert, NORMAL, ALWAYS or NEVER | the same | row 4 |
| 0 | setup | | |
| 7 | level and counters | | row 7 |
| A/B | help | | |
| EXIT | close the app: it says so for 3 seconds, EXIT again closes at once, another key goes back | back | back |

On the level screen 1 to 4 choose the RX MODE and `*` clears the counters. While typing letters, `#` changes between letters and
numbers and `*` deletes.

## Setup

| Page | Row | What it is |
| --- | --- | --- |
| STATION | 1 CALL | your callsign with its SSID. Only messages to exactly this one are for you |
| | 2 POSITION | in decimal degrees, as map apps show it: two digits or three, then up to four decimals. UP / DOWN change the side of the world. Distances need it |
| | 3 LOCATOR | or the position as a grid locator of 6 or 8 characters: the middle of its square |
| ALERTS | 1 BEACONS | which beacons give an alert: ALL, NEW, MOVED (new ones too) or OFF |
| | 2 NEW AFTER | a station is new when it was not heard for this long: 1 to 99 hours, 12 at first |
| | 3 MOVED BY | how far a station must be from where it was at its last alert: 0.1 to 99.9 km, 0.5 at first |
| | 4 OWN BEACON | an alert when a digipeater repeats your own beacon |
| | 5 CALL LIST | up to 20 callsigns that ALWAYS or NEVER give an alert, whatever row 1 says |
| | 6 BEACON VIEW | FULL: the whole screen; LINE: the last line of the lists |
| | 7 BEACON TIME | 3, 5 or 10 seconds |
| | 8 MSG TIME | 10 or 30 seconds, or HOLD: until a key |
| RADIO | 1 RX MODE | see below |
| | 2 FREQ | 130 to 174 MHz, six digits. 145.570 at first |
| | 3 LEVEL, COUNTERS | how well it receives |

In the call list, `PP5ABC` is only that station without an SSID and `PP5ABC*` all that begin so; key 2 changes between the two. What is
not a whole callsign, such as `PY5`, gets its `*` by itself. An exact callsign wins over one with `*`.

## Alerts and messages

An alert turns the screen on and blinks the green LED three times. Messages for you always give one, also from a station with NEVER.
It waits while you type. Closed with a key, a message is READ; when its time runs out it stays NEW.

The app does not go on in the background: closed, it receives nothing.

The last 16 messages are kept with the radio off. The stations are kept only while it is on: after that all are new again. A message
repeated by its sender within the hour is not listed twice.

## RX MODE

| Mode | The radio's audio filters | Mends damaged packets |
| --- | --- | --- |
| STD | on | no |
| STD+ | on | yes |
| FLAT | off | no |
| FLAT+ | off | yes |

The level screen counts for each mode the transmissions heard, those decoded, the percentage, and those that needed mending. LOST is
the part of the audio that did not reach the decoder in time; over 3 % the station list says so. AUDIO is how strong the audio
inside the radio is now: a few hundred, also with no station on. Near 0 it is not getting there, and the list says `NO AUDIO INSIDE`.
BAD counts the frames that arrived damaged.

## Files and tests

| File | What it does |
| --- | --- |
| `aprs_ng.c` | the app: capture, screens, keys, settings |
| `afsk_rx.c` | the tones to bits |
| `ng_hdlc.c` | the bits to frames |
| `ng_packet.c` | the frames to stations, positions, texts and messages |
| `ng_alert.c` | which beacons give an alert |
| `tests/` | run on a PC: packets, alerts, the whole receiver, the screens and keys, and the version numbers |

The license is not decided yet.
