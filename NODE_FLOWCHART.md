# Node Operation Flowcharts

Mermaid diagrams of the node firmware path in `src/main.cpp` (`setupNode()`). A node runs the whole sequence once per wake and then deep-sleeps for 10 minutes; `loop()` is never reached. View in VS Code's Markdown preview (with a Mermaid extension) or on GitHub.

## 1. Wake cycle

```mermaid
flowchart TD
    A([Wake from deep sleep or power on]) --> B[Read D3 role pin: HIGH = Node]
    B --> C["Serial: Starting, firmware vX.Y.Z"]
    C --> D[Read node ID from D1/D2 jumpers: none = 1]
    D --> E{Open NVS node-pair?}
    E -- no --> SLEEP
    E -- yes --> F[Clear saved pairing if D0 is grounded at wake]
    F --> G{Returned OK?}
    G -- no --> SLEEP
    G -- yes --> H[Read battery voltage]
    H --> I{SHT40 init OK?}
    I -- yes --> J[Read SHT40]
    I -- no --> I1[Serial: init failed, readings will be -999] --> J
    J --> K["Serial: SHT40 and battery V / %"]
    K --> L{Saved hub pairing in NVS?}
    L -- yes --> M{Stored pairing valid?}
    M -- no --> M1[Serial: Invalid stored pairing] --> SLEEP
    M -- yes --> N["nodePaired = true, Serial: Using saved hub on channel N"]
    L -- no --> O[Not paired]
    N --> P{Wi-Fi STA starts?}
    O --> P
    P -- no --> SLEEP
    P -- yes --> Q[Init ESP-NOW, register receive callback]
    Q --> R{OK?}
    R -- no --> SLEEP
    R -- yes --> S{Paired?}
    S -- no --> DISC[[Pairing discovery - see chart 2]]
    S -- yes --> REC{Three failed report wakes?}
    REC -- yes --> SCAN["Scan up to 30 s for saved hub; save recovered channel"]
    REC -- no --> T
    SCAN --> T
    DISC --> DOK{Hub found and pairing saved?}
    DOK -- no --> SLEEP
    DOK -- yes --> T[Set channel to hub channel]
    T --> U{Channel, send callback and hub peer OK?}
    U -- no --> SLEEP
    U -- yes --> V["Build versioned SensorPacket: ID, temp, humidity, battery V, battery %, boot count, firmware version"]
    V --> W[[Send with retries - see chart 3]]
    W --> X{Delivered?}
    X -- yes --> X1["Clear failure count; Serial: Measurement acknowledged at radio level"]
    X -- no --> X2[Increment failure count; Serial: delivery failed]
    X1 --> Y
    X2 --> Y[Listen for reset request for RESET_RESPONSE_TIME]
    Y --> Z{RESET_PAIRING received from paired hub?}
    Z -- no --> END
    Z -- yes --> Z1{Remove saved hub from NVS?}
    Z1 -- yes --> Z2["Send RESET_ACK, Serial: Pairing cleared"]
    Z1 -- no --> Z3[Serial: Failed to clear stored pairing]
    Z2 --> END
    Z3 --> END[Close NVS]
    END --> SLEEP([Deep sleep for 10 minutes: Wi-Fi off, timer wake])
```

## 2. Pairing discovery (unpaired node only)

Runs on every wake until the node pairs. The hub only answers while its pairing window is open (V41 or the D0 button, 60 s).

```mermaid
flowchart TD
    A([Start discovery]) --> B[Add broadcast peer, generate random nonce]
    B --> C["Serial: Searching for a hub (up to 30 seconds)"]
    C --> D{Wi-Fi country channel range readable?}
    D -- no --> FAIL
    D -- yes --> E{Under PAIR_DISCOVERY_TIME?}
    E -- no --> FAIL
    E -- yes --> F[Next channel in range]
    F --> G{Channel set OK?}
    G -- no --> H
    G -- yes --> G1["Serial: Listening on channel N"]
    G1 --> I[Broadcast PAIR_REQUEST with ID, MAC and nonce]
    I --> J[Wait up to 150 ms in 10 ms steps]
    J --> K{PAIR_RESPONSE matched ID, MAC, nonce, valid channel?}
    K -- yes --> FOUND
    K -- no --> L{Still within PAIR_CHANNEL_TIME and discovery time?}
    L -- yes --> I
    L -- no --> H[Advance to next channel, wrapping around]
    H --> E
    FOUND["Serial: Hub found on channel N, store hub MAC and channel"] --> M{Saved to NVS?}
    M -- yes --> N["nodePaired = true, Serial: Paired with hub"] --> OK([Return true])
    M -- no --> FAIL2["Serial: Failed to save hub pairing"] --> NOK
    FAIL["Serial: No hub found; retrying after deep sleep"] --> NOK([Return false: sleep and retry next wake])
    FAIL2 --> NOK
```

## 3. Sending a packet (`sendNodePacket`)

```mermaid
flowchart TD
    A([Send packet]) --> B[attempt = 0]
    B --> C[Clear delivery flags]
    C --> D[esp_now_send to hub MAC]
    D --> E{Send call OK?}
    E -- no --> E1[Serial: ESP-NOW send failed] --> G
    E -- yes --> F[Wait up to 50 ms for send callback]
    F --> F1{Callback fired with success?}
    F1 -- yes --> OK([Return true])
    F1 -- no --> G[Random delay 10-40 ms]
    G --> H{attempt less than MAX_SEND_RETRIES?}
    H -- yes --> H1[attempt + 1] --> C
    H -- no --> FAIL["Serial: ESP-NOW delivery failed"] --> NOK([Return false])
```

"Acknowledged at radio level" means the hub's radio received the frame. It does not mean the hub accepted the packet: a hub running firmware with a different packet size silently drops it.

## Timing summary

| Step | Duration |
| --- | --- |
| Sleep between reports | 10 minutes |
| Pairing discovery (unpaired only) | Up to 30 s, scanning channels |
| Channel recovery (paired, after 3 failed wake cycles) | Up to 30 s; scans for saved hub on the next wake |
| Send attempts | 1 + retries, 50 ms callback wait each |
| Wait for a hub reset request | `RESET_RESPONSE_TIME` after sending |
| D0 pairing reset (paired node, at wake) | Ground at wake; release before next wake |
