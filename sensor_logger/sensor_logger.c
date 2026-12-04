// Bare-metal ATmega328PB starter monitor, 16 MHz.
// Display matches the supplied Adafruit 1.8-inch ST7735R wiring diagram.
// Original SPI transport, pixel rendering, font and UI authored for this project.
// Dependencies are standard C and avr-libc only. No Lab 3 driver C is included.
// Reference documents describe hardware registers and protocol, not library code:
// https://www.adafruit.com/datasheets/ST7735R_V0.2.pdf
// https://learn.adafruit.com/1-8-tft-display/breakout-pinouts
// SPI mode 0 sends 8-bit commands with D/C LOW and parameters with D/C HIGH.
// CASET/RASET select a rectangle, RAMWR accepts RGB565 high byte then low byte.
// Heater control is now PD5/OC0B because PB3 is the display's SPI MOSI.
// Keep the SD socket empty, or hold CARD_CS HIGH if a card is installed.

#ifndef F_CPU
#define F_CPU 16000000UL
#endif

#include <avr/interrupt.h>
#include <avr/io.h>
#include <util/atomic.h>
#include <util/delay.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <avr/pgmspace.h>

// Active-high PWM control input of an external TEC driver on PD5 (OC0B).
// LCD test and heater activation are independent.
#define LCD_TEST_ONLY 0
#define HEATER_ENABLED 1

#define HEATER_INTERVAL_MS 1000UL
#define HEATER_SETPOINT_C 25.0f
#define HEATER_CUTOFF_CENTI_C 3000
#define HEATER_MIN_VALID_CENTI_C 0
#define HEATER_MAX_PWM 76U  // 76 / 255 is approximately 30% duty.
#define HEATER_KP 0.08f      // Duty fraction per degree C.
#define HEATER_KI 0.0005f    // Duty fraction per degree C-second.
#define HEATER_KD 0.10f      // Duty fraction per degree C/sec.

// Monitoring cadence; heater control independently remains at one second.
#define DISPLAY_INTERVAL_MS 1000UL
#define TEMPERATURE_INTERVAL_MS 1000UL
#define DISTANCE_INTERVAL_MS 500UL

#define FIXED_RESISTOR_OHMS 10000.0f
#define THERMISTOR_NOMINAL_OHMS 10000.0f
#define THERMISTOR_NOMINAL_TEMP_K 298.15f
#define THERMISTOR_BETA 3950.0f

// Connect a normally-open feeding button between PD3 and GND.
#define FEED_BUTTON_DEBOUNCE_MS 30U
#define FEED_BUTTON_LONG_PRESS_MS 2000U
#define FEED_BUTTON_SHORT_EVENT 1U
#define FEED_BUTTON_LONG_EVENT 2U

// PD2 -> series resistor -> LED anode; LED cathode -> GND.
// PC3 is an active-high on/off buzzer signal.
// A passive piezo may only click on transitions with this steady-voltage mode.
// Use a suitable low-current active buzzer or a transistor driver for sound.
#define FEED_ALERT_DURATION_MS 2000U
#define FEED_ALERT_REPEAT_MS 180000UL

// PD7 -> 10k -> ESP32-CAM GPIO 13, with 20k from GPIO 13 to GND (5 V -> 3.3 V).
// A short HIGH pulse tells the ESP32 to send a Blynk alert and take a photo:
// once when STARVING is first reached, then hourly until the feeding button.
#define CAMERA_TRIGGER_PULSE_MS 1000U
#define CAMERA_TRIGGER_REPEAT_MS 3600000UL

static volatile uint16_t buzzer_remaining_ms;
static volatile uint16_t camera_trigger_remaining_ms;

static void indicators_init(void) {
    // Active-high on/off outputs. A sustained tone requires an active buzzer.
    PORTD &= (uint8_t)~(_BV(PD2) | _BV(PD7));
    DDRD |= _BV(PD2) | _BV(PD7);
    PORTC &= (uint8_t)~_BV(PC3);
    DDRC |= _BV(PC3);
}

static volatile uint32_t system_millis;
static volatile uint8_t feed_button_events;
static uint8_t feed_button_count;
static bool feed_button_pressed;
static uint16_t feed_button_hold_ms;
static bool feed_button_long_sent;
static bool feeding_in_progress;
static bool heater_restart_pending;
static bool baseline_valid;
static uint32_t baseline_distance_tenths_cm;
static uint32_t feeding_started_ms;
static uint32_t feeding_count;
static bool have_previous_distance;
static uint32_t previous_distance_tenths_cm;
static uint32_t previous_distance_ms;

static void display_reset_after_feeding(void);

ISR(TIMER0_COMPA_vect) {
    ++system_millis;
    if (buzzer_remaining_ms != 0U) {
        --buzzer_remaining_ms;
    }
    const bool pressed = (PIND & _BV(PD3)) == 0U;
    if (pressed == feed_button_pressed) {
        feed_button_count = 0U;
    } else if (++feed_button_count >= FEED_BUTTON_DEBOUNCE_MS) {
        feed_button_count = 0U;
        feed_button_pressed = pressed;
        if (pressed) {
            feed_button_hold_ms = 0U;
            feed_button_long_sent = false;
            buzzer_remaining_ms = 0U;
        } else if (!feed_button_long_sent) {
            // Classify short presses only on release, so a long hold does
            // not also trigger the short-press action.
            feed_button_events |= FEED_BUTTON_SHORT_EVENT;
        }
    }
    if (feed_button_pressed && pressed && !feed_button_long_sent) {
        if (++feed_button_hold_ms >= FEED_BUTTON_LONG_PRESS_MS) {
            feed_button_long_sent = true;
            feed_button_events |= FEED_BUTTON_LONG_EVENT;
            buzzer_remaining_ms = 0U;
        }
    }
    // Steady HIGH during the alert, LOW otherwise. No tone generation.
    if (buzzer_remaining_ms != 0U) {
        PORTC |= _BV(PC3);
    } else {
        PORTC &= (uint8_t)~_BV(PC3);
    }
    // ESP32-CAM trigger: HIGH for the pulse length, then back LOW.
    if (camera_trigger_remaining_ms != 0U) {
        --camera_trigger_remaining_ms;
        PORTD |= _BV(PD7);
    } else {
        PORTD &= (uint8_t)~_BV(PD7);
    }
}

static uint32_t millis_now(void) {
    uint32_t value;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        value = system_millis;
    }
    return value;
}

static void timer_init(void) {
    // Timer0 fast PWM mode 7: OCR0A=TOP=249, prescaler 64.
    // TOP interrupt keeps the 1 ms clock, OC0B on PD5 drives 1 kHz heater PWM.
    TCCR0A = _BV(WGM01) | _BV(WGM00);
    OCR0A = 249U;
    TCCR0B = _BV(WGM02) | _BV(CS01) | _BV(CS00);
    TIMSK0 = (1U << OCIE0A);

}

static void uart_init(void) {
    // 9600 baud, normal speed, 16 MHz clock (UBRR0 = 103).
    UCSR0A = 0;
    UBRR0H = 0;
    UBRR0L = 103U;
    UCSR0B = (1U << TXEN0);
    UCSR0C = (1U << UCSZ01) | (1U << UCSZ00);
}

static void uart_putc(char value) {
    while ((UCSR0A & (1U << UDRE0)) == 0) {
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
    uint8_t count = 0;

    do {
        digits[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U);

    while (count > 0U) {
        uart_putc(digits[--count]);
    }
}

static void uart_print_fixed(int32_t value, uint8_t decimal_places) {
    uint32_t scale = 1U;
    uint32_t magnitude;

    for (uint8_t i = 0; i < decimal_places; ++i) {
        scale *= 10U;
    }

    if (value < 0) {
        uart_putc('-');
        magnitude = (uint32_t)(-value);
    } else {
        magnitude = (uint32_t)value;
    }

    uart_print_u32(magnitude / scale);
    if (decimal_places != 0U) {
        uart_putc('.');
        uint32_t fraction = magnitude % scale;
        uint32_t divisor = scale / 10U;
        while (divisor > 0U) {
            uart_putc((char)('0' + (fraction / divisor) % 10U));
            divisor /= 10U;
        }
    }
}

static void adc_init(void) {
    // AVCC reference, ADC0 (PC0); ADC clock is 125 kHz at 16 MHz.
    ADMUX = (1U << REFS0);
    ADCSRA = (1U << ADEN) | (1U << ADPS2) | (1U << ADPS1) | (1U << ADPS0);
}

static uint16_t adc_read(void) {
    ADCSRA |= (1U << ADSC);
    while ((ADCSRA & (1U << ADSC)) != 0U) {
    }
    return ADC;
}

static bool read_temperature_centi_c(int32_t *temperature_centi_c) {
    const uint16_t adc = adc_read();
    if (adc == 0U || adc >= 1023U) {
        return false;
    }

    const float resistance =
        FIXED_RESISTOR_OHMS * (float)adc / (float)(1023U - adc);
    const float inverse_temp_k =
        (1.0f / THERMISTOR_NOMINAL_TEMP_K) +
        (logf(resistance / THERMISTOR_NOMINAL_OHMS) / THERMISTOR_BETA);
    const float temperature_c = (1.0f / inverse_temp_k) - 273.15f;
    *temperature_centi_c = (int32_t)(temperature_c * 100.0f);
    return true;
}

static uint8_t heater_pwm;
static bool heater_fault;

static void heater_init(void) {
    PORTD &= (uint8_t)~_BV(PD5);
    DDRD |= _BV(PD5);
    OCR0B = 0;
}

static void heater_set_pwm(uint8_t pwm) {
    // Timer0 TOP is 249. Map the existing 0..255 PID output to 0..250 ticks.
    const uint16_t ticks = ((uint16_t)pwm * 250U + 127U) / 255U;
    OCR0B = ticks != 0U ? (uint8_t)(ticks - 1U) : 0U;
    TCCR0A = _BV(WGM01) | _BV(WGM00) |
             (pwm != 0U ? _BV(COM0B1) : 0U);
    heater_pwm = pwm;
    // Full-brightness status LED whenever heater output is requested.
    if (pwm != 0U) {
        PORTD |= _BV(PD2);
    } else {
        PORTD &= (uint8_t)~_BV(PD2);
    }
}

static void heater_update(float dt_seconds) {
    if (!HEATER_ENABLED) {
        heater_set_pwm(0U);
        return;
    }
    static float integral;
    static float previous_c;
    static float filtered_slope;
    static bool have_previous;
    int32_t temperature_centi_c;

    if (heater_restart_pending) {
        integral = 0.0f;
        filtered_slope = 0.0f;
        have_previous = false;
        heater_restart_pending = false;
    }

    // A disconnected, shorted, implausibly cold, or overheated sensor
    // disables the driver until reset.
    if (heater_fault || !read_temperature_centi_c(&temperature_centi_c) ||
        temperature_centi_c < HEATER_MIN_VALID_CENTI_C ||
        temperature_centi_c >= HEATER_CUTOFF_CENTI_C) {
        heater_fault = true;
        heater_set_pwm(0U);
        return;
    }

    const float temperature_c = temperature_centi_c / 100.0f;
    if (have_previous) {
        const float slope = (temperature_c - previous_c) / dt_seconds;
        filtered_slope += 0.25f * (slope - filtered_slope);
    }
    previous_c = temperature_c;
    have_previous = true;

    const float error = HEATER_SETPOINT_C - temperature_c;
    const float max_duty = HEATER_MAX_PWM / 255.0f;
    const float pd = HEATER_KP * error - HEATER_KD * filtered_slope;
    const float output_before_integrating = pd + integral;
    // Integrate only when the error can move the output out of saturation.
    if ((error > 0.0f && output_before_integrating < max_duty) ||
        (error < 0.0f && output_before_integrating > 0.0f)) {
        integral += HEATER_KI * error * dt_seconds;
        integral = fminf(max_duty, fmaxf(0.0f, integral));
    }

    const float duty = fminf(max_duty, fmaxf(0.0f, pd + integral));
    heater_set_pwm((uint8_t)(duty * 255.0f + 0.5f));
}

// Continuous-rotation (360 degree) MG996R on PB1 (OC1A), powered from a
// separate 5 V supply with a shared ground. A continuous servo has no
// position feedback: the pulse width sets speed and direction, not angle.
//   STOP_US = stand still, < STOP_US spins one way, > STOP_US the other.
// "Open" is a timed forward spin, "close" is a timed spin back.
// Timer1 fast PWM mode 14 at F_CPU/8 = 2 MHz (0.5 us ticks), TOP = ICR1 =
// 39999 gives a 20 ms (50 Hz) frame. The hardware generates every pulse.
#define STOP_US 1500U   // Pulse at which the servo stands still.
#define FWD_US 1700U    // Pulse for the forward (open) spin.
#define BACK_US 1300U   // Pulse for the back (close) spin.
#define FWD_MS 450U     // Forward spin time.
#define BACK_MS 450U    // Back spin time, returning to the start.
#define HOLD_MS 3000U   // Time stopped at the open position.
#define STOP_PULSES_OFF 0  // 0 = stop with STOP_US, 1 = stop by sending no pulses.
// After the cycle ends, wait this long for flour to land before measuring a
// new baseline, so the baseline includes the flour and is not taken mid-pour.
#define SERVO_SETTLE_MS 3000UL

#define SERVO_PERIOD_TICKS 40000U
// Hard limits for any pulse (0.5-2.5 ms).
#define SERVO_ABS_MIN_TICKS 1000U
#define SERVO_ABS_MAX_TICKS 5000U

typedef enum {
    SERVO_IDLE,
    SERVO_FWD,
    SERVO_HOLD,
    SERVO_BACK
} ServoPhase;

static bool servo_output_on;
static ServoPhase servo_phase;
static uint32_t servo_phase_start_ms;
static uint32_t servo_phase_len_ms;
static bool servo_settling;
static uint32_t servo_cycle_end_ms;

static void servo_init(uint16_t ticks) {
    // Hold PB1 LOW. While the timer is disconnected from the pin, the pin
    // stays LOW, which means "no pulses".
    PORTB &= (uint8_t)~_BV(PB1);
    DDRB |= _BV(PB1);
    // Timer1 fast PWM mode 14: TOP = ICR1.
    // COM1A1: clear OC1A on compare match, set at BOTTOM (non-inverting).
    // CS11: prescaler 8.
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        ICR1 = SERVO_PERIOD_TICKS - 1U;
        OCR1A = ticks - 1U;
    }
    TCCR1A = _BV(COM1A1) | _BV(WGM11);
    TCCR1B = _BV(WGM13) | _BV(WGM12) | _BV(CS11);
    servo_output_on = true;
    servo_phase = SERVO_IDLE;
    servo_settling = false;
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

// Reads the pulse width back out of OCR1A, in ticks. Not used by the logger;
// kept from servo_test.c for debugging.
__attribute__((unused)) static uint16_t servo_get_ticks(void) {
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

static void servo_spin(uint16_t us) {
    servo_set_ticks((uint16_t)(us * 2U));
    servo_output(true);
}

static void servo_stop(void) {
    if (STOP_PULSES_OFF) {
        servo_output(false);
    } else {
        servo_spin(STOP_US);
    }
}

static void servo_enter_phase(ServoPhase phase, uint32_t now) {
    servo_phase = phase;
    servo_phase_start_ms = now;
    switch (phase) {
        case SERVO_FWD:
            servo_spin(FWD_US);
            servo_phase_len_ms = FWD_MS;
            break;
        case SERVO_HOLD:
            servo_stop();
            servo_phase_len_ms = HOLD_MS;
            break;
        case SERVO_BACK:
            servo_spin(BACK_US);
            servo_phase_len_ms = BACK_MS;
            break;
        default:
            servo_phase = SERVO_IDLE;
            servo_stop();
            servo_phase_len_ms = 0U;
            break;
    }
}

// Starts one open/hold/close cycle. Ignored if a cycle is already running.
static void servo_start_cycle(void) {
    if (servo_phase != SERVO_IDLE) {
        return;
    }
    servo_settling = false;
    servo_enter_phase(SERVO_FWD, millis_now());
}

// True once no cycle is running and the post-pour settle time has passed.
static bool servo_settled(void) {
    return servo_phase == SERVO_IDLE && !servo_settling;
}

// Call every main-loop pass. Non-blocking: advances the cycle by comparing
// elapsed time to the current phase length.
static void servo_update(uint32_t now) {
    if (servo_phase == SERVO_IDLE) {
        if (servo_settling &&
            (uint32_t)(now - servo_cycle_end_ms) >= SERVO_SETTLE_MS) {
            servo_settling = false;
        }
        return;
    }
    if ((uint32_t)(now - servo_phase_start_ms) < servo_phase_len_ms) {
        return;
    }
    switch (servo_phase) {
        case SERVO_FWD:
            servo_enter_phase(SERVO_HOLD, now);
            break;
        case SERVO_HOLD:
            servo_enter_phase(SERVO_BACK, now);
            break;
        default:
            servo_enter_phase(SERVO_IDLE, now);
            servo_settling = true;
            servo_cycle_end_ms = now;
            break;
    }
}

// Original TWI0/VL53L4CD logic, plus attributed vendor register data.
#include "vl53l4cd_baremetal.h"

// Original register-level SPI0 and ST7735R implementation.
// Protocol reference: https://www.adafruit.com/datasheets/ST7735R_V0.2.pdf
// CS=PB2, D/C=PB0, RESET=PD4, MOSI=PB3, SCK=PB5, LITE=PD6.
// RESET moved from PB1 to PD4 so PB1 (OC1A) can drive the servo.
// Portrait 128x160. Some panel revisions need different offsets/color order.
#define TFT_X_OFFSET 0U
#define TFT_Y_OFFSET 0U
#define TFT_MADCTL 0xC0U
#define TFT_WHITE 0xFFFFU
#define TFT_GREEN 0x07E0U
#define TFT_RED 0xF800U
#define TFT_YELLOW 0xFFE0U
#define TFT_BACKGROUND 0x0000U

static void tft_spi_byte(uint8_t value) {
    SPDR0 = value;
    while ((SPSR0 & _BV(SPIF)) == 0U) {
    }
}

static void tft_command(uint8_t command) {
    PORTB &= (uint8_t)~(_BV(PB2) | _BV(PB0));
    tft_spi_byte(command);
    PORTB |= _BV(PB0);  // All subsequent bytes are parameters or pixels.
}

static void tft_end(void) {
    PORTB |= _BV(PB2);
}

static void tft_window(uint8_t y, uint8_t height) {
    tft_command(0x2A);  // CASET: inclusive column range.
    tft_spi_byte(0);
    tft_spi_byte(TFT_X_OFFSET);
    tft_spi_byte(0);
    tft_spi_byte(127U + TFT_X_OFFSET);
    tft_command(0x2B);  // RASET: inclusive row range.
    tft_spi_byte(0);
    tft_spi_byte(y + TFT_Y_OFFSET);
    tft_spi_byte(0);
    tft_spi_byte(y + height - 1U + TFT_Y_OFFSET);
    tft_command(0x2C);  // RAMWR: stream RGB565 pixels, high byte first.
}

static void tft_clear(void) {
    tft_window(0U, 160U);
    for (uint16_t pixel = 0; pixel < 128U * 160U; ++pixel) {
        tft_spi_byte(TFT_BACKGROUND >> 8);
        tft_spi_byte(TFT_BACKGROUND & 0xFFU);
    }
    tft_end();
}

// Hand-drawn 3x5 glyphs. Each character packs five 3-bit rows, top first.
// Stored in flash to preserve the ATmega328PB's 2 KB SRAM.
static const char tft_symbols[] PROGMEM = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.-:/% ";
static const uint16_t tft_glyphs[] PROGMEM = {
    0x7B6F, // 0
    0x2C97, // 1
    0x73E7, // 2
    0x73CF, // 3
    0x5BC9, // 4
    0x79CF, // 5
    0x79EF, // 6
    0x7292, // 7
    0x7BEF, // 8
    0x7BCF, // 9
    0x2BED, // A
    0x6BAE, // B
    0x7927, // C
    0x6B6E, // D
    0x79A7, // E
    0x79A4, // F
    0x796F, // G
    0x5BED, // H
    0x7497, // I
    0x126F, // J
    0x5BAD, // K
    0x4927, // L
    0x5FED, // M
    0x5FFD, // N
    0x2B6A, // O
    0x6BA4, // P
    0x2B7B, // Q
    0x6BAD, // R
    0x79CF, // S
    0x7492, // T
    0x5B6F, // U
    0x5B6A, // V
    0x5BFD, // W
    0x5AAD, // X
    0x5A92, // Y
    0x72A7, // Z
    0x0002, // .
    0x01C0, // -
    0x0410, // :
    0x12A4, // /
    0x52A5, // %
    0x0000, // Space
};

static uint16_t tft_glyph(char character) {
    for (uint8_t index = 0U; index < sizeof(tft_symbols) - 1U; ++index) {
        if ((char)pgm_read_byte(&tft_symbols[index]) == character) {
            return pgm_read_word(&tft_glyphs[index]);
        }
    }
    return 0U;
}

// One 16-character row, 2x scaling. Opaque drawing removes old digits.
// Only 32 bytes of glyph data are buffered, with no full-screen framebuffer.
static void tft_line(uint8_t y, const char *text, uint16_t foreground) {
    uint16_t glyphs[16];
    for (uint8_t column = 0U; column < 16U; ++column) {
        glyphs[column] = tft_glyph(*text);
        if (*text != '\0') {
            ++text;
        }
    }
    tft_window(y, 10U);
    for (uint8_t row = 0U; row < 10U; ++row) {
        const uint8_t shift = 12U - 3U * (row / 2U);
        for (uint8_t column = 0U; column < 16U; ++column) {
            for (uint8_t x = 0U; x < 8U; ++x) {
                const bool ink = x < 6U &&
                    ((glyphs[column] >> shift) & (4U >> (x / 2U)));
                const uint16_t color = ink ? foreground : TFT_BACKGROUND;
                tft_spi_byte(color >> 8);
                tft_spi_byte(color & 0xFFU);
            }
        }
    }
    tft_end();
}

static void tft_init(void) {
    // Set CS (PB2) and reset (PD4) idle HIGH before enabling their outputs.
    PORTB |= _BV(PB2);
    PORTD |= _BV(PD4);
    DDRB |= _BV(PB0) | _BV(PB2) | _BV(PB3) | _BV(PB5);
    DDRD |= _BV(PD4) | _BV(PD6);
    PORTD &= (uint8_t)~_BV(PD6);  // Backlight off while clearing panel.
    // SPI0 master, mode 0, MSB first, F_CPU/4 = 4 MHz.
    SPCR0 = _BV(SPE) | _BV(MSTR);
    SPSR0 = 0;
    PORTD &= (uint8_t)~_BV(PD4);
    _delay_ms(20);
    PORTD |= _BV(PD4);
    _delay_ms(120);
    tft_command(0x01);  // Software reset, reload panel's factory defaults.
    tft_end();
    _delay_ms(150);
    tft_command(0x11);  // Sleep out, enable internal power circuits.
    tft_end();
    _delay_ms(120);
    tft_command(0x3A);  // COLMOD, 16-bit RGB565.
    tft_spi_byte(0x05);
    tft_end();
    tft_command(0x36);  // MADCTL, portrait scan and RGB order.
    tft_spi_byte(TFT_MADCTL);
    tft_end();
    tft_command(0x20);  // Display inversion off.
    tft_end();
    tft_command(0x13);  // Normal display mode.
    tft_end();
    tft_clear();
    tft_command(0x29);  // Display on.
    tft_end();
    _delay_ms(120);
    PORTD |= _BV(PD6);
}

static bool display_temperature_valid;
static int32_t display_temperature_centi_c;
static bool display_distance_valid;
static uint32_t display_distance_tenths_cm;
static bool display_rate_valid;
static int32_t display_rate_centi_cm_per_min;

// Percentage rise is change in starter HEIGHT / height at feeding.
// The sensor-to-surface gap alone cannot supply the denominator.
#ifndef SENSOR_TO_JAR_BOTTOM_CENTI_CM
#define SENSOR_TO_JAR_BOTTOM_CENTI_CM 1850UL  // 18.5 cm from sensor face to inside bottom.
// Recheck this distance if the sensor mount or jar changes.
#endif
// Distances below use Q8 millimeters (256 units per mm), retaining sub-mm
// resolution while smoothing. The sensor itself reports whole millimeters.
#define BASELINE_SAMPLE_COUNT 5U
#define DISTANCE_HISTORY_COUNT 3U
#define DISTANCE_FILTER_TAU_MS 2000UL
#define RISE_DEADBAND_TENTHS_PERCENT 10L

static uint16_t baseline_samples_mm[BASELINE_SAMPLE_COUNT];
static uint8_t baseline_sample_count;
static uint16_t distance_history_mm[DISTANCE_HISTORY_COUNT];
static uint8_t distance_history_count;
static uint8_t distance_history_next;
static int32_t baseline_distance_q8_mm;
static int32_t filtered_distance_q8_mm;
static uint32_t distance_filter_last_ms;

// Local insertion sort supports the small three- and five-sample windows.
static uint16_t distance_window_median(const uint16_t *samples, uint8_t count) {
    uint16_t sorted[BASELINE_SAMPLE_COUNT];
    for (uint8_t index = 0U; index < count; ++index) {
        const uint16_t value = samples[index];
        uint8_t position = index;
        while (position > 0U && sorted[position - 1U] > value) {
            sorted[position] = sorted[position - 1U];
            --position;
        }
        sorted[position] = value;
    }
    return sorted[count / 2U];
}

static void distance_filter_reset(void) {
    baseline_sample_count = 0U;
    distance_history_count = 0U;
    distance_history_next = 0U;
    baseline_distance_q8_mm = 0;
    filtered_distance_q8_mm = 0;
}

static void distance_filter_invalid(void) {
    distance_history_count = 0U;
    distance_history_next = 0U;
    if (!baseline_valid) {
        baseline_sample_count = 0U;
    }
}

static void distance_filter_update(uint32_t distance_mm, uint32_t now) {
    if (distance_mm * 10UL > SENSOR_TO_JAR_BOTTOM_CENTI_CM ||
        (!baseline_valid && distance_mm * 10UL == SENSOR_TO_JAR_BOTTOM_CENTI_CM)) {
        distance_filter_invalid();
        return;
    }
    if (!baseline_valid) {
        baseline_samples_mm[baseline_sample_count++] = (uint16_t)distance_mm;
        if (baseline_sample_count < BASELINE_SAMPLE_COUNT) {
            return;
        }
        const uint16_t baseline_mm =
            distance_window_median(baseline_samples_mm, BASELINE_SAMPLE_COUNT);
        baseline_distance_tenths_cm = baseline_mm;
        baseline_distance_q8_mm = (int32_t)baseline_mm * 256L;
        baseline_valid = true;
        filtered_distance_q8_mm = baseline_distance_q8_mm;
        distance_filter_last_ms = now;
        return;
    }

    // Temporal median rejects an isolated bad batch in addition to the
    // existing median of three independent sensor frames in each batch.
    distance_history_mm[distance_history_next] = (uint16_t)distance_mm;
    distance_history_next = (distance_history_next + 1U) % DISTANCE_HISTORY_COUNT;
    if (distance_history_count < DISTANCE_HISTORY_COUNT) {
        ++distance_history_count;
    }
    const int32_t target_q8 = (int32_t)distance_window_median(
        distance_history_mm, distance_history_count) * 256L;
    const uint32_t dt_ms = now - distance_filter_last_ms;
    distance_filter_last_ms = now;
    // Time-aware low-pass: alpha=dt/(tau+dt). Normal five-minute operation
    // therefore does not inherit the many-sample lag of a fixed-alpha filter.
    const int64_t correction =
        (int64_t)(target_q8 - filtered_distance_q8_mm) * dt_ms;
    filtered_distance_q8_mm +=
        (int32_t)(correction / ((int64_t)DISTANCE_FILTER_TAU_MS + dt_ms));
}

#define RISING_THRESHOLD_TENTHS_PERCENT 100L
#define PEAK_MIN_TENTHS_PERCENT 1000L  // 100% rise doubles baseline height.
#define PEAK_HOLD_MS 10000UL  // Short confirmation for bench testing.
#define COLLAPSE_HOLD_MS 5000UL  // Short confirmation for bench testing.
#define COLLAPSE_DROP_TENTHS_PERCENT 50L  // 5 percentage points below maximum.
#define STARVING_RETURN_TENTHS_PERCENT 100L
typedef enum {
    STARTER_FED,
    STARTER_RISING,
    STARTER_PEAKED,
    STARTER_COLLAPSING,
    STARTER_STARVING
} StarterState;

static StarterState starter_state;
static bool rise_percent_valid;
static int32_t rise_tenths_percent;
static int32_t peak_rise_tenths_percent;
static bool peak_qualified;
static bool peak_hold_active;
static bool decline_hold_active;
static uint32_t peak_hold_started_ms;
static uint32_t decline_hold_started_ms;
static bool peak_candidate_valid;
static int32_t peak_candidate_tenths_percent;
static uint32_t last_state_sample_ms;
static bool state_has_sample;
static bool has_collapsed;

static const char *starter_state_name(void) {
    switch (starter_state) {
        case STARTER_RISING: return "RISING";
        case STARTER_PEAKED: return "PEAKED";
        case STARTER_COLLAPSING: return "COLLAPSING";
        case STARTER_STARVING: return "STARVING";
        default: return "FED";
    }
}

static bool feed_alert_latched;
static uint32_t last_feed_alert_ms;
static uint32_t last_camera_trigger_ms;

static void feed_alert_reset(void) {
    feed_alert_latched = false;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        buzzer_remaining_ms = 0U;
        PORTC &= (uint8_t)~_BV(PC3);
        camera_trigger_remaining_ms = 0U;
        PORTD &= (uint8_t)~_BV(PD7);
    }
}

static void feed_alert_update(uint32_t now) {
    // First alert when a valid height estimate reaches STARVING.
    // Once active, reminders persist until the feeding button resets the cycle.
    const bool start_alert = !feed_alert_latched &&
        display_distance_valid && rise_percent_valid &&
        starter_state == STARTER_STARVING;
    if (start_alert ||
        (feed_alert_latched &&
         (uint32_t)(now - last_feed_alert_ms) >= FEED_ALERT_REPEAT_MS)) {
        feed_alert_latched = true;
        last_feed_alert_ms = now;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            buzzer_remaining_ms = FEED_ALERT_DURATION_MS;
        }
    }
    // ESP32-CAM alert + photo: with the first alert, then hourly while latched.
    if (start_alert ||
        (feed_alert_latched &&
         (uint32_t)(now - last_camera_trigger_ms) >= CAMERA_TRIGGER_REPEAT_MS)) {
        last_camera_trigger_ms = now;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            camera_trigger_remaining_ms = CAMERA_TRIGGER_PULSE_MS;
        }
    }
}

static void starter_reset(void) {
    feed_alert_reset();
    distance_filter_reset();
    starter_state = STARTER_FED;
    rise_percent_valid = false;
    peak_rise_tenths_percent = 0;
    decline_hold_active = false;
        peak_hold_active = false;
    peak_candidate_valid = false;
    state_has_sample = false;
    has_collapsed = false;
    peak_qualified = false;
}

static void starter_measurement(uint32_t distance, uint32_t now) {
    const bool had_valid_rise = rise_percent_valid;
    rise_percent_valid = false;
    const int32_t jar_depth_q8_mm =
        (int32_t)((SENSOR_TO_JAR_BOTTOM_CENTI_CM * 256UL + 5U) / 10UL);
    const int32_t initial_height_q8_mm = jar_depth_q8_mm - baseline_distance_q8_mm;
    if (!baseline_valid || initial_height_q8_mm <= 0 ||
        distance * 10UL > SENSOR_TO_JAR_BOTTOM_CENTI_CM) {
        decline_hold_active = false;
        peak_hold_active = false;
        peak_candidate_valid = false;
        state_has_sample = false;
        return;
    }
    const int32_t height_change_q8_mm =
        baseline_distance_q8_mm - filtered_distance_q8_mm;
    const int32_t calculated_rise =
        (int32_t)(((int64_t)height_change_q8_mm * 1000L) / initial_height_q8_mm);
    const int32_t change = calculated_rise - rise_tenths_percent;
    // Hold changes below one percentage point, comparing to the last reported
    // value so genuine gradual growth accumulates and is eventually shown.
    if (!had_valid_rise || change >= RISE_DEADBAND_TENTHS_PERCENT ||
        change <= -RISE_DEADBAND_TENTHS_PERCENT) {
        rise_tenths_percent = calculated_rise;
    }
    rise_percent_valid = true;

    // Require confirmation from fresh readings after a measurement outage.
    if (!state_has_sample ||
        (uint32_t)(now - last_state_sample_ms) > 2UL * DISTANCE_INTERVAL_MS) {
        decline_hold_active = false;
        peak_hold_active = false;
        peak_candidate_valid = false;
    }
    last_state_sample_ms = now;
    state_has_sample = true;

    // Confirm a higher maximum with two consecutive valid measurements.
    // Use the lower of the pair so one high spike cannot inflate the maximum.
    if (rise_tenths_percent > peak_rise_tenths_percent) {
        if (peak_candidate_valid) {
            const int32_t confirmed =
                rise_tenths_percent < peak_candidate_tenths_percent
                    ? rise_tenths_percent : peak_candidate_tenths_percent;
            if (confirmed > peak_rise_tenths_percent) {
                peak_rise_tenths_percent = confirmed;
            }
        }
        peak_candidate_tenths_percent = rise_tenths_percent;
        peak_candidate_valid = rise_tenths_percent > peak_rise_tenths_percent;
    } else {
        peak_candidate_valid = false;
    }
    // Qualify doubling only after continuously valid readings for the configured peak hold time.
    if (!peak_qualified) {
        if (rise_tenths_percent >= PEAK_MIN_TENTHS_PERCENT) {
            if (!peak_hold_active) {
                peak_hold_active = true;
                peak_hold_started_ms = now;
            }
            if ((uint32_t)(now - peak_hold_started_ms) >= PEAK_HOLD_MS) {
                peak_qualified = true;
            }
        } else {
            peak_hold_active = false;
        }
    }
    const bool below_peak = peak_qualified &&
        peak_rise_tenths_percent - rise_tenths_percent >= COLLAPSE_DROP_TENTHS_PERCENT;
    if (below_peak) {
        if (!decline_hold_active) {
            decline_hold_active = true;
            decline_hold_started_ms = now;
        }
        if ((uint32_t)(now - decline_hold_started_ms) >= COLLAPSE_HOLD_MS) {
            has_collapsed = true;
        }
    } else {
        decline_hold_active = false;
    }

    // These are height-based estimates. Peak means approximately doubled.
    // Once a decline is confirmed, retain that history until the feeding reset.
    if (has_collapsed) {
        starter_state =
            peak_rise_tenths_percent >= PEAK_MIN_TENTHS_PERCENT &&
            rise_tenths_percent <= STARVING_RETURN_TENTHS_PERCENT
                ? STARTER_STARVING : STARTER_COLLAPSING;
    } else if (peak_qualified) {
        starter_state = STARTER_PEAKED;
    } else if (rise_tenths_percent >= RISING_THRESHOLD_TENTHS_PERCENT) {
        starter_state = STARTER_RISING;
    } else {
        starter_state = STARTER_FED;
    }
}

typedef enum {
    TOAST_NEUTRAL,
    TOAST_HAPPY,
    TOAST_SAD
} ToastMood;

static void display_toast(ToastMood mood) {
    // Each source pixel is drawn as a 4x4 block. The face is drawn over the crumb.
    static const char toast[][13] PROGMEM = {
        "   ######   ",
        "  #......#  ",
        " #........# ",
        "#..........#",
        "#..........#",
        " #........# ",
        " #........# ",
        " #........# ",
        " #........# ",
        " #........# ",
        "  ########  ",
    };
    const uint16_t crust = 0xC3A7U;
    const uint16_t crumb = 0xFF19U;
    const uint16_t face = 0x4982U;
    tft_window(19U, 44U);
    for (uint8_t row = 0U; row < 44U; ++row) {
        const uint8_t art_y = row / 4U;
        for (uint8_t x = 0U; x < 128U; ++x) {
            uint16_t color = TFT_BACKGROUND;
            if (x >= 40U && x < 88U) {
                const uint8_t art_x = (x - 40U) / 4U;
                const char pixel = (char)pgm_read_byte(&toast[art_y][art_x]);
                if (pixel == '#') {
                    color = crust;
                } else if (pixel == '.') {
                    color = crumb;
                    const bool eyes = art_y == 5U && (art_x == 3U || art_x == 8U);
                    const bool middle = art_x == 5U || art_x == 6U;
                    const bool corner = art_x == 4U || art_x == 7U;
                    const bool worried_brows = mood == TOAST_SAD &&
                        ((art_y == 3U && (art_x == 4U || art_x == 7U)) ||
                         (art_y == 4U && (art_x == 3U || art_x == 8U)));
                    const bool tears = mood == TOAST_SAD && art_y == 6U &&
                        (art_x == 3U || art_x == 8U);
                    if (tears) {
                        color = 0x05FFU;
                    } else if (eyes || worried_brows ||
                        (mood == TOAST_HAPPY && ((art_y == 7U && corner) ||
                                                (art_y == 8U && middle))) ||
                        (mood == TOAST_SAD && ((art_y == 7U && middle) ||
                                              (art_y == 8U && corner) ||
                                              (art_y == 9U && (art_x == 3U || art_x == 8U)))) ||
                        (mood == TOAST_NEUTRAL && art_y == 7U && middle)) {
                        color = face;
                    }
                }
            }
            tft_spi_byte(color >> 8);
            tft_spi_byte(color & 0xFFU);
        }
    }
    tft_end();
}

static void display_update(uint32_t now) {
    char text[20];
    const bool state_valid = display_distance_valid && rise_percent_valid;
    const char *status = "CHECKING STARTER";
    uint16_t status_color = TFT_WHITE;
    ToastMood mood = TOAST_NEUTRAL;

    if (state_valid) {
        mood = TOAST_HAPPY;
        status_color = TFT_GREEN;
        switch (starter_state) {
            case STARTER_FED:
                status = "FED";
                break;
            case STARTER_RISING:
                status = "RISING";
                break;
            case STARTER_PEAKED:
                status = "AT PEAK";
                break;
            case STARTER_COLLAPSING:
                status = "FALLING";
                status_color = TFT_YELLOW;
                mood = TOAST_SAD;
                break;
            case STARTER_STARVING:
                status = "TIME TO FEED";
                status_color = TFT_RED;
                mood = TOAST_SAD;
                break;
        }
    }

    tft_line(3U, "STARTER MONITOR", TFT_GREEN);
    display_toast(mood);
    tft_line(70U, status, status_color);

    if (display_temperature_valid) {
        const int32_t centi_c = display_temperature_centi_c;
        const uint32_t magnitude = (uint32_t)(centi_c < 0 ? -centi_c : centi_c);
        const uint32_t tenths = (magnitude + 5U) / 10U;
        snprintf(text, sizeof(text), "TEMP %s%lu.%lu C",
                 centi_c < 0 && tenths != 0U ? "-" : "",
                 (unsigned long)(tenths / 10U), (unsigned long)(tenths % 10U));
        tft_line(89U, text, TFT_WHITE);
    } else {
        tft_line(89U, "CHECK TEMP PROBE", TFT_YELLOW);
    }

    if (state_valid) {
        snprintf(text, sizeof(text), "RISE %ld%%",
                 (long)(rise_tenths_percent / 10L));
        tft_line(106U, text, TFT_WHITE);
    } else {
        tft_line(106U, "", TFT_WHITE);
    }

    const uint32_t minutes = (now - feeding_started_ms) / 60000UL;
    if (feeding_count != 0U) {
        snprintf(text, sizeof(text), "FED %luH%02luM AGO",
                 (unsigned long)(minutes / 60U), (unsigned long)(minutes % 60U));
        tft_line(123U, text, TFT_WHITE);
    } else {
        tft_line(123U, "", TFT_WHITE);
    }

    const char *warning = "";
    uint16_t warning_color = TFT_RED;
    if (heater_fault) {
        warning = "HEATER FAULT";
    } else if (!baseline_valid && !servo_settled()) {
        // Expected pause after a feeding; distance is not being read yet.
        warning = "ADDING FLOUR";
        warning_color = TFT_YELLOW;
    } else if (SENSOR_TO_JAR_BOTTOM_CENTI_CM == 0UL ||
               (display_distance_valid && !rise_percent_valid &&
                (baseline_valid ||
                 display_distance_tenths_cm * 10UL >= SENSOR_TO_JAR_BOTTOM_CENTI_CM))) {
        warning = "CHECK JAR DEPTH";
    } else if (!display_distance_valid) {
        warning = "CHECK JAR SENSOR";
    }
    tft_line(145U, warning, warning_color);
}

static void display_feeding_in_progress(void) {
    tft_clear();
    display_toast(TOAST_NEUTRAL);
    tft_line(70U, "FEEDING", TFT_YELLOW);
    tft_line(91U, "HOLD BUTTON", TFT_WHITE);
    tft_line(106U, "WHEN DONE", TFT_WHITE);
}

static void display_reset_after_feeding(void) {
    display_distance_valid = false;
    display_rate_valid = false;
    starter_reset();
    tft_clear();
    tft_line(70U, "CHECKING STARTER", TFT_WHITE);
}

static void take_and_print_sample(uint32_t elapsed_ms, bool sample_distance,
                                  bool sample_temperature) {

    uint32_t distance_tenths_cm = 0;
    const bool distance_valid =
        sample_distance && read_median_distance(&distance_tenths_cm);

    if (distance_valid) {
        distance_filter_update(distance_tenths_cm, elapsed_ms);
    } else if (sample_distance) {
        distance_filter_invalid();
    }

    int32_t temperature_centi_c = display_temperature_centi_c;
    bool temperature_valid = display_temperature_valid;
    if (sample_temperature) {
        temperature_valid = read_temperature_centi_c(&temperature_centi_c);
        display_temperature_valid = temperature_valid;
        display_temperature_centi_c = temperature_centi_c;
    }
    if (sample_distance) {
        display_distance_valid = distance_valid;
        display_rate_valid = false;
        if (!distance_valid) {
            decline_hold_active = false;
        peak_hold_active = false;
            peak_candidate_valid = false;
            state_has_sample = false;
        }
        if (distance_valid) {
            display_distance_tenths_cm = distance_tenths_cm;
            starter_measurement(distance_tenths_cm, elapsed_ms);
        }
    }

    uart_print_u32(elapsed_ms);
    uart_putc(',');
    if (distance_valid) {
        uart_print_fixed((int32_t)distance_tenths_cm, 1U);
    } else if (sample_distance) {
        uart_print("NA");
    }
    uart_putc(',');
    if (temperature_valid) {
        uart_print_fixed(temperature_centi_c, 2U);
    } else {
        uart_print("NA");
    }
    uart_putc(',');
    if (distance_valid && have_previous_distance &&
        elapsed_ms != previous_distance_ms) {
        const int32_t change_tenths_cm =
            (int32_t)distance_tenths_cm - (int32_t)previous_distance_tenths_cm;
        const uint32_t interval_ms = elapsed_ms - previous_distance_ms;
        // Convert tenths of a cm per millisecond to hundredths of a cm per minute.
        const int32_t rate_centi_cm_per_min =
            (int32_t)(((int64_t)change_tenths_cm * 600000L) / interval_ms);

        display_rate_valid = true;
        display_rate_centi_cm_per_min = rate_centi_cm_per_min;
        uart_print_fixed(change_tenths_cm, 1U);
        uart_putc(',');
        uart_print_fixed(rate_centi_cm_per_min, 2U);
    } else {
        uart_putc(',');
    }
    if (distance_valid) {
        previous_distance_tenths_cm = distance_tenths_cm;
        previous_distance_ms = elapsed_ms;
        have_previous_distance = true;
    }
    uart_putc(',');
    uart_print_u32(((uint32_t)heater_pwm * 100U + 127U) / 255U);
    uart_putc(',');
    uart_putc(heater_fault ? '1' : '0');
    uart_putc(',');
    if (baseline_valid) {
        uart_print_fixed((int32_t)baseline_distance_tenths_cm, 1U);
    }
    uart_putc(',');
    if (distance_valid && baseline_valid) {
        // Positive rise means the surface moved closer to the overhead sensor.
        uart_print_fixed((int32_t)baseline_distance_tenths_cm -
                         (int32_t)distance_tenths_cm, 1U);
    }
    uart_putc(',');
    uart_print_u32(elapsed_ms - feeding_started_ms);
    uart_putc(',');
    uart_print_u32(feeding_count);
    uart_putc(',');
    if (distance_valid && rise_percent_valid) {
        uart_print_fixed(rise_tenths_percent, 1U);
    }
    uart_putc(',');
    uart_print(display_distance_valid && rise_percent_valid ?
               starter_state_name() : "UNKNOWN");
    uart_print("\r\n");
}

static void lcd_test_run(void) {
    // The caller has disconnected heater PWM and driven PD5 LOW.
    uart_init();
    uart_print("LCD TEST ONLY; heater OFF\r\n");
    tft_init();
    tft_line(8U, "LCD TEST", TFT_WHITE);
    tft_line(28U, "HEATER OFF", TFT_WHITE);
    tft_line(48U, "RED", TFT_RED);
    tft_line(68U, "GREEN", TFT_GREEN);
    tft_line(88U, "BLUE", 0x001FU);
    tft_line(108U, "0123456789", TFT_WHITE);

    uint32_t seconds = 0U;
    for (;;) {
        char text[17];
        snprintf(text, sizeof(text), "SECONDS %lu", (unsigned long)seconds);
        tft_line(138U, text, TFT_WHITE);
        uart_print("LCD seconds: ");
        uart_print_u32(seconds);
        uart_print("\r\n");
        ++seconds;
        _delay_ms(1000);
    }
}

int main(void) {
    PORTD &= (uint8_t)~(_BV(PD2) | _BV(PD7));
    DDRD |= _BV(PD2) | _BV(PD7);
    PORTC &= (uint8_t)~_BV(PC3);
    DDRC |= _BV(PC3);
    heater_init();
    heater_set_pwm(0U);
    servo_init((uint16_t)(STOP_US * 2U));  // Stopped until a cycle starts.
    if (LCD_TEST_ONLY) {
        lcd_test_run();
    }

    // PD3 feeding button uses the internal pull-up.
    DDRD &= (uint8_t)~_BV(PD3);
    PORTD |= _BV(PD3);
    // PC4/PC5 are reserved for I2C with external, voltage-appropriate pull-ups.
    PORTC &= (uint8_t)~(_BV(PC4) | _BV(PC5));
    DDRC &= (uint8_t)~(_BV(PC4) | _BV(PC5));

    heater_init();
    uart_init();
    adc_init();
    timer_init();
    indicators_init();
    sei();
    tft_init();

    uart_print("VL53L4CD I2C: SDA PC4, SCL PC5; LED PD2; button PD3; "
               "servo PB1; TFT RST PD4\r\n");
    uart_print("elapsed_ms,distance_cm,temperature_c,distance_change_cm,distance_rate_cm_per_min,"
               "heater_duty_pct,heater_fault,baseline_distance_cm,rise_cm,since_feeding_ms,feeding_count,rise_percent,starter_state\r\n");

    uint32_t last_temperature_ms = millis_now();
    uint32_t last_distance_ms = last_temperature_ms;
    uint32_t last_heater_ms = last_temperature_ms;
    heater_update(HEATER_INTERVAL_MS / 1000.0f);
    feeding_started_ms = last_temperature_ms;
    starter_reset();
    take_and_print_sample(last_temperature_ms, true, true);
    display_update(millis_now());
    uint32_t last_display_ms = millis_now();

    for (;;) {
        uint8_t button_events;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            button_events = feed_button_events;
            feed_button_events = 0U;
        }
        const bool feeding_requested =
            (button_events & FEED_BUTTON_LONG_EVENT) != 0U;
        if (feeding_requested) {
            feeding_in_progress = false;
            feeding_started_ms = millis_now();
            ++feeding_count;
            baseline_valid = false;
            have_previous_distance = false;
            heater_set_pwm(0U);
            heater_restart_pending = true;
            // Water is in; drop the flour. servo_update() runs the cycle.
            servo_start_cycle();
            display_reset_after_feeding();
            // Temperature only for now. Distance sampling, and so the
            // five-batch baseline, waits until the servo has closed and the
            // flour has settled (see the main-loop gate below).
            take_and_print_sample(feeding_started_ms, false, true);
            const uint32_t resumed_ms = millis_now();
            last_distance_ms = resumed_ms;
            last_temperature_ms = resumed_ms;
            last_heater_ms = resumed_ms;
            heater_update(HEATER_INTERVAL_MS / 1000.0f);
        } else if ((button_events & FEED_BUTTON_SHORT_EVENT) != 0U) {
            feeding_in_progress = true;
            feed_alert_reset();
            heater_set_pwm(0U);
            heater_restart_pending = true;
            display_feeding_in_progress();
            uart_print("# Feeding in progress; readings paused; heater off\r\n");
        }
        servo_update(millis_now());
        if (feeding_in_progress) {
            // The timer ISR still processes the button. Sensor reads,
            // heating, reminders and dashboard refresh wait for a long press.
            _delay_ms(1);
            continue;
        }

        const uint32_t now = millis_now();
        const uint32_t heater_elapsed_ms = now - last_heater_ms;
        if (heater_elapsed_ms >= HEATER_INTERVAL_MS) {
            last_heater_ms = now;
            heater_update(heater_elapsed_ms / 1000.0f);
        }
        const bool sample_temperature =
            (uint32_t)(now - last_temperature_ms) >= TEMPERATURE_INTERVAL_MS;
        // Baseline acquisition stays quick even outside video-test mode.
        const uint32_t distance_interval_ms =
            baseline_valid ? DISTANCE_INTERVAL_MS : 500UL;
        // Hold off a new baseline while flour is pouring or settling.
        // Keep the schedule current so sampling resumes at the normal pace
        // instead of firing a burst of catch-up readings.
        const bool distance_allowed = baseline_valid || servo_settled();
        if (!distance_allowed) {
            last_distance_ms = now;
        }
        const bool sample_distance = distance_allowed &&
            (uint32_t)(now - last_distance_ms) >= distance_interval_ms;
        if (sample_temperature || sample_distance) {
            if (sample_temperature) {
                last_temperature_ms += TEMPERATURE_INTERVAL_MS;
            }
            if (sample_distance) {
                last_distance_ms += distance_interval_ms;
            }
            take_and_print_sample(now, sample_distance, sample_temperature);
        }
        const uint32_t display_now = millis_now();
        feed_alert_update(display_now);
        if ((uint32_t)(display_now - last_display_ms) >= DISPLAY_INTERVAL_MS || feeding_requested) {
            last_display_ms = display_now;
            display_update(display_now);
        }
    }
}
