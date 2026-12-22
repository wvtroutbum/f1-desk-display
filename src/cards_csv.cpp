// CSV reading for the card collection sheet (see cards.h). No Arduino calls in here.
#include "cards.h"
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

CardsData cards;

namespace {

// Walks a CSV text one field at a time: quoted fields, "" inside quotes, CRLF or LF line ends.
struct CsvReader {
    const char *p, *end;
    bool atRowEnd = false;

    CsvReader(const char *s, size_t n) : p(s), end(s + n) {}
    bool done() const { return p >= end; }

    // Copies the next field into out (trimmed, cut to fit). Sets atRowEnd after a row's last field.
    void field(char *out, size_t n) {
        size_t k = 0;
        atRowEnd = false;
        bool quoted = p < end && *p == '"';
        if (quoted) p++;
        while (p < end) {
            char c = *p;
            if (quoted) {
                if (c == '"') {
                    if (p + 1 < end && p[1] == '"') { if (k + 1 < n) out[k++] = '"'; p += 2; continue; }
                    quoted = false; p++; continue;
                }
            } else if (c == ',') { p++; break; }
            else if (c == '\r' || c == '\n') {
                if (c == '\r' && p + 1 < end && p[1] == '\n') p++;
                p++;
                atRowEnd = true;
                break;
            }
            if (k + 1 < n) out[k++] = c;
            p++;
        }
        if (p >= end) atRowEnd = true;
        while (k && isspace((unsigned char)out[k - 1])) k--;
        out[k] = 0;
        size_t lead = 0;
        while (out[lead] && isspace((unsigned char)out[lead])) lead++;
        if (lead) memmove(out, out + lead, k - lead + 1);
    }
};

enum Col { C_YEAR, C_PRODUCT, C_NUMBER, C_DRIVER, C_TEAM, C_CATEGORY, C_PARALLEL, C_GRADE, C_QTY, C_PAID,
           C_VALUE, C_DATE, C_COUNT };

// Header text -> column, by the start of the header ("Paid ($ each)" -> Paid).
int columnFor(const char *h) {
    static const struct { const char *prefix; int col; } NAMES[] = {
        {"year", C_YEAR}, {"product", C_PRODUCT}, {"set", C_PRODUCT}, {"card", C_NUMBER}, {"number", C_NUMBER},
        {"#", C_NUMBER}, {"driver", C_DRIVER}, {"team", C_TEAM}, {"category", C_CATEGORY}, {"insert", C_CATEGORY},
        {"parallel", C_PARALLEL}, {"grade", C_GRADE}, {"qty", C_QTY}, {"quantity", C_QTY}, {"paid", C_PAID},
        {"value date", C_DATE}, {"valued", C_DATE}, {"value", C_VALUE}, {"date", C_DATE},
    };
    char low[32];
    size_t k = 0;
    for (; h[k] && k + 1 < sizeof(low); k++) low[k] = (char)tolower((unsigned char)h[k]);
    low[k] = 0;
    for (auto &n : NAMES)
        if (!strncmp(low, n.prefix, strlen(n.prefix))) return n.col;
    return -1;
}

// "$1,234.50" -> 1234.5; blank or text -> 0.
float money(const char *s) {
    char buf[24];
    size_t k = 0;
    for (; *s && k + 1 < sizeof(buf); s++)
        if (isdigit((unsigned char)*s) || *s == '.' || *s == '-') buf[k++] = *s;
    buf[k] = 0;
    return k ? (float)atof(buf) : 0.f;
}

void put(char *dst, size_t n, const char *src) {
    strncpy(dst, src, n - 1);
    dst[n - 1] = 0;
}

}  // namespace

int cardsParseCsv(const char *csv, size_t len, CardRow *rows, int maxRows) {
    CsvReader r(csv, len);
    int colOf[24];
    int cols = 0;
    char f[96];
    // Header row
    while (!r.done() && cols < 24) {
        r.field(f, sizeof(f));
        colOf[cols++] = columnFor(f);
        if (r.atRowEnd) break;
    }
    while (!r.done() && !r.atRowEnd) r.field(f, sizeof(f));   // more than 24 columns: skip the rest
    int count = 0;
    while (!r.done() && count < maxRows) {
        CardRow c{};
        bool any = false;
        int i = 0;
        do {
            r.field(f, sizeof(f));
            int col = i < cols ? colOf[i] : -1;
            i++;
            if (col < 0 || !f[0]) continue;
            any = true;
            switch (col) {
                case C_YEAR: put(c.year, sizeof(c.year), f); break;
                case C_PRODUCT: put(c.product, sizeof(c.product), f); break;
                case C_NUMBER: put(c.number, sizeof(c.number), f[0] == '#' ? f + 1 : f); break;
                case C_DRIVER: put(c.driver, sizeof(c.driver), f); break;
                case C_TEAM: put(c.team, sizeof(c.team), f); break;
                case C_CATEGORY: put(c.category, sizeof(c.category), f); break;
                case C_PARALLEL: put(c.parallel, sizeof(c.parallel), f); break;
                case C_GRADE: put(c.grade, sizeof(c.grade), f); break;
                case C_QTY: c.qty = atoi(f); break;
                case C_PAID: c.paid = money(f); break;
                case C_VALUE: c.value = money(f); break;
                case C_DATE: put(c.valueDate, sizeof(c.valueDate), f); break;
            }
        } while (!r.atRowEnd && !r.done());
        // A row counts when it names a card: a driver, or a set and number.
        if (!any || !(c.driver[0] || (c.product[0] && c.number[0]))) continue;
        if (c.qty <= 0) c.qty = 1;
        rows[count++] = c;
    }
    return count;
}

int cardsParseCollectors(const char *csv, size_t len, char names[][24], int maxNames) {
    CsvReader r(csv, len);
    char f[64];
    bool header = true;
    int n = 0;
    while (!r.done() && n < maxNames) {
        r.field(f, sizeof(f));
        char first[24];
        put(first, sizeof(first), f);
        while (!r.atRowEnd && !r.done()) r.field(f, sizeof(f));
        if (header) { header = false; continue; }
        if (!first[0]) continue;
        if (!strcasecmp(first, "total")) break;
        put(names[n++], 24, first);
    }
    return n;
}

bool cardsSheetId(const char *typed, char *out, size_t n) {
    const char *s = typed ? typed : "";
    const char *d = strstr(s, "/d/");
    if (d) s = d + 3;
    while (*s == ' ') s++;
    size_t k = 0;
    while ((isalnum((unsigned char)s[k]) || s[k] == '-' || s[k] == '_') && k + 1 < n) { out[k] = s[k]; k++; }
    out[k] = 0;
    return k >= 25;   // ids are ~44 characters (a "Publish to web" link gives "e" here)
}
