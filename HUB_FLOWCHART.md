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
    M --> N{Wi-Fi STA started}
    N --> O["Disable Wi-Fi sleep, init ESP-NOW, add broadcast peer, register receive callback"]
    O --> P[Edgent connects Wi-Fi then Blynk cloud]
    P --> Q[BLYNK_CONNECTED]
    Q --> R[Sync V41 and V100 from cloud]
    Q --> S{Version sent this boot?}
    S -- no --> T[Write V15 firmware version once]
    S -- yes --> U[Skip]
    R --> V[V100 sync = 0: set restoreRealReadings]
    V --> W([Enter loopHub])
    T --> W
    U --> W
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
    J2 -- yes --> J3[Write -999 values]
    J2 -- no --> K
    J1 --> K
    J3 --> K{60 s since last status check, or restore?}
    K -- yes --> K1["Compute ONLINE / STALE / --:-- per node, plus hub V14"]
    K1 --> K2{Status text changed, or restore?}
    K2 -- yes --> K3[Write V10-V14 and update cache]
    K2 -- no --> L
    K3 --> L
    K1 --> K4{Stale and no alert sent?}
    K4 -- yes --> K5[Send node_offline event]
    K -- no --> L{30 min since hub sample?}
    L -- yes --> L1["Read SHT40, write V8, V9, V14 (failed read = 30 F / 0 %)"]
    L -- no --> M
    L1 --> M[endGroup - sends only if something was written]
    M --> N[Clear restoreRealReadings]
    N --> A
```

## 3. Serving node requests (ESP-NOW)

The receive callback runs in the Wi-Fi task and only records data in node slots. `processHubControl()` acts on it in the main loop.

```mermaid
flowchart TD
    A([ESP-NOW packet received]) --> B{Packet length}
    B -- "SensorPacket" --> C{Node ID 1-4?}
    C -- no --> X1[Drop]
    C -- yes --> D["Store in slot, mark new data, contact time, reset check, save-to-flash flag"]
    D --> D1["Serial: Received measurement"]
    B -- "ControlPacket" --> E{Valid magic and source MAC?}
    E -- no --> X1
    E -- yes --> F{Type}
    F -- PAIR_REQUEST --> G{Pairing window open and under 60 s?}
    G -- yes --> G1[Record pair request, nonce, node MAC]
    G -- no --> X1
    F -- RESET_ACK --> H[Record reset ack and nonce]
    B -- other --> X2["Serial: Ignored packet with unexpected length"]

    D1 --> P
    G1 --> P
    H --> P([Next loopHub pass: processHubControl])

    P --> Q{Pairing window expired?}
    Q -- yes --> Q1[Close window, write V41 = 0]
    P --> R[For each node slot]
    R --> S{Save flag?}
    S -- yes --> S1[Write reading to flash]
    R --> T{Reset ack matches pending reset?}
    T -- yes --> T1[Clear that node's pending reset in flash]
    R --> U{Pair request?}
    U -- yes --> U1["Send PAIR_RESPONSE with node ID, Serial: Pairing confirmed"]
    R --> V{Reset check and reset pending for node?}
    V -- yes --> V1[Send RESET_PAIRING to that node]
    S1 --> W([Publish on Blynk in loopHub])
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
| Firmware version (V15) | Once per boot |
| Pairing window | 60 s after V41 or button |
