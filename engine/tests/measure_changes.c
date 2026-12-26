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

static bool is_at(double x, double y, CpBoardPoint at)
{
    return (bool)(hypot(x * 1e6 - (double)at.x, y * 1e6 - (double)at.y) < 100.0);
}

bool mc_drop_track(CpBoardPoint from, CpBoardPoint to)
{
    bool found = false;
    for (const char *text = take(); text[0] != '\0'; text += line_length(text)) {
        Line line = {{0.0, 0.0}, {0.0, 0.0}};
        const bool track = (bool)(starts_with(text, "(segment ")
            && sscanf(text, "(segment (start %lf %lf) (end %lf %lf)", &line.x[0], &line.y[0], &line.x[1],
                      &line.y[1]) == 4);
        if (track && is_at(line.x[0], line.y[0], from) && is_at(line.x[1], line.y[1], to)) {
            found = true;
        } else {
            mt_add("%.*s", (int)line_length(text), text);
        }
    }
    return found;
}

/* ---- Counterbores ------------------------------------------------------------------------------ */

static double hole[2];

/* The parts of a track outside of the circle, from 0 to 1 along it. Return the number of them. */
static int parts_outside(const Line *line, double radius, double parts[2][2])
{
    const double x = line->x[1] - line->x[0];
    const double y = line->y[1] - line->y[0];
    const double length = hypot(x, y);
    const double along = ((hole[0] - line->x[0]) * x + (hole[1] - line->y[0]) * y) / length;
    const double beside = ((hole[0] - line->x[0]) * y - (hole[1] - line->y[0]) * x) / length;
    const double half = fabs(beside) < radius ? sqrt(radius * radius - beside * beside) : -1.0;
    const double ends[2] = {(along - half) / length, (along + half) / length};
    int count = 0;
    if (half < 0.0 || ends[0] >= 1.0 || ends[1] <= 0.0) {
        parts[0][0] = 0.0;
        parts[0][1] = 1.0;
        return 1;
    }
    if (ends[0] > 0.0) {
        parts[count][0] = 0.0;
        parts[count][1] = ends[0];
        count++;
    }
    if (ends[1] < 1.0) {
        parts[count][0] = ends[1];
        parts[count][1] = 1.0;
        count++;
    }
    return count;
}

static void write_line(const char *text, size_t len, const char *layer, double radius)
{
    Line line = {{0.0, 0.0}, {0.0, 0.0}};
    double width = 0.0;
    int used = 0;
    const char *place = strstr(text, layer);
    const bool track = (bool)(starts_with(text, "(segment ") && place != NULL && place < text + len
        && sscanf(text, "(segment (start %lf %lf) (end %lf %lf)%n (width %lf)", &line.x[0], &line.y[0],
                  &line.x[1], &line.y[1], &used, &width) == 5 && used > 0);
    if (!track) {
        mt_add("%.*s", (int)len, text);
        return;
    }
    double parts[2][2];
    const int count = parts_outside(&line, radius + width / 2.0, parts);
    for (int i = 0; i < count; ++i) {
        write_part(&line, parts[i], text + used, i);
    }
}

/* Find the line of the via, and read its place. */
static const char *find_via(const char *from, const char *via)
{
    char name[32];
    (void)snprintf(name, sizeof name, "(uuid %s))", via);
    for (const char *line = from; line[0] != '\0'; line += line_length(line)) {
        const char *at = strstr(line, name);
        if (at != NULL && at < line + line_length(line) && starts_with(line, "(via ")
            && sscanf(line, "(via (at %lf %lf)", &hole[0], &hole[1]) == 2) {
            return line;
        }
    }
    return NULL;
}

bool mc_bored_via(const char *via, bool bottom, int32_t radius)
{
    static const char *const all = "(layers \"F.Cu\" \"B.Cu\")";
    const char *from = take();
    const char *found = find_via(from, via);
    for (const char *line = from; line[0] != '\0'; line += line_length(line)) {
        const size_t len = line_length(line);
        const char *layers = line == found ? strstr(line, all) : NULL;
        if (layers == NULL) {
            write_line(line, len, bottom ? "\"B.Cu\"" : "\"F.Cu\"", (double)radius / 1e3);
            continue;
        }
        const char *rest = layers + strlen(all);
        const char *known = bottom ? "(layers \"F.Cu\" \"In2.Cu\")" : "(layers \"In1.Cu\" \"B.Cu\")";
        mt_add("%.*s%s", (int)(layers - line), line, radius > 0 ? known : all);
        if (radius == 0) {
            mt_add(" (%s_post_machining counterbore (size 1) (depth 0.2))", bottom ? "back" : "front");
        }
        mt_add("%.*s", (int)((size_t)(line - rest) + len), rest);
    }
    return (bool)(found != NULL);
}
