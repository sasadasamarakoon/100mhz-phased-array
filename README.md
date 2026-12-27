<h1 align="center">100 MHz Phased Array</h1>

<p align="center"><strong>Two dipoles · Three switched delay lines · Eight relay states</strong></p>

<p align="center">
  <a href="docs/manual.pdf">Build manual (PDF)</a> &nbsp; · &nbsp;
  <a href="docs/project.pptx">Design slides (PPTX)</a> &nbsp; · &nbsp;
  <a href="firmware/main.c">AVR source code</a>
</p>

![Two dipoles feed a combiner and receiver. The ATmega328P reads RSSI and switches the delay network.](docs/diagrams/receive-path.svg)

This two-element antenna uses relays to change the length of one coaxial signal path. The added delay changes how the signals from the two dipoles combine at the receiver.

On startup, the **ATmega328P** tries all eight relay combinations. It selects the one with the highest average received signal strength (RSSI) and holds it until you change states, request another scan or reset the controller.

> **Project status** — Firmware builds verified at 8 MHz and 16 MHz. Bench testing and radiation pattern measurements are still pending.

[Hardware](#hardware) · [Build and flash](#build-and-flash) · [First scan](#first-scan) · [Relay states](#relay-states) · [Array theory](#array-theory)

## Hardware

Use the [build manual](docs/manual.pdf) for the antenna assembly and power connections. The table follows the pin assignments in [main.c](firmware/main.c).

| ATmega328P pin | Connection | Function |
| --- | --- | --- |
| PD2, PD3, PD4 | Relay drivers R1, R2, R3 | A high output selects the corresponding delay line. |
| PC0 / ADC0 | Receiver RSSI output | Higher voltage must indicate a stronger signal. |
| PD7 | Push button to ground | The internal pull-up keeps the input high until pressed. |
| PD0 / RXD, PD1 / TXD | Serial adapter TX, RX | Connect TX to RX in both directions and share ground. |
| AREF | External ADC reference | The firmware assumes the board connects AREF to VCC. |

## Build and flash

Install AVR GCC, avr-libc, AVR Binutils and AVRDUDE. The firmware runs directly on the ATmega328P without the Arduino core.

**1. Check the CPU clock.** Confirm the oscillator and clock divider before compiling. The example uses 8 MHz. For 16 MHz, replace `8000000UL` with `16000000UL`. The `F_CPU` setting controls timing calculations and leaves the hardware clock unchanged.

**2. Compile from the repository root.** These commands generate the firmware image and report memory use.

```sh
avr-gcc -mmcu=atmega328p -DF_CPU=8000000UL -std=gnu11 -Os -Wall -Wextra -Werror -o controller.elf firmware/main.c
avr-objcopy -O ihex -R .eeprom controller.elf controller.hex
avr-size controller.elf
```

**3. Program the controller.** With a USBasp connected to the ISP header, write the image using AVRDUDE.

```sh
avrdude -c usbasp -p m328p -U flash:w:controller.hex:i
```

## First scan

Open a serial terminal at **9600 baud, 8N1** and reset the controller. Watch for eight state readings followed by the selected state. If two states tie for the highest average, the lower state number wins.

![For each state, wait 15 ms for relay settling and 5 ms for RF settling, then average 16 samples and compare with the best reading.](docs/diagrams/scan.svg)

### Controls

Send one command per line using CR or LF. Commands are case-insensitive. Wait for the scan to finish before sending another command.

| Input | Action |
| --- | --- |
| `AUTO` or `A` | Scan all eight states again and select the strongest. |
| `0`–`7` | Switch to a specific state and take a fresh reading. |
| `STATUS` | Print the current state and its last recorded reading. |
| Button press | Advance one state, wrapping from 7 to 0. |

For example, sending `5` and then `STATUS` could produce the following output. The example value of 642 represents raw ADC counts.

```text
[Serial] State 5 (R1=ON , R2=off, R3=ON)  |  RSSI = 642
State 5 (R1=ON , R2=off, R3=ON)  |  RSSI = 642
```

## Relay states

Each relay contributes one bit to the state number. **R1 adds 1, R2 adds 2 and R3 adds 4.** State 5 therefore switches on R1 and R3 while leaving R2 off.

![All eight combinations of R1, R2 and R3, highlighting state 5.](docs/diagrams/relay-states.svg)

### Bench checks

| Send | Expected result |
| --- | --- |
| `0` then `7` | All relay outputs go low, then all go high. |
| `1`, `2`, `4` in sequence | Only R1, then only R2, then only R3 activates. |
| `AUTO` then `STATUS` | The reported state matches the highest average from the scan. |

## Array theory

How does a delay change the direction of peak response? In this example, two equal-amplitude elements sit a quarter wavelength apart, about **75 cm at 100 MHz**. As the relative phase changes from 0° to −90°, the peak moves from broadside toward the array axis.

![Theoretical power patterns for phase offsets of 0, minus 45 and minus 90 degrees.](docs/diagrams/array-factor.svg)

The plots show **normalized power** on a linear radial scale. The angle θ starts along the array axis, and δ is the relative feed phase. For this spacing, the array factor on slide 5 of the [design presentation](docs/project.pptx) gives

$$
P(\theta) = \cos^2\!\left(\frac{(\pi/2)\cos\theta + \delta}{2}\right)
$$

The model assumes isotropic elements and omits cable losses, the dipole pattern and mutual coupling. The beam directions on slide 10 depend on the physical feed network and element spacing. Measure the assembled array to map each relay state to a direction.
