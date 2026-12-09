# ESP-NOW Temperature Nodes

An environmental monitoring project using Seeed Studio XIAO ESP32-S3 boards and SHT40 temperature and humidity sensors. Up to four battery-powered nodes send measurements over ESP-NOW to a USB-powered hub, which is intended to publish them to Blynk.

> **Project status:** The hub uses official Blynk.Edgent for BLE-assisted provisioning, connection management, and OTA. Hub provisioning and Blynk connection have succeeded on one Wi-Fi network. Node pairing, sensor delivery, reset, and OTA still require hardware testing.

## Batch Data Publishing

The hub groups writes made in the same loop pass using Blynk's `beginGroup()` / `endGroup()` API. Those writes share a server-side timestamp; readings from different passes can have different ages, and a cloud fetch does not prove that the hub is currently online.

**Serial log output is significantly cleaner:**
```
[Hub] Node 1 report: 72.50 F, 45.20 %RH
[Blynk] Batch: 25 datastreams with shared timestamp
```

See [`QUICK_START.md`](QUICK_START.md) for details.

## How it works

All boards use the same firmware. A jumper sampled at boot selects the role:

| D3 (GPIO 4)      | Role |
| ---------------- | ---- |
| Connected to GND | Hub  |
| Open             | Node |

Restart the board after changing the role jumper. Node IDs are selected separately using D1 and D2.

- **Nodes** do not use Blynk or join the Wi-Fi network. They read their ID, SHT40, and battery voltage, attempt to send a measurement to the hub, then sleep for 10 minutes. The interval is measured from the start of deep sleep, not from a fixed clock schedule.
- **Hub** stays powered on, uses Blynk provisioning to join Wi-Fi, receives ESP-NOW packets asynchronously when its Wi-Fi station interface is running, and publishes the latest pending measurement for each node when connected to Blynk. It can also read a locally connected SHT40. Provisioning uses BLE, not a Wi-Fi access point.

The hub retains at most one pending packet per node; a newer packet replaces an older one. ESP-NOW packets and pairing are **unencrypted and unauthenticated**: a pairing window does not prevent impersonation or protect readings and control messages.

ESP-NOW uses the boards' Wi-Fi radios even though nodes do not connect to a Wi-Fi network. The hub and nodes must use the same radio channel; the hub's channel is determined by its Wi-Fi connection.

## Hardware

### Pin assignments

| XIAO pin | GPIO | Node                                                                   | Hub                                                  |
| -------- | ---- | ---------------------------------------------------------------------- | ---------------------------------------------------- |
| A0 / D0  | 1    | Battery voltage divider midpoint; optional pairing reset button to GND | Optional pairing / configuration reset button to GND |
| D1       | 2    | Node ID bit 0                                                          | Unused                                               |
| D2       | 3    | Node ID bit 1                                                          | Unused                                               |
| D3       | 4    | Open: select node                                                      | Connected to GND: select hub                         |
| D4       | 5    | SHT40 SDA                                                              | Optional local SHT40 SDA                             |
| D5       | 6    | SHT40 SCL                                                              | Optional local SHT40 SCL                             |
| 3V3      | -    | SHT40 power                                                            | Optional local SHT40 power                           |
| GND      | -    | Common ground                                                          | Common ground                                        |

Power the hub via USB-C. Nodes are intended to use a 3.7 V LiPo connected to the board's battery pads.

### Node ID jumpers

| Node ID | D1 (bit 0) | D2 (bit 1) |
| ------- | ---------- | ---------- |
| 1       | Open       | Open       |
| 2       | GND        | Open       |
| 3       | Open       | GND        |
| 4       | GND        | GND        |

The firmware enables pull-ups briefly to sample D1, D2, and D3, then changes the pins to inputs.

### Battery voltage measurement

For each node, connect two equal 220 kΩ resistors in series between battery positive and GND. Connect their midpoint to A0 and connect a 100 nF capacitor between A0 and GND. The firmware assumes a 2:1 divider. The divider draws approximately 9.5 µA at 4.2 V.

The reported battery percentage is a piecewise-linear interpolation of a 16-point LiPo discharge table, from 3.20 V (0%) to 4.05 V (100%), clamped to that range (for example 3.72 V is 20% and 3.80 V is 50%); it is not a calibrated state-of-charge measurement.

## Blynk account requirement

A [Blynk](https://www.blynk.io/) account is required to provision the hub and view its measurements or use the pairing controls. The nodes communicate with the hub over ESP-NOW and do not need separate Blynk accounts or devices.

The hub's Blynk device auth token (sometimes called an AUTH key) is supplied during Blynk.Edgent provisioning. Treat it as a secret: do not put it in source code, logs, or shared screenshots. The template ID and name in `BlynkSettings.h` identify the template; they are not the device auth token.

**Nodes do not have or need a Blynk auth token**, and the hub's token is not entered on or sent to them. All boards use the same firmware, but node mode does not start Blynk provisioning. Instead, a node saves the hub's MAC address and Wi-Fi channel when pairing over ESP-NOW. This pairing is not authentication and is unencrypted. A board previously provisioned as a hub may retain its old Blynk configuration when switched to node mode; selecting node mode does not erase it.

1. [Sign up for Blynk](https://blynk.cloud/dashboard/register) or sign in to [Blynk.Console](https://blynk.cloud/dashboard/login). See [Blynk's getting started guide](https://docs.blynk.io/en/getting-started) for account and app setup.
2. Create or access a device template in the console, configure the datastreams and event below, and set up dashboard widgets as needed. Copy that template's ID and name into [`src/hub/BlynkSettings.h`](src/hub/BlynkSettings.h); the values currently in this project refer to an existing template and may not be accessible from your account.
3. Install the Blynk IoT mobile app and sign in to an account with access to the template. Use the app to provision the hub as described below.

Blynk offers a free plan and paid plans; check [Blynk pricing](https://www.blynk.io/pricing) for current limits and available features.

## Blynk datastreams

Configure these virtual pins in the Blynk template:

| Source           | Temperature (°F), Double | Humidity (%RH), Double | Last contact (HH:MM AM/PM), String      | Battery voltage (V), Double | Battery level (%), Integer |
| ---------------- | ------------------------ | ---------------------- | --------------------------------------- | --------------------------- | -------------------------- |
| Node 1           | V0                       | V4                     | V10                                     | V20                         | V30                        |
| Node 2           | V1                       | V5                     | V11                                     | V21                         | V31                        |
| Node 3           | V2                       | V6                     | V12                                     | V22                         | V32                        |
| Node 4           | V3                       | V7                     | V13                                     | V23                         | V33                        |
| Hub local sensor | V8                       | V9                     | V14                                     | -                           | -                          |

Recommended template settings. The hub publishes `-999` for unavailable battery data, so battery datastreams must accept `-999`; Blynk can clamp or reject values outside the configured range. Temperature datastreams must allow negative readings.

| Pins          | Name in template        | Type    | Min  | Max | Default | Units |
| ------------- | ----------------------- | ------- | ---- | --- | ------- | ----- |
| V0–V3, V8     | Temp1–4, TempH          | Double  | -999 | 150 | 63      | °F    |
| V4–V7, V9     | Hum1–4, HumH            | Double  | 0    | 100 | 0       | %     |
| V10–V14       | SyncState1–4, SyncHubState | String | -   | -   | 00:00   | -     |
| V15           | Firmware Version        | String  | -    | -   | -       | -     |
| V20–V23       | Batt1V–Batt4V           | Double  | -999 | 5   | 0       | V     |
| V30–V33       | Batt1PCT–Batt4PCT       | Integer | -999 | 100 | 0       | %     |
| V40, V41, V100 | Reset Pairing, Init Pairing, DEMO | Integer | 0 | 1 | 0     | -     |

V15 shows hub and node firmware versions, for example `Hub: 1.0.1 | N1: 1.0.1 | N2: 1.0.0 | N3: Unknown | N4: Unknown`. The hub publishes on Blynk connection and when a reported version changes, and restores last reported versions from saved readings after restart when storage is available. An offline node's version may be old; `Unknown` means no version is available, including for legacy node firmware, not necessarily that the node is offline. Update the hub first: it accepts legacy node reports, but older hub firmware cannot process the new report format. Set `BLYNK_FIRMWARE_VERSION` in `src/hub/BlynkSettings.h` for each release, using up to 15 letters, digits, dots, hyphens or plus signs; both hub and node print it on startup. Add a V15 string datastream to the hub template.

The battery datastreams (V20–V23, V30–V33) must have a minimum of `-999` because the hub publishes `-999` for a node that has not reported.

Node contact time is the time the hub last received a sensor report, not its age. V10–V13 show `ONLINE HH:MM AM/PM` for a recent report and `STALE HH:MM AM/PM` after 30 minutes without a report (three 10-minute wake periods). The hub sends a `node_offline` event once until that node reports again; stale status is checked about once a minute while connected to Blynk, but V10–V14 are written to Blynk only when their text changes (or after a Blynk reconnect, demo-mode change, or V100 restore sync) to reduce message traffic. An unseen node shows `--:--` since the hub restarted. If a report arrived before clock synchronization, its status is `ONLINE --:--` or `STALE --:--` until a new report arrives after synchronization.

V14 shows the time of the hub's last local reading without an online/offline prefix, or `--:--` if unavailable. Times are US Pacific, including daylight saving time, and do not include a date. The hub synchronizes its clock over the internet using NTP. If an SHT40 reading fails, the internal invalid value remains `-999` for compatibility with older nodes, but the hub publishes `0` for the failed temperature or humidity. A published `0` can also be a valid reading.

Create Blynk events with the codes `node_offline` and `low_battery` for alerts. The hub emits `low_battery` when a node reports a voltage **greater than 2.50 V and less than 3.40 V**.

| Control       | Virtual pin | Type / range | Action when sent `1`                        |
| ------------- | ----------- | ------------ | ------------------------------------------- |
| Reset pairing | V40         | Integer, 0–1 | Queue a pairing reset for all four node IDs |
| Start pairing | V41         | Integer, 0–1 | Open a one-minute pairing window; the hub writes `0` back when it closes |
| Demo mode     | V100        | Integer, 0–1 | Enable simulated readings; `0` restores real monitoring |

Use a push button that sends `1` for V40 and a switch for V41. The hub writes `0` to V40 after handling a `1`, which is not confirmation that all nodes have reset. V41 stays `1` while the pairing window is open and the hub writes `0` when it closes after one minute (sending `0` closes it immediately); this does not confirm that any node paired. A pairing window requires the hub to be connected to both Wi-Fi and Blynk. For V100 use a switch that sends `1` when on and `0` when off. Configure its default as `0`; the hub requests the saved V100 value on each Blynk connection, including after a restart.

In demo mode the hub publishes independently randomized temperatures (65.0–80.0 °F) and humidity (35.0–65.0 %RH) for itself and all four nodes immediately and every 30 seconds. Node battery values are simulated as 3.8 V and 75%, and V10–V14 show `ONLINE` and a simulated contact time (`--:--` if the clock is not synchronized). These values do not reflect actual sensor, connection, or battery status. Pairing and real measurements continue, but low-battery and offline alerts are suppressed until demo mode is turned off.

When demo mode is turned off, the hub republishes the latest real readings and contact status; it checks for overdue offline alerts and reports low battery on any new node report received during the demo. The hub saves each node's latest report to flash and restores it after a restart or power loss, so it republishes the last known values marked `STALE` (with the original contact time) until the node reports again; no `node_offline` event is sent for restored values. If a node has never reported (nothing saved), the hub publishes `0` for its temperature and humidity and `-999` for its battery voltage and percentage; contact is `--:--`. Configure the battery datastreams to accept `-999`, and ensure the contact string datastreams and widgets can display `ONLINE` or `STALE` followed by the time. Real measurements may otherwise take up to 10 minutes to arrive; restart a node to make it report sooner.

## Configuration and build

PlatformIO installs Blynk 1.4.0 and the official Blynk.Edgent 0.9.0 release as declared in `platformio.ini`.

1. Install [PlatformIO](https://platformio.org/install) and open this project.
2. Set the template ID and name in [`src/hub/BlynkSettings.h`](src/hub/BlynkSettings.h) to match the Blynk Console template. Do not commit Wi-Fi credentials or auth tokens to a public repository.
3. Configure the datastreams above in the matching Blynk template.
4. Build the shared firmware:

   ```sh
   pio run -e firmware
   ```

5. Flash the same binary to the hub and each node, for example:

   ```sh
   pio run -e firmware -t upload
   ```

6. Connect the role and node ID jumpers as shown above, assigning a unique ID to each node, then restart each board. On the hub, use the Blynk IoT app's **Add new device** / **Find devices nearby** flow with Bluetooth enabled to provision Wi-Fi and the device auth token. The app must have access to the matching template.
7. Once the hub is connected, open a pairing window with V41 or a short click of the D0 button. Power up or restart each unpaired node during that window. Each node scans for up to 30 seconds, discovers the hub's MAC and channel, and saves them across deep sleep and restarts. If discovery fails, it sleeps for 10 minutes before trying again; open another window around its next wake or restart it during an open window.

### Resetting or changing the hub

Send `1` to V40 while the original hub is online. It saves a pending reset for each node ID and sends the request when that node next reports. A node clears its saved pairing upon receiving the request; missed requests are retried on later reports. Nodes then require an open pairing window to pair again. A node already asleep cannot receive a reset until it wakes, and an off node cannot receive one until powered. Serial output can help monitor progress; V40 is not a completion indicator.

To reset a node without the original hub, connect D0 to GND when the node wakes or restarts. The node immediately clears its saved hub and starts discovery; no timed hold or release is required. The button does not wake a sleeping node. Open the new hub's pairing window before discovery (it lasts 60 seconds); the node scans for up to 30 seconds, then sleeps for 10 minutes if unsuccessful. Remove the D0 connection after the reset, before the next wake, or the node will clear its pairing again. D0 shares the battery divider, so a connection still grounded during sampling can produce an incorrect battery reading. Test this on the actual hardware.

Nodes save the hub's Wi-Fi channel at pairing. After three consecutive wake cycles with failed delivery, a node scans its configured Wi-Fi country channel range on the next wake for its saved hub, without opening a pairing window. If found, it saves the new channel and sends its reading; if not, it keeps the old pairing and retries on later wakes. Scanning takes up to 30 seconds and consumes extra power. Both hub and nodes need firmware with channel recovery; the hub's channel must be in the node's scan range. Recovery matches the saved hub MAC and a fresh nonce, but ESP-NOW remains unauthenticated and a MAC address can be spoofed.

The serial monitor uses 115200 baud. A momentary button between D0 and GND opens a pairing window on a short click. To reset Blynk configuration, hold it for more than 10 seconds and release before 20 seconds; this is separate from resetting node pairing. Wi-Fi scanning or a channel mismatch can interrupt ESP-NOW reception.

### Serial diagnostics

- The hub logs every Blynk virtual-pin write as `[Blynk] V<pin> = <value>`, including real and demo readings, contact status, battery values, and control resets. Blynk events are logged too. A log records an attempted write, not confirmation of cloud delivery.
- `[Node 1] Starting` means the board selected node mode; connect D3 to GND and restart if it should be a hub. Nodes report sensor setup, discovery or stored pairing, radio-level delivery acknowledgement, and sleep. Pairing, acknowledgement, and sleep messages include the configured node number.
- On the hub, `Wi-Fi connected to access point; waiting for IP address` means association succeeded, not that an IP address has been assigned. A successful connection continues with `Wi-Fi connected and IP address acquired`, `CONNECTING CLOUD`, and `RUNNING` / `Blynk connected`.
- If the hub stays without an IP address, check that the router's 2.4 GHz network has DHCP enabled, available addresses, and no access filter blocking the hub. A disconnect reason of `202` means authentication failed; a later successful connection means a retry recovered.
- Pairing requires an active Wi-Fi and Blynk connection. `Waiting for node pairing` appears only while the one-minute window is open; activate it with V41 or a short D0 button click on the hub.
- Hub and node serial output includes SHT40 readings in °F and %RH; nodes also log battery voltage and estimated percentage, and the hub logs received node readings when publishing them. Both use `°F = °C × 1.8 + 32` (0 °C is 32 °F, and 32 °C is 89.6 °F). There is no firmware default of 32 °F or 89.6 °F: the hub publishes node temperatures only after receiving reports, and Blynk may display a previously stored or configured value before then. Compare the node, hub, and dashboard readings, check V10–V14 for contact times, and verify widget/datastream pin assignments, units, and ranges. Restart a node to sample immediately rather than waiting up to 10 minutes. If a sensor fails, check its power and I2C wiring; if the hub reads warmer than a nearby node, check sensor placement and heat from the powered board.

## Project layout

| Path                                                       | Purpose                                               |
| ---------------------------------------------------------- | ----------------------------------------------------- |
| [`platformio.ini`](platformio.ini)                         | Shared firmware build and dependencies                |
| [`src/main.cpp`](src/main.cpp)                             | Role selection, ESP-NOW, and Blynk publishing         |
| [`src/sensor_hal.cpp`](src/sensor_hal.cpp)                 | SHT40 and battery measurements                        |
| [`src/node_pairing_reset.cpp`](src/node_pairing_reset.cpp) | Node boot-time pairing reset                          |
| [`src/hub/BlynkSettings.h`](src/hub/BlynkSettings.h)       | Blynk template and firmware configuration             |
| [`src/hub/Interaction.h`](src/hub/Interaction.h)           | Edgent reset-button interaction                       |
| [`include/shared_protocol.h`](include/shared_protocol.h)   | ESP-NOW sensor and pairing/control packet definitions |

## Documentation

**Setup & Design:**
- **[QUICK_START.md](QUICK_START.md)** – Getting started guide with step-by-step setup
- **[SYSTEM_ARCHITECTURE.md](SYSTEM_ARCHITECTURE.md)** – Complete system design, data flow, and batching analysis

**Testing & Debugging:**
- **[TEST_PLAN.md](TEST_PLAN.md)** – Comprehensive test plan covering all 35 test scenarios
- **[TEST_QUICK_REFERENCE.md](TEST_QUICK_REFERENCE.md)** – Quick reference card with critical tests, common issues, and execution templates
- **[SERIAL_DEBUG_REFERENCE.md](SERIAL_DEBUG_REFERENCE.md)** – Complete serial output reference for all device states and troubleshooting
- **[NODE_BOOT_SEQUENCE.md](NODE_BOOT_SEQUENCE.md)** – Visual guide to node startup, pairing, and measurement flow with expected serial output
- **[SERIAL_OUTPUT_EXAMPLES.md](SERIAL_OUTPUT_EXAMPLES.md)** – Real-world serial output scenarios with actual terminal logs and analysis
