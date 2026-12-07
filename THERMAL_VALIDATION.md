# Two-minute thermal validation

Use `thermal_validation.py` to record serial temperatures and generate a graph with the heater setpoint. This tool does not enable heating or change firmware settings.

## Setup

1. Upload the starter-monitor firmware to the ATmega.
2. Check the thermistor connection and external heater supply. Use your established bench-test voltage and current limit.
3. Close the Arduino IDE serial monitor/data visualizer so the logger can open the serial port.
4. Open Terminal and enter the repository:

```bash
cd /Users/elizabeth/ese5190f26-final_project-team11
```

Install serial support once:

```bash
python3 -m pip install pyserial
```

Find the ATmega serial port:

```bash
python3 -m serial.tools.list_ports
```

Use the ATmega/mEDBG port, not the ESP32-CAM port.

## Record for two minutes

Replace `/dev/cu.usbmodemXXXX` with your actual port:

```bash
python3 thermal_validation.py --port /dev/cu.usbmodemXXXX --minutes 2
```

The baud rate defaults to 9600. The setpoint is read from the local `sensor_logger/sensor_logger.c`; confirm that it matches the firmware you uploaded. To explicitly record a 25 °C setpoint:

```bash
python3 thermal_validation.py --port /dev/cu.usbmodemXXXX --minutes 2 --setpoint 25
```

Start logging before turning on the external heater supply to capture the initial response. Opening serial may restart the ATmega. A heater fault stays latched until the ATmega restarts; resolve the cause before restarting. If `heater_fault` remains 1 or duty stays 0, the run does not demonstrate active heating.

Recording stops after two minutes. Press Ctrl+C to stop early and save the graph.

## View the results

The current directory receives:

- `thermal_results.csv`: elapsed seconds, temperature, setpoint, heater duty percentage and heater fault.
- `thermal_results.svg`: temperature and PWM duty versus time: blue temperature (left °C axis), dashed setpoint, and green commanded heater duty (right 0–100% axis).

Open the graph:

```bash
open thermal_results.svg
```

Rename or copy both files before repeating the test, or choose another output prefix:

```bash
python3 thermal_validation.py --port /dev/cu.usbmodemXXXX --minutes 2 --output thermal_run_02
```

## What to include in the report

Record the start temperature, setpoint, final temperature, supply settings and whether heating/faults were observed. Include the graph and, if available, a PD5 PWM scope capture taken during the run. Scope ground connects to shared circuit ground.

A two-minute test demonstrates initial response. If settling, overshoot or steady error cannot be established, write **“not established within the two-minute test.”** It does not prove the ten-minute stability requirement. Temperature is measured by the device's thermistor, not an independent reference thermometer.

## Graph an existing serial log

Save the raw serial CSV output as `serial_log.txt`, then run:

```bash
python3 thermal_validation.py --input serial_log.txt --setpoint 25
```

This mode requires no pyserial installation. Comment/header lines are skipped. If the board timestamp restarts, logging stops to avoid combining separate runs.

The plotted duty is the firmware PWM command, not measured Peltier current or power. Use the PD5 scope capture to independently verify the PWM waveform.
