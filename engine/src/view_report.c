#include "view_report.h"
#include "board_workspace.h"
#include "text.h"

typedef struct {
    FILE *out;
    bool failed;
} Writer;

static void put(Writer *w, const char *text)
{
    if (!w->failed && fputs(text, w->out) == EOF) {
        w->failed = true;
    }
}

static void put_char(Writer *w, char value)
{
    if (!w->failed && fputc((int)(unsigned char)value, w->out) == EOF) {
        w->failed = true;
    }
}

/* Write a JSON text that ends at a length or at a line feed. */
static size_t put_text(Writer *w, const char *text, size_t len)
{
    static const char hex[] = "0123456789abcdef";
    size_t i = 0U;
    put_char(w, '"');
    for (; i < len && text[i] != '\0' && text[i] != '\n'; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == (unsigned char)'"' || c == (unsigned char)'\\') {
            put_char(w, '\\');
            put_char(w, text[i]);
        } else if (c < 32U) {
            put(w, "\\u00");
            put_char(w, hex[((unsigned int)c >> 4U) & 0x0FU]);
            put_char(w, hex[(unsigned int)c & 0x0FU]);
        } else {
            put_char(w, text[i]);
        }
    }
    put_char(w, '"');
    return i;
}

static void put_uint(Writer *w, unsigned long long value)
{
    char digits[24];
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    put(w, digits);
}

static void put_string(Writer *w, const char *value)
{
    (void)put_text(w, value, (size_t)CP_PATH_CAP);
}

static void put_number(Writer *w, const char *name, unsigned long long value)
{
    put(w, name);
    put_uint(w, value);
}

static void put_hash(Writer *w, const char *name, uint64_t hash)
{
    char text[32];
    put(w, name);
    put_string(w, cp_hash_format(text, hash) ? text : "");
}

static void put_error(Writer *w, const CpViewResult *result)
{
    const CpError *error = &result->error;
    put(w, ",\"error\":{\"category\":");
    put_string(w, error->category);
    put_number(w, ",\"code\":", (unsigned long long)error->status);
    put(w, ",\"reason\":");
    put_string(w, error->reason);
    put(w, ",\"message\":");
    put_string(w, error->message);
    put(w, ",\"recovery\":");
    put_string(w, error->recovery);
    if (result->line > 0U) {
        put_number(w, ",\"line\":", result->line);
        put_number(w, ",\"column\":", result->column);
    }
    put_char(w, '}');
}

static void put_picture(Writer *w, const CpViewResult *result)
{
    const CpView *view = result->view;
    uint64_t hash = cp_board_hash_start();
    cp_hash_fnv1a_update(&hash, view->file, view->file_size);
    if (result->output != NULL) {
        put(w, ",\"picture\":{\"file\":");
        put_string(w, result->output);
    } else {
        put(w, ",\"picture\":{\"file\":null");
    }
    put_number(w, ",\"width\":", (unsigned long long)view->scene.frame.width);
    put_number(w, ",\"height\":", (unsigned long long)view->scene.frame.height);
    put_number(w, ",\"bytes\":", view->file_size);
    put_hash(w, ",\"hash\":", hash);
    put_char(w, '}');
}

static void put_facts(Writer *w, const CpViewFacts *facts)
{
    put_number(w, ",\"text\":{\"first_line\":", facts->first);
    put_number(w, ",\"total_lines\":", facts->total);
    if (facts->next > 0U) {
        put_number(w, ",\"next_line\":", facts->next);
    } else {
        put(w, ",\"next_line\":null");
    }
    put(w, ",\"lines\":[");
    for (size_t at = 0U; at < facts->len; ++at) {
        put(w, at > 0U ? "," : "");
        at += put_text(w, facts->text + at, facts->len - at);
    }
    put(w, "]}");
}

bool cp_view_report(const CpViewResult *result, FILE *out)
{
    Writer w = {out, false};
    bool ok = (bool)(result->error.status == CP_STATUS_OK);
    put(&w, "{\"schema\":\"copperline.board-view.v1\",\"ok\":");
    put(&w, ok ? "true" : "false");
    put(&w, ",\"operation\":\"inspect view\",\"board\":{\"file\":");
    put_string(&w, result->path);
    if (result->opened) {
        put_hash(&w, ",\"hash\":", result->hash);
    }
    put_char(&w, '}');
    if (!ok) {
        put_error(&w, result);
    } else if (result->view != NULL && result->facts != NULL) {
        put_picture(&w, result);
        put_facts(&w, result->facts);
    }
    put(&w, "}\n");
    return (bool)(!w.failed && fflush(out) == 0);
}
