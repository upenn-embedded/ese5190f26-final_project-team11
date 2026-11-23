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

// Set to 0 after bench testing to restore minute-scale operation.
#define FAST_TEST_MODE 1
#define DISPLAY_INTERVAL_MS 500UL
#if FAST_TEST_MODE
#define TEMPERATURE_INTERVAL_MS 3000UL
#define DISTANCE_INTERVAL_MS 500UL
#else
#define TEMPERATURE_INTERVAL_MS 60000UL
#define DISTANCE_INTERVAL_MS 300000UL
#endif
#define ECHO_TIMEOUT_TICKS 60000U
#define DISTANCE_PING_COUNT 3U
#define DISTANCE_PING_GAP_MS 100U

#define FIXED_RESISTOR_OHMS 10000.0f
#define THERMISTOR_NOMINAL_OHMS 10000.0f
#define THERMISTOR_NOMINAL_TEMP_K 298.15f
#define THERMISTOR_BETA 3950.0f

// Connect a normally-open feeding button between PC5 and GND.
#define FEED_BUTTON_DEBOUNCE_MS 30U

// PC4 -> series resistor -> LED anode; LED cathode -> GND.
// PC3 -> series resistor -> small passive piezo; other terminal -> GND.
#define FEED_ALERT_DURATION_MS 2000U
#define FEED_ALERT_REPEAT_MS 180000UL
#define INDICATOR_PWM_LEVELS 64U

static volatile uint8_t heater_led_levels;
static volatile uint16_t buzzer_remaining_ms;

static void indicators_init(void) {
    PORTC &= (uint8_t)~(_BV(PC4) | _BV(PC3));
    DDRC |= _BV(PC4) | _BV(PC3);
    // Timer2 CTC, 16 MHz / 8 / 250 = 8 kHz software-output tick.
    // Compare outputs stay disconnected so SPI MOSI on PB3 is unaffected.
    TCCR2A = _BV(WGM21);
    OCR2A = 249U;
    TCNT2 = 0U;
    TIFR2 = _BV(OCF2A);
    TIMSK2 = _BV(OCIE2A);
    TCCR2B = _BV(CS21);
}

ISR(TIMER2_COMPA_vect) {
    static uint8_t led_phase;
    static uint8_t tone_phase;

    // PC4 software PWM, 8 kHz / 64 = 125 Hz.
    if (led_phase < heater_led_levels) {
        PORTC |= _BV(PC4);
    } else {
        PORTC &= (uint8_t)~_BV(PC4);
    }
    led_phase = (led_phase + 1U) & (INDICATOR_PWM_LEVELS - 1U);

    // Passive piezo: 2 kHz, 25% duty. Volume also depends on hardware.
    if (buzzer_remaining_ms != 0U && tone_phase == 0U) {
        PORTC |= _BV(PC3);
    } else {
        PORTC &= (uint8_t)~_BV(PC3);
    }
    tone_phase = (tone_phase + 1U) & 3U;
}

static volatile uint32_t system_millis;
static volatile bool feed_button_event;
static uint8_t feed_button_count;
static bool feed_button_pressed;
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
    const bool pressed = (PINC & _BV(PC5)) == 0U;
    if (pressed == feed_button_pressed) {
        feed_button_count = 0U;
    } else if (++feed_button_count >= FEED_BUTTON_DEBOUNCE_MS) {
        feed_button_count = 0U;
        feed_button_pressed = pressed;
        if (pressed) {
            feed_button_event = true;
            buzzer_remaining_ms = 0U;  // Silence as soon as the press is debounced.
        }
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

    // Timer1 runs at 2 MHz (0.5 us per tick) to measure the ECHO pulse.
    TCCR1A = 0;
    TCCR1B = (1U << CS11);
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
    // Track actual commanded duty, including zero on heater faults.
    heater_led_levels =
        (uint8_t)(((uint16_t)pwm * INDICATOR_PWM_LEVELS + 127U) / 255U);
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

static bool read_distance_tenths_cm(uint32_t *distance_tenths_cm) {
    // Trigger pulse: at least 10 us HIGH.
    PORTD &= (uint8_t)~(1U << PD2);
    _delay_us(2);
    PORTD |= (1U << PD2);
    _delay_us(10);
    PORTD &= (uint8_t)~(1U << PD2);

    // Wait for ECHO to rise, timing out after 30 ms.
    TCNT1 = 0;
    while ((PIND & (1U << PD3)) == 0U) {
        if (TCNT1 >= ECHO_TIMEOUT_TICKS) {
            return false;
        }
    }

    // Measure the full HIGH pulse. At 2 MHz, one timer tick is 0.5 us.
    TCNT1 = 0;
    while ((PIND & (1U << PD3)) != 0U) {
        if (TCNT1 >= ECHO_TIMEOUT_TICKS) {
            return false;
        }
    }

    const uint16_t pulse_ticks = TCNT1;
    // Distance (cm) ~= pulse width (us) / 58; return tenths of a cm.
    *distance_tenths_cm =
        ((uint32_t)pulse_ticks * 5U + 29U) / 58U;
    return true;
}

static bool read_median_distance(uint32_t *distance_tenths_cm) {
    uint32_t sum = 0U;
    uint32_t minimum = UINT32_MAX;
    uint32_t maximum = 0U;
    uint8_t valid_pings = 0U;

    for (uint8_t ping = 0; ping < DISTANCE_PING_COUNT; ++ping) {
        if (ping > 0U) {
            _delay_ms(DISTANCE_PING_GAP_MS);
        }
        uint32_t distance;
        if (read_distance_tenths_cm(&distance)) {
            sum += distance;
            if (distance < minimum) {
                minimum = distance;
            }
            if (distance > maximum) {
                maximum = distance;
            }
            ++valid_pings;
        }
    }

    // A median of three needs three valid echoes. Reject incomplete batches.
    if (valid_pings != 3U) {
        return false;
    }
    *distance_tenths_cm = sum - minimum - maximum;
    return true;
}

// Original register-level SPI0 and ST7735R implementation.
// Protocol reference: https://www.adafruit.com/datasheets/ST7735R_V0.2.pdf
// CS=PB2, D/C=PB0, RESET=PB1, MOSI=PB3, SCK=PB5, LITE=PD6.
// Portrait 128x160. Some panel revisions need different offsets/color order.
#define TFT_X_OFFSET 0U
#define TFT_Y_OFFSET 0U
#define TFT_MADCTL 0xC0U
#define TFT_WHITE 0xFFFFU
#define TFT_GREEN 0x07E0U
#define TFT_RED 0xF800U
#define TFT_DEEP_RED 0xB800U
#define TFT_YELLOW 0xFFE0U
#define TFT_YELLOW_GREEN 0xAFE0U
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
    // Set CS and reset idle HIGH before enabling their outputs.
    PORTB |= _BV(PB2) | _BV(PB1);
    DDRB |= _BV(PB0) | _BV(PB1) | _BV(PB2) | _BV(PB3) | _BV(PB5);
    DDRD |= _BV(PD6);
    PORTD &= (uint8_t)~_BV(PD6);  // Backlight off while clearing panel.
    // SPI0 master, mode 0, MSB first, F_CPU/4 = 4 MHz.
    SPCR0 = _BV(SPE) | _BV(MSTR);
    SPSR0 = 0;
    PORTB &= (uint8_t)~_BV(PB1);
    _delay_ms(20);
    PORTB |= _BV(PB1);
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
static uint32_t display_distance_ms;
static bool display_rate_valid;
static int32_t display_rate_centi_cm_per_min;

// Percentage rise is change in starter HEIGHT / height at feeding.
// An ultrasonic gap alone cannot supply the denominator.
#ifndef SENSOR_TO_JAR_BOTTOM_TENTHS_CM
#define SENSOR_TO_JAR_BOTTOM_TENTHS_CM 300UL  // 30 cm, measured from sensor face.
// Recheck this distance if the sensor mount or jar changes.
#endif
#define RISING_THRESHOLD_TENTHS_PERCENT 100L
#define PEAK_MIN_TENTHS_PERCENT 900L  // 90% rise is approximately doubled.
#define COLLAPSE_DROP_TENTHS_PERCENT 50L  // 5 percentage points below maximum.
#define COLLAPSE_CONFIRM_SAMPLES 2U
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
static uint8_t decline_samples;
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

static uint16_t starter_state_color(void) {
    switch (starter_state) {
        case STARTER_RISING: return TFT_YELLOW_GREEN;
        case STARTER_PEAKED: return TFT_GREEN;
        case STARTER_COLLAPSING: return TFT_RED;
        case STARTER_STARVING: return TFT_DEEP_RED;
        default: return TFT_YELLOW;
    }
}

static bool feed_alert_latched;
static uint32_t last_feed_alert_ms;

static void feed_alert_reset(void) {
    feed_alert_latched = false;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        buzzer_remaining_ms = 0U;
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
}

static void starter_reset(void) {
    feed_alert_reset();
    starter_state = STARTER_FED;
    rise_percent_valid = false;
    peak_rise_tenths_percent = 0;
    decline_samples = 0U;
    peak_candidate_valid = false;
    state_has_sample = false;
    has_collapsed = false;
}

static void starter_measurement(uint32_t distance, uint32_t now) {
    rise_percent_valid = false;
    const int32_t initial_height =
        (int32_t)SENSOR_TO_JAR_BOTTOM_TENTHS_CM -
        (int32_t)baseline_distance_tenths_cm;
    if (!baseline_valid || initial_height <= 0 ||
        distance > SENSOR_TO_JAR_BOTTOM_TENTHS_CM) {
        decline_samples = 0U;
        peak_candidate_valid = false;
        state_has_sample = false;
        return;
    }
    const int32_t height_change =
        (int32_t)baseline_distance_tenths_cm - (int32_t)distance;
    rise_tenths_percent = (int32_t)(((int64_t)height_change * 1000L) / initial_height);
    rise_percent_valid = true;

    // Require confirmation from fresh readings after a measurement outage.
    if (!state_has_sample ||
        (uint32_t)(now - last_state_sample_ms) > 2UL * DISTANCE_INTERVAL_MS) {
        decline_samples = 0U;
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
    const bool below_peak =
        peak_rise_tenths_percent >= RISING_THRESHOLD_TENTHS_PERCENT &&
        peak_rise_tenths_percent - rise_tenths_percent >= COLLAPSE_DROP_TENTHS_PERCENT;
    if (below_peak) {
        if (decline_samples < COLLAPSE_CONFIRM_SAMPLES) {
            ++decline_samples;
        }
        if (decline_samples >= COLLAPSE_CONFIRM_SAMPLES) {
            has_collapsed = true;
        }
    } else {
        decline_samples = 0U;
    }

    // These are height-based estimates. Peak means approximately doubled.
    // Once a decline is confirmed, retain that history until the feeding reset.
    if (has_collapsed) {
        starter_state =
            peak_rise_tenths_percent >= PEAK_MIN_TENTHS_PERCENT &&
            rise_tenths_percent <= STARVING_RETURN_TENTHS_PERCENT
                ? STARTER_STARVING : STARTER_COLLAPSING;
    } else if (peak_rise_tenths_percent >= PEAK_MIN_TENTHS_PERCENT) {
        starter_state = STARTER_PEAKED;
    } else if (rise_tenths_percent >= RISING_THRESHOLD_TENTHS_PERCENT) {
        starter_state = STARTER_RISING;
    } else {
        starter_state = STARTER_FED;
    }
}

// Integer formatting avoids pulling floating-point printf into flash.
static void display_fixed_line(uint8_t y, const char *label, int32_t value,
                               uint8_t decimals, const char *unit) {
    char text[17];
    const uint32_t magnitude = value < 0 ? (uint32_t)(-value) : (uint32_t)value;
    const uint16_t scale = decimals == 2U ? 100U : 10U;
    snprintf(text, sizeof(text), "%s%s%lu.%0*lu%s", label,
             value < 0 ? "-" : "", (unsigned long)(magnitude / scale),
             decimals, (unsigned long)(magnitude % scale), unit);
    tft_line(y, text, TFT_WHITE);
}

static void display_update(uint32_t now) {
    char text[17];
    tft_line(3U, "STARTER MONITOR", TFT_GREEN);
    tft_line(23U, "TEMPERATURE", TFT_WHITE);
    if (display_temperature_valid) {
        display_fixed_line(37U, "", display_temperature_centi_c, 2U, " C");
    } else {
        tft_line(37U, "SENSOR ERROR", TFT_RED);
    }
    tft_line(57U, "RISE SINCE FED", TFT_WHITE);
    if (display_distance_valid && rise_percent_valid) {
        display_fixed_line(71U, "", rise_tenths_percent, 1U, " %");
    } else {
        tft_line(71U, "RISE NA", TFT_WHITE);
    }
    tft_line(91U, "ESTIMATED STATE", TFT_WHITE);
    if (display_distance_valid && rise_percent_valid) {
        tft_line(105U, starter_state_name(), starter_state_color());
    } else {
        tft_line(105U, "UNKNOWN", TFT_WHITE);
    }
    const uint32_t minutes = (now - feeding_started_ms) / 60000UL;
    if (FAST_TEST_MODE) {
        snprintf(text, sizeof(text), "FED %luM %02luS",
                 (unsigned long)minutes,
                 (unsigned long)(((now - feeding_started_ms) / 1000UL) % 60U));
    } else {
        snprintf(text, sizeof(text), "FED %luH %02luM",
                 (unsigned long)(minutes / 60U), (unsigned long)(minutes % 60U));
    }
    tft_line(125U, text, TFT_WHITE);
    if (heater_fault) {
        tft_line(145U, "HEATER FAULT", TFT_RED);
    } else if (HEATER_ENABLED) {
        snprintf(text, sizeof(text), "HEAT %u PCT",
                 (unsigned int)(((uint32_t)heater_pwm * 100U + 127U) / 255U));
        tft_line(145U, text, TFT_YELLOW);
    } else if (SENSOR_TO_JAR_BOTTOM_TENTHS_CM == 0UL) {
        tft_line(145U, "SET JAR DEPTH", TFT_RED);
    } else if (!baseline_valid) {
        tft_line(145U, "BASELINE PENDING", TFT_RED);
    } else if (!display_distance_valid) {
        tft_line(145U, "CHECK DISTANCE", TFT_RED);
    } else if (!rise_percent_valid) {
        tft_line(145U, "CHECK JAR DEPTH", TFT_RED);
    } else {
        snprintf(text, sizeof(text), FAST_TEST_MODE ? "RISE AGE %luS" : "RISE AGE %luM",
                 (unsigned long)((now - display_distance_ms) /
                                 (FAST_TEST_MODE ? 1000UL : 60000UL)));
        tft_line(145U, text, TFT_WHITE);
    }
}

static void display_reset_after_feeding(void) {
    display_distance_valid = false;
    display_rate_valid = false;
    starter_reset();
    tft_clear();
    tft_line(71U, "NEW BASELINE...", TFT_GREEN);
}

static void take_and_print_sample(uint32_t elapsed_ms, bool sample_distance,
                                  bool sample_temperature) {

    uint32_t distance_tenths_cm = 0;
    const bool distance_valid =
        sample_distance && read_median_distance(&distance_tenths_cm);

    if (distance_valid && !baseline_valid) {
        baseline_distance_tenths_cm = distance_tenths_cm;
        baseline_valid = true;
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
            decline_samples = 0U;
            peak_candidate_valid = false;
            state_has_sample = false;
        }
        if (distance_valid) {
            display_distance_tenths_cm = distance_tenths_cm;
            display_distance_ms = elapsed_ms;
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
    PORTC &= (uint8_t)~(_BV(PC4) | _BV(PC3));
    DDRC |= _BV(PC4) | _BV(PC3);
    heater_init();
    heater_set_pwm(0U);
    if (LCD_TEST_ONLY) {
        lcd_test_run();
    }

    // PD2 output for TRIG; PD3 input for ECHO.
    DDRD |= (1U << PD2);
    DDRD &= (uint8_t)~(1U << PD3);
    PORTD &= (uint8_t)~(1U << PD2);

    DDRC &= (uint8_t)~_BV(PC5);
    PORTC |= _BV(PC5);  // Internal pull-up, pressed = LOW.

    heater_init();
    uart_init();
    adc_init();
    timer_init();
    indicators_init();
    sei();
    tft_init();

    uart_print("US-100 trigger/echo mode; jumper removed\r\n");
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
        bool feeding_requested;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            feeding_requested = feed_button_event;
            feed_button_event = false;
        }
        if (feeding_requested) {
            feeding_started_ms = millis_now();
            ++feeding_count;
            baseline_valid = false;
            have_previous_distance = false;
            display_reset_after_feeding();
            // Capture the new baseline immediately with the three-ping median.
            // If capture fails, the next valid scheduled reading establishes it.
            take_and_print_sample(feeding_started_ms, true, true);
            last_distance_ms = feeding_started_ms;
        }

        const uint32_t now = millis_now();
        const uint32_t heater_elapsed_ms = now - last_heater_ms;
        if (heater_elapsed_ms >= HEATER_INTERVAL_MS) {
            last_heater_ms = now;
            heater_update(heater_elapsed_ms / 1000.0f);
        }
        const bool sample_temperature =
            (uint32_t)(now - last_temperature_ms) >= TEMPERATURE_INTERVAL_MS;
        const bool sample_distance =
            (uint32_t)(now - last_distance_ms) >= DISTANCE_INTERVAL_MS;
        if (sample_temperature || sample_distance) {
            if (sample_temperature) {
                last_temperature_ms += TEMPERATURE_INTERVAL_MS;
            }
            if (sample_distance) {
                last_distance_ms += DISTANCE_INTERVAL_MS;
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
