#include <avr/io.h>
#include <math.h>

void adc_init(void) {
    ADMUX  = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0); // prescaler 128
}

uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC));
    return ADC;


float read_temp_c(void) {
    uint16_t raw = adc_read();
    if (raw == 0 || raw >= 1023) return -999.0f;

    // R_thermistor = R_series * (raw / (1023 - raw))
    float r_ntc = 10000.0f * ((float)raw / (1023.0f - (float)raw));

    // Simplified Steinhart-Hart
    float inv_t = (1.0f / 298.15f) + (logf(r_ntc / 10000.0f) / 3950.0f);
    return (1.0f / inv_t) - 273.15f;
}