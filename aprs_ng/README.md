# APRS NG

APRS on the radio alone, for the Baofeng UV-5R Mini with [Open UV-5R Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini) **1.0.29 or newer**.

![Four screens: the list of beacons, an open station, a new message, and a conversation](screens.png)

It decodes the receiver's own audio, inside the radio, so there is no wire to solder. It works as an app, or as a mode of the main screen while you use
the radio.

- Stations heard, with distance, direction, speed, altitude, text, and the digipeater or IGate that they came through
- Messages with ACKs, repeats and quick replies, also shown as a conversation, and bulletins
- Your own beacon, by hand or by itself, with any APRS symbol and path
- QSY: the frequency that a beacon or a message gives, on the other side of the radio with one key
- Alerts for messages and, by your own rules, for beacons
- Your position typed, as a grid locator, or from an Android phone
- A clock, set by the phone or by hand: messages and stations have their time
- Distances in km or miles, and help for each screen on the radio

This is version 1.21, by PP5PK, tested on a UV-5R Mini with hardware 1.7 and the NRFB chip.

> [!WARNING]
> **It transmits by itself while it is open or the mode is on:** an ACK for each message to you, a message of yours again until its ACK comes and, only
> if you turn it on, a beacon every 1 to 180 minutes. Without a callsign in the setup it never transmits. The radio's own TX LOCK and band limits
> apply.

> [!IMPORTANT]
> **Keep BLUETOOTH off in the radio's menu.** The system's Bluetooth takes audio samples away, and beacons and messages are lost. When it is on, the app
> says so as it opens: key 1 turns it off in the menu, key 2 leaves it on. The app stops the link while it is open, but not when a phone or PC is
> connected, and not as a mode of the main screen.

**Contents:** [First steps](#first-steps) | [Keys](#keys) | [Messages](#messages) | [Beacons and alerts](#beacons-and-alerts) | [QSY](#qsy) |
[Setup](#setup) | [Position and time from the phone](#position-and-time-from-the-phone) | [Closing](#closing) | [On the main screen](#on-the-main-screen) | [Reception](#reception) |
[For developers](#for-developers)

## First steps

1. Install the app from the Apps page, as the [README of the repository](../README.md#install) says.
2. Press 0 and set CALL, then POSITION or LOCATOR. MENU is OK everywhere.
3. Press `*` until the page RADIO, and set FREQ to the APRS frequency of your region. It is 145.570 MHz at first.
4. EXIT goes back to the list. Key 1 sends a beacon.

A/B explains the screen that is on.

## Keys

| Key | In the lists of beacons and messages |
| --- | --- |
| UP / DOWN | pick one |
| MENU | open it |
| `*` | from beacons to messages, and back |
| 0 | setup |
| 1 | send my beacon now |
| 2 | write to the one that is marked |
| 3 | write to another callsign or service |
| 4 | the station's alert: NORMAL, ALWAYS or NEVER. Only in the beacons |
| 5 | ask the phone for the position; once more: stop |
| 6 | tune the other side to the frequency that the beacon or the message gives; once more: go there, see [QSY](#qsy) |
| 7 | how well it receives, see [Reception](#reception) |
| 8, twice | delete the one that is marked |
| 9, twice | delete all in the list |
| A/B | help; UP / DOWN for its other pages |
| EXIT | [close the app](#closing) |

The marked one is at the top in large letters, and under the line are those that follow it. The title has its place in the list, such as 2/5.
An open station has that too, and under its callsign, at the right, when it was heard. The direction there is short, such as SW, where the whole word does not fit.
Distances under 10 km or miles have two decimals, such as 0.85KM: steps of 10 m. Most positions in APRS are good to some 20 m.

| Where | Keys |
| --- | --- |
| An open station | UP / DOWN the next one, 2, 4, 6 and 8 as in the list, and `*` for the [times of its last beacons](#beacons-and-alerts) |
| An open message | UP / DOWN the next one, MENU to answer it or send it again, 2 to write at once, 6 and 8 as in the list, `*` for the whole [conversation](#messages) |
| Setup | UP / DOWN and MENU, or the number of the row; `*` for the next page |
| While you type | `#` changes between letters and numbers, `*` deletes, MENU is OK, EXIT gives up. In letters, key 0 is the space and key 1 has the signs |

The bottom row of each screen says what its main keys do. A/B gives help everywhere but in an alert and in the question before closing.

## Messages

MENU on a message received, and key 2 or 3 in the lists, open the answers: 1 or MENU writes your own text, 2 to 7 sends one of the six quick replies,
and UP / DOWN pick another row. Key 2 on the alert of a new message, or on an open message, goes to your own text at once; EXIT there leads to the
answers. Received and sent ones are in the same list, and both the color and the words say how each stands:

| Marked | Under the line | Color | What it means |
| --- | --- | --- | --- |
| TO BE SENT | WAIT | yellow | not sent yet: the channel is busy or a key was pressed just now |
| SENT, WAITING | SENT | yellow | sent, and no ACK yet |
| SENT, ACKED | ACKED | green | the other station has it |
| SENT, NO ACK | NOACK | orange | nobody answered, or the radio refused to transmit. Open it, and MENU sends it again |
| SENT, REFUSED | REJ | red | the other station refused it |
| RECEIVED, NEW | NEW | blue | for you, and not read yet |
| RECEIVED, READ | READ | light blue | for you |
| BULLETIN, NEW | NEW | blue | for everybody, and not read yet |
| BULLETIN, READ | BLN | light blue | for everybody |

**Conversations.** Key `*` on an open message shows it together with the others to and from the same station, as far as they fit; `*` again goes back to the
message alone. Opening one from the list always shows it alone. In the conversation:

- The callsign is in the title, with the place of the marked message among them. As in the lists, 1 is the newest.
- Theirs are at the left and yours at the right, each under its time, or its day if it is not of today. Yours also have the word of the table above, and a
  received one not read yet has NEW.
- The marked message is the one at the bottom, and keys 6, 8 and `*` and MENU RESEND are for it. UP goes to the older ones and DOWN to the newer ones.
- 2 writes at once and MENU opens the answers. After sending, the conversation is on the screen again. A new message from that station goes to the bottom.
- EXIT goes back to the list. Bulletins have no conversation.

**Sending.** Without an ACK a message goes again after 30 seconds, then every 60, as many times as MSG RETRY says. One without its ACK when the app closes
goes on when you open it again. The app transmits on the frequency of the setup, not on that of the main screen, and only when there is no packet and no
signal on it; a signal that never ends counts as noise after a while. While it sends, about a second, it neither receives nor reads the keys. The screen
says why when the radio refuses.

**Receiving.** Only messages to exactly your callsign and SSID are for you. One repeated by its sender within the hour is not listed twice.

**Bulletins**, messages to `BLN1` and the like, are for everybody. They are in the list with no alert and no ACK. A new text of the same bulletin takes the
place of the one before, and the list has room for the last four. BULLETINS in the setup turns them off.

**What is kept.** The last 16 messages are kept with the radio off. The last 24 stations are kept only while it is on: after that all are new again.

**Deleting.** Keys 8 and 9 ask to be pressed again within 5 seconds. A deleted message does not come back when its sender repeats it, but still gets its ACK;
one of yours that still waits for its ACK is not sent again. A deleted station comes back, as a new one, when it is heard again.

## Beacons and alerts

An alert turns the screen on and blinks the green LED three times. It has the callsign in large letters and, for a beacon, the distance, the text and
the digipeater or IGate that it came through.

- MENU opens the station or the answers to the message, and key 2 writes your own answer at once; any other key closes the alert.
  With MSG TIME at HOLD these keys are on the screen. Key 6 is for [QSY](#qsy).
- The bar at the bottom is the time it still has; with MSG TIME at HOLD there is none.
- A message closed with a key is READ; when its time runs out it stays NEW.
- Messages for you always give an alert, also from a station with NEVER.
- It waits while you type.

BEACONS in the setup is the rule for beacons, and the call list holds up to 20 exceptions, which key 4 makes too. In that list `PP5ABC` is only the station
without an SSID and `PP5ABC*` all that begin so; key 2 changes between the two. What is not a whole callsign, such as `PY5`, gets its `*` by itself. An
exact callsign wins over one with `*`.

**Your own beacon.** A station that does not move needs one no more often than every 30 minutes; every few minutes is for one on the move. The channel is
shared by all.

**When a station was heard.** Key `*` on an open station shows the times of its last 15 beacons, the newest first, down each column; `*` again goes back.
A beacon older than a day has its day in place of the time, and without the clock there are ages. The same beacon by another digipeater within 30 seconds
is not one more, and a status text is not a beacon. The times are kept as the stations are, only while the radio is on.

## QSY

When the marked station or message gives a frequency to talk on, the list and the open one show it, such as `6 QSY 146.520`. So does the alert of
a new message with MSG TIME at HOLD; key 6 works there in any case.

1. Key 6 tunes the side that is not in use, A or B, and says so: `B 146.610 T88 -600`. The app stays open; it does not receive for the moment
   that this takes.
2. Key 6 again within 5 seconds closes the app with that side selected, ready for PTT. The app itself never transmits there.

| In the beacon or message | What is set |
| --- | --- |
| `146.520MHz` | the frequency, simplex |
| `146.610MHz T088 -060` | also the tone, 88.5 Hz on transmit, and the shift, -600 kHz |
| `146.610MHz C088 -060` | the tone on receive too |
| an object named `146.61-R`, with `T088 -060` | the same as a repeater |
| `QRV 146.520` or `QRV 146,520` in any text | only the frequency, simplex and without a tone |

- It takes 136 to 174 and 400 to 480 MHz, with two decimals or more, and passes over the APRS frequency of the setup.
- The other side goes to its VFO, in wide FM. A memory channel shown there stays as it is.
- DCS codes and narrow FM are not set.
- The radio has one receiver: no APRS is received while you are on the other side. If APRS was on as a mode of the main screen, it goes on when you
  come back to its side with A/B.

## Setup

Key 0 in a list. `*` goes to the next of the four pages.

### STATION

| Row | What it is |
| --- | --- |
| 1 CALL | your callsign with its SSID |
| 2 POSITION | in decimal degrees, as map apps show it: two digits or three, then up to four decimals. UP / DOWN change the side of the world. Distances need it |
| 3 LOCATOR | or the position as a grid locator of 6 or 8 characters: the middle of its square |
| 4 SYMBOL | one of 144 APRS symbols, see below |
| 5 TEXT | goes with your beacon, up to 43 characters |
| 6 BEACON | by itself every so many minutes, 1 to 180. 0 is KEY 1: only by hand |
| 7 PATH | NONE, WIDE1-1, or WIDE1-1,WIDE2-1 (WIDE1+2 in the setup), or one that you type |
| 8 REPLIES | the six quick replies, up to 17 characters each. Left empty, the first text comes back |

**Symbols.** The list has their names and codes. UP / DOWN step through it and 2 to 9 jump to a letter as on a telephone: 2 goes to A, then B, then C.
A code with `/` is of the primary table and one with `\` of the alternate one; those take an overlay, a digit or a letter drawn over the symbol: key 1.
The radio has only capitals, so the line under the list says when a code is a small letter.

**A typed path** has up to four digipeaters with a space or a comma between them, such as `PP5DIG-1 WIDE2-1`. The hyphen is on key 1, after the full
stop. Left empty it is NONE.

### ALERTS

| Row | What it is | At first |
| --- | --- | --- |
| 1 BEACONS | which beacons give an alert: ALL, NEW, MOVED (new ones too) or OFF | ALL |
| 2 NEW AFTER | a station is new when it was not heard for this long: 1 to 99 hours | 12 hours |
| 3 MOVED BY | how far a station must be from where it was at its last alert: 0.1 to 99.9 km or miles | 0.5 km |
| 4 OWN BEACON | an alert when a digipeater repeats your own beacon | OFF |
| 5 CALL LIST | up to 20 callsigns that ALWAYS or NEVER give an alert, whatever row 1 says | empty |
| 6 BEACON VIEW | FULL: the whole screen; LINE: the last line of the lists | FULL |
| 7 BEACON TIME | 2, 3, 5, 7, 10, 15, 20 or 30 seconds | 5 seconds |
| 8 MSG TIME | 5, 10, 15, 30 or 60 seconds, or HOLD: until a key | HOLD |

### RADIO

| Row | What it is | At first |
| --- | --- | --- |
| 1 RX MODE | the audio filters, and mending, see [Reception](#reception) | FLAT+ |
| 2 FREQ | 130 to 174 MHz, six digits | 145.570 |
| 3 MSG RETRY | how many times a message goes again without an ACK: 0 to 5 | 3 |
| 4 TX DELAY | 200 to 600 ms of flags before the packet | 300 ms |
| 5 TX POWER | HIGH or LOW, whatever the main screen has | HIGH |
| 6 UNITS | KM: km, km/h and meters; MILES: miles, mph and feet | KM |
| 7 BULLETINS | ON: bulletins go to the messages | ON |
| 8 PHONE GPS | when the phone is asked for the position: only with KEY 5, at the OPENING of the app too, or before BEACONS that go by themselves | KEY 5 |

### CLOCK

| Row | What it is |
| --- | --- |
| 1 TIME | the day and the time, two digits each: day, month, hour, minute. The phone sets it too |

The radio has no clock of its own. Once set, the app goes on counting until the radio is turned off.

- The lists show the time in the line with the frequency, in the place of the RX MODE.
- A message shows when it came or was written, such as 14:32, and the day when it was not today. Open, it shows both. This is kept with the radio off.
- The marked station, and the open one, show when they were last heard.
- Without the clock there are ages in their place, such as `NOW` or `20M`.

## Position and time from the phone

The app **APRS NG GPS**, for Android 8 or newer, gives the radio your position and, since its version 1.1, the time. There is nothing to pair. There is none for the iPhone.

1. On the phone, install [aprs-ng-gps.apk](https://github.com/PP5PK/UV-5R_Mini_Apps/releases/download/aprs-ng-gps-1.1/aprs-ng-gps.apk). Android warns about
   an unknown source, as it is not from the Play Store.
2. Type your callsign, press Start and allow what it asks for. It goes on with the screen off, until you press Stop.
3. On the radio, press 5 in a list. It says `POSITION AND TIME`, or `POSITION RECEIVED` from version 1.0.

PHONE GPS in the setup lets the radio ask by itself. The position takes the place of the one typed, and POSITION in the setup says `GPS` and its age.

> [!NOTE]
> The phone announces your callsign, your position and the time by Bluetooth LE four times a second. The announcement is not encrypted, and anyone nearby can read it.

The radio only listens, for up to 15 seconds and until it hears the phone. Bluetooth disturbs the reception, so it is off the rest of the time. The radio
takes only an announcement with its own callsign, whatever the SSID, and a position of the last 3 minutes.

## Closing

EXIT in a list asks what comes after closing:

- **1 STOP RECEIVING:** nothing is received or sent until you open the app, and MODULATION goes back to FM if it was APRS
- **2 KEEP RECEIVING:** the selected side goes to the frequency of the setup, with APRS as its MODULATION. A side on a memory channel goes to its VFO
  first, so that the channel stays as it is

What is marked, at first how it is now, happens with EXIT, MENU or after 10 seconds. 0 goes back to the app.

## On the main screen

Choose KEEP RECEIVING as you close the app, or APRS in MODULATION in the radio's menu. That side then receives APRS without the app being open. Set
MODULATION back to FM to end it.

- The bottom line says for 8 seconds which station was heard, by the alert rules of the setup, or `MSG FROM PY5ABC-9`.
- A message also turns the screen on, blinks the green LED and leaves an envelope in the top bar. Open the app to read it.
- ACKs, repeats and beacons go on, but only if the side is on the frequency of the setup; else it says `RX ONLY, NOT 145.570`.
- The loudspeaker is off, for voices and key beeps too, and dual watch waits.
- Set SLEEP to OFF in the radio's menu: asleep, the radio receives for 0.2 of every 3.2 seconds only, and packets are lost.
- The mode pauses while an app is open, the radio scans or you transmit, and starts again by itself. For a new message it restarts once, a few seconds
  later, to save it.

What the bottom line has to say comes one after the other: first the notices, 3 seconds each from 1.5 seconds after a change, then the stations. The notices
come once more some 15 seconds after the mode is turned on, as the radio's menu may have covered the first ones.

> [!IMPORTANT]
> The system's own APRS app and older ones of this repository offer a mode named APRS too. Have only one of them in the radio: with two, the menu shows
> the name twice, and KEEP RECEIVING is not offered, as the app cannot tell which one is its own.

## Reception

| RX MODE | The radio's audio filters | Mends damaged packets |
| --- | --- | --- |
| STD | on | no |
| STD+ | on | yes |
| FLAT | off | no |
| FLAT+ | off | yes |

Key 7 in a list shows how well each mode does. There, 1 to 4 choose the mode and `*` clears the counters.

| On the screen | What it is |
| --- | --- |
| HEARD, OK, %, FIX | for each mode the transmissions heard, those decoded, the percentage, and those that needed mending |
| LEVEL, SIGNAL | the audio level and the signal strength of the last transmission |
| LOST | the part of the audio that did not reach the decoder in time. Over 3 % the lists say so |
| AUDIO | how strong the audio inside the radio is now: a few hundred, also with no station on. Near 0 it is not getting there, and the lists say `NO AUDIO INSIDE` |
| BAD | the frames that arrived damaged |

## For developers

| File | What it does |
| --- | --- |
| `aprs_ng.c` | the app: capture, screens, keys, settings |
| `afsk_rx.c` | the tones to bits |
| `ng_hdlc.c` | the bits to frames |
| `ng_packet.c` | the frames to stations, positions, texts and messages |
| `ng_alert.c` | which beacons give an alert |
| `ng_send.c` | positions and messages to frames and tones |
| `ng_symbol.c` | finds the symbols and their names |
| `ng_text.c` | the help, other fixed texts and the symbols, packed. Made by [`text/pack.py`](text/pack.py) from `text/pages.txt` and `text/symbols.txt`: change those, and run it |
| `ng_phone.c` | the position that a phone announces; [ng_phone.h](ng_phone.h) has the format, for other programs |
| [`android/`](android) | the app for the phone; `build.sh` makes it, without Android Studio |
| [`tests/`](tests) | run on a PC: packets, alerts, the whole receiver, what is sent, the phone's position, the screens and keys, and the version numbers. The first lines of each say how |

Packets have `APZNG` as their destination, one of those for programs that are not registered yet.

## License

[MIT](LICENSE), Copyright (c) 2027 Daniel Kondlatsch (PP5PK). It covers this folder.
