/**
 * onewire_slave.c — Bit-banged 1-Wire slave for RP2040.
 *
 * Standard-speed. GPIO 5. Open-drain emulation.
 *
 * RESET/PRESENCE/command: non-blocking state machine.
 * ROM TX: fully blocking (all 64 bits transmitted in one go after
 *         the command byte is received).
 */

#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/gpio.h"
#include "onewire_slave.h"
#include "rom_id.h"

/* ── configuration ─────────────────────────────────────────────────── */

#define OW_PIN               5

#define RESET_THRESHOLD_US   400
#define PRESENCE_GAP_US      35
#define PRESENCE_LOW_US      120
#define SLOT_SAMPLE_US       15
#define READ_RESP_DELAY_US   3
#define READ_0_HOLD_US       40
#define SLOT_TIMEOUT_US      250

/* ── line helpers ──────────────────────────────────────────────────── */

static inline bool line_high(void)   { return gpio_get(OW_PIN); }
static inline bool line_low(void)    { return !gpio_get(OW_PIN); }

static inline void release(void) {
    gpio_set_dir(OW_PIN, GPIO_IN);
}

static inline void drive_low(void) {
    gpio_set_dir(OW_PIN, GPIO_OUT);
    gpio_put(OW_PIN, 0);
}

/* ── blocking read/write primitives (for TX phase) ─────────────────── */

/** Wait for a falling edge with timeout. Returns true on success. */
static bool wait_falling(uint64_t timeout_us) {
    uint64_t t0 = time_us_64();
    while (line_high()) {
        if (time_us_64() - t0 > timeout_us) return false;
    }
    return true;
}

/** Read one write-slot bit from the master (blocking). */
static int read_cmd_bit(void) {
    // Wait for falling edge
    if (!wait_falling(SLOT_TIMEOUT_US)) return -1;
    // Wait until sample point
    busy_wait_us(SLOT_SAMPLE_US);
    int bit = line_high() ? 1 : 0;
    // Wait for slot to end (line high)
    uint64_t t0 = time_us_64();
    while (line_low()) {
        if (time_us_64() - t0 > SLOT_TIMEOUT_US) break;
    }
    return bit;
}

/** Transmit one read-slot bit to the master (blocking). */
static void tx_read_bit(int bit) {
    // Wait for falling edge (master initiates read slot)
    if (!wait_falling(SLOT_TIMEOUT_US)) return;
    // Let master finish its brief low pulse
    busy_wait_us(READ_RESP_DELAY_US);

    if (bit == 0) {
        drive_low();
        busy_wait_us(READ_0_HOLD_US);
        release();
    }
    // For bit == 1: do nothing, line floats high

    // Wait for slot to end (line high), then a bit more for recovery
    uint64_t t0 = time_us_64();
    while (line_low()) {
        if (time_us_64() - t0 > SLOT_TIMEOUT_US) break;
    }
}

/* ── blocking: transmit entire ROM ID ──────────────────────────────── */

static void tx_rom_id(void) {
    for (int byte_idx = 0; byte_idx < 8; byte_idx++) {
        uint8_t val = ROM_ID[byte_idx];
        for (int bit = 0; bit < 8; bit++) {
            tx_read_bit((val >> bit) & 1);
        }
    }
}

/* ── state machine ─────────────────────────────────────────────────── */

typedef enum {
    ST_IDLE,
    ST_RESET_LOW,
    ST_PRESENCE_GAP,
    ST_PRESENCE_LOW,
    ST_CMD_FALL,     // wait for falling edge (start of command slot)
    ST_CMD_SAMPLE,   // wait for sample point, then read bit
    ST_CMD_RISE,     // wait for slot to end
} ow_state_t;

static ow_state_t state;
static uint64_t   t_ref;
static int        bit_count;
static uint8_t    cmd_byte;

/* ── init ──────────────────────────────────────────────────────────── */

void ow_slave_init(void) {
    gpio_init(OW_PIN);
    gpio_set_dir(OW_PIN, GPIO_IN);
    gpio_pull_up(OW_PIN);

    state     = ST_IDLE;
    bit_count = 0;
    cmd_byte  = 0;
    t_ref     = 0;
}

/* ── poll ──────────────────────────────────────────────────────────── */

void ow_slave_poll(void) {
    bool high = line_high();
    uint64_t now = time_us_64();

    switch (state) {

    case ST_IDLE:
        if (line_low()) {
            t_ref = now;
            state = ST_RESET_LOW;
        }
        break;

    case ST_RESET_LOW:
        if (high) {
            if (now - t_ref >= RESET_THRESHOLD_US) {
                t_ref = now;
                state = ST_PRESENCE_GAP;
            } else {
                state = ST_IDLE;
            }
        }
        break;

    case ST_PRESENCE_GAP:
        if (now - t_ref >= PRESENCE_GAP_US) {
            drive_low();
            t_ref = now;
            state = ST_PRESENCE_LOW;
        }
        break;

    case ST_PRESENCE_LOW:
        if (now - t_ref >= PRESENCE_LOW_US) {
            release();
            bit_count = 0;
            cmd_byte  = 0;
            state     = ST_CMD_FALL;
        }
        break;

    case ST_CMD_FALL:
        if (line_low()) {
            t_ref = now;
            state = ST_CMD_SAMPLE;
        }
        break;

    case ST_CMD_SAMPLE:
        if (now - t_ref >= SLOT_SAMPLE_US) {
            int bit = line_high() ? 1 : 0;
            cmd_byte |= (bit << bit_count);
            bit_count++;

            if (bit_count >= 8) {
                // Full command byte received.
                // BLOCKING: transmit ROM ID inside this poll() call.
                // Wait for current slot to end first.
                uint64_t t0 = time_us_64();
                while (line_low()) {
                    if (time_us_64() - t0 > SLOT_TIMEOUT_US) break;
                }
                // Now transmit all 8 bytes.
                tx_rom_id();
                // Done. Go idle.
                cmd_byte  = 0;
                bit_count = 0;
                state     = ST_IDLE;
            } else {
                state = ST_CMD_RISE;
            }
        }
        break;

    case ST_CMD_RISE:
        if (high) {
            state = ST_CMD_FALL;
        }
        break;

    default:
        state = ST_IDLE;
        break;
    }
}
