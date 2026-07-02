# RP2040 as a 1-Wire Slave — From Zero to Working

Nobody has documented this end-to-end on the internet (as of mid-2026). Here's how we did it.

---

## 1. Why a 1-Wire Slave Is Hard

1-Wire is an asymmetric protocol. The **master** controls all timing — it decides when slots start and end. The **slave** must:

- Detect a RESET pulse (line low ≥ 480 µs) within a few microseconds
- Respond with a PRESENCE pulse within a 15–60 µs window after RESET release
- Sample each write-slot bit at roughly 15 µs into the slot
- **Respond to read slots within ~ 2–3 µs** of the master starting the slot

That last point is the hard one. If the slave misses the window, the master reads a 1 instead of a 0, or vice versa. At 1 MHz sampling (the DSLogic we used for validation), that's a 1–3 sample window.

Most microcontrollers can handle this with hardware peripherals or interrupts. But we imposed a hard constraint: **bit-bang only, no PIO, no hardware 1-Wire peripheral**. Just a GPIO and a tight loop.

## 2. Electrical Setup

1-Wire uses a single data line with a pull-up resistor. Devices communicate by pulling the line low (open-drain). **No device ever drives the line high** — the resistor does that.

```
3.3V
 │
 ├── 4.7 kΩ pull-up resistor
 │
 ├── ESP32 GPIO 5  (master)
 ├── RP2040 GPIO 5  (slave)
 │
GND (shared between all devices)
```

On the RP2040, open-drain is emulated by switching the GPIO between two modes:

```c
// Release the line (high-impedance — pull-up brings it high)
gpio_set_dir(OW_PIN, GPIO_IN);

// Drive the line low
gpio_set_dir(OW_PIN, GPIO_OUT);
gpio_put(OW_PIN, 0);
```

**Never** set the pin to OUTPUT + HIGH. That would drive 3.3 V onto the bus, and if another device is pulling low simultaneously, you get a short circuit.

## 3. The State Machine

A 1-Wire slave has these phases:

```
IDLE
  │
  └── line low > 400 µs ──► RESET detected
                                │
                                └── line goes high ──► wait 35 µs (PRESENCE gap)
                                                          │
                                                          └── pull low 120 µs (PRESENCE pulse)
                                                                    │
                                                                    └── release ──► WAIT FOR COMMAND
                                                                                        │
                                                                         ┌──────────────┘
                                                                         │
                                                                   For each of 8 bits:
                                                                         │
                                                                   wait for falling edge
                                                                   wait 15 µs (sample point)
                                                                   read line: low=0, high=1
                                                                   wait for rising edge
                                                                         │
                                                                         └── byte complete
                                                                              │
                                                                         ┌────┴────┐
                                                                         │         │
                                                                      0x33      0xCC
                                                                   READ ROM   SKIP ROM
                                                                         │         │
                                                                         │    listen for
                                                                         │    next byte
                                                                         │
                                                              TRANSMIT ROM ID
                                                              (64 read slots)
                                                                         │
                                                                         └── IDLE
```

## 4. The Critical Bug We Discovered

Our first implementation used a **fully non-blocking state machine** — each call to `ow_slave_poll()` did one tiny step and returned. This worked perfectly for RESET, PRESENCE, and reading command bytes.

It failed catastrophically for transmitting the ROM ID.

**Why non-blocking TX fails:**

During read slots (slave → master), the master initiates each slot by pulling the line low for 1–15 µs, then releases. The slave must pull low (for a 0) or stay released (for a 1) **within ~ 2–3 µs** of the master's falling edge.

With a non-blocking poll loop:

```
Poll N:   detect falling edge, t_ref = now
          return to main loop  ←── delay here!
Poll N+1: now - t_ref >= 3µs, start driving
```

The delay between Poll N and Poll N+1 is unpredictable — it depends on what `main()` does between calls. If the main loop does a `time_us_64()` call and an `if` check, that's ~ 0.5 µs. But if it does a `gpio_put(LED, ...)` (which can take several µs), you miss the window.

**The fix: blocking TX.**

For the ROM ID transmission phase, we switched to a blocking approach. The entire 64-bit transmission happens inside a single `ow_slave_poll()` call, using `busy_wait_us()` for timing:

```c
static void tx_rom_id(void) {
    for (int byte_idx = 0; byte_idx < 8; byte_idx++) {
        uint8_t val = ROM_ID[byte_idx];
        for (int bit = 0; bit < 8; bit++) {
            // Wait for master to start the read slot
            while (line_high());  // wait for falling edge

            // Let master finish its brief (1-15 µs) low pulse
            busy_wait_us(3);

            if ((val >> bit) & 1) {
                // bit == 1: do nothing, line floats high
            } else {
                // bit == 0: pull low and hold
                drive_low();
                busy_wait_us(40);
                release();
            }

            // Wait for slot to end before next iteration
            while (line_low());
        }
    }
}
```

This eliminates all inter-poll latency. The CPU spins inside `tx_rom_id()` until all 64 bits are transmitted, then returns.

**The RESET/PRESENCE/command phases remain non-blocking** — they don't have the same microsecond-deadline constraint, and keeping them non-blocking allows the main loop to blink an LED or feed a watchdog.

## 5. Complete Firmware Architecture

```
pico-firmware/
├── onewire_slave.h     # Public API
├── onewire_slave.c     # State machine + blocking TX
├── rom_id.h            # Hardcoded 64-bit ROM ID with CRC-8
├── main.c              # Entry point: heartbeat LED + poll loop
└── CMakeLists.txt      # pico-sdk build
```

### 5.1 ROM ID

Every 1-Wire device needs a unique 64-bit ID:

```c
static const uint8_t ROM_ID[8] = {
    0x28,  // Family code (DS18B20-compatible)
    0xAA,  // Serial [0]
    0x79,  // Serial [1]
    0x97,  // Serial [2]
    0x14,  // Serial [3]
    0x14,  // Serial [4]
    0x02,  // Serial [5]
    0xCB   // CRC-8 over bytes 0-6 (Dallas polynomial 0x8C)
};
```

The CRC-8 must be computed correctly. Use this Python snippet to verify:

```python
def crc8_dallas(data):
    crc = 0
    for byte in data:
        for _ in range(8):
            mix = (crc ^ byte) & 0x01
            crc >>= 1
            if mix: crc ^= 0x8C
            byte >>= 1
    return crc & 0xFF

rom = bytes([0x28, 0xAA, 0x79, 0x97, 0x14, 0x14, 0x02])
print(f"CRC: 0x{crc8_dallas(rom):02X}")  # → 0xCB
```

### 5.2 Poll Loop

`main.c` is minimal — just poll the state machine in a tight loop:

```c
int main(void) {
    stdio_init_all();
    ow_slave_init();

    while (true) {
        ow_slave_poll();
    }
}
```

Any work done in `main()` between poll calls adds latency. Keep it light. The heartbeat LED check should be infrequent (we used 500 ms).

### 5.3 Key Timing Constants

```c
#define RESET_THRESHOLD_US   400   // low > this = RESET (spec: 480, margin: 400)
#define PRESENCE_GAP_US      35    // wait after RESET release (spec: 15–60)
#define PRESENCE_LOW_US      120   // hold PRESENCE (spec: 60–240)
#define SLOT_SAMPLE_US       15    // sample write-slot bit at this point
#define READ_RESP_DELAY_US   3     // let master finish its read-init pulse
#define READ_0_HOLD_US       40    // hold low for READ-0 (spec: ≥15)
```

Aim for the **middle** of each timing window. This gives maximum tolerance for both the slave's poll latency and the master's timing variation.

## 6. Building & Flashing

### Prerequisites

The Homebrew ARM GCC (`brew install arm-none-eabi-gcc`) **does not include newlib**, which the pico-sdk needs. Use ARM's official toolchain instead:

```bash
# Download ARM toolchain (includes newlib + nosys.specs)
curl -LO 'https://developer.arm.com/-/media/Files/downloads/gnu/15.2.rel1/binrel/arm-gnu-toolchain-15.2.rel1-darwin-arm64-arm-none-eabi.tar.xz'
tar xf arm-gnu-toolchain-*.tar.xz

# Clone pico-sdk
git clone https://github.com/raspberrypi/pico-sdk.git --depth 1

# Install OpenOCD for flashing
brew install openocd cmake
```

### Build

```bash
export PATH="$(pwd)/arm-gnu-toolchain-*/bin:$PATH"
export PICO_SDK_PATH="$(pwd)/pico-sdk"

cd pico-firmware
mkdir build && cd build
cmake .. -DPICO_SDK_PATH=$PICO_SDK_PATH
make -j4
```

### Flash (via Debug Probe)

```bash
openocd -f interface/cmsis-dap.cfg -f target/rp2040.cfg \
  -c "adapter speed 5000" \
  -c "program onewire_slave.elf verify reset exit"
```

## 7. Testing & Validation

We used a DSLogic logic analyzer with DSView's Web API to validate every bit on the bus. The test pipeline:

```python
# 1. Capture 5 seconds of bus traffic
csv = dsview.capture_and_download(5)

# 2. Parse compressed CSV into signal transitions
transitions = parse_compressed_csv(csv, channel=0)

# 3. Decode 1-Wire protocol
transactions = decode(transitions)

# 4. Validate timing against 1-Wire spec
for txn in transactions:
    report = validate_transaction(txn)
```

What we verified:
- RESET low ≥ 480 µs ✓
- PRESENCE gap 15–60 µs ✓
- PRESENCE low 60–240 µs ✓
- All 64 ROM ID bits correct ✓
- CRC-8 matches ✓

## 8. Lessons Learned

1. **Blocking TX, non-blocking RX.** The slave's response window is too tight for a pure non-blocking state machine. Block during ROM ID transmission. Non-block everywhere else.

2. **Homebrew ARM GCC is incomplete.** Use ARM's official toolchain for bare-metal projects. The missing newlib/nosys.specs will waste hours.

3. **Validate with a logic analyzer.** You cannot debug 1-Wire timing with `printf`. A $50 DSLogic clone with compressed CSV export is the minimum viable tool.

4. **Aim for the middle of timing windows.** Not the edge. Master timing varies, and 1 MHz sampling adds ±1 µs granularity.

5. **Never drive the 1-Wire line high.** Output + LOW = pull low. Input = release. That's it. Driving high creates bus contention.

6. **The poll() function must be called at MHz speed.** Any work between poll() calls adds latency to edge detection. Do everything inside poll() or in slow, infrequent batches outside it.
