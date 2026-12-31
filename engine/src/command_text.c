#include "command_text.h"
#include "platform/platform.h"

typedef enum {
    QUOTE_NONE = 0,
    QUOTE_DOUBLE = 1,
    QUOTE_SINGLE = 2
} Quote;

static bool is_plain(char c)
{
    static const char other[] = "._-/:+,@=";
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9')) {
        return true;
    }
    for (size_t i = 0U; other[i] != '\0'; ++i) {
        if (other[i] == c) {
            return true;
        }
    }
    return cp_platform_is_path_separator(c);
}

/* A POSIX shell reads some characters also between double quotes. */
static Quote quote_for(const char *value)
{
    Quote quote = value[0] == '\0' ? QUOTE_DOUBLE : QUOTE_NONE;
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        const char c = value[i];
        const bool plain = is_plain(c);
        if (c == '$' || c == '`' || c == '!' || c == '"'
            || (c == '\\' && !plain)) {
            return QUOTE_SINGLE;
        }
        quote = plain ? quote : QUOTE_DOUBLE;
    }
    return quote;
}

void cp_command_argument(CpText *text, const char *value)
{
    static const char *const marks[] = {"", "\"", "'"};
    if (text == NULL || value == NULL) {
        return;
    }
    const Quote quote = quote_for(value);
    cp_text_char(text, ' ');
    cp_text_add(text, marks[quote]);
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        if (quote == QUOTE_SINGLE && value[i] == '\'') {
            cp_text_add(text, "'\\''");
        } else {
            cp_text_char(text, value[i]);
        }
    }
    cp_text_add(text, marks[quote]);
}

void cp_command_option(CpText *text, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (text != NULL && name != NULL && value != NULL) {
        cp_text_char(text, ' ');
        cp_text_add(text, name);
        cp_command_argument(text, value);
    }
}
