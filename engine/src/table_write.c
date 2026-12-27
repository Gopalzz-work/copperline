#include "table_write.h"

static bool is_in(char value, const char *set)
{
    size_t k = 0U;
    while (set[k] != '\0' && set[k] != value) {
        k++;
    }
    return (bool)(set[k] != '\0');
}

static bool has_one_of(const char *text, const char *set) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (is_in(text[i], set)) {
            return true;
        }
    }
    return false;
}

/* A net such as "+3V3" and a value such as "-5 V" are not formulas that can
 * call something. */
static bool is_formula(const char *text)
{
    return (bool)(text[0] == '=' || text[0] == '@' || text[0] == '\t'
                  || text[0] == '\r'
                  || ((text[0] == '+' || text[0] == '-')
                      && has_one_of(text, "(|!")));
}

void cp_csv_cell(CpSink *sink, const char *text, bool last)
{
    const bool quoted = has_one_of(text, ",;\t\"\r\n");
    cp_sink_text(sink, quoted ? "\"" : "");
    cp_sink_text(sink, is_formula(text) ? "'" : "");
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] == '"') {
            cp_sink_char(sink, '"');
        }
        cp_sink_char(sink, text[i]);
    }
    cp_sink_text(sink, quoted ? "\"" : "");
    cp_sink_text(sink, last ? "\r\n" : ",");
}
