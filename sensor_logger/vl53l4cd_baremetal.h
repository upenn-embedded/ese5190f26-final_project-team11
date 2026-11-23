#ifndef STARTER_VL53L4CD_BAREMETAL_H
#define STARTER_VL53L4CD_BAREMETAL_H

// Original register-level implementation for this project, included after
// millis_now(), uart_print(), heater_set_pwm() and the AVR headers.
// No Arduino Wire, ST driver functions, or Lab 3 implementation is linked.
// Protocol facts: ST DS13812, UM2931 and the ST register definitions.
// https://www.st.com/resource/en/datasheet/vl53l4cd.pdf
// https://www.st.com/resource/en/user_manual/um2931-a-guide-to-using-the-vl53l4cd-ultra-lite-driver-uld-stmicroelectronics.pdf
// PC4=SDA0, PC5=SCL0. External pull-ups/level shifting must suit the breakout.
// Internal pull-ups are disabled to avoid pulling a lower-voltage sensor to 5V.

#include "vl53l4cd_register_image.h"

#define TOF_ADDRESS_7BIT 0x29U
#define TOF_I2C_TIMEOUT_MS 3UL
#define TOF_BOOT_TIMEOUT_MS 1000UL
#define TOF_CALIBRATION_TIMEOUT_MS 1000UL
#define TOF_FRAME_TIMEOUT_MS 150UL
#define TOF_RETRY_MS 5000UL
#define TOF_MEASUREMENTS 3U

static bool tof_configured;
static bool tof_attempted;
static uint32_t tof_last_attempt_ms;
static const char *tof_stage = "idle";
static uint8_t tof_failed_i2c_status = 255U;
static bool tof_transfer_timed_out;
static uint16_t tof_sensor_id;
static uint8_t tof_last_boot;
static uint8_t tof_last_ready;
static uint8_t tof_last_range_status = 255U;
static uint16_t tof_last_distance_mm;

static bool twi0_wait(void) {
    const uint32_t started = millis_now();
    while ((TWCR0 & _BV(TWINT)) == 0U) {
        if ((uint32_t)(millis_now() - started) >= TOF_I2C_TIMEOUT_MS) {
            tof_transfer_timed_out = true;
            tof_failed_i2c_status = TWSR0 & 0xF8U;
            return false;
        }
    }
    return true;
}

static bool twi0_stop(void) {
    TWCR0 = _BV(TWINT) | _BV(TWEN) | _BV(TWSTO);
    const uint32_t started = millis_now();
    while ((TWCR0 & _BV(TWSTO)) != 0U) {
        if ((uint32_t)(millis_now() - started) >= TOF_I2C_TIMEOUT_MS) {
            TWCR0 = 0U;
            tof_transfer_timed_out = true;
            return false;
        }
    }
    return true;
}

static bool twi0_send(uint8_t byte, uint8_t expected_status) {
    TWDR0 = byte;
    TWCR0 = _BV(TWINT) | _BV(TWEN);
    const bool completed = twi0_wait();
    const uint8_t status = TWSR0 & 0xF8U;
    if (!completed || status != expected_status) {
        tof_failed_i2c_status = status;
        return false;
    }
    return true;
}

static bool twi0_start(uint8_t address_byte) {
    TWCR0 = _BV(TWINT) | _BV(TWSTA) | _BV(TWEN);
    if (!twi0_wait()) {
        return false;
    }
    const uint8_t status = TWSR0 & 0xF8U;
    if (status != 0x08U && status != 0x10U) {
        tof_failed_i2c_status = status;
        return false;
    }
    return twi0_send(address_byte, (address_byte & 1U) ? 0x40U : 0x18U);
}

static bool tof_write(uint16_t reg, const uint8_t *data, uint8_t length) {
    bool ok = twi0_start(TOF_ADDRESS_7BIT << 1);
    if (ok) {
        ok = twi0_send((uint8_t)(reg >> 8), 0x28U) &&
             twi0_send((uint8_t)reg, 0x28U);
    }
    for (uint8_t index = 0U; ok && index < length; ++index) {
        ok = twi0_send(data[index], 0x28U);
    }
    const bool stopped = twi0_stop();
    return ok && stopped;
}

static bool tof_read(uint16_t reg, uint8_t *data, uint8_t length) {
    if (length == 0U) {
        return false;
    }
    bool ok = twi0_start(TOF_ADDRESS_7BIT << 1);
    if (ok) {
        ok = twi0_send((uint8_t)(reg >> 8), 0x28U) &&
             twi0_send((uint8_t)reg, 0x28U) &&
             twi0_start((TOF_ADDRESS_7BIT << 1) | 1U);
    }
    for (uint8_t index = 0U; ok && index < length; ++index) {
        const bool more = index + 1U < length;
        TWCR0 = _BV(TWINT) | _BV(TWEN) | (more ? _BV(TWEA) : 0U);
        ok = twi0_wait() && (TWSR0 & 0xF8U) == (more ? 0x50U : 0x58U);
        if (ok) {
            data[index] = TWDR0;
        } else {
            tof_failed_i2c_status = TWSR0 & 0xF8U;
        }
    }
    const bool stopped = twi0_stop();
    return ok && stopped;
}

static bool tof_write_byte(uint16_t reg, uint8_t value) {
    return tof_write(reg, &value, 1U);
}

static bool tof_write_word(uint16_t reg, uint16_t value) {
    const uint8_t bytes[2] = {(uint8_t)(value >> 8), (uint8_t)value};
    return tof_write(reg, bytes, sizeof(bytes));
}

static bool twi0_release_clock(void) {
    DDRC &= (uint8_t)~_BV(PC5);
    const uint32_t started = millis_now();
    while ((PINC & _BV(PC5)) == 0U) {
        if ((uint32_t)(millis_now() - started) >= TOF_I2C_TIMEOUT_MS) {
            return false;
        }
    }
    _delay_us(5);
    return true;
}

static bool twi0_init(void) {
    TWCR0 = 0U;
    PORTC &= (uint8_t)~(_BV(PC4) | _BV(PC5));
    DDRC &= (uint8_t)~(_BV(PC4) | _BV(PC5));
    if (!twi0_release_clock()) {
        return false;
    }
    // Open-drain bus recovery: clock a stuck slave, never drive either line HIGH.
    for (uint8_t pulse = 0U; pulse < 9U && !(PINC & _BV(PC4)); ++pulse) {
        DDRC |= _BV(PC5);
        _delay_us(5);
        if (!twi0_release_clock()) {
            return false;
        }
    }
    if ((PINC & _BV(PC4)) == 0U) {
        return false;
    }
    // Generate a STOP after recovery.
    DDRC |= _BV(PC5) | _BV(PC4);
    _delay_us(5);
    if (!twi0_release_clock()) {
        DDRC &= (uint8_t)~_BV(PC4);
        return false;
    }
    DDRC &= (uint8_t)~_BV(PC4);
    _delay_us(5);
    TWSR0 = 0U;  // Prescaler 1.
    TWBR0 = (uint8_t)((F_CPU / 100000UL - 16UL) / 2UL);
    TWCR0 = _BV(TWEN);
    return true;
}

static bool tof_wait_ready(uint32_t timeout_ms) {
    const uint32_t started = millis_now();
    do {
        uint8_t status;
        // Configuration selects active-LOW ready status.
        if (!tof_read(0x0031U, &status, 1U)) {
            return false;
        }
        tof_last_ready = status;
        if ((status & 1U) == 0U) {
            return true;
        }
        _delay_ms(1);
    } while ((uint32_t)(millis_now() - started) < timeout_ms);
    return false;
}

// Sensor timeout format: an eight-bit mantissa and an eight-bit exponent.
static bool tof_timeout_register(uint64_t scaled_budget, uint64_t tick,
                                 uint16_t *encoded) {
    if (tick == 0U) {
        return false;
    }
    uint64_t cycles = (scaled_budget + tick / 2U) / tick;
    if (cycles < 2U) {
        return false;
    }
    --cycles;
    uint8_t exponent = 0U;
    while (cycles > 255U) {
        cycles >>= 1;
        ++exponent;
    }
    *encoded = ((uint16_t)exponent << 8) | (uint8_t)cycles;
    return true;
}

static bool tof_configure_timing(void) {
    tof_stage = "oscillator/timing";
    uint8_t bytes[2];
    if (!tof_read(0x0006U, bytes, sizeof(bytes))) {
        return false;
    }
    const uint16_t oscillator = ((uint16_t)bytes[0] << 8) | bytes[1];
    if (oscillator == 0U) {
        return false;
    }
    // Fixed 50 ms continuous ranging budget, derived from sensor oscillator.
    // Hardware timing units follow ST's oscillator calibration relationship.
    const uint64_t macro_clock = (2304ULL * (0x40000000UL / oscillator)) >> 6;
    const uint64_t budget = (50000ULL - 2500ULL) << 12;
    uint16_t timing_a;
    uint16_t timing_b;
    if (!tof_timeout_register(budget, macro_clock * 16U / 64U, &timing_a) ||
        !tof_timeout_register(budget, macro_clock * 12U / 64U, &timing_b)) {
        return false;
    }
    const uint8_t continuous_period[4] = {0U, 0U, 0U, 0U};
    return tof_write(0x006CU, continuous_period, sizeof(continuous_period)) &&
           tof_write_word(0x005EU, timing_a) &&
           tof_write_word(0x0061U, timing_b);
}

static bool tof_initialize(void) {
    tof_stage = "bus/pullups";
    if (!twi0_init()) {
        return false;
    }
    tof_stage = "identity";
    uint8_t identity[2];
    if (!tof_read(0x010FU, identity, sizeof(identity))) {
        return false;
    }
    tof_sensor_id = ((uint16_t)identity[0] << 8) | identity[1];
    if (tof_sensor_id != 0xEBAAU) {
        return false;
    }
    // Follow ST's normal power-on initialization: await boot without
    // issuing an additional software reset on every retry.
    tof_stage = "boot";
    const uint32_t boot_started = millis_now();
    uint8_t boot_status = 0U;
    bool boot_ready = false;
    do {
        // The sensor may temporarily reject I2C accesses during boot.
        // Bound the whole boot wait instead of aborting on the first NACK.
        if (tof_read(0x00E5U, &boot_status, 1U)) {
            tof_last_boot = boot_status;
            if (boot_status == 3U) {
                boot_ready = true;
                break;
            }
        }
        _delay_ms(5);
    } while ((uint32_t)(millis_now() - boot_started) < TOF_BOOT_TIMEOUT_MS);
    if (!boot_ready) {
        return false;
    }
    // A recovered boot-time NACK should not obscure a later failure.
    tof_failed_i2c_status = 255U;
    tof_transfer_timed_out = false;

    tof_stage = "register-config";
    // Required vendor register values are data in flash, transferred in chunks.
    for (uint8_t offset = 0U; offset < sizeof(tof_register_image); offset += 8U) {
        uint8_t chunk[8];
        uint8_t count = sizeof(tof_register_image) - offset;
        if (count > sizeof(chunk)) {
            count = sizeof(chunk);
        }
        for (uint8_t index = 0U; index < count; ++index) {
            chunk[index] = pgm_read_byte(&tof_register_image[offset + index]);
        }
        if (!tof_write(0x002DU + offset, chunk, count)) {
            return false;
        }
    }
    tof_stage = "calibration";
    // Run the sensor's initial VHV calibration, then return to stopped mode.
    bool calibrated = tof_write_byte(0x0087U, 0x40U) &&
                      tof_wait_ready(TOF_CALIBRATION_TIMEOUT_MS) &&
                      tof_write_byte(0x0086U, 1U);
    const bool stopped = tof_write_byte(0x0087U, 0U);
    if (!calibrated || !stopped) {
        return false;
    }
    tof_stage = "post-calibration";
    return tof_write_byte(0x0008U, 9U) &&
           tof_write_byte(0x000BU, 0U) &&
           tof_write_word(0x0024U, 0x0500U) &&
           tof_configure_timing();
}

static bool tof_read_median(uint32_t *distance_tenths_cm) {
    if (!tof_configured) {
        if (tof_attempted &&
            (uint32_t)(millis_now() - tof_last_attempt_ms) < TOF_RETRY_MS) {
            return false;
        }
        tof_failed_i2c_status = 255U;
        tof_transfer_timed_out = false;
        // Initialization can take longer than a control cycle. Keep heat off.
        heater_set_pwm(0U);
        heater_restart_pending = true;
        tof_configured = tof_initialize();
        tof_attempted = true;
        tof_last_attempt_ms = millis_now();
        uart_print(tof_configured ? "# VL53L4CD ready at I2C 0x29\r\n" :
                                   "# VL53L4CD init failed; check wiring/power\r\n");
        if (!tof_configured) {
            return false;
        }
    }

    tof_failed_i2c_status = 255U;
    tof_transfer_timed_out = false;
    tof_stage = "start-ranging";
    // Start a fresh burst. The sensor is stopped between acquisition batches.
    bool transport_ok = tof_write_byte(0x0086U, 1U) &&
                        tof_write_byte(0x0087U, 0x21U);
    bool all_valid = true;
    uint32_t total = 0U;
    uint16_t minimum = UINT16_MAX;
    uint16_t maximum = 0U;
    for (uint8_t sample = 0U; transport_ok && sample < TOF_MEASUREMENTS; ++sample) {
        tof_stage = "frame-ready/read";
        uint8_t result[15];  // 0x0089..0x0097 includes status, SPAD count, distance.
        transport_ok = tof_wait_ready(TOF_FRAME_TIMEOUT_MS) &&
                       tof_read(0x0089U, result, sizeof(result));
        if (!transport_ok) {
            break;
        }
        tof_last_range_status = result[0] & 0x1FU;
        // Raw status 9 maps to the manufacturer's valid range status 0.
        const uint16_t spads = ((uint16_t)result[3] << 8) | result[4];
        const uint16_t millimeters = ((uint16_t)result[13] << 8) | result[14];
        tof_last_distance_mm = millimeters;
        if ((result[0] & 0x1FU) != 9U || spads < 256U || millimeters > 1300U) {
            all_valid = false;
            tof_stage = "invalid-range";
            transport_ok = tof_write_byte(0x0086U, 1U);
            break;
        }
        total += millimeters;
        if (millimeters < minimum) {
            minimum = millimeters;
        }
        if (millimeters > maximum) {
            maximum = millimeters;
        }
        tof_stage = "clear-ready";
        transport_ok = tof_write_byte(0x0086U, 1U);
    }
    const bool stopped = tof_write_byte(0x0087U, 0U);
    if (!transport_ok || !stopped) {
        tof_configured = false;
        tof_last_attempt_ms = millis_now();
        return false;
    }
    if (!all_valid) {
        return false;
    }
    // 1 mm equals 0.1 cm, exactly the application's existing integer unit.
    *distance_tenths_cm = total - minimum - maximum;
    tof_stage = "ok";
    return true;
}

// Throttle diagnostic comment lines so the regular CSV remains readable.
// Decimal I2C status: 32=address NACK, 48=data NACK, 72=read-address NACK.
// Sensor ID should be 60330 (hex EBAA). Valid raw range status is 9.
static bool read_median_distance(uint32_t *distance_tenths_cm) {
    static bool reported;
    static uint32_t last_report_ms;
    const bool result = tof_read_median(distance_tenths_cm);
    const uint32_t now = millis_now();
    if (!result && (!reported || (uint32_t)(now - last_report_ms) >= 5000UL)) {
        reported = true;
        last_report_ms = now;
        uart_print("# TOF stage=");
        uart_print(tof_stage);
        uart_print(" i2c_status_dec=");
        uart_print_u32(tof_failed_i2c_status);
        uart_print(" timeout=");
        uart_putc(tof_transfer_timed_out ? '1' : '0');
        uart_print(" SDA=");
        uart_putc((PINC & _BV(PC4)) ? '1' : '0');
        uart_print(" SCL=");
        uart_putc((PINC & _BV(PC5)) ? '1' : '0');
        uart_print(" id_dec=");
        uart_print_u32(tof_sensor_id);
        uart_print(" boot=");
        uart_print_u32(tof_last_boot);
        uart_print(" ready=");
        uart_print_u32(tof_last_ready);
        uart_print(" raw_status=");
        uart_print_u32(tof_last_range_status);
        uart_print(" distance_mm=");
        uart_print_u32(tof_last_distance_mm);
        uart_print("\r\n");
    }
    return result;
}

#endif
