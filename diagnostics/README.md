# Hardware diagnostic firmware

This is a separate ESP-IDF project. It does not activate the traffic controller,
USB host, camera or display. Its build does not replace the main firmware.
All peripheral electrical-verification gates default to disabled. The UART
console is the only interface initialized at startup.
The diagnostic allows boot to continue if PSRAM is absent and reports that
condition as `FAIL`; this setting does not change the main firmware.

## Safety and authorization

- Confirm the target and exclusive ownership of the serial port, existing
  firmware and recovery path before any reset or flashing. Opening a serial port
  may toggle control lines and reset the board.
- Inspect the generated flash arguments and image identity. Obtain explicit
  authorization before flashing; never erase flash or modify eFuses as part of
  this diagnostic. The build alone is not a physical test.
- Confirm each module's electrical details before enabling its gate in
  `idf.py -C diagnostics menuconfig` under **Hardware diagnostics**. A gate is
  an operator assertion, not an electrical measurement. Changing it does not
  change the wiring. Do not energize an unverified module.
- A disabled gate rejects its test without configuring that peripheral's GPIO.
  Boot and reset pin states are outside this application's control; verify the
  attached circuits are safe during reset as well.
- This diagnostic does not provide traffic-control safety. Use only on an
  isolated bench, not to control real traffic.

Required checks include LED supply, current limiting and active polarity;
button voltage, polarity and pulls; HC-SR04 power, common ground, ECHO divider
and 3.3 V TRIG compatibility; and buzzer supply and 3.3 V high-level input.
The TFT controller, supply, and backlight remain unidentified. USB OTG power
and protection remain unverified; this firmware does not start USB host.
The LED test configures all three signal GPIOs together and requires the same
verified active polarity for all of them. Leave its gate disabled if their
polarities differ or are unknown.
The eight-pin, 1.44-inch, 128×128 description does not identify a controller.
Inspect markings or manufacturer documentation, or supply clear photographs of
both sides, before choosing a display driver or sending a test pattern.

## Build and host tests

Activate ESP-IDF v6.1.1 as described in the root README, then:

```sh
idf.py -C diagnostics build
c++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -Idiagnostics/main test/diagnostic_echo_test.cpp -o /tmp/diagnostic_echo_test
/tmp/diagnostic_echo_test
c++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -Idiagnostics/main diagnostics/main/protocol.cpp test/diagnostic_protocol_test.cpp \
  -o /tmp/diagnostic_protocol_test
/tmp/diagnostic_protocol_test
c++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -Idiagnostics/main test/diagnostic_test_state_test.cpp -o /tmp/diagnostic_test_state_test
/tmp/diagnostic_test_state_test
c++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -Itest/diagnostic_fakes -Idiagnostics/main -Icomponents/hardware_config/include \
  diagnostics/main/outputs.cpp test/diagnostic_outputs_test.cpp -o /tmp/diagnostic_outputs_disabled_test
/tmp/diagnostic_outputs_disabled_test
c++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -DCONFIG_DIAG_LEDS_VERIFIED=1 -DCONFIG_DIAG_BUZZER_VERIFIED=1 \
  -Itest/diagnostic_fakes -Idiagnostics/main -Icomponents/hardware_config/include \
  diagnostics/main/outputs.cpp test/diagnostic_outputs_test.cpp -o /tmp/diagnostic_outputs_enabled_test
/tmp/diagnostic_outputs_enabled_test
c++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -Itest/diagnostic_fakes -Idiagnostics/main -Icomponents/hardware_config/include \
  -Icomponents/ultrasonic/include diagnostics/main/ultrasonic_test.cpp \
  components/ultrasonic/ultrasonic_filter.cpp test/diagnostic_ultrasonic_test.cpp \
  -o /tmp/diagnostic_ultrasonic_disabled_test
/tmp/diagnostic_ultrasonic_disabled_test
c++ -std=c++17 -Wall -Wextra -Werror -pedantic -DCONFIG_DIAG_ULTRASONIC_VERIFIED=1 \
  -Itest/diagnostic_fakes -Idiagnostics/main -Icomponents/hardware_config/include \
  -Icomponents/ultrasonic/include diagnostics/main/ultrasonic_test.cpp \
  components/ultrasonic/ultrasonic_filter.cpp test/diagnostic_ultrasonic_test.cpp \
  -o /tmp/diagnostic_ultrasonic_enabled_test
/tmp/diagnostic_ultrasonic_enabled_test
```

The simulated GPIO and RMT tests exercise software behavior only; they do not
validate actual electronics, timing, or sensor readings.

The generated flash arguments are in `diagnostics/build/flash_args` and
`diagnostics/build/flasher_args.json`. They are build artifacts, not
authorization to flash. A final flash command must specify the confirmed port
and be inspected before authorization.

## Bench procedure

1. Record the board and module markings, serial adapter identity, installed
   firmware and recovery image, electrical checks, gate selections, build
   revision, and image hashes. Record the initial `status` output after
   authorized flashing; all physical tests must initially say `NOT TESTED`.
2. With the verified LED polarity, test one colour at a time. Observe the
   requested colour, the absence of the others, and that it turns off afterward.
   Record the observation and use `confirm <colour> pass` or `fail`.
3. Configure and test each verified button separately. Observe raw transitions
   and a debounced press and release for the intended button. Confirm each
   button separately; a held-at-boot button should still generate a press after
   the debounce interval.
4. With verified sensor wiring, enter calibrated filter thresholds and compare
   raw and filtered distances with measured reference positions. Record the
   positions, samples, setup, and uncertainty. Check that invalid or timed-out
   echoes produce an explicit status and unknown presence. Do not disconnect
   or rewire a sensor to create a fault without authorization.
5. Test the verified buzzer and record whether it sounds and stops. Leave the
   display and camera as `NOT TESTED` until their separate prerequisites are met.

Use the module's actual documentation and the measurement uncertainty to define
acceptance tolerances; no measurement accuracy has yet been established here.

## Console

The diagnostic uses the configured default UART0 console and disables the
secondary USB-Serial/JTAG console. `help` lists commands
and `status` prints test states and heap/PSRAM. Commands are ASCII lines:

| Command | Purpose |
|---|---|
| `led red high 1000` | Test one LED with the **verified** active level (`high` or `low`) and a duration of 1–5000 ms. Substitute `yellow` or `green`. |
| `button emergency low up 25` | Sample one button with its verified active level and pull (`up`, `down`, or `floating`), and the chosen debounce interval in ms (1–1000). Substitute `ns` or `ew`. |
| `ultrasonic 100 150 1000` | Sample with presence-enter and presence-exit thresholds in mm and a cooldown in ms. These are example test inputs, not calibrated values. |
| `buzzer 500` | Test the verified high-trigger buzzer for 1–5000 ms. |
| `stop red`, `stop button-emergency`, `stop ultrasonic`, `stop buzzer` | Stop the corresponding test. Stopping button sampling leaves its configured pin as an input. |
| `confirm red pass` | Record an operator-observed result after a completed test; use `fail` for a failed observation. Other individual names are listed by `status`. |

Outputs are switched off after their timed tests. Buttons are sampled at a
10 ms task period. On a GPIO shutdown error the output task reports `FAIL` and
retries; software cannot guarantee a safe physical state if the GPIO or task
fails. Button output includes raw
level, debounced state and press/release events; confirm each button individually
after observing both edges. A valid ultrasonic sample permits operator
confirmation only after comparison to a known reference. `PASS (operator)` is
an observation entered by the operator, not proof by the firmware; `FAIL` and
`NOT TESTED` are reported separately. An invalid measurement or timeout never
establishes a successful sensor test. Results from superseded commands cannot
change the status of a later test.

The HC-SR04 implementation uses a hardware RMT trigger and receiver, a 100 ms
measurement cycle, a bounded 80 ms receive timeout, and the existing median
filter. Stopping or restarting the test does not bypass the interval between
triggers. Initial conversion uses 340 m/s and a 20–4000 mm validity range from
the [Elecfreaks HC-SR04 reference](https://cdn.sparkfun.com/datasheets/Sensors/Proximity/HCSR04.pdf);
these are nominal values, not calibration or proof of this module's behavior.
Filter thresholds and cooldown are operator inputs. One sensor measures one
location; it does not verify vehicle counts.

TFT and camera always remain `NOT TESTED` in this firmware. No controller is
assumed and no display test pattern is sent.
