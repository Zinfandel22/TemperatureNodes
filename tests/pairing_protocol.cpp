#include "shared_protocol.h"
#include "hub/FirmwareVersions.h"
#include <cassert>

int main() {
    const uint8_t node[6] = {2, 1, 2, 3, 4, 5};
    const uint8_t other[6] = {2, 1, 2, 3, 4, 6};
    const uint8_t hub[6] = {4, 1, 2, 3, 4, 5};
    ControlPacket packet = {CONTROL_MAGIC, 42, PAIR_REQUEST, 2, {}};
    memcpy(packet.nodeMac, node, sizeof(node));

    assert(controlFromNode(packet, node));
    assert(!controlFromNode(packet, other));
    packet.magic = 0;
    assert(!controlFromNode(packet, node));
    packet.magic = CONTROL_MAGIC;
    packet.nodeId = 0;
    assert(!controlFromNode(packet, node));
    packet.nodeId = 5;
    assert(!controlFromNode(packet, node));

    packet.nodeId = 2;
    packet.type = PAIR_RESPONSE;
    assert(pairingResponseMatches(packet, 2, node, 42));
    assert(!pairingResponseMatches(packet, 2, node, 43));
    assert(!pairingResponseMatches(packet, 1, node, 42));
    assert(!pairingResponseMatches(packet, 2, other, 42));
    packet.type = PAIR_REQUEST;
    assert(!pairingResponseMatches(packet, 2, node, 42));

    packet.type = RESET_PAIRING;
    assert(resetRequestMatches(packet, 2, node, hub, hub));
    assert(!resetRequestMatches(packet, 2, node, other, hub));
    assert(!resetRequestMatches(packet, 2, other, hub, hub));
    assert(!resetRequestMatches(packet, 1, node, hub, hub));
    packet.type = RESET_ACK;
    assert(!resetRequestMatches(packet, 2, node, hub, hub));
    packet.type = RESET_PAIRING;
    packet.magic = 0;
    assert(!resetRequestMatches(packet, 2, node, hub, hub));

    ChannelPacket channel = {{CONTROL_MAGIC, 42, CHANNEL_REQUEST, 2, {}}, {}, {}};
    memcpy(channel.control.nodeMac, node, sizeof(node));
    memcpy(channel.hubMac, hub, sizeof(hub));
    assert(channelRequestMatches(channel, node, hub));
    assert(!channelRequestMatches(channel, other, hub));
    assert(!channelRequestMatches(channel, node, other));
    channel.control.nodeId = 0;
    assert(!channelRequestMatches(channel, node, hub));
    channel.control.nodeId = 2;
    channel.control.type = CHANNEL_RESPONSE;
    assert(!channelRequestMatches(channel, node, hub));
    assert(channelResponseMatches(channel, 2, node, hub, hub, 42));
    assert(!channelResponseMatches(channel, 2, node, hub, hub, 43));
    assert(!channelResponseMatches(channel, 1, node, hub, hub, 42));
    assert(!channelResponseMatches(channel, 2, other, hub, hub, 42));
    assert(!channelResponseMatches(channel, 2, node, other, hub, 42));
    assert(!channelResponseMatches(channel, 2, node, hub, other, 42));
    channel.control.magic = 0;
    assert(!channelResponseMatches(channel, 2, node, hub, hub, 42));

    uint8_t failures = 0;
    for (unsigned i = 1; i <= CHANNEL_RECOVERY_FAILURES; ++i) {
        failures = deliveryFailureCount(failures, false);
        assert(failures == i);
    }
    assert(deliveryFailureCount(failures, false) == CHANNEL_RECOVERY_FAILURES);
    assert(deliveryFailureCount(failures, true) == 0);

    SensorPacket legacy = {2, 70.0f, 50.0f, 3.8f, 80, 10};
    SensorPacket decoded = {};
    char version[FIRMWARE_VERSION_SIZE] = {};
    assert(decodeSensorPacket(reinterpret_cast<const uint8_t *>(&legacy), sizeof(legacy), decoded, version));
    assert(decoded.nodeId == 2 && decoded.temperatureF == 70.0f && version[0] == '\0');

    VersionedSensorPacket updated = {legacy, "1.0.1"};
    assert(decodeSensorPacket(reinterpret_cast<const uint8_t *>(&updated), sizeof(updated), decoded, version));
    assert(decoded.nodeId == 2 && strcmp(version, "1.0.1") == 0);
    memset(updated.firmwareVersion, 'x', sizeof(updated.firmwareVersion));
    assert(decodeSensorPacket(reinterpret_cast<const uint8_t *>(&updated), sizeof(updated), decoded, version));
    assert(version[0] == '\0');
    memcpy(updated.firmwareVersion, "bad | version", 14);
    assert(decodeSensorPacket(reinterpret_cast<const uint8_t *>(&updated), sizeof(updated), decoded, version));
    assert(version[0] == '\0');
    assert(!decodeSensorPacket(reinterpret_cast<const uint8_t *>(&updated), sizeof(updated) - 1, decoded, version));

    char versions[MAX_REMOTE_NODES][FIRMWARE_VERSION_SIZE] = {"1.0.1", "1.0.0", "", ""};
    char output[FIRMWARE_VERSIONS_TEXT_SIZE];
    assert(formatFirmwareVersions("1.0.1", versions, output, sizeof(output)));
    assert(strcmp(output, "Hub: 1.0.1 | N1: 1.0.1 | N2: 1.0.0 | N3: Unknown | N4: Unknown") == 0);
    for (auto &v : versions) memcpy(v, "123456789012345", FIRMWARE_VERSION_SIZE);
    assert(formatFirmwareVersions("123456789012345", versions, output, sizeof(output)));
    assert(!formatFirmwareVersions("1.0.1", versions, output, 10));
    return 0;
}
