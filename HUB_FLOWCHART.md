# Hub Operation Flowcharts

Mermaid diagrams of the hub firmware in `src/main.cpp`. View them in VS Code's Markdown preview (with a Mermaid extension) or on GitHub.

## 1. Start-up

```mermaid
flowchart TD
    A([Power on / reset]) --> B[Read D3 role pin: LOW = Hub]
    B --> C["Serial: Starting, firmware vX.Y.Z"]
    C --> D[setupHub]
    D --> E[Start NTP clock sync - Pacific time]
    E --> F[Init local SHT40]
    F --> G[Open NVS: hub-reset - pending pairing resets]
    G --> H[Open NVS: hub-last - saved node readings]
    H --> I{Saved reading for node N?}
    I -- yes --> J["Restore into slot: STALE, no node_offline event"]
    I -- no --> K[Slot empty]
    J --> L[Register pairing button handler and Wi-Fi event handler]
    K --> L
    L --> M[BlynkEdgent.begin]
    M --> N[Wi-Fi STA starts]
    N --> O["Disable Wi-Fi sleep, init ESP-NOW, add broadcast peer, register receive callback"]
    O --> P[Edgent connects Wi-Fi then Blynk cloud]
    P --> Q[BLYNK_CONNECTED]
    Q --> R[Sync V41 and V100 from cloud]
    Q --> S[Clear V15 publish cache]
    S --> T[Publish hub and last-reported node versions in loop]
    R --> V[V100 sync = 0: set restoreRealReadings]
    V --> W([Enter loopHub])
    T --> W
```

## 2. Main loop (`loopHub`)

```mermaid
flowchart TD
    A([loopHub pass]) --> B{Edgent ready?}
    B -- no --> B1[delay 1 s] --> A
    B -- yes --> C[BlynkEdgent.run + button handler]
    C --> D[processHubControl - always runs, even offline]
    D --> E{Blynk connected?}
    E -- no --> E1[Clear status cache] --> A
    E -- yes --> F{Demo mode change pending?}
    F -- yes --> F1[Apply, clear cache, restoreRealReadings if demo off]
    F -- no --> G
    F1 --> G{Demo mode on and 30 s due?}
    G -- yes --> G1[Publish simulated values]
    G -- no --> H
    G1 --> H[beginGroup]
    H --> I[For each node 1-4]
    I --> J{New report, or restore pending with contact?}
    J -- yes --> J1["Write temp, humidity, battery V, battery %; write contact status if new; low_battery event if 2.5-3.4 V"]
    J -- no --> J2{Restore pending, no contact?}
    J2 -- yes --> J3["Write 0 for temp/humidity, -999 for battery"]
    J2 -- no --> K
    J1 --> K
    J3 --> K{60 s since last status check, or restore?}
    K -- no --> L
    K -- yes --> K1["Compute ONLINE / STALE / --:-- per node, plus hub V14"]
    K1 --> K4{Node stale and no alert sent?}
    K4 -- yes --> K5[Send node_offline event]
    K4 -- no --> K2
    K5 --> K2{Status text changed, or restore?}
    K2 -- yes --> K3[Write V10-V14 and update cache]
    K2 -- no --> L
    K3 --> L{30 min since hub sample?}
    L -- yes --> L1["Read SHT40, write V8, V9, V14 (failed value = 0)"]
    L -- no --> M
    L1 --> M[endGroup - sends only if something was written]
    M --> N[Clear restoreRealReadings]
    N --> A
```

## 3. Serving node requests (ESP-NOW)

The receive callback runs in the Wi-Fi task and only records data in node slots. `processHubControl()` acts on it in the main loop.

### 3a. Receive callback

```mermaid
flowchart TD
    A([ESP-NOW packet received]) --> B{Packet length}
    B -- "Legacy or versioned SensorPacket" --> C{Node ID 1-4?}
    C -- no --> X1([Drop])
    C -- yes --> D["Store reading and version (or Unknown), mark contact and save-to-flash"]
    D --> D1["Serial: Received measurement"]
    B -- "ControlPacket" --> E{Valid magic and source MAC?}
    E -- no --> X1
    E -- yes --> F{Type}
    F -- PAIR_REQUEST --> G{Pairing window open and under 60 s?}
    G -- yes --> G1[Record pair request, nonce, node MAC]
    G -- no --> X1
    F -- RESET_ACK --> H[Record reset ack and nonce]
    F -- other --> X1
    B -- other --> X2["Serial: Ignored packet with unexpected length"]
    D1 --> P([Handled in next processHubControl pass])
    G1 --> P
    H --> P
    B -- "ChannelPacket" --> CR{Valid request for this hub and rate limit allows?}
    CR -- yes --> CR1[Record channel request and nonce]
    CR -- no --> X1
    CR1 --> P
```

### 3b. `processHubControl()` (every loop pass)

```mermaid
flowchart TD
    A([processHubControl]) --> B{Pairing window expired?}
    B -- yes --> B1[Close window, Serial: Pairing window closed]
    B -- no --> C
    B1 --> C{V41 switch on, window closed, Blynk connected?}
    C -- yes --> C1[Write V41 = 0]
    C -- no --> D
    C1 --> D[For each node slot 1-4: snapshot and clear flags]
    D --> CR2{Channel request pending?}
    CR2 -- yes --> CR3[Send channel response on current channel]
    CR2 -- no --> E
    CR3 --> E{Save flag and flash ready?}
    E -- yes --> E1[Write reading to flash]
    E -- no --> F
    E1 --> F{Reset ack matches pending reset?}
    F -- yes --> F1[Clear that node's pending reset in flash]
    F -- no --> G
    F1 --> G{Pair request and window open?}
    G -- yes --> G1["Send PAIR_RESPONSE with node ID, Serial: Pairing confirmed"]
    G -- no --> H
    G1 --> H{Reset check and reset pending for node?}
    H -- yes --> H1[Send RESET_PAIRING to that node]
    H -- no --> I
    H1 --> I{More nodes?}
    I -- yes --> D
    I -- no --> J([Return to loopHub])
```

## 4. Blynk inputs handled by the hub

```mermaid
flowchart LR
    A[V41 = 1] --> A1["Open 60 s pairing window, Serial: Pairing initiated by V41"]
    A2[V41 = 0] --> A3[Close window]
    B[V40 = 1] --> B1[Save pending reset for every node in flash, write V40 = 0]
    C[V100 = 0 or 1] --> C1[0 = real readings and republish, 1 = demo mode]
    D[D0 button] --> D1[Open pairing window locally]
```

## Polling and publish summary

| Activity | Interval |
| --- | --- |
| Blynk Edgent and button handler | Every loop pass |
| Node report to Blynk | On each node report, about every 10 min per node |
| Contact status check | Every 60 s; written to V10-V14 only on change |
| Hub local sensor (V8, V9, V14) | Every 30 min |
| Demo mode publish | Every 30 s while enabled |
| Firmware versions (V15) | On connection and when a node version changes |
| Pairing window | 60 s after V41 or button |
