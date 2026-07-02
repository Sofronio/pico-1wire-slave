#ifndef ONEWIRE_SLAVE_H_
#define ONEWIRE_SLAVE_H_

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 1-Wire slave state machine.
 *
 * Bit-banged on a single GPIO.  Standard speed only.  No PIO, no hardware
 * peripheral — just a tight polling loop driven from main().
 *
 * Pin and timing constants are in the .c file.
 */

/** Initialise the 1-Wire pin and state machine. Call once at boot. */
void ow_slave_init(void);

/**
 * Poll the 1-Wire line.  Call this in a tight loop from main().
 *
 * Returns after each event so the caller can feed a watchdog, blink an LED,
 * or log debug output.  Must be called frequently — worst-case latency
 * budget is ~ 1 µs for read-slot response.
 */
void ow_slave_poll(void);

#ifdef __cplusplus
}
#endif

#endif // ONEWIRE_SLAVE_H_
