#include "measure_changes.h"
#include <stdio.h>
#include <string.h>

enum {
    TEXT_CAP = 4194304
};

/* The text before the change. */
static char old[TEXT_CAP];

/* Start the text again. Each function then writes it line by line. */
static const char *take(void)
{
    const int len = snprintf(old, sizeof old, "%s", mt_text());
    CHECK(len > 0 && (size_t)len < sizeof old, "the text of the board fits");
    mt_again_empty();
    return old;
}

/* The length of the line with its end. */
static size_t line_length(const char *line)
{
    const size_t len = strcspn(line, "\n");
    return line[len] == '\n' ? len + 1U : len;
}

static bool starts_with(const char *line, const char *word)
{
    return (bool)(strncmp(line, word, strlen(word)) == 0);
}

bool mc_not_fitted(const char *part)
{
    char name[64];
    bool found = false;
    (void)snprintf(name, sizeof name, "(uuid %s)", part);
    for (const char *line = take(); line[0] != '\0'; line += line_length(line)) {
        const size_t len = line_length(line);
        const char *at = strstr(line, name);
        mt_add("%.*s", (int)len, line);
        if (starts_with(line, "(footprint ") && at != NULL && at < line + len) {
            mt_add("(attr smd dnp)\n");
            found = true;
        }
    }
    return found;
}
