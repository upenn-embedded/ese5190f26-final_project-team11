# Final Project

**Team Number:** 11

**Team Name:**

| Team Member Name | Email Address       |
|------------------|---------------------|
| Elizabeth Luo        | eluo@engineering.upenn.edu           |
| Owen Tuleya         | otuleya@engineering.upenn.edu           |
| Ajay Sheth       | shethab@engineering.upenn.edu           |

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

| ID     | Description                                                                                                                                                                                                              |
| ------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| SRS-01 | Periodically measure temperature and distance and filter measurements to reduce noise, reject invalid readings (evevry minute)  |
| SRS-02 | Identify fermentation stage using the starter height over time, manually validate based on our decisions (every 10 minutes) |
| SRS-03 | Display the stage and provide notifications through visual + secondary source for when starter needs feeding, simulate different stages and check for correct display and notifications (as needed, average over an 8 hour time frame) |
| SRS-04 | Use Blynk to transmit images over Wifi of the whole set up as prompted by user. (Used to be algorithm/model to predict peak times and when feeding is required, find test data to validate but we decided that didn't make much sense as it would be most likely just a regression model) |
| SRS-05 | If the container is too cold, use a thermoelectric cooler to heat it back up |
| SRS-06 | Ability to set when you want to make bread by and have it tell you the amount it needs to be fed and what ratio |

### 6. Hardware Requirements Specification (HRS)

**6.1 Definitions, Abbreviations**

No special terms / acronyms

**6.2 Functionality**

| ID     | Description                                                                                                                        |
| ------ | ---------------------------------------------------------------------------------------------------------------------------------- |
| HRS-01 | Distance sensor detects changes in starter height, able to detect 5mm difference at a disatnce of 15-20 cm, manually position test heights and compare sensor readings |
| HRS-02 | Analog temperature-sensor measures temperatures between 15-40 C, within 3 C after calibration, compare to reference temperatures  |  
| HRS-03 | I2C OLED display and LED/buzzer for alerts that is large enough to be easily read   |
| HRS-04 | Securely position sensors and wires so that device can be moved, lar lid removed, turned over, etc      |
| HRS-05 | Include camera set up in manner that can display image of full set-up|
| HRS- 06 | Reset button to turn of buzzer, set new height after feeding|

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


### Current state of project
Have all of the functionality done, need to actually put everything in the proper setting

### Next week's plan
Actaully test with the sourdough starter, update our label threshold based on the real readings, figure out how to put things with the jar and update box as needed to fit everything, validate PID control

## MVP Demo
### Last week's progress
Hardware- laser cut the enclosure, attached everything to jar (HRS-04), added reset button for feedings (HRS-06)

Firmware- Added in buzzer and LED (SRS-03), updated distance readings to clean signal, added camera and Blynk transmission (SRS-04), tested PID (SRS-05), 


### Current state of project
Have all of the basic functionality implemented and tested. Removing SRS-04 (machine learning) and replaced it with camera and Blynk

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

