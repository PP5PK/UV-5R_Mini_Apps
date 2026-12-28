# APRS

APRS on the UV-5R Mini, with or without a phone: the stations heard, beacons, and messages that are read and written on the
radio. With a phone it is also a Bluetooth KISS TNC, so an app such as APRSdroid sends and receives through the radio. It needs
system 1.0.27 or newer.

It goes on from [APRS KISS](../aprs_kiss) 2.40, which stays as it is. That one is based on
[APRS KISS 2.0](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/tree/main/aprs_kiss) by
[@runestone74](https://github.com/runestone74), from [UV-5R-Mini-Apps](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps). The
receive method is that of TNC BLE by [@jpontius](https://github.com/jpontius).

It is another app than APRS KISS for the radio: the settings of APRS KISS are not taken over.

## Set up APRSdroid

Tested with the [na7q fork](https://github.com/na7q/aprsdroid): protocol **TNC (KISS)**, connection **Bluetooth Low Energy**, no
init string, frequency control off. Keep `BT ADDR` on `PUBLIC` in the app's setup.

On the radio, set MODULATION to FM and BAT SAVE to OFF when the app runs in the background.

## Keys

| Key | What it does |
| --- | --- |
| 1 | Send the beacon |
| 2 | Next APRS preset |
| 3 | Type a frequency, eight digits: `14557000` is 145.570 MHz |
| UP / DOWN | Presets, or 2.5 kHz steps after a typed frequency |
| 4 | Stations heard, MENU shows the text of one |
| 5 | Auto beacon |
| 6 | Messages: read, answer, write |
| 7 | Status: settings in use and counters, 0 there clears them |
| MENU | Opens the station on the main screen |
| `*` | Setup, with everything else |
| A/B | Help. The keys listed on its first page work from there too |

## Main screen

It shows the last station heard, with its distance, how long ago and its text, the two stations before it, and new messages.
A beacon just heard has the whole screen for 8 seconds, a message for 20. The bar at the bottom is the time left; EXIT hides
it, MENU opens the station or answers the message. The same station does not come up again within 5 minutes, and nothing
comes up in a menu or while something is typed. In the background, a new message lights the screen, blinks the green LED and
puts the envelope in the top bar until the app is opened.

## Setup menu

Press a row's number, or go to it with UP / DOWN and press MENU. Then change the value with UP / DOWN or type it, and press
MENU to confirm. EXIT drops the change; pressed again, it leaves the menu. 0 puts the row back to
its default: on the list at once, in an open row after MENU.

| Row | Values |
| --- | --- |
| 1 TXD | 100 to 1000 ms before the data |
| 2 P | 1 to 255, the chance to transmit in each slot: 63 is 25% |
| 3 SLOT | 10 to 500 ms between tries |
| 4 FILTER | 1 normal, 2 no de-emphasis, 3 no audio filters, 4 less gain |
| 5 TONES | 1 to 4: which tones to listen for. 5: RX TEST. See below |
| 6 BEACON | off, 10, 15 or 30 minutes |
| 7 UNITS | km, mi or nm |
| 8 BT ADDR | public, static or private |
| 9 MUTE | on: no sound on the APRS frequency, see below |

A/B goes to the second page, and back.

| Row | What it is |
| --- | --- |
| 1 CALL | your callsign, such as `PP5PK-7`. By default it is the one the phone app sends with |
| 2 BEACON | the text with the position, up to 43 characters. By default the phone's |
| 3 QUICK REPLIES | a list of the five, up to 17 characters each |
| 4 BT RESTART | ends the connection and waits for the phone again, after MENU |

0 on QUICK REPLIES puts all five back, after a question; inside its list only the marked one.

A callsign or a text typed here is used in what the radio sends by itself. What the phone sends is not changed. The beacon
still needs a position, so the phone has to send one once.

APRS on VHF uses 1200 and 2200 Hz. The receiver chip has no setting for that pair, only 1200/1800 and 1200/2400, and 2200
is between the two. TONES picks one. The choices with a + use the filter that the chip's modem has for the other pair;
this has nothing to do with the channel being wide or narrow. 1200/1800 is the default. TONES changes receive only:
transmit is always 1200/2200. Which one decodes more has not been measured yet. The speed is a separate thing and is
always 1200 bits/s; 9600 is not supported. The HEARD line counts each choice of FILTER and TONES on its own.

### MUTE and the other VFO

With MUTE on, the speaker is silent while the radio is on the APRS frequency, also with the app in the background. Another
frequency sounds as usual. Packets are still decoded, and key beeps may go silent too.

The radio has one receiver, so it never hears two frequencies at once. Dual watch waits while the app is on the screen. In
the background it runs, and packets are lost while the radio listens to the other side: turn it off for the best
reception.

### RX TEST

In the setup, press 5, 5 and MENU. The four choices take turns, a minute each, and the screen lists them with the best first:
the part of the transmissions decoded and how many were heard. It changes over between packets, and what it decodes still
goes to the phone.

- UP / DOWN mark a line and MENU uses those tones from then on.
- EXIT goes back to the main screen and the test goes on, also in the background. The setup, row 5, shows it again.
- 0 stops the test and puts the tones back as they were. The results are cleared when a new test starts or the app closes.

It names a best one after each has heard 100 transmissions, and only when the difference is larger than chance would explain.
Stay on one frequency while it runs, with dual watch off. In the background, nothing is counted while the radio is on another one.

## Stations

Key 4 lists the last eight stations that sent a position, a status or an object, with the distance and how long ago. Stations
that only pass messages are not in it. MENU opens the marked one: its coordinates, the distance and direction from the last
position the phone sent, and the text it sends. A station whose packet comes from an IGate is listed under its own callsign.
`*` deletes the marked one, 0 writes to it.

## Messages

Key 6 lists the last eight messages, received and sent, with the other station's callsign and how long ago.

| In the list | What it is |
| --- | --- |
| `NEW`, blue | received, not read yet |
| `RADIO` or `PHONE`, white | read, received for the radio's callsign or for the phone's. `IN` if both use the same |
| `TX1/4`, yellow | sent from here, the try it is at: up to four, until the other station acknowledges it |
| `ACK`, green | delivered, the acknowledgement came |
| `NOACK`, orange | no acknowledgement after the last try. It may have arrived all the same |
| `REJ`, red | refused by the other station |

MENU opens the marked one. There, MENU answers a received message (1 to 5 send a quick reply, 6 types one) or sends one again
that was not delivered. `*` deletes. 0 writes a new one: first the callsign, then the text, up to 60 characters.

A message for the call without SSID counts as the radio's. The radio acknowledges what is for its own callsign, when no phone
is connected or the phone uses another one. What is for the phone's callsign is left to the phone. The list is lost when the
app closes. Messages written on the phone are not in it.

### Typing

As on an old phone: 2 is A B C, 3 is D E F, and the same key again gives the next letter. 0 is a space, 1 has the signs, `#`
changes between letters and numbers, `*` erases, and UP / DOWN step the last character through all signs. MENU takes the
text, EXIT drops it. Text is in capitals and without accents.

## Known limits

Transmit works on the air on an NRFB radio (firmware V0.05). Receive is still weak: next to a 5 W digipeater, 17% of the
transmissions heard were decoded. That was counted before 0.2, which could count one transmission more than once, so the real
part is somewhat higher. It has not been measured yet away from strong signals.

`BEACON` sends the last position the phone app sent; the radio has no GPS.
