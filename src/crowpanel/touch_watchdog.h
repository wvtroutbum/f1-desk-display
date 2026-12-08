#pragma once
// Recovers a GT911 touch controller that stops answering on I2C.
// Both boards poll the controller and retry every second; if it stays silent for 10 s this asks
// for a hardware reset of the controller (the same pulse it gets at power-on), at most every 30 s.
#include <Arduino.h>

struct TouchWatchdog {
    uint32_t failingSince = 0;
    uint32_t lastReset = 0;
    bool silent = false;   // logged "not answering", waiting to log "back"

    // Call when a read fails. Returns true when the caller should reset the controller now.
    bool failed(uint32_t now) {
        if (!failingSince) failingSince = now ? now : 1;
        if (now - failingSince < 10000) return false;
        if (!silent) {
            silent = true;
            Serial.println("[touch] controller not answering for 10 s");
        }
        if (lastReset && now - lastReset < 30000) return false;
        lastReset = now;
        Serial.println("[touch] resetting the touch controller");
        return true;
    }

    // Call when a read succeeds.
    void ok() {
        if (silent) Serial.println("[touch] controller answering again");
        silent = false;
        failingSince = 0;
    }
};
