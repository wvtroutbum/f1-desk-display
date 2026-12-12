#include "peers.h"
#include <WiFi.h>
#include <WiFiUdp.h>

static const uint16_t PORT = 47311;
static const uint32_t HELLO_EVERY_MS = 5000;
static const uint32_t PEER_TIMEOUT_MS = 40000;     // a display silent this long stops counting (Wi-Fi drops some broadcasts)
static const uint32_t LISTEN_FIRST_MS = 7000;      // after joining Wi-Fi, hear the others before using OpenF1
static const uint32_t BUSY_FOR_MS = 90000;         // "using OpenF1" lasts this long after a request

static WiFiUDP udp;
static bool listening = false;
static uint32_t myId = 0;
static uint32_t lastHello = 0, lastUse = 0, listeningSince = 0;

struct Peer { uint32_t id, seenAt; bool busy; };
static Peer peers[8];

static bool busy() { return lastUse && millis() - lastUse < BUSY_FOR_MS; }

void peersNoteOpenF1Use() { lastUse = millis() | 1; }

bool peersSettled() {
    if (WiFi.status() != WL_CONNECTED) return true;   // nothing to coordinate with
    return listeningSince && millis() - listeningSince >= LISTEN_FIRST_MS;
}

int peersOpenF1Share() {
    int n = busy() ? 1 : 0;
    for (auto &p : peers)
        if (p.id && p.busy && millis() - p.seenAt < PEER_TIMEOUT_MS) n++;
    return n < 1 ? 1 : n;
}

void peersTick() {
    if (WiFi.status() != WL_CONNECTED) {
        if (listening) { udp.stop(); listening = false; }
        return;
    }
    if (!listening) {
        if (!myId) {
            uint8_t mac[6];
            WiFi.macAddress(mac);
            myId = (uint32_t)mac[2] << 24 | mac[3] << 16 | mac[4] << 8 | mac[5];
            if (!myId) myId = esp_random() | 1;
        }
        listening = udp.begin(PORT);
        if (!listening) return;
        listeningSince = millis() | 1;
    }
    // Read every hello that has arrived: "F1DESK 1 <id hex> <busy 0/1>"
    for (int size; (size = udp.parsePacket()) > 0;) {
        char buf[48];
        int n = udp.read((uint8_t *)buf, sizeof(buf) - 1);
        if (n <= 0) continue;
        buf[n] = 0;
        unsigned id = 0, b = 0, ver = 0;
        if (sscanf(buf, "F1DESK %u %x %u", &ver, &id, &b) != 3 || ver != 1 || !id || id == myId) continue;
        Peer *slot = nullptr;
        for (auto &p : peers) if (p.id == id) slot = &p;
        if (!slot) {   // new display, or reuse the stalest slot
            slot = &peers[0];
            for (auto &p : peers) if (!p.id || p.seenAt < slot->seenAt) slot = &p;
            if (!slot->id || millis() - slot->seenAt >= PEER_TIMEOUT_MS)
                Serial.printf("[peers] found another display (%08x)\n", id);
        }
        *slot = {id, millis(), b != 0};
    }
    if (millis() - lastHello >= HELLO_EVERY_MS) {
        lastHello = millis();
        char msg[48];
        int n = snprintf(msg, sizeof(msg), "F1DESK 1 %08x %d", (unsigned)myId, busy() ? 1 : 0);
        if (udp.beginPacket(IPAddress(255, 255, 255, 255), PORT)) {
            udp.write((const uint8_t *)msg, n);
            udp.endPacket();
        }
    }
}
