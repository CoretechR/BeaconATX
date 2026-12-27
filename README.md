# BeaconATX - Front-Panel LED Controller

![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)
![Microcontroller](https://img.shields.io/badge/MCU-RP2040-red.svg)

<img src="images/UI.png" width="600">

## Overview

I was getting annoyed by my PC's power LED blinking at night, so I came up with this over-engineered solution. Using this hardware and firmware, you can take control of the power LED on your PC, making it light up in whatever pattern and brightness you like. This repository includes a custom circuit board, RP2040 firmware and a small web configurator for the front-panel power LED.
BeaconATX reads the motherboard power-state signal and drives an LED with passthrough or several animated patterns.

<img src="images/concept.png" width="600">

When connected over USB, the board appears as a network device and serves its configurator at:

- `http://192.168.42.1/`
- `http://beacon.atx/`


## Features

- Compact PCB fits any standard mainboard
- Separate on and standby settings
- Passthrough, solid, breathing, triangle, heartbeat, candle, and sonar patterns
- Adjustable brightness
- Live previews and smooth 250 ms pattern crossfades
- Settings stored in RP2040 flash
- Web-based factory reset and BOOTSEL reboot
- USB NCM networking with DHCP and a small DNS server

## Hardware

<img src="images/PCB.JPG" width="600">

| Signal | RP2040 pin | Purpose |
| --- | --- | --- |
| `E_POWERSTATE` | GPIO8 | Active-low, motherboard power input |
| `A_PWM_LED` | GPIO18 | 12-bit PWM output for an active-high MOSFET driver |

The 2-layer circuit board includes the RP2040, a optocoupler-isolated input and a MOSFET-driven output. 
BeaconATX disables its internal pulls on this input.
The motherboard USB header must provide standby power for the controller and
USB network interface.

## Building

Build with CMake and the Raspberry Pi Pico SDK for an RP2040.

```bat
cmake -S . -B build -G "Ninja"
cmake --build build
```

The build produces `build\beacon_atx.uf2` along with ELF, BIN, and HEX images.
The same build can be run through the Raspberry Pi Pico VS Code extension.

TinyUSB is included in `third_party/tinyusb`; the build uses the Pico SDK's
lwIP HTTP server to serve the files in `html`.

## Flashing

1. Hold the RP2040 **BOOTSEL** button while plugging in the board.
2. Copy `build\beacon_atx.uf2` to the mounted RP2040 drive.
3. Connect the board to the PC with a USB data cable.
4. Open `http://192.168.42.1/` in a browser.

Firmware updates may also be started from the configurator. When BOOTSEL mode
is requested, the configurator disconnects and the board exposes its flash
drive again.

## Configuration

Previewing a pattern changes it immediately on the LED without changing the
saved settings. Selecting **Save settings** writes the current on and standby
configuration to flash.

BeaconATX stores settings in the final two flash sectors using alternating,
checksummed records. Invalid or interrupted writes are detected at startup,
and a valid previous record is used when possible.

## Disclosure about AI Usage

The firmware is based on [Pico.Lab](https://github.com/CoretechR/PicoLab), heavily modified to fit this new purpose using an LLM. I valified the output, but I'd call this vibe-coded. The PCB design was done by myself.

## License

This project is licensed under the **GPL-3.0 License** - see the [LICENSE](LICENSE) file for details.
Copyright © 2026 Maximilian Kern.