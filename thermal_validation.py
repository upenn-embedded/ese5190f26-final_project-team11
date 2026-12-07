#!/usr/bin/env python3
"""Record serial temperatures and graph them against the configured setpoint.

Live recording (close your IDE serial monitor first):
  python3 -m pip install pyserial
  python3 thermal_validation.py --port /dev/cu.usbmodemXXXX --minutes 15
List ports: python3 -m serial.tools.list_ports
Saved serial log (no dependencies):
  python3 thermal_validation.py --input serial_log.txt
Outputs: thermal_results.csv and thermal_results.svg in the current directory.
Open the SVG in a browser. Setpoint is read from sensor_logger.c by default;
use --setpoint if the flashed firmware uses a different value. This utility
reads serial data only and does not change the heater settings.
"""
import argparse
import csv
import html
from pathlib import Path
import re
import time


def graph(rows, target, path):
    if not rows:
        return
    width, height = 960, 540
    left, top, pw, ph = 85, 95, 760, 365
    duration = max(rows[-1][0], 1)
    low = min([r[1] for r in rows] + [target]) - 1
    high = max([r[1] for r in rows] + [target]) + 1
    x = lambda t: left + t / duration * pw
    y = lambda c: top + (high - c) / (high - low) * ph
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}">', '<rect width="100%" height="100%" fill="white"/>', '<g font-family="sans-serif" font-size="15" fill="#222">', '<text x="85" y="30" font-size="22">Heater-thermistor PID Validation</text>']
    for i in range(6):
        temp = low + (high-low)*i/5
        elapsed = duration*i/5
        parts += [f'<path d="M{left},{y(temp):.2f}h{pw}" stroke="#ddd"/>', f'<text x="72" y="{y(temp)+5:.2f}" text-anchor="end">{temp:.1f}</text>', f'<text x="{x(elapsed):.2f}" y="487" text-anchor="middle">{elapsed/60:.1f}</text>']
    parts += [f'<path d="M{left},{y(target):.2f}h{pw}" stroke="#b34b24" stroke-width="2" stroke-dasharray="8 5"/>', '<polyline fill="none" stroke="#245f91" stroke-width="2" points="'+' '.join(f'{x(t):.2f},{y(c):.2f}' for t,c,*_ in rows)+'"/>', '<text x="450" y="525">Elapsed time (minutes)</text>', '<text transform="translate(22 320) rotate(-90)">Temperature (°C)</text>', '</g></svg>']
    # Duty is the firmware PWM command, not a measured current or power.
    parts.pop()  # Insert the duty trace before closing the SVG group.
    duty_y = lambda duty: top + (30-duty)/30 * ph
    for duty in range(0, 31, 5):
        parts.append(f'<text x="{left+pw+12}" y="{duty_y(duty)+5:.2f}" fill="#38733d">{duty/100:.2f}</text>')
    points = ' '.join(f'{x(row[0]):.2f},{duty_y(row[3]):.2f}' for row in rows)
    parts += [f'<polyline fill="none" stroke="#38733d" stroke-width="2" points="{points}"/>',
              '<text transform="translate(935 330) rotate(-90)" fill="#38733d">Heater PWM duty (fraction)</text>',
              '<g font-size="13"><path d="M85 65h28" stroke="#245f91" stroke-width="2"/><text x="122" y="70">Temperature</text>',
              '<path d="M270 65h28" stroke="#38733d" stroke-width="2"/><text x="307" y="70">PWM duty</text>',
              f'<path d="M435 65h28" stroke="#b34b24" stroke-width="2" stroke-dasharray="8 5"/><text x="472" y="70">Setpoint ({target:g} °C)</text></g>',
              '</g></svg>']
    path.write_text('\n'.join(parts))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--port')
    source.add_argument('--input', type=Path)
    parser.add_argument('--minutes', type=float, default=15)
    parser.add_argument('--baud', type=int, default=9600)
    parser.add_argument('--setpoint', type=float)
    parser.add_argument('--output', type=Path, default=Path('thermal_results'))
    args = parser.parse_args()
    target = args.setpoint
    if target is None:
        firmware = Path(__file__).parent / 'sensor_logger' / 'sensor_logger.c'
        match = re.search(r'^#define HEATER_SETPOINT_C\s+([\d.]+)', firmware.read_text(), re.M)
        if not match:
            parser.error('Cannot read firmware setpoint; supply --setpoint.')
        target = float(match[1])
    if args.port:
        try:
            import serial
        except ImportError:
            parser.error('Install serial support: python3 -m pip install pyserial')
        stream = serial.Serial(args.port, args.baud, timeout=1)
        print('Opening serial may restart the board. Capture baseline as needed.')
    else:
        stream = args.input.open('rb')
    rows = []
    first_ms = last_ms = None
    start = time.monotonic()
    csv_path = args.output.with_suffix('.csv')
    svg_path = args.output.with_suffix('.svg')
    print(f'Setpoint: {target:g} °C. Recording; Ctrl+C stops and saves graph.')
    try:
        with stream, csv_path.open('w', newline='') as out:
            writer = csv.writer(out)
            writer.writerow(['elapsed_s', 'temperature_c', 'setpoint_c', 'heater_duty_pct', 'heater_fault'])
            while not args.port or time.monotonic()-start < args.minutes*60:
                line = stream.readline()
                if not line:
                    if args.input:
                        break
                    continue
                fields = line.decode('utf-8', errors='replace').strip().rstrip('\\').split(',')
                try:
                    ms = int(fields[0]); temp = float(fields[2])
                    duty = int(fields[5]); fault = int(fields[6])
                except (ValueError, IndexError):
                    continue
                if last_ms is not None and ms < last_ms:
                    print('Board timestamp restarted; stopping to avoid mixing runs.')
                    break
                last_ms = ms
                if first_ms is None:
                    first_ms = ms
                row = ((ms-first_ms)/1000, temp, target, duty, fault)
                rows.append(row); writer.writerow(row); out.flush()
                if len(rows) == 1 or len(rows)%10 == 0:
                    graph(rows, target, svg_path)
                    print(f'{row[0]:.1f} s: {temp:.2f} °C, duty {duty}%, fault {fault}')
    except KeyboardInterrupt:
        pass
    finally:
        graph(rows, target, svg_path)
    if rows:
        print(f'Saved {len(rows)} samples: {csv_path}, {svg_path}')
        print('These are thermistor readings, not independent reference measurements.')
    else:
        print('No valid CSV samples received; check port, baud and firmware.')


if __name__ == '__main__':
    main()
