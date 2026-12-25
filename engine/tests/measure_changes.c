#include "measure_changes.h"
#include <math.h>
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

size_t mc_replace(const char *text, const char *other)
{
    size_t count = 0U;
    const char *from = take();
    for (const char *at = strstr(from, text); at != NULL; at = strstr(from, text)) {
        mt_add("%.*s%s", (int)(at - from), from, other);
        from = at + strlen(text);
        count++;
    }
    mt_add("%s", from);
    return count;
}

/* ---- Tracks ---------------------------------------------------------------------------------- */

typedef struct {
    double x[2];
    double y[2];
} Line;

/* A part of the track with the other facts of its line, and a name of its own. */
static void write_part(const Line *line, const double part[2], const char *rest, int number)
{
    const double x = line->x[1] - line->x[0];
    const double y = line->y[1] - line->y[0];
    const char *name = strstr(rest, "(uuid ");
    CHECK(name != NULL, "each track has a uuid");
    if (name != NULL) {
        const size_t len = strcspn(name, ")");
        mt_add("(segment (start %.6f %.6f) (end %.6f %.6f)%.*s_%d))\n", line->x[0] + part[0] * x,
               line->y[0] + part[0] * y, line->x[0] + part[1] * x, line->y[0] + part[1] * y,
               (int)((size_t)(name - rest) + len), rest, number);
    }
}

size_t mc_divide_tracks(double millimetres)
{
    size_t count = 0U;
    for (const char *text = take(); text[0] != '\0'; text += line_length(text)) {
        const size_t len = line_length(text);
        Line line = {{0.0, 0.0}, {0.0, 0.0}};
        int used = 0;
        const bool track = (bool)(starts_with(text, "(segment ")
            && sscanf(text, "(segment (start %lf %lf) (end %lf %lf)%n", &line.x[0], &line.y[0],
                      &line.x[1], &line.y[1], &used) == 4 && used > 0);
        const double length = track ? hypot(line.x[1] - line.x[0], line.y[1] - line.y[0]) : 0.0;
        if (length <= 2.0 * millimetres) {
            mt_add("%.*s", (int)len, text);
            continue;
        }
        const double cuts[4] = {0.0, millimetres / length, 1.0 - millimetres / length, 1.0};
        for (int i = 0; i < 3; ++i) {
            write_part(&line, &cuts[i], text + used, i);
        }
        count += 2U;
    }
    return count;
}
