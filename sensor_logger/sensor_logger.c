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

// Active-high PWM control input of an external TEC driver on PB3 (OC2A).
#define HEATER_INTERVAL_MS 1000UL
#define HEATER_SETPOINT_C 25.0f
#define HEATER_CUTOFF_CENTI_C 3500
#define HEATER_MIN_VALID_CENTI_C 0
#define HEATER_MAX_PWM 76U  // 76 / 255 is approximately 30% duty.
#define HEATER_KP 0.08f      // Duty fraction per degree C.
#define HEATER_KI 0.0005f    // Duty fraction per degree C-second.
#define HEATER_KD 0.10f      // Duty fraction per degree C/sec.

#define TEMPERATURE_INTERVAL_MS 60000UL
#define DISTANCE_INTERVAL_MS 300000UL
#define ECHO_TIMEOUT_TICKS 60000U
#define DISTANCE_PING_COUNT 3U
#define DISTANCE_PING_GAP_MS 100U

#define FIXED_RESISTOR_OHMS 10000.0f
#define THERMISTOR_NOMINAL_OHMS 10000.0f
#define THERMISTOR_NOMINAL_TEMP_K 298.15f
#define THERMISTOR_BETA 3950.0f

static volatile uint32_t system_millis;

ISR(TIMER0_COMPA_vect) {
    ++system_millis;
}

static uint32_t millis_now(void) {
    uint32_t value;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        value = system_millis;
    }
    return value;
}

static void timer_init(void) {
    // Timer0 CTC interrupt every 1 ms at 16 MHz, prescaler 64.
    TCCR0A = (1U << WGM01);
    TCCR0B = (1U << CS01) | (1U << CS00);
    OCR0A = 249U;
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
    PORTB &= (uint8_t)~_BV(PB3);
    DDRB |= _BV(PB3);
    // Timer2 phase-correct PWM, prescaler 64: about 490 Hz at 16 MHz.
    TCCR2A = _BV(WGM20);
    OCR2A = 0;
    TCCR2B = _BV(CS22);
}

static void heater_set_pwm(uint8_t pwm) {
    OCR2A = pwm;
    // At zero, disconnect the timer and drive PB3 low through PORTB.
    TCCR2A = _BV(WGM20) | (pwm != 0U ? _BV(COM2A1) : 0U);
    heater_pwm = pwm;
}

static void heater_update(float dt_seconds) {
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

static bool read_average_distance(uint32_t *distance_tenths_cm) {
    uint32_t sum = 0;
    uint8_t valid_pings = 0;

    for (uint8_t ping = 0; ping < DISTANCE_PING_COUNT; ++ping) {
        if (ping > 0U) {
            _delay_ms(DISTANCE_PING_GAP_MS);
        }
        uint32_t distance;
        if (read_distance_tenths_cm(&distance)) {
            sum += distance;
            ++valid_pings;
        }
    }

    if (valid_pings < 2U) {
        return false;
    }
    *distance_tenths_cm = (sum + valid_pings / 2U) / valid_pings;
    return true;
}

static void take_and_print_sample(uint32_t elapsed_ms, bool sample_distance) {
    static bool have_previous_distance;
    static uint32_t previous_distance_tenths_cm;
    static uint32_t previous_distance_ms;

    uint32_t distance_tenths_cm = 0;
    const bool distance_valid =
        sample_distance && read_average_distance(&distance_tenths_cm);

    int32_t temperature_centi_c = 0;
    const bool temperature_valid =
        read_temperature_centi_c(&temperature_centi_c);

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
    if (distance_valid && have_previous_distance) {
        const int32_t change_tenths_cm =
            (int32_t)distance_tenths_cm - (int32_t)previous_distance_tenths_cm;
        const uint32_t interval_ms = elapsed_ms - previous_distance_ms;
        // Convert tenths of a cm per millisecond to hundredths of a cm per minute.
        const int32_t rate_centi_cm_per_min =
            (int32_t)(((int64_t)change_tenths_cm * 600000L) / interval_ms);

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
    uart_print("\r\n");
}

int main(void) {
    // PD2 output for TRIG; PD3 input for ECHO.
    DDRD |= (1U << PD2);
    DDRD &= (uint8_t)~(1U << PD3);
    PORTD &= (uint8_t)~(1U << PD2);

    heater_init();
    uart_init();
    adc_init();
    timer_init();
    sei();

    uart_print("US-100 trigger/echo mode; jumper removed\r\n");
    uart_print("elapsed_ms,distance_cm,temperature_c,distance_change_cm,distance_rate_cm_per_min,"
               "heater_duty_pct,heater_fault\r\n");

    uint32_t last_temperature_ms = millis_now();
    uint32_t last_distance_ms = last_temperature_ms;
    uint32_t last_heater_ms = last_temperature_ms;
    heater_update(HEATER_INTERVAL_MS / 1000.0f);
    take_and_print_sample(0U, true);

    for (;;) {
        const uint32_t now = millis_now();
        const uint32_t heater_elapsed_ms = now - last_heater_ms;
        if (heater_elapsed_ms >= HEATER_INTERVAL_MS) {
            last_heater_ms = now;
            heater_update(heater_elapsed_ms / 1000.0f);
        }
        if ((uint32_t)(now - last_temperature_ms) >= TEMPERATURE_INTERVAL_MS) {
            last_temperature_ms += TEMPERATURE_INTERVAL_MS;
            const bool sample_distance =
                (uint32_t)(now - last_distance_ms) >= DISTANCE_INTERVAL_MS;
            if (sample_distance) {
                last_distance_ms += DISTANCE_INTERVAL_MS;
            }
            take_and_print_sample(now, sample_distance);
        }
    }
}
