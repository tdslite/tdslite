# Tested hardware

Before each release, the [verification sketches](https://github.com/tdslite/tdslite/tree/main/tests/sketches) must run stable for at least three days straight on this hardware:

| Board                   | Sketch                                                                                            |
| ----------------------- | ------------------------------------------------------------------------------------------------- |
| Arduino Mega            | [Arduino sketch](https://github.com/tdslite/tdslite/blob/main/tests/sketches/arduino/arduino.cpp) |
| Arduino Nano            | Arduino sketch                                                                                    |
| Arduino Uno             | Arduino sketch                                                                                    |
| Arduino Uno WiFi Rev. 2 | ESP sketch (its WiFiNINA variant)                                                                 |
| Arduino Portenta H7     | Arduino sketch                                                                                    |
| NodeMCU-32 (ESP32S)     | [ESP sketch](https://github.com/tdslite/tdslite/blob/main/tests/sketches/esp/esp.cpp)             |
| NodeMCU V3 (ESP8266MOD) | ESP sketch                                                                                        |

## Built in CI

On every pull request, CI also compiles the sketches for these PlatformIO boards:

- **AVR:** `nanoatmega328`, `uno`, `megaatmega1280`, `megaatmega2560`, `miniatmega328`, `micro`, `yun`, `nanoatmega328new`, `pro8MHzatmega328`, `ethernet`
- **ESP:** `nodemcu-32s`, `nodemcuv2`
- **RP2040:** `nanorp2040connect`
- **nRF52:** `nano33ble`, `nicla_sense_me`
- **STM32:** `portenta_h7_m4`, `portenta_h7_m7`
- **SAMD:** `zero`
- **megaAVR:** `uno_wifi_rev2`

and runs a test firmware on a simulated Arduino Uno and in QEMU for ESP32.

## ESPHome component

The [`sql_server` component](https://tdslite.github.io/tdslite/latest/how-to/esphome/index.md) has run on:

| Board                                                 | Frameworks       | Checked                                                                                                                                                                                                                                                                          |
| ----------------------------------------------------- | ---------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| ESP32-D0WDQ6 (rev. 1), 4 MB flash, Wi-Fi (two boards) | ESP-IDF, Arduino | Every claim of the guide, its examples, TLS against SQL Server 2025 (expired and not yet valid certificates rejected), limits, stress, and a 45-minute soak test: 26,984 inserts while the server killed the session 60 times, at most one request lost per kill, no heap growth |

The on-device tests are in [`extras/esphome`](https://github.com/tdslite/tdslite/tree/main/extras/esphome#on-real-hardware).

## Help this list grow

You can donate hardware, or a few bucks, to get more boards tested. See [the contributing guide](https://github.com/tdslite/tdslite/blob/main/CONTRIBUTING.md).
