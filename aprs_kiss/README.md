# APRS KISS

Turns the UV-5R Mini into a Bluetooth KISS TNC, so a phone app such as APRSdroid can send and receive APRS through the radio.
It is a changed version of [APRS KISS 2.0](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/tree/main/aprs_kiss) by
[@runestone74](https://github.com/runestone74), and needs system 1.0.26 or newer.

## What is different from 2.0

- Transmit on NRFB radios. The firmware's AFSK function sends only a bare carrier there; this version keys the tones itself.
- Receive. 1200/2200 Hz packets are sampled twice a bit and decoded in the app, the method of TNC BLE by
  [@jpontius](https://github.com/jpontius). One wrong sample in a packet is repaired.
- A frequency can be typed, and UP / DOWN then step 2.5 kHz.
- One setup menu for transmit timing, receive filter and tones, auto beacon, units and Bluetooth.
- RX TEST compares the receive tones by itself, also in the background.
- EXIT closes the app unless a phone is connected, the auto beacon is on or RX TEST is running. In the background it sends
  only on the frequency it was left on.
- Six help pages on the radio.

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
| 4 | Stations heard |
| 6 | Messages and quick replies |
| 7 | Auto beacon |
| `*` | Setup, with everything else |
| 0 | Clear the counters |
| A/B | Help. The keys listed on its first page work from there too |

## Setup menu

Press a row's number, or go to it with UP / DOWN and press MENU. Then change the value with UP / DOWN or type it, and press
MENU to confirm. EXIT drops the change; pressed again, it leaves the menu. 0 on the list puts the row back to its default.

| Row | Values |
| --- | --- |
| 1 TXD | 100 to 1000 ms before the data |
| 2 P | 1 to 255, the chance to transmit in each slot: 63 is 25% |
| 3 SLOT | 10 to 500 ms between tries |
| 4 FILTER | A normal, B no de-emphasis, C no audio filters, D less gain |
| 5 TONES | 1 to 4: which tones to listen for. 5: RX TEST. See below |
| 6 BEACON | off, 10, 15 or 30 minutes |
| 7 UNITS | km, mi or nm |
| 8 BT ADDR | public, static or private. 4: ends the connection and waits for the phone again |
| 9 MUTE | on: no sound on the APRS frequency, see below |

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

## Known limits

Transmit works on the air on an NRFB radio (firmware V0.05). Receive is still weak: next to a 5 W digipeater, 17% of the
transmissions heard were decoded. It has not been measured yet away from strong signals.

`BEACON` sends the last position the phone app sent; the radio has no GPS.
