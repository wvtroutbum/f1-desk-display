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

void netAttachCertBundle(NetworkClientSecure &client);

// GET a JSON document. `filter` keeps only the fields we need so big responses stay small.
// Returns the HTTP status (200 on success), or a negative number on connection errors.
int httpGetJson(const String &url, JsonDocument &doc, const JsonDocument *filter = nullptr,
                const char *bearerToken = nullptr);

// GET and stream the body through `onChunk` (used for RSS). Return false from onChunk to stop early.
int httpGetStream(const String &url, const std::function<bool(const char *, size_t)> &onChunk);

// POST a form (application/x-www-form-urlencoded) and parse a JSON reply.
int httpPostFormJson(const String &url, const String &body, JsonDocument &doc);

String urlEncode(const String &s);
