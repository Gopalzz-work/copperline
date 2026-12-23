#include "board_json.h"
#include "status.h"
#include "text.h"

enum {
    NUMBER_CAP = 24,
    /* The longest text of a report: one line about a picture, or a recovery. */
    TEXT_MAX = 4096,
    DECIMALS = 1000000
};

void cp_board_json_init(CpBoardJson *json, CpSink *out)
{
    json->out = out;
    json->failed = false;
    json->bytes = 0U;
}

/* Without an output, only count the bytes. */
static void put_char(CpBoardJson *json, char value)
{
    if (json->out != NULL && !json->failed) {
        cp_sink_char(json->out, value);
        json->failed = json->out->failed;
    }
    json->bytes += (unsigned char)value > 127U ? 2U : 1U;
}

void cp_board_json_raw(CpBoardJson *json, const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        put_char(json, text[i]);
    }
}

void cp_board_json_string(CpBoardJson *json, const char *text)
{
    char part[CP_JSON_CHAR_CAP];
    size_t len = 0U;
    size_t used = 1U;
    while (len < (size_t)TEXT_MAX && text[len] != '\0') {
        len++;
    }
    /* No field of a board report is longer. If one is, its end is visible. */
    const char *end = text[len] == '\0' ? "" : "...";
    put_char(json, '"');
    for (size_t at = 0U; at < len && used > 0U; at += used) {
        used = cp_json_char(&text[at], len - at, part);
        cp_board_json_raw(json, part);
    }
    cp_board_json_raw(json, end);
    put_char(json, '"');
}

void cp_board_json_uint(CpBoardJson *json, unsigned long long value)
{
    char digits[NUMBER_CAP];
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    cp_board_json_raw(json, digits);
}

void cp_board_json_int(CpBoardJson *json, int32_t value)
{
    long long wide = value;
    if (wide < 0) {
        put_char(json, '-');
        wide = -wide;
    }
    cp_board_json_uint(json, (unsigned long long)wide);
}

void cp_board_json_bool(CpBoardJson *json, bool value)
{
    cp_board_json_raw(json, value ? "true" : "false");
}

/* The angle is from 0 to less than 360. */
void cp_board_json_angle(CpBoardJson *json, double value)
{
    unsigned long parts = value > 0.0 && value < 360.0
        ? (unsigned long)(value * (double)DECIMALS + 0.5) : 0UL;
    unsigned long rest = parts % (unsigned long)DECIMALS;
    cp_board_json_uint(json, parts / (unsigned long)DECIMALS);
    if (rest == 0UL) {
        return;
    }
    put_char(json, '.');
    for (unsigned long place = (unsigned long)DECIMALS / 10UL; rest > 0UL; place /= 10UL) {
        put_char(json, (char)('0' + (char)(rest / place)));
        rest %= place;
    }
}

void cp_board_json_hash(CpBoardJson *json, uint64_t hash)
{
    char text[32];
    cp_board_json_string(json, cp_hash_format(text, hash) ? text : "");
}

void cp_board_json_first(CpBoardJson *json, const char *name)
{
    cp_board_json_raw(json, "{\"");
    cp_board_json_raw(json, name);
    cp_board_json_raw(json, "\":");
}

void cp_board_json_field(CpBoardJson *json, const char *name)
{
    cp_board_json_raw(json, ",\"");
    cp_board_json_raw(json, name);
    cp_board_json_raw(json, "\":");
}

bool cp_board_json_finish(CpBoardJson *json)
{
    cp_board_json_raw(json, "}\n");
    return (bool)(!json->failed && cp_sink_flush(json->out));
}

void cp_board_json_page_open(CpBoardJson *json, CpBoardJsonPage *page, const char *name,
                             uint32_t from, uint32_t limit, size_t total) // NOLINT(bugprone-easily-swappable-parameters)
{
    page->from = (size_t)from;
    size_t all = limit == 0U ? (size_t)CP_BOARD_REPORT_SHORT : (size_t)CP_BOARD_REPORT_LONG;
    page->max = limit == 0U ? SIZE_MAX : (size_t)limit;
    page->size = json->bytes + (size_t)CP_BOARD_PAGE_MIN < all ? all - json->bytes
        : (size_t)CP_BOARD_PAGE_MIN;
    page->left = page->size;
    page->count = 0U;
    page->full = false;
    cp_board_json_field(json, name);
    cp_board_json_first(json, "total");
    cp_board_json_uint(json, total);
    cp_board_json_field(json, "from");
    cp_board_json_uint(json, from);
    cp_board_json_field(json, "items");
    cp_board_json_raw(json, "[");
}

bool cp_board_json_page_take(CpBoardJson *json, CpBoardJsonPage *page, size_t bytes)
{
    /* Each entry but the first one has a comma. */
    size_t need = page->count > 0U ? bytes + 1U : bytes;
    page->full = (bool)(page->full || page->count >= page->max
                        || (page->count > 0U && need > page->left));
    if (page->full) {
        return false;
    }
    if (page->count > 0U) {
        cp_board_json_raw(json, ",");
    }
    page->left = need < page->left ? page->left - need : 0U;
    page->count++;
    return true;
}

void cp_board_json_page_close(CpBoardJson *json, const CpBoardJsonPage *page, size_t total)
{
    size_t next = page->from + page->count;
    cp_board_json_raw(json, "]");
    cp_board_json_field(json, "next");
    if (next < total) {
        cp_board_json_uint(json, next);
    } else {
        cp_board_json_raw(json, "null");
    }
    cp_board_json_raw(json, "}");
}
