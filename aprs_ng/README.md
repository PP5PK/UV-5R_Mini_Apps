# APRS NG

APRS on the radio alone, for the Baofeng UV-5R Mini with [Open UV-5R Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini)
**1.0.29 or newer**. By PP5PK.

Version 0.4 receives: a list of the stations heard, with distance, direction, speed and text. It does not transmit yet. It decodes
the receiver's own audio, inside the radio, so there is no wire to solder.

**Turn BLUETOOTH off in the radio's menu.** The system's Bluetooth link takes audio samples away, and few packets are left.
The app stops the link while it is open, but not when a phone or PC is connected: then the screen says `TURN BLUETOOTH OFF`.

The speaker is silent while the app is open.

## Keys

| Key | Station list | Level |
| --- | --- | --- |
| UP / DOWN | pick a station | |
| MENU | open it | |
| 0 | setup | |
| 7 | level and counters | |
| 1 to 4 | | choose the RX MODE |
| `*` | | clear the counters |
| A/B | help | |
| EXIT | close the app | back |

## Setup

| Row | What it is |
| --- | --- |
| 1 RX MODE | see below |
| 2 FREQ | 130 to 174 MHz, six digits. 145.570 at first |
| 3 MY POSITION | in decimal degrees, as map apps show it: two digits or three, then up to four decimals. UP / DOWN change the side of the world. Distances need it |
| 4 LEVEL, COUNTERS | how well it receives |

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
| `ng_packet.c` | the frames to stations, positions and texts |
| `tests/` | run on a PC: packets, the whole receiver, and the version numbers |

The license is not decided yet.
