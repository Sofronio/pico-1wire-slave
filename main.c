/**
 * main.c — RP2040 1-Wire Slave firmware entry point.
 *
 * Bit-banged 1-Wire slave on GPIO 15.
 * Responds to READ ROM (0x33) with a hardcoded 64-bit ROM ID.
 *
 * LED on GPIO 25 (Pico's built-in LED) toggles on each byte received/sent.
 */

#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/gpio.h"
#include "onewire_slave.h"

#define LED_PIN   25      // Pico on-board LED
#define LED_ON    true    // Pico LED is active-high?  Actually Pico: 1 = on.
                          // Pico W has the LED on the WiFi chip (not GPIO 25).
                          // Standard Pico: GPIO 25, active-high.

int main(void) {
    // ── hardware init ────────────────────────────────────────────────
    stdio_init_all();

    gpio_init(LED_PIN);
    gpio_set_dir(LED_PIN, GPIO_OUT);
    gpio_put(LED_PIN, 0);  // LED off

    ow_slave_init();

    // Small delay so USB serial can enumerate before we start
    sleep_ms(500);

    // ── main loop ────────────────────────────────────────────────────
    uint64_t last_blink = time_us_64();
    bool     led_state  = false;

    while (true) {
        ow_slave_poll();

        // Heartbeat blink: toggle every 500 ms to show we're alive.
        uint64_t now = time_us_64();
        if (now - last_blink > 500000) {
            last_blink = now;
            led_state  = !led_state;
            gpio_put(LED_PIN, led_state);
        }
    }

    return 0;
}
