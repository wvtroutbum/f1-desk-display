#include "net.h"
#include <esp_heap_caps.h>
#include <miniz.h>   // the decompressor built into the chip's ROM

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

void SecureClient::attachBundle() {
    setCACertBundle(crt_bundle_start, crt_bundle_end - crt_bundle_start);
}

static const size_t MAX_JSON_BODY = 512 * 1024;   // OpenF1 position data grows through a race

static const char *USER_AGENT = "F1DeskDisplay/" FW_VERSION " (ESP32-S3)";

int httpGetJson(const String &url, JsonDocument &doc, const JsonDocument *filter, const char *bearerToken) {
    SecureClient client;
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
    SecureClient client;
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

// Receives a response body from HTTPClient, unzips it if it's gzip, and hands the text on.
// The 32 KB window gzip needs lives in PSRAM and is kept for the next request.
class GunzipSink : public Stream {
public:
    explicit GunzipSink(const std::function<bool(const char *, size_t)> &out) : out(out) {}
    bool complete() const { return !failed && (plain || done); }

    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t *data, size_t len) override {
        size_t i = 0;
        while (i < len && headLen < 10 && !plain) {   // gzip files start with a 10-byte header
            head[headLen++] = data[i++];
            if ((headLen == 1 && head[0] != 0x1f) || (headLen == 2 && head[1] != 0x8b)) {
                plain = true;
                out((const char *)head, headLen);
            }
            if (headLen == 10 && !plain && (head[3] || !begin())) failed = true;   // no optional fields expected
        }
        if (plain) { if (i < len) out((const char *)data + i, len - i); }
        else if (!failed && !done && i < len) inflate(data + i, len - i);
        return len;   // always take everything, so HTTPClient reads to the end
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }

private:
    const std::function<bool(const char *, size_t)> &out;
    uint8_t head[10];
    size_t headLen = 0, pos = 0;
    bool plain = false, failed = false, done = false;
    static tinfl_decompressor *state;
    static uint8_t *window;

    bool begin() {
        if (!state) state = (tinfl_decompressor *)heap_caps_malloc(sizeof(tinfl_decompressor), MALLOC_CAP_SPIRAM);
        if (!window) window = (uint8_t *)heap_caps_malloc(TINFL_LZ_DICT_SIZE, MALLOC_CAP_SPIRAM);
        if (!state || !window) return false;
        tinfl_init(state);
        return true;
    }
    void inflate(const uint8_t *in, size_t len) {
        for (;;) {
            size_t used = len, made = TINFL_LZ_DICT_SIZE - pos;
            tinfl_status st = tinfl_decompress(state, in, &used, window, window + pos, &made, TINFL_FLAG_HAS_MORE_INPUT);
            in += used;
            len -= used;
            if (made) out((const char *)window + pos, made);
            pos = (pos + made) % TINFL_LZ_DICT_SIZE;
            if (st == TINFL_STATUS_DONE) { done = true; return; }
            if (st < 0) { failed = true; return; }
            if (st == TINFL_STATUS_NEEDS_MORE_INPUT && !len) return;
        }
    }
};
tinfl_decompressor *GunzipSink::state = nullptr;
uint8_t *GunzipSink::window = nullptr;

int httpGetGzip(const String &url, const std::function<bool(const char *, size_t)> &onChunk, const char *bearerToken) {
    SecureClient client;
    client.setTimeout(15);
    HTTPClient http;
    http.setReuse(false);
    http.setTimeout(15000);
    http.setUserAgent(USER_AGENT);
    http.setAcceptEncoding("gzip");   // servers only compress for HTTP/1.1, so no useHTTP10 here
    if (!http.begin(client, url)) return -1;
    if (bearerToken && *bearerToken) http.addHeader("Authorization", String("Bearer ") + bearerToken);
    int code = http.GET();
    if (code == HTTP_CODE_OK) {
        GunzipSink sink(onChunk);
        int got = http.writeToStream(&sink);
        if (got < 0) code = got;
        else if (!sink.complete()) code = -4;
    }
    http.end();
    return code;
}

int httpPostFormJson(const String &url, const String &body, JsonDocument &doc) {
    SecureClient client;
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
