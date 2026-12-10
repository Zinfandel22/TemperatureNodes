# Complete System Architecture

## Overview

You have a **distributed IoT monitoring system** with three components:

```
┌─────────────────────────────────────────────────────────────┐
│                    Blynk Cloud                              │
│         (Central Data Repository & API Server)              │
└─────────────────────────────────────────────────────────────┘
              ↑ publishes          ↓ fetches
      (grouped writes)       (HTTPS requests)
              │                     │
    ┌─────────┴───────┐    ┌────────┴──────────┐
    │                 │    │                   │
┌───▼──────────────┐  │  ┌─▼──────────────────▼┐
│ Temperature Nodes│  │  │ Temperature Orbs    │
│ (Hub ESP32)      │  │  │ (Display ESP32)     │
├──────────────────┤  │  ├─────────────────────┤
│ • Local SHT40    │  │  │ • 5 Round Displays  │
│ • 4 Remote Nodes │  │  │ • LVGL UI           │
│ • Publishes data │  │  │ • Reads hub status  │
│ • ESP-NOW RX     │  │  │ • Displays data     │
└──────────────────┘  │  └─────────────────────┘
                      │
           ┌──────────┴──────────┐
           │  Mobile/Web Clients │
           │  (Blynk App)        │
           └─────────────────────┘
```

## Component Details

### Authentication and node pairing

The hub is provisioned with a Blynk device auth token and uses it to connect to Blynk. The template ID and name are not that token. Keep the token secret and out of source code and logs.

Sensor nodes use the same firmware in node mode but do not start Blynk, join the Wi-Fi network, or receive or require any Blynk auth token. They save the hub's MAC address and channel for ESP-NOW; this unencrypted pairing does not authenticate either device. Switching a previously provisioned hub to node mode does not erase its existing Blynk configuration.

After three consecutive failed report wake cycles, a paired node scans on its
next wake for its saved hub. The hub responds to rate-limited channel requests
on its current channel without a pairing window. The node checks its ID, MAC,
nonce, and saved hub MAC before storing a changed channel; failures retain the
old pairing. This exchange is unauthenticated and MAC addresses can be spoofed.
Both devices must run firmware supporting channel recovery.

### 1. Temperature Nodes (Hub)

**Purpose**: Collect sensor data and publish to Blynk

**Hardware**:
- Seeed Studio XIAO ESP32S3
- SHT40 temperature/humidity sensor (local)
- ESP-NOW receiver for remote nodes

**Publishing Pattern** (with protocol-level batching; writes happen only when there is something new):
```cpp
loopHub() {
    beginGroup();                    // Batch marker "b" (sent only if a write follows)

    // Event-driven writes, grouped per loop pass:
    // - New node report: temp (V0–V3), humidity (V4–V7), contact (V10–V13),
    //   battery volts (V20–V23), battery % (V30–V33)
    // - Hub local sensor every 30 min: V8, V9, V14
    // - Contact status (V10–V14): checked every 60 s, written only on change

    endGroup();                      // Batch marker "e"
    // Result: writes in the same pass share a timestamp; empty passes send nothing
}
```

**Data Flow**:
1. Collects sensor data from local SHT40 and four ESP-NOW nodes
2. Tracks node contact times and offline status
3. Groups all writes within `beginGroup()` / `endGroup()`
4. Publishes to Blynk—writes in the same group get the same server timestamp
5. Node data is published on each node report (~10 minutes per node); contact status (V10–V14) is checked every 60 seconds but written only when its text changes, after a Blynk reconnect, demo-mode change, or V100 restore sync

### 2. Temperature Orbs (Display)

**Purpose**: Display hub sensor data on beautiful round screens

**Hardware**:
- ESP32 controller (`esp32doit-devkit-v1` PlatformIO target)
- 5× GC9A01 240×240 round LCD displays
- SPI shared data/clock, separate chip-select per display

**Configuration via Virtual Pins**:
- **V101**: Hub AUTH Token (user-entered hub device token used for External API reads)

**Data Fetching**: A separate task sends certificate-verified HTTPS requests
to `/external/api/getAll` for saved readings and `/external/api/isHardwareConnected`
for the hub's Blynk connection status on each poll. It waits 10 seconds after
each polling cycle; a token change or right-button click can trigger an earlier
poll. Wi-Fi and synchronized time are required. The readings response contains
saved values, not source timestamps or proof that the hub is currently connected.

Orbs updates the displays from usable values and mirrors changed V0–V14,
V20–V23, and V30–V33 values to its own Blynk device, at most four writes per
second. Missing or invalid values are not mirrored; failed polls preserve
previous values. V14 and V20–V23 are mirrored but not displayed.

**Display Mapping**:
- Orb 1: Hub local sensors (V8, V9)
- Orb 2: Node 1 (V0, V4, V10, V30)
- Orb 3: Node 2 (V1, V5, V11, V31)
- Orb 4: Node 3 (V2, V6, V12, V32)
- Orb 5: Node 4 (V3, V7, V13, V33)

### 3. Blynk Cloud

**Services**:
- `/external/api/getAll?token=X` – Fetch all datastream values (used by Orbs)
- `/external/api/isHardwareConnected?token=X` – Check hub connection status (used by Orbs)
- `/external/api/batch/update?token=X&V0=val0&...` – Batch HTTP API (not used in this implementation)
- Device provisioning and authentication
- Data storage with timestamps

**Data Storage**: Hub and Orbs are separate Blynk devices; each stores its own datastream values. Grouped hub writes share a timestamp within their group.

---

## Batching Implementation

### Why Batching Matters

**Without batching**, the hub sends several virtualWrite calls sequentially:
- Each call has slightly different server timestamp
- Orbs fetch `/getAll` and might receive a mix of old/new values
- Displays show inconsistent snapshots (some fresh data, some stale)

**With protocol-level batching**:
- All writes are sent between `beginGroup()` and `endGroup()` markers
- Blynk server groups them and assigns a single shared timestamp
- This groups the writes in one hub loop pass, not all sensor readings
- Orbs can receive values from different groups or older saved readings; grouping does not guarantee a fresh or atomic snapshot

### Implementation Details

**Code changes**:
```cpp
// src/hub/LoggedBlynk.h – Wrapper class adds:
void beginGroup() { /* send batch marker "b" */ }
void endGroup()   { /* send batch marker "e", log count */ }

// src/main.cpp loopHub() – Wrapped publishing:
loggedBlynk.beginGroup();
  // virtualWrite() calls for whatever changed this pass
loggedBlynk.endGroup();
```

**Serial output improvement**:

| Before | After |
|--------|-------|
| `[Blynk] V0 = 72.5` | `[Blynk] Batch: 5 datastreams` |
| `[Blynk] V4 = 45.2` | `with shared timestamp` |
| `[Blynk] V10 = ...` | (single line, much cleaner) |
| ... one line per write | |

### Why Not HTTP Batch Endpoint?

Blynk offers `/external/api/batch/update?token=X&V0=val0&V1=val1&...` to batch writes in a single HTTP request. This would:
- ✅ Reduce network traffic
- ✅ Further reduce latency
- ❌ Require device auth token (not exposed by BlynkEdgent)
- ❌ Requires handling the hub's device token as a secret
- ❌ Extracting it would violate encapsulation

**Solution**: Protocol-level batching provides optimal results without security concerns.

---

## Orbs Configuration: Hub Token Setup

### How It Works

The Orbs controller uses the hub's device auth token to fetch data via Blynk's External API. It is not a read-only credential: possession may permit other operations on the hub's Blynk device. Only enter it on trusted Orbs devices, and keep it out of logs, source code, and shared screenshots. This is separate from sensor node pairing; nodes do not use the token. Enter the token in the Orbs device's V101 string datastream using a dashboard input:

```
User Setup Flow:
    ↓
User copies Hub's AUTH token from Blynk Console
    ↓
Opens the Orbs device dashboard
    ↓
Enters token in V101 "Hub AUTH Token" field
    ↓
Orbs syncs V101 on each Blynk connection and accepts updates
    ↓
Validates the 32-character token and holds it in memory
    ↓
Uses token for /external/api/getAll and /external/api/isHardwareConnected requests
    ↓
Fetches hub data, then waits 10 seconds before the next cycle
    ↓
Updates five displays and mirrors valid values to the Orbs device
```

The token is saved in Blynk as the Orbs device's V101 value; the Orbs
application keeps it only in memory and requests it again after connecting.
It accepts exactly 32 letters, digits, hyphens, or underscores. The default
API server is `blynk.cloud`; a regional server may be needed for the hub.

### User Setup Instructions

1. **Get Hub's AUTH token**:
   - Sign in to [Blynk.Console](https://blynk.cloud/dashboard/login)
   - Find your Temperature Nodes Hub device
   - Click device → **Device info**
   - Copy the **Auth Token** (32-character string)

2. **Enter token into Orbs device**:
   - Open Blynk IoT mobile app
   - Navigate to your Temperature Orbs device
   - Open the dashboard input configured for **V101 "Hub AUTH Token"**
   - Paste the Hub's token
   - Tap Save/Confirm

3. **Verify connection**:
   - Orbs will automatically fetch hub data when Wi-Fi and time are ready
   - All 5 displays update with hub values

4. **To change hub later**:
   - Just update V101 with new Hub's token
   - **No firmware reflash needed** – a valid changed token triggers a poll

---

## Communication Flow

### Hub Publishing Cycle

```
Data Collection
    ↓
Check pending ESP-NOW packets
Check local SHT40
Check node offline status
    ↓
Blynk Library Layer
    ↓
beginGroup()           ← Send batch marker "b"
    ↓
virtualWrite() calls for values changed in this pass
    ↓
endGroup()            ← Send batch marker "e"
    ↓
Blynk Cloud Server
    ↓
Store with shared timestamp
(All writes assigned same server time)
```

**Frequency**: On each node report (~10 minutes per node), hub local sensor every 30 minutes, and contact status only when it changes (checked every 60 seconds)

### Orbs Fetching Cycle

```
Polling task starts a cycle (10-second wait after previous cycle)
    ↓
Check WiFi & NTP sync
    ↓
HTTPS GET /external/api/getAll?token=HUB_TOKEN
    ↓
Blynk Cloud returns saved values as JSON
    ↓
Parse JSON → HubReadings struct
    ↓
HTTPS GET /external/api/isHardwareConnected?token=HUB_TOKEN
    ↓
Update hub status, displays, and queue changed values for mirroring
    ↓
Display receipt time or incomplete-data warning
```

**Frequency**: 10 seconds after each polling cycle completes, or sooner on a valid token change or right-button click.

---

## Serial Output Examples

### Hub (Before Batching)
```
[Hub] Node 1 report:             72.50 F, 45.20 %RH, 3.21 V, 84%
[Blynk] V0 = 72.50
[Blynk] V4 = 45.20
[Blynk] V10 = ONLINE 10:23 PM
[Blynk] V20 = 3.21
[Blynk] V30 = 84
[Hub] Node 2 report:             71.80 F, 46.30 %RH, 3.95 V, 75%
[Blynk] V1 = 71.80
...
← one line per write (verbose and hard to scan)
```

### Hub (After Batching)
```
[Hub] Node 1 report:             72.50 F, 45.20 %RH, 3.21 V, 84%
[Blynk] Event low_battery = Node 1 low: 3.05V
[Blynk] Batch: 5 datastreams with shared timestamp
← one batch per node report (clean and clear)
```

### Orbs (Examples)
```
Waiting for time synchronization
Blynk connected
Hub token received on V101
Node 1 | Connection State: Online | Temp: 72.5 F | Virtual Pin: V0
```

---

## Network & Performance

### Hub to Blynk

**Data per node report**:
- 5 `virtualWrite()` commands (temperature, humidity, contact, battery volts, battery %), each ~200 bytes
- Total: ~1 KB per node report (~10 minutes per node)
- Contact status (V10–V14) adds a write only when its text changes, a few times per hour
- Bandwidth: well under 10 bytes/second on average

**With/without batching**:
- **Without**: separate commands, each with its own server timestamp
- **With**: same commands, batch markers "b" and "e", shared timestamp
- **Result**: Same bandwidth, shared timestamp within each group

### Orbs to Blynk

**Data per polling cycle**:
- Two HTTPS requests: one for saved values and one for connection status; response size depends on stored values
- A 10-second wait follows each polling cycle, excluding request time
- Changed valid values are also mirrored to the Orbs Blynk device

---

## Data Integrity & Reliability

### Consistency Improvements

- Writes within a hub group share a server timestamp.
- Different groups and sources may have different ages. The External API response does not provide source timestamps, and a successful fetch does not prove that the hub is online.

### Error Handling

- Orbs report missing or invalid values as incomplete; previous values may remain visible.
- Hub marks a node stale after 30 minutes without a report.
- Offline events only sent once per node transition
- Both log errors to serial

### Failover

- Hub: If Blynk connection fails, retries automatically
- Orbs: Failed fetches keep previous values and show `Hub data stale`.
- The on-screen `Hub: Online/Stale/Offline/Unknown` indicator uses Blynk's hub connection status, independently of the readings request. It starts Unknown; `true` means Online and `false` means Offline immediately. Blynk may take time to detect a disconnection. Failed or invalid status checks preserve the previous status for the first two consecutive failures, set it to Stale on the third, and set it to Unknown on the twelfth (2 Minutes). Any valid `true` or `false` response resets the failure count. Changing or invalidating the Hub token resets the tracker to Unknown. Missing Wi-Fi or unsynchronized time pauses polling and leaves the status and failure count unchanged.
- This indicator is local to the display; it is not published as a Blynk datastream.
- When Hub status is Stale or Offline, known node statuses show Stale while their known ages continue increasing; unknown node statuses remain Unknown. A failed readings request preserves previous readings; with an Online or Unknown Hub status, node statuses show Unknown.
- Both: Reconnect when network recovers

---

## Verification Checklist

### Hub Side
- [ ] Serial shows: `[Blynk] Batch: N datastreams with shared timestamp`
- [ ] One batch message per update cycle
- [ ] Demo data populates correctly on first run
- [ ] Contact times update periodically

### Orbs Side
- [ ] All 5 displays show data
- [ ] Updates after successful polling (10-second wait between cycles)
- [ ] No "Hub data stale" message after initial sync
- [ ] Battery percentages are 0–100%
- [ ] Node status and age agree with the hub contact values

### Integration
- [ ] Hub publishes, Orbs display same values
- [ ] Missing values and failed polls are indicated
- [ ] Demo mode on Hub shows on Orbs
- [ ] Node offline detection works

---

## Specifications

### Hub Datastreams (27 hub-published/controlled)
- **V0–V3**: Node 1–4 temperatures (°F, double)
- **V4–V7**: Node 1–4 humidity (%RH, double)
- **V8–V9**: Hub local temp/humidity (double)
- **V10–V13**: Node 1–4 contact status and time (string, `ONLINE HH:MM AM/PM`, `STALE HH:MM AM/PM` after 30 minutes without a report, or `--:--` if unseen)
- **V14**: Hub local sensor contact time (string)
- **V15**: Hub and last-reported node firmware versions (string; `Unknown` if no version is available)
- **V20–V23**: Node 1–4 battery voltage (V, double)
- **V30–V33**: Node 1–4 battery percentage (%, integer)
- **V40**: Reset pairing (integer, 0–1)
- **V41**: Start pairing (integer, 0–1)
- **V100**: Demo mode toggle (integer, 0–1)
- **Ranges**: V0–V3 and V8 min -999 (max 150 °F), V4–V7 and V9 min 0 (max 100 %RH), V20–V23 min -999 (max 5 V), V30–V33 min -999 (max 100 %), V40/V41/V100 0–1. The hub publishes `0` for unavailable or failed temperature and humidity values, and `-999` for unavailable battery data.

### Orbs Datastreams
- **V0–V14, V20–V23, V30–V33**: Mirrored hub readings, using matching types and ranges
- **V15**: Orbs firmware version (string, written once after boot on connection)
- **V101**: Hub AUTH Token (string, 32 characters)

### Complete Orbs Template Configuration

| Virtual Pin | Name | Type | Purpose | Direction |
|-------------|------|------|---------|-----------|
| V0–V9 | Temperatures and humidity | Double | Hub sensor readings | Orbs writes mirrored values |
| V10–V14 | Contact times | String | Last reading times | Orbs writes mirrored values |
| V20–V23 | Battery voltage | Double | Node battery voltage | Orbs writes mirrored values |
| V30–V33 | Battery % | Integer | Node battery levels | Orbs writes mirrored values |
| V15 | Firmware version | String | Orbs firmware version | Orbs writes |
| V101 | Hub AUTH Token | String | Hub token for readings and connection status | User enters; Orbs reads |

Use the hub's numeric datastream ranges, including `-999` for unavailable battery values. The hub writes its own and the nodes' last-reported firmware versions to its V15; Orbs writes its own firmware version to its separate V15. The hub restores saved node versions after restart and accepts older node reports without versions; updated nodes require the updated hub.

### Update Frequencies
- **Hub publish**: on each node report (~10 minutes per node); hub sensor every 30 minutes; contact status (V10–V14) only on change
- **Orbs fetch**: 10-second wait after each cycle; immediate poll on token change or right-button click
- **Node report**: ~10 minutes (nodes sleep between readings)

### Hardware Requirements
- **Hub**: ESP32-S3, Wi-Fi 2.4 GHz, Blynk connection, ESP-NOW RX
- **Orbs**: ESP32 (`esp32doit-devkit-v1` target), 5× SPI displays, Wi-Fi 2.4 GHz, TLS/SSL support

### Dependencies
- **Hub**: BlynkEdgent 0.9.0, Blynk 1.4.0
- **Orbs**: BlynkEdgent, ArduinoJson, ArduinoHttpClient, TFT_eSPI, LVGL 8, ESP_SSLClient

---

## Future Enhancements

### Short Term
1. ✅ Implement batch grouping (DONE)
2. Add more nodes (beyond 4)
3. Add additional sensors (pressure, light, motion)

### Medium Term
1. Implement HTTP batch endpoint (if token access available in future)
2. Add data logging and historical views
3. Add predictive low-battery alerts

### Long Term
1. Add multiple display sets (more orbs)
2. Network time server override
3. Custom UI themes and animations

---

## Conclusion

The Temperature Nodes & Orbs system is a **well-designed distributed IoT platform**:

- **Nodes** efficiently collect and publish data
- **Hub** aggregates and publishes with protocol-level batching
- **Orbs** fetch and display saved readings, with poll-based status and receipt time
- **Blynk** provides secure cloud backbone
- **Batching** groups related hub writes and improves observability
