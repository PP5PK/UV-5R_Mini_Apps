# APRS KISS

Turns the UV-5R Mini into a Bluetooth KISS TNC, so a phone app such as APRSdroid can send and receive APRS through the radio.
It is a changed version of [APRS KISS 2.0](https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/tree/main/aprs_kiss) by
[@runestone74](https://github.com/runestone74), and needs system 1.0.26 or newer.

## What is different from 2.0

- Transmit on NRFB radios. The firmware's AFSK function sends only a bare carrier there; this version keys the tones itself.
- Receive. 1200/2200 Hz packets are sampled twice a bit and decoded in the app, the method of TNC BLE by
  [@jpontius](https://github.com/jpontius). One wrong sample in a packet is repaired.
- A frequency can be typed, and UP / DOWN then step 2.5 kHz.
- One setup menu for transmit timing, receive filter, auto beacon, units and Bluetooth address.
- EXIT closes the app unless a phone is connected or the auto beacon is on. In the background it sends only on the frequency
  it was left on.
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
| 5 | Restart Bluetooth |
| 6 | Messages and quick replies |
| 7, 8, 9 | Auto beacon, Bluetooth address, units |
| `*` | Setup: MENU next row, UP / DOWN change, 0 default, EXIT save |
| 0 | Clear the counters |
| A/B | Help |

## Known limits

Transmit works on the air on an NRFB radio (firmware V0.05). Receive is still weak: next to a 5 W digipeater, 17% of the
transmissions heard were decoded. It has not been measured yet away from strong signals.

`BEACON` sends the last position the phone app sent; the radio has no GPS.
