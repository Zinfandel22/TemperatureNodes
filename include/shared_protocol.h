#pragma once
#include <stdint.h>
#include <string.h>

constexpr uint32_t CONTROL_MAGIC = 0x544E5031;
constexpr uint8_t MAX_REMOTE_NODES = 4;
constexpr uint8_t CHANNEL_RECOVERY_FAILURES = 3;
constexpr size_t FIRMWARE_VERSION_SIZE = 16;

constexpr uint8_t deliveryFailureCount(uint8_t failures, bool delivered) {
    return delivered ? 0 : (failures < CHANNEL_RECOVERY_FAILURES ? failures + 1 : failures);
}

enum ControlType : uint8_t {
    PAIR_REQUEST = 1,
    PAIR_RESPONSE,
    RESET_PAIRING,
    RESET_ACK,
    CHANNEL_REQUEST,
    CHANNEL_RESPONSE
};

struct ControlPacket {
    uint32_t magic;
    uint32_t nonce;
    uint8_t type;
    uint8_t nodeId;
    uint8_t nodeMac[6];
};

struct ChannelPacket {
    ControlPacket control;
    uint8_t hubMac[6];
    uint8_t reserved[6];
};

inline bool controlFromNode(const ControlPacket &packet, const uint8_t *sourceMac) {
    return packet.magic == CONTROL_MAGIC && packet.nodeId >= 1 &&
           packet.nodeId <= MAX_REMOTE_NODES && memcmp(packet.nodeMac, sourceMac, 6) == 0;
}

inline bool channelRequestMatches(const ChannelPacket &packet, const uint8_t *sourceMac,
                                  const uint8_t *hubMac) {
    return packet.control.type == CHANNEL_REQUEST &&
           controlFromNode(packet.control, sourceMac) &&
           memcmp(packet.hubMac, hubMac, 6) == 0;
}

inline bool channelResponseMatches(const ChannelPacket &packet, uint8_t nodeId,
                                   const uint8_t *nodeMac, const uint8_t *sourceMac,
                                   const uint8_t *hubMac, uint32_t nonce) {
    return packet.control.magic == CONTROL_MAGIC && packet.control.type == CHANNEL_RESPONSE &&
           packet.control.nodeId == nodeId && packet.control.nonce == nonce &&
           memcmp(packet.control.nodeMac, nodeMac, 6) == 0 &&
           memcmp(packet.hubMac, hubMac, 6) == 0 && memcmp(sourceMac, hubMac, 6) == 0;
}

inline bool pairingResponseMatches(const ControlPacket &packet, uint8_t nodeId,
                                   const uint8_t *nodeMac, uint32_t nonce) {
    return packet.magic == CONTROL_MAGIC && packet.type == PAIR_RESPONSE &&
           packet.nodeId == nodeId && packet.nonce == nonce &&
           memcmp(packet.nodeMac, nodeMac, 6) == 0;
}

inline bool resetRequestMatches(const ControlPacket &packet, uint8_t nodeId,
                                const uint8_t *nodeMac, const uint8_t *sourceMac,
                                const uint8_t *hubMac) {
    return packet.magic == CONTROL_MAGIC && packet.type == RESET_PAIRING &&
           packet.nodeId == nodeId && memcmp(packet.nodeMac, nodeMac, 6) == 0 &&
           memcmp(sourceMac, hubMac, 6) == 0;
}

// ESP-NOW Protocol packet structure
struct SensorPacket {
    uint8_t  nodeId;           // Node ID (1-4)
    float    temperatureF;     // Temperature in Fahrenheit
    float    humidityPct;      // Relative humidity percentage
    float    batteryVolts;     // Battery voltage
    uint8_t  batteryPct;       // Battery percentage calculated by the node (0-100)
    uint32_t bootCount;        // Boot counter for diagnostics
};

struct VersionedSensorPacket {
    SensorPacket reading;
    char firmwareVersion[FIRMWARE_VERSION_SIZE];
};

inline bool validFirmwareVersion(const char *version) {
    for (size_t i = 0; i < FIRMWARE_VERSION_SIZE; ++i) {
        char c = version[i];
        if (c == '\0') return i != 0;
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
              (c >= 'a' && c <= 'z') || c == '.' || c == '-' || c == '+')) return false;
    }
    return false;
}

inline bool decodeSensorPacket(const uint8_t *data, size_t length, SensorPacket &reading,
                               char (&version)[FIRMWARE_VERSION_SIZE]) {
    version[0] = '\0';
    if (length == sizeof(SensorPacket)) {
        memcpy(&reading, data, sizeof(reading));
    } else if (length == sizeof(VersionedSensorPacket)) {
        VersionedSensorPacket packet;
        memcpy(&packet, data, sizeof(packet));
        reading = packet.reading;
        if (validFirmwareVersion(packet.firmwareVersion)) {
            memcpy(version, packet.firmwareVersion, sizeof(version));
        }
    } else {
        return false;
    }
    return true;
}

// Ensure packet structure doesn't have padding issues
static_assert(sizeof(SensorPacket) <= 250, "SensorPacket too large for ESP-NOW");
static_assert(sizeof(VersionedSensorPacket) <= 250, "VersionedSensorPacket too large for ESP-NOW");
static_assert(sizeof(ControlPacket) != sizeof(SensorPacket), "ESP-NOW packet sizes must differ");
static_assert(sizeof(ChannelPacket) != sizeof(SensorPacket) &&
              sizeof(ChannelPacket) != sizeof(ControlPacket), "ESP-NOW packet sizes must differ");
static_assert(sizeof(VersionedSensorPacket) != sizeof(SensorPacket) &&
              sizeof(VersionedSensorPacket) != sizeof(ControlPacket) &&
              sizeof(VersionedSensorPacket) != sizeof(ChannelPacket), "ESP-NOW packet sizes must differ");
