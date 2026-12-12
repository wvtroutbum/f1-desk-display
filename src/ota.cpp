#include "ota.h"
#include "app_state.h"
#include "settings.h"
#include "net.h"
#include <HTTPUpdate.h>

// Each board type has its own manifest so a board only ever installs firmware built for it.
#ifndef OTA_MANIFEST
#define OTA_MANIFEST "manifest.json"
#endif
// The 9" build for early P4 chips (crowpanel9-v1) is different firmware from the v3 one, so it
// follows its own manifest.
#include <sdkconfig.h>
#if BOARD_P4 && defined(CONFIG_ESP32P4_SELECTS_REV_LESS_V3)
#undef OTA_MANIFEST
#define OTA_MANIFEST "manifest-9in-v1.json"
#endif

const char *otaRepo() { return GITHUB_REPO; }

static void setMessage(const char *fmt, ...) {
    Lock l;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(app.otaMessage, sizeof(app.otaMessage), fmt, ap);
    va_end(ap);
    app.otaVersion++;
}

static void parseVersion(const char *v, int out[3]) {
    out[0] = out[1] = out[2] = 0;
    if (v && (*v == 'v' || *v == 'V')) v++;
    sscanf(v ? v : "", "%d.%d.%d", &out[0], &out[1], &out[2]);
}

static bool isNewer(const char *remote, const char *local) {
    int r[3], l[3];
    parseVersion(remote, r);
    parseVersion(local, l);
    for (int i = 0; i < 3; i++) {
        if (r[i] != l[i]) return r[i] > l[i];
    }
    return false;
}

static bool repoConfigured() {
    return strchr(GITHUB_REPO, '/') && !strstr(GITHUB_REPO, "YOUR-GITHUB-USER");
}

// Returns true if it started an install (the board reboots on success).
static bool checkAndMaybeInstall(bool install) {
    if (!repoConfigured()) {
        setMessage("Updates aren't set up in this build");
        return false;
    }
    setMessage("Checking for updates…");
    JsonDocument doc;
    String url = String("https://github.com/") + GITHUB_REPO + "/releases/latest/download/" OTA_MANIFEST;
    int code = httpGetJson(url, doc);
    if (code != 200) {
        setMessage("Couldn't reach GitHub (%d)", code);
        return false;
    }
    const char *ver = doc["version"] | "";
    const char *bin = doc["bin"] | "";
    if (!isNewer(ver, FW_VERSION)) {
        setMessage("Up to date (version %s)", FW_VERSION);
        return false;
    }
    if (!install) {
        setMessage("Version %s is available", ver);
        return false;
    }

    setMessage("Installing version %s — don't unplug", ver);
    app.otaPercent = 0;
    delay(500);   // let the UI show the update screen

    SecureClient client;
    client.setTimeout(30);
    httpUpdate.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
    httpUpdate.rebootOnUpdate(true);
    httpUpdate.onProgress([](int cur, int total) {
        if (total > 0) app.otaPercent = (int)((int64_t)cur * 100 / total);
    });
    t_httpUpdate_return ret = httpUpdate.update(client, bin);
    app.otaPercent = -1;
    if (ret == HTTP_UPDATE_FAILED) setMessage("Update failed: %s", httpUpdate.getLastErrorString().c_str());
    else if (ret == HTTP_UPDATE_NO_UPDATES) setMessage("No update found");
    return ret == HTTP_UPDATE_OK;
}

void otaTick() {
    static uint32_t nextCheck = 90 * 1000UL;   // first check 90 s after boot
    if (app.updateCheckRequested) {
        app.updateCheckRequested = false;
        checkAndMaybeInstall(true);
        nextCheck = millis() + 6 * 3600 * 1000UL;
        return;
    }
    if ((int32_t)(millis() - nextCheck) < 0) return;
    nextCheck = millis() + 60 * 60 * 1000UL;   // look again in an hour

    // Automatic installs only happen overnight (2-5 am local) so a race is never interrupted.
    time_t now = time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    bool overnight = lt.tm_hour >= 2 && lt.tm_hour < 5;
    // A test build (flashed over USB, version 0.0.0-dev) never replaces itself with a release on its own;
    // "Check for updates" in Settings still installs one when asked.
    bool devBuild = strstr(FW_VERSION, "-dev") != nullptr;
    if (settings.autoUpdate && overnight && !devBuild) checkAndMaybeInstall(true);
    else {
        static bool first = true;
        if (first || lt.tm_hour % 6 == 0) checkAndMaybeInstall(false);   // just report "available"
        first = false;
    }
}
