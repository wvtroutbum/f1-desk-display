#include "f1data.h"
#include "app_state.h"
#include "settings.h"
#include "net.h"
#include "ota.h"
#include "timeutil.h"
#include "teams.h"
#include "circuits.h"
#include "peers.h"
#include "driver_images.h"
#include "cards.h"
#include "engines.h"
#include <WiFi.h>
#include <algorithm>

static const char *JOLPICA = "https://api.jolpi.ca/ergast/f1";
static const char *OPENF1 = "https://api.openf1.org/v1";

struct Feed { const char *name; const char *url; };
static const Feed FEEDS[] = {
    {"F1.com", "https://www.formula1.com/en/latest/all.xml"},
    {"Autosport", "https://www.autosport.com/rss/f1/news/"},
};

static int g_season = 0;   // season the standings came from

// ---------------------------------------------------------------- helpers

static void copyStr(char *dst, size_t n, const char *src) { strlcpy(dst, src ? src : "", n); }

static void shortRaceName(char *dst, size_t n, const char *raceName) {
    String s(raceName ? raceName : "");
    s.replace("Grand Prix", "GP");
    copyStr(dst, n, s.c_str());
}

const DriverEntry *findDriver(int number) {
    for (int i = 0; i < app.driverCount; i++)
        if (app.drivers[i].number == number) return &app.drivers[i];
    return nullptr;
}

static int currentYear() {
    time_t now = time(nullptr);
    struct tm tm;
    gmtime_r(&now, &tm);
    return tm.tm_year + 1900;
}

// ---------------------------------------------------------------- Jolpica: drivers + standings

static bool fetchStandings(int season, int &gotSeason) {
    JsonDocument filter;
    auto st = filter["MRData"]["StandingsTable"];
    st["season"] = true;
    auto ds = st["StandingsLists"][0]["DriverStandings"][0];
    ds["position"] = true; ds["points"] = true; ds["wins"] = true;
    auto d = ds["Driver"];
    d["driverId"] = true; d["permanentNumber"] = true; d["code"] = true;
    d["givenName"] = true; d["familyName"] = true; d["nationality"] = true;
    ds["Constructors"][0]["constructorId"] = true;
    ds["Constructors"][0]["name"] = true;

    JsonDocument doc(PsramAllocator::instance());
    String url = String(JOLPICA) + "/" + (season ? String(season) : String("current")) + "/driverStandings.json?limit=40";
    if (httpGetJson(url, doc, &filter) != 200) return false;

    JsonArray list = doc["MRData"]["StandingsTable"]["StandingsLists"][0]["DriverStandings"];
    if (list.isNull() || list.size() == 0) return false;
    gotSeason = atoi(doc["MRData"]["StandingsTable"]["season"] | "0");

    Lock l;
    app.driverCount = 0;
    for (JsonObject e : list) {
        if (app.driverCount >= MAX_DRIVERS) break;
        DriverEntry &de = app.drivers[app.driverCount++];
        JsonObject drv = e["Driver"];
        copyStr(de.id, sizeof(de.id), drv["driverId"]);
        de.number = atoi(drv["permanentNumber"] | "0");
        copyStr(de.code, sizeof(de.code), drv["code"]);
        copyStr(de.first, sizeof(de.first), drv["givenName"]);
        copyStr(de.last, sizeof(de.last), drv["familyName"]);
        copyStr(de.country, sizeof(de.country), drv["nationality"]);
        JsonArray cons = e["Constructors"];
        JsonObject c = cons.size() ? cons[cons.size() - 1].as<JsonObject>() : JsonObject();
        copyStr(de.team, sizeof(de.team), c["name"]);
        copyStr(de.teamId, sizeof(de.teamId), c["constructorId"]);
        de.champPos = atoi(e["position"] | "0");
        de.points = atof(e["points"] | "0");
        de.wins = atoi(e["wins"] | "0");
    }
    app.driversVersion++;
    app.statusVersion++;
    return true;
}

static bool fetchDrivers() {
    int got = 0;
    // Between seasons "current" can be a new year with no standings yet; fall back a year.
    if (fetchStandings(0, got) || fetchStandings(currentYear() - 1, got)) {
        g_season = got;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- Jolpica: last race result

static bool fetchLastRace() {
    if (!g_season || !settings.driverNumber) return false;
    JsonDocument filter;
    auto race = filter["MRData"]["RaceTable"]["Races"][0];
    race["raceName"] = true; race["date"] = true; race["time"] = true;
    auto r = race["Results"][0];
    r["number"] = true; r["position"] = true; r["positionText"] = true; r["grid"] = true;
    r["status"] = true; r["Time"]["time"] = true; r["Driver"]["code"] = true;

    JsonDocument doc(PsramAllocator::instance());
    String url = String(JOLPICA) + "/" + g_season + "/last/results.json";
    if (httpGetJson(url, doc, &filter) != 200) return false;
    JsonObject rc = doc["MRData"]["RaceTable"]["Races"][0];
    if (rc.isNull()) return false;

    char code[4] = "";
    {
        Lock l;
        const DriverEntry *d = findDriver(settings.driverNumber);
        if (d) copyStr(code, sizeof(code), d->code);
    }
    JsonObject mine;
    for (JsonObject res : rc["Results"].as<JsonArray>()) {
        if (atoi(res["number"] | "0") == settings.driverNumber || (code[0] && strcmp(res["Driver"]["code"] | "", code) == 0)) {
            mine = res;
            break;
        }
    }

    Lock l;
    StatusData &s = app.status;
    char shortName[40];
    shortRaceName(shortName, sizeof(shortName), rc["raceName"]);
    copyStr(s.lastRaceName, sizeof(s.lastRaceName), shortName);
    s.lastRaceTime = parseIsoUtc(rc["date"], rc["time"] | "14:00:00Z");
    if (mine.isNull()) {
        copyStr(s.lastRaceResult, sizeof(s.lastRaceResult), "—");
        snprintf(s.lastRaceDetail, sizeof(s.lastRaceDetail), "%s", shortName);
        s.lastRaceWin = false;
    } else {
        const char *pt = mine["positionText"] | "";
        int pos = atoi(mine["position"] | "0");
        int grid = atoi(mine["grid"] | "0");
        bool classified = isdigit((unsigned char)pt[0]);
        if (classified) snprintf(s.lastRaceResult, sizeof(s.lastRaceResult), "P%d", pos);
        else copyStr(s.lastRaceResult, sizeof(s.lastRaceResult), pt[0] == 'D' ? "DSQ" : "DNF");
        s.lastRaceWin = classified && pos == 1;
        const char *gap = mine["Time"]["time"] | "";
        if (s.lastRaceWin) snprintf(s.lastRaceDetail, sizeof(s.lastRaceDetail), "%s · from P%d", shortName, grid);
        else if (gap[0] == '+') snprintf(s.lastRaceDetail, sizeof(s.lastRaceDetail), "%s · %ss", shortName, gap);
        else snprintf(s.lastRaceDetail, sizeof(s.lastRaceDetail), "%s · %s", shortName, (const char *)(mine["status"] | ""));
    }
    s.valid = true;
    s.updatedAt = time(nullptr);
    app.statusVersion++;
    return true;
}

// ---------------------------------------------------------------- Jolpica: next race

static void fillRace(JsonObject r, RaceInfo &ri, bool past) {
    memset(&ri, 0, sizeof(ri));
    ri.valid = true;
    ri.past = past;
    ri.season = atoi(r["season"] | "0");
    ri.round = atoi(r["round"] | "0");
    copyStr(ri.name, sizeof(ri.name), r["raceName"]);
    JsonObject c = r["Circuit"];
    copyStr(ri.circuitId, sizeof(ri.circuitId), c["circuitId"]);
    copyStr(ri.circuitName, sizeof(ri.circuitName), c["circuitName"]);
    copyStr(ri.locality, sizeof(ri.locality), c["Location"]["locality"]);
    copyStr(ri.country, sizeof(ri.country), c["Location"]["country"]);
    static const struct { const char *key, *name; } SESS[] = {
        {"FirstPractice", "Practice 1"}, {"SecondPractice", "Practice 2"}, {"ThirdPractice", "Practice 3"},
        {"SprintQualifying", "Sprint Quali"}, {"SprintShootout", "Sprint Quali"}, {"Sprint", "Sprint"},
        {"Qualifying", "Qualifying"},
    };
    auto add = [&](const char *name, JsonObject o) {
        if (o.isNull() || ri.sessionCount >= MAX_SESSIONS) return;
        RaceSession &rs = ri.sessions[ri.sessionCount++];
        copyStr(rs.name, sizeof(rs.name), name);
        rs.when = parseIsoUtc(o["date"], o["time"] | "12:00:00Z");
    };
    for (auto &x : SESS) add(x.name, r[x.key]);
    add("Race", r);
    // Sessions in time order (sprint weekends run sprint quali/sprint before qualifying).
    std::sort(ri.sessions, ri.sessions + ri.sessionCount,
              [](const RaceSession &a, const RaceSession &b) { return a.when < b.when; });
}

// Finds the next race of `season`. If there is none (season over) and lastIfNone is set,
// fills `out` with the season's final race instead and returns false.
static bool findNextRace(int season, char *name, size_t n, time_t &when, RaceInfo &out, bool lastIfNone) {
    JsonDocument filter;
    auto race = filter["MRData"]["RaceTable"]["Races"][0];
    race["season"] = true; race["round"] = true;
    race["raceName"] = true; race["date"] = true; race["time"] = true;
    auto c = race["Circuit"];
    c["circuitId"] = true; c["circuitName"] = true;
    c["Location"]["locality"] = true; c["Location"]["country"] = true;
    for (const char *k : {"FirstPractice", "SecondPractice", "ThirdPractice", "SprintQualifying", "SprintShootout", "Sprint", "Qualifying"}) {
        race[k]["date"] = true; race[k]["time"] = true;
    }
    JsonDocument doc(PsramAllocator::instance());
    if (httpGetJson(String(JOLPICA) + "/" + season + ".json?limit=40", doc, &filter) != 200) return false;
    time_t now = time(nullptr);
    JsonArray races = doc["MRData"]["RaceTable"]["Races"];
    for (JsonObject r : races) {
        time_t t = parseIsoUtc(r["date"], r["time"] | "14:00:00Z");
        if (t > now - 3 * 3600) {   // still "next" until about 3 h after the start
            shortRaceName(name, n, r["raceName"]);
            when = t;
            fillRace(r, out, false);
            return true;
        }
    }
    if (lastIfNone && races.size()) fillRace(races[races.size() - 1], out, true);
    return false;
}

// The chosen driver's results at one circuit, all years.
static bool fetchHistory(RaceInfo &ri) {
    char driverId[32] = "";
    {
        Lock l;
        const DriverEntry *d = findDriver(settings.driverNumber);
        if (d) copyStr(driverId, sizeof(driverId), d->id);
    }
    if (!driverId[0] || !ri.circuitId[0]) return false;
    JsonDocument filter;
    auto race = filter["MRData"]["RaceTable"]["Races"][0];
    race["season"] = true;
    auto res = race["Results"][0];
    res["grid"] = true; res["position"] = true; res["positionText"] = true;
    res["Constructor"]["name"] = true;
    JsonDocument doc(PsramAllocator::instance());
    String url = String(JOLPICA) + "/drivers/" + driverId + "/circuits/" + ri.circuitId + "/results.json?limit=100";
    if (httpGetJson(url, doc, &filter) != 200) return false;

    ri.starts = ri.wins = ri.podiums = ri.bestFinish = ri.rowCount = 0;
    JsonArray races = doc["MRData"]["RaceTable"]["Races"];
    for (JsonObject r : races) {
        JsonObject x = r["Results"][0];
        if (x.isNull()) continue;
        ri.starts++;
        const char *pt = x["positionText"] | "";
        int pos = atoi(x["position"] | "0");
        bool classified = isdigit((unsigned char)pt[0]);
        if (classified) {
            if (pos == 1) ri.wins++;
            if (pos <= 3) ri.podiums++;
            if (!ri.bestFinish || pos < ri.bestFinish) ri.bestFinish = pos;
        }
    }
    // Newest first, up to MAX_HISTORY rows.
    for (int i = (int)races.size() - 1; i >= 0 && ri.rowCount < MAX_HISTORY; i--) {
        JsonObject r = races[i];
        JsonObject x = r["Results"][0];
        if (x.isNull()) continue;
        HistoryRow &h = ri.rows[ri.rowCount++];
        h.season = atoi(r["season"] | "0");
        h.grid = atoi(x["grid"] | "0");
        const char *pt = x["positionText"] | "";
        if (isdigit((unsigned char)pt[0])) snprintf(h.result, sizeof(h.result), "P%d", atoi(x["position"] | "0"));
        else copyStr(h.result, sizeof(h.result), pt[0] == 'D' ? "DSQ" : pt[0] == 'W' ? "DNS" : "DNF");
        copyStr(h.team, sizeof(h.team), x["Constructor"]["name"]);
    }
    snprintf(ri.historyKey, sizeof(ri.historyKey), "%s/%s", driverId, ri.circuitId);
    ri.historyValid = true;
    return true;
}

static bool fetchSchedule() {
    if (!g_season) return false;
    char name[48] = "";
    time_t when = 0;
    bool finished = false;
    // ~1 KB scratch copies, kept in PSRAM (internal RAM is needed for TLS).
    static RaceInfo *riBuf = (RaceInfo *)heap_caps_calloc(2, sizeof(RaceInfo), MALLOC_CAP_SPIRAM);
    if (!riBuf) return false;
    RaceInfo &ri = riBuf[0];
    memset(&ri, 0, sizeof(ri));
    if (!findNextRace(g_season, name, sizeof(name), when, ri, true)) {
        finished = true;
        RaceInfo &next = riBuf[1];
        memset(&next, 0, sizeof(next));
        if (findNextRace(g_season + 1, name, sizeof(name), when, next, false)) ri = next;
        else {
            snprintf(name, sizeof(name), "%d season opener", g_season + 1);
            when = 0;   // ri keeps the season's final race (past = true)
        }
    }
    // Driver history: reuse what we have unless the driver or circuit changed.
    {
        char driverId[32] = "";
        Lock l;
        const DriverEntry *d = findDriver(settings.driverNumber);
        if (d) copyStr(driverId, sizeof(driverId), d->id);
        char key[64];
        snprintf(key, sizeof(key), "%s/%s", driverId, ri.circuitId);
        if (app.race.historyValid && strcmp(app.race.historyKey, key) == 0) {
            ri.historyValid = true;
            copyStr(ri.historyKey, sizeof(ri.historyKey), key);
            ri.starts = app.race.starts; ri.wins = app.race.wins;
            ri.podiums = app.race.podiums; ri.bestFinish = app.race.bestFinish;
            memcpy(ri.rows, app.race.rows, sizeof(ri.rows));
            ri.rowCount = app.race.rowCount;
        }
    }
    bool historyMissing = ri.valid && !ri.historyValid && settings.driverNumber && !fetchHistory(ri);
    if (ri.valid)
        Serial.printf("[race] %s %d round %d at %s (%s), %d sessions; driver history %s: %d starts, %d rows\n",
                      ri.past ? "last race" : "next race", ri.season, ri.round, ri.circuitId,
                      circuitFacts(ri.circuitId) ? "facts ok" : "no facts", ri.sessionCount,
                      ri.historyValid ? "ok" : "missing", ri.starts, ri.rowCount);

    Lock l;
    copyStr(app.status.nextRaceName, sizeof(app.status.nextRaceName), name);
    app.status.nextRaceTime = when;
    app.status.seasonFinished = finished;
    app.statusVersion++;
    if (ri.valid) {
        app.race = ri;
        app.raceVersion++;
    }
    return !historyMissing;   // retry in a couple of minutes if the history didn't load
}

// ---------------------------------------------------------------- RSS headlines

// Fixed-size so a vector of them is one PSRAM block rather than hundreds of small
// internal-RAM strings (internal RAM is needed for TLS).
struct RssItem {
    char title[160];
    char source[24];
    char link[400];
    char summary[320];
    time_t published;
    int feed;
};

static String decodeEntities(const String &in) {
    String out;
    out.reserve(in.length());
    for (size_t i = 0; i < in.length(); i++) {
        char c = in[i];
        if (c != '&') { out += c; continue; }
        int semi = in.indexOf(';', i);
        if (semi < 0 || semi - i > 10) { out += c; continue; }
        String ent = in.substring(i + 1, semi);
        uint32_t cp = 0;
        if (ent == "amp") cp = '&';
        else if (ent == "lt") cp = '<';
        else if (ent == "gt") cp = '>';
        else if (ent == "quot") cp = '"';
        else if (ent == "apos") cp = '\'';
        else if (ent == "nbsp") cp = ' ';
        else if (ent.startsWith("#x")) cp = strtoul(ent.c_str() + 2, nullptr, 16);
        else if (ent.startsWith("#")) cp = strtoul(ent.c_str() + 1, nullptr, 10);
        if (!cp) { out += c; continue; }
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
        else { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
        i = semi;
    }
    out.trim();
    return out;
}

// Strip HTML tags and squeeze whitespace: feed descriptions often carry <p>, <br> and links.
static String plainText(const String &in) {
    String out;
    bool inTag = false, space = false;
    for (size_t i = 0; i < in.length(); i++) {
        char c = in[i];
        if (c == '<') { inTag = true; continue; }
        if (c == '>' && inTag) { inTag = false; space = true; continue; }
        if (inTag) continue;
        if (isspace((unsigned char)c)) { space = true; continue; }
        if (space && out.length()) out += ' ';
        space = false;
        out += c;
    }
    return out;
}

// Copy into a fixed field; if it doesn't fit, cut at a word and end with "…".
static void copyTrimmed(char *dst, size_t n, const String &s) {
    if (s.length() < n) { strlcpy(dst, s.c_str(), n); return; }
    String t = s.substring(0, n - 4);
    int sp = t.lastIndexOf(' ');
    if (sp > (int)n / 2) t.remove(sp);
    t += "\xE2\x80\xA6";
    strlcpy(dst, t.c_str(), n);
}

// Tiny streaming RSS reader: pulls title, date, link and description out of each <item>.
class RssParser {
public:
    std::vector<RssItem> *items;
    int feed;
    size_t maxItems = 25;
    bool wantSummary = true;

    bool feedChars(const char *p, size_t n) {
        for (size_t i = 0; i < n; i++) {
            step(p[i]);
            if (items->size() >= maxItems) return false;
        }
        return true;
    }

private:
    enum Mode { TEXT, TAG, CDATA, COMMENT } mode = TEXT;
    enum Field { NONE, TITLE, DATE, LINK, DESC } field = NONE;
    bool inItem = false;
    String tag, text, curTitle, curLink, curDesc;
    time_t curDate = 0;
    char tail[3] = {0, 0, 0};

    void push(char c) { tail[0] = tail[1]; tail[1] = tail[2]; tail[2] = c; }
    void addText(char c) {
        if (field == NONE) return;
        if (text.length() < (field == DESC ? 900u : 420u)) text += c;
    }

    void step(char c) {
        push(c);
        switch (mode) {
        case TEXT:
            if (c == '<') { mode = TAG; tag = ""; }
            else addText(c);
            break;
        case TAG:
            if (c == '>') { mode = TEXT; handleTag(); break; }
            if (tag.length() < 64) tag += c;
            if (tag == "![CDATA[") { mode = CDATA; }
            else if (tag == "!--") { mode = COMMENT; }
            break;
        case CDATA:
            if (tail[0] == ']' && tail[1] == ']' && tail[2] == '>') {
                if (text.length() >= 2) text.remove(text.length() - 2);
                mode = TEXT;
            } else addText(c);
            break;
        case COMMENT:
            if (tail[0] == '-' && tail[1] == '-' && tail[2] == '>') mode = TEXT;
            break;
        }
    }

    void handleTag() {
        bool closing = tag.startsWith("/");
        String name = closing ? tag.substring(1) : tag;
        int sp = name.indexOf(' ');
        if (sp >= 0) name = name.substring(0, sp);
        if (name.endsWith("/")) return;
        if (name == "item" || name == "entry") {
            if (!closing) { inItem = true; curTitle = curLink = curDesc = ""; curDate = 0; }
            else if (inItem) {
                if (curTitle.length()) {
                    RssItem it = {};
                    copyTrimmed(it.title, sizeof(it.title), curTitle);
                    if (curLink.length() < sizeof(it.link)) strlcpy(it.link, curLink.c_str(), sizeof(it.link));
                    if (curDesc.length()) copyTrimmed(it.summary, sizeof(it.summary), curDesc);
                    it.published = curDate;
                    it.feed = feed;
                    items->push_back(it);
                }
                inItem = false;
            }
            return;
        }
        if (!inItem) return;
        Field f = name == "title" ? TITLE : name == "pubDate" ? DATE : name == "link" ? LINK
                : name == "description" ? DESC : NONE;
        if (f == NONE) return;
        if (!closing) { field = f; text = ""; return; }
        if (field == TITLE) curTitle = decodeEntities(text);
        else if (field == DATE) curDate = parseRfc822(text.c_str());
        else if (field == LINK) { curLink = text; curLink.trim(); }
        else if (field == DESC && wantSummary) {
            curDesc = plainText(decodeEntities(text));
            if (curDesc.startsWith(curTitle)) curDesc = "";   // some feeds just repeat the title
        }
        field = NONE;
    }
};

// Lower-case and drop accents (UTF-8 Latin-1 letters), so "Hülkenberg" matches "Hulkenberg".
static String fold(const char *in) {
    static const char *map = "aaaaaaaceeeeiiiidnooooo/ouuuuyty";   // U+00E0..U+00FF
    String out;
    for (const unsigned char *p = (const unsigned char *)in; p && *p; p++) {
        if (*p == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) {
            unsigned c = (p[1] | 0x20) - 0xA0;   // fold upper-case Latin-1 into lower
            out += c < 32 ? map[c] : '?';
            p++;
        } else out += (char)tolower(*p);
    }
    return out;
}

static bool containsNoCase(const String &hay, const char *needle) {
    if (!needle || !*needle) return false;
    return fold(hay.c_str()).indexOf(fold(needle)) >= 0;
}

static bool unwanted(const String &title) {
    // Keep it kid-friendly: skip betting and odds pieces.
    static const char *words[] = {"bet ", "betting", "bet builder", "odds", "wager", "predictions"};
    for (auto w : words) if (containsNoCase(title, w)) return true;
    return false;
}

// Big stories show up once per outlet. Two titles that share most of their longer words are
// treated as the same story.
static std::vector<String> keyWords(const String &title) {
    std::vector<String> w;
    String t = fold(title.c_str()), cur;
    for (size_t i = 0; i <= t.length(); i++) {
        char c = i < t.length() ? t[i] : ' ';
        if (isalnum((unsigned char)c)) cur += c;
        else { if (cur.length() >= 4) w.push_back(cur); cur = ""; }
    }
    return w;
}

static bool sameStory(const char *a, const char *b) {
    auto wa = keyWords(a), wb = keyWords(b);
    if (wa.empty() || wb.empty()) return strcmp(a, b) == 0;
    int common = 0;
    for (auto &x : wa)
        for (auto &y : wb) if (x == y) { common++; break; }
    int total = wa.size() + wb.size() - common;
    return common * 10 >= total * 4;   // 40% or more of the words shared
}

static bool fetchNews() {
    char last[32] = "", team[40] = "", teamId[24] = "";
    {
        Lock l;
        const DriverEntry *d = findDriver(settings.driverNumber);
        if (d) { copyStr(last, sizeof(last), d->last); copyStr(team, sizeof(team), d->team); copyStr(teamId, sizeof(teamId), d->teamId); }
    }
    const TeamNewsNames *tn = teamNewsNames(teamId);
    const char *teamName = tn ? tn->names[0] : team;

    // 1. Stories about this driver and team from every outlet, via a Google News search feed.
    //    Titles there end in " - Outlet", which becomes the source.
    std::vector<RssItem> items;
    items.reserve(110);
    if (last[0]) {
        String q = "(\"" + String(last) + "\" OR \"" + String(teamName) + "\") F1 when:7d";
        String url = "https://news.google.com/rss/search?q=" + urlEncode(q) + "&hl=en-US&gl=US&ceid=US:en";
        RssParser p;
        p.items = &items;
        p.feed = -1;
        p.maxItems = 60;
        p.wantSummary = false;   // Google's descriptions are just more links
        httpGetStream(url, [&](const char *buf, size_t n) { return p.feedChars(buf, n); });
        for (auto &it : items) {
            char *dash = strstr(it.title, " - ");
            for (char *d = dash; d; d = strstr(d + 3, " - ")) dash = d;   // last " - "
            if (dash) { strlcpy(it.source, dash + 3, sizeof(it.source)); *dash = 0; }
            else strlcpy(it.source, "News", sizeof(it.source));
        }
    }
    // 2. General F1 news, to fill in when there isn't enough about the driver and team.
    for (int f = 0; f < (int)(sizeof(FEEDS) / sizeof(FEEDS[0])); f++) {
        size_t before = items.size();
        RssParser p;
        p.items = &items;
        p.feed = f;
        p.maxItems = items.size() + 25;
        httpGetStream(FEEDS[f].url, [&](const char *buf, size_t n) { return p.feedChars(buf, n); });
        for (size_t i = before; i < items.size(); i++) strlcpy(items[i].source, FEEDS[f].name, sizeof(items[i].source));
    }
    if (items.empty()) return false;

    auto isDriver = [&](const RssItem &it) { return containsNoCase(String(it.title), last); };
    auto isTeam = [&](const RssItem &it) {
        if (containsNoCase(String(it.title), team)) return true;
        if (tn) for (auto n : tn->names) if (n && containsNoCase(String(it.title), n)) return true;
        return false;
    };
    auto newest = [](const RssItem *a, const RssItem *b) { return a->published > b->published; };

    std::vector<const RssItem *> mine, general;
    for (auto &it : items) {
        if (unwanted(String(it.title))) continue;
        if (last[0] && (isDriver(it) || isTeam(it))) mine.push_back(&it);
        else general.push_back(&it);
    }
    std::stable_sort(mine.begin(), mine.end(), newest);
    std::stable_sort(general.begin(), general.end(), newest);

    std::vector<const RssItem *> pick;
    auto add = [&](const RssItem *it) {
        if (pick.size() >= MAX_HEADLINES) return;
        for (auto *q : pick) if (sameStory(q->title, it->title)) return;
        pick.push_back(it);
    };
    // Driver and team stories, newest first, but make sure the driver gets at least one.
    for (auto *it : mine) if (isDriver(*it)) { add(it); break; }
    for (auto *it : mine) add(it);
    for (auto *it : general) add(it);
    std::stable_sort(pick.begin(), pick.end(), newest);
    Serial.printf("[news] %d driver/team + %d general stories -> showing %d\n", (int)mine.size(), (int)general.size(), (int)pick.size());

    Lock l;
    if (!app.news.items) return false;
    app.news.count = pick.size();
    for (size_t i = 0; i < pick.size(); i++) {
        Headline &h = app.news.items[i];
        strlcpy(h.title, pick[i]->title, sizeof(h.title));
        strlcpy(h.source, pick[i]->source, sizeof(h.source));
        strlcpy(h.link, pick[i]->link, sizeof(h.link));
        strlcpy(h.summary, pick[i]->summary, sizeof(h.summary));
        h.published = pick[i]->published;
    }
    app.status.updatedAt = time(nullptr);
    app.newsVersion++;
    app.statusVersion++;
    return true;
}

// ---------------------------------------------------------------- OpenF1 (live + replay)

// Free OpenF1 allows 30 requests a minute per internet connection, so displays on the same
// network split it: 26 a minute between them (a little headroom for a phone or laptop).
static const int OPENF1_PER_MINUTE = 26;
static uint32_t g_reqTimes[OPENF1_PER_MINUTE];   // when our recent requests went out (0 = unused)
static uint32_t g_backoffUntil = 0;              // after a "too many requests" answer

static void waitMs(uint32_t ms) {   // wait without going deaf to the other displays
    for (uint32_t t0 = millis(); millis() - t0 < ms;) { peersTick(); delay(ms - (millis() - t0) > 100 ? 100 : ms - (millis() - t0)); }
}

static int openf1Budget() {
    int share = peersOpenF1Share();
    int b = OPENF1_PER_MINUTE / share;
    return b < 4 ? 4 : b;
}

static void openf1Throttle() {
    peersNoteOpenF1Use();
    for (;;) {
        peersTick();
        if (!peersSettled()) { waitMs(250); continue; }
        if (g_backoffUntil && (int32_t)(millis() - g_backoffUntil) < 0) { waitMs(250); continue; }
        g_backoffUntil = 0;
        int used = 0;
        uint32_t oldest = 0;
        for (uint32_t t : g_reqTimes)
            if (t && millis() - t < 60000) { used++; if (!oldest || (int32_t)(t - oldest) < 0) oldest = t; }
        if (used < openf1Budget()) break;
        waitMs(oldest ? 60000 - (millis() - oldest) + 5 : 250);
    }
    int slot = 0;   // reuse the oldest entry
    for (int i = 1; i < OPENF1_PER_MINUTE; i++)
        if (!g_reqTimes[i] || (g_reqTimes[slot] && (int32_t)(g_reqTimes[i] - g_reqTimes[slot]) < 0)) slot = i;
    g_reqTimes[slot] = millis() | 1;
    waitMs(350);   // and under 3 per second
}

// OpenF1 said "too many requests": someone else on this connection is using it too. Pause.
static void openf1TooMany() {
    g_backoffUntil = millis() + 20000;
    Serial.printf("[openf1] too many requests; pausing 20 s (sharing with %d display(s))\n", peersOpenF1Share());
}

static String g_token;
static uint32_t g_tokenAt = 0;

static const char *openf1Token() {
    static uint32_t failedAt = 0;
    if (!settings.openf1User[0]) return nullptr;
    if (g_token.length() && millis() - g_tokenAt < 50 * 60 * 1000UL) return g_token.c_str();
    if (failedAt && millis() - failedAt < 10 * 60 * 1000UL) return nullptr;   // bad login: don't hammer
    failedAt = 0;
    JsonDocument doc;
    String body = "username=" + urlEncode(settings.openf1User) + "&password=" + urlEncode(settings.openf1Pass);
    if (httpPostFormJson("https://api.openf1.org/token", body, doc) == 200) {
        g_token = doc["access_token"] | "";
        g_tokenAt = millis();
    } else {
        g_token = "";
        failedAt = millis();
    }
    return g_token.length() ? g_token.c_str() : nullptr;
}

static int openf1Get(const String &pathAndQuery, JsonDocument &doc, const JsonDocument *filter) {
    openf1Throttle();
    int code = httpGetJson(String(OPENF1) + pathAndQuery, doc, filter, openf1Token());
    if (code == 429) openf1TooMany();
    if (code == 404) {   // OpenF1 answers 404 when nothing matches (e.g. no position changes yet)
        doc.clear();
        doc.to<JsonArray>();
        code = 200;
    }
    return code;
}

struct SessionInfo {
    int key = 0;
    time_t start = 0, end = 0;
    char name[48] = "";
};

static SessionInfo g_session;      // session being shown on the live screen
static bool g_liveActive = false;
static bool g_replay = false;
static uint32_t g_replayStartedMs = 0;
static time_t g_replayFrom = 0;
static time_t g_replayEnd = 0;     // chequered flag + 90 s; the replay loops back after this
static int g_myNumber = 0;          // our driver's car number in this session
static int g_positions[100];
static time_t g_positionsUpTo = 0;
static int g_lap = 0, g_stops = 0;
static char g_compound[12] = "";
static char g_teamColour[100][7];
static char g_acronym[100][4];
static uint32_t g_nextSessionCheck = 0, g_nextTick = 0;
static int g_rotate = 0;
static time_t g_radioUpTo = 0;      // team radio fetched up to here (0 = start from the shown time)
static uint32_t g_nextRadio = 0;

static void sessionFromJson(JsonObject s, SessionInfo &out) {
    out.key = s["session_key"] | 0;
    out.start = parseIsoUtc(s["date_start"]);
    out.end = parseIsoUtc(s["date_end"]);
    snprintf(out.name, sizeof(out.name), "%s · %s", (const char *)(s["country_name"] | ""), (const char *)(s["session_name"] | ""));
}

static bool loadSessionDrivers() {
    JsonDocument filter;
    filter[0]["driver_number"] = true; filter[0]["name_acronym"] = true; filter[0]["team_colour"] = true;
    JsonDocument doc(PsramAllocator::instance());
    if (openf1Get("/drivers?session_key=" + String(g_session.key), doc, &filter) != 200) return false;
    char myCode[4] = "";
    {
        Lock l;
        const DriverEntry *d = findDriver(settings.driverNumber);
        if (d) copyStr(myCode, sizeof(myCode), d->code);
    }
    g_myNumber = settings.driverNumber;
    memset(g_acronym, 0, sizeof(g_acronym));
    memset(g_teamColour, 0, sizeof(g_teamColour));
    for (JsonObject d : doc.as<JsonArray>()) {
        int n = d["driver_number"] | 0;
        if (n <= 0 || n >= 100) continue;
        copyStr(g_acronym[n], 4, d["name_acronym"]);
        copyStr(g_teamColour[n], 7, d["team_colour"]);
        if (myCode[0] && strcmp(g_acronym[n], myCode) == 0) g_myNumber = n;
    }
    return true;
}

static void resetLive() {
    g_liveActive = false;
    g_session = SessionInfo();
    memset(g_positions, 0, sizeof(g_positions));
    g_positionsUpTo = 0;
    g_lap = 0; g_stops = 0; g_compound[0] = 0;
    g_radioUpTo = 0;
    Lock l;
    app.live = LiveData();
    app.liveVersion++;
}

// Decide whether there's a race to show: a real one happening now, or (test mode) the last race.
static void checkSession() {
    JsonDocument filter;
    filter[0]["session_key"] = true; filter[0]["session_name"] = true; filter[0]["session_type"] = true;
    filter[0]["date_start"] = true; filter[0]["date_end"] = true; filter[0]["country_name"] = true;
    JsonDocument doc(PsramAllocator::instance());
    time_t now = time(nullptr);

    if (settings.replayMode) {
        if (g_replay && g_session.key) return;   // already replaying
        int year = currentYear();
        SessionInfo best;
        for (int y = year; y >= year - 1 && !best.key; y--) {
            doc.clear();
            if (openf1Get("/sessions?session_name=Race&year=" + String(y), doc, &filter) != 200) continue;
            for (JsonObject s : doc.as<JsonArray>()) {
                SessionInfo si;
                sessionFromJson(s, si);
                if (si.end && si.end < now && si.end > best.end) best = si;
            }
        }
        if (!best.key) return;
        // The schedule's end time runs long; replay around the real chequered flag instead.
        JsonDocument ff;
        ff[0]["date"] = true;
        doc.clear();
        time_t flag = 0;
        if (openf1Get("/race_control?session_key=" + String(best.key) + "&flag=CHEQUERED", doc, &ff) == 200 && doc.size())
            flag = parseIsoUtc(doc[0]["date"]);
        if (!flag) flag = best.end - 30 * 60;
        resetLive();
        g_session = best;
        g_replay = true;
        g_liveActive = true;
        g_replayFrom = flag - 15 * 60;   // the last 15 minutes: the exciting bit
        g_replayEnd = flag + 90;
        g_replayStartedMs = millis();
        loadSessionDrivers();
        return;
    }

    g_replay = false;
    if (openf1Get("/sessions?session_key=latest", doc, &filter) != 200) {
        if (g_liveActive) resetLive();
        return;
    }
    JsonObject s = doc[0];
    String type = s["session_type"] | "";
    SessionInfo si;
    sessionFromJson(s, si);
    bool isRace = type == "Race";   // races and sprints
    bool inWindow = si.start && now >= si.start - 5 * 60 && now <= si.end + 15 * 60;
    if (isRace && inWindow && openf1Token()) {
        if (si.key != g_session.key) {
            resetLive();
            g_session = si;
            loadSessionDrivers();
        }
        g_liveActive = true;
    } else if (g_liveActive) {
        resetLive();
    }
}

static const char *fmtGap(JsonVariant v, char *buf, size_t n, const char *leaderText) {
    if (v.isNull()) copyStr(buf, n, leaderText);
    else if (v.is<float>() || v.is<int>()) snprintf(buf, n, "+%.3f", v.as<float>());
    else copyStr(buf, n, v.as<const char *>());
    return buf;
}

// ---- track map

static int64_t isoToMs(const char *iso) {
    int64_t ms = (int64_t)parseIsoUtc(iso) * 1000;
    const char *dot = iso ? strchr(iso, '.') : nullptr;
    if (dot) {
        int scale = 100;
        for (const char *p = dot + 1; isdigit((unsigned char)*p) && scale; p++, scale /= 10) ms += (*p - '0') * scale;
    }
    return ms;
}

// Stream OpenF1 car locations through `fn`. Ten seconds of all cars is over 100 KB of JSON, so each
// small record is picked apart as it arrives instead of building a document.
static bool fetchLocations(const String &query, const std::function<void(int car, int x, int y, int64_t ms)> &fn) {
    openf1Throttle();
    char obj[256];
    size_t len = 0;
    bool inside = false;
    auto field = [&](const char *key) -> const char * {
        const char *p = strstr(obj, key);
        if (!p) return nullptr;
        p += strlen(key);
        while (*p == ' ' || *p == '"') p++;
        return p;
    };
    int code = httpGetGzip(String(OPENF1) + "/location?session_key=" + String(g_session.key) + query,
        [&](const char *buf, size_t n) {
            for (size_t i = 0; i < n; i++) {
                char c = buf[i];
                if (c == '{') { inside = true; len = 0; }
                else if (c == '}' && inside) {
                    inside = false;
                    obj[len] = 0;
                    const char *d = field("\"date\":"), *car = field("\"driver_number\":"), *x = field("\"x\":"), *y = field("\"y\":");
                    if (!d || !car || !x || !y) continue;
                    int cn = atoi(car), xi = atoi(x), yi = atoi(y);
                    if (cn <= 0 || cn >= 100 || (!xi && !yi)) continue;   // 0,0 = no position fix
                    if (abs(xi) > 32000 || abs(yi) > 32000) continue;
                    fn(cn, xi, yi, isoToMs(d));
                } else if (inside && len < sizeof(obj) - 1) obj[len++] = c;
            }
            return true;
        }, openf1Token());
    if (code == 429) openf1TooMany();
    return code == 200 || code == 404;
}

// The circuit's shape is simply the line one car drove on a clean lap.
static bool fetchOutline() {
    static uint32_t failedAt = 0;
    if (app.map->outlineCount && app.map->sessionKey == g_session.key) return true;
    if (failedAt && millis() - failedAt < 20000) return false;
    failedAt = millis();

    JsonDocument f;
    f[0]["driver_number"] = true; f[0]["date_start"] = true; f[0]["lap_duration"] = true;
    JsonDocument doc(PsramAllocator::instance());
    int lap = g_replay ? 5 : max(2, g_lap - 1);
    if (openf1Get("/laps?session_key=" + String(g_session.key) + "&lap_number=" + String(lap), doc, &f) != 200) return false;
    int car = 0;
    float best = 0;
    int64_t from = 0;
    for (JsonObject l : doc.as<JsonArray>()) {
        float dur = l["lap_duration"] | 0.0f;
        const char *start = l["date_start"];
        if (dur < 40 || !start || (best && dur >= best)) continue;
        best = dur; car = l["driver_number"] | 0; from = isoToMs(start);
    }
    if (!car) return false;
    int64_t to = from + (int64_t)(best * 1000);

    static int16_t *px = (int16_t *)heap_caps_malloc(MAP_OUTLINE * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!px) return false;
    int16_t *py = px + MAP_OUTLINE;
    int n = 0;
    fetchLocations("&driver_number=" + String(car) + "&date%3E=" + isoUtc(from / 1000) + "&date%3C=" + isoUtc(to / 1000 + 1),
        [&](int, int x, int y, int64_t ms) {
            if (ms < from || ms > to || n >= MAP_OUTLINE) return;
            if (n && abs(x - px[n - 1]) + abs(y - py[n - 1]) < 40) return;
            px[n] = x; py[n] = y; n++;
        });
    Serial.printf("[map] outline from car %d lap %d (%.1f s): %d points\n", car, lap, best, n);
    if (n < 80) return false;
    Lock l;
    memcpy(app.map->ox, px, n * sizeof(int16_t));
    memcpy(app.map->oy, py, n * sizeof(int16_t));
    app.map->outlineCount = n;
    app.map->sessionKey = g_session.key;
    app.mapVersion++;
    failedAt = 0;
    return true;
}

// Keep car positions topped up ahead of what the map is showing. Called between the other live
// requests, because a full round of those can take 20 s or more. A replay can fetch 40 s ahead;
// a live race can't, so its map runs 25 s behind to stay smooth.
static uint8_t segmentColour(JsonVariant v) {
    if (v.isNull()) return SEG_NONE;
    switch (v.as<int>()) {
    case 2048: return SEG_YELLOW;
    case 2049: return SEG_GREEN;
    case 2051: return SEG_PURPLE;
    case 2064: return SEG_PIT;
    case 0: return SEG_NONE;
    default: return SEG_OTHER;
    }
}

// Each car's recent laps with their mini-sector colours and sector times. Laps only change as cars
// complete them, so every 8 s is plenty.
static void sectorsTopUp(time_t show) {
    static uint32_t lastAt = 0;
    if (!app.sectorsWanted || (lastAt && millis() - lastAt < 8000)) return;
    lastAt = millis();
    JsonDocument f;
    f[0]["driver_number"] = true; f[0]["lap_number"] = true; f[0]["date_start"] = true;
    for (const char *k : {"duration_sector_1", "duration_sector_2", "duration_sector_3",
                          "segments_sector_1", "segments_sector_2", "segments_sector_3"}) f[0][k] = true;
    JsonDocument doc(PsramAllocator::instance());
    time_t until = g_replay ? show + 45 : time(nullptr);
    if (openf1Get("/laps?session_key=" + String(g_session.key) + "&date_start%3E=" + isoUtc(show - 200) +
                  "&date_start%3C=" + isoUtc(until), doc, &f) != 200) return;
    int rows = 0;
    Lock l;
    for (JsonObject r : doc.as<JsonArray>()) {
        int n = r["driver_number"] | 0, lapNo = r["lap_number"] | 0;
        const char *start = r["date_start"];
        if (n <= 0 || n >= 100 || lapNo <= 0 || !start) continue;
        SectorLap *slot = app.map->laps[n];
        SectorLap &dst = slot[0].lap == lapNo ? slot[0] : slot[1].lap == lapNo ? slot[1]
                       : slot[0].lap <= slot[1].lap ? slot[0] : slot[1];
        if (dst.lap > lapNo) continue;   // older than both laps we already hold
        SectorLap lap = {};
        lap.lap = lapNo;
        lap.startMs = isoToMs(start);
        int k = 0;
        for (int s = 0; s < 3; s++) {
            char key[24];
            snprintf(key, sizeof(key), "duration_sector_%d", s + 1);
            lap.durMs[s] = (int32_t)((r[key] | 0.0f) * 1000);
            snprintf(key, sizeof(key), "segments_sector_%d", s + 1);
            for (JsonVariant v : r[key].as<JsonArray>()) {
                if (k >= MAX_SEGMENTS) break;
                lap.seg[k++] = segmentColour(v);
                lap.count[s]++;
            }
        }
        dst = lap;
        rows++;
    }
    app.sectorsVersion++;
    Serial.printf("[sectors] %d laps\n", rows);
}

// The clock the map and mini-sector screens show: a replay's own clock, or 25 s behind real time
// in a live race (so data can arrive before it's needed). Also does the fetching for whichever is open.
static void mapTopUp() {
    if (!(app.mapWanted || app.sectorsWanted) || !g_liveActive || !g_session.key) return;
    if (!app.map) {
        TrackMap *m = (TrackMap *)heap_caps_calloc(1, sizeof(TrackMap), MALLOC_CAP_SPIRAM);
        if (!m) return;
        Lock l;
        app.map = m;
        for (int n = 1; n < 100; n++) m->pos[n] = g_positions[n];
    }
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    int64_t offset = g_replay ? (int64_t)g_replayFrom * 1000 - g_replayStartedMs
                              : (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000 - 25000 - millis();
    {
        Lock l;
        app.map->clockOffset = offset;
    }
    sectorsTopUp((millis() + offset) / 1000);
    if (!app.mapWanted) return;
    if (!fetchOutline()) return;

    static time_t upTo = 0;
    static int key = 0;
    static uint32_t failedAt = 0;
    if (failedAt && millis() - failedAt < 5000) return;
    time_t show = (millis() + offset) / 1000;
    if (key != g_session.key || upTo < show - 1 || upTo > show + 60) { upTo = show - 1; key = g_session.key; }
    time_t target = min(g_replay ? show + 40 : (time_t)(tv.tv_sec - 4), upTo + 20);
    if (target - upTo < 8) return;

    int samples = 0;
    uint32_t t0 = millis();
    bool ok = fetchLocations("&date%3E" + isoUtc(upTo) + "&date%3C=" + isoUtc(target), [&](int car, int x, int y, int64_t ms) {
        uint32_t step = ms / MAP_STEP_MS;
        int slot = step % MAP_SLOTS;
        Lock l;
        TrackMap &m = *app.map;
        if (m.step[slot] != step) {
            m.step[slot] = step;
            for (int c = 0; c < 100; c++) m.x[c][slot] = MAP_NONE;
        }
        if (m.x[car][slot] == MAP_NONE) { m.x[car][slot] = x; m.y[car][slot] = y; }
        samples++;
    });
    if (!ok) Serial.printf("[map] car locations failed after %u ms, %d samples\n", (unsigned)(millis() - t0), samples);
    failedAt = ok ? 0 : millis();
    if (ok) upTo = target;
}

static void liveTick() {
    time_t now = time(nullptr);
    time_t T = g_replay ? g_replayFrom + (millis() - g_replayStartedMs) / 1000 : now - 3;
    if (g_replay && T > g_replayEnd) {   // loop the replay
        g_replayStartedMs = millis();
        T = g_replayFrom;
        memset(g_positions, 0, sizeof(g_positions));
        g_positionsUpTo = 0;
        g_lap = 0;
        g_radioUpTo = 0;
    }
    const bool mapOpen = app.mapWanted || app.sectorsWanted;
    mapTopUp();
    String sk = "?session_key=" + String(g_session.key);
    String Tiso = isoUtc(T);
    JsonDocument doc(PsramAllocator::instance());

    // 1) positions: full history the first time, then just what changed
    {
        JsonDocument f;
        f[0]["driver_number"] = true; f[0]["position"] = true;
        String q = "/position" + sk + "&date%3C=" + Tiso;
        if (g_positionsUpTo) q += "&date%3E" + isoUtc(g_positionsUpTo);
        if (openf1Get(q, doc, &f) == 200) {
            for (JsonObject p : doc.as<JsonArray>()) {
                int n = p["driver_number"] | 0;
                if (n > 0 && n < 100) g_positions[n] = p["position"] | 0;
            }
            g_positionsUpTo = T;
        }
    }

    mapTopUp();

    // 2) gaps for everyone over the last few seconds
    char myGap[16] = "", myInt[16] = "";
    char gaps[100][16];
    memset(gaps, 0, sizeof(gaps));
    {
        JsonDocument f;
        f[0]["driver_number"] = true; f[0]["gap_to_leader"] = true; f[0]["interval"] = true;
        doc.clear();
        if (openf1Get("/intervals" + sk + "&date%3E" + isoUtc(T - 20) + "&date%3C=" + Tiso, doc, &f) == 200) {
            for (JsonObject iv : doc.as<JsonArray>()) {
                int n = iv["driver_number"] | 0;
                if (n <= 0 || n >= 100) continue;
                fmtGap(iv["gap_to_leader"], gaps[n], 16, "Leader");
                if (n == g_myNumber) {
                    copyStr(myGap, sizeof(myGap), gaps[n]);
                    fmtGap(iv["interval"], myInt, sizeof(myInt), "—");
                }
            }
        }
    }

    mapTopUp();

    // 3) car telemetry for our driver (skipped while the map is open, to stay under OpenF1's request limit)
    int speed = -1, gear = 0, throttle = 0;
    bool brake = false;
    if (!mapOpen) {
        JsonDocument f;
        f[0]["speed"] = true; f[0]["n_gear"] = true; f[0]["throttle"] = true; f[0]["brake"] = true;
        doc.clear();
        if (openf1Get("/car_data" + sk + "&driver_number=" + g_myNumber + "&date%3E" + isoUtc(T - 3) + "&date%3C=" + Tiso, doc, &f) == 200) {
            JsonArray a = doc.as<JsonArray>();
            if (a.size()) {
                JsonObject last = a[a.size() - 1];
                speed = last["speed"] | 0;
                gear = last["n_gear"] | 0;
                throttle = last["throttle"] | 0;
                brake = (last["brake"] | 0) > 0;
            }
        }
    }

    // 4) one slower-changing thing per tick: lap, tyres, race control
    char rc[160] = "";
    bool haveRc = false;
    switch (g_rotate++ % 3) {
    case 0: {
        JsonDocument f;
        f[0]["lap_number"] = true;
        doc.clear();
        if (openf1Get("/laps" + sk + "&driver_number=" + g_myNumber + "&date_start%3C=" + Tiso, doc, &f) == 200)
            for (JsonObject l : doc.as<JsonArray>()) g_lap = max(g_lap, (int)(l["lap_number"] | 0));
        break;
    }
    case 1: {
        JsonDocument f;
        f[0]["compound"] = true; f[0]["lap_start"] = true;
        doc.clear();
        if (openf1Get("/stints" + sk + "&driver_number=" + g_myNumber, doc, &f) == 200) {
            int count = 0;
            for (JsonObject s : doc.as<JsonArray>()) {
                if ((s["lap_start"] | 0) <= max(g_lap, 1)) {
                    count++;
                    copyStr(g_compound, sizeof(g_compound), s["compound"]);
                }
            }
            g_stops = max(0, count - 1);
        }
        break;
    }
    case 2: {
        JsonDocument f;
        f[0]["message"] = true;
        doc.clear();
        if (openf1Get("/race_control" + sk + "&date%3E" + isoUtc(T - 15 * 60) + "&date%3C=" + Tiso, doc, &f) == 200) {
            JsonArray a = doc.as<JsonArray>();
            if (a.size()) {
                copyStr(rc, sizeof(rc), a[a.size() - 1]["message"]);
                haveRc = true;
            }
        }
        break;
    }
    }

    // 5) team radio every 20 s. F1 publishes a selection of clips (a handful per driver per race).
    // In a replay we look 60 s ahead so each clip can be played the moment it aired, even when
    // sharing OpenF1 with other displays stretches the gap between checks.
    struct NewClip { int64_t atMs; int driver; char url[208]; };
    NewClip clips[RADIO_CLIPS];
    int nClips = 0;
    if (settings.radioMode && g_myNumber && (int32_t)(millis() - g_nextRadio) >= 0) {
        g_nextRadio = millis() + 20000;
        if (!g_radioUpTo) g_radioUpTo = T;   // nothing from before we started watching
        time_t upTo = g_replay ? T + 60 : T;
        if (upTo > g_radioUpTo) {
            JsonDocument f;
            f[0]["driver_number"] = true; f[0]["date"] = true; f[0]["recording_url"] = true;
            String q = "/team_radio" + sk + "&date%3E" + isoUtc(g_radioUpTo) + "&date%3C=" + isoUtc(upTo);
            if (settings.radioMode == 1) q += "&driver_number=" + String(g_myNumber);
            doc.clear();
            if (openf1Get(q, doc, &f) == 200) {
                g_radioUpTo = upTo;
                for (JsonObject c : doc.as<JsonArray>()) {
                    const char *url = c["recording_url"] | "";
                    if (!*url || strlen(url) >= sizeof(clips[0].url) || nClips == RADIO_CLIPS) continue;
                    clips[nClips].atMs = isoToMs(c["date"]);
                    clips[nClips].driver = c["driver_number"] | 0;
                    strlcpy(clips[nClips].url, url, sizeof(clips[0].url));
                    nClips++;
                }
                if (nClips) Serial.printf("[radio] %d new clip(s)\n", nClips);
            }
        }
    }

    // Publish
    Lock l;
    LiveData &L = app.live;
    L.shownOffsetMs = g_replay ? (int64_t)g_replayFrom * 1000 - g_replayStartedMs : ((int64_t)now - 3) * 1000 - millis();
    for (int i = 0; i < nClips; i++) {
        RadioClip &c = app.radio[++app.radioSeq % RADIO_CLIPS];
        c.seq = app.radioSeq;
        c.atMs = clips[i].atMs;
        c.driver = clips[i].driver;
        strlcpy(c.url, clips[i].url, sizeof(c.url));
    }
    if (app.map) for (int n = 1; n < 100; n++) app.map->pos[n] = g_positions[n];
    L.active = true;
    L.replay = g_replay;
    copyStr(L.sessionName, sizeof(L.sessionName), g_session.name);
    L.lap = g_lap;
    L.position = g_positions[g_myNumber];
    if (myGap[0]) copyStr(L.gapToLeader, sizeof(L.gapToLeader), myGap);
    if (myInt[0]) copyStr(L.interval, sizeof(L.interval), myInt);
    copyStr(L.compound, sizeof(L.compound), g_compound);
    L.stops = g_stops;
    if (speed >= 0) { L.speedKmh = speed; L.gear = gear; L.throttle = throttle; L.braking = brake; }
    if (haveRc) copyStr(L.raceControl, sizeof(L.raceControl), rc);

    // Timing rows: P1, P2 and our driver (or P3 if we're in the top three)
    int byPos[30] = {0};
    for (int n = 1; n < 100; n++)
        if (g_positions[n] > 0 && g_positions[n] < 30) byPos[g_positions[n]] = n;
    int rows[3] = {byPos[1], byPos[2], byPos[3]};
    int myPos = g_positions[g_myNumber];
    if (myPos > 3) rows[2] = g_myNumber;
    L.topCount = 0;
    for (int i = 0; i < 3; i++) {
        int n = rows[i];
        if (!n) continue;
        TimingRow &r = L.top[L.topCount++];
        r.number = n;
        r.pos = g_positions[n];
        copyStr(r.gap, sizeof(r.gap), r.pos == 1 ? "Leader" : gaps[n][0] ? gaps[n] : "");
    }
    app.liveVersion++;
}

// Acronym / team colour lookups for the UI's timing rows.
const char *liveAcronym(int n) { return (n > 0 && n < 100) ? g_acronym[n] : ""; }
bool liveIsMine(int n) { return n > 0 && n == g_myNumber; }
const char *liveTeamColour(int n) { return (n > 0 && n < 100) ? g_teamColour[n] : ""; }

// ---------------------------------------------------------------- task

// ---------------------------------------------------------------- driver photo and car picture

// Boards without the driver page pictures (the T-Display test board) get these do-nothing versions.
__attribute__((weak)) bool driverImagesLoad(int, const char *, const char *) { return true; }
__attribute__((weak)) bool engineImageLoad(int, const char *) { return true; }
__attribute__((weak)) bool cardsFetch(const char *) { return true; }

// The picture for the engine screen: which engine depends only on the driver's team.
static bool fetchEngineImage() {
    const int driver = settings.driverNumber;
    char team[24] = "";
    {
        Lock l;
        const DriverEntry *d = findDriver(driver);
        if (d) copyStr(team, sizeof(team), d->teamId);
    }
    if (!team[0]) return false;
    const EngineInfo *e = engineFor(team);
    return !e || engineImageLoad(driver, e->image);
}

// F1's image server names pictures by its own driver id ("oscpia01") and team slug ("mclaren").
// OpenF1's driver list has both: the id inside headshot_url, the slug from team_name.
static bool fetchDriverImages() {
    char acr[4] = "";
    const int driver = settings.driverNumber;
    {
        Lock l;
        const DriverEntry *d = findDriver(settings.driverNumber);
        if (d) copyStr(acr, sizeof(acr), d->code);
    }
    if (!acr[0]) return false;
    JsonDocument filter;
    filter[0]["headshot_url"] = true; filter[0]["team_name"] = true;
    JsonDocument doc(PsramAllocator::instance());
    if (openf1Get(String("/drivers?session_key=latest&name_acronym=") + acr, doc, &filter) != 200) return false;
    JsonArray list = doc.as<JsonArray>();
    if (list.size() == 0) return false;
    JsonObject d = list[list.size() - 1];
    char team[32] = "", code[16] = "";
    int n = 0;
    for (const char *p = d["team_name"] | ""; *p && n < (int)sizeof(team) - 1; p++)
        if (isalnum((unsigned char)*p)) team[n++] = tolower((unsigned char)*p);
    team[n] = 0;
    const char *hs = d["headshot_url"] | "";
    const char *end = strstr(hs, ".png.transform");
    if (end) {
        const char *start = end;
        while (start > hs && start[-1] != '/') start--;
        size_t len = min((size_t)(end - start), sizeof(code) - 1);
        memcpy(code, start, len);
        code[len] = 0;
        for (char *c = code; *c; c++) *c = tolower((unsigned char)*c);
    }
    if (!team[0]) return false;
    return driverImagesLoad(driver, code, team);
}

static void netTask(void *) {
    uint32_t nextDrivers = 0, nextResult = 0, nextSchedule = 0, nextNews = 0, nextImages = 0, nextEngine = 0;
    uint32_t nextCards = 0;
    char cardsFor[sizeof(settings.cardsSheet)] = "";
    int imagesFor = 0;   // driver whose pictures are on screen
    bool lastReplaySetting = settings.replayMode;
    int lastDriver = settings.driverNumber;

    for (;;) {
        if (WiFi.status() != WL_CONNECTED || !timeIsValid()) { delay(500); continue; }
        uint32_t ms = millis();

        if (app.refreshRequested || settings.driverNumber != lastDriver || settings.replayMode != lastReplaySetting) {
            app.refreshRequested = false;
            lastDriver = settings.driverNumber;
            lastReplaySetting = settings.replayMode;
            nextDrivers = nextResult = nextSchedule = nextNews = 0;
            g_replay = false;
            resetLive();
            g_nextSessionCheck = 0;
        }

        if ((int32_t)(ms - nextDrivers) >= 0) nextDrivers = ms + (fetchDrivers() ? 10 : 1) * 60000UL;
        // Driver pictures come first after a driver change, so they don't wait for results and news.
        if (settings.driverNumber != imagesFor) {
            imagesFor = settings.driverNumber;
            nextImages = nextEngine = 0;
        }
        // Once per driver; if anything is missing (no driver list yet, F1 lacks a picture), retry in 5 min.
        if (imagesFor && nextImages != UINT32_MAX && (int32_t)(millis() - nextImages) >= 0)
            nextImages = fetchDriverImages() ? UINT32_MAX : millis() + 5 * 60000UL;
        if (imagesFor && nextEngine != UINT32_MAX && (int32_t)(millis() - nextEngine) >= 0)
            nextEngine = fetchEngineImage() ? UINT32_MAX : millis() + 5 * 60000UL;
        if ((int32_t)(ms - nextResult) >= 0) nextResult = ms + (fetchLastRace() ? 10 : 1) * 60000UL;
        if ((int32_t)(ms - nextSchedule) >= 0) nextSchedule = ms + (fetchSchedule() ? 60 : 2) * 60000UL;
        if ((int32_t)(ms - nextNews) >= 0) nextNews = ms + (fetchNews() ? 15 : 2) * 60000UL;
        // Card collections: every 3 hours, straight away when the sheet changes or the Cards screen asks.
        if (strcmp(cardsFor, settings.cardsSheet) || app.cardsRequested) {
            strlcpy(cardsFor, settings.cardsSheet, sizeof(cardsFor));
            app.cardsRequested = false;
            nextCards = 0;
        }
        if ((int32_t)(millis() - nextCards) >= 0)
            nextCards = millis() + (cardsFetch(cardsFor) ? 180 : 10) * 60000UL;

        if ((int32_t)(millis() - g_nextSessionCheck) >= 0) {
            checkSession();
            g_nextSessionCheck = millis() + (g_liveActive ? 120 : 60) * 1000UL;
        }
        mapTopUp();
        if (g_liveActive && g_session.key && (int32_t)(millis() - g_nextTick) >= 0) {
            g_nextTick = millis() + 10000;
            liveTick();
        }

        otaTick();
        waitMs(250);
    }
}

void netTaskStart() {
    app.news.items = (Headline *)heap_caps_calloc(MAX_HEADLINES, sizeof(Headline), MALLOC_CAP_SPIRAM);
    xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 0);
}
