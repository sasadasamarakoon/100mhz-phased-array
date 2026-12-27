# 100 MHz two-element phased array

[Build and operation manual (PDF)](docs/manual.pdf) · [Design presentation (PPTX)](docs/project.pptx) · [AVR firmware](firmware/main.c)

Three relays switch coaxial delay lines to change the relative phase between two antenna elements. On power-up, an ATmega328P tries all eight relay combinations and holds the one with the highest average received signal strength (RSSI). A push button or serial command lets you compare states manually.

![Two dipoles feed a combiner and receiver. The controller reads RSSI and switches the delay network.](docs/diagrams/receive-path.svg)

The diagram shows the receive path conceptually. One dipole serves as the phase reference. Switching coaxial delay into the other path changes how the signals add at the combiner.

## Run a receive scan

Connect the receiver's analog RSSI output to **PC0 / ADC0**. The firmware assumes higher voltage means a stronger signal and uses an external ADC reference. Check the board's AREF wiring and effective CPU clock before testing.

Open a serial terminal at **9600 baud, 8N1** and reset the controller. The terminal prints a reading for each state, followed by the winning state. If two readings tie for the highest average, the lower state number wins.

![For each state, wait 15 ms for the relays and 5 ms for RF, then average 16 ADC samples and compare with the best reading.](docs/diagrams/scan.svg)

### Serial commands and button

| Input | Result |
| --- | --- |
| `A` or `AUTO` | Repeat the full scan and select the strongest state. |
| `0` through `7` | Apply one state and measure it again. |
| `STATUS` | Print the active state and its last reading. |
| Button on PD7, active low | Advance one state, wrapping from 7 to 0. |

Commands accept upper or lower case and end with CR or LF. Wait for a scan to finish before sending the next command. RSSI values are raw ADC counts. The controller holds its selection until another command, button press or reset.

## Reading a relay state

The state number is a three-bit mask. Add the weights of the active relays to get the state number.

![Relay outputs for states 0 through 7, highlighting state 5 with R1 and R3 on.](docs/diagrams/relay-states.svg)

| Relay | Output | Weight |
| --- | --- | ---: |
| R1 | PD2 | 1 |
| R2 | PD3 | 2 |
| R3 | PD4 | 4 |

For example, sending `5` activates R1 and R3 and leaves R2 off. In the [firmware](firmware/main.c), the three bits map to PD2 through PD4. Use this mapping when checking the board. The beam directions listed on slide 10 depend on the physical feed network and antenna spacing.

## How phase changes the pattern

With two equally driven elements spaced a quarter wavelength apart, changing the relative phase shifts the peak from broadside toward the array axis. At 100 MHz, this example spacing is about 75 cm.

![Ideal array power at relative phases of 0, minus 45 and minus 90 degrees. The peak moves from broadside toward the right along the array axis.](docs/diagrams/array-factor.svg)

These theoretical plots use the array factor from slide 5 of the [design presentation](docs/project.pptx). The radius is normalized power on a linear scale. The angle θ starts at 0° along the array axis, and δ is the relative feed phase.

$$
P(\theta) = \cos^2\!\left(\frac{(\pi/2)\cos\theta + \delta}{2}\right)
$$

The model assumes isotropic elements and omits the dipole pattern, cable losses and mutual coupling. To associate a relay state with a direction, measure the response of the assembled array.

## Build the firmware

Use AVR GCC, avr-libc and AVR Binutils from the repository root. No Arduino core is required. The example assumes an **8 MHz** CPU clock. Use `16000000UL` for a board running at **16 MHz**. Check the oscillator and clock divider first. Defining `F_CPU` does not change the hardware clock.

```sh
avr-gcc -mmcu=atmega328p -DF_CPU=8000000UL -std=gnu11 -Os -Wall -Wextra -o controller.elf firmware/main.c
avr-objcopy -O ihex -R .eeprom controller.elf controller.hex
avr-size controller.elf
```

For a USBasp ISP programmer, write the resulting image with AVRDUDE.

```sh
avrdude -c usbasp -p m328p -U flash:w:controller.hex:i
```

## Verification

Both clock configurations compiled with AVR GCC 7.3.0 and warnings treated as errors. Hardware operation and radiation patterns remain unverified.

For a bench check, send `0`, `1`, `2`, `4` and `7` to test all outputs off, each relay individually and all outputs on. Then send `AUTO` and compare the selected state with the eight printed readings. Use `STATUS` to confirm the selection.
