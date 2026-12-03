// Standalone continuous-rotation (360 degree) MG996R test for the
// ATmega328PB, 16 MHz. Does not use the display, sensors or heater.
// Flash this on its own, then flash sensor_logger.c again when finished.
//
// A continuous-rotation servo has no position sensor. The pulse width sets
// speed and direction, not angle:
//   ~1500 us  = stop
//   < 1500 us = spin one way (faster the further from 1500)
//   > 1500 us = spin the other way
// So "turn 90 degrees" is done by spinning at a fixed speed for a fixed
// time. The times below have to be tuned on the real hardware, and the
// forward and back times usually differ a little.
//
// The motion cycle:
//   FWD  - spin forward for FWD_MS     (about 90 degrees)
//   HOLD - stop for HOLD_MS
//   BACK - spin back for BACK_MS       (back to the start)
//   REST - stop for REST_MS, then repeat (loop mode only)
//
// Wiring:
//   Servo signal (yellow/orange) -> PB1 (OC1A, Arduino D9)
//   Servo V+ (red)               -> external 5 V supply +
//   Servo GND (brown)            -> external supply GND, tied to ATmega GND
//   Bulk capacitor across the servo's + and GND, stripe to GND.
//
// Serial: 9600 baud, 8N1, over the board's USB (mEDBG virtual COM port).
// Keep D0/D1 free. In VS Code Serial Monitor use 9600 baud and CRLF.
//
// The servo does not move at power-up. Type a command first.
//
// Commands (type, then press Enter):
//   g          run one cycle: forward, hold, back, stop
//   l          loop the cycle forever
//   x          stop everything now
//   j<ms>      jog forward for <ms>, e.g. j100 (to line up the start spot)
//   k<ms>      jog back for <ms>
//   u<us>      send a raw pulse until the next command, e.g. u1500
//   n<us>      set the stop pulse          (STOP_US)
//   f<us>      set the forward spin pulse  (FWD_US)
//   b<us>      set the back spin pulse     (BACK_US)
//   tf<ms>     set the forward spin time   (FWD_MS)
//   tb<ms>     set the back spin time      (BACK_MS)
//   th<ms>     set the hold time           (HOLD_MS)
//   tr<ms>     set the rest time           (REST_MS)
//   z          switch how "stop" is done (stop pulse or no pulses)
//   p          print the settings as #define lines to paste in here
//   s          status lines on/off
//   h or ?     help
// Keys that act immediately (no Enter):
//   + / -      jog forward / back by JOG_KEY_MS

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
// Settings. Tune these with the serial commands, then type p and paste the
// printed lines over these so they stick after reflashing.
// ---------------------------------------------------------------------------

#define STOP_US 1500U   // Pulse at which the servo stands still.
#define FWD_US 1300U    // Pulse for the forward spin.
#define BACK_US 1700U   // Pulse for the back spin (other side of STOP_US).
#define FWD_MS 1000U    // Forward spin time, about 90 degrees.
#define BACK_MS 1000U   // Back spin time, back to the start.
#define HOLD_MS 3000U   // Time stopped at the turned position.
#define REST_MS 3000U   // Time stopped at the start before the next loop.
#define STOP_PULSES_OFF 0  // 0 = stop with STOP_US, 1 = stop by sending no pulses.

#define JOG_KEY_MS 50U
#define STATUS_INTERVAL_MS 500U

// ---------------------------------------------------------------------------
// Servo driver: this section is intended to move into sensor_logger.c later.
// ---------------------------------------------------------------------------

// Timer1 runs at F_CPU / 8 = 2 MHz, so one tick is 0.5 us.
// ICR1 = 39999 gives a 40000-tick (20 ms, 50 Hz) period.
#define SERVO_PERIOD_TICKS 40000U

// Hard limits for any pulse (0.5-2.5 ms).
#define SERVO_ABS_MIN_TICKS 1000U
#define SERVO_ABS_MAX_TICKS 5000U

static bool servo_output_on;

static void servo_init(uint16_t ticks) {
    // Hold PB1 LOW. While the timer is disconnected from the pin, the pin
    // stays LOW, which means "no pulses".
    PORTB &= (uint8_t)~_BV(PB1);
    DDRB |= _BV(PB1);

    // Timer1 fast PWM mode 14: TOP = ICR1.
    // COM1A1: clear OC1A on compare match, set at BOTTOM (non-inverting).
    // CS11: prescaler 8.
    ICR1 = SERVO_PERIOD_TICKS - 1U;
    OCR1A = ticks - 1U;
    TCCR1A = _BV(COM1A1) | _BV(WGM11);
    TCCR1B = _BV(WGM13) | _BV(WGM12) | _BV(CS11);
    servo_output_on = true;
}

// Sets the pulse width, clamped to the hard limits. Takes effect on the
// next 20 ms period. Returns the pulse width actually written, in ticks.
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

// Reads the pulse width back out of OCR1A, in ticks.
static uint16_t servo_get_ticks(void) {
    uint16_t ocr;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        ocr = OCR1A;
    }
    return (uint16_t)(ocr + 1U);
}

// Connects or disconnects the timer from PB1. Switches only between the end
// of one pulse and the start of the next, so the servo never sees a pulse
// that was cut short. Can block for up to one period (20 ms).
static void servo_output(bool on) {
    if (on == servo_output_on) {
        return;
    }
    TIFR1 = _BV(OCF1A);  // Writing 1 clears the flag.
    while ((TIFR1 & _BV(OCF1A)) == 0U) {
    }
    if (on) {
        TCCR1A |= _BV(COM1A1);
    } else {
        TCCR1A &= (uint8_t)~_BV(COM1A1);
    }
    servo_output_on = on;
}

// ---------------------------------------------------------------------------
// Test-only code below.
// ---------------------------------------------------------------------------

#define LINE_MAX 12U
#define SETTING_MAX_MS 60000U

typedef enum {
    PHASE_IDLE,
    PHASE_FWD,
    PHASE_HOLD,
    PHASE_BACK,
    PHASE_REST,
    PHASE_JOG,
    PHASE_MANUAL,
} Phase;

// Live settings, changed by serial commands.
static uint16_t stop_us = STOP_US;
static uint16_t fwd_us = FWD_US;
static uint16_t back_us = BACK_US;
static uint16_t fwd_ms = FWD_MS;
static uint16_t back_ms = BACK_MS;
static uint16_t hold_ms = HOLD_MS;
static uint16_t rest_ms = REST_MS;
static bool stop_pulses_off = (STOP_PULSES_OFF != 0);

// What is happening right now.
static Phase phase = PHASE_IDLE;
static uint32_t phase_start_ms;
static uint32_t phase_len_ms;
static bool phase_timed;  // false = no end (IDLE, MANUAL).
static uint16_t cmd_ticks;
static bool looping;
static uint32_t cycle_count;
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

// Prints a tick count as microseconds, e.g. 2601 ticks -> "1300.5us".
static void print_pulse_us(uint16_t ticks) {
    uart_print_u32(ticks / 2U);
    if ((ticks & 1U) != 0U) {
        PRINT(".5");
    }
    PRINT("us");
}

// Prints "[   12.345] " (seconds since reset).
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

static void print_phase_name(Phase p) {
    switch (p) {
    case PHASE_IDLE:   PRINT("STOPPED"); break;
    case PHASE_FWD:    PRINT("FWD    "); break;
    case PHASE_HOLD:   PRINT("HOLD   "); break;
    case PHASE_BACK:   PRINT("BACK   "); break;
    case PHASE_REST:   PRINT("REST   "); break;
    case PHASE_JOG:    PRINT("JOG    "); break;
    case PHASE_MANUAL: PRINT("MANUAL "); break;
    }
}

static bool phase_is_cycle(Phase p) {
    return p == PHASE_FWD || p == PHASE_HOLD ||
           p == PHASE_BACK || p == PHASE_REST;
}

// One line describing what the servo is being told to do right now.
static void print_report(void) {
    const uint32_t now = millis();

    print_timestamp(now);
    print_phase_name(phase);
    PRINT(" pulse=");
    if (!servo_output_on) {
        PRINT("OFF (no pulses)");
    } else {
        const uint16_t readback = servo_get_ticks();
        print_pulse_us(cmd_ticks);
        PRINT("  readback=");
        print_pulse_us(readback);
        if (readback != cmd_ticks) {
            PRINT(" MISMATCH!");
        }
        if (cmd_ticks == stop_us * 2U) {
            PRINT(" (stop)");
        } else if (cmd_ticks < stop_us * 2U) {
            PRINT(" (spin <)");
        } else {
            PRINT(" (spin >)");
        }
    }
    if (phase_timed) {
        const uint32_t elapsed = now - phase_start_ms;
        PRINT("  ");
        uart_print_u32(elapsed >= phase_len_ms ? 0U : phase_len_ms - elapsed);
        PRINT("ms left");
    }
    if (phase_is_cycle(phase)) {
        PRINT("  cycle ");
        uart_print_u32(cycle_count);
        if (looping) {
            PRINT(" (loop)");
        }
    }
    PRINT("\r\n");

    // If the user was halfway through typing, put their text back.
    if (line_len > 0U) {
        PRINT("> ");
        uart_print(line_buf);
    }
}

static void print_settings(void) {
    PRINT("\r\n// Paste these over the settings at the top of the file:\r\n");
    PRINT("#define STOP_US ");  uart_print_u32(stop_us);  PRINT("U\r\n");
    PRINT("#define FWD_US ");   uart_print_u32(fwd_us);   PRINT("U\r\n");
    PRINT("#define BACK_US ");  uart_print_u32(back_us);  PRINT("U\r\n");
    PRINT("#define FWD_MS ");   uart_print_u32(fwd_ms);   PRINT("U\r\n");
    PRINT("#define BACK_MS ");  uart_print_u32(back_ms);  PRINT("U\r\n");
    PRINT("#define HOLD_MS ");  uart_print_u32(hold_ms);  PRINT("U\r\n");
    PRINT("#define REST_MS ");  uart_print_u32(rest_ms);  PRINT("U\r\n");
    PRINT("#define STOP_PULSES_OFF ");
    uart_putc(stop_pulses_off ? '1' : '0');
    PRINT("\r\n\r\n");
}

static void print_help(void) {
    PRINT("\r\nContinuous servo test: signal on PB1 (D9), 50 Hz\r\n");
    PRINT("Servo is stopped. Nothing moves until you send a command.\r\n");
    PRINT("  g        run one cycle (forward, hold, back)\r\n");
    PRINT("  l        loop the cycle\r\n");
    PRINT("  x        stop now\r\n");
    PRINT("  j<ms>    jog forward, e.g. j100\r\n");
    PRINT("  k<ms>    jog back\r\n");
    PRINT("  u<us>    raw pulse until next command, e.g. u1500\r\n");
    PRINT("  n<us>    set stop pulse        f<us>  forward pulse\r\n");
    PRINT("  b<us>    set back pulse\r\n");
    PRINT("  tf<ms>   forward time   tb<ms> back time\r\n");
    PRINT("  th<ms>   hold time      tr<ms> rest time\r\n");
    PRINT("  z        switch stop method (stop pulse / no pulses)\r\n");
    PRINT("  p        print settings     s  status on/off\r\n");
    PRINT("  + / -    jog forward / back a little (no Enter)\r\n");
    print_settings();
}

// --- Motion -----------------------------------------------------------------

static void output_spin(uint16_t us) {
    cmd_ticks = servo_set_ticks((uint16_t)(us * 2U));
    servo_output(true);
}

static void output_stop(void) {
    if (stop_pulses_off) {
        servo_output(false);
    } else {
        output_spin(stop_us);
    }
}

static void enter_phase(Phase p) {
    phase = p;
    switch (p) {
    case PHASE_FWD:
        ++cycle_count;
        output_spin(fwd_us);
        phase_len_ms = fwd_ms;
        break;
    case PHASE_HOLD:
        output_stop();
        phase_len_ms = hold_ms;
        break;
    case PHASE_BACK:
        output_spin(back_us);
        phase_len_ms = back_ms;
        break;
    case PHASE_REST:
        output_stop();
        phase_len_ms = rest_ms;
        break;
    case PHASE_IDLE:
    default:
        phase = PHASE_IDLE;
        output_stop();
        phase_len_ms = 0U;
        break;
    }
    phase_timed = (phase != PHASE_IDLE);
    phase_start_ms = millis();
    print_report();
}

static void start_jog(uint16_t us, uint16_t ms) {
    looping = false;
    phase = PHASE_JOG;
    output_spin(us);
    phase_len_ms = ms;
    phase_timed = true;
    phase_start_ms = millis();
    print_report();
}

// Called when the current phase's time is up.
static void next_phase(void) {
    switch (phase) {
    case PHASE_FWD:  enter_phase(PHASE_HOLD); break;
    case PHASE_HOLD: enter_phase(PHASE_BACK); break;
    case PHASE_BACK: enter_phase(looping ? PHASE_REST : PHASE_IDLE); break;
    case PHASE_REST: enter_phase(PHASE_FWD); break;
    default:         enter_phase(PHASE_IDLE); break;
    }
}

// --- Commands ---------------------------------------------------------------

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

static bool parse_pulse(const char *text, uint16_t *us) {
    const uint32_t min_us = SERVO_ABS_MIN_TICKS / 2U;
    const uint32_t max_us = SERVO_ABS_MAX_TICKS / 2U;
    uint32_t value;
    if (!parse_uint(text, &value) || value < min_us || value > max_us) {
        PRINT("Pulse must be ");
        uart_print_u32(min_us);
        PRINT(" to ");
        uart_print_u32(max_us);
        PRINT(" (microseconds).\r\n");
        return false;
    }
    *us = (uint16_t)value;
    return true;
}

static bool parse_ms(const char *text, uint16_t *ms) {
    uint32_t value;
    if (!parse_uint(text, &value) || value > SETTING_MAX_MS) {
        PRINT("Time must be 0 to ");
        uart_print_u32(SETTING_MAX_MS);
        PRINT(" (milliseconds).\r\n");
        return false;
    }
    *ms = (uint16_t)value;
    return true;
}

static void confirm_setting(void) {
    PRINT("OK. Applies from the next move.\r\n");
}

static void handle_line(const char *line) {
    const char c0 = line[0];
    const char c1 = line[1];
    const bool single = (c1 == '\0');
    uint16_t value;

    if (c0 == 'g' && single) {
        looping = false;
        cycle_count = 0U;
        enter_phase(PHASE_FWD);
    } else if (c0 == 'l' && single) {
        looping = true;
        cycle_count = 0U;
        enter_phase(PHASE_FWD);
    } else if (c0 == 'x' && single) {
        looping = false;
        enter_phase(PHASE_IDLE);
    } else if (c0 == 'j' || c0 == 'k') {
        if (parse_ms(&line[1], &value)) {
            start_jog(c0 == 'j' ? fwd_us : back_us, value);
        }
    } else if (c0 == 'u') {
        if (parse_pulse(&line[1], &value)) {
            looping = false;
            phase = PHASE_MANUAL;
            phase_len_ms = 0U;
            phase_timed = false;
            output_spin(value);
            print_report();
        }
    } else if (c0 == 'n') {
        if (parse_pulse(&line[1], &value)) {
            stop_us = value;
            confirm_setting();
        }
    } else if (c0 == 'f') {
        if (parse_pulse(&line[1], &value)) {
            fwd_us = value;
            confirm_setting();
        }
    } else if (c0 == 'b') {
        if (parse_pulse(&line[1], &value)) {
            back_us = value;
            confirm_setting();
        }
    } else if (c0 == 't' && (c1 == 'f' || c1 == 'b' || c1 == 'h' || c1 == 'r')) {
        if (parse_ms(&line[2], &value)) {
            switch (c1) {
            case 'f': fwd_ms = value; break;
            case 'b': back_ms = value; break;
            case 'h': hold_ms = value; break;
            default:  rest_ms = value; break;
            }
            confirm_setting();
        }
    } else if (c0 == 'z' && single) {
        stop_pulses_off = !stop_pulses_off;
        if (stop_pulses_off) {
            PRINT("Stop method: no pulses.\r\n");
        } else {
            PRINT("Stop method: stop pulse (n setting).\r\n");
        }
        if (!phase_is_cycle(phase) && phase != PHASE_JOG &&
            phase != PHASE_MANUAL) {
            enter_phase(PHASE_IDLE);
        }
    } else if (c0 == 'p' && single) {
        print_settings();
    } else if (c0 == 's' && single) {
        status_on = !status_on;
        if (status_on) {
            PRINT("Status lines on.\r\n");
        } else {
            PRINT("Status lines off.\r\n");
        }
    } else if ((c0 == 'h' || c0 == '?') && single) {
        print_help();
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
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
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
            start_jog(c == '+' ? fwd_us : back_us, JOG_KEY_MS);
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
    servo_init((uint16_t)(STOP_US * 2U));
    cmd_ticks = (uint16_t)(STOP_US * 2U);
    sei();

    print_help();
    enter_phase(PHASE_IDLE);

    uint32_t last_status_ms = millis();

    for (;;) {
        poll_input();

        const uint32_t now = millis();

        if (phase_timed && now - phase_start_ms >= phase_len_ms) {
            next_phase();
            last_status_ms = millis();
        } else if (status_on && line_len == 0U && phase != PHASE_IDLE &&
                   now - last_status_ms >= STATUS_INTERVAL_MS) {
            last_status_ms = now;
            print_report();
        }
    }
}