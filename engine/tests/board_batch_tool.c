/* Apply a list of edits to a board for the tests with a real KiCad.
 * Usage: copperline-board-batch <board> <edits> <output> [<project> <output>]
 *        copperline-board-batch compare <board> <board>
 *        copperline-board-batch save <project directory> <name> <edits> kicad|stub
 *        copperline-board-batch difference <project directory>
 *
 * Each line of the edits is one edit with values between spaces, in millimetres
 * and degrees. "-" means an empty value. A text is the rest of its line.
 *
 * compare prints each object that only one of the boards has. The order of the
 * objects on the board and in a footprint has no meaning, because KiCad sorts
 * them. KiCad draws the outlines of the letters again, and they can differ by a
 * few nanometres. A text without outlines gets them from KiCad, and is equal.
 *
 * save makes the preview that "copperline eval --apply" applies, and prints its
 * digest. With "stub" it needs no KiCad. difference prints what changed on the
 * board since the preview. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board_batch.h"
#include "../src/board_batch_save.h"
#include "../src/text.h"

enum {
    LINE_CAP = 4096,
    MAX_LINES = 512,
    MAX_WORDS = 64,
    FILE_CAP = 1048576,
    MEMORY_CAP = 16777216,
    MAX_OBJECTS = 65536,
    EDIT_BYTES = 8388608,
    OUTLINE_NM = 5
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
static CpContext context;
static CpToolchain toolchain;
static CpBoardSave save;
static CpBoardSaveCheck check;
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
    /* A zone can have the layers from:to. */
    char *last = spec->type == CP_NAME_ZONE && spec->layer != NULL ? strchr(word[2], ':') : NULL;
    if (last != NULL) {
        *last = '\0';
        spec->last_layer = last + 1;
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
        /* An editor on Windows can write CR LF. */
        size_t len = strlen(text);
        if (len > 0U && text[len - 1U] == '\r') {
            text[len - 1U] = '\0';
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

typedef struct {
    uint64_t hash;
    CpObjectText text;
} Hashed;

typedef struct {
    Hashed items[MAX_OBJECTS];
    size_t count;
} HashedBoard;

static HashedBoard boards[2];

static uint64_t mix(uint64_t value)
{
    value ^= value >> 31U;
    value *= UINT64_C(0x9e3779b97f4a7c15);
    return value ^ (value >> 29U);
}

/* KiCad sorts these children of a footprint by position and UUID. */
static bool in_any_order(CpObjectName name)
{
    switch (name) {
    case CP_NAME_FP_ARC:
    case CP_NAME_FP_CIRCLE:
    case CP_NAME_FP_CURVE:
    case CP_NAME_FP_LINE:
    case CP_NAME_FP_POLY:
    case CP_NAME_FP_RECT:
    case CP_NAME_FP_TEXT:
    case CP_NAME_FP_TEXT_BOX:
    case CP_NAME_TABLE:
    case CP_NAME_DIMENSION:
    case CP_NAME_IMAGE:
    case CP_NAME_BARCODE:
    case CP_NAME_POINT:
    case CP_NAME_PAD:
    case CP_NAME_ZONE:
    case CP_NAME_GROUP:
        return true;
    default:
        return false;
    }
}

/* The hash of one object. The graphics, pads, zones and groups of a footprint
 * count in any order, and all other lists in the order of the file. */
static uint64_t hash_object(CpObjectText object)
{
    CpObjectWalk walk;
    uint64_t sum = 0U;
    uint64_t hash = cp_board_hash_start();
    uint64_t ordered = 0U;
    cp_object_init(&walk, object);
    for (;;) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END) {
            return mix(sum + mix(hash) + mix(ordered));
        }
        if (event == CP_WALK_BAD) {
            return 0U;
        }
        if (event == CP_WALK_OPEN && walk.names[walk.depth] == CP_NAME_RENDER_CACHE) {
            (void)cp_object_skip(&walk);
            continue;
        }
        bool footprint = (bool)(walk.names[1] == CP_NAME_FOOTPRINT && walk.depth == 2U);
        if (event == CP_WALK_OPEN) {
            if (footprint) {
                sum += mix(hash);
                hash = cp_board_hash_start();
            }
            cp_hash_fnv1a_update(&hash, (const unsigned char *)"(", 1U);
            cp_hash_fnv1a_update(&hash, (const unsigned char *)object.data + walk.name.start,
                                 walk.name.len);
        } else if (event == CP_WALK_CLOSE) {
            cp_hash_fnv1a_update(&hash, (const unsigned char *)")", 1U);
            if (footprint) {
                if (in_any_order(walk.names[2])) {
                    sum += mix(hash);
                } else {
                    ordered = mix(ordered + hash);
                }
                hash = cp_board_hash_start();
            }
        } else {
            cp_hash_fnv1a_update(&hash, (const unsigned char *)" ", 1U);
            cp_hash_fnv1a_update(&hash, (const unsigned char *)object.data + walk.token.start,
                                 walk.token.len);
        }
    }
}

/* The smallest rectangle around the outlines, and the number of their points. */
typedef struct {
    CpBoardPoint least;
    CpBoardPoint most;
    size_t count;
} Outline;

static Outline read_outline(CpObjectText text)
{
    Outline outline = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}, 0U};
    CpBoardPoint point = {0, 0};
    CpObjectWalk walk;
    cp_object_init(&walk, text);
    for (CpWalkEvent event = cp_object_next(&walk); event != CP_WALK_END && event != CP_WALK_BAD;
         event = cp_object_next(&walk)) {
        CpObjectText token = {text.data + walk.token.start, walk.token.len};
        if (event != CP_WALK_VALUE || walk.names[walk.depth] != CP_NAME_XY) {
            continue;
        }
        (void)cp_object_length_parse(token, walk.index == 0U ? &point.x : &point.y);
        if (walk.index == 1U) {
            outline.least.x = point.x < outline.least.x ? point.x : outline.least.x;
            outline.least.y = point.y < outline.least.y ? point.y : outline.least.y;
            outline.most.x = point.x > outline.most.x ? point.x : outline.most.x;
            outline.most.y = point.y > outline.most.y ? point.y : outline.most.y;
            outline.count++;
        }
    }
    return outline;
}

static bool is_near(CpBoardPoint a, CpBoardPoint b)
{
    return llabs((long long)a.x - (long long)b.x) <= OUTLINE_NM
        && llabs((long long)a.y - (long long)b.y) <= OUTLINE_NM;
}

/* KiCad can start an outline at another point, and cut a letter with a hole at
 * another place. The size, the place and the number of points stay. */
static bool same_outlines(CpObjectText left, CpObjectText right)
{
    Outline a = read_outline(left);
    Outline b = read_outline(right);
    return a.count == b.count && is_near(a.least, b.least) && is_near(a.most, b.most);
}

/* Find the outlines of the text with this UUID: the two are in one list. */
static bool find_outlines(CpObjectText board, const char *uuid, CpObjectText *outlines)
{
    size_t starts[CP_BOARD_MAX_DEPTH + 1] = {0U};
    size_t text = 0U;
    size_t found = 0U;
    CpObjectWalk walk;
    cp_object_init(&walk, board);
    for (CpWalkEvent event = cp_object_next(&walk); event != CP_WALK_END && event != CP_WALK_BAD;
         event = cp_object_next(&walk)) {
        CpObjectText token = {board.data + walk.token.start, walk.token.len};
        CpObjectName name = walk.names[walk.depth];
        if (event == CP_WALK_OPEN) {
            starts[walk.depth] = walk.token.start;
        }
        if (event == CP_WALK_VALUE && name == CP_NAME_UUID && cp_object_uuid_is(token, uuid)) {
            text = starts[walk.depth - 1U];
        } else if (event == CP_WALK_OPEN && name == CP_NAME_RENDER_CACHE) {
            found = starts[walk.depth - 1U];
            (void)cp_object_skip(&walk);
            outlines->data = token.data;
            outlines->len = walk.token.start + 1U - (size_t)(token.data - board.data);
        }
        if (text > 0U && text == found) {
            return true;
        }
    }
    return false;
}

/* Compare the outlines that the first board has with those of the second one. The
 * UUID of a text is before its outlines. */
static size_t compare_outlines(CpObjectText first, CpObjectText second)
{
    char uuid[CP_OBJECT_UUID_CAP] = "";
    size_t different = 0U;
    size_t compared = 0U;
    CpObjectWalk walk;
    cp_object_init(&walk, first);
    for (CpWalkEvent event = cp_object_next(&walk); event != CP_WALK_END && event != CP_WALK_BAD;
         event = cp_object_next(&walk)) {
        CpObjectName name = walk.names[walk.depth];
        CpObjectText left = {first.data + walk.token.start, walk.token.len};
        CpObjectText right;
        if (event == CP_WALK_VALUE && name == CP_NAME_UUID && left.len == sizeof uuid + 1U) {
            (void)memcpy(uuid, left.data + 1, sizeof uuid - 1U);
        }
        if (event != CP_WALK_OPEN || name != CP_NAME_RENDER_CACHE) {
            continue;
        }
        (void)cp_object_skip(&walk);
        left.len = walk.token.start + 1U - (size_t)(left.data - first.data);
        compared++;
        if (!find_outlines(second, uuid, &right) || !same_outlines(left, right)) {
            printf("outlines of %s\n", uuid);
            different++;
        }
    }
    printf("outlines %lu\n", (unsigned long)compared);
    return different;
}

static int compare_hashes(const void *left, const void *right)
{
    uint64_t a = ((const Hashed *)left)->hash;
    uint64_t b = ((const Hashed *)right)->hash;
    return a < b ? -1 : (a > b ? 1 : 0);
}

static void hash_board(const CpBoardWorkspace *board, HashedBoard *hashed)
{
    CpObjectText text = {board->data, board->len};
    CpObjectWalk walk;
    cp_object_init(&walk, text);
    for (CpWalkEvent event = cp_object_next(&walk);
         event != CP_WALK_END && event != CP_WALK_BAD && hashed->count < (size_t)MAX_OBJECTS;
         event = cp_object_next(&walk)) {
        if (event == CP_WALK_OPEN && walk.depth == 2U) {
            CpObjectSpan span = {walk.token.start, 0U};
            (void)cp_object_skip(&walk);
            span.end = walk.token.start + 1U;
            hashed->items[hashed->count].text = cp_object_part(text, span);
            hashed->items[hashed->count].hash = hash_object(hashed->items[hashed->count].text);
            hashed->count++;
        }
    }
    qsort(hashed->items, hashed->count, sizeof hashed->items[0], compare_hashes);
}

static void print_object(char side, CpObjectText object)
{
    printf("%c %.*s\n", side, (int)object.len, object.data);
}

static int compare(const char *left_path, const char *right_path)
{
    const char *const paths[2] = {left_path, right_path};
    CpBoardWorkspace work[2];
    CpError error;
    size_t left = 0U;
    size_t right = 0U;
    size_t different = 0U;
    for (size_t i = 0U; i < 2U; ++i) {
        if (!cp_board_workspace_open(&work[i], paths[i], &error)
            || !cp_board_read(work[i].data, work[i].len, NULL, &info, &error)) {
            printf("cannot read %s: %s\n", paths[i], error.message);
            return 2;
        }
        hash_board(&work[i], &boards[i]);
    }
    while (left < boards[0].count || right < boards[1].count) {
        const Hashed *a = left < boards[0].count ? &boards[0].items[left] : NULL;
        const Hashed *b = right < boards[1].count ? &boards[1].items[right] : NULL;
        if (a != NULL && b != NULL && a->hash == b->hash) {
            left++;
            right++;
        } else if (b == NULL || (a != NULL && a->hash < b->hash)) {
            print_object('<', a->text);
            left++;
            different++;
        } else {
            print_object('>', b->text);
            right++;
            different++;
        }
    }
    CpObjectText first = {work[0].data, work[0].len};
    CpObjectText second = {work[1].data, work[1].len};
    different += compare_outlines(first, second);
    printf("objects %lu different %lu\n", (unsigned long)boards[0].count,
           (unsigned long)different);
    cp_board_workspace_release(&work[0]);
    cp_board_workspace_release(&work[1]);
    return different == 0U ? 0 : 1;
}

static int refused(const CpError *error)
{
    printf("refused %s: %s\n", error->reason, error->message);
    return 1;
}

/* The preview of a batch. The project file gives the limits. */
static int save_batch(char **argv)
{
    char path[2][CP_PATH_CAP];
    CpError error;
    CpBoardWorkspace board;
    CpBatchRequest request = {&board, 0U, &info, edits, 0U, {project, 0U}};
    CpBoardSaveRequest place = {argv[2], NULL, &toolchain, &board, &batch, NULL};
    cp_error_clear(&error);
    (void)snprintf(path[0], CP_PATH_CAP, "%s/%s.kicad_pcb", argv[2], argv[3]);
    (void)snprintf(path[1], CP_PATH_CAP, "%s/%s.kicad_pro", argv[2], argv[3]);
    toolchain.candidate_count = 1U;
    if (strcmp(argv[5], "kicad") == 0
        && !cp_toolchain_resolve(&toolchain, argv[2], &error)) {
        return refused(&error);
    }
    if (!cp_board_workspace_open_indexed(&board, path[0], EDIT_BYTES, &error)
        || !cp_board_read(board.data, board.len, NULL, &info, &error)) {
        return refused(&error);
    }
    request.base = board.hash;
    request.edit_count = read_script(argv[4]);
    request.project.len = read_file(path[1], project, sizeof project);
    cp_board_batch_init(&batch, memory, sizeof memory);
    if (!cp_board_batch_plan(&batch, &request, &error)
        || !cp_board_batch_apply(&batch, &board, &info, &error)
        || !cp_board_save_preview(&place, &context, &save, &error)) {
        cp_board_workspace_release(&board);
        return refused(&error);
    }
    cp_board_workspace_release(&board);
    printf("%s\n", save.digest);
    return 0;
}

static int print_difference(const char *directory)
{
    static const char *const actions[] = {"changed", "created", "deleted"};
    CpBoardDifference difference;
    CpError error;
    cp_error_clear(&error);
    if (!cp_board_save_difference(directory, NULL, &context, &check, &difference, &error)) {
        return refused(&error);
    }
    for (size_t i = 0U; i < difference.listed; ++i) {
        const CpDigestChange *change = &difference.items[i];
        printf("%s %s %s\n", actions[change->action], cp_object_name_text(change->type),
               change->uuid);
    }
    printf("layout %d\napplied %d\n", (int)difference.only_layout, (int)check.applied);
    return 0;
}

int main(int argc, char **argv)
{
    CpError error;
    CpBoardWorkspace board;
    CpBatchRequest request;
    if (argc == 4 && strcmp(argv[1], "compare") == 0) {
        return compare(argv[2], argv[3]);
    }
    if (argc == 6 && strcmp(argv[1], "save") == 0) {
        return save_batch(argv);
    }
    if (argc == 3 && strcmp(argv[1], "difference") == 0) {
        return print_difference(argv[2]);
    }
    if (argc != 4 && argc != 6) {
        fprintf(stderr, "usage: copperline-board-batch <board> <edits> <output> [<project> <output>]\n"
                "       copperline-board-batch compare <board> <board>\n");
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
