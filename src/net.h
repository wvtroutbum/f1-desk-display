#pragma once
// HTTPS helpers. Every request verifies the server certificate against the
// root-certificate bundle built into the ESP32 core.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <functional>

// ArduinoJson allocator that puts parsed documents in the 8 MB PSRAM instead of internal RAM.
struct PsramAllocator : ArduinoJson::Allocator {
    void *allocate(size_t n) override;
    void deallocate(void *p) override;
    void *reallocate(void *p, size_t n) override;
    static PsramAllocator *instance();
};

// HTTPS client that checks servers against the built-in root-certificate bundle on every
// connection. arduino-esp32 3.3's stop() wipes the bundle hook but keeps the "use bundle" flag,
// so a plain NetworkClientSecure fails its second connection ("No CA Chain is set") — which is
// exactly what following a redirect does, e.g. GitHub release downloads.
class SecureClient : public NetworkClientSecure {
public:
    SecureClient() { attachBundle(); }
    using NetworkClientSecure::connect;
    int connect(const char *host, uint16_t port, int32_t timeout) override {
        attachBundle();
        return NetworkClientSecure::connect(host, port, timeout);
    }
    int connect(IPAddress ip, uint16_t port, int32_t timeout) override {
        attachBundle();
        return NetworkClientSecure::connect(ip, port, timeout);
    }

private:
    void attachBundle();
};

// GET a JSON document. `filter` keeps only the fields we need so big responses stay small.
// Returns the HTTP status (200 on success), or a negative number on connection errors.
int httpGetJson(const String &url, JsonDocument &doc, const JsonDocument *filter = nullptr,
                const char *bearerToken = nullptr);

// GET and stream the body through `onChunk` (used for RSS). Return false from onChunk to stop early.
int httpGetStream(const String &url, const std::function<bool(const char *, size_t)> &onChunk);

// Same, but asks for a gzip-compressed response and unzips it on the way: about 12x less to
// download for OpenF1's bulky JSON. Returns a negative number if the body didn't arrive whole.
int httpGetGzip(const String &url, const std::function<bool(const char *, size_t)> &onChunk,
                const char *bearerToken = nullptr);

// POST a form (application/x-www-form-urlencoded) and parse a JSON reply.
int httpPostFormJson(const String &url, const String &body, JsonDocument &doc);

String urlEncode(const String &s);
