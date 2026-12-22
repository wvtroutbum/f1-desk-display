// All screens, built with LVGL 9. Layout follows the 800x480 mockups:
//   Status (between races) · Live session · Wi-Fi setup · Text entry · Settings · Updating
#include "ui.h"
#include "app_state.h"
#include "settings.h"
#include "radio_audio.h"
#include "driver_images.h"
#include "teams.h"
#include "engines.h"
#include "cards.h"
#include "circuits.h"
#include "ota.h"
#include "board.h"
#include "bootinfo.h"
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include <nvs_flash.h>
#include <functional>
#include <vector>
#include <algorithm>

// Fonts by role. The 9" (1024x600) build uses the same faces 1.25x larger.
#if UI_LARGE
LV_FONT_DECLARE(tw_900_150);
LV_FONT_DECLARE(tw_900_42);
LV_FONT_DECLARE(tw_900_35);
LV_FONT_DECLARE(tw_700_28);
LV_FONT_DECLARE(tw_600_20);
LV_FONT_DECLARE(tw_700_16);
#define F_NUMBER tw_900_150
#define F_TITLE tw_900_42
#define F_HEAD tw_900_35
#define F_LARGE tw_700_28
#define F_BODY tw_600_20
#define F_SMALL tw_700_16
#define F_ICON lv_font_montserrat_28
#else
LV_FONT_DECLARE(tw_900_120);
LV_FONT_DECLARE(tw_900_34);
LV_FONT_DECLARE(tw_900_28);
LV_FONT_DECLARE(tw_700_22);
LV_FONT_DECLARE(tw_600_16);
LV_FONT_DECLARE(tw_700_13);
#define F_NUMBER tw_900_120
#define F_TITLE tw_900_34
#define F_HEAD tw_900_28
#define F_LARGE tw_700_22
#define F_BODY tw_600_16
#define F_SMALL tw_700_13
#define F_ICON lv_font_montserrat_20
#endif

// Layout is written in 800x480 units; SX/SY scale it to the real screen (1:1 on the 7").
static inline int SX(int v) { return v * SCREEN_W / 800; }
static inline int SY(int v) { return v * SCREEN_H / 480; }

static const uint32_t LIVE_RED = 0xE10600;

// ---------------------------------------------------------------- small builders

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius = 0) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, SX(x), SY(y));
    lv_obj_set_size(o, SX(w), SY(h));
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, SY(radius), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, uint32_t color, int x, int y, const char *s = "", int w = 0) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, s);
    lv_obj_set_pos(l, SX(x), SY(y));
    if (w) {
        lv_obj_set_width(l, SX(w));
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    }
    return l;
}

static void spaced(lv_obj_t *l, int px = 2) { lv_obj_set_style_text_letter_space(l, px, 0); }

// Keep a fixed-width label on one line, ending in "…" when the text is too long (LVGL otherwise
// wraps it and the label grows downward).
static lv_obj_t *oneLine(lv_obj_t *l) {
    lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    return l;
}

static lv_obj_t *newScreen(uint32_t bg) {
    lv_obj_t *s = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(s, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    return s;
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, const char *label, uint32_t bg, uint32_t fg,
                        lv_event_cb_t cb, void *user = nullptr, const lv_font_t *font = &F_LARGE) {
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_pos(b, SX(x), SY(y));
    lv_obj_set_size(b, SX(w), SY(h));
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(fg), 0);
    lv_label_set_text(l, label);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    return b;
}

static void loadScreen(lv_obj_t *scr) {
    if (lv_screen_active() != scr) lv_screen_load(scr);
}

static String fmtLocal(time_t t, const char *fmt) {
    if (!t) return "";
    struct tm tm;
    localtime_r(&t, &tm);
    char buf[48];
    strftime(buf, sizeof(buf), fmt, &tm);
    String s(buf);
    s.replace("  ", " ");
    return s;
}

static String fmtAgo(time_t t) {
    if (!t) return "";
    long d = (long)(time(nullptr) - t);
    if (d < 0) d = 0;
    if (d < 3600) return String(max(1L, d / 60)) + "m ago";
    if (d < 86400) return String(d / 3600) + "h ago";
    return fmtLocal(t, "%a %b %e");
}

static String upper(const char *s) {
    String u(s ? s : "");
    u.toUpperCase();
    return u;
}

// ---------------------------------------------------------------- screens (forward)

static lv_obj_t *scrStatus, *scrLive, *scrWifi, *scrText, *scrSettings, *scrUpdate, *scrMap, *scrSectors;
static void openSettings();
static void openRace();
static void openLive();
static void openStory(int index);
static void engineEvent(lv_event_t *e);
static void openCards();
static void updateCardsBar();
static void openMap(lv_event_t *e);
static void updateMapHeader();
static void openSectors(lv_event_t *e);
static void updateSectorsHeader();

// ---------------------------------------------------------------- status screen

static struct {
    lv_obj_t *owner, *chip, *chipLbl, *number, *name, *team;
    lv_obj_t *c1Val, *c1Sub, *c2Val, *c2Sub;
    lv_obj_t *latest, *updated, *dot;
    String indicator;   // what the corner indicator shows now (to skip redundant redraws)
    lv_obj_t *newsList, *newsMeta[MAX_HEADLINES];    // scrolling headline rows
    char newsSrc[MAX_HEADLINES][24];
    time_t newsTime[MAX_HEADLINES];
    int newsShown;
    uint32_t newsSeen;
    lv_obj_t *nextName, *hint;
    lv_obj_t *cardsBar, *cardsLbl;   // card collection bar (hidden when no sheet is set)
    lv_obj_t *pic[IMG_COUNT];   // driver photo, car, and the engine screen's picture
    TeamTheme theme;
} S;

// Driver photo, car and engine pictures. The pixels outlive screen rebuilds (team theme changes).
static lv_image_dsc_t g_picDsc[IMG_COUNT];
static uint8_t *g_picPx[IMG_COUNT];
static int g_picFor[IMG_COUNT];   // car number the pictures belong to

static void showPic(int k) {
    lv_obj_t *o = S.pic[k];
    if (!o) return;
    if (g_picPx[k]) {
        lv_image_set_src(o, &g_picDsc[k]);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_image_set_src(o, nullptr);
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

// Pick up pictures the network task has finished (or a "none" when the driver changed).
static void driverPicsTick() {
    for (int k = 0; k < IMG_COUNT; k++) {
        uint8_t *px; int w, h, driver = 0;
        bool got = driverImageTake((DriverImageKind)k, &px, &w, &h, &driver);
        if (got && driver != settings.driverNumber) { free(px); px = nullptr; }   // for a driver no longer chosen
        // Nothing new, and what's shown still belongs to the chosen driver: leave it.
        if (!got && (!g_picPx[k] || g_picFor[k] == settings.driverNumber)) continue;
        if (!got) px = nullptr;   // the driver was just changed: hide the old pictures now
        g_picFor[k] = px ? driver : 0;
        if (S.pic[k]) lv_image_set_src(S.pic[k], nullptr);
        if (g_picPx[k]) lv_image_cache_drop(&g_picDsc[k]);
        free(g_picPx[k]);
        g_picPx[k] = px;
        if (px) {
            lv_image_dsc_t &d = g_picDsc[k];
            memset(&d, 0, sizeof(d));
            d.header.magic = LV_IMAGE_HEADER_MAGIC;
            d.header.cf = LV_COLOR_FORMAT_ARGB8888;
            d.header.w = w;
            d.header.h = h;
            d.header.stride = w * 4;
            d.data_size = (uint32_t)w * h * 4;
            d.data = px;
        }
        showPic(k);
    }
}

static void statusEvent(lv_event_t *e) {
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_LONG_PRESSED) openSettings();
    else if (c == LV_EVENT_SHORT_CLICKED) {
        bool live;
        { Lock l; live = app.live.active; }
        if (live) openLive();
    }
}

static lv_obj_t *statCard(lv_obj_t *parent, int x, int y, const TeamTheme &t, const char *label, lv_obj_t **val, lv_obj_t **sub) {
    uint32_t cardBg = t.solidPanel ? 0x111111 : t.bg;
    lv_obj_t *c = box(parent, x, y, 176, 100, cardBg, 10);
    lv_obj_t *l = text(c, &F_SMALL, t.muted, 14, 10, label);
    spaced(l);
    *val = text(c, &F_TITLE, t.highlight, 14, 26, "—");
    *sub = text(c, &F_SMALL, 0xFFFFFF, 14, 72, "", 150);
    return c;
}

static void buildStatus(const TeamTheme &t) {
    S.theme = t;
    lv_obj_t *s = newScreen(t.bg);
    lv_obj_add_event_cb(s, statusEvent, LV_EVENT_LONG_PRESSED, nullptr);
    lv_obj_add_event_cb(s, statusEvent, LV_EVENT_SHORT_CLICKED, nullptr);

    // Left: driver panel
    lv_obj_t *p = box(s, 0, 0, 420, 480, t.panel);
    if (!t.solidPanel) box(s, 414, 0, 6, 480, t.accent);
    // Driver photo beside the number, car between the team name and the stat cards (behind the text).
    S.pic[IMG_PHOTO] = lv_image_create(p);
    lv_obj_set_pos(S.pic[IMG_PHOTO], SX(252), SY(48));
    S.pic[IMG_CAR] = lv_image_create(p);
    lv_obj_set_pos(S.pic[IMG_CAR], SX(30), SY(270));
    for (int k = 0; k < 2; k++) {
        lv_obj_remove_flag(S.pic[k], LV_OBJ_FLAG_CLICKABLE);
        showPic(k);
    }
    uint32_t ownerColor = t.solidPanel ? t.panelText : t.highlight;
    S.owner = text(p, &F_SMALL, ownerColor, 28, 28, "MY DRIVER");
    spaced(S.owner);

    S.chip = box(p, 250, 22, 142, 26, t.solidPanel ? 0x111111 : t.highlight, 13);
    S.chipLbl = text(S.chip, &F_SMALL, t.solidPanel ? 0xFFFFFF : t.bg, 0, 0, "");
    spaced(S.chipLbl, 1);
    lv_obj_center(S.chipLbl);
    lv_obj_add_flag(S.chip, LV_OBJ_FLAG_HIDDEN);

    S.number = text(p, &F_NUMBER, t.solidPanel ? t.panelText : t.accent, 22, 44, "");
    S.name = text(p, &F_TITLE, t.panelText, 28, 196, "Loading…", 370);
    S.team = text(p, &F_BODY, t.solidPanel ? t.panelText : t.muted, 28, 240, "", 262);
    oneLine(S.team);
    // Engine details: tap the car or the button above it.
    if (engineFor(t.id)) {
        lv_obj_t *zone = box(p, 30, 266, 362, 82, t.panel);
        lv_obj_set_style_bg_opa(zone, LV_OPA_TRANSP, 0);
        lv_obj_t *eb = box(p, 300, 238, 92, 26, t.solidPanel ? 0x111111 : t.card, 13);
        if (!t.solidPanel) {
            lv_obj_set_style_border_width(eb, 1, 0);
            lv_obj_set_style_border_color(eb, lv_color_hex(t.muted), 0);
        }
        lv_obj_center(text(eb, &F_SMALL, 0xFFFFFF, 0, 0, "Engine " LV_SYMBOL_RIGHT));
        lv_obj_set_ext_click_area(eb, SY(8));
        for (lv_obj_t *o : {zone, eb}) {
            lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(o, engineEvent, LV_EVENT_SHORT_CLICKED, nullptr);
            lv_obj_add_event_cb(o, engineEvent, LV_EVENT_LONG_PRESSED, nullptr);
        }
    }

    statCard(p, 28, 352, t, "LAST RACE", &S.c1Val, &S.c1Sub);
    statCard(p, 216, 352, t, "CHAMPIONSHIP", &S.c2Val, &S.c2Sub);

    // Right: headlines
    S.latest = text(s, &F_SMALL, t.highlight, 444, 26, "LATEST", 160);
    spaced(S.latest);
    // Corner indicator: coloured dot + state (live, replay, no Wi-Fi, stale data, or last update time).
    lv_obj_t *ind = lv_obj_create(s);
    lv_obj_remove_style_all(ind);
    lv_obj_set_pos(ind, SX(560), SY(22));
    lv_obj_set_size(ind, SX(216), SY(22));
    lv_obj_remove_flag(ind, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(ind, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ind, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(ind, SX(7), 0);
    S.dot = box(ind, 0, 0, 9, 9, t.muted);
    lv_obj_set_size(S.dot, SY(9), SY(9));
    lv_obj_set_style_radius(S.dot, LV_RADIUS_CIRCLE, 0);
    S.updated = text(ind, &F_SMALL, t.muted, 0, 0, "");
    spaced(S.updated, 1);
    S.indicator = "";
    // Headlines: three rows visible, swipe up for the rest, tap one to open it.
    S.newsList = lv_obj_create(s);
    lv_obj_remove_style_all(S.newsList);
    lv_obj_set_pos(S.newsList, SX(444), SY(54));
    lv_obj_set_size(S.newsList, SX(332), SY(288));
    lv_obj_set_flex_flow(S.newsList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(S.newsList, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(S.newsList, LV_SCROLL_SNAP_START);
    lv_obj_set_scrollbar_mode(S.newsList, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(S.newsList, SX(4), LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(S.newsList, SX(2), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(S.newsList, lv_color_hex(t.highlight), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(S.newsList, LV_OPA_70, LV_PART_SCROLLBAR);
    box(s, 444, 342, 332, 1, t.line);
    S.newsShown = 0;
    S.newsSeen = UINT32_MAX;   // fill the rows on the next update

    // Card collection bar: tap for the Cards screen. Shown once a card sheet is set in Settings.
    S.cardsBar = box(s, 444, 352, 332, 44, t.card, 10);
    lv_obj_add_flag(S.cardsBar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(S.cardsBar, lv_color_mix(lv_color_hex(0xFFFFFF), lv_color_hex(t.card), LV_OPA_10), LV_STATE_PRESSED);
    lv_obj_add_event_cb(S.cardsBar, [](lv_event_t *) { openCards(); }, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_add_event_cb(S.cardsBar, [](lv_event_t *) { openSettings(); }, LV_EVENT_LONG_PRESSED, nullptr);
    spaced(text(S.cardsBar, &F_SMALL, t.muted, 14, 14, "CARDS"));
    S.cardsLbl = oneLine(text(S.cardsBar, &F_BODY, 0xFFFFFF, 84, 10, "", 216));
    text(S.cardsBar, &F_ICON, t.muted, 306, 8, LV_SYMBOL_RIGHT);
    updateCardsBar();

    // Next race card: tap for the race details screen.
    lv_obj_t *nb = box(s, 444, 404, 332, 56, t.card, 10);
    lv_obj_add_flag(nb, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(nb, lv_color_mix(lv_color_hex(0xFFFFFF), lv_color_hex(t.card), LV_OPA_10), LV_STATE_PRESSED);
    lv_obj_add_event_cb(nb, [](lv_event_t *) { openRace(); }, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_add_event_cb(nb, [](lv_event_t *) { openSettings(); }, LV_EVENT_LONG_PRESSED, nullptr);
    lv_obj_t *nl = text(nb, &F_SMALL, t.muted, 14, 8, "NEXT RACE");
    spaced(nl);
    S.nextName = text(nb, &F_BODY, 0xFFFFFF, 14, 26, "", 290);
    text(nb, &F_ICON, t.muted, 306, 16, LV_SYMBOL_RIGHT);

    S.hint = nullptr;
    lv_obj_t *old = scrStatus;
    scrStatus = s;
    if (old) {
        if (lv_screen_active() == old) lv_screen_load(s);
        lv_obj_delete(old);
    }
}

static void newsRowEvent(lv_event_t *e) {
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_LONG_PRESSED) openSettings();
    else if (c == LV_EVENT_SHORT_CLICKED) openStory((int)(intptr_t)lv_event_get_user_data(e));
}

static void buildNewsRows() {
    const TeamTheme &t = S.theme;
    lv_obj_clean(S.newsList);
    S.newsShown = 0;
    for (int i = 0; i < MAX_HEADLINES; i++) {
        char title[160];
        {
            Lock l;
            if (!app.news.items || i >= app.news.count) break;
            const Headline &h = app.news.items[i];
            strlcpy(title, h.title, sizeof(title));
            strlcpy(S.newsSrc[i], h.source, sizeof(S.newsSrc[i]));
            S.newsTime[i] = h.published;
        }
        lv_obj_t *row = lv_obj_create(S.newsList);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, lv_pct(100), SY(96));
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(row, lv_color_hex(0xFFFFFF), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(row, LV_OPA_10, LV_STATE_PRESSED);
        lv_obj_add_event_cb(row, newsRowEvent, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)i);
        lv_obj_add_event_cb(row, newsRowEvent, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
        box(row, 0, 0, 332, 1, t.line);
        lv_obj_t *tl = text(row, &F_BODY, 0xFFFFFF, 0, 10, title, 318);
        lv_obj_set_height(tl, SY(44));   // 2 lines max, then "…"
        S.newsMeta[i] = text(row, &F_SMALL, t.muted, 0, 60, "", 318);
        S.newsShown = i + 1;
    }
}

static void updateStatus() {
    DriverEntry d{};
    bool haveDriver = false;
    StatusData st;
    bool live, replay;
    {
        Lock l;
        const DriverEntry *pd = findDriver(settings.driverNumber);
        if (pd) { d = *pd; haveDriver = true; }
        st = app.status;
        live = app.live.active;
        replay = app.live.replay;
    }
    if (settings.ownerName[0]) lv_label_set_text_fmt(S.owner, "%s'S DRIVER", upper(settings.ownerName).c_str());
    else lv_label_set_text(S.owner, "MY DRIVER");

    if (haveDriver) {
        lv_label_set_text_fmt(S.number, "%d", d.number);
        String full = upper(d.first) + " " + upper(d.last);
        lv_label_set_text(S.name, full.length() > 18 ? upper(d.last).c_str() : full.c_str());
        lv_label_set_text_fmt(S.team, "%s · %s", d.team, d.country);
        if (d.champPos) lv_label_set_text_fmt(S.c2Val, "P%d", d.champPos);
        lv_label_set_text_fmt(S.c2Sub, "%g pts · %d win%s", d.points, d.wins, d.wins == 1 ? "" : "s");
    } else {
        lv_label_set_text(S.name, settings.driverNumber ? "Loading…" : "Pick a driver");
        lv_label_set_text(S.team, "Hold the screen for Settings");
    }
    updateCardsBar();   // the owner's name may have changed
    // Headlines follow the chosen driver and team (see fetchNews).
    lv_label_set_text(S.latest, haveDriver ? ("NEWS · " + upper(d.last)).c_str() : "LATEST");

    if (st.valid) {
        lv_label_set_text(S.c1Val, st.lastRaceResult);
        lv_label_set_text(S.c1Sub, st.lastRaceDetail);
    }
    if (st.seasonFinished && haveDriver) {
        String sub = String(d.points, 0) + " pts · final";
        lv_label_set_text(S.c2Sub, sub.c_str());
    }

    // Chip in the corner
    time_t now = time(nullptr);
    const char *chip = nullptr;
    uint32_t chipBg = S.theme.solidPanel ? 0x111111 : S.theme.highlight;
    uint32_t chipFg = S.theme.solidPanel ? 0xFFFFFF : S.theme.bg;
    if (live && !replay) { chip = "LIVE NOW"; chipBg = LIVE_RED; chipFg = 0xFFFFFF; }
    else if (st.lastRaceWin && st.lastRaceTime && now - st.lastRaceTime < 4 * 86400) chip = "RACE WINNER";
    else if (st.nextRaceTime && st.nextRaceTime - now < 4 * 86400 && st.nextRaceTime > now) chip = "RACE WEEKEND";
    else if (st.seasonFinished) chip = "OFF-SEASON";
    if (chip) {
        lv_label_set_text(S.chipLbl, chip);
        lv_obj_set_style_bg_color(S.chip, lv_color_hex(chipBg), 0);
        lv_obj_set_style_text_color(S.chipLbl, lv_color_hex(chipFg), 0);
        lv_obj_remove_flag(S.chip, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(S.chip, LV_OBJ_FLAG_HIDDEN);

    uint32_t nv;
    { Lock l; nv = app.newsVersion; }
    if (nv != S.newsSeen) { S.newsSeen = nv; buildNewsRows(); }
    for (int i = 0; i < S.newsShown; i++) {
        String meta = S.newsSrc[i];
        if (S.newsTime[i]) meta += " · " + fmtAgo(S.newsTime[i]);
        lv_label_set_text(S.newsMeta[i], meta.c_str());
    }

    String next = st.nextRaceName;
    if (st.nextRaceTime) next += " · " + fmtLocal(st.nextRaceTime, "%a %b %e, %l:%M %p");
    else if (!next.length()) next = "—";
    lv_label_set_text(S.nextName, next.c_str());
}

// The corner indicator on the main screen, most important state first.
static void updateIndicator() {
    if (!S.dot) return;
    bool live, replayPlaying;
    time_t updatedAt;
    {
        Lock l;
        live = app.live.active;
        replayPlaying = app.live.replay;
        updatedAt = app.status.updatedAt;
    }
    time_t now = time(nullptr);
    const uint32_t GREEN = 0x2BD46A, AMBER = 0xFFB020, GREY = 0x8A8A8A;
    String label;
    uint32_t dot, color = 0xFFFFFF;
    if (WiFi.status() != WL_CONNECTED) { label = "NO WI-FI"; dot = LIVE_RED; }
    else if (live && !replayPlaying) { label = "LIVE"; dot = LIVE_RED; }
    else if (settings.replayMode) { label = replayPlaying ? "REPLAY PLAYING" : "REPLAY ON"; dot = AMBER; }
    else if (!updatedAt) { label = "LOADING…"; dot = GREY; color = S.theme.muted; }
    else if (now - updatedAt > 45 * 60) { label = "NO DATA SINCE " + fmtLocal(updatedAt, "%l:%M %p"); dot = AMBER; }
    else { label = "UPDATED " + fmtLocal(updatedAt, "%l:%M %p"); dot = GREEN; color = S.theme.muted; }
    label.trim();
    label.replace("  ", " ");
    String key = label + String(dot) + String(color);
    if (key == S.indicator) return;
    S.indicator = key;
    lv_label_set_text(S.updated, label.c_str());
    lv_obj_set_style_text_color(S.updated, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(S.dot, lv_color_hex(dot), 0);
}

// ---------------------------------------------------------------- story screen

static lv_obj_t *scrStory;

static void onStoryBack(lv_event_t *) { uiShowStatus(); }

// One headline full size: outlet, time, title, the feed's summary if it has one, and a QR code
// of the article link so it can be read on a phone.
static void openStory(int index) {
    static Headline h;
    {
        Lock l;
        if (!app.news.items || index >= app.news.count) return;
        h = app.news.items[index];
    }
    const TeamTheme &t = S.theme;
    bool hasLink = h.link[0] != 0;

    lv_obj_t *s = newScreen(0x111111);
    lv_obj_add_event_cb(s, onStoryBack, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_t *hdr = box(s, 0, 0, 800, 64, 0x1C1C1C);
    box(s, 0, 64, 800, 3, t.accent);
    button(hdr, 16, 8, 48, 48, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, onStoryBack, nullptr, &F_ICON);
    lv_obj_t *ht = text(hdr, &F_SMALL, t.highlight, 80, 24, lv_label_get_text(S.latest));
    spaced(ht);

    lv_obj_t *col = lv_obj_create(s);
    lv_obj_remove_style_all(col);
    lv_obj_set_pos(col, SX(24), SY(88));
    lv_obj_set_size(col, SX(hasLink ? 492 : 752), SY(380));
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, SY(14), 0);
    lv_obj_set_scroll_dir(col, LV_DIR_VER);

    String meta = upper(h.source);
    if (h.published) meta += " · " + upper(fmtAgo(h.published).c_str());
    lv_obj_t *m = text(col, &F_SMALL, t.muted, 0, 0, meta.c_str());
    spaced(m, 1);
    lv_obj_t *tl = text(col, &F_HEAD, 0xFFFFFF, 0, 0, h.title);
    lv_obj_set_width(tl, lv_pct(100));
    lv_label_set_long_mode(tl, LV_LABEL_LONG_WRAP);
    if (h.summary[0]) {
        lv_obj_t *sm = text(col, &F_BODY, 0xD8D8D8, 0, 0, h.summary);
        lv_obj_set_width(sm, lv_pct(100));
        lv_label_set_long_mode(sm, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_line_space(sm, SY(4), 0);
    }

    if (hasLink) {
        lv_obj_t *card = box(s, 540, 96, 236, 236, 0xFFFFFF, 12);
        lv_obj_set_size(card, SY(236), SY(236));   // keep it square on any screen
        lv_obj_t *qr = lv_qrcode_create(card);
        lv_qrcode_set_size(qr, SY(216));
        lv_qrcode_set_dark_color(qr, lv_color_hex(0x000000));
        lv_qrcode_set_light_color(qr, lv_color_hex(0xFFFFFF));
        lv_qrcode_update(qr, h.link, strlen(h.link));
        lv_obj_center(qr);
        lv_obj_t *cap = text(s, &F_SMALL, 0xA8A8A8, 540, 344, "Scan with your phone\nto read the full story");
        lv_obj_set_width(cap, SY(236));
        lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
    }

    lv_obj_t *old = scrStory;
    scrStory = s;
    lv_screen_load(s);
    if (old) lv_obj_delete(old);
}

// ---------------------------------------------------------------- engine screen

static lv_obj_t *scrEngine;

static void onEngineBack(lv_event_t *) { uiShowStatus(); }

static lv_obj_t *specTile(lv_obj_t *parent, int x, int y, const char *label, const char *value) {
    lv_obj_t *c = box(parent, x, y, 170, 58, 0x1C1C1C, 10);
    spaced(text(c, &F_SMALL, 0x8A8A8A, 12, 7, label), 1);
    text(c, &F_LARGE, 0xFFFFFF, 12, 25, value, 152);
    return c;
}

// The engine in the chosen driver's car: picture, maker, who else races it, and the 2026 limits.
static void openEngine(const EngineInfo *e, const char *lastName) {
    const TeamTheme &t = S.theme;
    char buf[64];
    lv_obj_t *s = newScreen(0x111111);
    lv_obj_add_event_cb(s, onEngineBack, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_t *hdr = box(s, 0, 0, 800, 64, 0x1C1C1C);
    box(s, 0, 64, 800, 3, t.accent);
    button(hdr, 16, 8, 48, 48, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, onEngineBack, nullptr, &F_ICON);
    snprintf(buf, sizeof(buf), "%s'S ENGINE · %d", lastName, ENGINE_SEASON);
    spaced(oneLine(text(hdr, &F_SMALL, t.highlight, 80, 24, buf, 680)));

    // ---- left: the engine
    oneLine(text(s, &F_HEAD, 0xFFFFFF, 24, 76, e->name, 372));
    text(s, &F_BODY, 0xD8D8D8, 24, 114, e->built, 372);
    lv_obj_t *frame = box(s, 24, 144, 372, 220, 0x1C1C1C);
    lv_obj_center(text(frame, &F_BODY, 0x8A8A8A, 0, 0, "Loading picture…"));
    S.pic[IMG_ENGINE] = lv_image_create(frame);   // covers the text once it has arrived
    lv_obj_remove_flag(S.pic[IMG_ENGINE], LV_OBJ_FLAG_CLICKABLE);
    showPic(IMG_ENGINE);
    text(s, &F_SMALL, 0x8A8A8A, 24, 370, e->caption, 372);
    spaced(text(s, &F_SMALL, t.highlight, 24, 418, "RACED BY"), 1);
    oneLine(text(s, &F_BODY, 0xFFFFFF, 24, 436, e->usedBy, 372));

    box(s, 408, 84, 1, 380, 0x2A2A2A);

    // ---- right: power split, then the figures
    spaced(text(s, &F_SMALL, t.highlight, 424, 80, "COMBINED POWER"));
    text(s, &F_TITLE, 0xFFFFFF, 424, 94, "About 1,000 hp");
    box(s, 424, 142, 186, 12, t.highlight, 3);          // 400 of 750 kW
    box(s, 613, 142, 163, 12, 0x2F7DE0, 3);             // 350 of 750 kW
    text(s, &F_SMALL, 0xD8D8D8, 424, 158, "Petrol engine ~536 hp");
    text(s, &F_SMALL, 0xD8D8D8, 613, 158, "Electric 469 hp");

    static const struct { const char *label, *value; } SPECS[] = {
        {"LAYOUT", "1.6 L V6 turbo"},   {"MAX REVS", "15,000 rpm"},
        {"BORE × STROKE", "80 × 53 mm"}, {"COMPRESSION", "16:1 max"},
        {"TURBO SPEED", "150,000 rpm"}, {"ENGINE WEIGHT", "130 kg min"},
        {"BATTERY", "4 MJ usable"},     {"RECHARGE PER LAP", "Up to 8.5 MJ"},
    };
    for (int i = 0; i < 8; i++) specTile(s, 424 + (i % 2) * 182, 180 + (i / 2) * 63, SPECS[i].label, SPECS[i].value);
    text(s, &F_SMALL, 0x8A8A8A, 424, 434, "FIA limits for every team. Makers keep their own\nexact figures secret. Fuel is 100% sustainable.", 356);

    lv_obj_t *old = scrEngine;
    scrEngine = s;
    lv_screen_load(s);
    if (old) lv_obj_delete(old);
}

static void engineEvent(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) { openSettings(); return; }
    char last[32] = "";
    const EngineInfo *eng = nullptr;
    {
        Lock l;
        const DriverEntry *d = findDriver(settings.driverNumber);
        if (d) { strlcpy(last, d->last, sizeof(last)); eng = engineFor(d->teamId); }
    }
    if (eng) openEngine(eng, upper(last).c_str());
}

// ---------------------------------------------------------------- card collection screen

static lv_obj_t *scrCards;
static int cardsSel = -1;            // collector shown (-1 = pick the screen's owner)
static uint32_t cardsShownVersion;

static void onCardsBack(lv_event_t *) { uiShowStatus(); }
static void openCards();

static String dollars(float v) {
    char b[24];
    if (v >= 1000) snprintf(b, sizeof(b), "$%d,%03d", (int)v / 1000, (int)v % 1000);
    else snprintf(b, sizeof(b), "$%.2f", v);
    return b;
}

// Team names as the sheet's drop-down spells them -> stripe colour.
static uint32_t cardTeamColour(const char *team) {
    for (const auto &n : TEAM_NEWS_NAMES)
        for (const char *name : n.names)
            if (name && !strcasecmp(name, team)) return teamStripe(n.id);
    return 0x5A5A5A;
}

// Which collector belongs to this display: the one named like "Name on screen".
static int cardsOwnerIndex() {
    for (int i = 0; i < cards.collectors; i++)
        if (settings.ownerName[0] && !strcasecmp(cards.who[i].name, settings.ownerName)) return i;
    return -1;
}

// The bar on the status screen: this display owner's collection, or the family's.
static void updateCardsBar() {
    if (!S.cardsBar) return;
    if (!settings.cardsSheet[0]) { lv_obj_add_flag(S.cardsBar, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_remove_flag(S.cardsBar, LV_OBJ_FLAG_HIDDEN);
    char buf[96];
    {
        Lock l;
        int me = cardsOwnerIndex();
        if (cards.collectors == 0)
            strlcpy(buf, cards.error[0] ? cards.error : "Loading the card sheet…", sizeof(buf));
        else if (me >= 0) {
            const Collector &c = cards.who[me];
            snprintf(buf, sizeof(buf), "%d card%s · %s", c.cards, c.cards == 1 ? "" : "s", dollars(c.value).c_str());
        } else {
            int n = 0; float v = 0;
            for (int i = 0; i < cards.collectors; i++) { n += cards.who[i].cards; v += cards.who[i].value; }
            snprintf(buf, sizeof(buf), "Family · %d cards · %s", n, dollars(v).c_str());
        }
    }
    lv_label_set_text(S.cardsLbl, buf);
}

static void cardsTabEvent(lv_event_t *e) {
    cardsSel = (int)(intptr_t)lv_event_get_user_data(e);
    openCards();
}

static lv_obj_t *moneyTile(lv_obj_t *parent, int x, int w, const char *label, const String &value, uint32_t colour) {
    lv_obj_t *c = box(parent, x, 128, w, 58, 0x1C1C1C, 10);
    spaced(text(c, &F_SMALL, 0x8A8A8A, 12, 7, label), 1);
    text(c, &F_LARGE, colour, 12, 25, value.c_str(), w - 20);
    return c;
}

// One card: team stripe, driver, set and number, parallel, value.
static void cardRow(lv_obj_t *list, const CardRow &c) {
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), SY(62));
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
    box(row, 0, 0, 752, 1, 0x2A2A2A);
    box(row, 0, 10, 6, 42, cardTeamColour(c.team), 3);
    char buf[96];
    if (c.qty > 1) snprintf(buf, sizeof(buf), "%s  ×%d", c.driver[0] ? c.driver : c.team, c.qty);
    else strlcpy(buf, c.driver[0] ? c.driver : c.team, sizeof(buf));
    oneLine(text(row, &F_BODY, 0xFFFFFF, 18, 8, buf, 400));
    snprintf(buf, sizeof(buf), "%s %s%s%s%s%s", c.year, c.product, c.number[0] ? " · #" : "", c.number,
             c.category[0] ? " · " : "", c.category);
    oneLine(text(row, &F_SMALL, 0x9A9A9A, 18, 36, buf, 400));
    snprintf(buf, sizeof(buf), "%s%s%s", c.parallel[0] ? c.parallel : "Base",
             c.grade[0] && strcasecmp(c.grade, "Raw") ? " · " : "", c.grade[0] && strcasecmp(c.grade, "Raw") ? c.grade : "");
    oneLine(text(row, &F_SMALL, 0xD8D8D8, 430, 22, buf, 190));
    lv_obj_t *v = text(row, &F_LARGE, c.value > 0 ? 0xFFFFFF : 0x6A6A6A, 0, 15, c.value > 0 ? dollars(c.value).c_str() : "—");
    lv_obj_align(v, LV_ALIGN_TOP_RIGHT, -SX(8), SY(15));
}

static void openCards() {
    const TeamTheme &t = S.theme;
    {   // more than an hour old: fetch a fresh copy (the screen redraws when it arrives)
        Lock l;
        if (cards.updatedAt && time(nullptr) - cards.updatedAt > 3600) app.cardsRequested = true;
    }
    lv_obj_t *s = newScreen(0x111111);
    lv_obj_t *hdr = box(s, 0, 0, 800, 64, 0x1C1C1C);
    box(s, 0, 64, 800, 3, t.accent);
    button(hdr, 16, 8, 48, 48, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, onCardsBack, nullptr, &F_ICON);
    spaced(text(hdr, &F_SMALL, t.highlight, 80, 24, "TOPPS F1 CARD COLLECTION"));
    lv_obj_t *upd = text(hdr, &F_SMALL, 0x8A8A8A, 0, 24, "");
    lv_obj_align(upd, LV_ALIGN_TOP_RIGHT, -SX(20), SY(24));

    // Copy out what we show, so the network task isn't held up while the rows are built.
    static const int SHOW = 120;   // most valuable first; LVGL gets slow with many more rows
    static CardRow *rows = nullptr;
    if (!rows) rows = (CardRow *)heap_caps_malloc(sizeof(CardRow) * MAX_CARDS, MALLOC_CAP_SPIRAM);
    int count = 0, n = 0;
    Collector c{};
    char names[MAX_COLLECTORS][24];
    char err[64];
    {
        Lock l;
        cardsShownVersion = cards.version;
        n = cards.collectors;
        if (cardsSel < 0 || cardsSel >= n) cardsSel = max(0, cardsOwnerIndex());
        for (int i = 0; i < n; i++) strlcpy(names[i], cards.who[i].name, sizeof(names[i]));
        if (n && rows) {
            c = cards.who[cardsSel];
            count = c.count;
            memcpy(rows, c.rows, sizeof(CardRow) * count);
        }
        strlcpy(err, cards.error, sizeof(err));
        if (cards.updatedAt) lv_label_set_text(upd, ("Updated " + fmtAgo(cards.updatedAt)).c_str());
    }

    if (!n) {
        lv_obj_t *m = text(s, &F_BODY, 0xD8D8D8, 40, 200,
                           err[0] ? err : "Loading the card sheet…", 720);
        lv_obj_set_style_text_align(m, LV_TEXT_ALIGN_CENTER, 0);
    } else {
        // Collector tabs
        int tw = min(180, 760 / n);
        for (int i = 0; i < n; i++) {
            bool on = i == cardsSel;
            uint32_t a = t.accent;
            int lum = ((a >> 16 & 0xFF) * 3 + (a >> 8 & 0xFF) * 6 + (a & 0xFF)) / 10;   // dark text on light colours
            button(s, 20 + i * tw, 76, tw - 8, 42, names[i], on ? a : 0x2A2A2A, on && lum > 150 ? 0x111111 : 0xFFFFFF,
                   cardsTabEvent, (void *)(intptr_t)i, &F_BODY);
        }
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", c.cards);
        moneyTile(s, 20, 178, "CARDS", buf, 0xFFFFFF);
        moneyTile(s, 210, 178, "PAID", dollars(c.paid), 0xFFFFFF);
        moneyTile(s, 400, 178, "WORTH NOW", dollars(c.value), t.highlight);
        float gain = c.value - c.paid;
        moneyTile(s, 590, 190, gain >= 0 ? "UP" : "DOWN", dollars(fabsf(gain)), gain >= 0 ? 0x3DDC84 : 0xFF5A5A);

        lv_obj_t *list = lv_obj_create(s);
        lv_obj_remove_style_all(list);
        lv_obj_set_pos(list, SX(20), SY(196));
        lv_obj_set_size(list, SX(760), SY(280));
        lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_scroll_dir(list, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
        lv_obj_set_style_width(list, SX(4), LV_PART_SCROLLBAR);
        lv_obj_set_style_bg_color(list, lv_color_hex(t.highlight), LV_PART_SCROLLBAR);
        lv_obj_set_style_bg_opa(list, LV_OPA_70, LV_PART_SCROLLBAR);
        if (!count) {
            text(list, &F_BODY, 0x9A9A9A, 0, 20, "No cards on this tab yet.");
        } else {
            std::vector<int> order(count);
            for (int i = 0; i < count; i++) order[i] = i;
            std::sort(order.begin(), order.end(), [](int a, int b) {
                if (rows[a].value != rows[b].value) return rows[a].value > rows[b].value;
                return strcasecmp(rows[a].driver, rows[b].driver) < 0;
            });
            for (int i = 0; i < count && i < SHOW; i++) cardRow(list, rows[order[i]]);
            if (count > SHOW) {
                snprintf(buf, sizeof(buf), "+ %d more in the sheet", count - SHOW);
                text(list, &F_SMALL, 0x8A8A8A, 0, 0, buf);
            }
        }
    }

    lv_obj_t *old = scrCards;
    scrCards = s;
    lv_screen_load(s);
    if (old) lv_obj_delete(old);
}

// ---------------------------------------------------------------- race details screen

static lv_obj_t *scrRace;
static uint32_t raceShownVersion;

static void onRaceBack(lv_event_t *) { uiShowStatus(); }

static lv_obj_t *factTile(lv_obj_t *parent, int x, int y, int w, const char *label, const String &value) {
    lv_obj_t *c = box(parent, x, y, w, 62, 0x1C1C1C, 10);
    lv_obj_t *l = text(c, &F_SMALL, 0x8A8A8A, 12, 8, label);
    spaced(l, 1);
    text(c, &F_LARGE, 0xFFFFFF, 12, 28, value.c_str(), w - 20);
    return c;
}

// Track facts, the weekend schedule in local time, and the chosen driver's record at this track.
static void openRace() {
    static RaceInfo *rp = (RaceInfo *)heap_caps_calloc(1, sizeof(RaceInfo), MALLOC_CAP_SPIRAM);
    if (!rp) return;
    RaceInfo &r = *rp;
    DriverEntry d{};
    bool haveDriver = false;
    {
        Lock l;
        r = app.race;
        raceShownVersion = app.raceVersion;
        const DriverEntry *pd = findDriver(settings.driverNumber);
        if (pd) { d = *pd; haveDriver = true; }
    }
    const TeamTheme &t = S.theme;
    time_t now = time(nullptr);

    lv_obj_t *s = newScreen(0x111111);
    lv_obj_add_event_cb(s, onRaceBack, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_t *hdr = box(s, 0, 0, 800, 64, 0x1C1C1C);
    box(s, 0, 64, 800, 3, t.accent);
    button(hdr, 16, 8, 48, 48, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, onRaceBack, nullptr, &F_ICON);

    if (!r.valid) {
        lv_obj_t *ht = text(hdr, &F_SMALL, t.highlight, 80, 24, "NEXT RACE");
        spaced(ht);
        text(s, &F_BODY, 0xA8A8A8, 24, 96, "Race details are still loading. Try again in a minute.");
    } else {
        String head;
        if (r.past) head = "LAST RACE · " + String(r.season + 1) + " CALENDAR NOT OUT YET";
        else head = "NEXT RACE · ROUND " + String(r.round) + " · " + String(r.season);
        lv_obj_t *ht = text(hdr, &F_SMALL, t.highlight, 80, 24, head.c_str(), 520);
        spaced(ht);
        // Countdown to lights out
        time_t raceAt = r.sessionCount ? r.sessions[r.sessionCount - 1].when : 0;
        if (!r.past && raceAt > now) {
            long sec = (long)(raceAt - now);
            String in = sec >= 2 * 86400 ? "IN " + String(sec / 86400) + " DAYS"
                      : sec >= 3600     ? "IN " + String(sec / 3600) + " HOURS"
                                        : "IN " + String(max(1L, sec / 60)) + " MIN";
            lv_obj_t *cd = text(hdr, &F_SMALL, 0xFFFFFF, 600, 24, in.c_str(), 176);
            lv_obj_set_style_text_align(cd, LV_TEXT_ALIGN_RIGHT, 0);
            spaced(cd);
        }

        // ---- left: the track
        text(s, &F_HEAD, 0xFFFFFF, 24, 82, r.name, 372);
        text(s, &F_BODY, 0xD8D8D8, 24, 120, r.circuitName, 372);
        text(s, &F_BODY, 0x8A8A8A, 24, 142, (String(r.locality) + " · " + r.country).c_str(), 372);

        const CircuitFacts *f = circuitFacts(r.circuitId);
        if (f) {
            char buf[32];
            snprintf(buf, sizeof(buf), "%.3f km", f->lengthKm);
            factTile(s, 24, 176, 180, "LAP LENGTH", buf);
            snprintf(buf, sizeof(buf), "%.1f km", f->lengthKm * f->laps);
            factTile(s, 216, 176, 180, "RACE DISTANCE", buf);
            factTile(s, 24, 250, 116, "LAPS", String(f->laps));
            factTile(s, 152, 250, 116, "TURNS", String(f->turns));
            factTile(s, 280, 250, 116, "FIRST GP", String(f->firstGp));
            lv_obj_t *rc = box(s, 24, 324, 372, 80, 0x1C1C1C, 10);
            lv_obj_t *rl = text(rc, &F_SMALL, 0x8A8A8A, 12, 8, "LAP RECORD");
            spaced(rl, 1);
            if (f->lapRecord[0]) {
                text(rc, &F_LARGE, 0xFFFFFF, 12, 26, f->lapRecord);
                text(rc, &F_BODY, 0xA8A8A8, 12, 52, f->recordBy, 350);
            } else text(rc, &F_BODY, 0xA8A8A8, 12, 32, "New circuit, no record yet", 350);
        } else {
            text(s, &F_BODY, 0x8A8A8A, 24, 186, "No track facts for this circuit yet.", 372);
        }

        box(s, 408, 84, 1, 380, 0x2A2A2A);

        // ---- right top: weekend schedule, local time
        lv_obj_t *wl = text(s, &F_SMALL, t.highlight, 424, 82, r.past ? "RACE WEEKEND" : "RACE WEEKEND · YOUR TIME");
        spaced(wl);
        int nextIdx = -1;
        for (int i = 0; i < r.sessionCount; i++)
            if (r.sessions[i].when + 3600 > now) { nextIdx = i; break; }
        for (int i = 0; i < r.sessionCount; i++) {
            const RaceSession &rs = r.sessions[i];
            int y = 104 + i * 26;
            bool done = rs.when + 3600 <= now;
            uint32_t c = i == nextIdx ? t.highlight : done ? 0x6A6A6A : 0xFFFFFF;
            text(s, i == r.sessionCount - 1 ? &F_LARGE : &F_BODY, c, 424, y - (i == r.sessionCount - 1 ? 3 : 0), rs.name, 140);
            lv_obj_t *tm = text(s, &F_BODY, done ? 0x6A6A6A : 0xD8D8D8, 560, y,
                                fmtLocal(rs.when, "%a %b %e · %l:%M %p").c_str(), 216);
            lv_obj_set_style_text_align(tm, LV_TEXT_ALIGN_RIGHT, 0);
        }

        // ---- right bottom: the driver's record here
        int y0 = 104 + max(r.sessionCount, 5) * 26 + 10;
        box(s, 424, y0 - 6, 352, 1, 0x2A2A2A);
        String who = haveDriver ? upper(d.last) + " AT THIS TRACK" : "YOUR DRIVER AT THIS TRACK";
        lv_obj_t *dl = text(s, &F_SMALL, t.highlight, 424, y0, who.c_str(), 352);
        spaced(dl);
        if (!haveDriver) {
            text(s, &F_BODY, 0xA8A8A8, 424, y0 + 24, "Pick a driver in Settings.", 352);
        } else if (!r.historyValid) {
            text(s, &F_BODY, 0xA8A8A8, 424, y0 + 24, "Loading…", 352);
        } else if (!r.starts) {
            text(s, &F_BODY, 0xD8D8D8, 424, y0 + 24, ("First race here for " + String(d.first) + " " + d.last + ".").c_str(), 352);
        } else {
            struct { const char *label; String val; } stats[] = {
                {"STARTS", String(r.starts)}, {"WINS", String(r.wins)},
                {"PODIUMS", String(r.podiums)}, {"BEST", r.bestFinish ? "P" + String(r.bestFinish) : String("—")},
            };
            for (int i = 0; i < 4; i++) {
                int x = 424 + i * 88;
                text(s, &F_LARGE, 0xFFFFFF, x, y0 + 20, stats[i].val.c_str());
                lv_obj_t *sl = text(s, &F_SMALL, 0x8A8A8A, x, y0 + 46, stats[i].label);
                spaced(sl, 1);
            }
            // Year-by-year, newest first; scrolls if it doesn't fit.
            int ly = y0 + 70;
            lv_obj_t *list = lv_obj_create(s);
            lv_obj_remove_style_all(list);
            lv_obj_set_pos(list, SX(424), SY(ly));
            lv_obj_set_size(list, SX(352), SY(472 - ly));
            lv_obj_set_scroll_dir(list, LV_DIR_VER);
            lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
            lv_obj_set_style_width(list, SX(3), LV_PART_SCROLLBAR);
            lv_obj_set_style_bg_color(list, lv_color_hex(t.highlight), LV_PART_SCROLLBAR);
            lv_obj_set_style_bg_opa(list, LV_OPA_70, LV_PART_SCROLLBAR);
            for (int i = 0; i < r.rowCount; i++) {
                const HistoryRow &h = r.rows[i];
                int y = i * 26;
                text(list, &F_BODY, 0x8A8A8A, 0, y, String(h.season).c_str());
                text(list, &F_BODY, 0xD8D8D8, 52, y, h.team, 150);
                String grid = h.grid ? "from P" + String(h.grid) : String("from pits");
                text(list, &F_BODY, 0x8A8A8A, 210, y, grid.c_str(), 90);
                bool podium = h.result[0] == 'P' && atoi(h.result + 1) <= 3;
                lv_obj_t *res = text(list, &F_BODY, podium ? t.highlight : 0xFFFFFF, 290, y, h.result, 54);
                lv_obj_set_style_text_align(res, LV_TEXT_ALIGN_RIGHT, 0);
            }
        }
    }

    lv_obj_t *old = scrRace;
    scrRace = s;
    lv_screen_load(s);
    if (old) lv_obj_delete(old);
}

// ---------------------------------------------------------------- live screen

static struct {
    lv_obj_t *chip, *chipLbl, *session, *lap, *pos, *name, *team;
    lv_obj_t *gapTitle, *gapVal, *tyreVal, *speedVal, *thr, *brk;
    lv_obj_t *rowBg[3], *rowPos[3], *rowStripe[3], *rowCode[3], *rowGap[3];
    lv_obj_t *rc;
    TeamTheme theme;
} L;

static void liveEvent(lv_event_t *e) {
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_LONG_PRESSED) openSettings();
    else if (c == LV_EVENT_SHORT_CLICKED) uiShowStatus();
}

static lv_obj_t *tile(lv_obj_t *parent, int x, int y, const TeamTheme &t, const char *label, lv_obj_t **title) {
    lv_obj_t *c = box(parent, x, y, 182, 80, t.solidPanel ? 0x111111 : t.bg, 10);
    *title = text(c, &F_SMALL, t.muted, 12, 8, label);
    spaced(*title, 1);
    return c;
}

static void buildLive(const TeamTheme &t) {
    L.theme = t;
    lv_obj_t *s = newScreen(t.bg);
    lv_obj_add_event_cb(s, liveEvent, LV_EVENT_LONG_PRESSED, nullptr);
    lv_obj_add_event_cb(s, liveEvent, LV_EVENT_SHORT_CLICKED, nullptr);

    lv_obj_t *hdr = box(s, 0, 0, 800, 44, t.card);
    box(s, 0, 44, 800, 3, t.accent);
    L.chip = box(hdr, 20, 10, 96, 24, LIVE_RED, 12);
    L.chipLbl = text(L.chip, &F_SMALL, 0xFFFFFF, 0, 0, "LIVE");
    spaced(L.chipLbl, 1);
    lv_obj_center(L.chipLbl);
    L.session = oneLine(text(hdr, &F_LARGE, 0xFFFFFF, 130, 8, "", 480));
    L.lap = text(hdr, &F_LARGE, 0xFFFFFF, 620, 8, "", 160);
    lv_obj_set_style_text_align(L.lap, LV_TEXT_ALIGN_RIGHT, 0);

    lv_obj_t *p = box(s, 0, 47, 420, 433, t.panel);
    if (!t.solidPanel) box(s, 414, 47, 6, 433, t.accent);
    L.pos = text(p, &F_NUMBER, t.solidPanel ? t.panelText : t.highlight, 20, 6, "P–");
    L.name = text(p, &F_HEAD, t.panelText, 24, 150, "", 370);
    L.team = text(p, &F_BODY, t.solidPanel ? t.panelText : t.muted, 24, 186, "", 370);

    lv_obj_t *t1 = tile(p, 24, 232, t, "GAP TO LEADER", &L.gapTitle);
    L.gapVal = text(t1, &F_HEAD, t.highlight, 12, 30, "—");
    lv_obj_t *dummy;
    lv_obj_t *t2 = tile(p, 214, 232, t, "TYRE · STOPS", &dummy);
    L.tyreVal = text(t2, &F_HEAD, 0xFFFFFF, 12, 30, "—", 160);
    lv_obj_t *t3 = tile(p, 24, 320, t, "SPEED · GEAR", &dummy);
    L.speedVal = text(t3, &F_HEAD, 0xFFFFFF, 12, 30, "—", 160);
    lv_obj_t *t4 = tile(p, 214, 320, t, "THROTTLE · BRAKE", &dummy);
    L.thr = lv_bar_create(t4);
    L.brk = lv_bar_create(t4);
    lv_obj_t *bars[2] = {L.thr, L.brk};
    uint32_t barCol[2] = {0x2ECC71, LIVE_RED};
    for (int i = 0; i < 2; i++) {
        lv_obj_set_pos(bars[i], SX(12), SY(34 + i * 20));
        lv_obj_set_size(bars[i], SX(158), SY(10));
        lv_bar_set_range(bars[i], 0, 100);
        lv_obj_set_style_bg_color(bars[i], lv_color_hex(0x333333), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(bars[i], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_color(bars[i], lv_color_hex(barCol[i]), LV_PART_INDICATOR);
        lv_obj_set_style_anim_duration(bars[i], 0, 0);
    }

    lv_obj_t *tl = text(s, &F_SMALL, t.highlight, 442, 64, "TIMING");
    spaced(tl);
    for (int i = 0; i < 3; i++) {
        int y = 90 + i * 52;
        L.rowBg[i] = box(s, 442, y, 336, 44, t.card, 8);
        L.rowPos[i] = text(L.rowBg[i], &F_LARGE, 0xFFFFFF, 12, 8, "");
        L.rowStripe[i] = box(L.rowBg[i], 52, 10, 4, 24, 0x888888);
        L.rowCode[i] = text(L.rowBg[i], &F_LARGE, 0xFFFFFF, 66, 8, "");
        L.rowGap[i] = text(L.rowBg[i], &F_BODY, t.muted, 200, 12, "", 124);
        lv_obj_set_style_text_align(L.rowGap[i], LV_TEXT_ALIGN_RIGHT, 0);
    }
    lv_obj_t *rcb = box(s, 442, 260, 336, 120, t.card, 10);
    lv_obj_t *rcl = text(rcb, &F_SMALL, t.muted, 14, 10, "RACE CONTROL");
    spaced(rcl);
    L.rc = text(rcb, &F_BODY, 0xFFFFFF, 14, 32, "", 308);
    lv_label_set_long_mode(L.rc, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(L.rc, SY(80));
    button(s, 442, 392, 100, 68, "MAP", 0xFFFFFF, 0x111111, openMap);
    button(s, 550, 392, 128, 68, "SECTORS", 0xFFFFFF, 0x111111, openSectors);
    button(s, 686, 392, 92, 68, "STATUS", t.card, 0xFFFFFF, [](lv_event_t *) { uiShowStatus(); });

    lv_obj_t *old = scrLive;
    scrLive = s;
    if (old) {
        if (lv_screen_active() == old) lv_screen_load(s);
        lv_obj_delete(old);
    }
}

static void updateLive() {
    LiveData lv;
    DriverEntry d{};
    bool haveDriver = false;
    {
        Lock l;
        lv = app.live;
        const DriverEntry *pd = findDriver(settings.driverNumber);
        if (pd) { d = *pd; haveDriver = true; }
    }
    if (!lv.active) {
        lv_obj_t *a = lv_screen_active();
        if (a == scrLive || (scrMap && a == scrMap) || (scrSectors && a == scrSectors)) uiShowStatus();
        return;
    }
    updateMapHeader();
    updateSectorsHeader();
    lv_label_set_text(L.chipLbl, lv.replay ? "REPLAY" : "LIVE");
    lv_label_set_text(L.session, upper(lv.sessionName).c_str());
    if (lv.lap) lv_label_set_text_fmt(L.lap, "LAP %d", lv.lap);
    if (lv.position) lv_label_set_text_fmt(L.pos, "P%d", lv.position);
    if (haveDriver) {
        lv_label_set_text(L.name, upper(d.last).c_str());
        lv_label_set_text_fmt(L.team, "#%d · %s", d.number, d.team);
    }
    if (lv.position == 1) {
        lv_label_set_text(L.gapTitle, "LEAD OVER P2");
        String lead = "—";
        for (int i = 0; i < lv.topCount; i++)
            if (lv.top[i].pos == 2) lead = lv.top[i].gap;
        lv_label_set_text(L.gapVal, (lead + "s").c_str());
    } else {
        lv_label_set_text(L.gapTitle, "GAP TO LEADER");
        String g = lv.gapToLeader[0] ? String(lv.gapToLeader) : String("—");
        if (g.startsWith("+") && isdigit((unsigned char)g[1])) g += "s";
        lv_label_set_text(L.gapVal, g.c_str());
    }
    String tyre = lv.compound[0] ? upper(lv.compound) : String("—");
    tyre += " · " + String(lv.stops);
    lv_label_set_text(L.tyreVal, tyre.c_str());
    int spd = settings.useMph ? (int)lroundf(lv.speedKmh * 0.621371f) : lv.speedKmh;
    lv_label_set_text_fmt(L.speedVal, "%d %s · %d", spd, settings.useMph ? "mph" : "km/h", lv.gear);
    lv_bar_set_value(L.thr, constrain(lv.throttle, 0, 100), LV_ANIM_OFF);
    lv_bar_set_value(L.brk, lv.braking ? 100 : 0, LV_ANIM_OFF);

    for (int i = 0; i < 3; i++) {
        bool has = i < lv.topCount;
        if (!has) { lv_obj_add_flag(L.rowBg[i], LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(L.rowBg[i], LV_OBJ_FLAG_HIDDEN);
        const TimingRow &r = lv.top[i];
        bool mine = haveDriver && r.pos == lv.position && r.pos;
        lv_label_set_text_fmt(L.rowPos[i], "%d", r.pos);
        lv_label_set_text(L.rowCode[i], liveAcronym(r.number));
        lv_label_set_text(L.rowGap[i], r.gap);
        const char *tc = liveTeamColour(r.number);
        uint32_t stripe = tc && *tc ? strtoul(tc, nullptr, 16) : 0x888888;
        uint32_t bg = mine ? L.theme.highlight : L.theme.card;
        uint32_t fg = mine ? (L.theme.solidPanel ? 0x111111 : L.theme.bg) : 0xFFFFFF;
        lv_obj_set_style_bg_color(L.rowBg[i], lv_color_hex(bg), 0);
        lv_obj_set_style_bg_color(L.rowStripe[i], lv_color_hex(mine ? fg : stripe), 0);
        lv_obj_set_style_text_color(L.rowPos[i], lv_color_hex(fg), 0);
        lv_obj_set_style_text_color(L.rowCode[i], lv_color_hex(fg), 0);
        lv_obj_set_style_text_color(L.rowGap[i], lv_color_hex(mine ? fg : L.theme.muted), 0);
    }
    if (lv.raceControl[0]) lv_label_set_text(L.rc, lv.raceControl);
}

static void openLive() {
    updateLive();
    loadScreen(scrLive);
}

// ---------------------------------------------------------------- track map

// One object draws everything itself (track, cars, running order): 22 cars as separate LVGL
// objects would cost internal RAM the 7" can't spare. Only the spots that changed are redrawn.
static struct {
    lv_obj_t *canvas, *chipLbl, *session, *lap, *note;
    int16_t *px, *py;               // outline in screen pixels (PSRAM)
    int n;
    uint32_t version;               // app.mapVersion the outline was fitted for
    float scale, cosA, sinA, offX, offY;
    struct Car { int16_t x, y; bool shown, stopped; uint32_t color; } car[100];
    uint8_t order[30];              // order[position] = car number
    int mine, leader;
    TeamTheme theme;
} M;

static const int MAP_W = 632, MAP_TOP = 47, MAP_H = 433;   // map area; the running order is to its right

static void mapToScreen(float x, float y, int &sx, int &sy) {
    sx = (int)lroundf((x * M.cosA - y * M.sinA) * M.scale + M.offX);
    sy = (int)lroundf(-(x * M.sinA + y * M.cosA) * M.scale + M.offY);   // OpenF1's y points up
}

// Turn the circuit to whichever angle fills the space best, then convert it to pixels once.
static void fitOutline() {
    static int16_t *raw = (int16_t *)heap_caps_malloc(MAP_OUTLINE * 4 * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!raw) return;
    int16_t *ox = raw, *oy = raw + MAP_OUTLINE;
    M.px = raw + 2 * MAP_OUTLINE;
    M.py = raw + 3 * MAP_OUTLINE;
    int count;
    {
        Lock l;
        M.version = app.mapVersion;
        count = app.map ? app.map->outlineCount : 0;
        if (count) {
            memcpy(ox, app.map->ox, count * sizeof(int16_t));
            memcpy(oy, app.map->oy, count * sizeof(int16_t));
        }
    }
    M.n = 0;
    if (!count) return;
    const float w = SX(MAP_W - 90), h = SY(MAP_H - 64);
    M.scale = 0;
    for (int deg = 0; deg < 180; deg += 5) {
        float c = cosf(deg * DEG_TO_RAD), s = sinf(deg * DEG_TO_RAD);
        float x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for (int i = 0; i < count; i++) {
            float x = ox[i] * c - oy[i] * s, y = ox[i] * s + oy[i] * c;
            x0 = min(x0, x); x1 = max(x1, x); y0 = min(y0, y); y1 = max(y1, y);
        }
        float k = min(w / max(1.0f, x1 - x0), h / max(1.0f, y1 - y0));
        if (k <= M.scale) continue;
        M.scale = k; M.cosA = c; M.sinA = s;
        M.offX = SX(MAP_W) / 2 - (x0 + x1) / 2 * k;
        M.offY = SY(MAP_TOP) + SY(MAP_H) / 2 + (y0 + y1) / 2 * k;
    }
    for (int i = 0; i < count; i++) {
        int sx, sy;
        mapToScreen(ox[i], oy[i], sx, sy);
        if (M.n && abs(sx - M.px[M.n - 1]) + abs(sy - M.py[M.n - 1]) < 3) continue;
        M.px[M.n] = sx; M.py[M.n] = sy; M.n++;
    }
}

// Everything a car's dot (and its name, if it has one) can cover.
static lv_area_t carArea(int x, int y, bool named) {
    int r = SY(11);
    lv_area_t a = {x - r, y - r, x + r, y + r};
    if (named) { a.x2 = x + SX(56); a.y1 = y - SY(13); a.y2 = y + SY(13); }
    return a;
}

static void drawMap(lv_event_t *e) {
    lv_layer_t *layer = lv_event_get_layer(e);
    const lv_area_t clip = layer->_clip_area;
    auto visible = [&](int x1, int y1, int x2, int y2) {
        return x2 >= clip.x1 && x1 <= clip.x2 && y2 >= clip.y1 && y1 <= clip.y2;
    };

    if (M.n) {
        lv_draw_line_dsc_t ln;
        lv_draw_line_dsc_init(&ln);
        ln.color = lv_color_hex(0x5A5A5A);
        ln.width = SY(8);
        ln.round_start = ln.round_end = 1;
        int pad = SY(8);
        for (int i = 0; i < M.n; i++) {
            int j = (i + 1) % M.n;
            if (!visible(min(M.px[i], M.px[j]) - pad, min(M.py[i], M.py[j]) - pad,
                         max(M.px[i], M.px[j]) + pad, max(M.py[i], M.py[j]) + pad)) continue;
            ln.p1.x = M.px[i]; ln.p1.y = M.py[i];
            ln.p2.x = M.px[j]; ln.p2.y = M.py[j];
            lv_draw_line(layer, &ln);
        }
        // Start/finish: a white bar across the track where the lap began
        int k = min(3, M.n - 1);
        float dx = M.px[k] - M.px[0], dy = M.py[k] - M.py[0], len = max(1.0f, sqrtf(dx * dx + dy * dy));
        float ax = -dy / len * SY(9), ay = dx / len * SY(9);
        ln.color = lv_color_hex(0xFFFFFF);
        ln.width = SY(3);
        ln.round_start = ln.round_end = 0;
        ln.p1.x = M.px[0] + (int)ax; ln.p1.y = M.py[0] + (int)ay;
        ln.p2.x = M.px[0] - (int)ax; ln.p2.y = M.py[0] - (int)ay;
        lv_draw_line(layer, &ln);
    }

    lv_draw_label_dsc_t lb;
    lv_draw_label_dsc_init(&lb);
    lb.font = &F_SMALL;
    const int fh = lv_font_get_line_height(&F_SMALL);

    auto drawCar = [&](int n) {
        const auto &c = M.car[n];
        bool mine = n == M.mine, named = mine || n == M.leader;
        lv_area_t a = carArea(c.x, c.y, named);
        if (!c.shown || !visible(a.x1, a.y1, a.x2, a.y2)) return;
        int r = mine ? SY(9) : c.stopped ? SY(5) : SY(6);
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = lv_color_hex(c.stopped ? 0x111111 : c.color);   // stopped (retired, parked): a hollow grey ring
        d.radius = LV_RADIUS_CIRCLE;
        d.border_color = lv_color_hex(mine ? 0xFFFFFF : c.stopped ? 0x6A6A6A : 0x111111);
        d.border_width = mine ? SY(3) : c.stopped ? 2 : 1;
        lv_area_t dot = {c.x - r, c.y - r, c.x + r, c.y + r};
        lv_draw_rect(layer, &d, &dot);
        if (named) {
            lb.color = lv_color_hex(mine ? M.theme.highlight : 0xFFFFFF);
            lb.text = liveAcronym(n);
            lb.text_local = 0;
            lv_area_t ta = {c.x + SX(13), c.y - fh / 2, c.x + SX(55), c.y - fh / 2 + fh};
            lv_draw_label(layer, &lb, &ta);
        }
    };
    for (int n = 1; n < 100; n++) if (n != M.mine && n != M.leader) drawCar(n);
    if (M.leader != M.mine) drawCar(M.leader);
    drawCar(M.mine);   // ours on top

    // Running order
    if (clip.x2 < SX(MAP_W)) return;
    for (int p = 1; p <= 22; p++) {
        int n = M.order[p];
        int y = SY(MAP_TOP + 4) + (p - 1) * SY(427) / 22;
        int rowH = SY(427) / 22;
        if (!n || !visible(SX(MAP_W), y, SCREEN_W, y + rowH)) continue;
        bool mine = n == M.mine;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        if (mine) {
            d.bg_color = lv_color_hex(M.theme.highlight);
            d.radius = 4;
            lv_area_t ra = {SX(MAP_W + 8), y, SX(792), y + rowH - 1};
            lv_draw_rect(layer, &d, &ra);
        }
        d.radius = 0;
        d.bg_color = lv_color_hex(M.car[n].color);
        lv_area_t sa = {SX(MAP_W + 48), y + 3, SX(MAP_W + 52), y + rowH - 4};
        lv_draw_rect(layer, &d, &sa);
        char num[4];
        snprintf(num, sizeof(num), "%d", p);
        lb.color = lv_color_hex(mine ? 0x111111 : M.car[n].stopped ? 0x6A6A6A : 0xFFFFFF);
        lb.text = num;
        lb.text_local = 1;
        int ty = y + (rowH - fh) / 2;
        lv_area_t na = {SX(MAP_W + 18), ty, SX(MAP_W + 44), ty + fh};
        lv_draw_label(layer, &lb, &na);
        lb.text = liveAcronym(n);
        lb.text_local = 0;
        lv_area_t ca = {SX(MAP_W + 62), ty, SX(790), ty + fh};
        lv_draw_label(layer, &lb, &ca);
    }
}

static void updateMapHeader() {
    if (!scrMap) return;
    char name[48];
    int lap;
    bool replay;
    {
        Lock l;
        strlcpy(name, app.live.sessionName, sizeof(name));
        lap = app.live.lap;
        replay = app.live.replay;
    }
    lv_label_set_text(M.chipLbl, replay ? "REPLAY" : "LIVE");
    lv_label_set_text(M.session, upper(name).c_str());
    if (lap) lv_label_set_text_fmt(M.lap, "LAP %d", lap);
}

// Ten times a second while the map is open: move the cars.
static void mapFrame() {
    uint32_t v;
    { Lock l; v = app.mapVersion; }
    if (v != M.version) {
        fitOutline();
        lv_obj_invalidate(M.canvas);
    }
    if (!M.n) return;

    static struct { float x, y; bool ok, stopped; } now[100];
    uint8_t order[30] = {0};
    {
        Lock l;
        const TrackMap &m = *app.map;
        int64_t ms = (int64_t)millis() + m.clockOffset;
        uint32_t step = ms / MAP_STEP_MS;
        float f = (ms % MAP_STEP_MS) / (float)MAP_STEP_MS;
        int a = step % MAP_SLOTS, b = (step + 1) % MAP_SLOTS;
        bool haveA = m.step[a] == step, haveB = m.step[b] == step + 1;
        for (int n = 1; n < 100; n++) {
            now[n].ok = haveA && m.x[n][a] != MAP_NONE;
            if (now[n].ok) {
                now[n].x = m.x[n][a]; now[n].y = m.y[n][a];
                if (haveB && m.x[n][b] != MAP_NONE) {
                    now[n].x += (m.x[n][b] - now[n].x) * f;
                    now[n].y += (m.y[n][b] - now[n].y) * f;
                }
            }
            // A car that hasn't moved 5 m in 10 s has stopped: retired, or parked in the pits.
            int back = (step + MAP_SLOTS - 20) % MAP_SLOTS;
            now[n].stopped = now[n].ok && m.step[back] == step - 20 && m.x[n][back] != MAP_NONE &&
                             abs(m.x[n][back] - m.x[n][a]) + abs(m.y[n][back] - m.y[n][a]) < 50;
            if (m.pos[n] > 0 && m.pos[n] < 30) order[m.pos[n]] = n;
        }
    }

    int leader = order[1], mine = 0;
    for (int n = 1; n < 100; n++) if (liveIsMine(n)) mine = n;
    if (memcmp(order, M.order, sizeof(order)) || leader != M.leader || mine != M.mine) {
        memcpy(M.order, order, sizeof(order));
        M.leader = leader;
        M.mine = mine;
        lv_obj_invalidate(M.canvas);
    }
    bool any = false;
    for (int n = 1; n < 100; n++) {
        auto &c = M.car[n];
        any |= c.shown;
        if (!now[n].ok) continue;   // no fresh sample: leave it where it was
        int sx, sy;
        mapToScreen(now[n].x, now[n].y, sx, sy);
        if (now[n].stopped != c.stopped) {   // restyle the dot and its row in the running order
            c.stopped = now[n].stopped;
            lv_area_t column = {SX(MAP_W), 0, SCREEN_W - 1, SCREEN_H - 1};
            lv_obj_invalidate_area(M.canvas, &column);
            if (c.shown) {
                lv_area_t here = carArea(c.x, c.y, n == M.mine || n == M.leader);
                lv_obj_invalidate_area(M.canvas, &here);
            }
        }
        if (c.shown && sx == c.x && sy == c.y) continue;
        bool named = n == M.mine || n == M.leader;
        lv_area_t area = carArea(sx, sy, named);
        if (c.shown) {
            lv_area_t old = carArea(c.x, c.y, named);
            if (abs(sx - c.x) + abs(sy - c.y) < SX(60)) {   // one area covering both spots
                area.x1 = min(area.x1, old.x1); area.y1 = min(area.y1, old.y1);
                area.x2 = max(area.x2, old.x2); area.y2 = max(area.y2, old.y2);
            } else lv_obj_invalidate_area(M.canvas, &old);
        } else {
            const char *tc = liveTeamColour(n);
            c.color = tc && *tc ? strtoul(tc, nullptr, 16) : 0x888888;
            lv_area_t column = {SX(MAP_W), 0, SCREEN_W - 1, SCREEN_H - 1};   // its colour stripe in the running order
            lv_obj_invalidate_area(M.canvas, &column);
        }
        c.x = sx; c.y = sy; c.shown = true;
        any = true;
        lv_obj_invalidate_area(M.canvas, &area);
    }
    if (any != lv_obj_has_flag(M.note, LV_OBJ_FLAG_HIDDEN)) {
        if (any) lv_obj_add_flag(M.note, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(M.note, LV_OBJ_FLAG_HIDDEN);
    }
}

static void onMapBack(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) openSettings();
    else openLive();
}

static void openMap(lv_event_t *) {
    const TeamTheme &t = S.theme;
    M = {};
    M.theme = t;
    lv_obj_t *s = newScreen(0x111111);
    lv_obj_add_event_cb(s, onMapBack, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_add_event_cb(s, onMapBack, LV_EVENT_LONG_PRESSED, nullptr);
    M.canvas = lv_obj_create(s);
    lv_obj_remove_style_all(M.canvas);
    lv_obj_set_size(M.canvas, SCREEN_W, SCREEN_H);
    lv_obj_remove_flag(M.canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(M.canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(M.canvas, drawMap, LV_EVENT_DRAW_MAIN, nullptr);

    lv_obj_t *hdr = box(s, 0, 0, 800, 44, 0x1C1C1C);
    box(s, 0, 44, 800, 3, t.accent);
    button(hdr, 8, 4, 52, 36, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, onMapBack, nullptr, &F_ICON);
    lv_obj_t *chip = box(hdr, 72, 10, 96, 24, LIVE_RED, 12);
    M.chipLbl = text(chip, &F_SMALL, 0xFFFFFF, 0, 0, "LIVE");
    spaced(M.chipLbl, 1);
    lv_obj_center(M.chipLbl);
    M.session = oneLine(text(hdr, &F_LARGE, 0xFFFFFF, 182, 8, "", 330));
    button(hdr, 520, 4, 104, 36, "SECTORS", 0x2A2A2A, 0xFFFFFF, openSectors, nullptr, &F_SMALL);
    M.lap = text(hdr, &F_LARGE, 0xFFFFFF, 640, 8, "", 140);
    lv_obj_set_style_text_align(M.lap, LV_TEXT_ALIGN_RIGHT, 0);
    M.note = text(s, &F_BODY, 0xA8A8A8, 24, 64, "Loading the track and cars…");

    fitOutline();
    lv_obj_t *old = scrMap;
    scrMap = s;
    updateMapHeader();
    lv_screen_load(s);
    if (old) lv_obj_delete(old);
}

// ---------------------------------------------------------------- mini-sectors

// One row per car in race order, with a light for every timing segment of its current lap: dark
// until the car gets there, then yellow, green (its best) or purple (fastest of anyone). Like the
// map, one object draws it all and only the rows that changed are redrawn.
struct SectorRow { uint8_t lit[MAX_SEGMENTS]; int16_t lap; bool stale; };
static struct {
    lv_obj_t *canvas, *chipLbl, *session, *lap;
    uint8_t count[3];               // segments per sector for this circuit (0 = not known yet)
    uint8_t order[30];              // order[position] = car number
    SectorRow row[100];
    int mine;
    TeamTheme theme;
} Q;

static const int Q_TOP = 52, Q_ROWS = 22;
static int qRowY(int p) { return SY(Q_TOP) + (p - 1) * SY(480 - Q_TOP - 4) / Q_ROWS; }
static int qRowH() { return SY(480 - Q_TOP - 4) / Q_ROWS; }

static uint32_t segColour(uint8_t s) {
    switch (s) {
    case SEG_YELLOW: return 0xF2C200;
    case SEG_GREEN: return 0x2BD46A;
    case SEG_PURPLE: return 0xB04DFF;
    case SEG_PIT: return 0x3A7BD5;
    case SEG_OTHER: return 0x8A8A8A;
    default: return 0x2A2A2A;
    }
}

static void drawSectors(lv_event_t *e) {
    lv_layer_t *layer = lv_event_get_layer(e);
    const lv_area_t clip = layer->_clip_area;
    int total = Q.count[0] + Q.count[1] + Q.count[2];
    const int rowH = qRowH(), fh = lv_font_get_line_height(&F_SMALL);
    const int x0 = SX(132), x1 = SX(788);
    const int gap = 2, sectorGap = SX(8);
    int segW = total ? (x1 - x0 - 2 * sectorGap - (total - 1) * gap) / total : 0;

    lv_draw_label_dsc_t lb;
    lv_draw_label_dsc_init(&lb);
    lb.font = &F_SMALL;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);

    for (int p = 1; p <= Q_ROWS; p++) {
        int n = Q.order[p];
        int y = qRowY(p);
        if (!n || y > clip.y2 || y + rowH < clip.y1) continue;
        const auto &r = Q.row[n];
        bool mine = n == Q.mine;
        if (mine) {
            d.bg_color = lv_color_hex(Q.theme.highlight);
            d.radius = 4;
            lv_area_t ra = {SX(8), y, SX(124), y + rowH - 2};
            lv_draw_rect(layer, &d, &ra);
        }
        uint32_t txt = mine ? 0x111111 : r.stale ? 0x6A6A6A : 0xFFFFFF;
        char num[4];
        snprintf(num, sizeof(num), "%d", p);
        lb.color = lv_color_hex(txt);
        lb.text = num;
        lb.text_local = 1;
        int ty = y + (rowH - 2 - fh) / 2;
        lv_area_t na = {SX(14), ty, SX(42), ty + fh};
        lv_draw_label(layer, &lb, &na);
        const char *tc = liveTeamColour(n);
        d.bg_color = lv_color_hex(mine ? 0x111111 : tc && *tc ? strtoul(tc, nullptr, 16) : 0x888888);
        d.radius = 0;
        lv_area_t sa = {SX(46), y + 3, SX(49), y + rowH - 5};
        lv_draw_rect(layer, &d, &sa);
        lb.text = liveAcronym(n);
        lb.text_local = 0;
        lv_area_t ca = {SX(56), ty, SX(122), ty + fh};
        lv_draw_label(layer, &lb, &ca);

        d.radius = 2;
        int x = x0;
        for (int s = 0, k = 0; s < 3; s++) {
            for (int i = 0; i < Q.count[s]; i++, k++) {
                d.bg_color = lv_color_hex(segColour(r.lit[k]));
                lv_area_t ba = {x, y + 3, x + segW - 1, y + rowH - 5};
                lv_draw_rect(layer, &d, &ba);
                x += segW + gap;
            }
            x += sectorGap - gap;
        }
    }
    if (!total) {
        lb.color = lv_color_hex(0xA8A8A8);
        lb.text = "Waiting for the first completed lap…";
        lb.text_local = 0;
        lb.font = &F_BODY;
        lv_area_t a = {SX(132), SY(Q_TOP + 8), SX(788), SY(Q_TOP + 40)};
        lv_draw_label(layer, &lb, &a);
    }
}

// Ten times a second: work out which segments each car has passed by now.
static void sectorsFrame() {
    static TrackMap *copy = nullptr;   // the network task's latest data, copied out under the lock
    if (!copy) copy = (TrackMap *)heap_caps_malloc(sizeof(TrackMap), MALLOC_CAP_SPIRAM);
    if (!copy) return;
    int64_t now;
    {
        Lock l;
        if (!app.map) return;
        now = (int64_t)millis() + app.map->clockOffset;
        memcpy(copy->pos, app.map->pos, sizeof(copy->pos));
        memcpy(copy->laps, app.map->laps, sizeof(copy->laps));
    }
    uint8_t order[30] = {0};
    for (int n = 1; n < 100; n++)
        if (copy->pos[n] > 0 && copy->pos[n] < 30) order[copy->pos[n]] = n;
    int mine = 0;
    for (int n = 1; n < 100; n++) if (liveIsMine(n)) mine = n;

    bool all = false;
    if (!Q.count[0] && !Q.count[1] && !Q.count[2]) {   // learn the circuit's segment layout once
        for (int n = 1; n < 100 && !Q.count[0]; n++)
            for (const auto &l : copy->laps[n])
                if (l.lap && l.count[0] && l.count[1] && l.count[2]) { memcpy(Q.count, l.count, 3); all = true; break; }
    }
    if (memcmp(order, Q.order, sizeof(order)) || mine != Q.mine) {
        memcpy(Q.order, order, sizeof(order));
        Q.mine = mine;
        all = true;
    }
    for (int p = 1; p <= Q_ROWS; p++) {
        int n = order[p];
        if (!n) continue;
        // The car's lap in progress at `now`: the later of its two laps that has started.
        const SectorLap *cur = nullptr;
        for (const auto &l : copy->laps[n])
            if (l.lap && l.startMs <= now && (!cur || l.lap > cur->lap)) cur = &l;
        SectorRow r = {};
        if (cur) {
            r.lap = cur->lap;
            r.stale = now - cur->startMs > 180000;   // no new lap for 3 minutes: retired or stopped
        }
        if (cur && !r.stale) {   // a stopped car's strip stays dark rather than showing an old lap
            int64_t t = cur->startMs;
            for (int s = 0, k = 0; s < 3; s++) {
                int c = cur->count[s] ? cur->count[s] : Q.count[s];
                for (int i = 0; i < c && k < MAX_SEGMENTS; i++, k++) {
                    // OpenF1 doesn't say where each segment ends, so they're spread evenly over the
                    // sector's time; without a sector time yet, show whatever colour has arrived.
                    bool passed = cur->durMs[s] ? t + (int64_t)cur->durMs[s] * (i + 1) / c <= now : true;
                    if (passed && cur->seg[k] != SEG_NONE) r.lit[k] = cur->seg[k];
                }
                t += cur->durMs[s];
            }
        }
        if (!all && !memcmp(&r, &Q.row[n], sizeof(r))) continue;
        Q.row[n] = r;
        lv_area_t a = {0, qRowY(p), SCREEN_W - 1, qRowY(p) + qRowH() - 1};
        lv_obj_invalidate_area(Q.canvas, &a);
    }
    if (all) lv_obj_invalidate(Q.canvas);
}

static void updateSectorsHeader() {
    if (!scrSectors) return;
    char name[48];
    int lap;
    bool replay;
    {
        Lock l;
        strlcpy(name, app.live.sessionName, sizeof(name));
        lap = app.live.lap;
        replay = app.live.replay;
    }
    lv_label_set_text(Q.chipLbl, replay ? "REPLAY" : "LIVE");
    lv_label_set_text(Q.session, upper(name).c_str());
    if (lap) lv_label_set_text_fmt(Q.lap, "LAP %d", lap);
}

static void openSectors(lv_event_t *) {
    const TeamTheme &t = S.theme;
    Q = {};
    Q.theme = t;
    lv_obj_t *s = newScreen(0x111111);
    lv_obj_add_event_cb(s, onMapBack, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_obj_add_event_cb(s, onMapBack, LV_EVENT_LONG_PRESSED, nullptr);
    Q.canvas = lv_obj_create(s);
    lv_obj_remove_style_all(Q.canvas);
    lv_obj_set_size(Q.canvas, SCREEN_W, SCREEN_H);
    lv_obj_remove_flag(Q.canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(Q.canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(Q.canvas, drawSectors, LV_EVENT_DRAW_MAIN, nullptr);

    lv_obj_t *hdr = box(s, 0, 0, 800, 44, 0x1C1C1C);
    box(s, 0, 44, 800, 3, t.accent);
    button(hdr, 8, 4, 52, 36, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, onMapBack, nullptr, &F_ICON);
    lv_obj_t *chip = box(hdr, 72, 10, 96, 24, LIVE_RED, 12);
    Q.chipLbl = text(chip, &F_SMALL, 0xFFFFFF, 0, 0, "LIVE");
    spaced(Q.chipLbl, 1);
    lv_obj_center(Q.chipLbl);
    Q.session = oneLine(text(hdr, &F_LARGE, 0xFFFFFF, 182, 8, "", 200));
    // Legend: what the colours mean, laid out from the right by measured text width so it never
    // runs into the MAP button whatever the font size.
    button(hdr, 638, 4, 64, 36, "MAP", 0x2A2A2A, 0xFFFFFF, openMap, nullptr, &F_SMALL);
    const struct { uint32_t c; const char *l; } key[] = {{0x2BD46A, "PERSONAL BEST"}, {0xB04DFF, "FASTEST"}};
    int right = SX(626);
    for (auto &k : key) {
        lv_obj_t *kl = text(hdr, &F_SMALL, 0xA8A8A8, 0, 14, k.l);
        spaced(kl, 1);
        lv_obj_update_layout(kl);
        int w = lv_obj_get_width(kl);
        lv_obj_set_x(kl, right - w);
        lv_obj_t *sw = box(hdr, 0, 17, 10, 10, k.c, 2);
        lv_obj_set_x(sw, right - w - SX(16));
        right -= w + SX(34);
    }
    Q.lap = text(hdr, &F_LARGE, 0xFFFFFF, 708, 8, "", 84);
    lv_obj_set_style_text_align(Q.lap, LV_TEXT_ALIGN_RIGHT, 0);

    lv_obj_t *old = scrSectors;
    scrSectors = s;
    updateSectorsHeader();
    lv_screen_load(s);
    if (old) lv_obj_delete(old);
}

// ---------------------------------------------------------------- team radio banner

// A pill on the top layer over the live, map and sector screens while a clip plays (or, without a
// speaker, for a few seconds when one aired). Tap it to hear the clip again.
static struct {
    lv_obj_t *box, *stripe, *who, *state;
    uint32_t lastSeq;
    uint32_t shownAt;
    char url[208];
} R;

static void onRadioTap(lv_event_t *) {
    if (R.url[0] && radioHasSpeaker()) {
        radioPlay(R.url, settings.radioVolume);
        R.shownAt = millis();
    }
}

static void radioBanner(int driver) {
    if (!R.box) {
        R.box = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(R.box);
        lv_obj_set_size(R.box, SX(380), SY(56));
        lv_obj_align(R.box, LV_ALIGN_TOP_MID, 0, SY(54));
        lv_obj_set_style_bg_color(R.box, lv_color_hex(0x1C1C1C), 0);
        lv_obj_set_style_bg_opa(R.box, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(R.box, SY(28), 0);
        lv_obj_set_style_border_width(R.box, 2, 0);
        lv_obj_set_style_shadow_width(R.box, SY(18), 0);
        lv_obj_set_style_shadow_opa(R.box, LV_OPA_60, 0);
        lv_obj_add_flag(R.box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(R.box, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(R.box, onRadioTap, LV_EVENT_CLICKED, nullptr);
        R.stripe = lv_obj_create(R.box);
        lv_obj_remove_style_all(R.stripe);
        lv_obj_set_size(R.stripe, SX(6), SY(32));
        lv_obj_set_style_bg_opa(R.stripe, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(R.stripe, 3, 0);
        lv_obj_align(R.stripe, LV_ALIGN_LEFT_MID, SX(20), 0);
        lv_obj_t *t = text(R.box, &F_SMALL, 0xA8A8A8, 0, 0, "TEAM RADIO");
        spaced(t, 2);
        lv_obj_align(t, LV_ALIGN_LEFT_MID, SX(36), 0);
        R.who = text(R.box, &F_LARGE, 0xFFFFFF, 0, 0, "");
        lv_obj_align(R.who, LV_ALIGN_LEFT_MID, SX(160), 0);
        R.state = text(R.box, &F_SMALL, 0xA8A8A8, 0, 0, "");
        spaced(R.state, 1);
        lv_obj_align(R.state, LV_ALIGN_RIGHT_MID, SX(-22), 0);
    }
    const char *tc = liveTeamColour(driver);
    uint32_t c = tc && *tc ? strtoul(tc, nullptr, 16) : 0xFFFFFF;
    lv_obj_set_style_bg_color(R.stripe, lv_color_hex(c), 0);
    lv_obj_set_style_border_color(R.box, lv_color_hex(c), 0);
    lv_label_set_text(R.who, liveAcronym(driver));
    lv_obj_remove_flag(R.box, LV_OBJ_FLAG_HIDDEN);
    R.shownAt = millis();
}

// Five times a second: announce/play any clip whose air time the shown race has reached.
static void radioTick(bool liveActive, bool onLiveScreen) {
    if (R.box && !lv_obj_has_flag(R.box, LV_OBJ_FLAG_HIDDEN)) {
        bool keep = onLiveScreen && (radioPlaying() || millis() - R.shownAt < (radioHasSpeaker() ? 2500u : 10000u));
        if (!keep) lv_obj_add_flag(R.box, LV_OBJ_FLAG_HIDDEN);
        else lv_label_set_text(R.state, radioHasSpeaker() ? (radioPlaying() ? LV_SYMBOL_VOLUME_MAX "  PLAYING" : "TAP TO REPLAY") : "");
    }
    RadioClip next = {};
    int64_t shownNow;
    {
        Lock l;
        if (!liveActive) { R.lastSeq = app.radioSeq; return; }
        shownNow = (int64_t)millis() + app.live.shownOffsetMs;
        while (R.lastSeq < app.radioSeq) {
            const RadioClip &c = app.radio[(R.lastSeq + 1) % RADIO_CLIPS];
            if (c.seq != R.lastSeq + 1) { R.lastSeq++; continue; }   // overwritten before we got to it
            if (c.atMs > shownNow + 500) break;                       // not aired yet (replay looks ahead)
            R.lastSeq++;
            if (shownNow - c.atMs < 90000) { next = c; break; }       // skip anything long past
        }
    }
    if (!next.seq || !onLiveScreen || !settings.radioMode) return;
    strlcpy(R.url, next.url, sizeof(R.url));
    radioBanner(next.driver);
    if (radioHasSpeaker()) radioPlay(next.url, settings.radioVolume);
    Serial.printf("[radio] %s at %lld\n", liveAcronym(next.driver), (long long)next.atMs);
}

// ---------------------------------------------------------------- text entry (keyboard)

static struct {
    lv_obj_t *title, *ta, *status, *showBtn, *kb;
    std::function<void(const char *)> onDone;
    lv_obj_t *backTo;
} T;

static void textBack(lv_event_t *) { if (T.backTo) loadScreen(T.backTo); }

static void textToggleShow(lv_event_t *) {
    bool pw = lv_textarea_get_password_mode(T.ta);
    lv_textarea_set_password_mode(T.ta, !pw);
    lv_label_set_text(lv_obj_get_child(T.showBtn, 0), pw ? "Hide" : "Show");
}

static void textReady(lv_event_t *) {
    String v = lv_textarea_get_text(T.ta);
    if (T.onDone) T.onDone(v.c_str());
}

static void buildTextEntry() {
    lv_obj_t *s = newScreen(0x111111);
    button(s, 16, 14, 48, 48, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, textBack, nullptr, &F_ICON);
    T.title = text(s, &F_HEAD, 0xFFFFFF, 80, 18, "", 700);
    T.ta = lv_textarea_create(s);
    lv_obj_set_pos(T.ta, SX(16), SY(76));
    lv_obj_set_size(T.ta, SX(660), SY(56));
    lv_textarea_set_one_line(T.ta, true);
    lv_obj_set_style_text_font(T.ta, &F_LARGE, 0);
    T.showBtn = button(s, 688, 76, 96, 56, "Show", 0x2A2A2A, 0xFFFFFF, textToggleShow, nullptr, &F_BODY);
    T.status = text(s, &F_BODY, 0xA8A8A8, 16, 140, "", 768);
    T.kb = lv_keyboard_create(s);
    lv_obj_set_size(T.kb, SX(800), SY(300));
    lv_obj_align(T.kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(T.kb, &F_ICON, 0);
    lv_keyboard_set_textarea(T.kb, T.ta);
    lv_obj_add_event_cb(T.kb, textReady, LV_EVENT_READY, nullptr);
    lv_obj_add_event_cb(T.kb, textBack, LV_EVENT_CANCEL, nullptr);
    scrText = s;
}

static void openTextEntry(const char *title, const char *initial, bool password, lv_obj_t *backTo,
                          std::function<void(const char *)> onDone, const char *status = "") {
    lv_label_set_text(T.title, title);
    lv_textarea_set_text(T.ta, initial ? initial : "");
    lv_textarea_set_password_mode(T.ta, password);
    if (password) lv_obj_remove_flag(T.showBtn, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(T.showBtn, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(lv_obj_get_child(T.showBtn, 0), "Show");
    lv_label_set_text(T.status, status);
    T.onDone = onDone;
    T.backTo = backTo;
    loadScreen(scrText);
}

// ---------------------------------------------------------------- Wi-Fi setup

static struct {
    lv_obj_t *list, *status, *back;
    lv_timer_t *scanTimer, *connectTimer;
    String ssid;
    uint32_t connectStarted;
} W;

static String savedSsid() {
    wifi_config_t conf;
    if (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0]) return String((const char *)conf.sta.ssid);
    String ssid, pass;
    wifiRecall(ssid, pass);
    return ssid;
}

// Join the remembered network: the Wi-Fi stack's own copy if it still has one, else ours.
void wifiBeginSaved() {
    wifi_config_t conf;
    if (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0]) { WiFi.begin(); return; }
    String ssid, pass;
    if (wifiRecall(ssid, pass)) WiFi.begin(ssid.c_str(), pass.c_str());
}
static String joiningSsid, joiningPass;   // what wifiConnect is trying, saved once it works

static void wifiStartScan();

static void connectPoll(lv_timer_t *) {
    if (WiFi.status() == WL_CONNECTED) {
        lv_timer_delete(W.connectTimer);
        W.connectTimer = nullptr;
        wifiRemember(joiningSsid.c_str(), joiningPass.c_str());
        joiningPass = "";
        { Lock l; app.refreshRequested = true; }
        uiShowStatus();
        return;
    }
    if (millis() - W.connectStarted > 20000) {
        lv_timer_delete(W.connectTimer);
        W.connectTimer = nullptr;
        lv_label_set_text(T.status, "Couldn't connect. Check the password and try again.");
        lv_obj_set_style_text_color(T.status, lv_color_hex(0xFF6B6B), 0);
    }
}

static void wifiConnect(const char *ssid, const char *pass) {
    lv_label_set_text_fmt(T.status, "Connecting to %s…", ssid);
    lv_obj_set_style_text_color(T.status, lv_color_hex(0xA8A8A8), 0);
    joiningSsid = ssid;
    joiningPass = pass;
    WiFi.persistent(true);
    WiFi.disconnect();
    WiFi.begin(ssid, pass);
    W.connectStarted = millis();
    if (!W.connectTimer) W.connectTimer = lv_timer_create(connectPoll, 500, nullptr);
}

static void networkPicked(lv_event_t *e) {
    lv_obj_t *btn = (lv_obj_t *)lv_event_get_target(e);
    W.ssid = (const char *)lv_obj_get_user_data(btn);
    bool open = lv_obj_get_state(btn) & LV_STATE_USER_1;
    if (open) {
        openTextEntry(("Join " + W.ssid).c_str(), "", false, scrWifi, nullptr);
        wifiConnect(W.ssid.c_str(), "");
        return;
    }
    openTextEntry(("Join " + W.ssid).c_str(), "", true, scrWifi,
                  [](const char *pass) { wifiConnect(W.ssid.c_str(), pass); },
                  "Type the Wi-Fi password, then press the check-mark key.");
}

static void scanPoll(lv_timer_t *) {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return;
    lv_timer_delete(W.scanTimer);
    W.scanTimer = nullptr;
    Serial.printf("[wifi] scan result %d (mode %d, status %d)\n", n, WiFi.getMode(), WiFi.status());
    lv_obj_clean(W.list);
    if (n <= 0) {
        lv_label_set_text(W.status, "No networks found. Tap the refresh button to look again.");
        WiFi.scanDelete();
        return;
    }
    struct Net { String ssid; int rssi; bool open; };
    std::vector<Net> nets;
    for (int i = 0; i < n; i++) {
        String ssid = WiFi.SSID(i);
        if (!ssid.length()) continue;
        bool dup = false;
        for (auto &x : nets) if (x.ssid == ssid) { dup = true; x.rssi = max(x.rssi, (int)WiFi.RSSI(i)); }
        if (!dup) nets.push_back({ssid, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
    }
    WiFi.scanDelete();
    std::sort(nets.begin(), nets.end(), [](const Net &a, const Net &b) { return a.rssi > b.rssi; });
    String saved = savedSsid();
    for (auto &net : nets) {
        lv_obj_t *b = lv_button_create(W.list);
        lv_obj_set_size(b, lv_pct(100), SY(64));
        lv_obj_set_style_bg_color(b, lv_color_hex(0x1C1C1C), 0);
        lv_obj_set_style_radius(b, SY(12), 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        int bars = net.rssi > -60 ? 3 : net.rssi > -72 ? 2 : 1;
        lv_obj_t *icon = text(b, &F_ICON, bars == 3 ? 0xFF8000 : bars == 2 ? 0xC77A2E : 0x8A6A4A, 4, 0, LV_SYMBOL_WIFI);
        lv_obj_align(icon, LV_ALIGN_LEFT_MID, SX(4), 0);
        lv_obj_t *nm = text(b, &F_LARGE, 0xFFFFFF, 0, 0, net.ssid.c_str(), 520);
        lv_obj_align(nm, LV_ALIGN_LEFT_MID, SX(44), 0);
        const char *tag = net.ssid == saved ? "Saved" : net.open ? "Open" : "Secured";
        lv_obj_t *tg = text(b, &F_BODY, 0xA8A8A8, 0, 0, tag);
        lv_obj_align(tg, LV_ALIGN_RIGHT_MID, SX(-8), 0);
        char *copy = (char *)lv_malloc(net.ssid.length() + 1);
        strcpy(copy, net.ssid.c_str());
        lv_obj_set_user_data(b, copy);
        lv_obj_add_event_cb(b, [](lv_event_t *e) { lv_free(lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e))); }, LV_EVENT_DELETE, nullptr);
        if (net.open) lv_obj_add_state(b, LV_STATE_USER_1);
        lv_obj_add_event_cb(b, networkPicked, LV_EVENT_CLICKED, nullptr);
    }
    lv_label_set_text(W.status, "Showing 2.4 GHz networks only. Tap a network to join.");
}

static void wifiStartScan() {
    lv_obj_clean(W.list);
    lv_label_set_text(W.status, "Scanning…");
    WiFi.scanDelete();
    // A scan can't run while the station keeps retrying a saved network it can't reach
    // (e.g. one left by Elecrow's factory demo), so pause that; wifiBack() resumes it.
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect(false, false);
    int16_t r = WiFi.scanNetworks(true);
    Serial.printf("[wifi] scan start %d\n", r);
    if (!W.scanTimer) W.scanTimer = lv_timer_create(scanPoll, 300, nullptr);
}

static void wifiRescan(lv_event_t *) { wifiStartScan(); }
static void wifiBack(lv_event_t *) {
    if (WiFi.status() != WL_CONNECTED && savedSsid().length()) wifiBeginSaved();   // keep trying the saved network
    uiShowStatus();
}

static void buildWifi() {
    lv_obj_t *s = newScreen(0x111111);
    lv_obj_t *hdr = box(s, 0, 0, 800, 64, 0x1C1C1C);
    box(s, 0, 64, 800, 3, 0xFF8000);
    W.back = button(hdr, 16, 8, 48, 48, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, wifiBack, nullptr, &F_ICON);
    text(hdr, &F_HEAD, 0xFFFFFF, 80, 12, "Wi-Fi");
    button(hdr, 736, 8, 48, 48, LV_SYMBOL_REFRESH, 0x2A2A2A, 0xFFFFFF, wifiRescan, nullptr, &F_ICON);
    W.list = lv_obj_create(s);
    lv_obj_remove_style_all(W.list);
    lv_obj_set_pos(W.list, SX(16), SY(78));
    lv_obj_set_size(W.list, SX(768), SY(350));
    lv_obj_set_flex_flow(W.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(W.list, SY(8), 0);
    lv_obj_set_scroll_dir(W.list, LV_DIR_VER);
    W.status = text(s, &F_BODY, 0xA8A8A8, 16, 444, "", 768);
    scrWifi = s;
}

void uiShowWifiSetup(const char *message) {
    // Back button only makes sense once a network has been saved.
    if (savedSsid().length()) lv_obj_remove_flag(W.back, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(W.back, LV_OBJ_FLAG_HIDDEN);
    loadScreen(scrWifi);
    wifiStartScan();
    if (message) lv_label_set_text(W.status, message);
}

// ---------------------------------------------------------------- settings

static lv_obj_t *settingsCol;
static lv_obj_t *otaLbl;
static std::vector<int> ddDriverNumbers;

static lv_obj_t *settingsRow(const char *label, const char *hint = nullptr) {
    lv_obj_t *r = lv_obj_create(settingsCol);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x1C1C1C), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(r, SY(12), 0);
    lv_obj_set_style_pad_all(r, SY(14), 0);
    lv_obj_set_style_min_height(r, SY(72), 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *l = text(r, &F_LARGE, 0xFFFFFF, 0, 0, label);
    if (hint) {
        lv_obj_set_y(l, SY(-2));
        text(r, &F_SMALL, 0xA8A8A8, 0, 28, hint, 380);
    } else lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    return r;
}

static void rebuildThemed();

static void onDriver(lv_event_t *e) {
    int i = lv_dropdown_get_selected((lv_obj_t *)lv_event_get_target(e));
    if (i >= 0 && i < (int)ddDriverNumbers.size()) {
        settings.driverNumber = ddDriverNumbers[i];
        settingsSave();
        rebuildThemed();
        { Lock l; app.refreshRequested = true; }
    }
}
static void onTz(lv_event_t *e) {
    settings.tzIndex = lv_dropdown_get_selected((lv_obj_t *)lv_event_get_target(e));
    settingsSave();
    applyTimeZone();
}
static void onUnits(lv_event_t *e) {
    settings.useMph = lv_dropdown_get_selected((lv_obj_t *)lv_event_get_target(e)) == 0;
    settingsSave();
}
static void onReplay(lv_event_t *e) {
    settings.replayMode = lv_obj_has_state((lv_obj_t *)lv_event_get_target(e), LV_STATE_CHECKED);
    settingsSave();
    { Lock l; app.refreshRequested = true; }
}
static void onAutoUpdate(lv_event_t *e) {
    settings.autoUpdate = lv_obj_has_state((lv_obj_t *)lv_event_get_target(e), LV_STATE_CHECKED);
    settingsSave();
}
static void onBrightness(lv_event_t *e) {
    settings.brightness = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
    uiApplyBrightness();
}
static void onBrightnessDone(lv_event_t *) { settingsSave(); }
static void onRadioMode(lv_event_t *e) {
    settings.radioMode = lv_dropdown_get_selected((lv_obj_t *)lv_event_get_target(e));
    settingsSave();
}
static void onRadioVolume(lv_event_t *e) {
    settings.radioVolume = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
    radioSetVolume(settings.radioVolume);
}
static void onRadioVolumeDone(lv_event_t *) {
    uint32_t t0 = millis();
    settingsSave();
    Serial.printf("[radio] volume %d saved in %lu ms\n", settings.radioVolume, (unsigned long)(millis() - t0));
}
static void onRadioTest(lv_event_t *) { radioTestTone(settings.radioVolume); }
static void onCheckUpdate(lv_event_t *) {
    app.updateCheckRequested = true;
    lv_label_set_text(otaLbl, "Checking for updates…");
}
static void onWifi(lv_event_t *) { uiShowWifiSetup(); }
static void onName(lv_event_t *) {
    openTextEntry("Name on the screen", settings.ownerName, false, scrSettings, [](const char *v) {
        strlcpy(settings.ownerName, v, sizeof(settings.ownerName));
        settingsSave();
        openSettings();
    }, "Shows as \"NAME'S DRIVER\" at the top. Leave empty for \"MY DRIVER\".");
}
static void onOpenF1(lv_event_t *) {
    openTextEntry("OpenF1 username (email)", settings.openf1User, false, scrSettings, [](const char *u) {
        strlcpy(settings.openf1User, u, sizeof(settings.openf1User));
        openTextEntry("OpenF1 password", settings.openf1Pass, true, scrSettings, [](const char *p) {
            strlcpy(settings.openf1Pass, p, sizeof(settings.openf1Pass));
            settingsSave();
            { Lock l; app.refreshRequested = true; }
            openSettings();
        });
    }, "Only needed for live timing during races (paid OpenF1 plan). Leave empty to skip.");
}
static void cardsSheetDone(const char *v) {
    char id[sizeof(settings.cardsSheet)] = "";
    if (v[0] && !cardsSheetId(v, id, sizeof(id))) {
        openTextEntry("Card sheet link or id", v, false, scrSettings, cardsSheetDone,
                      "That doesn't look like a Google Sheet link. Leave it empty to turn Cards off.");
        return;
    }
    strlcpy(settings.cardsSheet, id, sizeof(settings.cardsSheet));
    settingsSave();
    openSettings();
}
static void onCardsSheet(lv_event_t *) {
    openTextEntry("Card sheet link or id", settings.cardsSheet, false, scrSettings, cardsSheetDone,
                  "The sheet's link (Share > Anyone with the link: Viewer). Leave empty to hide Cards.");
}
static void onSettingsBack(lv_event_t *) { uiShowStatus(); }

static lv_obj_t *rightDropdown(lv_obj_t *row, const char *opts, int sel, lv_event_cb_t cb, int w = 300) {
    lv_obj_t *dd = lv_dropdown_create(row);
    lv_dropdown_set_options(dd, opts);
    lv_dropdown_set_selected(dd, sel);
    lv_obj_set_width(dd, SX(w));
    lv_obj_set_style_text_font(dd, &F_BODY, 0);
    lv_obj_set_style_text_font(lv_dropdown_get_list(dd), &F_BODY, 0);
    lv_obj_align(dd, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return dd;
}

static lv_obj_t *rightSwitch(lv_obj_t *row, bool on, lv_event_cb_t cb) {
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, SX(70), SY(38));
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return sw;
}

static lv_obj_t *rightButton(lv_obj_t *row, const char *label, lv_event_cb_t cb, int w = 200) {
    lv_obj_t *b = button(row, 0, 0, w, 48, label, 0x2A2A2A, 0xFFFFFF, cb, nullptr, &F_BODY);
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, 0, 0);
    return b;
}

// Reset to new: wipes every setting and the saved Wi-Fi, then restarts into first-time setup.
// Two taps, so a stray touch can't do it.
static uint32_t resetArmedAt;
static void onFactoryReset(lv_event_t *e) {
    lv_obj_t *b = (lv_obj_t *)lv_event_get_target(e);
    if (!resetArmedAt || millis() - resetArmedAt > 5000) {
        resetArmedAt = millis();
        lv_label_set_text(lv_obj_get_child(b, 0), "Tap again");
        lv_obj_set_style_bg_color(b, lv_color_hex(0xB00020), 0);
        return;
    }
    Serial.println("[reset] wiping settings and Wi-Fi, restarting as new");
    WiFi.disconnect(true, true);   // also clears the network the Wi-Fi chip remembers
    esp_wifi_restore();
    delay(300);
    nvs_flash_erase();
    esp_restart();
}

static void openSettings() {
    lv_obj_t *s = newScreen(0x111111);
    lv_obj_t *hdr = box(s, 0, 0, 800, 64, 0x1C1C1C);
    button(hdr, 16, 8, 48, 48, LV_SYMBOL_LEFT, 0x2A2A2A, 0xFFFFFF, onSettingsBack, nullptr, &F_ICON);
    text(hdr, &F_HEAD, 0xFFFFFF, 80, 12, "Settings");
    text(hdr, &F_BODY, 0xA8A8A8, 500, 22, ("Version " FW_VERSION), 284);

    settingsCol = lv_obj_create(s);
    lv_obj_remove_style_all(settingsCol);
    lv_obj_set_pos(settingsCol, SX(16), SY(76));
    lv_obj_set_size(settingsCol, SX(768), SY(396));
    lv_obj_set_flex_flow(settingsCol, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(settingsCol, SY(8), 0);
    lv_obj_set_scroll_dir(settingsCol, LV_DIR_VER);

    // Driver picker, sorted by championship position
    String opts;
    int sel = 0;
    ddDriverNumbers.clear();
    {
        Lock l;
        std::vector<DriverEntry> ds(app.drivers, app.drivers + app.driverCount);
        std::sort(ds.begin(), ds.end(), [](const DriverEntry &a, const DriverEntry &b) {
            return (a.champPos ? a.champPos : 99) < (b.champPos ? b.champPos : 99);
        });
        for (auto &d : ds) {
            if (opts.length()) opts += "\n";
            opts += String(d.number) + "  " + d.first + " " + d.last + " - " + d.team;
            if (d.number == settings.driverNumber) sel = ddDriverNumbers.size();
            ddDriverNumbers.push_back(d.number);
        }
    }
    lv_obj_t *r = settingsRow("Driver", settings.driverNumber ? nullptr : "Pick a driver to get started");
    if (ddDriverNumbers.empty()) text(r, &F_BODY, 0xA8A8A8, 400, 4, "Loading drivers… (needs Wi-Fi)", 340);
    else rightDropdown(r, opts.c_str(), sel, onDriver, 420);

    r = settingsRow("Name on screen", settings.ownerName[0] ? settings.ownerName : "Not set");
    rightButton(r, "Change", onName);

    String tzOpts;
    for (int i = 0; i < TIMEZONE_COUNT; i++) { if (i) tzOpts += "\n"; tzOpts += TIMEZONES[i].label; }
    r = settingsRow("Time zone");
    rightDropdown(r, tzOpts.c_str(), settings.tzIndex, onTz);

    r = settingsRow("Speed units");
    rightDropdown(r, "mph\nkm/h", settings.useMph ? 0 : 1, onUnits, 160);

    r = settingsRow("Brightness");
    lv_obj_t *sl = lv_slider_create(r);
    lv_obj_set_width(sl, SX(300));
    lv_slider_set_range(sl, 10, 100);
    lv_slider_set_value(sl, settings.brightness, LV_ANIM_OFF);
    lv_obj_align(sl, LV_ALIGN_RIGHT_MID, SX(-10), 0);
    lv_obj_add_event_cb(sl, onBrightness, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(sl, onBrightnessDone, LV_EVENT_RELEASED, nullptr);

    r = settingsRow("Team radio", radioHasSpeaker() ? "Clips F1 publishes during a race, played as they air"
                                                    : "Shows when a clip airs (this display has no speaker)");
    rightDropdown(r, "Off\nMy driver\nAll drivers", settings.radioMode, onRadioMode, 220);
    if (radioHasSpeaker()) {
        r = settingsRow("Radio volume");
        lv_obj_t *vs = lv_slider_create(r);
        lv_obj_set_width(vs, SX(230));
        lv_slider_set_range(vs, 0, 100);
        lv_slider_set_value(vs, settings.radioVolume, LV_ANIM_OFF);
        lv_obj_align(vs, LV_ALIGN_RIGHT_MID, SX(-130), 0);
        lv_obj_add_event_cb(vs, onRadioVolume, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_add_event_cb(vs, onRadioVolumeDone, LV_EVENT_RELEASED, nullptr);
        rightButton(r, "Test", onRadioTest, 110);
    }

    String ssid = WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String("Not connected");
    r = settingsRow("Wi-Fi", ssid.c_str());
    rightButton(r, "Change network", onWifi);

    r = settingsRow("Test mode: replay last race", "Plays the end of the most recent race as if it were live");
    rightSwitch(r, settings.replayMode, onReplay);

    r = settingsRow("Card collection sheet", settings.cardsSheet[0] ? "Google Sheet set · tap the Cards bar to see it"
                                                                    : "Not set · add the family's Google Sheet link");
    rightButton(r, settings.cardsSheet[0] ? "Change" : "Add sheet", onCardsSheet);

    r = settingsRow("Live timing account", settings.openf1User[0] ? settings.openf1User : "Not set · results and replay still work");
    rightButton(r, settings.openf1User[0] ? "Change" : "Add account", onOpenF1);

    r = settingsRow("Install updates automatically", "Overnight, so a race is never interrupted");
    rightSwitch(r, settings.autoUpdate, onAutoUpdate);

    String otaText;
    { Lock l; otaText = app.otaMessage[0] ? app.otaMessage : "Updates come from GitHub"; }
    r = settingsRow("Software update");
    otaLbl = text(r, &F_SMALL, 0xA8A8A8, 0, 30, otaText.c_str(), 400);
    rightButton(r, "Check now", onCheckUpdate);

    // Why the display last restarted: crash, freeze, power dip or plain power-on.
    r = settingsRow("Last restart");
    text(r, &F_SMALL, bootUnexpected(bootLast().reason) ? 0xFFB020 : 0xA8A8A8, 0, 30, bootSummary().c_str(), 736);

    resetArmedAt = 0;
    r = settingsRow("Reset to new", "Erases every setting and the Wi-Fi, then starts first-time setup");
    rightButton(r, "Reset", onFactoryReset);

    lv_obj_t *old = scrSettings;
    scrSettings = s;
    lv_screen_load(s);
    if (old) lv_obj_delete(old);
}

// ---------------------------------------------------------------- update screen

static lv_obj_t *updBar, *updLbl;

static void buildUpdate() {
    lv_obj_t *s = newScreen(0x111111);
    text(s, &F_TITLE, 0xFFFFFF, 60, 150, "Updating…");
    updLbl = text(s, &F_BODY, 0xA8A8A8, 60, 200, "Don't unplug the display. It restarts by itself when done.", 680);
    updBar = lv_bar_create(s);
    lv_obj_set_pos(updBar, SX(60), SY(250));
    lv_obj_set_size(updBar, SX(680), SY(20));
    lv_bar_set_range(updBar, 0, 100);
    lv_obj_set_style_bg_color(updBar, lv_color_hex(0xFF8000), LV_PART_INDICATOR);
    scrUpdate = s;
}

// ---------------------------------------------------------------- glue

static char g_themeTeam[24] = "?";

static void rebuildThemed() {
    char teamId[24] = "";
    {
        Lock l;
        const DriverEntry *d = findDriver(settings.driverNumber);
        if (d) strlcpy(teamId, d->teamId, sizeof(teamId));
    }
    if (strcmp(teamId, g_themeTeam) == 0 && scrStatus) return;
    strlcpy(g_themeTeam, teamId, sizeof(g_themeTeam));
    const TeamTheme &t = themeFor(teamId);
    buildStatus(t);
    buildLive(t);
    updateStatus();
}

void uiApplyBrightness() {
    boardBacklight(settings.brightness);
}

void uiShowStatus() {
    updateStatus();
    loadScreen(scrStatus);
}

void uiInit() {
    lv_display_t *disp = lv_display_get_default();
    lv_theme_t *th = lv_theme_default_init(disp, lv_color_hex(0xFF8000), lv_color_hex(0xFFC906), true, &F_BODY);
    lv_display_set_theme(disp, th);
    buildTextEntry();
    buildWifi();
    buildUpdate();
    rebuildThemed();
    lv_screen_load(scrStatus);
}

void uiTick() {
    static uint32_t seenDrivers = 0, seenStatus = 0, seenLive = 0, seenOta = 0;
    static uint32_t lastClock = 0;
    static bool wasLive = false;
    uint32_t dv, sv, lvv, ov;
    bool liveActive, liveReplay;
    int otaPct;
    {
        Lock l;
        dv = app.driversVersion; sv = app.statusVersion; lvv = app.liveVersion; ov = app.otaVersion;
        liveActive = app.live.active; liveReplay = app.live.replay;
        otaPct = app.otaPercent;
    }

    const bool mapOpen = otaPct < 0 && scrMap && lv_screen_active() == scrMap;
    app.mapWanted = mapOpen;   // the network task only fetches car positions while they're on screen
    const bool sectorsOpen = otaPct < 0 && scrSectors && lv_screen_active() == scrSectors;
    app.sectorsWanted = sectorsOpen;
    {
        static uint32_t lastRadio = 0;
        if (millis() - lastRadio >= 200) {
            lastRadio = millis();
            radioTick(liveActive, otaPct < 0 && (mapOpen || sectorsOpen || lv_screen_active() == scrLive));
        }
    }

    if (otaPct >= 0) {
        loadScreen(scrUpdate);
        lv_bar_set_value(updBar, otaPct, LV_ANIM_OFF);
        return;
    }
    if (lv_screen_active() == scrUpdate) uiShowStatus();

    if (dv != seenDrivers) {
        seenDrivers = dv;
        rebuildThemed();
        // First boot: no driver chosen yet -> open Settings once the list arrives.
        if (!settings.driverNumber && lv_screen_active() == scrStatus) openSettings();
    }
    if (sv != seenStatus || millis() - lastClock > 60000) {
        seenStatus = sv;
        lastClock = millis();
        updateStatus();
    }
    if (lvv != seenLive) {
        seenLive = lvv;
        updateLive();
        // A real session just started: jump to the live screen (replay waits for a tap).
        if (liveActive && !liveReplay && !wasLive && lv_screen_active() == scrStatus) openLive();
        wasLive = liveActive;
    }
    static uint32_t lastMapFrame = 0;
    if (mapOpen && millis() - lastMapFrame >= 100) { lastMapFrame = millis(); mapFrame(); }
    if (sectorsOpen && millis() - lastMapFrame >= 100) { lastMapFrame = millis(); sectorsFrame(); }
    static uint32_t lastIndicator = 0;
    if (millis() - lastIndicator > 1000) { lastIndicator = millis(); updateIndicator(); }
    {
        static uint32_t seenCards = UINT32_MAX;
        uint32_t cv;
        { Lock l; cv = cards.version; }
        if (cv != seenCards) {
            seenCards = cv;
            updateCardsBar();
            if (scrCards && lv_screen_active() == scrCards && cv != cardsShownVersion) openCards();
        }
    }
    static uint32_t lastPics = 0;
    if (millis() - lastPics > 250) { lastPics = millis(); driverPicsTick(); }
    // Race details arrived or changed while the race screen is open: redraw it.
    if (scrRace && lv_screen_active() == scrRace) {
        uint32_t rv;
        { Lock l; rv = app.raceVersion; }
        if (rv != raceShownVersion) openRace();
    }
    // After a minute without a touch: close an open story, and scroll the headlines back to the top.
    if (lv_display_get_inactive_time(nullptr) > 60000) {
        if ((scrStory && lv_screen_active() == scrStory) || (scrRace && lv_screen_active() == scrRace) ||
            (scrEngine && lv_screen_active() == scrEngine) || (scrCards && lv_screen_active() == scrCards)) uiShowStatus();
        else if (lv_screen_active() == scrStatus && lv_obj_get_scroll_y(S.newsList) > 0)
            lv_obj_scroll_to_y(S.newsList, 0, LV_ANIM_ON);
    }
    if (ov != seenOta) {
        seenOta = ov;
        if (otaLbl && lv_screen_active() == scrSettings) {
            Lock l;
            lv_label_set_text(otaLbl, app.otaMessage);
        }
    }
}
