/* Apply a list of edits to a board for the tests with a real KiCad.
 * Usage: copperline-board-batch <board> <edits> <output> [<project> <output>]
 *
 * Each line of the edits is one edit with values between spaces, in millimetres
 * and degrees. "-" means an empty value. A text is the rest of its line. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board_batch.h"
#include "../src/text.h"

enum {
    LINE_CAP = 4096,
    MAX_LINES = 512,
    MAX_WORDS = 64,
    FILE_CAP = 1048576,
    MEMORY_CAP = 16777216,
    EDIT_BYTES = 8388608
};

typedef struct {
    const char *name;
    CpBoardEditKind kind;
} EditName;

typedef struct {
    const char *name;
    CpObjectName type;
} ObjectName;

static const EditName edit_names[] = {
    {"move", CP_EDIT_MOVE}, {"moveto", CP_EDIT_MOVE}, {"rotate", CP_EDIT_ROTATE},
    {"turnto", CP_EDIT_ROTATE}, {"flip", CP_EDIT_FLIP}, {"lock", CP_EDIT_LOCK},
    {"unlock", CP_EDIT_UNLOCK}, {"delete", CP_EDIT_DELETE}, {"text", CP_EDIT_SET_TEXT},
    {"hide", CP_EDIT_HIDE}, {"show", CP_EDIT_SHOW}, {"layer", CP_EDIT_SET_LAYER},
    {"net", CP_EDIT_SET_NET}, {"width", CP_EDIT_SET_WIDTH}, {"size", CP_EDIT_SET_VIA},
    {"points", CP_EDIT_SET_POINTS}, {"replace", CP_EDIT_REPLACE_FOOTPRINT},
    {"limit", CP_EDIT_SET_LIMIT}
};

/* A new object: name uuid layer net width x y ... For a via the width is the
 * diameter, and "via" has the hole after it. */
static const ObjectName object_names[] = {
    {"segment", CP_NAME_SEGMENT}, {"arc", CP_NAME_ARC}, {"via", CP_NAME_VIA},
    {"zone", CP_NAME_ZONE}, {"keepout", CP_NAME_ZONE}, {"line", CP_NAME_GR_LINE},
    {"rect", CP_NAME_GR_RECT}, {"circle", CP_NAME_GR_CIRCLE}, {"garc", CP_NAME_GR_ARC},
    {"poly", CP_NAME_GR_POLY}, {"label", CP_NAME_GR_TEXT}
};

static CpBoardBatch batch;
static CpBoardInfo info;
static char memory[MEMORY_CAP];
static char script[FILE_CAP];
static char project[FILE_CAP];
static char library[FILE_CAP];
static size_t library_len;
static CpBoardOp edits[MAX_LINES];
static CpObjectSpec specs[MAX_LINES];
static CpBoardPoint points[MAX_LINES][MAX_WORDS];
static char *words[MAX_LINES][MAX_WORDS];

static int32_t nm(const char *word)
{
    return (int32_t)lround(strtod(word, NULL) * 1e6);
}

static int64_t degrees(const char *word)
{
    return (int64_t)llround(strtod(word, NULL) * 1e10);
}

static size_t read_file(const char *path, char *data, size_t cap)
{
    FILE *file = fopen(path, "rb");
    size_t len = file == NULL ? 0U : fread(data, 1U, cap - 1U, file);
    data[len] = '\0';
    if (file == NULL || fclose(file) != 0 || len == cap - 1U) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    return len;
}

static void write_file(const char *path, const char *data, size_t len)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL || fwrite(data, 1U, len, file) != len || fclose(file) != 0) {
        fprintf(stderr, "cannot write %s\n", path);
        exit(2);
    }
}

static const char *value(const char *word)
{
    return strcmp(word, "-") == 0 ? "" : word;
}

static size_t read_points(size_t line, size_t first, size_t count)
{
    size_t found = 0U;
    for (size_t i = first; i + 1U < count; i += 2U) {
        points[line][found].x = nm(words[line][i]);
        points[line][found].y = nm(words[line][i + 1U]);
        found++;
    }
    return found;
}

static bool read_object(size_t line, size_t count)
{
    char **word = words[line];
    CpObjectSpec *spec = &specs[line];
    size_t first = 5U;
    size_t i = 0U;
    while (i < sizeof object_names / sizeof object_names[0]
           && strcmp(word[0], object_names[i].name) != 0) {
        i++;
    }
    if (i == sizeof object_names / sizeof object_names[0] || count < 7U) {
        return false;
    }
    spec->type = object_names[i].type;
    spec->uuid = strcmp(word[1], "-") == 0 ? NULL : word[1];
    spec->layer = strcmp(word[2], "-") == 0 ? NULL : word[2];
    spec->net = value(word[3]);
    spec->width = nm(word[4]);
    spec->clearance = 200000;
    spec->min_thickness = spec->width;
    spec->thermal_gap = 300000;
    spec->thermal_bridge = 400000;
    if (spec->type == CP_NAME_VIA) {
        spec->size = spec->width;
        spec->drill = nm(word[5]);
        first = 6U;
        spec->last_layer = count > 8U ? word[8] : NULL;
        count = 8U;
    } else if (spec->type == CP_NAME_GR_TEXT) {
        spec->size = nm(word[5]);
        spec->angle = degrees(word[6]);
        spec->text = word[9];
        first = 7U;
        count = 9U;
    } else if (strcmp(word[0], "keepout") == 0) {
        spec->keepout = 3U;
    }
    spec->filled = (bool)(spec->type == CP_NAME_GR_POLY);
    spec->points = points[line];
    spec->point_count = read_points(line, first, count);
    edits[line].kind = CP_EDIT_CREATE;
    edits[line].create = spec;
    return true;
}

static void read_values(size_t line, size_t count)
{
    char **word = words[line];
    CpBoardOp *edit = &edits[line];
    edit->absolute = (bool)(strcmp(word[0], "moveto") == 0 || strcmp(word[0], "turnto") == 0);
    switch (edit->kind) {
    case CP_EDIT_MOVE:
        (void)read_points(line, 2U, count);
        edit->point = points[line][0];
        break;
    case CP_EDIT_ROTATE:
        edit->angle = degrees(word[2]);
        edit->has_center = (bool)(read_points(line, 3U, count) > 0U);
        edit->center = points[line][0];
        break;
    case CP_EDIT_FLIP:
        edit->has_center = (bool)(read_points(line, 2U, count) > 0U);
        edit->center = points[line][0];
        break;
    case CP_EDIT_SET_POINTS:
        edit->points = points[line];
        edit->point_count = read_points(line, 2U, count);
        break;
    case CP_EDIT_SET_WIDTH:
    case CP_EDIT_SET_VIA:
        edit->width = nm(word[2]);
        edit->drill = count > 3U ? nm(word[3]) : 0;
        break;
    case CP_EDIT_REPLACE_FOOTPRINT:
        edit->text = word[3];
        edit->library.data = library + library_len;
        edit->library.len = read_file(word[2], library + library_len,
                                      sizeof library - library_len);
        library_len += edit->library.len + 1U;
        break;
    case CP_EDIT_SET_LIMIT:
        edit->limit = CP_LIMIT_MASK_CLEARANCE;
        while (edit->limit < CP_LIMIT_COUNT
               && strcmp(word[1], cp_board_limit_name(edit->limit)) != 0) {
            edit->limit = (CpBoardLimit)((int)edit->limit + 1);
        }
        edit->width = nm(word[2]);
        break;
    default:
        edit->text = count > 2U ? value(word[2]) : "";
        break;
    }
}

/* Split a line at its spaces. The rest of a line with a text stays together. */
static size_t split(size_t line, char *text)
{
    size_t count = 0U;
    size_t limit = strncmp(text, "text ", 5U) == 0 ? 3U : MAX_WORDS;
    limit = strncmp(text, "label ", 6U) == 0 ? 10U : limit;
    while (*text != '\0' && count < limit) {
        words[line][count] = text;
        count++;
        if (count < limit) {
            while (*text != '\0' && *text != ' ') {
                text++;
            }
            if (*text == ' ') {
                *text = '\0';
                text++;
            }
        } else {
            break;
        }
    }
    return count;
}

static bool read_line(size_t line, char *text)
{
    size_t count = split(line, text);
    size_t i = 0U;
    if (count < 2U) {
        return false;
    }
    while (i < sizeof edit_names / sizeof edit_names[0]
           && strcmp(words[line][0], edit_names[i].name) != 0) {
        i++;
    }
    if (i == sizeof edit_names / sizeof edit_names[0]) {
        return read_object(line, count);
    }
    edits[line].kind = edit_names[i].kind;
    edits[line].uuid = words[line][1];
    read_values(line, count);
    return true;
}

static size_t read_script(const char *path)
{
    size_t count = 0U;
    char *text = script;
    (void)read_file(path, script, sizeof script);
    while (*text != '\0' && count < (size_t)MAX_LINES) {
        char *end = strchr(text, '\n');
        if (end != NULL) {
            *end = '\0';
        }
        if (*text != '\0' && *text != '#') {
            if (!read_line(count, text)) {
                fprintf(stderr, "cannot read the edit: %s\n", text);
                exit(2);
            }
            count++;
        }
        text = end == NULL ? text + strlen(text) : end + 1;
    }
    return count;
}

int main(int argc, char **argv)
{
    CpError error;
    CpBoardWorkspace board;
    CpBatchRequest request;
    if (argc != 4 && argc != 6) {
        fprintf(stderr, "usage: copperline-board-batch <board> <edits> <output> [<project> <output>]\n");
        return 2;
    }
    cp_error_clear(&error);
    if (!cp_board_workspace_open_indexed(&board, argv[1], EDIT_BYTES, &error)
        || !cp_board_read(board.data, board.len, NULL, &info, &error)) {
        printf("refused %s: %s\n", error.reason, error.message);
        return 1;
    }
    request.board = &board;
    request.base = board.hash;
    request.info = &info;
    request.edits = edits;
    request.edit_count = read_script(argv[2]);
    request.project.data = argc == 6 ? project : NULL;
    request.project.len = argc == 6 ? read_file(argv[4], project, sizeof project) : 0U;
    cp_board_batch_init(&batch, memory, sizeof memory);
    if (!cp_board_batch_plan(&batch, &request, &error)) {
        printf("refused edit %ld: %s: %s %s\n", (long)batch.failed_edit, error.reason,
               error.message, batch.conflict);
        cp_board_workspace_release(&board);
        return 1;
    }
    for (size_t i = 0U; i < batch.count; ++i) {
        printf("change %d %s %lu %lu %lu\n", (int)batch.patches[i].action,
               batch.patches[i].uuid, (unsigned long)batch.changes[i].start,
               (unsigned long)batch.changes[i].old_len,
               (unsigned long)batch.changes[i].new_len);
    }
    if (!cp_board_batch_apply(&batch, &board, &info, &error)) {
        printf("refused %s: %s\n", error.reason, error.message);
        cp_board_workspace_release(&board);
        return 1;
    }
    printf("refill %d\n", (int)batch.refill_needed);
    write_file(argv[3], board.data, board.len);
    if (argc == 6) {
        write_file(argv[5], batch.project_len == 0U ? project : memory + batch.project_start,
                   batch.project_len == 0U ? request.project.len : batch.project_len);
    }
    cp_board_workspace_release(&board);
    return 0;
}
