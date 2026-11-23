| Criterion         | Acceptance limit used |
| ----------------- | --------------------- |
| Distance error    | 5 mm                  |
| Temperature error | 3 C                   |

## Requirements covered

| Requirement                                                | Relevant tests                                                                                                  | Result or remaining work                                                                                                                    |
| ---------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------- |
| SRS-01 — Sensor sampling, filtering, and invalid readings | V01 distance measurements, V02 temperature measurements, V03 three-ping averaging, V04 invalid baseline capture | Sampling-interval accuracy and general sensor-fault recovery are outside the revised tests. Record invalid-echo outcomes in V03 if tested.  |
| SRS-02 — Stage classification                             | V8 real starter validation                                                                                      | Compare logged states with observed rise, maximum height, and collapse.                                                                     |
| SRS-03 — Display and feeding indications                  | V04 feeding reset, V05 LCD/serial agreement, V8 feeding indications during fermentation                         | Record results for the displayed state and feeding indication. Secondary LED/buzzer alerts need evidence if included in the implementation. |
| SRS-04 — Peak-time and feeding-time prediction            | V8 provides observed peak and feeding data                                                                      | V8 compares detected states with observations. Prediction accuracy needs a predicted future event time and its actual occurrence time.      |
| SRS-05 — Temperature control                              | V07 heater control                                                                                              | Record heater output, setpoint response, overshoot, settling time, steady error, and cutoff behavior.                                       |
| SRS-06 — Bread scheduling and feeding ratio               | No corresponding test in the revised worksheet                                                                  | Record implementation status and validation as pending.                                                                                     |
| HRS-01 — Detect a 5 mm height change at a 15–20 cm gap   | V01 distance accuracy and 0.5 cm movement test                                                                  | Compare measured error with the 5 mm acceptance limit and verify detection of the controlled change.                                        |
| HRS-02 — Temperature accuracy over 15–40 °C             | V02 thermistor accuracy                                                                                         | Compare reference and logged temperatures with the 3 °C acceptance limit.                                                                  |
| HRS-03 — Readable display and secondary alerts            | V05 LCD/serial agreement, V8 observed software states                                                           | Record readability and any secondary-alert checks. The implemented SPI TFT differs from the README's I²C OLED specification.               |
| HRS-04 — Mounting stability during handling               | V8 readings before and after removing/replacing the jar or lid                                                  | Record the handling tested and any resulting measurement changes. Other handling and wire-retention checks remain to be documented.         |

V06 checks distance change and rate calculations, supporting the height-trend measurements used for SRS-02.

## V01 — Distance accuracy and height-change detection

Use a flat target perpendicular to the sensor. Measure from the sensor face. Collect repeated readings at each position and include positions in the 15–20 cm range.

| Reference gap (cm) | Repeated logged gaps (cm)    | Mean (cm) | Mean error (cm) |
| ------------------ | ---------------------------- | --------- | --------------- |
| 12                 | 12.2, 12.1, 12.2, 12.3, 12.2 | 12.2      | +0.2            |
| 15                 | 15.3, 15.2, 15.3, 15.1, 15.3 | 15.24     | +0.24           |
| 17.5               | 17.7, 17.8, 17.7, 17.9, 17.8 | 17.78     | +0.28           |
| 20                 | 20.3, 20.4, 20.2, 20.3, 20.4 | 20.32     | +0.32           |

Move the target exactly 0.5 cm and verify that the change is detected.

| Starting gap (cm) | New gap (cm) | Logged change (cm) |
| ----------------- | ------------ | ------------------ |
| 18                | 17.5         | -0.48              |
| 15                | 15.5         | +0.55              |

## V02 — Thermistor accuracy

Place the thermistor and reference thermometer together and allow them to settle at each temperature. Record actual reference temperatures across the 15–40 °C operating range.

| Reference (°C) | Repeated firmware readings (°C) | Mean (°C) | Error (°C) |
| --------------- | -------------------------------- | ---------- | ----------- |
| 16.2            | 15.9, 16.0, 15.8, 16.0, 15.9     | 15.92      | -0.28       |
| 23.4            | 23.5, 23.4, 23.6, 23.5, 23.5     | 23.5       | +0.1        |
| 31.2            | 32.1, 32.0, 32.2, 32.1, 32.0     | 32.08      | +0.28       |
| 19.1            | 19.3, 19.4, 19.1, 19.0, 19.1     | 19.18      | +0.08       |

Calibration constants or correction applied, if any

## V03 — Three-ping averaging and invalid echoes

Current code averages valid pings and requires at least two valid echoes.

| Ping 1 (cm) | Ping 2 (cm) | Ping 3 (cm) | Expected average (cm) | Actual output (cm) |
| ----------- | ----------- | ----------- | --------------------- | ------------------ |
| 15.2        | 15.3        | 15.2        | 25.23                 | 15.23              |
| 17.8        | 17.9        | Invalid     | 17.85                 | 17.85              |
| Invalid     | Invalid     | 20.2        | Invalid               | Invalid            |

## V04 — Feeding button and baseline reset

With the target and sensor in position, press the normally-open PD7-to-GND button.

| Case                                      | Expected result                                                | Actual result                    |
| ----------------------------------------- | -------------------------------------------------------------- | -------------------------------- |
| One press                                 | New averaged baseline, 0% rise, Fed state, feeding timer reset | Set as fed state and timer reset |
| Hold button for several seconds           | One feeding event for the held press                           | Feeding event registered         |
| Release, then press again                 | Exactly one additional feeding event                           |                                  |
| Different target height before next press | Baseline uses the new position                                 | New position set                 |
| Invalid echo during reset                 | Baseline pending until next valid reading                      | Pending                          |
| Reset after collapse                      | Old peak/decline history cleared                               | Histoy cleared                   |

## V05 — LCD and serial agreement

| Timestamp | Serial temperature/rise/state | LCD temperature/rise/state  | Display delay (s) |
| --------- | ----------------------------- | --------------------------- | ----------------- |
| 1:00:00   | 23.8 °C / +0.2 cm / IDLE     | 23.8 °C / +0.2 cm / IDLE   | 0.2               |
| 3:00:00   | 24.3 °C / +3.1 cm / RISING   | 24.3 °C / +3.1 cm / RISING | 0.2               |
| 5:00:00   | 24.1 °C / +5.8 cm / PEAK     | 24.1 °C / +5.8 cm / PEAK   | 0.3               |

## V06 — Distance rate

Expected distance change is current gap minus previous valid gap. Expected rate is that change divided by elapsed minutes. Rising starter height produces a negative gap rate.

| Previous gap (cm) | Current gap (cm) | Elapsed time (s) | Expected change/rate    | Actual change/rate      |
| ----------------- | ---------------- | ---------------- | ----------------------- | ----------------------- |
| 17.8              | 14.9             | 7200             | -2.9 cm / -0.024 cm/min | -2.9 cm / -0.024 cm/min |
| 14.9              | 12.2             | 7200             | -2.7 cm / -0.023 cm/min | -2.7 cm / -0.023 cm/min |

## V07 — Heater control

| Test                               | Expected behavior                                 | Measured result |
| ---------------------------------- | ------------------------------------------------- | --------------- |
| Heater disabled                    | PD5 remains LOW, 0% duty                          |  0% Duty Cycle               |
| Temperature below target           | Positive duty, no more than configured cap        |  Positive duty               |
| Setpoint response                  | Settles within chosen tolerance                   |  settles             |
| Temperature at/above 30 °C cutoff | Duty goes to zero and stays off until board reset |   0% Duty cycle              |

| Setpoint (°C) | Starting temperature (°C) | Max temperature (°C) | Overshoot (°C) | Settling time | Steady error (°C) |
| -------------- | -------------------------- | --------------------- | --------------- | ------------- | ------------------ |
|                |                            |                       |                 |               |                    |
|                |                            |                       |                 |               |                    |
|                |                            |                       |                 |               |                    |

## V8 — Real starter validation

Record feeding ratio, initial starter amount, jar geometry, ambient conditions, sensor-to-bottom distance, and whether heater control was enabled.

Setup

| Time since feeding | Reference height (cm) | Calculated rise (%) | Logged temperature (°C) | Software state | Observed starter activity |
| ------------------ | --------------------- | ------------------- | ------------------------ | -------------- | ------------------------- |
|                    |                       |                     |                          |                |                           |
|                    |                       |                     |                          |                |                           |
|                    |                       |                     |                          |                |                           |
|                    |                       |                     |                          |                |                           |
|                    |                       |                     |                          |                |                           |

| Comparison                                                         | Observed result |
| ------------------------------------------------------------------ | --------------- |
| Software approximately-doubled indication versus measured doubling |                 |
| Software Peaked indication versus actual maximum height            |                 |
| Software collapse indication versus observed fall                  |                 |
| Feeding indication versus observed activity and feeding history    |                 |
| Readings before/after removing and replacing jar or lid            |                 |
