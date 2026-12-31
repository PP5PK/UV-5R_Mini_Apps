# APRS NG

APRS on the radio alone, for the Baofeng UV-5R Mini with [Open UV-5R Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini)
**1.0.29 or newer**. By PP5PK.

Version 1.5. It decodes the receiver's own audio, inside the radio, so there is no wire to solder, and works in the app or as a mode of the main
screen:

- the stations heard, with distance, direction, speed, altitude, text, and the digipeater or IGate that they came through
- messages, with ACKs, repeats and quick replies, and bulletins
- your own beacon, by hand or by itself, with any APRS symbol and path
- alerts for messages and, by rules that you choose, for beacons
- your position typed, as a grid locator, or from an Android phone
- distances in km or miles, and help for each screen with A/B

**It transmits by itself while it is open or the mode is on:** an ACK for each message to you, a message of yours again until its ACK comes and,
only if you turn it on, a beacon every 1 to 180 minutes. Without a callsign in the setup it never transmits. The radio's own TX LOCK and band
limits apply. Its packets have `APZNG` as their destination, one of those for programs that are not registered yet.

**Keep BLUETOOTH off in the radio's menu.** The system's Bluetooth takes audio samples away, and beacons and messages are lost. When it is
on, the app says so as it opens: key 1 turns it off in the menu, key 2 leaves it on. The app stops the link while it is open, but not when a
phone or PC is connected, and not as a mode of the main screen.

The speaker is silent while the app is open, but for the beep of new messages if you turn it on.

## First steps

1. Install it from the Apps page, as the [README of the repository](../README.md#install) says.
2. Press 0 and set CALL, then POSITION or LOCATOR. MENU is OK everywhere.
3. On the page RADIO, reached with `*`, set FREQ to the APRS frequency of your region. It is 145.570 MHz at first.
4. EXIT goes back to the list. Key 1 sends a beacon, and A/B explains the screen that is on.

## Keys

In both lists the one that is marked is at the top in large letters, and under the line are those that follow it. The title has its place, such as 2/5.
The color of a message says how it stands, and so do
the words: see [Sending](#sending).

| Key | Beacons and messages | A station | Setup |
| --- | --- | --- | --- |
| UP / DOWN | pick one | the next one | pick a row |
| MENU | open it | | change the row |
| `*` | beacons or messages | | next page |
| 1 | send my beacon now | | row 1 |
| 2 | write to the one that is marked: a quick reply or your own text | the same | row 2 |
| 3 | write to another callsign or service | | row 3 |
| 4 | beacons: the station's alert, NORMAL, ALWAYS or NEVER | the same | row 4 |
| 5 | ask the phone for the position; once more: stop | | row 5 |
| 6 | | | row 6 |
| 7 | level and counters | | row 7 |
| 8 | twice: delete the one that is marked | the same | row 8 |
| 9 | twice: delete all in the list | | |
| 0 | setup | | |
| A/B | help for the screen that is on, except when closing; UP / DOWN for the other pages | the same | the same |
| EXIT | close the app, see below | back | back |

On the level screen 1 to 4 choose the RX MODE and `*` clears the counters. While typing letters, `#` changes between letters and
numbers and `*` deletes.

## Setup

| Page | Row | What it is |
| --- | --- | --- |
| STATION | 1 CALL | your callsign with its SSID. Only messages to exactly this one are for you |
| | 2 POSITION | in decimal degrees, as map apps show it: two digits or three, then up to four decimals. UP / DOWN change the side of the world. Distances need it |
| | 3 LOCATOR | or the position as a grid locator of 6 or 8 characters: the middle of its square |
| | 4 SYMBOL | any of the APRS symbols, see below |
| | 5 TEXT | goes with your beacon, up to 43 characters |
| | 6 BEACON | KEY 1: only by hand; or by itself every so many minutes: type 1 to 180, or 0 for KEY 1 |
| | 7 PATH | NONE, WIDE1-1, or WIDE1-1,WIDE2-1 (WIDE1+2 in the setup); or type another one, see below |
| | 8 REPLIES | the six quick replies, up to 17 characters each. Left empty, the first text comes back |
| ALERTS | 1 BEACONS | which beacons give an alert: ALL, NEW, MOVED (new ones too) or OFF |
| | 2 NEW AFTER | a station is new when it was not heard for this long: 1 to 99 hours, 12 at first |
| | 3 MOVED BY | how far a station must be from where it was at its last alert: 0.1 to 99.9 km or miles, 0.5 km at first |
| | 4 OWN BEACON | an alert when a digipeater repeats your own beacon |
| | 5 CALL LIST | up to 20 callsigns that ALWAYS or NEVER give an alert, whatever row 1 says |
| | 6 BEACON VIEW | FULL: the whole screen; LINE: the last line of the lists |
| | 7 BEACON TIME | 2, 3, 5, 7, 10, 15, 20 or 30 seconds; 5 at first |
| | 8 MSG TIME | 5, 10, 15, 30 or 60 seconds, or HOLD: until a key; HOLD at first |
| RADIO | 1 RX MODE | see below |
| | 2 FREQ | 130 to 174 MHz, six digits. 145.570 at first |
| | 3 MSG RETRY | how many times a message goes again without an ACK: 0 to 5, 3 at first |
| | 4 TX DELAY | 200 to 600 ms of flags before the packet, 300 at first |
| | 5 TX POWER | HIGH or LOW, whatever the main screen has |
| | 6 UNITS | KM: km, km/h and meters; MILES: miles, mph and feet. How well it receives is with key 7 in the lists |
| | 7 BULLETINS | ON: bulletins go to the messages, see below |
| | 8 PHONE GPS | when the phone is asked for the position: only with KEY 5, at the OPENING of the app too, or before BEACONS that go by themselves |
| SOUND | 1 BEEP | OFF at first; two short tones with new MESSAGES, or with ALL ALERTS |
| | 2 HEAR IT NOW | what it is like |

The loudspeaker and the receiver's audio are one line inside the radio, so for the 0.4 seconds of a beep nothing is received. It waits until the
channel is free, and there is none while the phone is asked for the position.

A station that does not move needs a beacon no more often than every 30 minutes; every few minutes is for one on the move. The channel is
shared by all.

A typed path has up to four digipeaters with a space or a comma between them, such as `PP5DIG-1 WIDE2-1`. In letters, key 0 is the space
and key 1 the full stop, then the hyphen. Left empty it is NONE.

SYMBOL opens the list of 144 symbols by name, with their codes. UP / DOWN step through it and 2 to 9 jump to a letter as on a telephone: 2
goes to A, then B, then C. A code with `/` is of the primary table and one with `\` of the alternate one; those take an overlay, a digit or a
letter drawn over the symbol: key 1. The radio has only capitals, so the line under the list says when a code is a small letter.

In the call list, `PP5ABC` is only that station without an SSID and `PP5ABC*` all that begin so; key 2 changes between the two. What is
not a whole callsign, such as `PY5`, gets its `*` by itself. An exact callsign wins over one with `*`.

## Position from the phone

The app **APRS NG GPS**, for Android 8 or newer, gives the radio your position. There is none for the iPhone. There is nothing to pair:

1. On the phone, install [aprs-ng-gps.apk](https://github.com/PP5PK/UV-5R_Mini_Apps/releases/download/aprs-ng-gps-1.0/aprs-ng-gps.apk). Android warns about an unknown source, as it is not from
   the Play Store.
2. Type your callsign, press Start and allow what it asks for. It goes on with the screen off, until you press Stop.
3. On the radio, press 5 in a list. It says `POSITION RECEIVED`.

PHONE GPS in the setup lets the radio ask by itself, when the app opens or before each automatic beacon. The position takes the place of the one typed,
and POSITION in the setup says `GPS` and its age.

The phone announces your callsign and position by Bluetooth LE four times a second, and the radio only listens, for up to 15 seconds and until it hears
them. Bluetooth disturbs the reception, so it is off the rest of the time. The radio takes only an announcement with its own callsign,
whatever the SSID, and a position of the last 3 minutes. Anyone nearby can read the announcement; it is not encrypted. [ng_phone.h](ng_phone.h) has its
format, for other programs, and [android](android) is the source of the app.

## On the main screen

Choose KEEP RECEIVING as you close the app, or APRS in MODULATION in the radio's menu. With it on, that side receives APRS without the app being open:

- the bottom line says for 8 seconds which station was heard, by the alert rules of the setup, or `MSG FROM PY5ABC-9`
- a message also turns the screen on, blinks the green LED and leaves an envelope in the top bar. Open the app to read it
- ACKs, repeats and beacons go on, but only if the side is on the frequency of the setup; else it says `RX ONLY, NOT 145.570`

Messages on that line come one after the other: first the notices, 3 seconds each from 1.5 seconds after a change, then the stations. The
notices come once more some 15 seconds after the mode is turned on, as the radio's menu may have covered the first ones.

The loudspeaker is off while the mode is on, for voices and key beeps too, but not for the BEEP of the setup, and dual watch waits. The mode pauses while an app is open, the
radio scans or you transmit, and starts again by itself. For a new message it restarts once, a few seconds later, to save it.
Set MODULATION back to FM to end it.

The system's own APRS app and older ones of this repository offer a mode named APRS too. Have only one of them in the radio: with two, the
menu shows the name twice, and KEEP RECEIVING is not offered, as the app cannot tell which one is its own.

## Sending

MENU on a message received, and key 2 or 3 in the lists, open the quick replies: 1 to 6 sends one, 7 or MENU writes your own text, and
UP / DOWN pick another row. What you send is in the same list:

| Marked | Under the line | Color | What it means |
| --- | --- | --- | --- |
| TO BE SENT | WAIT | yellow | not sent yet: the channel is busy or a key was pressed just now |
| SENT, WAITING | SENT | yellow | sent, and no ACK yet |
| SENT, ACKED | ACKED | green | the other station has it |
| SENT, NO ACK | NOACK | orange | nobody answered, or the radio refused to transmit. Open it, and MENU sends it again |
| SENT, REFUSED | REJ | red | the other station refused it |
| RECEIVED, NEW or READ | NEW, READ | light blue, then white | for you |
| BULLETIN, NEW or READ | NEW, BLN | light blue, then white | for everybody |

Without an ACK it goes again after 30 seconds, then every 60, as many times as MSG RETRY says. It transmits on the frequency of the setup, not on that of the main
screen, and only when there is no packet and no signal on it; a signal that never ends counts as noise after a while. While it
sends, about a second, it neither receives nor reads the keys. The screen says why when the radio refuses.

## Closing

EXIT in a list asks what comes after closing:

- 1 STOP RECEIVING: nothing is received or sent until you open the app, and MODULATION goes back to FM if it was APRS
- 2 KEEP RECEIVING: the selected side goes to the frequency of the setup, with APRS as its MODULATION (see On the main screen). A side
  on a memory channel goes to its VFO first, so that the channel stays as it is

What is marked, at first how it is now, happens with EXIT, MENU or after 10 seconds. 0 goes back to the app.

## Alerts and messages

An alert turns the screen on and blinks the green LED three times. It has the callsign in large letters and, for a beacon, the distance, the text and
the digipeater or IGate that it came through. MENU opens the station or answers the message, any other key closes it. The bar at the bottom is
the time it still has; with HOLD there is none. Messages for you always give one, also from a station with NEVER.
It waits while you type. Closed with a key, a message is READ; when its time runs out it stays NEW.

A message without its ACK when the app closes goes on when you open it again.

The last 16 messages are kept with the radio off. The last 24 stations are kept only while it is on: after that all are new again. A message
repeated by its sender within the hour is not listed twice.

Key 8 deletes the message or station that is marked or open, and key 9 in a list all of them. Both ask to be pressed again within 5
seconds. A deleted message does not come back when its sender repeats it, but still gets its ACK; one of yours that still waits for its
ACK is not sent again. A deleted station comes back, as a new one, when it is heard again.

Bulletins, messages to `BLN1` and the like, are for everybody. They are in the list with no alert and no ACK. A new text of the same
bulletin takes the place of the one before, and the list has room for the last four.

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
| `ng_symbol.c` | the names of the symbols |
| `ng_phone.c` | the position that a phone announces |
| `android/` | the app for the phone; `build.sh` makes it, without Android Studio |
| `tests/` | run on a PC: packets, alerts, the whole receiver, what is sent, the phone's position, the screens and keys, and the version numbers. The first lines of each say how |

It is tested on a UV-5R Mini with hardware 1.7 and the NRFB chip.

## License

[MIT](LICENSE), Copyright (c) 2027 Daniel Kondlatsch (PP5PK). It covers this folder.
