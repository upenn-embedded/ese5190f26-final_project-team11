// Standalone MG996R servo test for the ATmega328PB, 16 MHz.
// Does not use the display, sensors or heater. Flash this on its own,
// then flash sensor_logger.c again when finished.
//
// Wiring:
//   Servo signal (yellow/orange) -> PB1 (OC1A, Arduino D9)
//   Servo V+ (red)               -> external 5 V supply +
//   Servo GND (brown)            -> external supply GND, tied to ATmega GND
//   Bulk capacitor across the servo's + and GND, stripe to GND.
//
// Serial output: 9600 baud on PD1 (TXD0).

#ifndef F_CPU
#define F_CPU 16000000UL
#endif

#include <avr/io.h>
#include <util/atomic.h>
#include <util/delay.h>
#include <stdint.h>

// ---------------------------------------------------------------------------
// Servo driver: this section is intended to move into sensor_logger.c later.
// ---------------------------------------------------------------------------

// Timer1 runs at F_CPU / 8 = 2 MHz, so one tick is 0.5 us.
// ICR1 = 39999 gives a 40000-tick (20 ms, 50 Hz) period.
#define SERVO_PERIOD_TICKS 40000U

// Pulse widths, in 0.5 us ticks, for 0 and 180 degrees.
// Textbook servo range is 1.0-2.0 ms (2000-4000 ticks).
// Many MG996R clones need about 0.5-2.5 ms (1000-5000 ticks) for a full sweep.
// Adjust these until 0 and 35 degrees land where the wood should be.
#define SERVO_MIN_TICKS 2000U  // Pulse width at 0 degrees (1.0 ms).
#define SERVO_MAX_TICKS 4000U  // Pulse width at 180 degrees (2.0 ms).
#define SERVO_MAX_ANGLE 180U

static void servo_init(void) {
    // Hold PB1 LOW until the timer takes over the pin.
    PORTB &= (uint8_t)~_BV(PB1);
    DDRB |= _BV(PB1);

    // Timer1 fast PWM mode 14: TOP = ICR1.
    // COM1A1: clear OC1A on compare match, set at BOTTOM (non-inverting).
    // CS11: prescaler 8.
    ICR1 = SERVO_PERIOD_TICKS - 1U;
    OCR1A = SERVO_MIN_TICKS - 1U;
    TCCR1A = _BV(COM1A1) | _BV(WGM11);
    TCCR1B = _BV(WGM13) | _BV(WGM12) | _BV(CS11);
}

static uint16_t servo_angle_to_ticks(uint8_t angle_deg) {
    if (angle_deg > SERVO_MAX_ANGLE) {
        angle_deg = SERVO_MAX_ANGLE;
    }
    return (uint16_t)(SERVO_MIN_TICKS +
        ((uint32_t)(SERVO_MAX_TICKS - SERVO_MIN_TICKS) * angle_deg +
         SERVO_MAX_ANGLE / 2U) / SERVO_MAX_ANGLE);
}

// Returns immediately. The new pulse width takes effect on the next period.
static uint16_t servo_set_angle(uint8_t angle_deg) {
    const uint16_t ticks = servo_angle_to_ticks(angle_deg);
    // Fast PWM output is HIGH for OCR1A + 1 ticks.
    // OCR1A is a 16-bit register, so write it atomically.
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        OCR1A = ticks - 1U;
    }
    return ticks;
}

// ---------------------------------------------------------------------------
// Test-only code below.
// ---------------------------------------------------------------------------

typedef struct {
    uint8_t angle_deg;
    uint16_t hold_ms;
} ServoMove;

// Starts at center, then 35, 0, 35, and repeats.
static const ServoMove servo_test_moves[] = {
    {90U, 2000U},
    {35U, 2000U},
    {0U, 2000U},
    {35U, 2000U},
};
#define SERVO_TEST_MOVE_COUNT \
    (sizeof(servo_test_moves) / sizeof(servo_test_moves[0]))

static void uart_init(void) {
    // 9600 baud, normal speed, 16 MHz clock (UBRR0 = 103).
    UCSR0A = 0;
    UBRR0H = 0;
    UBRR0L = 103U;
    UCSR0B = _BV(TXEN0);
    UCSR0C = _BV(UCSZ01) | _BV(UCSZ00);
}

static void uart_putc(char value) {
    while ((UCSR0A & _BV(UDRE0)) == 0U) {
    }
    UDR0 = (uint8_t)value;
}

static void uart_print(const char *text) {
    while (*text != '\0') {
        uart_putc(*text++);
    }
}

static void uart_print_u32(uint32_t value) {
    char digits[10];
    uint8_t count = 0U;
    do {
        digits[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U);
    while (count > 0U) {
        uart_putc(digits[--count]);
    }
}

// _delay_ms() requires a compile-time constant, so loop over 1 ms delays.
static void delay_ms_variable(uint16_t ms) {
    while (ms-- != 0U) {
        _delay_ms(1);
    }
}

int main(void) {
    uart_init();
    servo_init();
    uart_print("MG996R servo test: signal on PB1 (D9), 50 Hz\r\n");

    for (;;) {
        for (uint8_t index = 0U; index < SERVO_TEST_MOVE_COUNT; ++index) {
            const ServoMove move = servo_test_moves[index];
            const uint16_t ticks = servo_set_angle(move.angle_deg);

            uart_print("angle=");
            uart_print_u32(move.angle_deg);
            uart_print(" ticks=");
            uart_print_u32(ticks);
            uart_print(" pulse_us=");
            uart_print_u32(ticks / 2U);
            uart_print(" hold=");
            uart_print_u32(move.hold_ms);
            uart_print("ms\r\n");

            delay_ms_variable(move.hold_ms);
        }
    }
}
