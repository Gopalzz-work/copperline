#include "freerouting_result.h"
#include "status.h"
#include <stdint.h>
#include "text.h"

enum {
    MAX_DEPTH = 60
};

/* key is the last text in the outer object that a colon followed. arrays has one
 * bit for each open level: 1 for an array and 0 for an object. */
typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    size_t depth;
    uint64_t arrays;
    char key[CP_ROUTER_WORD_CAP];
    char word[CP_ROUTER_WORD_CAP];
    unsigned versions;
    unsigned states;
    unsigned flags;
} Scan;

/* Read a string from its first quote. A long string or an escape gives an
 * empty word, because no fact has one. */
static bool scan_string(Scan *scan)
{
    CpText out;
    bool plain = true;
    cp_text_init(&out, scan->word, sizeof scan->word);
    for (scan->pos++; scan->pos < scan->len && scan->text[scan->pos] != '"';
         scan->pos++) {
        char c = scan->text[scan->pos];
        if (c == '\\') {
            plain = false;
            scan->pos++;
        }
        cp_text_char(&out, c);
    }
    if (scan->pos >= scan->len) {
        return false;
    }
    scan->pos++;
    if (!plain || out.failed) {
        scan->word[0] = '\0';
    }
    return true;
}

/* Read a number or a name such as true, up to the next separator. */
static void scan_word(Scan *scan)
{
    CpText out;
    cp_text_init(&out, scan->word, sizeof scan->word);
    for (; scan->pos < scan->len; scan->pos++) {
        char c = scan->text[scan->pos];
        if (c == ',' || c == '}' || c == ']' || c == ' ' || c == '\n' || c == '\r'
            || c == '\t') {
            break;
        }
        cp_text_char(&out, c);
    }
}

static void take_value(Scan *scan, bool quoted, CpRouterResult *result)
{
    if (scan->depth != 1U) {
        return;
    }
    if (quoted && cp_text_is(scan->key, "app_version")) {
        scan->versions += cp_copy(result->version, sizeof result->version, scan->word)
            ? 1U : 2U;
    } else if (quoted && cp_text_is(scan->key, "final_state")) {
        scan->states += cp_copy(result->state, sizeof result->state, scan->word) ? 1U : 2U;
    } else if (!quoted && cp_text_is(scan->key, "output_written")) {
        result->written = cp_text_is(scan->word, "true");
        scan->flags += 1U;
    }
    scan->key[0] = '\0';
}

static void skip_space(Scan *scan)
{
    while (scan->pos < scan->len
           && (scan->text[scan->pos] == ' ' || scan->text[scan->pos] == '\n'
               || scan->text[scan->pos] == '\r' || scan->text[scan->pos] == '\t')) {
        scan->pos++;
    }
}

/* Read one item. Return false at the end of the object and after an error. */
static bool step(Scan *scan, CpRouterResult *result)
{
    skip_space(scan);
    if (scan->pos >= scan->len) {
        return false;
    }
    char c = scan->text[scan->pos];
    if (c == '{' || c == '[') {
        scan->arrays = scan->arrays * 2U + (c == '[' ? 1U : 0U);
        scan->depth++;
        scan->pos++;
        return (bool)(scan->depth <= (size_t)MAX_DEPTH);
    }
    if (c == '}' || c == ']') {
        if ((scan->arrays % 2U == 1U) != (c == ']')) {
            return false;
        }
        scan->arrays /= 2U;
        scan->pos++;
        scan->depth--;
        return (bool)(scan->depth > 0U);
    }
    if (c == ',') {
        scan->pos++;
    } else if (c == '"') {
        if (!scan_string(scan)) {
            return false;
        }
        skip_space(scan);
        if (scan->pos < scan->len && scan->text[scan->pos] == ':') {
            scan->pos++;
            return (bool)(scan->depth != 1U
                          || cp_copy(scan->key, sizeof scan->key, scan->word));
        }
        take_value(scan, true, result);
    } else {
        scan_word(scan);
        take_value(scan, false, result);
    }
    return true;
}

bool cp_router_result_read(const char *text, size_t len, CpRouterResult *result)
{
    Scan scan = {text, len, 0U, 0U, 0U, {0}, {0}, 0U, 0U, 0U};
    CpRouterResult empty = {{0}, {0}, false};
    *result = empty;
    skip_space(&scan);
    if (scan.pos >= len || text[scan.pos] != '{') {
        return false;
    }
    for (size_t i = 0U; i <= len; ++i) {
        size_t before = scan.pos;
        if (!step(&scan, result) || scan.pos == before) {
            break;
        }
    }
    skip_space(&scan);
    return (bool)(scan.depth == 0U && scan.pos == len && scan.versions == 1U
                  && scan.states == 1U && scan.flags == 1U);
}
