# APRS

APRS on the UV-5R Mini by itself: the stations heard, beacons, and messages that are read and written on the radio. No phone
is needed. One can give its GPS position over Bluetooth, or the position is typed and Bluetooth stays off. It needs system
1.0.27 or newer.

It goes on from [APRS KISS](../aprs_kiss) 2.40, which stays as it is. That one is based on
[APRS KISS 2.0](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/tree/main/aprs_kiss) by
[@runestone74](https://github.com/runestone74), from [UV-5R-Mini-Apps](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps). The
receive method of the input CHIP is that of TNC BLE by [@jpontius](https://github.com/jpontius).

**Since 0.3 it is not a TNC any more.** What is heard does not go to the phone, and what the phone sends is not transmitted. To
use APRSdroid through the radio, install [APRS KISS](../aprs_kiss). Settings saved by 0.1 and 0.2 are taken over.

## To start

1. `*`, then 1: type your callsign with its SSID, such as `PP5PK-7`.
2. In the same list, 2: your position. See below.
3. EXIT, then 1 sends a beacon. 5 sends one every 10, 15 or 30 minutes.

## The position

| Way | How |
| --- | --- |
| Coordinates | Two digits for the latitude or three for the longitude, then four more. As decimals like in map apps, `26.1125` and `049.8017`, or after A/B as minutes, `26 06.75` and `049 48.10`. UP / DOWN change between north and south, east and west. What is not typed counts as zero |
| Grid locator | 6 characters such as `GG53CV`, the middle of a square of about 8 by 5 km in southern Brazil, or 8 for a tenth of that |
| Phone | Over Bluetooth, from APRSdroid. The last position given counts, typed or from the phone |

For the phone, use the [na7q fork](https://github.com/na7q/aprsdroid) of APRSdroid: protocol **TNC (KISS)**, connection
**Bluetooth Low Energy**, no init string, frequency control off, and `BT ADDR` on `PUBLIC` in the radio's setup. The radio shows up
as `UV5RKISS`. Send the position in APRSdroid: the radio keeps it and does not transmit it. If the radio has no callsign yet, it
takes the phone's.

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
MENU to confirm. EXIT drops the change; pressed again, it leaves the menu. 0 puts the row back to its default: on the list at
once, in an open row after MENU. A/B changes the page.

The first page is your station:

| Row | What it is |
| --- | --- |
| 1 CALL | your callsign |
| 2 POS. | your position, see above. It says if it was typed or came from the phone, and when |
| 3 SYMBOL | walking, car, house, bike, camping or boat, on the maps of the others |
| 4 TEXT | sent with the position, up to 43 characters |
| 5 BEACON | off, 10, 15 or 30 minutes |
| 6 REPLIES | the five quick replies, up to 17 characters each. 0 puts all five back, after a question |
| 7 UNITS | km, mi or nm |
| 8 BT | on, off, or once: off as soon as the phone gave a position, and on again the next time the app opens |

The second one is the radio:

| Row | Values |
| --- | --- |
| 1 INPUT | chip or audio, see below |
| 2 TONES | 1 to 4: which tones the chip listens for. 5: RX TEST |
| 3 FILTER | for the chip: 1 normal, 2 no de-emphasis, 3 no audio filters, 4 less gain |
| 4 MUTE | for the chip: on, no sound on the APRS frequency, also with the app in the background. The input AUDIO is silent by itself |
| 5 TXD | 100 to 1000 ms before the data |
| 6 P | 1 to 255, the chance to transmit in each slot: 63 is 25% |
| 7 SLOT | 10 to 500 ms between tries |
| 8 BT ADDR | public, static or private |
| 9 BT RESTART | ends the connection and waits for the phone again, after MENU |

## The two inputs

| | CHIP | AUDIO |
| --- | --- | --- |
| Who decodes | the radio chip's modem | the app, from the receiver's audio |
| System | 1.0.27 or newer | one with RX AUDIO, which came after 1.0.28 |
| Speaker | as usual | silent, key beeps too |
| In the background | yes | no, CHIP takes over until the app is opened again |

APRS uses 1200 and 2200 Hz. The chip has no setting for that pair, only 1200/1800 and 1200/2400: with the four choices of TONES
it decoded 27 of 255 transmissions on one radio, 11%, and none was clearly better.

AUDIO decodes the tones themselves. **It has not been tried on a radio yet.** In simulations it decoded all of 300 strong packets,
297 when 10 samples are lost every 100 ms, as Bluetooth can make happen, and 254 with a loss every 30 ms. So it hears best with
BT off or on once. On the same recordings, [Dire Wolf](https://github.com/wb2osz/direwolf) with its bit fixing decoded 285, 241 and
161; it was only the measure, none of its code is in here.
The status screen shows how loud the last transmission was (LEVEL) and the part of the audio that was lost (LOST).

The radio has one receiver, so it never hears two frequencies at once. Dual watch waits while the app is on the screen. In the
background it runs, and packets are lost while the radio listens to the other side: turn it off for the best reception.

### RX TEST

For the input CHIP. In the setup, press A/B, 2, 5 and MENU. The four choices of TONES take turns, a minute each, and the screen
lists them with the best first: the part of the transmissions decoded and how many were heard.

- UP / DOWN mark a line and MENU uses those tones from then on.
- EXIT goes back to the main screen and the test goes on, also in the background. The row TONES shows it again.
- 0 stops the test and puts the tones back as they were. The results are cleared when a new test starts or the app closes.

It names a best one after each has heard 100 transmissions, and only when the difference is larger than chance would explain.

## In the background

EXIT closes the app, unless the auto beacon is on and has a callsign and a position to send, or RX TEST runs. Then it goes on
behind the main screen and transmits only on the frequency it was left on. Set MODULATION to FM and BAT SAVE to OFF for that.

## Stations

Key 4 lists the last eight stations that sent a position, a status or an object, with the distance and how long ago. Stations
that only pass messages are not in it. MENU opens the marked one: its coordinates, the distance and direction from your
position, and the text it sends. A station whose packet comes from an IGate is listed under its own callsign. `*` deletes the
marked one, 0 writes to it.

## Messages

Key 6 lists the last eight messages, received and sent, with the other station's callsign and how long ago.

| In the list | What it is |
| --- | --- |
| `NEW`, blue | received, not read yet |
| `IN`, white | received and read |
| `TX1/4`, yellow | sent from here, the try it is at: up to four, until the other station acknowledges it |
| `ACK`, green | delivered, the acknowledgement came |
| `NOACK`, orange | no acknowledgement after the last try. It may have arrived all the same |
| `REJ`, red | refused by the other station |

MENU opens the marked one. There, MENU answers a received message (1 to 5 send a quick reply, 6 types one) or sends one again
that was not delivered. `*` deletes. 0 writes a new one: first the callsign, then the text, up to 60 characters.

A message for the call without SSID counts as yours. The radio acknowledges what it receives for you. The list is lost when the
app closes.

### Typing

As on an old phone: 2 is A B C, 3 is D E F, and the same key again gives the next letter. 0 is a space, 1 has the signs, `#`
changes between letters and numbers, `*` erases, and UP / DOWN step the last character through all signs. MENU takes the
text, EXIT drops it. Text is in capitals and without accents.

## Known limits

Transmit works on the air on an NRFB radio (firmware V0.05). The radio has no GPS: a beacon sends the last position typed or given
by the phone.
