# RP2350-PiZero PSRAM test

Bare-metal pico-sdk firmware that detects and full-region tests the
external QSPI PSRAM chip on a [Waveshare RP2350-PiZero](https://www.waveshare.com/wiki/RP2350-PiZero)
board with a PSRAM chip soldered onto its (normally unpopulated) PSRAM pad.

Prints results over the native USB CDC serial port at boot:

```
=== RP2350-PiZero PSRAM test ===
CS pin: GPIO47
Detected PSRAM size: 8388608 bytes (8 MB)
Running full-region write/readback test (2097152 words)...
RESULT: PASS - 8388608 bytes verified, 0 errors.
```

## Hardware

- Board: Waveshare RP2350-PiZero (RP2350B chip, 48 GPIOs)
- PSRAM CS: **GPIO47** — confirmed from the official schematic (net
  `PSRAM_CS`, 10K pull-up, RP2350 QMI CS1). Not documented on the wiki
  page itself.
- PSRAM chip: APS6404L-compatible 8-pin QSPI PSRAM, sharing the
  `QSPI_SD0-3`/`QSPI_SCLK` bus with the onboard flash (separate chip
  select — this is the standard RP2350 QMI two-chip-select design used
  by e.g. Pimoroni's Pico Plus 2 and Adafruit's Feather RP2350, which
  also use GPIO47).
- **The stock board ships with the PSRAM pad unpopulated.** This only
  works if a chip has actually been soldered on.

## Build

Requires a full ARM GCC toolchain with C++ headers (Ubuntu's
`gcc-arm-none-eabi` package is missing `libstdc++` headers as of 24.04 —
use the [xPack ARM GNU toolchain](https://github.com/xpack-dev-tools/arm-none-eabi-gcc-xpack)
or the official Arm GNU Toolchain release instead) and
[pico-sdk](https://github.com/raspberrypi/pico-sdk) >= 2.2.0.

```sh
export PICO_SDK_PATH=/path/to/pico-sdk
mkdir build && cd build
cmake -G Ninja ..
ninja
```

Produces `psram_test.uf2`. Flash by holding BOOTSEL, plugging in, and
copying the `.uf2` onto the `RP2350` mass-storage drive that appears.

## Why the board definition matters

`PICO_BOARD=pico2` (the default Pico 2 board) sets `PICO_RP2350A=1`,
which sets `NUM_BANK0_GPIOS=30`. RP2350-PiZero uses the RP2350**B**
variant (48 GPIOs), so `gpio_set_function(47, ...)` goes out of bounds
under that board definition and locks up the chip. This project uses
`PICO_BOARD=weact_studio_rp2350b_core`, a generic RP2350B board def that
gets the GPIO count right.

## Why the QMI code is structured the way it is

Configuring PSRAM on RP2350 means poking the QMI peripheral's
"direct mode" registers directly (there's no high-level SDK API for it
in pico-sdk 2.2.0). This has two sharp edges that will silently hang the
whole chip (not just a fault — the USB stack dies too, so you won't even
see a crash message over serial) if you get them wrong:

1. **QMI direct mode disables the flash XIP memory mapping** while
   active. Any code that runs during that window — including the
   function doing the register pokes itself — must live in RAM, not
   flash, or the CPU hangs trying to fetch its next instruction. This
   project marks the relevant functions `__no_inline_not_in_flash_func`.

2. Less obviously: **any call to a normal flash-resident library
   function during that window also hangs**, even indirectly. Timeout
   loops here use a pure spin-count instead of `time_us_64()` (a normal
   SDK library call) for exactly this reason. The 64-bit division needed
   to compute PSRAM timing parameters (`1e15 / clock_hz`, since
   Cortex-M33 has no hardware 64-bit divide) is computed *before*
   re-entering direct mode, not during it.

A working single-file structure (detect phase and config phase each in
their own `save_and_disable_interrupts()`/`restore_interrupts()` scope,
everything in one translation unit) was found by bisection — see git
history for the debugging trail. A functionally-identical version split
into a separate driver `.c` file with an `extern` declaration
reproducibly hung the board even with all of the above fixed; suspected
linker veneer interaction, never fully root-caused (no SWD probe on hand
to inspect the stuck program counter). Kept as one file to sidestep it.

Register-poke sequence adapted from
[`earlephilhower/arduino-pico`](https://github.com/earlephilhower/arduino-pico)'s
`cores/rp2040/psram.cpp`, itself derived from MicroPython's RP2 port.
