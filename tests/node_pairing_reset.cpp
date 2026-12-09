#include <cassert>
#include "Arduino.h"
#include "node_pairing_reset.h"

TestSerial Serial;
uint32_t nowMs = 0;
uint32_t releaseMs = 0;
uint32_t adcMillivolts = 0;
int lastPinMode = INPUT;

void pinMode(int, int mode) { lastPinMode = mode; }
void delay(uint32_t ms) { nowMs += ms; }
uint32_t millis() { return nowMs; }
int digitalRead(int) { return nowMs < releaseMs ? LOW : HIGH; }
void analogSetAttenuation(int) {}
uint32_t analogReadMilliVolts(int) { return adcMillivolts; }

void startScenario(uint32_t release, uint32_t voltage) {
    nowMs = 0;
    releaseMs = release;
    adcMillivolts = voltage;
    lastPinMode = INPUT;
}

int main() {
    Preferences normal;
    startScenario(0, 0);
    assert(handleNodePairingReset(normal));
    assert(normal.hasHub && normal.removals == 0 && lastPinMode == INPUT);

    Preferences divider;
    startScenario(30000, 1600);
    assert(handleNodePairingReset(divider));
    assert(divider.hasHub && divider.removals == 0 && nowMs < 1000);

    Preferences grounded;
    startScenario(30000, 0);
    assert(handleNodePairingReset(grounded));
    assert(!grounded.hasHub && grounded.removals == 1 && lastPinMode == INPUT);
    assert(nowMs < 1000 && nowMs < releaseMs);

    Preferences brief;
    startScenario(50, 0);
    assert(handleNodePairingReset(brief));
    assert(brief.hasHub && brief.removals == 0);

    Preferences belowThreshold;
    startScenario(30000, 249);
    assert(handleNodePairingReset(belowThreshold));
    assert(!belowThreshold.hasHub);

    Preferences atThreshold;
    startScenario(30000, 250);
    assert(handleNodePairingReset(atThreshold));
    assert(atThreshold.hasHub && atThreshold.removals == 0);

    Preferences failure;
    failure.removeSucceeds = false;
    startScenario(12000, 0);
    assert(!handleNodePairingReset(failure));
    assert(failure.hasHub && failure.removals == 1);

    Preferences unpaired;
    unpaired.hasHub = false;
    startScenario(30000, 0);
    assert(handleNodePairingReset(unpaired));
    assert(unpaired.removals == 0 && nowMs == 0);
}
