// Downloads the card collection sheet (see cards.h). Runs on the network task.
#include "cards.h"
#include "app_state.h"
#include "net.h"
#include <esp_heap_caps.h>

static const size_t CSV_MAX = 256 * 1024;   // one tab; 500 cards are about 50 KB

// One tab as CSV into a PSRAM buffer. Returns the length, or -1 (and sets why) on failure.
static long getTab(const char *id, const char *tab, char *buf, char *why, size_t whyLen) {
    String url = String("https://docs.google.com/spreadsheets/d/") + id + "/gviz/tq?tqx=out:csv&headers=1&sheet=" +
                 urlEncode(tab);
    size_t len = 0;
    bool tooBig = false, html = false;
    int code = httpGetStream(url, [&](const char *p, size_t n) {
        if (len == 0 && n && p[0] == '<') html = true;   // a sign-in page: the sheet isn't shared
        if (len + n >= CSV_MAX) { tooBig = true; return false; }
        memcpy(buf + len, p, n);
        len += n;
        return true;
    });
    buf[len] = 0;
    if (code != 200 || html) {
        snprintf(why, whyLen, code == 200 || code == 401 || code == 403 ? "Sheet isn't shared (anyone with the link)"
                                                                        : "Couldn't reach Google (%d)", code);
        return -1;
    }
    if (tooBig) { snprintf(why, whyLen, "%s's tab is too big", tab); return -1; }
    return (long)len;
}

bool cardsFetch(const char *sheetSetting) {
    char id[64];
    if (!cardsSheetId(sheetSetting, id, sizeof(id))) {
        Lock l;
        if (cards.collectors || cards.error[0]) { cards.collectors = 0; cards.error[0] = 0; cards.version++; }
        return true;   // nothing set up: nothing to do
    }
    char *buf = (char *)heap_caps_malloc(CSV_MAX + 1, MALLOC_CAP_SPIRAM);
    if (!buf) return false;
    char why[64] = "";
    char names[MAX_COLLECTORS][24];
    int n = 0;
    long len = getTab(id, "Summary", buf, why, sizeof(why));
    if (len >= 0) {
        n = cardsParseCollectors(buf, len, names, MAX_COLLECTORS);
        if (!n) strlcpy(why, "No names on the Summary tab", sizeof(why));
    }
    bool ok = n > 0;
    static CardRow *scratch = nullptr;   // parse here first, so a failed download keeps the old list
    if (ok && !scratch) scratch = (CardRow *)heap_caps_calloc(MAX_CARDS, sizeof(CardRow), MALLOC_CAP_SPIRAM);
    if (!scratch) ok = false;

    for (int i = 0; ok && i < n; i++) {
        len = getTab(id, names[i], buf, why, sizeof(why));
        if (len < 0) { ok = false; break; }
        int count = cardsParseCsv(buf, len, scratch, MAX_CARDS);
        Collector c{};
        strlcpy(c.name, names[i], sizeof(c.name));
        c.count = count;
        for (int k = 0; k < count; k++) {
            c.cards += scratch[k].qty;
            c.paid += scratch[k].qty * scratch[k].paid;
            c.value += scratch[k].qty * scratch[k].value;
        }
        Lock l;
        Collector &dst = cards.who[i];
        if (!dst.rows) dst.rows = (CardRow *)heap_caps_calloc(MAX_CARDS, sizeof(CardRow), MALLOC_CAP_SPIRAM);
        if (!dst.rows) { ok = false; break; }
        memcpy(dst.rows, scratch, sizeof(CardRow) * count);
        c.rows = dst.rows;
        dst = c;
    }
    heap_caps_free(buf);

    Lock l;
    if (ok) {
        cards.collectors = n;
        cards.updatedAt = time(nullptr);
        cards.error[0] = 0;
    } else {
        strlcpy(cards.error, why[0] ? why : "Not enough memory", sizeof(cards.error));
    }
    cards.version++;
    return ok;
}
