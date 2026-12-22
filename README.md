# esp32-can-input-bridge

ESP32 firmware that reads 8 switch inputs and a resistive level sender (a tank float, for example)
and puts them on a CAN bus, with a matching RealDash XML file. It is a small demo project, not a
finished product.

## Status

| Part | State |
|---|---|
| Debounce, level maths, frame packing | Host tests pass, zero warnings with `-Wall -Wextra` |
| ESP32 firmware | Builds with ESP-IDF v5.3.1 for esp32, self-test and normal bus mode |
| On an ESP32 board | **Not run yet** |
| RealDash XML | Written from the RealDash CAN file format docs, **not loaded in RealDash yet** |

## CAN frame

ID `0x500`, 8 bytes, 500 kbit/s. Sent every 100 ms, and at once when an input changes.

| Byte | Content |
|---|---|
| 0 | inputs 1-8, bit set = active |
| 1 | bit 0: sender shorted, bit 1: sender open (broken wire) |
| 2 | level 0-100 %, `0xFF` when the sender has a fault |
| 3-6 | zero |
| 7 | rolling counter, so a receiver can see lost frames |

## How it behaves

- Inputs are active low: a switch to ground, or an optocoupler output. Debounce is 30 ms.
- The sender sits in a divider. A resistance well outside its range is reported as a fault, not as an empty or full tank.
- The level is smoothed over about 5 s so it doesn't jump with slosh. The first good sample is used as is, so there is no slow ramp at power-up.
- Bus-off is recovered without a reset.

## Wiring

| Signal | GPIO |
|---|---|
| Inputs 1-8 | 13, 14, 16, 17, 25, 26, 27, 33 (internal pull-ups) |
| Level sender | 34, 220 ohm pull-up to 3.3 V, sender to ground |
| CAN TX / RX | 21 / 22, to a 3.3 V transceiver such as the SN65HVD230 |

GPIO 16 and 17 are taken by the PSRAM on WROVER modules; pick other pins there.

The example sender is 10 ohm full, 180 ohm empty. At 10 ohm the pin is at about 0.14 V, close to
the bottom of what the ESP32 ADC reads well. For a sender that goes lower, change the front end
instead of trusting the last few percent.

This is logic-level firmware only. Inputs from a vehicle need their own protection (optocouplers or
dividers, clamps, a proper supply) in front of these pins.

## Test without a transceiver

Self-test mode is on by default: the CAN controller receives its own frames and needs no other
node. Jumper GPIO 21 to GPIO 22, flash, and the log counts good and bad frames. Ground an input pin
to see its bit change.

For a real bus, turn off `BRIDGE_SELF_TEST` in menuconfig and connect a transceiver. The bus needs
120 ohm at its two ends only.

## Build

```
idf.py set-target esp32
idf.py build flash monitor
```

Host tests (gcc and make):

```
cd tests
make
```

## License

MIT
