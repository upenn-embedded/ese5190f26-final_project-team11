# Software verification and system validation worksheet

Fill in the measured results and link to supporting serial logs, photos, videos, or screenshots. Expected values below describe test inputs and firmware behavior. Actual results are blank until tested.

## Test configuration

| Item | Value used during testing |
|---|---|
| Test date and tester | |
| Firmware commit or saved source version | |
| MPLAB project, compiler version, build result | |
| Board supply voltage and clock | |
| Sensor-to-inside-bottom distance, measured from sensor face | |
| Fixed divider resistor, measured resistance | |
| Thermistor nominal resistance and beta | |
| Reference thermometer and ruler used | |
| FAST_TEST_MODE | |
| HEATER_ENABLED | |
| Temperature and distance sampling intervals | |
| Phase thresholds used | |
| Jar dimensions and sensor mounting position | |

Current source defaults at worksheet creation are a 30 cm sensor-to-bottom distance, 3-second temperature and distance sampling, three distance pings per measurement, and disabled heater control. Record any changes above.

Choose tolerances before testing. The README specifies detection of a 5 mm height change at a 15–20 cm gap and temperature accuracy within 3 °C over 15–40 °C. Record a separate absolute distance accuracy criterion if required.

| Criterion | Acceptance limit used |
|---|---|
| Absolute distance error | |
| Detection of a 5 mm change | |
| Temperature error | |
| Rise percentage error | |
| Sampling interval error | |
| Button response time | |
| LCD update delay | |

## Requirements covered

| Requirement | Relevant tests in this worksheet | Coverage and remaining checks | Result |
|---|---|---|---|
| SRS-01 — Periodic temperature/distance measurement, filtering, and rejection of invalid readings | V01 distance readings; V02 temperature readings; V03 averaging and invalid echoes; V07 sampling intervals; V08 sensor faults and recovery | Tests cover measurement, filtering, timing, and invalid readings. Compare the normal-mode intervals in V07 with the timing specified in the agreed requirement. | |
| SRS-02 — Identify fermentation stage from starter height over time | V05 controlled rise and phase-transition sequence, including boundary cases; V10 real starter run | V05 checks the implemented rules. V10 compares the estimated states with observed fermentation. The worksheet does not separately check the README's 10-minute classification interval. | |
| SRS-03 — Display fermentation stage and indicate when feeding is needed through visual and secondary outputs | V04 feeding-button reset; V05 simulated stages; V06 LCD/serial agreement; V10 feeding indication during a real starter run | These tests cover the displayed state, feeding reset, and observed feeding indication. Secondary LED/buzzer alerts need their own recorded check if implemented. Record the real run duration to assess the specified 8-hour observation period. | |
| SRS-04 — Predict peak time and when feeding is required | V10 comparison of the software state with actual peak and feeding observations provides supporting data | Current tests assess state detection. They do not record a predicted future peak/feeding time and compare it with the actual event, so prediction accuracy remains unverified. | |
| SRS-05 — Heat the container when it is too cold | V09 heater output, setpoint response, duty limit, cutoff, thermistor faults, and fault retention after feeding reset | Complete the powered response measurements when heater control is enabled. Record pending while HEATER_ENABLED is 0. | |
| SRS-06 — Use the requested bread-making time to recommend feeding quantity and ratio | No corresponding test in the current worksheet | Record implementation status and leave validation pending until this feature has a defined test. | |
| HRS-01 — Detect a 5 mm height difference at a 15–20 cm gap | V01 reference-distance measurements and the separate 0.5 cm target-movement test | Use the 15–20 cm operating gap for the 0.5 cm movement test and record whether the change is resolved. | |
| HRS-02 — Measure 15–40 °C within 3 °C after calibration | V02 comparison with a reference thermometer across the operating range | Record reference temperatures, errors, and any calibration applied. | |
| HRS-03 — Readable display and LED/buzzer alerts | V06 LCD content, update delay, and serial agreement; V05 state display during simulated transitions | These tests cover the implemented TFT display's output. Record readability observations and any secondary-alert checks. Confirm the agreed hardware change from the README's I²C OLED to the SPI TFT. | |
| HRS-04 — Secure mounting while moving the device or removing/replacing the lid | V10 readings before and after removing/replacing the jar or lid; V01 repeat measurements if included in that handling test | These observations provide partial mounting evidence. The current worksheet does not explicitly test turning the device over or retention of every wire and sensor. Record the handling actually tested. | |
Record requirement updates agreed for the SPI TFT screen versus the README's I²C OLED, test-mode timing versus specified timing, and any other differences.

Agreed requirement changes and evidence of agreement

- 

## V01 — Distance accuracy and height-change detection

Use a flat target perpendicular to the sensor. Measure from the sensor face. Collect repeated readings at each position and include positions in the 15–20 cm range.

| Reference gap (cm) | Repeated logged gaps (cm) | Mean (cm) | Mean error (cm) | Max–min jitter (cm) | Pass/fail | Evidence |
|---|---|---|---|---|---|---|
| | | | | | | |
| | | | | | | |
| | | | | | | |
| | | | | | | |

Move the target exactly 0.5 cm and verify that the change is detected.

| Starting gap (cm) | New gap (cm) | Logged change (cm) | Pass/fail | Evidence |
|---|---|---|---|---|
| | | | | |
| | | | | |

## V02 — Thermistor accuracy

Place the thermistor and reference thermometer together and allow them to settle at each temperature. Record actual reference temperatures across the 15–40 °C operating range.

| Reference (°C) | Repeated firmware readings (°C) | Mean (°C) | Error (°C) | Pass/fail | Evidence |
|---|---|---|---|---|---|
| | | | | | |
| | | | | | |
| | | | | | |
| | | | | | |

Calibration constants or correction applied, if any

- 

## V03 — Three-ping averaging and invalid echoes

Current code averages valid pings and requires at least two valid echoes.

| Case | Expected result | Actual result | Pass/fail | Evidence |
|---|---|---|---|---|
| Three valid pings | Rounded arithmetic mean of the three | | | |
| Two valid pings, one timeout | Mean of the two valid pings | | | |
| One or zero valid pings | NA; no new baseline from the invalid result | | | |
| Steady target, repeated measurements | Jitter within chosen limit | | | |

If individual pings cannot be observed, record the instrumentation or controlled input method used to verify the averaging calculation.

| Ping 1 (cm) | Ping 2 (cm) | Ping 3 (cm) | Expected average (cm) | Actual output (cm) | Evidence |
|---|---|---|---|---|---|
| | | | | | |

## V04 — Feeding button and baseline reset

With the target and sensor in position, press the normally-open PD7-to-GND button.

| Case | Expected result | Actual result | Pass/fail | Evidence |
|---|---|---|---|---|
| One press | New averaged baseline, 0% rise, Fed state, feeding timer reset | | | |
| Hold button for several seconds | One feeding event for the held press | | | |
| Release, then press again | Exactly one additional feeding event | | | |
| Different target height before next press | Baseline uses the new position | | | |
| Invalid echo during reset | Baseline pending until next valid reading | | | |
| Reset after collapse | Old peak/decline history cleared | | | |

| Gap before press (cm) | Saved baseline (cm) | Rise after press (%) | Feeding count before/after | Response time (s) | Evidence |
|---|---|---|---|---|---|
| | | | | | |
| | | | | | |

## V05 — Percentage rise and phase transitions

For a straight-sided jar, height rise can approximate volume rise. Record the jar geometry if interpreting the percentage as volume.

Expected calculation

`Initial height = sensor-to-bottom distance − baseline gap`

`Rise % = (baseline gap − current gap) / initial height × 100`

The example below assumes a 30 cm sensor-to-bottom distance and a 25 cm baseline gap, giving a 5 cm initial height. Adjust expected values if the geometry differs.

| Step | Controlled gap (cm) | Expected rise | Expected state | Actual gap/rise/state | Pass/fail | Evidence |
|---|---|---|---|---|---|---|
| Press button at baseline | 25.0 | 0% | Fed | | | |
| Raise target | 24.0 | 20% | Rising | | | |
| Approach doubling | 20.5 | 90% | Peaked | | | |
| Double starting height | 20.0 | 100% | Peaked | | | |
| First decline reading | 20.5 | 90% | Peaked, decline pending | | | |
| Second decline reading | 20.5 | 90% | Collapsing | | | |
| Return to starting height | 25.0 | 0% | Starving | | | |
| Press button again | 25.0 | 0% | Fed | | | |

Additional boundary cases

| Case | Expected result | Actual result | Pass/fail | Evidence |
|---|---|---|---|---|
| Rise just below and at 10% | Fed, then Rising | | | |
| Rise just below and at 90% | Rising, then Peaked | | | |
| One decline reading followed by recovery | No confirmed collapse | | | |
| Two readings 5 percentage points below maximum | Confirmed collapse | | | |
| Collapse before reaching 90% rise | Collapsing; Starving threshold not yet eligible | | | |
| New baseline with a different initial starter amount | Percentage uses the new initial height | | | |
| Baseline gap at/beyond jar bottom | Percentage unavailable; no division by zero | | | |
| Current gap beyond jar bottom | Percentage unavailable | | | |

State labels are estimates from height history. The current Peaked rule is approximately doubled height. Starving means a previously approximately doubled starter has collapsed to 10% rise or less.

## V06 — LCD and serial agreement

Compare values from the same measurement, allowing for the next LCD redraw. The display redraws about once per second, while sensor values follow their configured sampling intervals.

| Timestamp | Serial temperature/rise/state | LCD temperature/rise/state | Display delay (s) | Pass/fail | Evidence |
|---|---|---|---|---|---|
| | | | | | |
| | | | | | |
| | | | | | |

Check startup, feeding reset, invalid sensor messages, and replacement of longer text/numbers with shorter values.

Observed display behavior

- 

## V07 — Scheduling and distance rate

Record consecutive serial timestamps in test mode, then repeat with production timing before final submission.

| Mode | Expected interval (ms) | Timestamp 1 (ms) | Timestamp 2 (ms) | Actual interval (ms) | Pass/fail | Evidence |
|---|---|---|---|---|---|---|
| Fast temperature | 3000 | | | | | |
| Fast distance | 3000 | | | | | |
| Normal temperature | 60000 | | | | | |
| Normal distance | 300000 | | | | | |

Expected distance change is current gap minus previous valid gap. Expected rate is that change divided by elapsed minutes. Rising starter height produces a negative gap rate.

| Previous gap (cm) | Current gap (cm) | Elapsed time (s) | Expected change/rate | Actual change/rate | Pass/fail | Evidence |
|---|---|---|---|---|---|---|
| | | | | | | |
| | | | | | | |

Check that a feeding reset clears the previous rate history and that a failed distance measurement does not replace the last valid reading used for rate calculation.

## V08 — Faults and recovery

Keep heater power disconnected for sensor fault tests.

| Fault/action | Expected behavior | Actual behavior | Pass/fail | Evidence |
|---|---|---|---|---|
| Disconnect ultrasonic echo | Distance NA, unavailable rise/state; firmware continues | | | |
| Restore ultrasonic connection | Valid readings resume | | | |
| Disconnect thermistor | Temperature invalid; firmware continues | | | |
| Restore thermistor | Temperature readings resume | | | |
| Reset/restart board | New startup baseline and feeding history | | | |

## V09 — Heater control, when enabled and ready for testing

Record this section as pending while HEATER_ENABLED is 0. First check control output with TEC power disconnected. Record supply voltage/current limit, thermal mounting, thermistor location, and independent cutoff used for powered tests.

Test configuration and precautions actually used

- 

| Test | Expected behavior | Measured result | Pass/fail or pending | Evidence |
|---|---|---|---|---|
| Heater disabled | PD5 remains LOW, 0% duty | | | |
| Temperature below target | Positive duty, no more than configured cap | | | |
| Setpoint response | Settles within chosen tolerance | | | |
| Temperature at/above 30 °C cutoff | Duty goes to zero and stays off until board reset | | | |
| Open/shorted thermistor with control enabled | Heater fault latches, duty goes to zero | | | |
| Feeding button after heater fault | Fault remains latched | | | |

| Setpoint (°C) | Starting temperature (°C) | Max temperature (°C) | Overshoot (°C) | Settling time | Steady error (°C) | Evidence |
|---|---|---|---|---|---|---|
| | | | | | | |

## V10 — Real starter validation

Record feeding ratio, initial starter amount, jar geometry, ambient conditions, sensor-to-bottom distance, and whether heater control was enabled.

Setup

- 

| Time since feeding | Reference height (cm) | Calculated rise (%) | Logged temperature (°C) | Software state | Observed starter activity | Photo/log reference |
|---|---|---|---|---|---|---|
| | | | | | | |
| | | | | | | |
| | | | | | | |
| | | | | | | |
| | | | | | | |

| Comparison | Observed result |
|---|---|
| Software approximately-doubled indication versus measured doubling | |
| Software Peaked indication versus actual maximum height | |
| Software collapse indication versus observed fall | |
| Feeding indication versus observed activity and feeding history | |
| Readings before/after removing and replacing jar or lid | |

Threshold changes justified by the run

- 

## Build checks, failures, and retesting

| Firmware version | Build command/settings | Warnings/errors | Result | Saved build output |
|---|---|---|---|---|
| | | | | |

| Test ID | Failure observed | Suspected cause | Code/configuration change | Retest result | Evidence |
|---|---|---|---|---|---|
| | | | | | |

## Evidence index and final status

| Evidence filename/link | Test IDs supported | Description |
|---|---|---|
| | | |
| | | |

| Test ID | Pass / fail / pending | Main result | Remaining limitation |
|---|---|---|---|
| V01 | | | |
| V02 | | | |
| V03 | | | |
| V04 | | | |
| V05 | | | |
| V06 | | | |
| V07 | | | |
| V08 | | | |
| V09 | | | |
| V10 | | | |
