# Final Project

**Team Number:** 11

**Team Name:**

| Team Member Name | Email Address                 |
| ---------------- | ----------------------------- |
| Elizabeth Luo    | eluo@engineering.upenn.edu    |
| Owen Tuleya      | otuleya@engineering.upenn.edu |
| Ajay Sheth       | shethab@engineering.upenn.edu |

**GitHub Repository URL:** https://github.com/upenn-embedded/ese5190f26-final_project-team11

**GitHub Pages Website URL:** [for final submission]*

## Final Project Proposal

### 1. Abstract

Our project is an interactive sourdough starter monitoring system, similar to the idea of a virtual pet. The device will use temperature and the starter's rise to monitor fermentation activity. Using the sensor data and other analysis, the system estimated the fermentation state and provides feedback through a display and includes indicators for feeding times.

### 2. Motivation

Maintaining a starter requires regular feeding to ensure the starter is active. Fermentation rates can vary depending on temperature, feeding ratios, and starter activity, making it difficult to determine when the starter is at its peak. This project makes it easier to maintain a sourdough starter and provides more accurate feedback than just the standard visual cues. This project is interesting as the application has many variables, which will make the final testing of various scenarios more complicated. The project also includes many visual graphics aspects and human interaction.

### 3. System Block Diagram

![Sketch](./ese519finalprojectblockdiagram.png)

### 4. Design Sketches

![Sketch](./final_project_sketch.jpg)

### 5. Software Requirements Specification (SRS)

**5.1 Definitions, Abbreviations**

No special terms / acronyms

**5.2 Functionality**

| ID     | Description                                                                                                                                                                                                                                                                               |
| ------ | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| SRS-01 | Periodically measure temperature and distance and filter measurements to reduce noise, reject invalid readings (evevry minute)                                                                                                                                                            |
| SRS-02 | Identify fermentation stage using the starter height over time, manually validate based on our decisions (every 10 minutes)                                                                                                                                                               |
| SRS-03 | Display the stage and provide notifications through visual + secondary source for when starter needs feeding, simulate different stages and check for correct display and notifications (as needed, average over an 8 hour time frame)                                                    |
| SRS-04 | Use Blynk to transmit images over Wifi of the whole set up as prompted by user. (Used to be algorithm/model to predict peak times and when feeding is required, find test data to validate but we decided that didn't make much sense as it would be most likely just a regression model) |
| SRS-05 | If the container is too cold, use a thermoelectric cooler to heat it back up                                                                                                                                                                                                              |
| SRS-06 | Ability to set when you want to make bread by and have it tell you the amount it needs to be fed and what ratio                                                                                                                                                                           |

### 6. Hardware Requirements Specification (HRS)

**6.1 Definitions, Abbreviations**

No special terms / acronyms

**6.2 Functionality**

| ID      | Description                                                                                                                                                            |
| ------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| HRS-01  | Distance sensor detects changes in starter height, able to detect 5mm difference at a disatnce of 15-20 cm, manually position test heights and compare sensor readings |
| HRS-02  | Analog temperature-sensor measures temperatures between 15-40 C, within 3 C after calibration, compare to reference temperatures                                       |
| HRS-03  | I2C OLED display and LED/buzzer for alerts that is large enough to be easily read                                                                                      |
| HRS-04  | Securely position sensors and wires so that device can be moved, lar lid removed, turned over, etc                                                                     |
| HRS-05  | Include camera set up in manner that can display image of full set-up                                                                                                  |
| HRS- 06 | Reset button to turn of buzzer, set new height after feeding                                                                                                           |

### 7. Bill of Materials (BOM)

We will use the ATmega328PB as the microcontroller for sensor readings, timing, output control, and monitoring logic. We will use an analog sensor and distance sensor to monitor the state of the sourdough starter. We will have an OLED display to show the temperature and fermentation activity, and an LED/buzzer to indicate when to feed. We will require some power supply and voltage regulators to provide stable voltages to the microcontroller and the different power requirements.

[BOM](https://docs.google.com/spreadsheets/d/1BXuWdwgSTqPRI9hT9iyfIWgqCoO9I4r5VdBKyx0qt_k/edit?gid=2071228825#gid=2071228825)

### 8. Final Demo Goals

Starter normally rises over a period of several hours, which we cannot demo in the time frame. We will include a time lapse and simulated live demo by moving something closer to the sensor, showing the different displays and notifications.

### 9. Sprint Planning

| Milestone  | Functionality Achieved                                                                               | Distribution of Work                                                                                               |
| ---------- | ---------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------ |
| Sprint #1  | Finalize system design and components, establish communication with sensors and display              | Elizabeth- Assemble sensor circuits; Owen- CAD enclosure + sensor mount; Ajay- Set up peripheral communication     |
| Sprint #2  | Integrate sensor readings, implement filtering, tracking, develop OLED interface and controls        | Elizabeth- Implement filtering and algorithm; Owen- Fabricate enclosure; Ajay- Develop display and controls        |
| MVP Demo   | Measures starter height and temperature, identifies fermentation stages, updates display accordingly | Together work on integration and troubleshooting                                                                   |
| Final Demo | Add on feeding interactions, increase reliability of fermentation-state detection and prediction     | Elizabeth- Refine algorithm for prediction; Owen- Finalize mechanical assembly; Ajay- Validate sensor measurements |

**This is the end of the Project Proposal section. The remaining sections will be filled out based on the milestone schedule.**

## Sprint Review #1

### Last week's progress

Hardware- set up the thermistor and distance sensor. Did general CAD for set up, giving a place to put the jar, a spot for the led to go, and a housing for the electronics. (HRS-01, HRS-02)

![Sketch](./ese519finalprojectcad.png)

Firmware- take thermistor readings every minute, distance readings every 5 minutes. For both, take three readings 100 ms apart and average to get the final measurement. Calculate the rate of change of the distance to track growth. (SRS-01)

### Current state of project

Camera that we had requested is out of stock so need to pivot to finding something else, will have to wait on that to come in. Otherwise, CAD just needs to be finalized then printed and electronics just need to be finished testing and then integrated into one system slowly.

### Next week's plan

Hardware- set up the heating element, integrate with thermistor through PID to keep constant temperature. Laser Cut if time permits.

Firmware - Integrate sensor readings and start implementing fermentation tracking.

## Sprint Review #2

### Last week's progress

Hardware- added reset button for weighing, heating element, LCD (See IMG_2366.MOV for video to see rising states, reset, temp sensor readings) (HRS-03)

Firmware- Added PID, validated sensors, output, determine rising stage (see validation.md) (SRS-02, SRS-03, SRS-05)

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

### Current state of project

Have all of the functionality done, need to actually put everything in the proper setting

### Next week's plan

Actaully test with the sourdough starter, update our label threshold based on the real readings, figure out how to put things with the jar and update box as needed to fit everything, validate PID control

## MVP Demo

### Last week's progress

Hardware- laser cut the enclosure, attached everything to jar (HRS-04), added reset button for feedings (HRS-06), added camera (HRS-)

Firmware- Added in buzzer and LED (SRS-03), updated distance readings to clean signal, added camera and Blynk transmission (SRS-04), tested PID (SRS-05),


## V07 — Heater control

| Test                               | Expected behavior                                 | Measured result |
| ---------------------------------- | ------------------------------------------------- | --------------- |
| Heater disabled                    | PD5 remains LOW, 0% duty                          | 0% Duty Cycle   |
| Temperature below target           | Positive duty, no more than configured cap        | Positive duty   |
| Setpoint response                  | Settles within chosen tolerance                   | settles         |
| Temperature at/above 30 °C cutoff | Duty goes to zero and stays off until board reset | 0% Duty cycle   |

| Setpoint (°C) | Starting temperature (°C) | Max temperature (°C) | Overshoot (°C) | Settling time | Steady error (°C) |
| -------------- | -------------------------- | --------------------- | --------------- | ------------- | ------------------ |
| 25             | 21                         | 26.1                  | 1.1             | 3 min 3 sec   | -0.2               |
| 30             | 21                         | 31.8                  | 1.8             | 5 min 45 sec  | +0.3               |
| 35             | 21                         | 36.1                  | 1.1             | 9 min 17 sec  | +0.4               |

### Current state of project

Have all of the basic functionality implemented and tested. Removing SRS-04 (machine learning) and replaced it with camera and Blynk

![Sketch](./MVPsetup.JPG)

![Sketch](./CameraWorking.png)


### Next week's plan

Finalize testing with starter, get videos for final project demo, implement the scheduling part, modify enclosure as needed to display all of the new parts, clean up wires.

## Final Report

Don't forget to make the GitHub pages public website!
If you’ve never made a GitHub pages website before, you can follow this webpage (though, substitute your final project repository for the GitHub username one in the quickstart guide):  [https://docs.github.com/en/pages/quickstart](https://docs.github.com/en/pages/quickstart)

### 1. Video

### 2. Images

### 3. Results

#### 3.1 Software Requirements Specification (SRS) Results

| ID     | Description                                                                                               | Validation Outcome                                                                          |
| ------ | --------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------- |
| SRS-01 | The IMU 3-axis acceleration will be measured with 16-bit depth every 100 milliseconds +/-10 milliseconds. | Confirmed, logged output from the MCU is saved to "validation" folder in GitHub repository. |

#### 3.2 Hardware Requirements Specification (HRS) Results

| ID     | Description                                                                                                                        | Validation Outcome                                                                                                      |
| ------ | ---------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------- |
| HRS-01 | A distance sensor shall be used for obstacle detection. The sensor shall detect obstacles at a maximum distance of at least 10 cm. | Confirmed, sensed obstacles up to 15cm. Video in "validation" folder, shows tape measure and logged output to terminal. |
|        |                                                                                                                                    |                                                                                                                         |

### 4. Conclusion

## References
