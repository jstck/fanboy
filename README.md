# Fanboy

ESP32-C6 firmware that regulates a room's temperature with 12 V PC fans: built to cool a bedroom by blowing in fresh air, but it works for any fan-driven cooling or heating.
Inside a weekly schedule, a PI controller adjusts the fan speed toward a set temperature measured by a DS18B20, fading in and out smoothly. A web UI shows live status, 24 h graphs and all settings.

## Hardware

Board: Waveshare ESP32-C6-Zero. Fans: 12 V PC fans in parallel, either 4-pin (PWM) or 2/3-pin. Pick the type under *Fan type* on the Settings page.

| What | GPIO | 4-pin fans | 2/3-pin fans |
|---|---|---|---|
| DS18B20 data | 0 | 4.7 kΩ pull-up to 3.3 V | same |
| Fan PWM | 20 | Through an open-collector (inverting) transistor to the fans' PWM pin | To a low-side MOSFET switching the fans' supply |
| Fan tach | 19 | Pull-up to **3.3 V** (the C6 isn't 5 V tolerant). One fan's tach is enough | same |
| Fan supply switch | 18 | Small transistor driving a high-side P-MOSFET in the fans' +12 V | Not used (held off) |

- PWM runs at 25 kHz, per the 4-pin fan spec. *Invert PWM output* (default on) matches the open-collector driver. Turn it off in Settings if the GPIO drives the PWM pin or MOSFET directly.
- **4-pin fans** keep spinning at 0 % PWM, so the firmware switches the 12 V supply off whenever the fans should stop: when idle, and in standby with *Stop fans when not needed*.
- **2/3-pin fans** run and stop by PWM alone. They may not start at low duty, so starting from standstill gives them a *kickstart*: a short burst at a higher duty (default 75 % for 0.5 s; bigger fans tend to need more). The tach reads garbage while the supply is PWMed. If a fan misbehaves at 25 kHz, try a low frequency (`FAN_PWM_FREQ_HZ` in `include/config.h`).
- The tach is only for display. Nothing depends on it, so it can be left unconnected. If using multiple parallel fans, only one tach signal should be connected.
- Keep the fans off during reset and boot, before the firmware drives the pins. For 4-pin: a pull-down on the switch transistor's base/gate, and a pull-up from the P-MOSFET gate to +12 V. With the switch off, the PWM pin floating at boot doesn't matter. For 2/3-pin: a pull-down on the MOSFET gate (a non-inverting driver), so the fans stay off until the firmware starts.
- Pins and timing constants live in `include/config.h`, along with notes on which C6-Zero pins to avoid.

### Power

Everything can run from one 12 V supply: the fans directly, and the ESP32 through a small buck converter, sharing GND.

- **12 V rail:** add a bulk capacitor (100–470 µF) close to where the fans' supply is switched.
- **ESP32:** set the buck converter to 5 V before connecting it, and feed the board's **5V** pin, not 3.3 V. The onboard regulator then filters the converter's ripple and tolerates an output that's a bit off. Power the DS18B20, and the pull-ups for its data line and the tach, from the board's 3.3 V pin.
- **USB-C PD:** a PD trigger ("decoy") board set to 12 V works as the supply, but 12 V is optional in USB PD and many chargers don't offer it (the trigger board then typically gives 9 V or 5 V). Measure the output with the charger you'll use before connecting anything, and check that its 12 V current rating covers the fans plus the ESP32.
- **USB without the 12 V supply** (e.g. for flashing): **disconnect the fans first.** USB power can leak backwards through the buck converter onto the 12 V rail, and the fans would then try to run from the USB port.
- **USB with the 12 V supply connected** (e.g. for the serial console) is fine: the C6-Zero has a diode that keeps the 5V pin from feeding back into the USB port. Check the schematic if you use another board.

### Schematic

[`schematics/`](schematics/) has an example circuit for a typical use case (4-pin fans on a 12 V supply). It is an example, not the only way to build this: adapt it to your fans, supply and parts. It comes in two forms:
- a KiCad 10 project (`fanboy.kicad_pro`). The ESP32-C6-Zero symbol is in the project's own library, `fanboy.kicad_sym`.
- a PDF, [`fanboy.pdf`](schematics/fanboy.pdf), for viewing without KiCad.

The circuit uses an IRF9540N P-MOSFET to switch the fans' 12 V and 2N3904 transistors to drive that MOSFET and the PWM pin. It also has an RC filter on the tach line and a 12 V → 5 V buck converter for the ESP32.

#### Component selection

The same notes are in the schematic.

**Q1 (P-channel MOSFET, fan supply switch).** The IRF9540N is just an example and is really overkill. Requirements:
- Vds rated at least -30 V (margin on a 12 V supply).
- Vgs rated ±20 V, since the gate is driven the full 12 V below the source.
- Decently low Rds(on) at Vgs = -10 V. Losses are I² × Rds(on), so make sure it handles the current and thermal load of the fans with some margin. Fans without "soft start" often draw a bigger current at start-up.

Examples:
- TO-220: IRF9540N, IRF9Z34N, IRF4905, IRF9530N
- SOT-23: AO3407A, IRLML9301

Avoid parts rated only ±12 V Vgs (e.g. AO3401A, IRLML6402), unless you modify the gate driver (such as with a voltage divider) to limit the Vgs swing.

**Q2, Q3 (switch and PWM drivers).** Plenty of small-signal NPN transistors will work, such as 2N3904, 2N4401, 2N2222, BC547, BC337, 2SC1815 or S8050. Use whatever you have. Check the datasheet for the pinout: it varies between types, and sometimes between manufacturers of the same type (like the 2N2222).

The firmware isn't tied to this circuit. It works with a little bit of everything:
- other transistors or driver stages. If the PWM output isn't inverted, turn off *Invert PWM output* in Settings. If the supply switch is active low, change `FAN_SWITCH_ACTIVE_HIGH`.
- other pins or another ESP32-C6 board: set them in `include/config.h`.
- other ESP32 variants, just adapt `platformio.ini` to match.
- 2/3-pin fans (see the table above), typically with an N-channel mosfet as a low-side switch.
- no tach at all. It is only used for information (see how fast turns, and show status if it unexpectedly stops).

## Build and flash

```sh
cp include/secrets.example.h include/secrets.h   # then fill in WiFi networks + OTA password
pio run -e c6 -t upload && pio device monitor     # USB
FANBOY_OTA_PASSWORD=... pio run -e c6-ota -t upload   # over WiFi, once it's running
```

`secrets.h` can list any number of networks (home, bedroom, …). The device joins the strongest one in range and reconnects or switches by itself.

The web UI (`web/*.html`, `.css`, `.js`) is gzipped into the firmware at build time by `scripts/embed_web.py`, so there's no separate filesystem upload.

## First-time setup and tuning

1. **Set the time zone** on the Settings page. The default is `UTC0`, so the schedule runs at the wrong hours until you change it.
2. **Set up the fan hardware** under *Fan hardware* in Settings: *Fan type*, *Pulses per revolution* (2 for most fans) and, for 2/3-pin fans, the kickstart.
3. **Check the fan on the [Test page](#test-page).** Make sure the speed follows the duty (if it runs backwards, toggle *Invert PWM output* in Settings). For 2/3-pin fans, check that they start reliably from 0 and adjust the kickstart if not. Run an *RPM sweep* (up, then down) and set *Min duty* and *Max duty* to where the speed actually changes. The default of 25 % is a guess.
4. **Choose cooling or heating** (*Fans are for*): cooling gives more fan when it's warmer than the setpoint, heating more fan when it's colder.
5. **Tune the controller** by watching the graphs over a few nights. The defaults are only a starting point:

   | Setting | Default |
   |---|---|
   | Setpoint | 20 °C |
   | Kp | 30 % per °C |
   | Ki | 0.05 % per °C·s |
   | Kd | 0 |
   | Min / max duty | 25 % / 100 % |
   | Fade time | 30 s (full 0→100 % sweep) |
   | Sensor-fault duty | 40 % |
   | Schedule | every day 21:00 → 07:00 |

   If the temperature oscillates around the setpoint, lower Kp or Ki. If it stays above the setpoint for long stretches while the fans aren't at max, raise Ki.

## Use

Open <http://fanboy.local> (or the IP printed on the serial monitor). The web UI has three pages:
- **Status** (`/`): live temperature, setpoint and fan output, the mode buttons, and graphs of temperature, fan duty and fan speed over the last 1, 6 or 24 h. Fan speed (tile and graph) shows only when there's a tach signal.
- **Settings** (`/settings`): control, schedule, time zone and fan hardware, saved together.
- **Test** (`/test`): manual fan control, see [below](#test-page).

- **Mode:** *Scheduled* follows the schedule, *On* regulates now, and *Off* stops. Mode changes fade too. (In the API, *Scheduled* is `"mode":"auto"`.)
- **Schedule:** one window per weekday. If the stop time is at or before the start time, the window ends the next morning, so Mon 21:30→07:00 runs until Tuesday 07:00. *Scheduled* needs NTP time (see [When things fail](#when-things-fail) for what happens without it), so set your **time zone** as a POSIX TZ string. Include the DST rules (for example `CET-1CEST,M3.5.0,M10.5.0/3`) and the schedule follows summer time.
- **Control:** when cooling, the error is `room − setpoint`; when heating, `setpoint − room`. Kp is "% duty per °C off target". Ki slowly adds duty while the room stays off target, which removes steady-state offset. Duty is kept within [min, max]. With *Stop fans when not needed*, the fans stop after the PI has asked for 0 % for 2 min, and restart once it asks for at least min duty. Otherwise they idle at min duty.
- **Min duty** is the lowest running duty: the fans start at it (and fade up from there) and stop from it, instead of crawling through the range below where they may stall.
- **History:** RAM only, 1-min averages for 24 h. It's lost on reboot.

Settings are stored in NVS and survive reboots and reflashing.

### When things fail

The fans keep doing something sensible, and the problem shows on the Status page, on the status LED and (if set up) in monitoring:

- **No WiFi or no NTP:** if the clock still isn't set 2 min after boot, *Scheduled* regulates as if *On* (better cool than not) until the time arrives. Once set, the clock keeps running if WiFi drops later, so the schedule keeps working.
- **Temperature sensor fault** (3 bad readings in a row, or no sensor): the fans hold the duty they last regulated to, whenever the schedule says to run, assuming the room stays roughly as it was. If the sensor hasn't given a single reading since boot, they run at the *Sensor-fault duty*. When the sensor comes back, regulation continues from the held duty without a jump.
- **Fan failure:** once a tach signal has been seen, no tach pulses for 10 s while the fans should be running (10 s after they started) is flagged as a possible fan failure. Nothing else changes. It never triggers without a tach. With 2/3-pin fans the tach reads poorly while the supply is pulsed, so this can give false alarms there.

### Status LED

The onboard RGB LED shows the most important active condition, as a steady colour:

| Colour | Condition |
|---|---|
| red | Temperature sensor fault |
| magenta | Fan failure (tach lost while running) |
| blue | No WiFi |
| yellow | No time sync 2 min after boot (running as *On*) |
| cyan | Test mode (manual control) |
| green, or off | All OK |

Under *Status LED* in Settings, set the brightness (default 20 %; the scale follows perceived brightness, 0 turns the LED off) and whether "all OK" is green or dark. At boot it shows red, green, blue in turn. If it goes green, red, blue instead (a board with a different LED), change `STATUS_LED_ORDER` in `include/config.h`.

### Monitoring

Under *Monitoring* in Settings, enter a ping URL from [healthchecks.io](https://healthchecks.io) (or a self-hosted instance), for example `https://hc-ping.com/<uuid>`, and an interval (default 60 min). Set the check's period in healthchecks.io to match, with some grace time.
- The device pings every interval, and at once when a problem starts or ends.
- While there's a sensor fault, a fan failure or no time sync, it pings `<url>/fail`. Test mode isn't counted as a problem.
- If the device or its WiFi goes down, the pings stop, and healthchecks.io alerts when one is overdue.
- Each ping carries a short status summary (problems, temperature, duty, RPM, state, uptime, WiFi). The first ping after boot also gives the reset reason, such as "crash" or "brownout".
- At most one automatic ping per minute; a failed one is retried after a minute. HTTPS certificates are verified. *Send ping now* sends one straight away.

### Home Assistant

For monitoring only (control stays on the device), [Home Assistant](https://www.home-assistant.io) can read the status from `/api/status` with its built-in RESTful integration. The device needs no setup for this and nothing extra is installed on it. Add this to `configuration.yaml`, then check the configuration and restart:

```yaml
rest:
  - resource: http://fanboy.local/api/status   # or the device's IP address
    scan_interval: 60
    sensor:
      - name: Fanboy temperature
        unique_id: fanboy_temperature
        value_template: "{{ value_json.temp }}"
        unit_of_measurement: "°C"
        device_class: temperature
        state_class: measurement
      - name: Fanboy fan duty
        unique_id: fanboy_fan_duty
        value_template: "{{ value_json.duty }}"
        unit_of_measurement: "%"
        state_class: measurement
      - name: Fanboy fan speed
        unique_id: fanboy_fan_speed
        value_template: "{{ value_json.rpm }}"
        unit_of_measurement: "rpm"
        state_class: measurement
      - name: Fanboy setpoint
        unique_id: fanboy_setpoint
        value_template: "{{ value_json.setpoint }}"
        unit_of_measurement: "°C"
        device_class: temperature
      - name: Fanboy mode
        unique_id: fanboy_mode
        value_template: "{{ value_json.mode }}"
      - name: Fanboy state
        unique_id: fanboy_state
        value_template: "{{ value_json.state }}"
    binary_sensor:
      - name: Fanboy problem
        unique_id: fanboy_problem
        value_template: "{{ value_json.health.problems | length > 0 }}"
        device_class: problem
```

- The temperature is `null` (shown as unknown) during a sensor fault. The fan speed is 0 without a tach signal.
- If the device or its WiFi is down, the entities become unavailable. That is a useful alert in itself.
- Home Assistant keeps long-term history, unlike the 24 h in RAM on the device.
- Keep the interval at 30 s or more, and use the IP address (ideally a DHCP reservation) if `fanboy.local` doesn't resolve from Home Assistant.
- The API has no authentication, same as the web UI, so keep the device on a trusted network.
- Other fields are in the same JSON, for example `rssi`, `uptime` and `health.condition`. Open `/api/status` in a browser to see them all.

### Test page

<http://fanboy.local/test> shows the temperature, the sensor's ID, fan RPM and tach, and the fan output. Use it to check the hardware and try fan speeds by hand.

*Enable test mode* pauses the controller and gives you manual control of the fan supply and PWM duty. It doesn't change the saved mode or settings. While test mode is on, the page renews it every second. It ends:
- when you press *Disable test mode*, or hide or leave the page (immediately).
- **5 s after the device last heard from the page**, if the page vanished without saying so: a crashed browser, a sleeping laptop, lost WiFi.

Either way the fan fades from the manual setting back to automatic control. With 2/3-pin fans there's no supply switch to control, and starting from 0 % uses the kickstart, so you can try its settings here.

The fan hardware settings are on the Settings page. Going there, or anywhere else, ends test mode, so set them first and then test.

**RPM sweep** (on the Test page) measures the fans' speed curve. It turns on test mode, then steps through the duties from *From* to *To* in steps of 1, 2, 5 or 10 %. At each step it waits the *settle time*, then averages the RPM over the *measure time*. *Up, then down* also shows where the fans stall, which can be lower than where they start. The result is a chart and a table, with *Copy CSV* and *Download CSV*. The browser keeps the last sweep until the next one. Use the flat parts at each end to pick *Min duty* and *Max duty*. The sweep runs in the browser, so keep the page open and visible: hiding it ends test mode and stops the sweep. With 2/3-pin fans, each start from 0 % gets the kickstart. To find their real start duty, set the kickstart time to 0 first.

### How it runs

The DS18B20 is sampled every 2 s. Fan control runs in its own FreeRTOS task, updating every 100 ms, separate from WiFi and the web server. A WiFi reconnect, which can block for several seconds while scanning, therefore can't stall a fade or the regulation.

### API

- `GET /api/status`: live state, including tach, sensor ID, `fanType`, `direction`, `kicking`, `test` (test mode state), `health` (`condition` shown on the LED, all active `problems`, `clockFallback`, `holding`) and `ping` (monitoring state).
- `GET /api/history`: 24 h of 1-min samples, with `t` as device uptime in seconds. `rpm` is the average fan speed, or null where there was no tach reading.
- `GET /api/settings` / `POST /api/settings`: JSON. Partial updates are fine, for example `{"mode":"off"}` or `{"setpoint":19.5}`.
- `POST /api/ping`: send a monitoring ping now (400 if no URL is saved).
- `POST /api/test`: `{"enable":true}` starts or renews test mode, `{"enable":false}` ends it, and `{}` renews it (409 if it isn't active). `"duty":0..100` and `"on":true/false` set the manual output. Replies like `/api/status`.

## Hardware test firmware

`hwtest/` is a separate, minimal firmware for checking the wiring on a breadboard: it shows the DS18B20 reading and lets you switch a 4-pin fan on and off, set its PWM duty (25 kHz) and see its tach speed. It has no regulation and no schedule.

```sh
cp hwtest/include/hwtest_config.example.h hwtest/include/hwtest_config.h   # WiFi, DHCP/static IP, pins, polarities
(cd hwtest && pio run -t upload && pio device monitor)
```

Then open `http://fanboy-test.local` or the IP shown on the serial monitor. *Pulses per revolution* (default 2) and *Invert PWM output* (for an inverting driver stage such as an open-collector transistor) are set in the UI and kept across reboots. The config file also has notes on which ESP32-C6-Zero pins to use.

## Tests

The control logic (schedule, PI, fader, controller state machine and failure handling, kickstart, tach RPM, fan-failure detection, LED colours, ping scheduling, settings validation) is plain C++ in `lib/fancore` and is tested on the host:

```sh
pio test -e native
```
