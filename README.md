# Final Project

**Team Number:** 11

**Team Name:**

| Team Member Name | Email Address       |
|------------------|---------------------|
| Elizabeth Luo        | eluo@engineering.upenn.edu           |
| Owen Tuleya         | otuleya@engineering.upenn.edu           |
| Ajay Sheth       | shethab@engineering.upenn.edu           |

**GitHub Repository URL:** https://github.com/upenn-embedded/ese5190f26-final_project-team11

**GitHub Pages Website URL:** [https://ubiquitous-lamp-nkzynom.pages.github.io/](https://upenn-embedded.github.io/ese5190f26-final_project-team11/)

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

The numerical limits below are revised acceptance targets. A result is pending until a measurement or test record supports it.

| ID | Requirement | Validation method |
|---|---|---|
| SRS-01 | Sample temperature every 60 s and distance every 300 s in normal mode. Test mode uses 3 s and 0.5 s. Use three valid ToF frames per median, temporal filtering with a 2 s time constant, and a 1-percentage-point rise deadband. Invalid batches produce NA. | V01–V03. Also compare 20 timestamp intervals with the configured interval, allowing ±10%, and compare stationary raw/filtered rise variation over 60 s. |
| SRS-02 | Estimate Fed below 10% rise, Rising from 10%, and Peaked after two readings confirm at least 90% rise. Confirm Collapsing after two readings at least 5 percentage points below the tracked maximum. Show Starving after a previously peaked starter returns to 10% rise or less. | We manually changed the distance between a target object and the ToF sensor to simulate starter growth and decline faster than real fermentation. Moving the target closer represented rising starter; holding it stationary represented a plateau; moving it away represented falling starter. We compared the LCD state with serial output and checked feeding reset. V05 in the validation worksheet records matching LCD/serial states and display delays of 0.2–0.3 seconds. Those entries use the earlier IDLE/RISING/PEAK labels and do not establish the final plateau or decline confirmation timing. The V8 real-starter table remains unfilled. |
| SRS-03 | Update the LCD within 1 s of a new value. Show temperature, percentage rise and state. When Starving, activate the feeding alert for 2 s every 180 s until feeding starts. | V05 display/serial comparison. Time three alert bursts and their repeat intervals. |
| SRS-04 | Capture a JPEG on the Blynk photo-button request. Display the new image in Blynk within 10 s of capture while the phone and camera share Wi-Fi. | Test five manual requests and serial capture timestamps. |
| SRS-05 | Regulate toward a 25 °C setpoint during a 2-minute response test. Target final temperature error within ±1 °C and observed overshoot no more than 2 °C during the test. Limit commanded heater duty to 30%. At 30 °C or an invalid thermistor reading, latch heating off within one 1 s control cycle. This short test does not establish long-term stability. | V07 and the two-minute temperature/duty log. Record final error, observed overshoot and supply settings; verify cutoff timing separately. |

**Reasons for changes.** 

SRS-01 now distinguishes slow fermentation monitoring from fast demonstration timing and specifies the filter added to reduce rise jitter. SRS-02 uses explicit, adjustable height thresholds. SRS-04 replaces the regression-based prediction because the team judged it to add limited value, and adds visual monitoring through the camera/Blynk. SRS-05 specifies the implemented heating-only PID and its shutdown limits. Its response assessment was shortened to two minutes for the demonstration; long-term stability is not claimed. Accelerated tests use faster sampling and shorter state confirmation than intended normal fermentation monitoring, while PID control remains at one second.

### 6. Hardware Requirements Specification (HRS)

**6.1 Definitions, Abbreviations**

No special terms / acronyms

**6.2 Functionality**

| ID |  Requirement | Validation method |
|---|---|---|
| HRS-01 | Use the VL53L4CD to detect a 5 mm height change at a 15–20 cm gap, with absolute distance error no greater than 5 mm. | V01. Collect five readings at each reference position and test two controlled 5 mm movements. Repeat with the installed sensor. |
| HRS-02 | Measure temperature over 15–40 °C with error within ±3 °C after calibration. | V02. Compare against a reference thermometer at five or more temperatures spanning the range. |
| HRS-03 | Use the 128×160 SPI TFT, readable from 30 cm. The LED indicates a nonzero heater command. The buzzer must be audible at 30 cm during feeding reminders. | V05, plus observed LED on/off and buzzer checks. Record viewing/listening distance. |
| HRS-04 | Keep the sensor-to-inside-bottom distance fixed and configured from measurement, currently 18.5 cm. After five jar/lid removal-and-replacement cycles, the reference reading must shift by no more than 5 mm, with no loose sensor or wire connections. | V8 handling observations and repeated V01 reference measurements. |
| HRS-05 | Mount the OV3660/ESP32-CAM so the full jar, including lid and base, is visible in each image. Power the ESP32-CAM from regulated 5 V. | Inspect five saved snapshots and record measured camera-supply voltage during capture. |
| HRS-06 | Use a normally-open feeding button with 30 ms debounce. A short press under 2 s pauses readings/heating and silences alerts. A hold of at least 2 s registers one feeding reset and initiates the dispensing cycle. After the cycle and a 3 s settling delay, monitoring resumes and a five-reading baseline is established within 9 s of the hold when readings are valid. | Repeat five short and five long presses. Verify one event per hold, paused monitoring/heating, alert cancellation, timer reset and baseline timing. |
| HRS-07 | Replace the jar lid with a flour dispenser that holds flour above the jar and provides a fixed mount for the ToF sensor. A long feeding-reset button press rotates a servo-driven gate away from the dispensing hole so flour drops into the jar, then returns the gate to the closed position. | Run five loaded dispensing cycles. Verify that each long press produces one open/close cycle, flour drops into the jar, the closed gate retains the remaining flour, and the sensor mount stays secure with an unobstructed view. Record observations and any jams or leakage. |

**Reasons for changes.** 

HRS-01 specifies the optical ToF sensor now installed. HRS-03 replaces the proposed I²C OLED with the SPI TFT used in the prototype. HRS-04 adds a repeatable mounting check because sensor movement changes calculated rise. HRS-05 adds camera coverage and power checks. HRS-06 separates jar handling from baseline reset through short/long presses. HRS-07 adds the flour dispenser to support feeding while preserving the ToF sensor mount.

### 7. Bill of Materials (BOM)

We will use the ATmega328PB as the microcontroller for sensor readings, timing, output control, and monitoring logic. We will use an analog sensor and distance sensor to monitor the state of the sourdough starter. We will have an OLED display to show the temperature and fermentation activity, and an LED/buzzer to indicate when to feed. We will require some power supply and voltage regulators to provide stable voltages to the microcontroller and the different power requirements.

[BOM](https://docs.google.com/spreadsheets/d/1BXuWdwgSTqPRI9hT9iyfIWgqCoO9I4r5VdBKyx0qt_k/edit?gid=2071228825#gid=2071228825)
### 8. Final Demo Goals

Starter normally rises over a period of several hours, which we cannot demo in the time frame. We will include a time lapse and simulated live demo by moving something closer to the sensor, showing the different displays and notifications. 


### 9. Sprint Planning

| Milestone  | Functionality Achieved | Distribution of Work |
| ---------- | ---------------------- | -------------------- |
| Sprint #1  |     Finalize system design and components, establish communication with sensors and display      |  Elizabeth- Assemble sensor circuits; Owen- CAD enclosure + sensor mount; Ajay- Set up peripheral communication   |
| Sprint #2  |       Integrate sensor readings, implement filtering, tracking, develop OLED interface and controls   | Elizabeth- Implement filtering and algorithm; Owen- Fabricate enclosure; Ajay- Develop display and controls |
| MVP Demo   |          Measures starter height and temperature, identifies fermentation stages, updates display accordingly              |              Together work on integration and troubleshooting        |
| Final Demo |          Add on feeding interactions, increase reliability of fermentation-state detection and prediction              |              Elizabeth- Refine algorithm for prediction; Owen- Finalize mechanical assembly; Ajay- Validate sensor measurements       |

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

Requirement-by-requirement outcomes are recorded in [Final Report results](#3-results). Detailed measurements are in [validation.md](./validation.md) and the test tables below.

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

### 1. System block diagram and hardware implementation

![Updated block diagram](./updated_circuit.png)

The ATmega328PB reads a VL53L4CD distance sensor over I²C and a thermistor through its ADC. It drives an SPI TFT display, a feeding button, an LED and a buzzer, and controls the thermoelectric element through a MOSFET. A separate ESP32-CAM captures images for Blynk. The laser-cut enclosure supports the jar and electronics.

The ESP32-CAM uses a separate regulated 5 V supply and the ATmega uses a 5 V power bank through the 5V pin. The thermoelectric element uses a separate external supply, currently limited to 3 V and 0.5 A for bench testing, and shares ground with the ATmega for MOSFET control. The time of flight sensor uses the ATmega's 3.3 V output. The remaining sensors, display, button, LED and buzzer use the ATmega board’s power rails, with the appropriate supply voltage for each component.

### 2. Firmware implementation

The firmware samples distance and temperature, calculates percentage rise from starter height at feeding, and displays Fed, Rising, Peaked, Collapsing or Starving. Distance filtering uses three-frame medians, temporal filtering and a rise deadband to reduce jitter. A short button press pauses monitoring and heating for feeding; a long press resets the feeding timer and captures a new baseline.

Bare-metal drivers handle I²C communication with the VL53L4CD and SPI commands/text rendering for the TFT. Timer-driven PWM runs the heating-only PID, with a 25 °C target, 30% duty cap and shutdown at 30 °C or an invalid temperature. The LED indicates a heater command, and the buzzer provides feeding reminders. Separate camera firmware handles Wi-Fi and Blynk image requests.

### 3. Device demonstration

![MVP hardware setup](./MVPsetup.JPG)

Device demonstration completed during TA check-off. Showed PID with the Peltier cooler and thermistor, Peltier drawing less current as nears setpoint. Demonstrated state changes using controlled movement of lid with attached distance sensor, along with appropriate feeding alerts and button presses for resetting. Showed camera upload through Blynk interface onto phone. 



### 4. Software requirements progress

| Requirement | MVP progress and evidence |
|---|---|
| SRS-01: Sensor sampling and filtering | Implemented. V01–V03 record sensor tests; the current filter and timing checks still need recorded results. |
| SRS-02: Starter state estimation | Implemented for controlled demonstrations. Real-starter validation remains pending. |
| SRS-03: Display and feeding alerts | LCD, LED and buzzer implemented. V05 records LCD/serial agreement; alert timing still needs recording. |
| SRS-04: Camera/Blynk images | Implemented in place of the proposed machine-learning feature. Still needs time validation. |
| SRS-05: Heating PID | Bench-tested; V07 results are below. The full 10-minute stability check and shutdown timing still need documentation. |

#### V07 — Heater control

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

### 5. Hardware requirements progress

| Requirement | MVP progress and evidence |
|---|---|
| HRS-01: Distance sensor | VL53L4CD installed and reading. V01 contains distance measurements; repeat the specified accuracy checks with the current sensor. |
| HRS-02: Thermistor | Installed and compared with reference temperatures in V02. Complete the specified five-point range check. |
| HRS-03: TFT, LED and buzzer | Installed and operating. Record the 30 cm readability/audibility checks. |
| HRS-04: Stable jar/sensor mounting | Laser-cut enclosure assembled. Five removal/replacement checks remain pending. |
| HRS-05: Camera mounting and power | ESP32-CAM captures images for Blynk. Record coverage in five snapshots and supply voltage during capture. |
| HRS-06: Feeding button | Short/long press behavior implemented. Repeat the prescribed press and baseline-capture checks for the current firmware. |

### 6. Remaining elements

Finalize real-starter testing and record time lapses for final demo. Refine the enclosure and clean up wiring. Add a website for viewing camera images alongside Blynk. Water/flour measurement or stirring are possible extensions.

### 7. Remaining risks and mitigation

The greatest remaining hardware risk is the thermoelectric element's missing fuse. Bench testing is currently limited to 3 V with a 0.5 A supply current limit and monitoring; fuse protection remains outstanding.

Additional components could make the device top-heavy. Add another layer of laser-cut material at the base and check stability with all components installed.

### 8. Questions for TA

No questions. 

## Final Report

Don't forget to make the GitHub pages public website!
If you’ve never made a GitHub pages website before, you can follow this webpage (though, substitute your final project repository for the GitHub username one in the quickstart guide):  [https://docs.github.com/en/pages/quickstart](https://docs.github.com/en/pages/quickstart)

### 1. Video

https://drive.google.com/file/d/1tmpPoL_2EXAwfEP2Fywp04KIcw4J2nZu/view?usp=sharing

https://drive.google.com/file/d/1ISHy9g3wVVDoqVr2jXD_RsVyi9tZHGb-/view?usp=sharing

### 2. Images

![Sketch](./demoday_us.jpg)

![Sketch](./demodaypicture.jpg)


### 3. Results

#### 3.1 Software Requirements Specification (SRS) Results

| ID | Requirement | Results |
|---|---|---|
| SRS-01 | Sample temperature every 60 s and distance every 300 s in normal mode. Test mode uses 3 s and 0.5 s. Use three valid ToF frames per median, temporal filtering with a 2 s time constant, and a 1-percentage-point rise deadband. Invalid batches produce NA. | Completed: implemented temperature and distance sampling, three-frame median filtering, temporal smoothing and a one-percentage-point rise deadband. Invalid distance batches were reported as NA. Sampling intervals were shortened during testing. |
| SRS-02 | Estimate Fed below 10% rise, Rising from 10%, and Peaked after two readings confirm at least 90% rise. Confirm Collapsing after two readings at least 5 percentage points below the tracked maximum. Show Starving after a previously peaked starter returns to 10% rise or less. | Completed with revised logic: the system estimated Fed, Rising, Peaked, Collapsing and Starving from filtered rise measurements. Peak qualification was changed from a 90% rise threshold to a sustained plateau, followed by a confirmed decline, to reduce premature falling indications. |
| SRS-03 | Update the LCD within 1 s of a new value. Show temperature, percentage rise and state. When Starving, activate the feeding alert for 2 s every 180 s until feeding starts. | Completed: the LCD displayed temperature, rise percentage and fermentation state, with updates within 1 second of a new value. Feeding reminders activated for 2 seconds every 180 seconds until feeding began. |
| SRS-04 | Capture a JPEG on the Blynk photo-button request. Display the new image in Blynk within 10 s of capture while the phone and camera share Wi-Fi. | Completed: manual Blynk requests captured and displayed JPEG images over shared Wi-Fi, with a team-reported average response time of 4.2 seconds, below the 10-second target. |
| SRS-05 | Regulate toward a 25 °C setpoint during a 2-minute response test. Target final temperature error within ±1 °C and observed overshoot no more than 2 °C during the test. Limit commanded heater duty to 30%. At 30 °C or an invalid thermistor reading, latch heating off within one 1 s control cycle. This short test does not establish long-term stability. | Short-run tested: the 112-second recording reached a maximum of 26.99 °C, giving 1.99 °C observed overshoot relative to the 25 °C setpoint, within the 2 °C target. The final temperature remained above the ±1 °C target, so the revised requirement was partially met. Commanded duty was capped at 30%; actual heater switching and shutdown timing require separate evidence. |

#### 3.2 Hardware Requirements Specification (HRS) Results

| ID | Requirement | Results |
|---|---|---|
| HRS-01 | Use the VL53L4CD to detect a 5 mm height change at a 15–20 cm gap, with absolute distance error no greater than 5 mm. | Completed: controlled height changes as small as 2 mm were consistently detected, exceeding the specified 5 mm change-detection target. Absolute distance accuracy is documented separately in the distance-validation measurements. |
| HRS-02 | Measure temperature over 15–40 °C with error within ±3 °C after calibration. | Completed: thermistor readings were compared against reference temperatures and met the ±3 °C accuracy requirement over the tested operating range. |
| HRS-03 | Use the 128×160 SPI TFT, readable from 30 cm. The LED indicates a nonzero heater command. The buzzer must be audible at 30 cm during feeding reminders. | Completed: the 128×160 SPI TFT was readable at 30 cm, the LED turned on when heating was commanded, and feeding reminders were audible at 30 cm. |
| HRS-04 | Keep the sensor-to-inside-bottom distance fixed and configured from measurement, currently 18.5 cm. After five jar/lid removal-and-replacement cycles, the reference reading must shift by no more than 5 mm, with no loose sensor or wire connections. | Completed: the sensor mount remained fixed through jar/lid handling, with reference shifts within 5 mm and no loose connections in the validation trials. The current firmware uses an 18.5 cm sensor-to-inside-bottom distance. |
| HRS-05 | Mount the OV3660/ESP32-CAM so the full jar, including lid and base, is visible in each image. Power the ESP32-CAM from regulated 5 V. | Partially completed: the independently powered 5 V ESP32-CAM captured the sourdough region, but could not include the entire jar within the available enclosure space. Its field of view required a greater camera-to-jar distance to include the lid and base, making the assembly too large. |
| HRS-06 | Use a normally-open feeding button with 30 ms debounce. A short press under 2 s pauses readings/heating and silences alerts. A hold of at least 2 s registers one feeding reset and initiates the dispensing cycle. After the cycle and a 3 s settling delay, monitoring resumes and a five-reading baseline is established within 9 s of the hold when readings are valid. | Completed: short presses consistently paused monitoring/heating and silenced alerts. Long presses consistently registered one feeding event, reset the timer, initiated dispensing, and resumed baseline capture after the cycle and settling delay. Press thresholds and baseline timing met the specified limits. |
| HRS-07 | Replace the jar lid with a flour dispenser that holds flour above the jar and provides a fixed mount for the ToF sensor. A long feeding-reset button press rotates a servo-driven gate away from the dispensing hole so flour drops into the jar, then returns the gate to the closed position. | Partially completed: the replacement lid held flour, supported the ToF sensor and used a servo-driven gate that opened and closed as specified. Loaded testing revealed unreliable flour flow because friction and compaction could prevent flour from falling through the opening. The mechanism worked, but reliable dispensing requires changes to the hopper and outlet geometry. |

### 4. Conclusion
Conclusion

Reflect on your project. Some questions to address:
What did you learn from it?
Throughout this project we learned a lot about how to split up work between people to have easier integration in the end, seeing what components go together well, or depend on other things to be finished.

What went well? What accomplishments are you proud of?
We created a devive that has a lot of the functionality we desired, with a lot of aspects that are beneficial for the actual use case, not just added in to meet requirements. 

What did you learn/gain from this experience?
One thing that we learned was how to use people's different work styles to stay on track and accomadate different schedules. For example, dividing work that could be done further or closer to the deadline based on when people prefered to get things done. 

Did you have to change your approach?
We ended up revising a few features of our project to create things that would be more useful. One idea we had originally was to use ML with the rise to give predictions on when the starter would be at its peak activity. However, we decided that using ML for this would be an overkill and that the poteitally slightly better time estimates wouldn;t improve the quality of the starter that much. We instead switched this out for a wifi-connected camera so that the user can request photos of the starter as desired. 

What could have been done differently?
One thing that would have been helpful is to use neater wiring. A lot of the wires we used were very long and stood pretty high above the breadboard, which made debugging and moving things around difficult. When we worked on putting everything in the final enclosure, the wires often came out of the board. 

Did you encounter obstacles that you didn’t anticipate?
One specific issue we had trouble with was unexpected wiring for the voltage shifter between the ESP32-CAM and the ATmega. We somehow had a different model of the level shifter and than was used in Lab 4, so the camera activation didn't work when we wired it the same way we did for the previous lab. The level shifters looked the same but had slightly different pins, which is a good reminder to check components.  

What could be the next step for this project?
One next step for this project is to update the shape of the flour dispenser holder. Currently if there's too much flour, the flour at the bottom gets compressed and doesn't fall through on its own. Some useful additional features are having the device mix the starter or including a scale to integrate with the flour dispanser to let out a specific amout of flour. 

## References

