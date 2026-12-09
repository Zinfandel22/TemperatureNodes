#pragma once

#include <stdio.h>
#include "shared_protocol.h"

constexpr size_t FIRMWARE_VERSIONS_TEXT_SIZE = 5 * (FIRMWARE_VERSION_SIZE - 1) + 35;

inline bool formatFirmwareVersions(const char *hubVersion,
                                   const char versions[MAX_REMOTE_NODES][FIRMWARE_VERSION_SIZE],
                                   char *output, size_t size) {
    int written = snprintf(output, size, "Hub: %s | N1: %s | N2: %s | N3: %s | N4: %s",
                           hubVersion, versions[0][0] ? versions[0] : "Unknown",
                           versions[1][0] ? versions[1] : "Unknown",
                           versions[2][0] ? versions[2] : "Unknown",
                           versions[3][0] ? versions[3] : "Unknown");
    return written >= 0 && static_cast<size_t>(written) < size;
}
