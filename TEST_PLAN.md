# Test Plan: Temperature Nodes & Orbs System

## Quick Navigation

📌 **[Test Overview](#overview)** | 🏗️ **[Hub Tests](#part-1-hub-setup--configuration-tests)** | 📡 **[Node Tests](#part-2-node-pairing--operation-tests)** | 🌐 **[Blynk Tests](#part-3-blynk-publishing--batch-tests)** | 📺 **[Orbs Tests](#part-4-orbs-display-tests)** | ⚠️ **[Error Cases](#part-5-error--edge-cases)** | 🔒 **[Security](#part-6-configuration--security-tests)** | ✅ **[Checklist](#checklist-summary)**

---

## Overview

This test plan validates all device behaviors, configurations, data flows, and error conditions for the Temperature Nodes hub, four remote nodes, and Temperature Orbs display system.

**Test Environment**:
- 1 Hub ESP32-S3 with local SHT40 sensor
- 4 Node ESP32-S3 devices with SHT40 sensors (or simulated)
- 1 Orbs ESP32 controller with five displays (optional)
- Blynk account with hub and orbs templates
- 2.4 GHz Wi-Fi network
- Serial monitor (115200 baud) on each device
- Blynk Console and mobile app

**Total Test Cases**: 35  
**Critical Tests**: 7 (marked ⭐)  
**Expected Duration**: 2-4 hours for full validation

---

## Part 1: Hub Setup & Configuration Tests

### HUB-1: Template Configuration Validation

**Objective**: Verify Blynk template has all required datastreams

**Prerequisites**:
- Blynk account created
- Blynk Console accessible

**Steps**:
1. Sign in to Blynk Console
2. Create new template: "Temperature Hub"
3. Add all datastreams per QUICK_START.md section 1
4. Copy template ID and name

**Expected Results**:
- ✅ Template created successfully
- ✅ All 27 datastreams present (V0-V3, V4-V7, V8-V9, V10-V15, V20-V23, V30-V33, V40-V41, V100)
- Verify V15 shows the hub version and each node's last-reported version. An older node must continue reporting sensor readings while its version shows `Unknown`; update the hub before nodes. Restart the hub and confirm saved versions are restored, then check that a changed node version updates V15 and a Blynk reconnect republishes it.
- ✅ Min/max ranges per README (battery datastreams accept -999; temperature ranges allow negative values)
- ✅ Correct data types: double, integer, string
- ✅ Template ID and name copied correctly

**Pass/Fail**: PASS if all datastreams listed correctly

---

### HUB-2: Firmware Configuration & Build

**Objective**: Verify firmware compiles and deploys to hub

**Prerequisites**:
- PlatformIO installed
- Repository cloned
- Template ID and name from HUB-1

**Steps**:
1. Open `src/hub/BlynkSettings.h`
2. Update `BLYNK_TEMPLATE_ID` and `BLYNK_TEMPLATE_NAME`
3. Run: `pio run -e firmware`
4. Connect hub ESP32 via USB (D3 jumper to GND)
5. Run: `pio run -e firmware -t upload`
6. Open serial monitor (115200 baud)

**Expected Results**:
- ✅ Compilation succeeds (0 errors, 0 warnings)
- ✅ Binary size < 50% flash (file shows ~1.4 MB / 3.8 MB)
- ✅ Upload succeeds
- ✅ Serial output shows: `[Hub] Starting`

**Pass/Fail**: PASS if binary uploads and shows hub startup message

---

### HUB-3: BLE Provisioning (Blynk Edgent)

**Objective**: Verify hub can be provisioned via Blynk app

**Prerequisites**:
- Hub running latest firmware
- Blynk IoT app installed
- Bluetooth enabled on phone
- 2.4 GHz Wi-Fi available (DHCP enabled)

**Steps**:
1. Open Blynk app → Add device → Find devices nearby
2. Enable Bluetooth on phone
3. Select temperature hub from list
4. Follow in-app wizard to enter Wi-Fi SSID and password
5. Complete provisioning
6. Watch serial monitor during process

**Expected Results**:
- ✅ App scans and finds hub via BLE
- ✅ App successfully enters Wi-Fi credentials
- ✅ Hub associates to Wi-Fi
- ✅ Serial shows: `[Hub] Wi-Fi connected and IP address acquired`
- ✅ Serial shows: `[Hub] RUNNING`
- ✅ App shows device "online"

**Pass/Fail**: PASS if hub connects to Wi-Fi and shows RUNNING

---

### HUB-4: Local SHT40 Sensor Reading

**Objective**: Verify hub's local SHT40 sensor initializes and reads

**Prerequisites**:
- Hub provisioned and running
- SHT40 wired to D4 (SDA) and D5 (SCL), 3V3 power
- 100 nF capacitor on SDA
- Blynk connection active

**Steps**:
1. Watch serial output for sensor initialization
2. Wait 30-60 seconds for hub update cycle
3. Check serial for temperature/humidity readings
4. Check Blynk app: V8 (temp), V9 (humidity) should have values

**Expected Results**:
- ✅ Serial shows: `[Hub] SHT40 initialized`
- ✅ Periodic logs show: `[Hub] Hub local: XX.XX F, YY.YY %RH`
- ✅ Blynk V8/V9 show values (not -999)
- ✅ Values are reasonable (50-85°F, 20-70%RH for typical environment)

**Pass/Fail**: PASS if sensor reads and publishes to Blynk

---

## Part 2: Node Pairing & Operation Tests

### NODE-1: Node Firmware Flash & Role Selection

**Objective**: Verify node firmware deploys and node role is selected

**Prerequisites**:
- Firmware built successfully (HUB-2)
- Node 1 ESP32 connected via USB

**Steps**:
1. Connect Node 1 ESP32 (D3 open, D1 open, D2 open = ID 1)
2. Run: `pio run -e firmware -t upload`
3. Open serial monitor (115200 baud) on node
4. Watch startup messages

**Expected Results**:
- ✅ Upload succeeds
- ✅ Serial shows: `[Node 1] Starting`
- ✅ Serial shows: `[Node] Reading sensors...`
- ✅ No "Connected to GND" or hub mode messages

**Pass/Fail**: PASS if node identifies as node and reads sensors

---

### NODE-2: Node Sensor Reading (SHT40 & Battery)

**Objective**: Verify node reads SHT40 and battery voltage

**Prerequisites**:
- Node 1 running
- SHT40 wired to D4 (SDA) and D5 (SCL), 3V3 power
- Battery voltage divider wired to A0 (optional for initial test)

**Steps**:
1. Watch serial output on node
2. Look for temperature, humidity, battery values
3. If divider present, verify battery percentage (0-100%)
4. If no divider, should show -999 for battery

**Expected Results**:
- ✅ Serial shows: `[Node 1] Temp: XX.XX F, Humidity: YY.YY %RH`
- ✅ Serial shows: `[Node 1] Battery: Z.ZZ V, PP%` (if divider present)
- ✅ Serial shows: `[Node 1] Battery: -1.00 V, -999%` (if no divider)
- ✅ No sensor errors (no "failed to initialize")

**Pass/Fail**: PASS if sensor values read without errors

---

### NODE-3: Node Deep Sleep Cycle

**Objective**: Verify node sleeps for ~10 minutes and wakes correctly

**Prerequisites**:
- Node 1 running with serial connected

**Steps**:
1. Watch serial output
2. After sensor read, look for sleep message
3. Note timestamp when sleep begins
4. Wait 30 seconds, check if node is still sleeping (no output)
5. Confirm D0 does not wake the sleeping node, then wait for its timer wake

**Expected Results**:
- ✅ Serial shows: `[Node 1] Sleeping for 10 minutes`
- ✅ No serial output for ~30 seconds (sleeping)
- ✅ The node wakes on its timer; D0 does not wake it
- ✅ No unexpected resets during sleep

**Pass/Fail**: PASS if node sleeps and wakes as expected

---

### NODE-3A: Node D0 Pairing Reset

With a paired node, ground D0 before a wake or restart and open the hub's
pairing window. Confirm the node immediately clears the saved pairing and
starts discovery without waiting for D0 to be released. Remove the D0 ground
before the next wake, confirm pairing succeeds, and verify a normal battery
reading on the following wake. Repeat with D0 open and confirm the saved
pairing remains. Verify the hub still requires a hold over 10 seconds and
release before 20 seconds to reset Blynk.

---

### NODE-4: Hub Pairing Window & Node Discovery

**Objective**: Verify node discovers hub during pairing window

**Prerequisites**:
- Hub running and connected to Blynk
- Node 1 flashed and ready
- Serial connected to both devices

**Steps**:
1. On hub serial, send command or click V41 button to open pairing window
2. Watch hub serial: should show `[Hub] Waiting for node pairing`
3. Power-on or restart Node 1 within 1 minute
4. Watch Node 1 serial for discovery messages
5. Watch hub serial for pairing acknowledgment

**Expected Results**:
- ✅ Hub serial shows: `[Hub] Pairing window open (120 seconds)`
- ✅ Node serial shows: `[Node 1] Scanning for hub...`
- ✅ Node finds hub MAC and channel: `[Node 1] Found hub: MAC XX:XX:XX:XX:XX:XX, Ch N`
- ✅ Node shows: `[Node 1] Hub pairing successful`
- ✅ Hub shows: `[Hub] Node 1 paired`
- ✅ Pairing closes after 1 minute (if node found before)

**Pass/Fail**: PASS if node discovers and pairs with hub

---

### NODE-5: ESP-NOW Packet Delivery

**Objective**: Verify node sends data to hub via ESP-NOW

**Prerequisites**:
- Node 1 paired
- Hub running and Blynk connected

**Steps**:
1. Node goes through read/sleep cycle
2. When node wakes, watch serial on both devices
3. Node should send ESP-NOW packet to hub
4. Hub should log receipt

**Expected Results**:
- ✅ Node serial shows: `[Node 1] Sending ESP-NOW to hub...`
- ✅ Node shows: `[Node 1] ESP-NOW sent (ACK received)`
- ✅ Hub serial shows: `[Hub] ESP-NOW from Node 1: XX.XX F, YY.YY %RH`
- ✅ Blynk V0 (Node 1 temp), V4 (humidity), V20 (battery) updated

**Pass/Fail**: PASS if data reaches hub and publishes to Blynk

---

### NODE-6: Automatic Channel Recovery

**Prerequisites**:
- Hub and node use firmware supporting channel recovery and are paired
- A test network permits changing the hub's 2.4 GHz channel

**Steps and expected results**:
1. Change the hub's channel without resetting node pairing. Leave the pairing window closed.
2. Observe three failed node report wakes; on the following wake, the node scans for its saved hub.
3. Confirm the node saves the new channel, sends a reading, and continues reporting after the next wake.
4. With the saved hub unavailable, verify a scan does not replace the saved pairing; delivery attempts continue and a later scan can recover.
5. With a different hub available, verify its response does not change the saved hub. A failed storage write must not be reported as a successful channel change.

**Pass/Fail**: PASS if the original hub is recovered without re-pairing and failures preserve the old pairing.

---

## Part 3: Blynk Publishing & Batch Tests

### HUB-5: Batch Publishing Validation

**Objective**: Verify hub groups writes made in the same pass

**Prerequisites**:
- Hub running with ≥1 node reporting data
- Blynk connection active

**Steps**:
1. Watch hub serial for batch messages
2. Count datastreams per batch
3. Check timing of batch messages (one per node report, ~10 minutes per node; hub sensor every 30 minutes)
4. In Blynk app, check the reporting node's values updated

**Expected Results**:
- ✅ Serial shows: `[Blynk] Batch: NN datastreams with shared timestamp` when a node reports, not every minute
- ✅ V10–V14 are written only when their text changes (no batch every 60 s while nothing changes)
- ✅ Datastream count is about 5 per node report, more after a reconnect or restore
- ✅ No spam of individual `[Blynk] V...` messages (old behavior)
- ✅ Writes in a group have a shared timestamp; other readings may be older

**Pass/Fail**: PASS if each nonempty group logs its changed datastreams

---

### HUB-6: Demo Mode Toggle

**Objective**: Verify demo mode generates simulated data

**Prerequisites**:
- Hub running and Blynk connected

**Steps**:
1. In Blynk app, send `1` to V100 (Demo mode)
2. Watch serial output
3. Check Blynk app for data updates
4. Wait 10 seconds
5. Send `0` to V100 to disable demo

**Expected Results**:
- ✅ Serial shows: `[Hub] Demo mode: ON`
- ✅ Temperatures show 65-80°F range (simulated)
- ✅ Humidity shows 35-65%RH range (simulated)
- ✅ Battery shows 3.8V, 75% (simulated)
- ✅ Updates every ~30 seconds
- ✅ Blynk app shows updated values
- ✅ Serial shows: `[Hub] Demo mode: OFF` when disabled
- ✅ Real data resumes when disabled

**Pass/Fail**: PASS if demo generates realistic simulated data

---

### HUB-7: Low Battery Event

**Objective**: Verify hub detects and reports low battery

**Prerequisites**:
- Hub running with Blynk connected
- Node 1 reporting data
- Blynk template has low_battery event

**Steps**:
1. Create low_battery event in Blynk Console (code: `low_battery`)
2. Watch for node with battery between 3.0-3.4V
3. If not naturally occurring, simulate by modifying code temporarily (testing only)
4. Check serial for event log
5. Check Blynk Console event log

**Expected Results**:
- ✅ Serial shows: `[Blynk] Event low_battery = Node N low: X.XXV`
- ✅ Blynk Console shows event triggered
- ✅ Event appears only once per transition (not spammed)
- ✅ Clears when battery recovers above 3.4V

**Pass/Fail**: PASS if low battery event triggers and logs correctly

---

### HUB-8: Node Offline Detection

**Objective**: Verify hub detects when node hasn't reported for 30 minutes

**Prerequisites**:
- Hub running
- Node 1 pairing established but not reporting (simulate by moving out of range)

**Steps**:
1. Establish pairing, then move node out of ESP-NOW range
2. Wait at least 30 minutes without a node report, allowing up to a minute for the status check
3. Watch hub serial for offline detection
4. Check Blynk app V10 (Node 1 contact time)

**Expected Results**:
- ✅ After 30 minutes without a report, the hub marks the node stale
- ✅ Serial shows: `[Blynk] Event node_offline = Node 1 offline`
- ✅ Blynk V10 shows: `STALE HH:MM AM/PM` (last contact time)
- ✅ Event triggered only once per transition
- ✅ A recent report or a report after recovery shows `ONLINE HH:MM AM/PM`
- ✅ An unseen node shows `--:--`; a report before clock synchronization shows `ONLINE --:--`

**Pass/Fail**: PASS if offline detection and event fire correctly

---

## Part 4: Orbs Display Tests

### ORBS-1: Template Configuration

**Objective**: Verify Orbs Blynk template created with correct pins

**Prerequisites**:
- Blynk Console accessible
- Hub template already created

**Steps**:
1. Create new template: "Temperature Orbs"
2. Add datastreams:
   - V0-V9: Temperatures and humidity (double)
   - V10-V14: Contact times (string)
   - V15: Orbs firmware version (string)
   - V20-V23: Battery voltage (double)
   - V30-V33: Battery % (integer)
   - V101: Hub token (string)
3. Copy template ID and name

**Expected Results**:
- ✅ Template created successfully
- ✅ All 25 datastreams present
- ✅ V101 "Hub Token" configured as string for a 32-character token
- ✅ Template ID/name copied

**Pass/Fail**: PASS if all pins configured correctly

---

### ORBS-2: Orbs Firmware Build & Flash

**Objective**: Verify Orbs firmware compiles and deploys

**Prerequisites**:
- Temperature Orbs repository cloned
- Template ID and name from ORBS-1
- Orbs ESP32 connected via USB

**Steps**:
1. Open Orbs firmware config (BlynkSettings.h or equivalent)
2. Update template ID and name
3. Build: `pio run -e firmware`
4. Flash: `pio run -e firmware -t upload`
5. Open serial monitor

**Expected Results**:
- ✅ Compilation succeeds (0 errors)
- ✅ Binary size reasonable (<50% flash)
- ✅ Upload completes
- ✅ Serial shows Orbs startup message

**Pass/Fail**: PASS if firmware builds and deploys

---

### ORBS-3: Orbs BLE Provisioning

**Objective**: Verify Orbs can be provisioned via Blynk app

**Prerequisites**:
- Orbs running firmware
- Blynk app installed
- Bluetooth enabled
- Wi-Fi available

**Steps**:
1. Open Blynk app → Add device → Find devices nearby
2. Enable Bluetooth
3. Select Orbs device
4. Follow provisioning wizard
5. Enter Wi-Fi credentials

**Expected Results**:
- ✅ Orbs appears in BLE scan
- ✅ App successfully enters credentials
- ✅ Orbs connects to Wi-Fi
- ✅ Serial shows: `[Orbs] Wi-Fi connected and IP acquired`
- ✅ Orbs device appears online in app

**Pass/Fail**: PASS if Orbs provisions and connects

---

### ORBS-4: Hub Token Entry (V101)

**Objective**: Verify Orbs can receive Hub's AUTH token via V101

**Prerequisites**:
- Orbs provisioned and running
- Hub created in Blynk Console
- Hub's AUTH token copied

**Steps**:
1. In Blynk app, open the Orbs device dashboard
2. Find the input configured for V101 "Hub AUTH Token"
3. Paste Hub's AUTH token
4. Save/Confirm
5. Watch Orbs serial for token reception

**Expected Results**:
- ✅ Blynk app accepts the 32-character Hub token
- ✅ Orbs firmware reads V101
- ✅ Token configuration succeeds without exposing the token in shared serial logs
- ✅ Token stored in memory for use

**Pass/Fail**: PASS if V101 successfully transmits token to Orbs

---

### ORBS-5: Hub Data Fetching via External API

**Objective**: Verify Orbs fetches hub data using External API token

**Prerequisites**:
- Orbs provisioned with V101 populated
- Hub running and publishing data to Blynk
- Both devices have internet access; they need not share a Wi-Fi network

**Steps**:
1. Watch Orbs serial output
2. Wait for a poll after Wi-Fi and clock synchronization
3. Check the first display's Hub status and receipt time
4. Verify displayed readings and mirrored values

**Expected Results**:
- ✅ HTTPS request to the configured Blynk host succeeds
- ✅ Readings update time reflects the latest successful data response, even if it is incomplete
- ✅ Hub status reflects the separate connection-status response; it is not inferred from readings success
- ✅ Display values update from the valid Hub datastreams received (V0-V9)
- ✅ Changed valid values are mirrored to the Orbs device

**Pass/Fail**: PASS if usable External API readings update the displays and the separate Hub status follows its connection-status response

---

### ORBS-6: Display Update Synchronization

**Objective**: Verify all five displays show the hub's corresponding values

**Prerequisites**:
- One Orbs controller provisioned with the hub token
- Hub publishing data

**Steps**:
1. Start the Orbs controller and observe its five displays
2. Compare each display with its corresponding hub values
3. Publish a new hub reading and wait for the next successful poll
4. Check the updated display and mirrored datastreams

**Expected Results**:
- ✅ The polling task waits 10 seconds after each cycle before the next
- ✅ Displays show their corresponding hub values after a successful poll
- ✅ The first display's `Updated` time is the Orbs receipt time, not the measurement time
- ✅ A partial response is marked incomplete; old values may remain visible

**Pass/Fail**: PASS if displayed and mirrored values match the usable fetched readings

---

### ORBS-7: Hub Connection Status

**Objective**: Verify the display's hub status follows Blynk's connection-status responses

**Prerequisites**:
- Orbs has a valid hub token and has completed a successful poll
- Hub and Orbs Wi-Fi can be interrupted independently

**Steps and expected results**:
1. Confirm the first display shows `Hub: Online`.
2. Disconnect the Hub while Orbs retains internet access. Allow Blynk time to detect the disconnection; when the status endpoint returns `false`, the display changes to `Hub: Offline` immediately. Saved readings may still be displayed.
3. Restore the Hub connection and confirm a `true` response returns the display to `Hub: Online`.
4. With Orbs Wi-Fi disconnected, confirm polling pauses and the last Hub status remains unchanged. Restore Wi-Fi and clock synchronization; subsequent valid responses should update the status.
5. If testing status-request failures, keep Wi-Fi and time available while making the status endpoint unavailable: the first two consecutive failures retain the previous status, the third shows `Hub: Stale`, and the twelfth shows `Hub: Unknown`. A valid `true` or `false` response resets the failure count. When Hub status is Stale or Offline, known node statuses show Stale and their ages continue increasing; unknown nodes remain Unknown.

**Pass/Fail**: PASS if displayed transitions match the connection-status responses.

---

## Part 5: Error & Edge Cases

### ERR-1: Hub Wi-Fi Disconnect

**Objective**: Verify hub handles Wi-Fi disconnection gracefully

**Prerequisites**:
- Hub running and connected to Blynk

**Steps**:
1. Disconnect Wi-Fi (turn off router or move hub out of range)
2. Watch hub serial for disconnect messages
3. Wait 30 seconds
4. Restore Wi-Fi

**Expected Results**:
- ✅ Serial shows: `[Hub] Wi-Fi disconnected`
- ✅ Hub doesn't crash or hang
- ✅ Hub attempts reconnection
- ✅ Serial shows: `[Hub] Wi-Fi connected...` when restored
- ✅ Data resumes publishing

**Pass/Fail**: PASS if hub recovers gracefully

---

### ERR-2: Orbs Hub Token Missing

**Objective**: Verify Orbs behaves correctly if V101 not configured

**Prerequisites**:
- Orbs provisioned but V101 empty

**Steps**:
1. Watch Orbs serial
2. Try to fetch hub data

**Expected Results**:
- ✅ Display prompts `Set Hub token`; no Hub poll is attempted without a valid token
- ✅ Orbs doesn't crash
- ✅ Displays show placeholder or old data
- ✅ Polling resumes when a valid token is entered

**Pass/Fail**: PASS if Orbs handles gracefully

---

### ERR-3: Invalid Hub Token

**Objective**: Verify Orbs detects invalid token

**Prerequisites**:
- Orbs provisioned

**Steps**:
1. Enter a syntactically valid but incorrect 32-character token in V101
2. Wait for fetch attempt
3. Watch Orbs serial

**Expected Results**:
- ✅ HTTPS request fails or returns a non-200 status
- ✅ Serial reports the Hub request failure
- ✅ Orbs doesn't crash
- ✅ Displays show "data unavailable" or last cached values

**Pass/Fail**: PASS if Orbs handles authentication error

---

### ERR-4: Hub SHT40 Sensor Failure

**Objective**: Verify hub handles sensor read failure

**Prerequisites**:
- Hub running
- SHT40 wired (or disconnect wire to simulate failure)

**Steps**:
1. If sensor present, disconnect I2C wire temporarily
2. Wait for hub update cycle
3. Check serial and Blynk V8/V9

**Expected Results**:
- ✅ Serial shows: `[Hub] SHT40 read failed`
- ✅ Blynk V8/V9 show `0` for failed values; a failed node reports `0` for its affected temperature or humidity datastream
- ✅ Batch still publishes
- ✅ Other datastreams unaffected

**Pass/Fail**: PASS if sensor failure doesn't crash hub

---

### ERR-5: Multiple Nodes Pairing Simultaneously

**Objective**: Verify hub can pair multiple nodes in one window

**Prerequisites**:
- Hub with open pairing window
- 2-4 nodes ready to pair

**Steps**:
1. Open hub pairing window (V41)
2. Power on Node 1, wait 5 seconds
3. Power on Node 2, wait 5 seconds
4. Power on Node 3, wait 5 seconds
5. Watch hub and node serials

**Expected Results**:
- ✅ Each node discovers hub independently
- ✅ Each shows successful pairing
- ✅ Hub acknowledges each pairing
- ✅ All nodes eventually report data
- ✅ No conflicts or errors

**Pass/Fail**: PASS if multiple nodes pair in sequence

---

## Part 6: Configuration & Security Tests

### CONFIG-1: Template Mismatch Detection

**Objective**: Verify firmware detects template mismatch

**Prerequisites**:
- Hub running with correct template

**Steps**:
1. Change `BLYNK_TEMPLATE_ID` to random value
2. Recompile and flash
3. Watch serial

**Expected Results**:
- ✅ Blynk connection fails or shows template mismatch
- ✅ Serial shows connection error
- ✅ App shows device "offline" or "needs update"
- ✅ Error is recoverable (fix template ID, reflash)

**Pass/Fail**: PASS if template mismatch detected

---

### CONFIG-2: AUTH Token Security

**Objective**: Verify the hub token is not hardcoded in project source or the distributed firmware image

**Prerequisites**:
- Hub firmware built

**Steps**:
1. Extract binary: `pio run -e firmware`
2. Use hex viewer to search for Blynk token pattern
3. Check source configuration for hardcoded credentials; do not share the token or search results

**Expected Results**:
- ✅ No device token is hardcoded in source or the distributed firmware image
- ✅ The hub receives its token during provisioning; nodes do not require one
- ✅ This check does not establish whether a provisioned device's storage is encrypted

**Pass/Fail**: PASS if the distributed firmware contains no hardcoded device token

---

### CONFIG-3: Orbs Token in Firmware

**Objective**: Verify optional Orbs access to hub data without assuming the hub token is read-only

**Prerequisites**:
- Orbs V101 populated with hub token

**Steps**:
1. Configure a trusted Orbs device with the hub's token
2. Verify it can fetch hub data
3. Check that shared logs and screenshots do not expose the token

**Expected Results**:
- ✅ Orbs successfully fetches hub data
- ✅ The hub token is treated as a secret, not assumed to be read-only
- ✅ Sensor nodes are not configured with the token

**Pass/Fail**: PASS if the trusted Orbs device fetches hub data without exposing the token

---

## Part 7: Integration & Scenario Tests

### INT-1: Complete End-to-End Flow

**Objective**: Validate entire system in normal operation

**Prerequisites**:
- Hub provisioned and running
- 1-4 nodes paired
- 1 Orbs device provisioned with hub token
- Hub and Orbs have internet access
- Blynk connected

**Steps**:
1. Node 1 wakes, reads sensor, sends to hub
2. Hub receives and publishes batch
3. Orbs fetches data via External API
4. Displays update on all 5 screens
5. Repeat for 2-3 node wake cycles (approximately 10 minutes each)

**Expected Results**:
- ✅ Node data reaches hub within ~5 seconds
- ✅ Hub publishes within ~10 seconds
- ✅ Orbs fetches and displays after the next successful polling cycle
- ✅ No data loss or corruption
- ✅ All values match (temp, humidity, battery, contact time)
- ✅ Orbs receipt time is distinguished from node measurement time

**Pass/Fail**: PASS if complete flow works end-to-end

---

### INT-2: Hub Role to Node Role Switch

**Objective**: Verify changing jumper correctly switches roles

**Prerequisites**:
- Hub firmware flashed and running

**Steps**:
1. With D3 connected to GND, hub runs (verify serial shows hub mode)
2. Connect D0 button, hold for 10-20 seconds (reset config)
3. Disconnect GND from D3 (open), restart
4. Node mode should activate

**Expected Results**:
- ✅ With D3→GND: `[Hub] Starting`
- ✅ With D3 open: `[Node 1] Starting` (with correct ID based on D1/D2)
- ✅ Switching roles works multiple times
- ✅ No cross-contamination between roles

**Pass/Fail**: PASS if role switching works reliably

---

### INT-3: Node ID Jumper Configuration

**Objective**: Verify D1/D2 correctly set Node IDs

**Prerequisites**:
- Node firmware flashed

**Steps**:
1. Set D1=Open, D2=Open → Restart → Expect Node 1
2. Set D1=GND, D2=Open → Restart → Expect Node 2
3. Set D1=Open, D2=GND → Restart → Expect Node 3
4. Set D1=GND, D2=GND → Restart → Expect Node 4

**Expected Results**:
- ✅ Node 1: `[Node 1] Starting`
- ✅ Node 2: `[Node 2] Starting`
- ✅ Node 3: `[Node 3] Starting`
- ✅ Node 4: `[Node 4] Starting`
- ✅ Each ID configurable independently

**Pass/Fail**: PASS if all 4 node IDs work correctly

---

## Part 8: Performance & Stress Tests

### PERF-1: Sustained Data Publishing

**Objective**: Verify hub can publish continuously without memory leaks

**Prerequisites**:
- Hub running with ≥2 nodes
- Monitor free heap memory

**Steps**:
1. Let hub run for 30 minutes
2. Check serial every 5 minutes for heap memory
3. Verify no crashes or hangs
4. Check if memory trends downward (leak) or stable

**Expected Results**:
- ✅ Hub publishes on each node report (~10 minutes per node), not on a fixed 30-60 second cycle
- ✅ Blynk connection remains stable
- ✅ Free heap memory stable (no progressive decrease)
- ✅ No crashes or unexpected resets
- ✅ Datastreams remain up-to-date

**Pass/Fail**: PASS if 30+ minutes stable operation

---

### PERF-2: Orbs Continuous Fetching

**Objective**: Verify Orbs can fetch data continuously

**Prerequisites**:
- Orbs running with hub token
- Monitor free heap memory

**Steps**:
1. Let Orbs run for 30 minutes
2. Check serial every 5 minutes for heap and fetch success
3. Count successful fetches vs failures
4. Verify displays update consistently

**Expected Results**:
- ✅ Polling cycles have a 10-second wait after each cycle
- ✅ >95% fetch success rate
- ✅ Free heap memory stable
- ✅ No crashes or hangs
- ✅ Display updates consistently

**Pass/Fail**: PASS if 30+ minutes stable fetching

---

## Checklist Summary

### Must Pass (Critical):
- [ ] HUB-2: Firmware builds and flashes
- [ ] HUB-3: BLE provisioning works
- [ ] HUB-5: Batch publishing with shared timestamp
- [ ] NODE-4: Node discovers and pairs with hub
- [ ] NODE-5: ESP-NOW data delivery to hub
- [ ] ORBS-5: Hub data fetch via External API
- [ ] INT-1: Complete end-to-end flow

### Should Pass (Important):
- [ ] HUB-4: Local sensor reads correctly
- [ ] NODE-2: Remote sensor reads correctly
- [ ] HUB-7: Low battery event detection
- [ ] ORBS-6: Display synchronization
- [ ] ORBS-7: Hub connection status
- [ ] CONFIG-2: Auth token security

### Nice to Pass (Enhancement):
- [ ] HUB-8: Stale detection after 30 min
- [ ] HUB-6: Demo mode generates data
- [ ] PERF-1: 30+ min stable publishing
- [ ] PERF-2: 30+ min stable fetching
- [ ] INT-3: All 4 node IDs work

---

## Test Execution Template

```
Device: [Hub/Node 1/Orbs 1]
Test ID: [HUB-1, NODE-5, etc]
Date: [YYYY-MM-DD]
Tester: [Name]

Preconditions Met: Y/N
Steps Completed: Y/N
Expected Results Met: Y/N

PASS / FAIL / SKIP

Comments:
```

---

## Sign-Off

| Phase | Tester | Date | Status |
|-------|--------|------|--------|
| Hub Setup | | | |
| Node Pairing | | | |
| Blynk Publishing | | | |
| Orbs Integration | | | |
| Full System | | | |

