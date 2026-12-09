#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#include <esp_timer.h>
#include <time.h>
#include "shared_protocol.h"
#include "sensor_hal.h"
#include "node_pairing_reset.h"
#include "hub/BlynkSettings.h"
#include <BlynkEdgent.h>
#include "hub/Interaction.h"
#include "hub/LastContactTime.h"
#include "hub/DemoMode.h"
#include "hub/LoggedBlynk.h"
#include "hub/FirmwareVersions.h"
#include "hub/SensorValues.h"

static_assert(sizeof(BLYNK_FIRMWARE_VERSION) <= FIRMWARE_VERSION_SIZE, "Firmware version too long");
static_assert(FIRMWARE_VERSIONS_TEXT_SIZE + 6 <= BLYNK_MAX_SENDBYTES, "V15 exceeds Blynk send buffer");

constexpr uint8_t ROLE_PIN = D3;
bool isHub = false;

constexpr uint32_t HUB_LOCAL_INTERVAL = 30UL * 60UL * 1000UL;
constexpr uint32_t HUB_PAIRING_WINDOW = 60UL * 1000UL;
constexpr uint32_t CONTACT_STATUS_INTERVAL = 60UL * 1000UL;
constexpr uint32_t CHANNEL_RESPONSE_INTERVAL = 250;
constexpr char PACIFIC_TIME_ZONE[] = "PST8PDT,M3.2.0,M11.1.0";
constexpr uint8_t RESET_ALL_NODES = (1U << MAX_REMOTE_NODES) - 1;
const uint8_t BROADCAST_MAC[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
uint8_t hubStationMac[6] = {};

struct NodeSlot {
    bool hasNewData;
    bool saveReading;
    bool hasContact;
    bool offlineAlertSent;
    int64_t lastContactUs;
    time_t lastContactTime;
    SensorPacket packet;
    char firmwareVersion[FIRMWARE_VERSION_SIZE];
    bool resetCheck;
    uint8_t sourceMac[6];
    bool pairRequest;
    uint32_t pairNonce;
    uint8_t pairingMac[6];
    bool resetAck;
    uint32_t resetAckNonce;
    bool channelRequest;
    bool channelResponseSent;
    uint32_t channelRequestNonce;
    uint32_t lastChannelResponseMs;
    uint8_t channelNodeMac[6];
};

struct HubResetState {
    uint32_t generation;
    uint8_t pendingMask;
};

constexpr uint32_t STORED_READING_MAGIC = 0x4E524431;
constexpr uint32_t STORED_READING_VERSION_MAGIC = 0x4E524432;

struct StoredReading {
    uint32_t magic;
    SensorPacket packet;
    int64_t contactTime;
};

struct StoredVersionedReading {
    uint32_t magic;
    SensorPacket packet;
    int64_t contactTime;
    char firmwareVersion[FIRMWARE_VERSION_SIZE];
};

NodeSlot nodeSlots[MAX_REMOTE_NODES] = {};
portMUX_TYPE nodeSlotsMux = portMUX_INITIALIZER_UNLOCKED;
bool hasLocalSensor = false;
bool hasLocalReading = false;
ShtReading lastLocalReading = {};
unsigned long lastLocalSampleMs = 0;
time_t lastLocalContactTime = 0;
bool hubEdgentReady = false;
bool hubRadioReady = false;
bool hubPairingOpen = false;
bool hubPairingSwitchOn = false;
uint32_t hubPairingStarted = 0;
unsigned long lastContactStatusPublishMs = 0;
String lastSentContactStatus[MAX_REMOTE_NODES + 1];  // index 4 is the hub's V14; empty = unknown
Preferences hubPreferences;
Preferences hubReadingStore;
bool hubReadingStoreReady = false;
bool hubResetStoreReady = false;
HubResetState hubResetState = {};
DemoMode demoMode;
bool requestedDemoMode = false;
bool demoModeRequestPending = false;
bool restoreRealReadings = false;
String lastSentFirmwareVersions;
LoggedBlynk<decltype(Blynk), decltype(Serial)> loggedBlynk(Blynk, Serial);

long demoRandom(long minValue, long maxValue) {
    return minValue + esp_random() % (maxValue - minValue);
}

String formatLastContact(time_t contactTime) {
    if (contactTime < MIN_VALID_CLOCK_TIME) return "--:--";
    tm localTime;
    if (!localtime_r(&contactTime, &localTime)) {
        Serial.println("[Hub] Failed to convert contact time");
        return "--:--";
    }
    char result[9];
    formatContactTime(localTime, result, sizeof(result));
    return String(result);
}

String formatNodeContact(bool stale, time_t contactTime) {
    char result[16];
    String time = formatLastContact(contactTime);
    formatNodeContactStatus(stale, time.c_str(), result, sizeof(result));
    return String(result);
}

void onHubDataRecv(const esp_now_recv_info *recv_info, const uint8_t *incomingData, int len) {
    if (!recv_info || !recv_info->src_addr || !incomingData) return;
    if (len == sizeof(SensorPacket) || len == sizeof(VersionedSensorPacket)) {
        SensorPacket tempPacket;
        char version[FIRMWARE_VERSION_SIZE] = {};
        decodeSensorPacket(incomingData, len, tempPacket, version);
        if (tempPacket.nodeId < 1 || tempPacket.nodeId > MAX_REMOTE_NODES) return;
        if (len == sizeof(VersionedSensorPacket) && !version[0]) {
            Serial.printf("[Hub] Invalid firmware version from node %u\n", tempPacket.nodeId);
        }
        uint8_t idx = tempPacket.nodeId - 1;
        int64_t contactUs = esp_timer_get_time();
        time_t contactTime = time(nullptr);
        Serial.printf("[Hub] Received measurement from Node %u:         %.1f F, %.0f %%RH, %.2f V, %u%%\n",
                              tempPacket.nodeId, tempPacket.temperatureF, tempPacket.humidityPct, tempPacket.batteryVolts,
                              static_cast<unsigned>(tempPacket.batteryPct));
        Serial.flush();
        portENTER_CRITICAL(&nodeSlotsMux);
        nodeSlots[idx].packet = tempPacket;
        memcpy(nodeSlots[idx].firmwareVersion, version, sizeof(version));
        nodeSlots[idx].hasNewData = true;
        nodeSlots[idx].saveReading = true;
        nodeSlots[idx].hasContact = true;
        nodeSlots[idx].lastContactUs = contactUs;
        nodeSlots[idx].lastContactTime = contactTime;
        nodeSlots[idx].resetCheck = true;
        memcpy(nodeSlots[idx].sourceMac, recv_info->src_addr, 6);
        portEXIT_CRITICAL(&nodeSlotsMux);
    } else if (len == sizeof(ChannelPacket)) {
        ChannelPacket request;
        memcpy(&request, incomingData, sizeof(request));
        if (!channelRequestMatches(request, recv_info->src_addr, hubStationMac)) return;
        uint8_t idx = request.control.nodeId - 1;
        uint32_t now = millis();
        portENTER_CRITICAL(&nodeSlotsMux);
        if (!nodeSlots[idx].channelResponseSent ||
            uint32_t(now - nodeSlots[idx].lastChannelResponseMs) >= CHANNEL_RESPONSE_INTERVAL) {
            nodeSlots[idx].channelRequest = true;
            nodeSlots[idx].channelRequestNonce = request.control.nonce;
            memcpy(nodeSlots[idx].channelNodeMac, request.control.nodeMac, 6);
        }
        portEXIT_CRITICAL(&nodeSlotsMux);
    } else if (len == sizeof(ControlPacket)) {
        ControlPacket control;
        memcpy(&control, incomingData, sizeof(control));
        if (!controlFromNode(control, recv_info->src_addr)) return;
        uint8_t idx = control.nodeId - 1;
        portENTER_CRITICAL(&nodeSlotsMux);
        if (control.type == PAIR_REQUEST && hubPairingOpen &&
            millis() - hubPairingStarted < HUB_PAIRING_WINDOW) {
            Serial.printf("[Hub] Pairing request from Node %u\n", control.nodeId);
            Serial.flush();
            nodeSlots[idx].pairRequest = true;
            nodeSlots[idx].pairNonce = control.nonce;
            memcpy(nodeSlots[idx].pairingMac, control.nodeMac, 6);
        } else if (control.type == RESET_ACK) {
            nodeSlots[idx].resetAck = true;
            nodeSlots[idx].resetAckNonce = control.nonce;
        }
        portEXIT_CRITICAL(&nodeSlotsMux);
    } else {
        Serial.printf("[Hub] Ignored ESP-NOW packet with unexpected length %d\n", len);
    }
}

BLYNK_WRITE(V40) {
    int value = param.asInt();
    if (value == 1) {
        HubResetState next = {hubResetState.generation + 1, RESET_ALL_NODES};
        if (!hubResetStoreReady || hubPreferences.putBytes("state", &next, sizeof(next)) != sizeof(next)) {
            Serial.println("[Hub] Failed to save pairing reset request");
        } else {
            hubResetState = next;
            Serial.println("[Hub] Pairing reset queued for all nodes");
        }
        loggedBlynk.virtualWrite(V40, 0);
    } else if (value != 0) {
        Serial.println("[Hub] V40 expects 0 or 1");
    }
}

bool clearResetForNode(uint8_t nodeId) {
    HubResetState next = hubResetState;
    next.pendingMask &= ~(1U << (nodeId - 1));
    if (next.pendingMask == hubResetState.pendingMask) return true;
    if (!hubResetStoreReady || hubPreferences.putBytes("state", &next, sizeof(next)) != sizeof(next)) {
        Serial.printf("[Hub] Failed to clear reset request for node %u\n", nodeId);
        return false;
    }
    hubResetState = next;
    return true;
}

void openHubPairing() {
    portENTER_CRITICAL(&nodeSlotsMux);
    bool ready = hubRadioReady;
    portEXIT_CRITICAL(&nodeSlotsMux);
    if (!ready || WiFi.status() != WL_CONNECTED || !Blynk.connected()) {
        Serial.println("[Hub] Pairing requires an active Wi-Fi and Blynk connection");
        return;
    }
    portENTER_CRITICAL(&nodeSlotsMux);
    for (auto &slot : nodeSlots) slot.pairRequest = false;
    hubPairingStarted = millis();
    hubPairingOpen = true;
    portEXIT_CRITICAL(&nodeSlotsMux);
    hubPairingSwitchOn = true;
    loggedBlynk.virtualWrite(V41, 1);
    Serial.println("[Hub] Waiting for node pairing (window open for 1 minute)");
}

BLYNK_WRITE(V41) {
    int value = param.asInt();
    Serial.printf("[Hub] V41 write received: %d\n", value);
    if (value == 1) {
        Serial.println("[Hub] Pairing initiated by V41");
        openHubPairing();
        if (!hubPairingOpen) loggedBlynk.virtualWrite(V41, 0);
    } else if (value == 0) {
        portENTER_CRITICAL(&nodeSlotsMux);
        bool wasOpen = hubPairingOpen;
        hubPairingOpen = false;
        portEXIT_CRITICAL(&nodeSlotsMux);
        hubPairingSwitchOn = false;
        if (wasOpen) Serial.println("[Hub] Pairing window closed");
    } else {
        Serial.println("[Hub] V41 expects 0 or 1");
    }
}

BLYNK_CONNECTED() {
    Serial.println("[Blynk] Requesting V41 and V100 sync");
    Blynk.syncVirtual(V41);
    Blynk.syncVirtual(V100);
    lastSentFirmwareVersions = "";
}

BLYNK_WRITE(V100) {
    int value = param.asInt();
    if (value == 0 || value == 1) {
        requestedDemoMode = value == 1;
        demoModeRequestPending = true;
    } else {
        Serial.println("[Hub] V100 expects 0 or 1");
    }
}

void processHubControl() {
    portENTER_CRITICAL(&nodeSlotsMux);
    bool expired = hubPairingOpen && millis() - hubPairingStarted >= HUB_PAIRING_WINDOW;
    if (expired) hubPairingOpen = false;
    portEXIT_CRITICAL(&nodeSlotsMux);
    if (expired) Serial.println("[Hub] Pairing window closed");
    if (!hubPairingOpen && hubPairingSwitchOn && Blynk.connected()) {
        loggedBlynk.virtualWrite(V41, 0);
        hubPairingSwitchOn = false;
    }

    for (uint8_t i = 0; i < MAX_REMOTE_NODES; i++) {
        NodeSlot snapshot = {};
        uint32_t responseMs = millis();
        portENTER_CRITICAL(&nodeSlotsMux);
        snapshot.resetAck = nodeSlots[i].resetAck;
        snapshot.resetAckNonce = nodeSlots[i].resetAckNonce;
        snapshot.channelRequest = nodeSlots[i].channelRequest;
        snapshot.channelRequestNonce = nodeSlots[i].channelRequestNonce;
        memcpy(snapshot.channelNodeMac, nodeSlots[i].channelNodeMac, 6);
        if (snapshot.channelRequest) {
            nodeSlots[i].channelResponseSent = true;
            nodeSlots[i].lastChannelResponseMs = responseMs;
        }
        snapshot.resetCheck = nodeSlots[i].resetCheck;
        snapshot.pairRequest = nodeSlots[i].pairRequest && hubPairingOpen;
        snapshot.pairNonce = nodeSlots[i].pairNonce;
        memcpy(snapshot.sourceMac, nodeSlots[i].sourceMac, 6);
        memcpy(snapshot.pairingMac, nodeSlots[i].pairingMac, 6);
        snapshot.saveReading = nodeSlots[i].saveReading;
        snapshot.packet = nodeSlots[i].packet;
        memcpy(snapshot.firmwareVersion, nodeSlots[i].firmwareVersion, sizeof(snapshot.firmwareVersion));
        snapshot.lastContactTime = nodeSlots[i].lastContactTime;
        nodeSlots[i].saveReading = false;
        nodeSlots[i].resetAck = false;
        nodeSlots[i].resetCheck = false;
        nodeSlots[i].pairRequest = false;
        nodeSlots[i].channelRequest = false;
        portEXIT_CRITICAL(&nodeSlotsMux);

        uint8_t nodeId = i + 1;
        if (snapshot.channelRequest) {
            ChannelPacket response = {{CONTROL_MAGIC, snapshot.channelRequestNonce,
                                       CHANNEL_RESPONSE, nodeId, {}}, {}, {}};
            memcpy(response.control.nodeMac, snapshot.channelNodeMac, 6);
            memcpy(response.hubMac, hubStationMac, 6);
            esp_err_t result = esp_now_send(BROADCAST_MAC, reinterpret_cast<const uint8_t *>(&response), sizeof(response));
            if (result != ESP_OK) {
                Serial.printf("[Hub] Channel response for node %u failed: %s\n", nodeId, esp_err_to_name(result));
            }
        }
        if (snapshot.saveReading && hubReadingStoreReady) {
            StoredVersionedReading stored = {STORED_READING_VERSION_MAGIC, snapshot.packet,
                                             static_cast<int64_t>(snapshot.lastContactTime), {}};
            memcpy(stored.firmwareVersion, snapshot.firmwareVersion, sizeof(stored.firmwareVersion));
            char key[4];
            snprintf(key, sizeof(key), "n%u", nodeId);
            if (hubReadingStore.putBytes(key, &stored, sizeof(stored)) != sizeof(stored)) {
                Serial.printf("[Hub] Failed to save last reading for node %u\n", nodeId);
            }
        }
        if (snapshot.resetAck && snapshot.resetAckNonce == hubResetState.generation &&
            (hubResetState.pendingMask & (1U << i)) && clearResetForNode(nodeId)) {
            Serial.printf("[Hub] Pairing cleared for node %u\n", nodeId);
        }

        if (snapshot.pairRequest && clearResetForNode(nodeId)) {
            ControlPacket response = {CONTROL_MAGIC, snapshot.pairNonce, PAIR_RESPONSE, nodeId, {}};
            memcpy(response.nodeMac, snapshot.pairingMac, 6);
            esp_err_t result = esp_now_send(BROADCAST_MAC, reinterpret_cast<const uint8_t *>(&response), sizeof(response));
            if (result == ESP_OK) {
                Serial.printf("[Hub] Pairing confirmed for Node %u\n", nodeId);
                Serial.flush();
            } else {
                Serial.printf("[Hub] Pairing response for node %u failed: %s\n", nodeId, esp_err_to_name(result));
            }
        }

        if (snapshot.resetCheck && (hubResetState.pendingMask & (1U << i))) {
            ControlPacket reset = {CONTROL_MAGIC, hubResetState.generation, RESET_PAIRING, nodeId, {}};
            memcpy(reset.nodeMac, snapshot.sourceMac, 6);
            esp_err_t result = esp_now_send(BROADCAST_MAC, reinterpret_cast<const uint8_t *>(&reset), sizeof(reset));
            if (result != ESP_OK) {
                Serial.printf("[Hub] Reset request for node %u failed: %s\n", nodeId, esp_err_to_name(result));
            }
        }
    }
}

uint8_t lipoVoltsToPercent(float volts) {
    constexpr uint8_t NUM_POINTS = 16;
    constexpr float vTable[NUM_POINTS] = {3.20f, 3.35f, 3.45f, 3.54f, 3.66f, 3.72f, 3.73f, 3.75f,
                                          3.78f, 3.80f, 3.84f, 3.86f, 3.89f, 3.92f, 3.98f, 4.05f};
    constexpr float socTable[NUM_POINTS] = {0.0f, 1.8f, 3.3f, 5.0f, 10.0f, 20.0f, 25.0f, 30.0f,
                                            40.0f, 50.0f, 60.0f, 70.0f, 75.0f, 80.0f, 90.0f, 100.0f};

    if (!(volts > vTable[0])) return 0;
    if (volts >= vTable[NUM_POINTS - 1]) return 100;
    for (uint8_t i = 0; i < NUM_POINTS - 1; i++) {
        if (volts <= vTable[i + 1]) {
            float fraction = (volts - vTable[i]) / (vTable[i + 1] - vTable[i]);
            return static_cast<uint8_t>(socTable[i] + fraction * (socTable[i + 1] - socTable[i]) + 0.5f);
        }
    }
    return 100;
}

void onHubWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
    static bool espNowInitialized = false;

    if (event == ARDUINO_EVENT_WIFI_STA_START) {
        if (!WiFi.setSleep(false)) {
            Serial.println("[Hub] Failed to disable Wi-Fi sleep");
        }
        esp_err_t result = esp_now_init();
        if (result == ESP_OK) {
            espNowInitialized = true;
            result = esp_wifi_get_mac(WIFI_IF_STA, hubStationMac);
            if (result == ESP_OK) result = esp_now_register_recv_cb(onHubDataRecv);
        }
        if (result == ESP_OK) {
            esp_now_peer_info_t peer = {};
            memcpy(peer.peer_addr, BROADCAST_MAC, 6);
            peer.ifidx = WIFI_IF_STA;
            result = esp_now_add_peer(&peer);
        }
        portENTER_CRITICAL(&nodeSlotsMux);
        hubRadioReady = (result == ESP_OK);
        portEXIT_CRITICAL(&nodeSlotsMux);
        if (result != ESP_OK) {
            Serial.printf("[Hub] ESP-NOW initialization failed: %s\n", esp_err_to_name(result));
        }
    } else if (event == ARDUINO_EVENT_WIFI_STA_STOP && espNowInitialized) {
        portENTER_CRITICAL(&nodeSlotsMux);
        hubRadioReady = false;
        hubPairingOpen = false;
        portEXIT_CRITICAL(&nodeSlotsMux);
        esp_err_t result = esp_now_deinit();
        if (result != ESP_OK) {
            Serial.printf("[Hub] ESP-NOW shutdown failed: %s\n", esp_err_to_name(result));
        }
        espNowInitialized = false;
    } else if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
        uint8_t channel = info.wifi_sta_connected.channel;
        Serial.println("[Hub] Wi-Fi connected to access point; waiting for IP address");
        Serial.printf("[Hub] Station MAC: %s, Wi-Fi channel: %u\n", WiFi.macAddress().c_str(), channel);
    } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
        Serial.println("[Hub] Wi-Fi connected and IP address acquired");
    } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
        portENTER_CRITICAL(&nodeSlotsMux);
        hubPairingOpen = false;
        portEXIT_CRITICAL(&nodeSlotsMux);
        Serial.printf("[Hub] Wi-Fi disconnected or connection failed (reason %u)\n",
                      static_cast<unsigned>(info.wifi_sta_disconnected.reason));
    }
}

void setupHub() {
    Serial.println("[Hub] Starting");

    configTzTime(PACIFIC_TIME_ZONE, "pool.ntp.org", "time.nist.gov");
    hasLocalSensor = initSht40();
    if (!hasLocalSensor) {
        Serial.println("[Hub] SHT40 initialization failed; no local readings will be published");
    }
    hubResetStoreReady = hubPreferences.begin("hub-reset", false);
    if (hubResetStoreReady && hubPreferences.isKey("state")) {
        if (hubPreferences.getBytesLength("state") != sizeof(hubResetState) ||
            hubPreferences.getBytes("state", &hubResetState, sizeof(hubResetState)) != sizeof(hubResetState) ||
            (hubResetState.pendingMask & ~RESET_ALL_NODES) != 0) {
            hubResetStoreReady = false;
            Serial.println("[Hub] Invalid stored pairing reset state");
        }
    }
    if (!hubResetStoreReady) {
        Serial.println("[Hub] Pairing reset storage unavailable");
    }
    hubReadingStoreReady = hubReadingStore.begin("hub-last", false);
    if (!hubReadingStoreReady) {
        Serial.println("[Hub] Last reading storage unavailable");
    }
    for (uint8_t i = 0; hubReadingStoreReady && i < MAX_REMOTE_NODES; i++) {
        char key[4];
        snprintf(key, sizeof(key), "n%u", i + 1);
        StoredVersionedReading stored = {};
        size_t storedLength = hubReadingStore.getBytesLength(key);
        if (storedLength == sizeof(StoredReading)) {
            StoredReading legacy = {};
            if (hubReadingStore.getBytes(key, &legacy, sizeof(legacy)) != sizeof(legacy) ||
                legacy.magic != STORED_READING_MAGIC) continue;
            stored.packet = legacy.packet;
            stored.contactTime = legacy.contactTime;
        } else if (storedLength == sizeof(stored)) {
            if (hubReadingStore.getBytes(key, &stored, sizeof(stored)) != sizeof(stored) ||
                stored.magic != STORED_READING_VERSION_MAGIC) continue;
            if (stored.firmwareVersion[0] && !validFirmwareVersion(stored.firmwareVersion)) {
                Serial.printf("[Hub] Invalid saved firmware version for node %u\n", i + 1);
                stored.firmwareVersion[0] = '\0';
            }
        } else {
            continue;
        }
        if (stored.packet.nodeId != i + 1 || stored.packet.batteryPct > 100) {
            continue;
        }
        nodeSlots[i].packet = stored.packet;
        memcpy(nodeSlots[i].firmwareVersion, stored.firmwareVersion, sizeof(stored.firmwareVersion));
        nodeSlots[i].hasContact = true;
        nodeSlots[i].lastContactTime = static_cast<time_t>(stored.contactTime);
        nodeSlots[i].lastContactUs = esp_timer_get_time() - NODE_OFFLINE_US;
        nodeSlots[i].offlineAlertSent = true;
        Serial.printf("[Hub] Restored last reading for Node %u (stale until it reports)\n", i + 1);
    }
    interaction.onPairingRequest(openHubPairing);
    interaction.begin();
    WiFi.onEvent(onHubWiFiEvent);
    BlynkEdgent.onStateChange([]() {
        BLYNK_LOG("State: %s", BlynkEdgent.getStateName());
        switch (BlynkEdgent.getState()) {
        case Edgent::MODE_WAIT_CONFIG:
            Serial.println("[Hub] Waiting for Blynk provisioning");
            break;
        case Edgent::MODE_CONNECTING_NET:
            Serial.println("[Hub] Wi-Fi connecting");
            break;
        case Edgent::MODE_CONNECTING_CLOUD:
            Serial.println("[Hub] Connecting to Blynk");
            break;
        case Edgent::MODE_RUNNING:
            Serial.println("[Hub] Blynk connected; open a pairing window with V41 or the D0 button");
            break;
        case Edgent::MODE_ERROR:
            Serial.println("[Hub] Blynk Edgent connection error; see preceding logs");
            break;
        default:
            break;
        }
        interaction.updateIndicator();
    });
    Serial.println("[Hub] Starting Blynk Edgent");
    hubEdgentReady = BlynkEdgent.begin();
    if (!hubEdgentReady) {
        Serial.println("[Hub] Blynk Edgent initialization failed");
    }
    lastLocalSampleMs = millis() - HUB_LOCAL_INTERVAL;
    lastContactStatusPublishMs = millis() - CONTACT_STATUS_INTERVAL;
}

void loopHub() {
    if (!hubEdgentReady) {
        delay(1000);
        return;
    }
    BlynkEdgent.run();
    interaction.run();
    processHubControl();
    if (!Blynk.connected()) {
        for (String &s : lastSentContactStatus) s = "";
        return;
    }

    char versions[MAX_REMOTE_NODES][FIRMWARE_VERSION_SIZE];
    portENTER_CRITICAL(&nodeSlotsMux);
    for (uint8_t i = 0; i < MAX_REMOTE_NODES; ++i) {
        memcpy(versions[i], nodeSlots[i].firmwareVersion, sizeof(versions[i]));
    }
    portEXIT_CRITICAL(&nodeSlotsMux);
    char versionText[FIRMWARE_VERSIONS_TEXT_SIZE];
    if (!validFirmwareVersion(BLYNK_FIRMWARE_VERSION) ||
        !formatFirmwareVersions(BLYNK_FIRMWARE_VERSION, versions, versionText, sizeof(versionText))) {
        Serial.println("[Hub] Cannot format firmware versions for V15");
    } else if (lastSentFirmwareVersions != versionText) {
        Blynk.virtualWrite(V15, versionText);
        lastSentFirmwareVersions = versionText;
        Serial.printf("[Blynk] Firmware versions sent to V15: %s\n", versionText);
    }

    if (demoModeRequestPending) {
        for (String &s : lastSentContactStatus) s = "";
        demoModeRequestPending = false;
        demoMode.setEnabled(requestedDemoMode);
        restoreRealReadings = !requestedDemoMode;
        Serial.printf("[Hub] Demo mode %s\n", requestedDemoMode ? "enabled" : "disabled");
    }

    uint32_t demoNow = millis();
    if (demoMode.due(demoNow)) {
        String contact = "ONLINE " + formatLastContact(time(nullptr));
        demoMode.publishIfDue(loggedBlynk, demoNow, contact.c_str(), demoRandom);
    }

    loggedBlynk.beginGroup();

    for (uint8_t i = 0; !demoMode.enabled() && i < MAX_REMOTE_NODES; i++) {
        SensorPacket pkt;
        time_t contactTime = 0;
        int64_t contactUs = 0;
        portENTER_CRITICAL(&nodeSlotsMux);
        bool hasNewData = nodeSlots[i].hasNewData;
        bool hasContact = nodeSlots[i].hasContact;
        if (hasNewData || (restoreRealReadings && hasContact)) {
            memcpy(&pkt, &nodeSlots[i].packet, sizeof(SensorPacket));
            contactTime = nodeSlots[i].lastContactTime;
            contactUs = nodeSlots[i].lastContactUs;
        }
        if (hasNewData) {
            nodeSlots[i].hasNewData = false;
            nodeSlots[i].offlineAlertSent = false;
        }
        portEXIT_CRITICAL(&nodeSlotsMux);

        if (hasNewData || (restoreRealReadings && hasContact)) {
            Serial.printf("[Hub] Node %u report:             %.2f F, %.2f %%RH, %.2f V, %u%%\n",
                                      static_cast<unsigned>(pkt.nodeId), pkt.temperatureF, pkt.humidityPct,
                                      pkt.batteryVolts, static_cast<unsigned>(pkt.batteryPct));
            loggedBlynk.virtualWrite(i,      publishedSensorValue(pkt.temperatureF));
            loggedBlynk.virtualWrite(i + 4,  publishedSensorValue(pkt.humidityPct));
            if (hasNewData) {
                String status = formatNodeContact(
                    nodeContactIsStale(esp_timer_get_time(), contactUs), contactTime);
                loggedBlynk.virtualWrite(i + 10, status);
                lastSentContactStatus[i] = status;
            }
            loggedBlynk.virtualWrite(i + 20, pkt.batteryVolts);
            loggedBlynk.virtualWrite(i + 30, pkt.batteryPct);

            if (hasNewData && pkt.batteryVolts > 2.50f && pkt.batteryVolts < 3.40f) {
                loggedBlynk.logEvent("low_battery", String("Node ") + pkt.nodeId + " low: " + String(pkt.batteryVolts, 2) + "V");
            }
        } else if (restoreRealReadings) {
            loggedBlynk.virtualWrite(i, UNAVAILABLE_SENSOR_VALUE);
            loggedBlynk.virtualWrite(i + 4, UNAVAILABLE_SENSOR_VALUE);
            loggedBlynk.virtualWrite(i + 20, -999);
            loggedBlynk.virtualWrite(i + 30, -999);
        }
    }

    if (!demoMode.enabled() &&
        (restoreRealReadings || millis() - lastContactStatusPublishMs >= CONTACT_STATUS_INTERVAL)) {
        lastContactStatusPublishMs = millis();
        for (uint8_t i = 0; i < MAX_REMOTE_NODES; i++) {
            portENTER_CRITICAL(&nodeSlotsMux);
            bool hasContact = nodeSlots[i].hasContact;
            int64_t lastContactUs = nodeSlots[i].lastContactUs;
            time_t contactTime = nodeSlots[i].lastContactTime;
            bool offlineAlertSent = nodeSlots[i].offlineAlertSent;
            portEXIT_CRITICAL(&nodeSlotsMux);

            String status;
            if (hasContact) {
                bool stale = nodeContactIsStale(esp_timer_get_time(), lastContactUs);
                status = formatNodeContact(stale, contactTime);
                if (stale && !offlineAlertSent) {
                    bool sendAlert = false;
                    portENTER_CRITICAL(&nodeSlotsMux);
                    if (!nodeSlots[i].offlineAlertSent &&
                        nodeSlots[i].lastContactUs == lastContactUs) {
                        nodeSlots[i].offlineAlertSent = true;
                        sendAlert = true;
                    }
                    portEXIT_CRITICAL(&nodeSlotsMux);
                    if (sendAlert) {
                        loggedBlynk.logEvent("node_offline",
                                       String("Node ") + (i + 1) +
                                       " offline after " + NODE_OFFLINE_ATTEMPTS +
                                       " missed reports");
                    }
                }
            } else {
                status = "--:--";
            }
            if (restoreRealReadings || status != lastSentContactStatus[i]) {
                loggedBlynk.virtualWrite(i + 10, status);
                lastSentContactStatus[i] = status;
            }
        }

        if (restoreRealReadings || lastLocalContactTime != 0) {
            String status = formatLastContact(lastLocalContactTime);
            if (restoreRealReadings || status != lastSentContactStatus[MAX_REMOTE_NODES]) {
                loggedBlynk.virtualWrite(V14, status);
                lastSentContactStatus[MAX_REMOTE_NODES] = status;
            }
        }
    }

    if (millis() - lastLocalSampleMs >= HUB_LOCAL_INTERVAL) {
        lastLocalSampleMs = millis();
        lastLocalReading = readSht40();
        hasLocalReading = true;
        Serial.printf("[Hub] Local SHT40: %.2f F, %.2f %%RH\n",
                      lastLocalReading.temperatureF, lastLocalReading.humidityPct);
        lastLocalContactTime = time(nullptr);
        if (!demoMode.enabled()) {
            loggedBlynk.virtualWrite(V8,  publishedSensorValue(lastLocalReading.temperatureF));
            loggedBlynk.virtualWrite(V9,  publishedSensorValue(lastLocalReading.humidityPct));
            loggedBlynk.virtualWrite(V14, formatLastContact(lastLocalContactTime));
            lastSentContactStatus[MAX_REMOTE_NODES] = formatLastContact(lastLocalContactTime);
        }
    } else if (!demoMode.enabled() && restoreRealReadings) {
        loggedBlynk.virtualWrite(V8, hasLocalReading ? publishedSensorValue(lastLocalReading.temperatureF) : UNAVAILABLE_SENSOR_VALUE);
        loggedBlynk.virtualWrite(V9, hasLocalReading ? publishedSensorValue(lastLocalReading.humidityPct) : UNAVAILABLE_SENSOR_VALUE);
    }

    loggedBlynk.endGroup();
    restoreRealReadings = false;
}

constexpr uint8_t  ID_PIN_BIT0        = D1; // GPIO 2
constexpr uint8_t  ID_PIN_BIT1        = D2; // GPIO 3
constexpr uint64_t NODE_SLEEP_SECONDS = 10 * 60;
constexpr uint8_t  MAX_SEND_RETRIES   = 2;
constexpr uint32_t PAIR_DISCOVERY_TIME = 30000;
constexpr uint32_t PAIR_CHANNEL_TIME = 450;
constexpr uint32_t RESET_RESPONSE_TIME = 1000;

struct StoredHub {
    uint32_t magic;
    uint8_t mac[6];
    uint8_t channel;
    uint8_t version;
};

RTC_DATA_ATTR uint32_t rtcBootCount = 0;
RTC_DATA_ATTR uint8_t consecutiveDeliveryFailures = 0;
bool deliveryCallbackFired = false;
bool deliverySuccess = false;
portMUX_TYPE deliveryMux = portMUX_INITIALIZER_UNLOCKED;
portMUX_TYPE nodeControlMux = portMUX_INITIALIZER_UNLOCKED;
StoredHub nodeHub = {};
uint8_t nodeLocalMac[6] = {};
uint8_t nodeIdForControl = 0;
uint32_t nodePairNonce = 0;
bool nodePaired = false;
bool nodePairFound = false;
bool nodeResetReceived = false;
uint32_t nodeResetNonce = 0;
bool nodeRecoveryActive = false;
bool nodeRecoveryFound = false;
uint8_t nodeRecoveredChannel = 0;

void onNodeDataRecv(const esp_now_recv_info *info, const uint8_t *data, int len) {
    if (!info || !info->src_addr || !info->rx_ctrl || !data) return;
    if (len == sizeof(ChannelPacket)) {
        ChannelPacket response;
        memcpy(&response, data, sizeof(response));
        portENTER_CRITICAL(&nodeControlMux);
        if (nodePaired && nodeRecoveryActive && !nodeRecoveryFound &&
            channelResponseMatches(response, nodeIdForControl, nodeLocalMac,
                                   info->src_addr, nodeHub.mac, nodePairNonce) &&
            info->rx_ctrl->channel >= 1 && info->rx_ctrl->channel <= 14) {
            nodeRecoveredChannel = info->rx_ctrl->channel;
            nodeRecoveryFound = true;
        }
        portEXIT_CRITICAL(&nodeControlMux);
        return;
    }
    if (len != sizeof(ControlPacket)) return;
    ControlPacket control;
    memcpy(&control, data, sizeof(control));

    portENTER_CRITICAL(&nodeControlMux);
    if (!nodePaired && !nodePairFound &&
        pairingResponseMatches(control, nodeIdForControl, nodeLocalMac, nodePairNonce) &&
        !(info->src_addr[0] & 1) &&
        info->rx_ctrl->channel >= 1 && info->rx_ctrl->channel <= 14) {
        nodeHub.magic = CONTROL_MAGIC;
        memcpy(nodeHub.mac, info->src_addr, 6);
        nodeHub.channel = info->rx_ctrl->channel;
        nodeHub.version = 1;
        nodePairFound = true;
    } else if (nodePaired && resetRequestMatches(control, nodeIdForControl, nodeLocalMac,
                                                 info->src_addr, nodeHub.mac)) {
        nodeResetReceived = true;
        nodeResetNonce = control.nonce;
    }
    portEXIT_CRITICAL(&nodeControlMux);
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onNodeDataSent(const wifi_tx_info_t *tx_info, esp_now_send_status_t status) {
    if (!tx_info || !tx_info->des_addr || memcmp(tx_info->des_addr, nodeHub.mac, 6) != 0) return;
#else
void onNodeDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
    if (!mac_addr || memcmp(mac_addr, nodeHub.mac, 6) != 0) return;
#endif
    portENTER_CRITICAL(&deliveryMux);
    deliverySuccess = (status == ESP_NOW_SEND_SUCCESS);
    deliveryCallbackFired = true;
    portEXIT_CRITICAL(&deliveryMux);
}

uint8_t readHardwareNodeId() {
    pinMode(ID_PIN_BIT0, INPUT_PULLUP);
    pinMode(ID_PIN_BIT1, INPUT_PULLUP);
    delayMicroseconds(50);

    uint8_t bit0 = (digitalRead(ID_PIN_BIT0) == LOW) ? 1 : 0;
    uint8_t bit1 = (digitalRead(ID_PIN_BIT1) == LOW) ? 1 : 0;

    pinMode(ID_PIN_BIT0, INPUT);
    pinMode(ID_PIN_BIT1, INPUT);
    return ((bit1 << 1) | bit0) + 1;
}

void enterNodeDeepSleep(uint8_t nodeId) {
    Serial.printf("[Node %u] Sleeping for %u minutes\n", static_cast<unsigned>(nodeId),
                  static_cast<unsigned>(NODE_SLEEP_SECONDS / 60));
    Serial.flush();
    esp_wifi_stop();
    esp_sleep_enable_timer_wakeup(NODE_SLEEP_SECONDS * 1000000ULL);
    esp_deep_sleep_start();
}

bool setNodeChannel(uint8_t channel) {
    esp_err_t result = esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
    if (result != ESP_OK) {
        Serial.printf("[Node] Cannot set channel %u: %s\n", channel, esp_err_to_name(result));
        return false;
    }
    return true;
}

bool discoverHub(uint8_t nodeId, bool recovery = false) {
    wifi_country_t country = {};
    esp_err_t result = esp_wifi_get_country(&country);
    if (result != ESP_OK || country.nchan == 0) {
        Serial.printf("[Node] Cannot read Wi-Fi channel range: %s\n", esp_err_to_name(result));
        return false;
    }
    Serial.printf("[Node] Scanning %u channels (channel %u to %u)\n", country.nchan, country.schan, country.schan + country.nchan - 1);
    Serial.flush();

    ControlPacket request = {CONTROL_MAGIC, nodePairNonce, PAIR_REQUEST, nodeId, {}};
    memcpy(request.nodeMac, nodeLocalMac, 6);
    ChannelPacket channelRequest = {{CONTROL_MAGIC, nodePairNonce, CHANNEL_REQUEST, nodeId, {}}, {}, {}};
    memcpy(channelRequest.control.nodeMac, nodeLocalMac, 6);
    memcpy(channelRequest.hubMac, nodeHub.mac, 6);
    uint32_t started = millis();
    while (millis() - started < PAIR_DISCOVERY_TIME) {
        for (uint8_t offset = 0; offset < country.nchan && millis() - started < PAIR_DISCOVERY_TIME; offset++) {
            uint8_t channel = country.schan + offset;
            if (!setNodeChannel(channel)) continue;
            Serial.printf("[Node] Listening on channel %u...\n", channel);
            Serial.flush();
            uint32_t channelStarted = millis();
            do {
                result = recovery
                    ? esp_now_send(BROADCAST_MAC, reinterpret_cast<const uint8_t *>(&channelRequest), sizeof(channelRequest))
                    : esp_now_send(BROADCAST_MAC, reinterpret_cast<const uint8_t *>(&request), sizeof(request));
                if (result != ESP_OK) {
                    Serial.printf("[Node] Discovery send failed: %s\n", esp_err_to_name(result));
                }
                for (uint8_t i = 0; i < 15; i++) {
                    delay(10);
                    portENTER_CRITICAL(&nodeControlMux);
                    bool found = recovery ? nodeRecoveryFound : nodePairFound;
                    portEXIT_CRITICAL(&nodeControlMux);
                    if (found) {
                        Serial.printf("[Node] Hub found on channel %u!\n", channel);
                        return true;
                    }
                }
            } while (millis() - channelStarted < PAIR_CHANNEL_TIME &&
                     millis() - started < PAIR_DISCOVERY_TIME);
        }
    }
    Serial.println("[Node] No hub found; retrying after deep sleep");
    return false;
}

bool sendNodePacket(const uint8_t *data, size_t length) {
    for (uint8_t attempt = 0; attempt <= MAX_SEND_RETRIES; attempt++) {
        portENTER_CRITICAL(&deliveryMux);
        deliveryCallbackFired = false;
        deliverySuccess = false;
        portEXIT_CRITICAL(&deliveryMux);

        esp_err_t result = esp_now_send(nodeHub.mac, data, length);
        if (result == ESP_OK) {
            unsigned long startWait = millis();
            bool callbackFired;
            bool success;
            do {
                portENTER_CRITICAL(&deliveryMux);
                callbackFired = deliveryCallbackFired;
                success = deliverySuccess;
                portEXIT_CRITICAL(&deliveryMux);
                if (!callbackFired) delay(1);
            } while (!callbackFired && (millis() - startWait < 50));
            if (callbackFired && success) return true;
        } else {
            Serial.printf("[Node] ESP-NOW send failed: %s\n", esp_err_to_name(result));
        }
        delay(random(10, 40));
    }
    Serial.println("[Node] ESP-NOW delivery failed");
    return false;
}

void setupNode() {
    rtcBootCount++;

    uint8_t nodeId = readHardwareNodeId();
    Serial.printf("[Node %u] Starting\n", nodeId);
    Serial.printf("[Node %u] Switch config: D3=open (node), D1=%s, D2=%s\n",
                  static_cast<unsigned>(nodeId),
                  ((nodeId - 1) & 1) ? "GND" : "open",
                  ((nodeId - 1) & 2) ? "GND" : "open");
    Serial.println("[Node] D0: grounded at wake clears pairing and starts discovery");
    Serial.flush();
    Preferences preferences;
    if (!preferences.begin("node-pair", false)) {
        Serial.println("[Node] Pairing storage unavailable");
        Serial.flush();
        enterNodeDeepSleep(nodeId);
    }
    if (!handleNodePairingReset(preferences)) {
        Serial.println("[Node] Pairing reset returned false, sleeping");
        Serial.flush();
        preferences.end();
        enterNodeDeepSleep(nodeId);
    }
    Serial.println("[Node] Reading battery and SHT40");
    float battVolts = readBatteryVolts();
    if (!initSht40()) {
        Serial.println("[Node] SHT40 initialization failed; sending invalid sensor readings");
    }
    ShtReading env = readSht40();
    Serial.printf("[Node %u] SHT40: %.2f F, %.2f %%RH, Battery: %.2f V, %u%%\n",
                  static_cast<unsigned>(nodeId), env.temperatureF, env.humidityPct,
                  battVolts, static_cast<unsigned>(lipoVoltsToPercent(battVolts)));
    Serial.flush();

    if (preferences.isKey("hub")) {
        if (preferences.getBytesLength("hub") != sizeof(nodeHub) ||
            preferences.getBytes("hub", &nodeHub, sizeof(nodeHub)) != sizeof(nodeHub) ||
            nodeHub.magic != CONTROL_MAGIC || nodeHub.version != 1 ||
            nodeHub.channel < 1 || nodeHub.channel > 14 || (nodeHub.mac[0] & 1)) {
            Serial.println("[Node] Invalid stored pairing; clear node storage to re-pair");
            enterNodeDeepSleep(nodeId);
        }
        nodePaired = true;
        Serial.printf("[Node %u] Using saved hub on channel %u\n",
                      static_cast<unsigned>(nodeId), static_cast<unsigned>(nodeHub.channel));
    } else {
        Serial.printf("[Node %u] Unpaired; hub channel not yet known\n",
                      static_cast<unsigned>(nodeId));
    }

    if (!WiFi.mode(WIFI_STA)) {
        Serial.println("[Node] Failed to start Wi-Fi station");
        enterNodeDeepSleep(nodeId);
    }
    WiFi.disconnect();

    esp_err_t result = esp_wifi_get_mac(WIFI_IF_STA, nodeLocalMac);
    if (result == ESP_OK) result = esp_now_init();
    if (result == ESP_OK) result = esp_now_register_recv_cb(onNodeDataRecv);
    if (result != ESP_OK) {
        Serial.printf("[Node] ESP-NOW initialization failed: %s\n", esp_err_to_name(result));
        enterNodeDeepSleep(nodeId);
    }

    nodeIdForControl = nodeId;
    esp_now_peer_info_t broadcastPeer = {};
    memcpy(broadcastPeer.peer_addr, BROADCAST_MAC, 6);
    broadcastPeer.ifidx = WIFI_IF_STA;
    result = esp_now_add_peer(&broadcastPeer);
    if (result != ESP_OK) {
        Serial.printf("[Node] Cannot add discovery peer: %s\n", esp_err_to_name(result));
        enterNodeDeepSleep(nodeId);
    }
    if (!nodePaired) {
        consecutiveDeliveryFailures = 0;
        nodePairNonce = esp_random();
        Serial.println("[Node] Searching for a hub (up to 30 seconds)");
        Serial.flush();
        if (!discoverHub(nodeId)) enterNodeDeepSleep(nodeId);
        if (preferences.putBytes("hub", &nodeHub, sizeof(nodeHub)) != sizeof(nodeHub)) {
            Serial.println("[Node] Failed to save hub pairing");
            enterNodeDeepSleep(nodeId);
        }
        portENTER_CRITICAL(&nodeControlMux);
        nodePaired = true;
        portEXIT_CRITICAL(&nodeControlMux);
        Serial.printf("[Node %u] Paired with hub on channel %u\n",
                      static_cast<unsigned>(nodeId), static_cast<unsigned>(nodeHub.channel));
    } else if (consecutiveDeliveryFailures >= CHANNEL_RECOVERY_FAILURES) {
        consecutiveDeliveryFailures = 0;
        nodePairNonce = esp_random();
        portENTER_CRITICAL(&nodeControlMux);
        nodeRecoveryActive = true;
        nodeRecoveryFound = false;
        portEXIT_CRITICAL(&nodeControlMux);
        Serial.println("[Node] Repeated delivery failures; scanning for saved hub");
        bool found = discoverHub(nodeId, true);
        portENTER_CRITICAL(&nodeControlMux);
        nodeRecoveryActive = false;
        uint8_t recoveredChannel = nodeRecoveredChannel;
        portEXIT_CRITICAL(&nodeControlMux);
        if (found && recoveredChannel != nodeHub.channel) {
            StoredHub updated = nodeHub;
            updated.channel = recoveredChannel;
            if (preferences.putBytes("hub", &updated, sizeof(updated)) != sizeof(updated)) {
                Serial.println("[Node] Failed to save recovered hub channel; keeping old channel");
            } else {
                portENTER_CRITICAL(&nodeControlMux);
                nodeHub = updated;
                portEXIT_CRITICAL(&nodeControlMux);
                Serial.printf("[Node %u] Saved hub moved to channel %u\n",
                              static_cast<unsigned>(nodeId), static_cast<unsigned>(nodeHub.channel));
            }
        }
    }

    if (!setNodeChannel(nodeHub.channel)) enterNodeDeepSleep(nodeId);
    result = esp_now_register_send_cb(onNodeDataSent);
    if (result != ESP_OK) {
        Serial.printf("[Node] Cannot register send callback: %s\n", esp_err_to_name(result));
        enterNodeDeepSleep(nodeId);
    }

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, nodeHub.mac, 6);
    peerInfo.channel = nodeHub.channel;
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false;

    result = esp_now_add_peer(&peerInfo);
    if (result != ESP_OK) {
        Serial.printf("[Node] Cannot add hub peer: %s\n", esp_err_to_name(result));
        enterNodeDeepSleep(nodeId);
    }

    VersionedSensorPacket packet = {{
        .nodeId       = nodeId,
        .temperatureF = env.temperatureF,
        .humidityPct  = env.humidityPct,
        .batteryVolts = battVolts,
        .batteryPct   = lipoVoltsToPercent(battVolts),
        .bootCount    = rtcBootCount
    }, BLYNK_FIRMWARE_VERSION};

    bool delivered = sendNodePacket(reinterpret_cast<const uint8_t *>(&packet), sizeof(packet));
    consecutiveDeliveryFailures = deliveryFailureCount(consecutiveDeliveryFailures, delivered);
    if (delivered) {
        Serial.printf("[Node %u] Measurement acknowledged at radio level\n",
                      static_cast<unsigned>(nodeId));
    }

    uint32_t startWait = millis();
    bool resetRequested = false;
    uint32_t resetNonce = 0;
    while (millis() - startWait < RESET_RESPONSE_TIME) {
        portENTER_CRITICAL(&nodeControlMux);
        resetRequested = nodeResetReceived;
        resetNonce = nodeResetNonce;
        portEXIT_CRITICAL(&nodeControlMux);
        if (resetRequested) break;
        delay(10);
    }
    if (resetRequested) {
        if (preferences.remove("hub")) {
            ControlPacket ack = {CONTROL_MAGIC, resetNonce, RESET_ACK, nodeId, {}};
            memcpy(ack.nodeMac, nodeLocalMac, 6);
            sendNodePacket(reinterpret_cast<const uint8_t *>(&ack), sizeof(ack));
            Serial.println("[Node] Pairing cleared; open a hub pairing window to re-pair");
        } else {
            Serial.println("[Node] Failed to clear stored pairing");
        }
    }
    preferences.end();
    enterNodeDeepSleep(nodeId);
}

void setup() {
    pinMode(ROLE_PIN, INPUT_PULLUP);
    delay(100);
    isHub = digitalRead(ROLE_PIN) == LOW;

    Serial.begin(115200);
    delay(500);
    Serial.printf("[%s] Starting, firmware v%s\n", isHub ? "Hub" : "Node", BLYNK_FIRMWARE_VERSION);
    if (isHub) {
        Serial.println("[Hub] Switch config: D3=GND (hub); D1 and D2 unused");
        Serial.println("[Hub] D0: short click opens pairing; hold over 10 seconds and release before 20 to reset Blynk");
    }
    Serial.flush();

    if (isHub) {
        setupHub();
    } else {
        setupNode();
    }
}

void loop() {
    if (isHub) {
        loopHub();
    }
}