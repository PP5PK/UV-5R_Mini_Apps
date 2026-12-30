# APRS NG

APRS on the radio alone, for the Baofeng UV-5R Mini with [Open UV-5R Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini)
**1.0.29 or newer**. By PP5PK.

Version 0.7 receives and transmits, in the app or as a mode of the main screen: a list of the stations heard, with distance, direction, speed and text; messages, with ACKs and
repeats; your own beacon; and alerts. It decodes the receiver's own audio, inside the radio, so there is no wire to solder.

**It transmits by itself while it is open or the mode is on:** an ACK for each message to you and, only if you turn it on, a beacon every 10 to 60 minutes.
Without a callsign in the setup it never transmits. The radio's own TX LOCK and band limits apply.

**Turn BLUETOOTH off in the radio's menu.** The system's Bluetooth link takes audio samples away, and few packets are left.
The app stops the link while it is open, but not when a phone or PC is connected: then the screen says `TURN BLUETOOTH OFF`.

The speaker is silent while the app is open.

## Keys

| Key | Beacons and messages | A station | Setup |
| --- | --- | --- | --- |
| UP / DOWN | pick one | the next one | pick a row |
| MENU | open it | | change the row |
| `*` | beacons or messages | | next page |
| 1 | send my beacon now | | row 1 |
| 2 | write to the one that is marked | the same | row 2 |
| 3 | write to another callsign or service | | row 3 |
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
| | 4 SYMBOL | WALKING, CAR, HOUSE, BIKE, CAMPING or BOAT |
| | 5 TEXT | goes with your beacon, up to 43 characters |
| | 6 BEACON | KEY 1: only by hand; or by itself every 10, 15, 30 or 60 minutes |
| | 7 PATH | NONE, WIDE1-1, or WIDE1+2: WIDE1-1,WIDE2-1 |
| | 8 REPLIES | the six quick replies, up to 17 characters each. Left empty, the first text comes back |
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
| | 3 MSG RETRY | how many times a message goes again without an ACK: 0 to 5, 3 at first |
| | 4 TX DELAY | 200 to 600 ms of flags before the packet, 300 at first |
| | 5 TX POWER | HIGH or LOW, whatever the main screen has |
| | 6 LEVEL, COUNTERS | how well it receives |

In the call list, `PP5ABC` is only that station without an SSID and `PP5ABC*` all that begin so; key 2 changes between the two. What is
not a whole callsign, such as `PY5`, gets its `*` by itself. An exact callsign wins over one with `*`.

## On the main screen

In the radio's menu, MODULATION has APRS NG after FM, AM and USB. With it on, that side receives APRS without the app being open:

- the bottom line says for 8 seconds which station was heard, by the alert rules of the setup, or `MSG FROM PY5ABC-9`
- a message also turns the screen on, blinks the green LED and leaves an envelope in the top bar. Open the app to read it
- ACKs, repeats and beacons go on, but only if the side is on the frequency of the setup; else it says `RX ONLY, NOT 145.570`

The loudspeaker is off while the mode is on, for voices and key beeps too, and dual watch waits. The mode pauses while an app is open, the
radio scans or you transmit, and starts again by itself. For a new message it restarts once, a few seconds later, to save it.
Set MODULATION back to FM to end it.

## Sending

MENU on a message received opens the quick replies: 1 to 6 sends one, MENU writes another text. What you send is in the same list:

| State | What it means |
| --- | --- |
| WAIT | not sent yet: the channel is busy or a key was pressed just now |
| SENT | sent, and no ACK yet |
| ACKED | the other station has it |
| NOACK | nobody answered, or the radio refused to transmit. MENU, MENU sends it again |
| REJ | the other station refused it |

Without an ACK it goes again after 30 seconds, then every 60. It transmits on the frequency of the setup, not on that of the main
screen, and only when there is no packet and no signal on it; a signal that never ends counts as noise after a while. While it
sends, about a second, it neither receives nor reads the keys. The screen says why when the radio refuses.

## Alerts and messages

An alert turns the screen on and blinks the green LED three times. Messages for you always give one, also from a station with NEVER.
It waits while you type. Closed with a key, a message is READ; when its time runs out it stays NEW.

Closed, the app receives nothing and sends nothing, unless its mode is on; a message without its ACK goes on when you open it again.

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
| `ng_send.c` | positions and messages to frames and tones |
| `tests/` | run on a PC: packets, alerts, the whole receiver, what is sent, the screens and keys, and the version numbers |

The license is not decided yet.
