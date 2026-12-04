// Standalone PD7 -> ESP32-CAM trigger test for the ATmega328PB, 16 MHz.
// Does not use the display, sensors, servo or heater.
// Flash this on its own, then flash sensor_logger.c again when finished.
//
// What it does:
//   - Every PERIOD_MS, drives PD7 HIGH for PULSE_MS, then LOW again.
//     This is the same 1 s pulse sensor_logger.c sends on STARVING.
//   - While the feeding button (PD3) is held, PD7 stays HIGH.
//   - The LED on PD2 is on whenever PD7 is HIGH, so you can see each pulse.
//   - Every change is printed over serial: "PD7 HIGH" / "PD7 LOW".
//
// Wiring:
//   PD7 (Arduino D7) -> 10k -> ESP32-CAM GPIO 13
//   ESP32-CAM GPIO 13 -> 20k -> GND
//   ATmega GND -> ESP32-CAM GND
//   Button: PD3 to GND (internal pull-up). LED: PD2 -> resistor -> LED -> GND.
//
// Serial: 9600 baud, 8N1, over the board's USB (mEDBG virtual COM port).
//
// What to expect:
//   Scope on PD7:     0 V, then about 5 V for 1 s every PERIOD_MS.
//   Scope on GPIO 13: 0 V, then about 3 V for the same 1 s.
//   ESP32 Serial Monitor (115200): "Feeding pulse received; alert sent to
//   Blynk." for each pulse, if the ESP32 is connected to Blynk.
//   Blynk allows only one notification per hour for the time_to_feed event,
//   so expect a photo on every pulse but a phone notification only once.

#ifndef F_CPU
#define F_CPU 16000000UL
#endif

#include <avr/io.h>
#include <stdbool.h>
#include <stdint.h>
#include <util/delay.h>

#define PERIOD_MS 10000U  // Time from one automatic pulse to the next.
#define PULSE_MS 1000U    // How long PD7 stays HIGH for each pulse.
#define TICK_MS 10U

static void uart_init(void) {
    // 9600 baud at 16 MHz (UBRR0 = 103), transmit only.
    UCSR0A = 0;
    UBRR0H = 0;
    UBRR0L = 103U;
    UCSR0B = (1U << TXEN0);
    UCSR0C = (1U << UCSZ01) | (1U << UCSZ00);
}

static void uart_print(const char *text) {
    while (*text != '\0') {
        while ((UCSR0A & (1U << UDRE0)) == 0U) {
        }
        UDR0 = (uint8_t)*text++;
    }
}

static void set_trigger(bool high) {
    if (high) {
        PORTD |= _BV(PD7) | _BV(PD2);
    } else {
        PORTD &= (uint8_t)~(_BV(PD7) | _BV(PD2));
    }
}

int main(void) {
    // Hold the heater (PD5) and servo (PB1) outputs LOW so nothing else runs.
    PORTD &= (uint8_t)~_BV(PD5);
    DDRD |= _BV(PD5);
    PORTB &= (uint8_t)~_BV(PB1);
    DDRB |= _BV(PB1);

    // PD7 trigger and PD2 LED: outputs, start LOW.
    set_trigger(false);
    DDRD |= _BV(PD7) | _BV(PD2);

    // PD3 button with the internal pull-up; pressed = LOW.
    DDRD &= (uint8_t)~_BV(PD3);
    PORTD |= _BV(PD3);

    uart_init();
    uart_print("\r\nPD7 camera trigger test: 1 s pulse every 10 s; "
               "hold the button for a manual HIGH.\r\n");

    uint16_t elapsed_ms = 0U;
    bool was_high = false;
    for (;;) {
        const bool button = (PIND & _BV(PD3)) == 0U;
        const bool pulse = elapsed_ms < PULSE_MS;
        const bool high = pulse || button;

        set_trigger(high);
        if (high != was_high) {
            uart_print(high ? (button && !pulse ? "PD7 HIGH (button)\r\n"
                                                : "PD7 HIGH\r\n")
                            : "PD7 LOW\r\n");
            was_high = high;
        }

        _delay_ms(TICK_MS);
        elapsed_ms += TICK_MS;
        if (elapsed_ms >= PERIOD_MS) {
            elapsed_ms = 0U;
        }
    }
}
