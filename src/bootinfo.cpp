#include "bootinfo.h"
#include <Preferences.h>
#include <esp_system.h>
#include <esp_core_dump.h>
#include <time.h>

static BootRecord hist[BOOT_HISTORY];   // [0] = this boot, then older ones
static bool stamped = false;

static void save() {
    Preferences p;
    if (!p.begin("bootinfo", false)) return;
    p.putBytes("hist", hist, sizeof(hist));
    p.end();
}

bool bootUnexpected(uint8_t r) {
    switch (r) {
        case ESP_RST_PANIC: case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT:
        case ESP_RST_BROWNOUT: case ESP_RST_PWR_GLITCH: case ESP_RST_CPU_LOCKUP:
            return true;
        default:
            return false;
    }
}

const char *bootReasonText(uint8_t r) {
    switch (r) {
        case ESP_RST_POWERON:    return "Power on (plugged in, or power cut out)";
        case ESP_RST_EXT:        return "Reset button";
        case ESP_RST_SW:         return "Restart by the software (update)";
        case ESP_RST_PANIC:      return "Crash";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:        return "Froze (watchdog restart)";
        case ESP_RST_DEEPSLEEP:  return "Woke from sleep";
        case ESP_RST_BROWNOUT:   return "Power dip (brownout)";
        case ESP_RST_USB:        return "USB reset (flashing or serial)";
        case ESP_RST_PWR_GLITCH: return "Power glitch";
        case ESP_RST_CPU_LOCKUP: return "Crash (CPU lockup)";
        default:                 return "Unknown";
    }
}

const char *bootReasonShort(uint8_t r) {
    switch (r) {
        case ESP_RST_POWERON:    return "POWER-ON";
        case ESP_RST_EXT:        return "RESET-BTN";
        case ESP_RST_SW:         return "SW-RESTART";
        case ESP_RST_PANIC:
        case ESP_RST_CPU_LOCKUP: return "CRASH";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:        return "WATCHDOG";
        case ESP_RST_BROWNOUT:
        case ESP_RST_PWR_GLITCH: return "BROWNOUT";
        case ESP_RST_USB:        return "USB";
        default:                 return "UNKNOWN";
    }
}

const BootRecord &bootLast() { return hist[0]; }

static String whenText(uint32_t t) {
    if (!t) return "time unknown";
    time_t tt = t;
    struct tm tm;
    localtime_r(&tt, &tm);
    char buf[32];
    strftime(buf, sizeof(buf), "%b %e, %l:%M %p", &tm);
    String s(buf);
    s.replace("  ", " ");
    return s;
}

void bootInfoInit() {
    {
        Preferences p;
        if (p.begin("bootinfo", true)) {
            if (p.getBytesLength("hist") == sizeof(hist)) p.getBytes("hist", hist, sizeof(hist));
            p.end();
        }
    }
    memmove(&hist[1], &hist[0], sizeof(BootRecord) * (BOOT_HISTORY - 1));
    BootRecord &b = hist[0];
    memset(&b, 0, sizeof(b));
    b.reason = (uint8_t)esp_reset_reason();
    strlcpy(b.version, FW_VERSION, sizeof(b.version));

    // After a crash the chip writes a snapshot to the "coredump" flash partition. Keep the
    // useful part (task, crash address, backtrace) and erase it so the next crash is fresh.
    // Decode the addresses with the release's .elf:  xtensa-esp32s3-elf-addr2line -pfiaC -e firmware.elf 0x...
    if (esp_core_dump_image_check() == ESP_OK) {
        esp_core_dump_summary_t *s = (esp_core_dump_summary_t *)calloc(1, sizeof(esp_core_dump_summary_t));
        if (s && esp_core_dump_get_summary(s) == ESP_OK) {
            int n = snprintf(b.crash, sizeof(b.crash), "%.15s @ 0x%08lx |", s->exc_task, (unsigned long)s->exc_pc);
#if CONFIG_IDF_TARGET_ARCH_RISCV   // ESP32-P4: no backtrace in the summary; keep return address and cause
            snprintf(b.crash + n, sizeof(b.crash) - n, " ra 0x%08lx cause %lu", (unsigned long)s->ex_info.ra,
                     (unsigned long)s->ex_info.mcause);
#else
            for (uint32_t i = 0; i < s->exc_bt_info.depth && i < 16 && n > 0 && n < (int)sizeof(b.crash) - 11; i++)
                n += snprintf(b.crash + n, sizeof(b.crash) - n, " 0x%08lx", (unsigned long)s->exc_bt_info.bt[i]);
#endif
        }
        free(s);
        esp_core_dump_image_erase();
    }

    // A software restart or crash keeps the clock running, so the time is often known already.
    time_t now = time(nullptr);
    if (now > 1700000000) { b.when = now - millis() / 1000; stamped = true; }
    save();

    Serial.printf("[boot] v%s restarted because: %s\n", FW_VERSION, bootReasonText(b.reason));
    if (b.crash[0]) Serial.printf("[boot] crash snapshot: %s\n", b.crash);
    for (int i = 1; i < BOOT_HISTORY; i++) {
        const BootRecord &h = hist[i];
        if (!h.version[0]) break;
        Serial.printf("[boot] earlier: %s | %s | v%s%s%s\n", whenText(h.when).c_str(), bootReasonText(h.reason),
                      h.version, h.crash[0] ? " | " : "", h.crash);
    }
}

void bootInfoTick() {
    if (stamped) return;
    time_t now = time(nullptr);
    if (now < 1700000000) return;
    hist[0].when = now - millis() / 1000;
    stamped = true;
    save();
    Serial.printf("[boot] restart time: %s\n", whenText(hist[0].when).c_str());
}

String bootSummary() {
    const BootRecord &b = hist[0];
    String s = String(bootReasonText(b.reason)) + " · " + whenText(b.when);
    int bad = 0, total = 0;
    for (auto &h : hist) if (h.version[0]) { total++; if (bootUnexpected(h.reason)) bad++; }
    if (bad) s += " · " + String(bad) + " crash/power " + (bad == 1 ? "restart" : "restarts") + " in last " + total;
    return s;
}
