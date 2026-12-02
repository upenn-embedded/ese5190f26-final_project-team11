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
// Serial: 9600 baud, 8N1, TX on PD1 (TXD0), RX on PD0 (RXD0).
// Open any serial terminal (PuTTY, Arduino Serial Monitor, VS Code Serial
// Monitor, Tera Term) on the board's COM port at 9600 baud.
//
// What the terminal shows:
//   MOVE   - printed the moment a new position is commanded.
//   status - printed every STATUS_INTERVAL_MS while holding a position.
//   pulse=     the pulse width the code asked for.
//   readback=  the value read back out of the OCR1A register, i.e. what the
//              timer hardware is really generating. If these two ever
//              differ, the driver has a bug.
//
// Commands (type, then press Enter):
//   0-180    go to that angle and hold there (stops the automatic sweep)
//   u<us>    send a raw pulse width in microseconds, e.g. u1500
//   a        restart the automatic sweep
//   s        turn the periodic status lines on or off
//   h or ?   show the help text
// Keys that act immediately (no Enter):
//   + / -    nudge 5 degrees, or 10 us after a u command

#ifndef F_CPU
#define F_CPU 16000000UL
#endif

#include <avr/interrupt.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <stdbool.h>
#include <stdint.h>
#include <util/atomic.h>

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

// Hard limits for any pulse, including raw u<us> commands (0.5-2.5 ms).
// Pulses outside this can drive the servo into its end stop and stall it.
#define SERVO_ABS_MIN_TICKS 1000U
#define SERVO_ABS_MAX_TICKS 5000U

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

// Sets the pulse width directly, clamped to the hard limits.
// Returns immediately. The new pulse width takes effect on the next period.
// Returns the pulse width actually written, in ticks.
static uint16_t servo_set_ticks(uint16_t ticks) {
    if (ticks < SERVO_ABS_MIN_TICKS) {
        ticks = SERVO_ABS_MIN_TICKS;
    } else if (ticks > SERVO_ABS_MAX_TICKS) {
        ticks = SERVO_ABS_MAX_TICKS;
    }
    // Fast PWM output is HIGH for OCR1A + 1 ticks.
    // OCR1A is a 16-bit register, so write it atomically.
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        OCR1A = ticks - 1U;
    }
    return ticks;
}

static uint16_t servo_set_angle(uint8_t angle_deg) {
    return servo_set_ticks(servo_angle_to_ticks(angle_deg));
}

// Reads the pulse width back out of OCR1A, in ticks. This is the value the
// timer hardware is using (or will use from the start of the next period).
static uint16_t servo_get_ticks(void) {
    uint16_t ocr;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        ocr = OCR1A;
    }
    return (uint16_t)(ocr + 1U);
}

// ---------------------------------------------------------------------------
// Test-only code below.
// ---------------------------------------------------------------------------

#define STATUS_INTERVAL_MS 500U
#define NUDGE_DEG 5U
#define NUDGE_TICKS 20U  // 10 us
#define ANGLE_UNKNOWN 0xFFU  // Last command was a raw pulse, not an angle.
#define LINE_MAX 12U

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
    ((uint8_t)(sizeof(servo_test_moves) / sizeof(servo_test_moves[0])))

// What is currently being commanded.
static uint8_t cmd_angle = ANGLE_UNKNOWN;
static uint16_t cmd_ticks;
static bool auto_mode = true;
static uint8_t move_index;
static uint32_t move_start_ms;
static bool status_on = true;

// Line being typed in the terminal.
static char line_buf[LINE_MAX + 1U];
static uint8_t line_len;

// --- Millisecond clock (Timer0, 1 kHz) -------------------------------------

static volatile uint32_t ms_count;

ISR(TIMER0_COMPA_vect) {
    ++ms_count;
}

static void millis_init(void) {
    // CTC mode, prescaler 64: 16 MHz / 64 / 250 = 1 kHz.
    TCCR0A = _BV(WGM01);
    OCR0A = 249U;
    TIMSK0 = _BV(OCIE0A);
    TCCR0B = _BV(CS01) | _BV(CS00);
}

static uint32_t millis(void) {
    uint32_t now;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        now = ms_count;
    }
    return now;
}

// --- UART -------------------------------------------------------------------

static void uart_init(void) {
    // 9600 baud, normal speed, 16 MHz clock (UBRR0 = 103), 8N1.
    UCSR0A = 0;
    UBRR0H = 0;
    UBRR0L = 103U;
    UCSR0B = _BV(TXEN0) | _BV(RXEN0);
    UCSR0C = _BV(UCSZ01) | _BV(UCSZ00);
}

static void uart_putc(char value) {
    while ((UCSR0A & _BV(UDRE0)) == 0U) {
    }
    UDR0 = (uint8_t)value;
}

static bool uart_try_getc(char *value) {
    if ((UCSR0A & _BV(RXC0)) == 0U) {
        return false;
    }
    *value = (char)UDR0;
    return true;
}

// Prints a string stored in flash, so the text doesn't use up RAM.
static void uart_print_P(const char *text) {
    char c;
    while ((c = (char)pgm_read_byte(text++)) != '\0') {
        uart_putc(c);
    }
}
#define PRINT(s) uart_print_P(PSTR(s))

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

// Prints a tick count as microseconds, e.g. 2389 ticks -> "1194.5us".
static void print_pulse_us(uint16_t ticks) {
    uart_print_u32(ticks / 2U);
    if ((ticks & 1U) != 0U) {
        PRINT(".5");
    }
    PRINT("us");
}

// Prints "[   12.345]" (seconds since reset).
static void print_timestamp(uint32_t now_ms) {
    const uint32_t seconds = now_ms / 1000U;
    const uint16_t frac = (uint16_t)(now_ms % 1000U);
    uart_putc('[');
    for (uint32_t limit = 1000U; limit > 1U && seconds < limit; limit /= 10U) {
        uart_putc(' ');
    }
    uart_print_u32(seconds);
    uart_putc('.');
    if (frac < 100U) {
        uart_putc('0');
    }
    if (frac < 10U) {
        uart_putc('0');
    }
    uart_print_u32(frac);
    PRINT("] ");
}

// --- Reporting --------------------------------------------------------------

// One line describing what is being commanded right now.
// tag is a 6-character flash string, e.g. PSTR("MOVE  ").
static void print_report(const char *tag) {
    const uint32_t now = millis();
    const uint16_t readback = servo_get_ticks();

    print_timestamp(now);
    uart_print_P(tag);
    PRINT(" angle=");
    if (cmd_angle == ANGLE_UNKNOWN) {
        PRINT("--");
    } else {
        uart_print_u32(cmd_angle);
    }
    PRINT(" deg  pulse=");
    print_pulse_us(cmd_ticks);
    PRINT(" (");
    uart_print_u32(cmd_ticks);
    PRINT(" ticks)  readback=");
    print_pulse_us(readback);
    if (readback != cmd_ticks) {
        PRINT(" MISMATCH!");
    }

    if (auto_mode) {
        const uint32_t hold = servo_test_moves[move_index].hold_ms;
        const uint32_t elapsed = now - move_start_ms;
        PRINT("  AUTO step ");
        uart_print_u32(move_index + 1U);
        uart_putc('/');
        uart_print_u32(SERVO_TEST_MOVE_COUNT);
        PRINT(", next in ");
        uart_print_u32(elapsed >= hold ? 0U : hold - elapsed);
        PRINT("ms");
    } else {
        PRINT("  MANUAL (holding)");
    }
    PRINT("\r\n");

    // If the user was halfway through typing, put their text back.
    if (line_len > 0U) {
        PRINT("> ");
        uart_print(line_buf);
    }
}

static void print_help(void) {
    PRINT("\r\nMG996R servo test: signal on PB1 (D9), 50 Hz\r\n");
    PRINT("Timer1: ICR1=");
    uart_print_u32(ICR1);
    PRINT(" -> period ");
    print_pulse_us((uint16_t)(ICR1 + 1U));
    PRINT(", 0.5us per tick\r\n");
    PRINT("Angle map: 0 deg = ");
    print_pulse_us(SERVO_MIN_TICKS);
    PRINT(", 180 deg = ");
    print_pulse_us(SERVO_MAX_TICKS);
    PRINT("\r\nRaw pulse limits: ");
    print_pulse_us(SERVO_ABS_MIN_TICKS);
    PRINT(" to ");
    print_pulse_us(SERVO_ABS_MAX_TICKS);
    PRINT("\r\nCommands (press Enter after each):\r\n");
    PRINT("  0-180   go to that angle and hold\r\n");
    PRINT("  u<us>   send a raw pulse width, e.g. u1500\r\n");
    PRINT("  a       restart the automatic sweep\r\n");
    PRINT("  s       status lines on/off\r\n");
    PRINT("  h or ?  show this help\r\n");
    PRINT("Keys that act immediately (no Enter):\r\n");
    PRINT("  + / -   nudge 5 deg, or 10us after a u command\r\n\r\n");
}

// --- Commanding the servo ---------------------------------------------------

static void command_angle(uint8_t angle_deg) {
    cmd_angle = angle_deg;
    cmd_ticks = servo_set_angle(angle_deg);
}

static void command_ticks(uint16_t ticks) {
    cmd_angle = ANGLE_UNKNOWN;
    cmd_ticks = servo_set_ticks(ticks);
}

static void auto_start_move(uint8_t index) {
    move_index = index;
    move_start_ms = millis();
    command_angle(servo_test_moves[index].angle_deg);
    print_report(PSTR("MOVE  "));
}

static void nudge(bool up) {
    auto_mode = false;
    if (cmd_angle != ANGLE_UNKNOWN) {
        uint8_t angle = cmd_angle;
        if (up) {
            angle = (angle > SERVO_MAX_ANGLE - NUDGE_DEG)
                ? (uint8_t)SERVO_MAX_ANGLE : (uint8_t)(angle + NUDGE_DEG);
        } else {
            angle = (angle < NUDGE_DEG) ? 0U : (uint8_t)(angle - NUDGE_DEG);
        }
        command_angle(angle);
    } else {
        // servo_set_ticks() clamps to the hard limits.
        command_ticks(up ? (uint16_t)(cmd_ticks + NUDGE_TICKS)
                         : (uint16_t)(cmd_ticks - NUDGE_TICKS));
    }
    print_report(PSTR("NUDGE "));
}

// Parses a plain decimal number of up to 5 digits. Returns false if the text
// is empty or contains anything other than digits.
static bool parse_uint(const char *text, uint32_t *out) {
    uint32_t value = 0U;
    uint8_t digits = 0U;
    while (*text != '\0') {
        if (*text < '0' || *text > '9' || digits >= 5U) {
            return false;
        }
        value = value * 10U + (uint32_t)(*text - '0');
        ++digits;
        ++text;
    }
    *out = value;
    return digits > 0U;
}

static void handle_line(const char *line) {
    uint32_t value;
    const char first = line[0];

    if ((first == 'a' || first == 'A') && line[1] == '\0') {
        auto_mode = true;
        PRINT("Automatic sweep restarted.\r\n");
        auto_start_move(0U);
    } else if ((first == 's' || first == 'S') && line[1] == '\0') {
        status_on = !status_on;
        if (status_on) {
            PRINT("Status lines on.\r\n");
        } else {
            PRINT("Status lines off (MOVE lines still print).\r\n");
        }
    } else if ((first == 'h' || first == 'H' || first == '?') &&
               line[1] == '\0') {
        print_help();
    } else if (first == 'u' || first == 'U') {
        const uint32_t min_us = SERVO_ABS_MIN_TICKS / 2U;
        const uint32_t max_us = SERVO_ABS_MAX_TICKS / 2U;
        if (!parse_uint(&line[1], &value) || value < min_us || value > max_us) {
            PRINT("Pulse must be u");
            uart_print_u32(min_us);
            PRINT(" to u");
            uart_print_u32(max_us);
            PRINT(" (microseconds).\r\n");
            return;
        }
        auto_mode = false;
        command_ticks((uint16_t)(value * 2U));
        print_report(PSTR("MANUAL"));
    } else if (parse_uint(line, &value)) {
        if (value > SERVO_MAX_ANGLE) {
            PRINT("Angle must be 0 to ");
            uart_print_u32(SERVO_MAX_ANGLE);
            PRINT(".\r\n");
            return;
        }
        auto_mode = false;
        command_angle((uint8_t)value);
        print_report(PSTR("MANUAL"));
    } else {
        PRINT("Unknown command \"");
        uart_print(line);
        PRINT("\". Type h for help.\r\n");
    }
}

// Reads any waiting characters, echoes them, and runs a command on Enter.
static void poll_input(void) {
    char c;
    while (uart_try_getc(&c)) {
        if (c == '\r' || c == '\n') {
            if (line_len > 0U) {
                PRINT("\r\n");
                line_buf[line_len] = '\0';
                line_len = 0U;
                handle_line(line_buf);
            }
        } else if (c == '\b' || c == 0x7F) {
            if (line_len > 0U) {
                --line_len;
                line_buf[line_len] = '\0';
                PRINT("\b \b");
            }
        } else if ((c == '+' || c == '-') && line_len == 0U) {
            nudge(c == '+');
        } else if (c >= ' ' && c <= '~' && line_len < LINE_MAX) {
            if (line_len == 0U) {
                PRINT("> ");
            }
            line_buf[line_len++] = c;
            line_buf[line_len] = '\0';
            uart_putc(c);
        }
    }
}

int main(void) {
    uart_init();
    millis_init();
    servo_init();
    sei();

    print_help();
    auto_start_move(0U);

    uint32_t last_status_ms = millis();

    for (;;) {
        poll_input();

        const uint32_t now = millis();

        if (auto_mode &&
            now - move_start_ms >= servo_test_moves[move_index].hold_ms) {
            uint8_t next = (uint8_t)(move_index + 1U);
            if (next >= SERVO_TEST_MOVE_COUNT) {
                next = 0U;
            }
            auto_start_move(next);
            last_status_ms = millis();
        } else if (status_on && line_len == 0U &&
                   now - last_status_ms >= STATUS_INTERVAL_MS) {
            last_status_ms = now;
            print_report(PSTR("status"));
        }
    }
}