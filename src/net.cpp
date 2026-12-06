#include "net.h"
#include <esp_heap_caps.h>

extern const uint8_t crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

void *PsramAllocator::allocate(size_t n) {
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
    return p ? p : malloc(n);
}
void PsramAllocator::deallocate(void *p) { heap_caps_free(p); }
void *PsramAllocator::reallocate(void *p, size_t n) {
    void *r = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM);
    return r ? r : realloc(p, n);
}
PsramAllocator *PsramAllocator::instance() {
    static PsramAllocator a;
    return &a;
}

void netAttachCertBundle(NetworkClientSecure &client) {
    client.setCACertBundle(crt_bundle_start, crt_bundle_end - crt_bundle_start);
}

static const size_t MAX_JSON_BODY = 512 * 1024;   // OpenF1 position data grows through a race

static const char *USER_AGENT = "F1DeskDisplay/" FW_VERSION " (ESP32-S3)";

int httpGetJson(const String &url, JsonDocument &doc, const JsonDocument *filter, const char *bearerToken) {
    NetworkClientSecure client;
    netAttachCertBundle(client);
    client.setTimeout(15);
    HTTPClient http;
    http.useHTTP10(true);  // no chunked encoding, so the body can be parsed straight off the stream
    http.setTimeout(15000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent(USER_AGENT);
    if (!http.begin(client, url)) return -1;
    http.addHeader("Accept", "application/json");
    if (bearerToken && *bearerToken) http.addHeader("Authorization", String("Bearer ") + bearerToken);

    int code = http.GET();
    if (code == HTTP_CODE_OK) {
        // Read the whole body into PSRAM first, in chunks, then parse it. Handing the TLS
        // stream straight to the parser reads it a byte at a time, and on arduino-esp32 3.3
        // that cut off larger responses (Jolpica results/calendar, OpenF1 laps/position).
        const int expected = http.getSize();   // -1 when the server just closes at the end
        size_t cap = expected > 0 ? expected + 1 : 16384, len = 0;
        char *body = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
        NetworkClient *s = http.getStreamPtr();
        uint32_t lastData = millis();
        while (body && (expected < 0 || (int)len < expected) && (http.connected() || s->available())) {
            int n = s->available();
            if (n <= 0) {
                if (millis() - lastData > 10000) break;
                delay(2);
                continue;
            }
            if (len + n + 1 > cap) {
                if (cap >= MAX_JSON_BODY) { log_w("Body over %u bytes for %s", MAX_JSON_BODY, url.c_str()); break; }
                size_t newCap = min((size_t)MAX_JSON_BODY, max(cap * 2, len + n + 1));
                char *grown = (char *)heap_caps_realloc(body, newCap, MALLOC_CAP_SPIRAM);
                if (!grown) break;
                body = grown;
                cap = newCap;
            }
            n = s->readBytes(body + len, min((size_t)n, cap - len - 1));
            if (n > 0) { len += n; lastData = millis(); }
        }
        if (!body) {
            code = -3;
        } else {
            DeserializationError err = filter
                ? deserializeJson(doc, body, len, DeserializationOption::Filter(*filter))
                : deserializeJson(doc, body, len);
            if (err) {
                log_w("JSON error %s (%u of %d bytes) for %s", err.c_str(), (unsigned)len, expected, url.c_str());
                code = -2;
            }
            heap_caps_free(body);
        }
    } else if (code == 404) {
        log_d("HTTP 404 for %s", url.c_str());   // "nothing here yet"; callers report it if it matters
    } else {
        log_w("HTTP %d for %s", code, url.c_str());
    }
    http.end();
    return code;
}

int httpGetStream(const String &url, const std::function<bool(const char *, size_t)> &onChunk) {
    NetworkClientSecure client;
    netAttachCertBundle(client);
    client.setTimeout(15);
    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(15000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent(USER_AGENT);
    if (!http.begin(client, url)) return -1;
    int code = http.GET();
    if (code == HTTP_CODE_OK) {
        NetworkClient *s = http.getStreamPtr();
        static char buf[1024];
        uint32_t lastData = millis();
        while (http.connected() || s->available()) {
            int n = s->available();
            if (n > 0) {
                n = s->readBytes(buf, min(n, (int)sizeof(buf)));
                lastData = millis();
                if (!onChunk(buf, n)) break;
            } else {
                if (millis() - lastData > 10000) break;
                delay(5);
            }
        }
    }
    http.end();
    return code;
}

int httpPostFormJson(const String &url, const String &body, JsonDocument &doc) {
    NetworkClientSecure client;
    netAttachCertBundle(client);
    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(15000);
    http.setUserAgent(USER_AGENT);
    if (!http.begin(client, url)) return -1;
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    http.addHeader("Accept", "application/json");
    int code = http.POST(body);
    if (code == HTTP_CODE_OK && deserializeJson(doc, http.getStream())) code = -2;
    http.end();
    return code;
}

String urlEncode(const String &s) {
    static const char *hex = "0123456789ABCDEF";
    String out;
    out.reserve(s.length() * 3);
    for (size_t i = 0; i < s.length(); i++) {
        uint8_t c = s[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}
