#include "json_write.h"
#include "text.h"

static void raw_char(CpJsonWriter *w, char value)
{
    if (!w->failed) {
        cp_sink_char(w->sink, value);
        w->failed = w->sink->failed;
    }
}

static void raw(CpJsonWriter *w, const char *text)
{
    if (!w->failed) {
        cp_sink_text(w->sink, text);
        w->failed = w->sink->failed;
    }
}

/* Return the length of the valid UTF-8 sequence at text, or 0. */
static size_t sequence_length(const char *text)
{
    unsigned char lead = (unsigned char)text[0];
    size_t length = 1U;
    if (lead >= 0xF0U) {
        length = 4U;
    } else if (lead >= 0xE0U) {
        length = 3U;
    } else if (lead >= 0xC0U) {
        length = 2U;
    }
    for (size_t i = 1U; i < length; ++i) {
        if (text[i] == '\0') {
            return 0U;
        }
    }
    return cp_utf8_valid(text, length) ? length : 0U;
}

static void escape(CpJsonWriter *w, unsigned char c)
{
    static const char hex[] = "0123456789abcdef";
    if (c == (unsigned char)'"' || c == (unsigned char)'\\') {
        raw_char(w, '\\');
        raw_char(w, (char)c);
        return;
    }
    raw(w, "\\u00");
    raw_char(w, hex[((unsigned)c >> 4U) & 0x0FU]);
    raw_char(w, hex[(unsigned)c & 0x0FU]);
}

static void quoted(CpJsonWriter *w, const char *text)
{
    raw_char(w, '"');
    size_t i = 0U;
    while (text[i] != '\0' && !w->failed) {
        unsigned char c = (unsigned char)text[i];
        if (c == (unsigned char)'"' || c == (unsigned char)'\\' || c < 32U
            || c == 127U) {
            escape(w, c);
            i++;
            continue;
        }
        size_t length = sequence_length(&text[i]);
        if (length == 0U) {
            raw(w, "\\ufffd");
            i++;
            continue;
        }
        for (size_t k = 0U; k < length; ++k) {
            raw_char(w, text[i + k]);
        }
        i += length;
    }
    raw_char(w, '"');
}

/* Write the comma and the key. Return false when the writer cannot continue. */
static bool begin(CpJsonWriter *w, const char *key)
{
    if (w == NULL || w->failed) {
        return false;
    }
    if (w->used[w->depth]) {
        raw_char(w, ',');
    }
    w->used[w->depth] = true;
    if (key != NULL) {
        quoted(w, key);
        raw_char(w, ':');
    }
    return (bool)!w->failed;
}

void cp_json_write_init(CpJsonWriter *w, FILE *out)
{
    if (w == NULL) {
        return;
    }
    cp_zero_bytes(w, sizeof *w);
    cp_sink_file(&w->file, out);
    w->sink = &w->file;
    w->failed = w->file.failed;
}

void cp_json_write_init_sink(CpJsonWriter *w, CpSink *sink)
{
    if (w == NULL) {
        return;
    }
    cp_zero_bytes(w, sizeof *w);
    w->sink = sink;
    w->failed = (bool)(sink == NULL || sink->failed);
}

static void open_container(CpJsonWriter *w, const char *key, bool array)
{
    if (!begin(w, key)) {
        return;
    }
    if (w->depth >= (unsigned)CP_JSON_WRITE_DEPTH) {
        w->failed = true;
        return;
    }
    w->depth++;
    w->used[w->depth] = false;
    w->array[w->depth] = array;
    raw_char(w, array ? '[' : '{');
}

void cp_json_write_object(CpJsonWriter *w, const char *key)
{
    open_container(w, key, false);
}

void cp_json_write_array(CpJsonWriter *w, const char *key)
{
    open_container(w, key, true);
}

void cp_json_write_end(CpJsonWriter *w)
{
    if (w == NULL || w->failed) {
        return;
    }
    if (w->depth == 0U) {
        w->failed = true;
        return;
    }
    raw_char(w, w->array[w->depth] ? ']' : '}');
    w->depth--;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void cp_json_write_text(CpJsonWriter *w, const char *key, const char *value)
{
    if (begin(w, key)) {
        quoted(w, value == NULL ? "" : value);
    }
}

void cp_json_write_optional(CpJsonWriter *w, const char *key, const char *value)
{
    if (value == NULL || value[0] == '\0') {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_text(w, key, value);
}

static void digits(CpJsonWriter *w, unsigned long long value)
{
    char text[21] = {0};
    size_t start = sizeof text - 1U;
    do {
        start--;
        text[start] = (char)('0' + (int)(value % 10ULL));
        value /= 10ULL;
    } while (value > 0ULL && start > 0U);
    raw(w, &text[start]);
}

void cp_json_write_uint(CpJsonWriter *w, const char *key,
                        unsigned long long value)
{
    if (begin(w, key)) {
        digits(w, value);
    }
}

void cp_json_write_bool(CpJsonWriter *w, const char *key, bool value)
{
    if (begin(w, key)) {
        raw(w, value ? "true" : "false");
    }
}

void cp_json_write_null(CpJsonWriter *w, const char *key)
{
    if (begin(w, key)) {
        raw(w, "null");
    }
}

void cp_json_write_micro(CpJsonWriter *w, const char *key, int64_t value)
{
    if (!begin(w, key)) {
        return;
    }
    unsigned long long size = value < 0
        ? (unsigned long long)(-(value + 1)) + 1ULL
        : (unsigned long long)value;
    if (value < 0) {
        raw_char(w, '-');
    }
    digits(w, size / 1000000ULL);
    unsigned long long rest = size % 1000000ULL;
    if (rest == 0ULL) {
        return;
    }
    raw_char(w, '.');
    for (unsigned long long scale = 100000ULL; scale > 0ULL && rest > 0ULL;
         scale /= 10ULL) {
        raw_char(w, (char)('0' + (int)(rest / scale)));
        rest %= scale;
    }
}

void cp_json_write_checked(CpJsonWriter *w, const char *key, const char *json, // NOLINT(bugprone-easily-swappable-parameters)
                           size_t len)
{
    if (begin(w, key)) {
        cp_sink_bytes(w->sink, json, len);
        w->failed = w->sink->failed;
    }
}

bool cp_json_write_finish(CpJsonWriter *w)
{
    if (w == NULL || w->failed || w->depth != 0U) {
        return false;
    }
    raw_char(w, '\n');
    return (bool)(!w->failed && cp_sink_flush(w->sink));
}
