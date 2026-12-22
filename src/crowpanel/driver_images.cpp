// Driver photo and car picture: download PNGs from F1's image server, decode to ARGB8888 in PSRAM.
// F1's server (Cloudinary) resizes and converts to PNG for us, so each file is only 10-25 KB.
#include "driver_images.h"
#include "board.h"
#include "net.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <time.h>
#include <lvgl.h>
// LVGL's bundled PNG decoder (LV_USE_LODEPNG). Its header can't be included from C++ here, so the
// one function used is declared directly; it is compiled as C. LVGL's copy hands back an
// lv_draw_buf_t (ARGB8888 size, but pixels still in R, G, B, A order), not a bare pixel array.
extern "C" unsigned lodepng_decode32(unsigned char **out, unsigned *w, unsigned *h, const unsigned char *in, size_t insize);

// Same sizes as the layout in ui.cpp (designed at 800x480, scaled for the 9").
static int sx(int v) { return v * SCREEN_W / 800; }
static const int PHOTO_SIZE = 144, CAR_WIDTH = 360;

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
struct Slot { bool fresh; uint8_t *px; int w, h, driver; };
static Slot slots[IMG_COUNT];

static void publish(DriverImageKind k, uint8_t *px, int w, int h, int driver) {
    uint8_t *old = nullptr;
    portENTER_CRITICAL(&mux);
    if (slots[k].fresh) old = slots[k].px;   // the UI never took the previous one
    slots[k] = {true, px, w, h, driver};
    portEXIT_CRITICAL(&mux);
    free(old);
}

bool driverImageTake(DriverImageKind k, uint8_t **px, int *w, int *h, int *driver) {
    bool got = false;
    portENTER_CRITICAL(&mux);
    if (slots[k].fresh) {
        *px = slots[k].px; *w = slots[k].w; *h = slots[k].h; *driver = slots[k].driver;
        slots[k].fresh = false;
        slots[k].px = nullptr;
        got = true;
    }
    portEXIT_CRITICAL(&mux);
    return got;
}

// Download a small file into a PSRAM buffer. Returns its length (0 on failure).
static size_t download(const String &url, uint8_t **out) {
    const size_t MAX = 256 * 1024;
    *out = nullptr;
    SecureClient client;
    client.setTimeout(15);
    HTTPClient http;
    http.setTimeout(15000);
    if (!http.begin(client, url)) return 0;
    int code = http.GET();
    size_t got = 0;
    uint8_t *buf = nullptr;
    if (code == 200) {
        buf = (uint8_t *)heap_caps_malloc(MAX, MALLOC_CAP_SPIRAM);
        NetworkClient *s = http.getStreamPtr();
        int total = http.getSize();
        uint32_t lastData = millis();
        while (buf && http.connected() && (total < 0 || (int)got < total) && got < MAX) {
            int avail = s->available();
            if (avail <= 0) {
                if (millis() - lastData > 10000) break;
                delay(5);
                continue;
            }
            got += s->readBytes(buf + got, min((size_t)avail, MAX - got));
            lastData = millis();
        }
        if (total > 0 && (int)got < total) got = 0;
    }
    http.end();
    if (!got) { free(buf); buf = nullptr; }
    if (code != 200) Serial.printf("[images] HTTP %d for %s\n", code, url.c_str());
    *out = buf;
    return got;
}

// Decode a PNG held in memory to LVGL's ARGB8888 (B, G, R, A in memory). nullptr on failure.
static uint8_t *decodePng(const uint8_t *png, size_t len, int *w, int *h) {
    lv_draw_buf_t *decoded = nullptr;
    unsigned uw = 0, uh = 0;
    unsigned err = lodepng_decode32((unsigned char **)&decoded, &uw, &uh, png, len);
    if (err || !decoded) {
        Serial.printf("[images] PNG decode error %u\n", err);
        if (decoded) lv_draw_buf_destroy(decoded);
        return nullptr;
    }
    uint8_t *px = (uint8_t *)heap_caps_malloc((size_t)uw * uh * 4, MALLOC_CAP_SPIRAM);
    if (px) {
        for (unsigned y = 0; y < uh; y++) {
            const uint8_t *src = decoded->data + (size_t)y * decoded->header.stride;
            uint8_t *dst = px + (size_t)y * uw * 4;
            for (unsigned x = 0; x < uw; x++, src += 4, dst += 4) {
                dst[0] = src[2]; dst[1] = src[1]; dst[2] = src[0]; dst[3] = src[3];
            }
        }
    }
    lv_draw_buf_destroy(decoded);
    *w = uw; *h = uh;
    return px;
}

// Fetch one PNG and decode it to LVGL's ARGB8888 (B, G, R, A in memory). nullptr on failure.
static uint8_t *fetchPng(const String &url, int *w, int *h) {
    uint8_t *png;
    size_t len = download(url, &png);
    if (!len) return nullptr;
    uint8_t *px = decodePng(png, len, w, h);
    free(png);
    return px;
}

static int thisYear() {
    time_t now = time(nullptr);
    struct tm t;
    gmtime_r(&now, &t);
    return t.tm_year + 1900;
}

#if UI_LARGE
// The 9" pictures are built into the firmware (board_build.embed_files in platformio.ini).
#define ENGINE_PNG(n) \
    extern const uint8_t _binary_assets_engines_##n##_9in_png_start[] asm("_binary_assets_engines_" #n "_9in_png_start"); \
    extern const uint8_t _binary_assets_engines_##n##_9in_png_end[] asm("_binary_assets_engines_" #n "_9in_png_end");
ENGINE_PNG(ferrari)
ENGINE_PNG(honda)
ENGINE_PNG(illustration)
ENGINE_PNG(mercedes)
struct BuiltIn { const char *name; const uint8_t *start, *end; };
static const BuiltIn BUILT_IN[] = {
    {"ferrari", _binary_assets_engines_ferrari_9in_png_start, _binary_assets_engines_ferrari_9in_png_end},
    {"honda", _binary_assets_engines_honda_9in_png_start, _binary_assets_engines_honda_9in_png_end},
    {"illustration", _binary_assets_engines_illustration_9in_png_start, _binary_assets_engines_illustration_9in_png_end},
    {"mercedes", _binary_assets_engines_mercedes_9in_png_start, _binary_assets_engines_mercedes_9in_png_end},
};
#endif

bool engineImageLoad(int driver, const char *image) {
    int w, h;
#if UI_LARGE
    for (const BuiltIn &b : BUILT_IN) {
        if (strcmp(b.name, image)) continue;
        uint8_t *px = decodePng(b.start, b.end - b.start, &w, &h);
        if (px) publish(IMG_ENGINE, px, w, h, driver);
        Serial.printf("[images] engine %s (built in): %s\n", image, px ? "ok" : "missing");
        return px != nullptr;
    }
#endif
    uint8_t *px = fetchPng(String("https://raw.githubusercontent.com/" GITHUB_REPO "/main/assets/engines/") + image +
                           (UI_LARGE ? "-9in.png" : "-7in.png"), &w, &h);
    if (px) publish(IMG_ENGINE, px, w, h, driver);
    Serial.printf("[images] engine %s: %s\n", image, px ? "ok" : "missing");
    return px != nullptr;
}

bool driverImagesLoad(int driver, const char *code, const char *team) {
    const String base = "https://media.formula1.com/image/upload/";
    bool photoOk = !code[0], carOk = false;   // no F1 id for this driver: no photo to get
    // Early in a new year F1 may not have published the new season's pictures yet: try last year's.
    for (int year = thisYear(); year >= thisYear() - 1 && !(photoOk && carOk); year--) {
        String y(year);
        int w, h;
        if (!photoOk) {
            int s = sx(PHOTO_SIZE);
            uint8_t *px = fetchPng(base + "f_png,c_fill,g_north,w_" + s + ",h_" + s + "/q_auto/common/f1/" + y + "/" +
                                   team + "/" + code + "/" + y + team + code + "right.webp", &w, &h);
            if (px) { publish(IMG_PHOTO, px, w, h, driver); photoOk = true; }
        }
        if (!carOk) {
            uint8_t *px = fetchPng(base + "f_png,c_fit,w_" + sx(CAR_WIDTH) + "/q_auto/common/f1/" + y + "/" + team + "/" +
                                   y + team + "carright.webp", &w, &h);
            if (px) { publish(IMG_CAR, px, w, h, driver); carOk = true; }
        }
    }
    Serial.printf("[images] %s / %s: photo %s, car %s\n", code[0] ? code : "-", team, photoOk ? "ok" : "missing",
                  carOk ? "ok" : "missing");
    return photoOk && carOk;
}
