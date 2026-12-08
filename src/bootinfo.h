#pragma once
// Why did the display last restart? Read once at boot, kept in flash (last few restarts),
// printed on the serial log and shown on screen, so a restart nobody was watching still
// tells us whether it was a crash, a freeze (watchdog), a power dip (brownout) or a plain
// power-on (unplugged, or the cable/supply dropped out completely).

#include <Arduino.h>

constexpr int BOOT_HISTORY = 5;

struct BootRecord {
    uint8_t  reason;        // esp_reset_reason_t
    uint32_t when;          // epoch seconds of the restart, 0 until the clock is known
    char     version[16];   // firmware that was starting
    char     crash[112];    // crash snapshot: "task @ PC | backtrace", empty if none
};

void bootInfoInit();        // call first in setup(): reads the reason, saves it, logs history
void bootInfoTick();        // call from loop(): stamps the restart time once the clock is set

bool bootUnexpected(uint8_t reason);       // crash, watchdog or power trouble
const char *bootReasonText(uint8_t reason);   // "Crash", "Power dip (brownout)", ...
const char *bootReasonShort(uint8_t reason);  // "CRASH", "BROWNOUT", ... for tiny screens
const BootRecord &bootLast();               // this boot's record
String bootSummary();       // "Crash · Dec 7, 4:51 PM · 2 unexpected of last 5" style line
