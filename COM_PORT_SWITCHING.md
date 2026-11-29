# Serial Output Intermittent/Missing - COM Port Switching Issue

## Problem
You see output briefly, then it disappears:
```
[Node] No hub found; retrying after deep sleep
---- Closed serial port COM24 due to disconnection from the machine ----
```

Serial monitor is watching COM21, but device reconnects on COM24, COM25, etc.

---

## Root Cause

**Deep Sleep Behavior**: When a node enters deep sleep with `esp_deep_sleep_start()`:
- Microcontroller powers down most systems (including USB)
- USB disconnects from computer
- COM port closes
- When device wakes or resets, USB reconnects
- **Windows assigns a NEW COM port number**

This is normal behavior, but it means:
- If monitoring COM21, you'll miss output on COM24, COM25, etc.

---

## Solutions

### Solution 1: Use PlatformIO Terminal (Recommended)
PlatformIO's monitor auto-reconnects to the correct port.

```bash
# Terminal in PlatformIO
pio run -e firmware -t monitor
```

**Benefits:**
- Auto-detects COM port changes ✅
- Shows all output even after port switches ✅
- Works with deep sleep ✅

### Solution 2: Disable Deep Sleep (Testing Only)
Modify `src/main.cpp` to skip deep sleep temporarily:

```cpp
void enterNodeDeepSleep(uint8_t nodeId) {
    Serial.printf("[Node %u] Sleeping for 30 minutes\n", static_cast<unsigned>(nodeId));
    Serial.flush();
    
    // Comment out for testing:
    // esp_wifi_stop();
    // esp_sleep_enable_timer_wakeup(NODE_SLEEP_SECONDS * 1000000ULL);
    // esp_deep_sleep_start();
    
    // Replace with delay (keeps USB alive):
    delay(30000); // 30 seconds instead of 30 minutes for testing
}
```

**Benefits:**
- USB stays connected ✅
- COM port doesn't change ✅
- Can see continuous output ✅

**After testing:** Remove comments to restore deep sleep.

### Solution 3: Set Fixed COM Port (Windows)
Force Windows to always use the same COM port:

1. Open Device Manager
2. Find "USB Single Serial Converter"
3. Right-click → Properties → Port Settings → Advanced
4. Set "COM Port Number" to a fixed value (e.g., COM20)
5. Click OK

**Note:** This works until you plug into a different USB port.

### Solution 4: Use USB Hub
Plug board into a powered USB hub connected to the same port:
- USB stays powered during sleep ✅
- COM port stays the same ✅

---

## Recommended Workflow

### For Initial Testing:
1. **Use PlatformIO monitor:** `pio run -e firmware -t monitor`
2. This handles COM port switching automatically
3. See all output from boot through deep sleep

### For Detailed Debugging:
1. Comment out deep sleep (use `delay()` instead)
2. Watch full boot sequence without port switching
3. After verification, re-enable deep sleep

### For Long-Term Testing:
1. Use PlatformIO monitor (handles everything)
2. Or set fixed COM port in Device Manager

---

## What You're Actually Seeing (Good News!)

Your output shows the node is working perfectly:

```
[Node] No hub found; retrying after deep sleep
```

✅ **What this means:**
1. Node booted successfully
2. Firmware loaded correctly
3. Ran discovery (looked for hub on all channels)
4. No hub found (expected if hub offline)
5. Entered deep sleep (normal behavior)
6. Will retry in 30 minutes

---

## Verification Steps

### To confirm everything is working:

1. **Power both hub and node**
2. **In VS Code, run:** `pio run -e firmware -t monitor`
3. **You should see:**
   ```
   [Hub] Starting
   [Hub] Waiting for Blynk provisioning
   
   [Node 1] Starting
   [Node] Searching for a hub (up to 30 seconds)
   [Node 1] Paired with hub on channel 6
   [Node 1] Measurement acknowledged at radio level
   [Node 1] Sleeping for 30 minutes
   ```

4. **Then after 30 minutes (or when you press RST):**
   ```
   [Node 1] Starting
   [Node 1] Using saved hub on channel 6
   [Node 1] Measurement acknowledged at radio level
   [Node 1] Sleeping for 30 minutes
   ```

---

## FAQ

**Q: Why does COM port change?**
A: Deep sleep powers down USB; Windows reassigns port number on reconnect.

**Q: Will this affect the final system?**
A: No - nodes run on battery anyway; USB only used for testing/programming.

**Q: Should I disable deep sleep permanently?**
A: No - keep it enabled in production (saves battery). Only disable for testing.

**Q: Does PlatformIO monitor work every time?**
A: Yes - it automatically reconnects to the correct port regardless of changes.

**Q: Can I use Arduino IDE's serial monitor instead?**
A: It has the same issue. PlatformIO monitor is better for this.

---

## Next Steps

1. **Run:** `pio run -e firmware -t monitor`
2. **Wait for output** - you should see boot sequence
3. **Compare to:** [DEBUG_QUICK_LOOKUP.md](DEBUG_QUICK_LOOKUP.md) or [SERIAL_OUTPUT_EXAMPLES.md](SERIAL_OUTPUT_EXAMPLES.md)
4. **Troubleshoot specific messages** using the debug guides

Your hardware is working! ✅
