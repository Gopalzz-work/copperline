#include "recognise.h"
#include "recognise_circuit.h"
#include "text.h"

/* A small JSON writer. All texts come from CpRecogMatch and are short. */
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

/* The labels have no control characters. */
static void put_string(Writer *w, const char *text)
{
    put_char(w, '"');
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] == '"' || text[i] == '\\') {
            put_char(w, '\\');
        }
        put_char(w, text[i]);
    }
    put_char(w, '"');
}

static void put_uint(Writer *w, unsigned long long value)
{
    char digits[24];
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    put(w, digits);
}

static void put_count(Writer *w, const char *name, size_t value)
{
    put(w, name);
    put_uint(w, value);
}

static void put_match(Writer *w, const CpRecognition *result, const CpRecogMatch *match)
{
    char id[CP_OBL_ID_CAP];
    put(w, "{\"kind\":");
    put_string(w, cp_recog_kind_name(match->kind));
    put(w, ",\"name\":");
    put_string(w, match->name);
    put(w, match->possible ? ",\"state\":\"possible\",\"evidence\":["
        : ",\"state\":\"matched\",\"evidence\":[");
    for (size_t i = 0U; i < match->fact_count; ++i) {
        put(w, i > 0U ? "," : "");
        put_string(w, match->facts[i]);
    }
    put(w, "],\"missing\":");
    put_string(w, match->missing);
    put(w, ",\"obligations\":[");
    for (size_t i = 0U; i < match->number_count; ++i) {
        put(w, i > 0U ? "," : "");
        put_string(w, cp_obl_id(result->numbers[match->first_number + i], id, sizeof id) ? id : "");
    }
    put(w, "]}");
}

bool cp_recog_report(const CpRecognition *result, FILE *out)
{
    Writer w = {out, false};
    size_t possible = 0U;
    for (size_t i = 0U; i < result->match_count; ++i) {
        possible += result->matches[i].possible ? 1U : 0U;
    }
    put(&w, "{\"schema\":\"copperline.recognition.v1\",\"unconfirmed\":true");
    put_count(&w, ",\"matched\":", result->match_count - possible);
    put_count(&w, ",\"possible\":", possible);
    put_count(&w, ",\"obligations_added\":", result->added);
    put_count(&w, ",\"obligations_without_id\":", result->examined.unnamed);
    put_count(&w, ",\"examined\":{\"parts\":", result->examined.parts);
    put_count(&w, ",\"parts_not_known\":", result->examined.parts_unknown);
    put_count(&w, ",\"pads\":", result->examined.pads);
    put_count(&w, ",\"ic_pads_without_name\":", result->examined.pads_no_function);
    put_count(&w, ",\"nets\":", result->examined.nets);
    put(&w, "},\"matches\":[");
    for (size_t i = 0U; i < result->match_count; ++i) {
        put(&w, i > 0U ? ",\n" : "\n");
        put_match(&w, result, &result->matches[i]);
    }
    put(&w, "\n]}\n");
    return (bool)!w.failed;
}
