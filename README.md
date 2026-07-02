# pico-1wire-slave

Bit-banged 1-Wire slave for Raspberry Pi Pico (RP2040).

Responds to READ ROM (`0x33`) and SKIP ROM (`0xCC`) with a hardcoded 64-bit ROM ID. No PIO, no hardware peripheral — just a GPIO and a tight polling loop.

## Quick Start

### Wiring

```
3.3V ──┬── 4.7kΩ ──┬────── 1-Wire bus
       │            │
       │      Pico GPIO 5
       │
      GND ────────── Pico GND
```

### Build

```bash
# Prerequisites: ARM toolchain + pico-sdk
export PATH="/path/to/arm-gnu-toolchain/bin:$PATH"
export PICO_SDK_PATH="/path/to/pico-sdk"

mkdir build && cd build
cmake .. -DPICO_SDK_PATH=$PICO_SDK_PATH
make -j4
```

### Flash

```bash
openocd -f interface/cmsis-dap.cfg -f target/rp2040.cfg \
  -c "adapter speed 5000" \
  -c "program onewire_slave.elf verify reset exit"
```

## ROM ID

| Byte | Value | Field |
|------|-------|-------|
| 0 | `0x28` | Family code (DS18B20-compatible) |
| 1–6 | `AA 79 97 14 14 02` | Serial number |
| 7 | `0xCB` | CRC-8 (Dallas) |

Change `rom_id.h` to set your own ID. Recompute the CRC-8 over bytes 0–6.

## Timing

| Parameter | Value | Spec |
|-----------|-------|------|
| RESET threshold | 400 µs | ≥ 480 µs |
| PRESENCE gap | 35 µs | 15–60 µs |
| PRESENCE low | 120 µs | 60–240 µs |
| Write-slot sample | 15 µs | — |
| Read-0 hold | 40 µs | ≥ 15 µs |

All timing constants are in `onewire_slave.c` as `#define` macros.

## How It Works

The slave has two modes:

1. **Non-blocking** (RESET, PRESENCE, command read): each call to `ow_slave_poll()` does one micro-step and returns. The main loop stays responsive.
2. **Blocking** (ROM ID transmit): all 64 read-slots are handled inside a single `ow_slave_poll()` call using `busy_wait_us()`. This eliminates inter-poll latency and meets the 2–3 µs response deadline.

See [GUIDE.md](GUIDE.md) for the full story.
