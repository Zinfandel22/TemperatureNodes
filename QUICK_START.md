# Quick Start Guide

## Prerequisites

1. **Hardware**:
   - Seeed Studio XIAO ESP32-S3 (one hub + up to four nodes)
   - Optional Orbs controller: ESP32 (`esp32doit-devkit-v1` target) with five displays
   - SHT40 temperature/humidity sensors
   - 3.7V LiPo batteries for nodes (optional, can use USB for testing)
   - Resistors and capacitors per [hardware section](README.md#hardware)

2. **Software**:
   - [PlatformIO](https://platformio.org/install) installed
   - [Blynk account](https://blynk.cloud/dashboard/register)

3. **Network**:
   - 2.4 GHz Wi-Fi (5 GHz not supported by ESP32)

## Setup Steps

### 1. Configure Blynk Hub Template

1. Sign in to [Blynk.Console](https://blynk.cloud/dashboard/login)
2. Create a new device template for the **Hub** with these datastreams:
   - V0–V3: Node 1–4 temperatures (double)
   - V4–V7: Node 1–4 humidity (double)
   - V8–V9: Hub local temp/humidity (double)
   - V10–V13: Node 1–4 contact time (string)
   - V14: Hub local sensor contact time (string)
   - V15: Hub and node firmware versions (string)
   - V20–V23: Node 1–4 battery voltage (double)
   - V30–V33: Node 1–4 battery percentage (integer)
   - V40: Reset pairing (integer)
   - V41: Start pairing (integer, 0–1)
   - V100: Demo mode toggle (integer, 0–1)

   Set the minimum to `-999` on V0–V3 and V8 to allow negative temperatures (max 150), `0` on V4–V7 and V9 (max 100), `-999` on V20–V23 (max 5) and V30–V33 (max 100). Unavailable or failed temperature and humidity readings publish `0`; unavailable battery values publish `-999`. Use min 0, max 1 for V40, V41 and V100.

3. Copy the **template ID** and **template name** from the console

### 2. Configure Hub Firmware

1. Open `src/hub/BlynkSettings.h` in this project
2. Update `BLYNK_TEMPLATE_ID` and `BLYNK_TEMPLATE_NAME` with your template values
3. Do not add a Blynk auth token or Wi-Fi credentials to the firmware or commit them to version control. The template ID and name are not the hub's device auth token.

### 3. Build and Flash Hub

```sh
# Build the firmware
pio run -e firmware

# Flash the hub first (connected via USB, D3 jumper connected to GND)
pio run -e firmware -t upload

# Flash to each node (D3 jumper open, D1/D2 set for unique node ID)
pio run -e firmware -t upload
```

The updated hub accepts reports from older nodes, but older nodes show `Unknown`
for their version. Older hub firmware cannot accept the updated node report
format, so update the hub before flashing nodes.

### 4. Configure Hub Hardware

Connect jumpers and components per the [hardware table](README.md#pin-assignments):
- **D3 to GND**: Selects hub mode
- **D1 & D2**: Node ID bits (only needed for nodes)
- **A0 battery divider**: Two 220 kΩ resistors for voltage measurement
- **D4 & D5**: SHT40 I2C (optional local sensor)

Restart the board after changing jumpers.

### 5. Provision Hub to Blynk

1. Launch the Blynk IoT mobile app
2. Go to **Add new device** → **Find devices nearby**
3. Enable Bluetooth and select your hub
4. Follow the in-app wizard to connect to Wi-Fi
5. The app provisions the hub's device auth token automatically. Keep it private.

Nodes use the same firmware but do not provision with Blynk and do not need their own auth token or the hub's token. They pair with the hub over unauthenticated ESP-NOW and save its MAC address and channel. A board previously used as a hub may still retain its old Blynk configuration when switched to node mode.

### 6. Test Serial Connection

Connect the hub via USB and open the serial monitor at **115200 baud**:

```
Expected output:
[Hub] Starting
[Hub] Switch config: D3=GND (hub); D1 and D2 unused
[Hub] D0: short click opens pairing; hold over 10 seconds and release before 20 to reset Blynk
[Hub] Wi-Fi connecting...
[Hub] Wi-Fi connected and IP address acquired
[Hub] Blynk RUNNING
[Hub] Node 1 report: 72.50 F, 45.20 %RH
[Blynk] Batch: 25 datastreams with shared timestamp
```

At each node boot, serial output shows its node ID, D1/D2 jumper configuration,
and D0 pairing-reset function. A paired node reports its saved hub channel;
an unpaired node reports that the channel is not yet known, then prints the
channel if pairing succeeds. The hub prints its current Wi-Fi channel when it
connects. The saved node channel must match the hub's current channel. After
three consecutive failed wake cycles, the next wake scans for the saved hub and
updates its channel if found. This takes up to 30 seconds, needs current
firmware on both devices, and does not require opening a pairing window.

### 7. Set Up Pairing Windows for Nodes

**First-time pairing**:
1. Send `1` to V41 (or click D0 button on hub) to open pairing window
2. Power or restart each unpaired node within 1 minute
3. Node LED indicates pairing progress (varies by node firmware)
4. Node scans for hub, discovers MAC address and Wi-Fi channel
5. If unsuccessful, restart node and try again

**Pairing takes ~30 seconds per node**; each node wakes periodically to report or receive commands.

To re-pair a node, connect its D0 to GND when it wakes or restarts. It clears
the saved pairing immediately and scans; no timed hold is needed. D0 does not
wake the node, so open the hub pairing window when the node is about to wake
or restart the node while the window is open. Remove the D0 connection after
the reset and before the next wake. D0 also measures battery voltage, so the
reading can be incorrect while it is grounded. On the hub, the Blynk reset
still requires holding D0 for more than 10 seconds and releasing before 20.

### 8. Verify Data Flow

In the Blynk app dashboard:
- ✅ All V0–V9 show temperature and humidity values
- ✅ V10–V13 show `ONLINE` and a recent contact time; V14 shows the hub's local reading time
- ✅ V15 shows `Hub: 1.0.2 | N1: 1.0.2 | N2: Unknown | N3: Unknown | N4: Unknown` (example)
- ✅ V20–V23 show battery voltages (3.0–4.2 V)
- ✅ V30–V33 show battery percentages (0–100%)

V15 shows the last version received from each node, including offline nodes.
`Unknown` means no version was available, not necessarily that the node is
offline. The hub restores saved versions after restarting when its last-reading
storage is available. Update `BLYNK_FIRMWARE_VERSION` for each firmware release.

### 9. Test Demo Mode (Optional)

Send `1` to V100 to enable demo mode (simulated readings). Send `0` to restore real measurements.

## Orbs Display Setup (Optional)

If you have [Temperature Orbs](https://github.com/Zinfandel22/TemperatureOrbs) display devices, connect them to display hub data:

### 1. Create Orbs Blynk Template

1. In Blynk Console, configure these datastreams for the **Orbs** device:
   - V0–V9: Temperatures and humidity (double) – Mirror hub data
   - V10–V14: Contact times (string) – Mirror hub data
   - V15: Orbs firmware version (string)
   - V20–V23: Battery voltages (double) – Mirror hub data
   - V30–V33: Battery percentages (integer) – Mirror hub data
   - **V101**: Hub AUTH Token (string, 32 characters)

   Use the same numeric ranges as the hub, including `-999` for unavailable battery values. V14 and V20–V23 are mirrored but not shown on the displays.

2. Copy the **Orbs template ID** and **template name**

### 2. Configure Orbs Firmware

1. Update Orbs firmware with its own template ID and name
2. Build and flash to the Orbs ESP32 controller
3. Use Blynk app to provision each Orbs device

### 3. Enter Hub's AUTH Token into Orbs

This optional step applies to Orbs displays, not sensor nodes. The hub's device token is a secret, not a read-only token; only provide it to a trusted Orbs device and keep it out of logs and shared screenshots.

1. Get Hub's AUTH token:
   - Sign in to Blynk Console
   - Find your Temperature Nodes Hub device
   - Device info → Copy **Auth Token**

2. Enter token into each Orbs device:
   - Open Blynk app → Orbs device
   - Open the dashboard input configured for V101 "Hub AUTH Token"
   - Paste the Hub's token
   - Save/Confirm

3. Verify connection:
   - Each Orbs poll requests saved hub readings and Blynk's hub connection status; the next poll starts 10 seconds after the cycle completes
   - The first display shows `Hub: Online` for a connected response and `Hub: Offline` for a disconnected response
   - All 5 displays update with hub values

### 4. Display Updates

The Orbs will now:
- Fetch all hub sensor data via Blynk External API
- Display temperatures, humidity, battery, and contact times
- Mirror changed valid readings to the Orbs device's Blynk datastreams
- Show Blynk's hub connection status on the first display: a connected response shows `Online`, and a disconnected response shows `Offline` immediately. Failed status checks retain the current status for the first two failures, show `Stale` from the third, and return to `Unknown` after the twelfth consecutive failure. A valid response resets the failure count. Missing Wi-Fi or unsynchronized time pauses polling without changing the status.
- Continue displaying saved cloud readings when available; those readings may be old even when the hub is online

**To switch Orbs to a different hub**:
- Just update V101 with the new Hub's token
- No firmware reflash needed—a valid changed token triggers a poll

## Troubleshooting

| Problem | Cause | Solution |
|---------|-------|----------|
| Hub not provisioning | Bluetooth off or wrong device selected | Restart app, enable Bluetooth, re-scan |
| Hub not finding Wi-Fi | Wrong network, 5 GHz only | Confirm 2.4 GHz network is available |
| Nodes not pairing | Pairing window closed or hub offline | Open V41 and restart node within 2 min |
| No sensor readings | SHT40 I2C issue | Check D4/D5 wiring and power (3V3) |
| Battery stuck at -999 | Divider misconfigured | Verify 220 kΩ resistors and A0 connection |
| Serial spam with V writes | Old firmware | Rebuild and re-upload latest binary |
| Orbs show "Hub: Offline" | Blynk reported the hub disconnected; Blynk may take time to detect a disconnection | Check hub power, Wi-Fi and Blynk connection |
| Orbs show "Hub: Stale" | Three or more consecutive Hub status checks failed | Check the Hub token, Orbs network, clock synchronization and server region; inspect Orbs serial output |
| Orbs show "Hub: Unknown" | No status is known yet, the Hub token changed or became invalid, or twelve consecutive status checks failed | Check the Hub token and Orbs serial output; restore Wi-Fi and clock synchronization if polling is paused |
| Orbs don't update | Hub not publishing data | Check hub serial log for batch messages |

## Next Steps

- **System architecture & data flow**: See [SYSTEM_ARCHITECTURE.md](SYSTEM_ARCHITECTURE.md)
- **Integrating with Temperature Orbs display**: Visit [Temperature Orbs](https://github.com/Zinfandel22/TemperatureOrbs) project
- **Hardware schematics & pin details**: See [README.md hardware section](README.md#hardware)

