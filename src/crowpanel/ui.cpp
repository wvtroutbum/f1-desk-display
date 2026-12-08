// All screens, built with LVGL 9. Layout follows the 800x480 mockups:
//   Status (between races) · Live session · Wi-Fi setup · Text entry · Settings · Updating
#include "ui.h"
#include "app_state.h"
#include "settings.h"
#include "teams.h"
#include "ota.h"
#include "board.h"
#include "bootinfo.h"
#include <WiFi.h>
#include <esp_wifi.h>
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

static lv_obj_t *scrStatus, *scrLive, *scrWifi, *scrText, *scrSettings, *scrUpdate;
static void openSettings();
static void openLive();

// ---------------------------------------------------------------- status screen

static struct {
    lv_obj_t *owner, *chip, *chipLbl, *number, *name, *team;
    lv_obj_t *c1Val, *c1Sub, *c2Val, *c2Sub;
    lv_obj_t *updated, *newsTitle[MAX_HEADLINES], *newsMeta[MAX_HEADLINES], *newsLine[MAX_HEADLINES + 1];
    lv_obj_t *nextName, *hint;
    TeamTheme theme;
} S;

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
    S.team = text(p, &F_BODY, t.solidPanel ? t.panelText : t.muted, 28, 240, "", 370);

    statCard(p, 28, 352, t, "LAST RACE", &S.c1Val, &S.c1Sub);
    statCard(p, 216, 352, t, "CHAMPIONSHIP", &S.c2Val, &S.c2Sub);

    // Right: headlines
    lv_obj_t *latest = text(s, &F_SMALL, t.highlight, 444, 26, "LATEST");
    spaced(latest);
    S.updated = text(s, &F_SMALL, t.muted, 600, 26, "", 176);
    lv_obj_set_style_text_align(S.updated, LV_TEXT_ALIGN_RIGHT, 0);
    for (int i = 0; i < MAX_HEADLINES; i++) {
        int y = 54 + i * 96;
        S.newsLine[i] = box(s, 444, y, 332, 1, t.line);
        S.newsTitle[i] = text(s, &F_BODY, 0xFFFFFF, 444, y + 10, "", 332);
        lv_label_set_long_mode(S.newsTitle[i], LV_LABEL_LONG_DOT);   // 2 lines max, then "…"
        lv_obj_set_height(S.newsTitle[i], SY(44));
        S.newsMeta[i] = text(s, &F_SMALL, t.muted, 444, y + 60, "", 332);
    }
    S.newsLine[MAX_HEADLINES] = box(s, 444, 54 + MAX_HEADLINES * 96, 332, 1, t.line);

    lv_obj_t *nb = box(s, 444, 404, 332, 56, t.card, 10);
    lv_obj_t *nl = text(nb, &F_SMALL, t.muted, 14, 8, "NEXT RACE");
    spaced(nl);
    S.nextName = text(nb, &F_BODY, 0xFFFFFF, 14, 26, "", 306);

    S.hint = nullptr;
    lv_obj_t *old = scrStatus;
    scrStatus = s;
    if (old) {
        if (lv_screen_active() == old) lv_screen_load(s);
        lv_obj_delete(old);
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

    for (int i = 0; i < MAX_HEADLINES; i++) {
        bool has = i < st.newsCount;
        lv_label_set_text(S.newsTitle[i], has ? st.news[i].title : "");
        String meta = has ? String(st.news[i].source) : "";
        if (has && st.news[i].published) meta += " · " + fmtAgo(st.news[i].published);
        lv_label_set_text(S.newsMeta[i], meta.c_str());
    }
    if (st.updatedAt) lv_label_set_text(S.updated, ("Updated " + fmtLocal(st.updatedAt, "%l:%M %p")).c_str());

    String next = st.nextRaceName;
    if (st.nextRaceTime) next += " · " + fmtLocal(st.nextRaceTime, "%a %b %e, %l:%M %p");
    else if (!next.length()) next = "—";
    lv_label_set_text(S.nextName, next.c_str());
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
    L.session = text(hdr, &F_LARGE, 0xFFFFFF, 130, 8, "", 480);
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
    lv_obj_t *hb = box(s, 442, 392, 336, 68, t.card, 10);
    lv_obj_t *hl = text(hb, &F_SMALL, t.muted, 14, 10, "TAP");
    spaced(hl);
    text(hb, &F_BODY, 0xFFFFFF, 14, 32, "Back to driver status · hold for Settings", 308);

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
        if (lv_screen_active() == scrLive) uiShowStatus();
        return;
    }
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
    if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK) return "";
    return String((const char *)conf.sta.ssid);
}

static void wifiStartScan();

static void connectPoll(lv_timer_t *) {
    if (WiFi.status() == WL_CONNECTED) {
        lv_timer_delete(W.connectTimer);
        W.connectTimer = nullptr;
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
    if (WiFi.status() != WL_CONNECTED && savedSsid().length()) WiFi.begin();   // keep trying the saved network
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

    String ssid = WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String("Not connected");
    r = settingsRow("Wi-Fi", ssid.c_str());
    rightButton(r, "Change network", onWifi);

    r = settingsRow("Test mode: replay last race", "Plays the end of the most recent race as if it were live");
    rightSwitch(r, settings.replayMode, onReplay);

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
    if (ov != seenOta) {
        seenOta = ov;
        if (otaLbl && lv_screen_active() == scrSettings) {
            Lock l;
            lv_label_set_text(otaLbl, app.otaMessage);
        }
    }
}
