#include "view_cli.h"
#include "board.h"
#include "board_index.h"
#include "board_number.h"
#include "platform/platform.h"
#include "text.h"
#include "view_board.h"
#include "view_facts.h"
#include "view_report.h"

typedef struct {
    const char *path;
    const char *output;
    const char *part;
    const char *net;
    const char *area;
    const char *note;
    const char *layers;
    const char *side;
    const char *size;
    const char *line;
    const char *objects[CP_VIEW_MAX_OBJECTS];
    size_t object_count;
    const char *problem;
} ViewArgs;

static const char usage[] =
    "Usage: copperline inspect view <board.kicad_pcb> [--output NEW.png] [--part REF | --net NAME"
    " | --area X,Y,WIDTH,HEIGHT | --object UUID ...] [--note TEXT] [--layers LIST]"
    " [--side top|bottom] [--size PIXELS] [--line NUMBER]";

static size_t text_length(const char *text, size_t cap)
{
    size_t len = 0U;
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

bool cp_view_cli_accepts(int argc, char **argv)
{
    return (bool)(argc >= 4 && cp_text_is(argv[1], "inspect") && cp_text_is(argv[2], "view")
                  && argv[3][0] != '-');
}

static bool value_valid(const char *value)
{
    size_t len = text_length(value, (size_t)CP_PATH_CAP);
    return (bool)(len > 0U && len < (size_t)CP_PATH_CAP && cp_utf8_valid(value, len));
}

/* The place for the value of an option, or NULL for an unknown option. */
static const char **option_slot(ViewArgs *args, const char *arg)
{
    const char *const names[9] = {"--output", "--part", "--net", "--area", "--note",
                                  "--layers", "--side", "--size", "--line"};
    const char **const slots[9] = {&args->output, &args->part, &args->net, &args->area,
                                   &args->note, &args->layers, &args->side, &args->size,
                                   &args->line};
    for (size_t i = 0U; i < 9U; ++i) {
        if (cp_text_is(arg, names[i])) {
            return slots[i];
        }
    }
    if (cp_text_is(arg, "--object") && args->object_count < (size_t)CP_VIEW_MAX_OBJECTS) {
        args->object_count++;
        return &args->objects[args->object_count - 1U];
    }
    return NULL;
}

/* A value can start with "-", because a net name or a position can. */
static void parse_args(int argc, char **argv, ViewArgs *args)
{
    args->path = argv[3];
    if (!value_valid(argv[3])) {
        args->path = "";
        args->problem = "The path of the board is not valid.";
        return;
    }
    for (int i = 4; i < argc; i += 2) {
        const char **slot = option_slot(args, argv[i]);
        if (slot == NULL) {
            args->problem = "An option is unknown, or more than 16 objects are selected.";
            return;
        }
        if (i + 1 >= argc || *slot != NULL
            || (slot != &args->output && !value_valid(argv[i + 1]))) {
            args->problem = "An option value is missing, repeated or not valid.";
            return;
        }
        *slot = argv[i + 1];
    }
    int subjects = (args->part != NULL ? 1 : 0) + (args->net != NULL ? 1 : 0)
        + (args->area != NULL ? 1 : 0) + (args->object_count > 0U ? 1 : 0);
    if (subjects > 1) {
        args->problem = "Select a part, a net, an area or objects, not more than one of them.";
    } else if (args->note != NULL && args->object_count == 0U) {
        args->problem = "Use --note together with --object.";
    }
}

/* Read a whole number from 1 to 99999999. */
static bool parse_number(const char *text, size_t *value)
{
    size_t result = 0U;
    size_t len = text_length(text, 9U);
    for (size_t i = 0U; i < len; ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        result = (result * 10U) + (size_t)(text[i] - '0');
    }
    *value = result;
    return (bool)(len > 0U && len < 9U && result > 0U);
}

/* A decimal number that cp_board_length_nm can read. */
static bool number_text(const char *text, size_t len)
{
    size_t digits = 0U;
    size_t points = 0U;
    for (size_t i = 0U; i < len; ++i) {
        bool digit = (bool)(text[i] >= '0' && text[i] <= '9');
        if (!digit && text[i] != '.' && (text[i] != '-' || i != 0U)) {
            return false;
        }
        digits += digit ? 1U : 0U;
        points += text[i] == '.' ? 1U : 0U;
    }
    return (bool)(digits > 0U && points < 2U);
}

/* Read the left and top position, the width and the height in millimetres. A
 * length outside the range of a board is not valid. */
static bool parse_area(const char *text, CpViewArea *area)
{
    int32_t values[4] = {0, 0, 0, 0};
    size_t start = 0U;
    size_t len = text_length(text, (size_t)CP_NAME_CAP);
    size_t count = 0U;
    if (len >= (size_t)CP_NAME_CAP) {
        return false;
    }
    for (size_t i = 0U; i <= len; ++i) {
        if (i < len && text[i] != ',') {
            continue;
        }
        if (count >= 4U || !number_text(text + start, i - start)
            || !cp_board_length_nm(text + start, i - start, &values[count])
            || values[count] == CP_BOARD_MAX_NM || values[count] == -CP_BOARD_MAX_NM) {
            return false;
        }
        count++;
        start = i + 1U;
    }
    area->left = values[0];
    area->top = values[1];
    area->right = (int64_t)values[0] + values[2];
    area->bottom = (int64_t)values[1] + values[3];
    return (bool)(count == 4U && values[2] > 0 && values[3] > 0);
}

static bool fail_value(CpError *error, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "usage", message, usage);
    return false;
}

static bool fail_destination(CpError *error)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_destination",
        "The picture file cannot be created.",
        "Name a new .png file in an existing directory that you can write to. Use only ASCII letters.");
    return false;
}

static bool make_request(const ViewArgs *args, CpViewRequest *request, size_t *line,
                         CpError *error)
{
    size_t size = (size_t)CP_VIEW_DEFAULT_SIZE;
    if (args->problem != NULL) {
        return fail_value(error, args->problem);
    }
    /* Windows gives other letters in the code page of the system. */
    if (args->output != NULL && !cp_printable(args->output)) {
        return fail_destination(error);
    }
    if (args->size != NULL && (!parse_number(args->size, &size)
        || size < (size_t)CP_VIEW_MIN_SIZE || size > (size_t)CP_VIEW_MAX_SIZE)) {
        return fail_value(error, "The size must be a whole number from 400 to 1280.");
    }
    if (args->line != NULL && !parse_number(args->line, line)) {
        return fail_value(error, "The line must be a whole number from 1.");
    }
    if (args->area != NULL && !parse_area(args->area, &request->area)) {
        return fail_value(error, "The area must have four numbers in millimetres: left, top, width and height, each less than 2147 mm.");
    }
    if (args->side != NULL && !cp_text_is(args->side, "top") && !cp_text_is(args->side, "bottom")) {
        return fail_value(error, "The side must be top or bottom.");
    }
    if (args->note != NULL && text_length(args->note, (size_t)CP_NAME_CAP) >= (size_t)CP_NAME_CAP) {
        return fail_value(error, "The note must have less than 128 bytes.");
    }
    if (args->side != NULL) {
        request->side = cp_text_is(args->side, "top") ? CP_VIEW_SIDE_TOP : CP_VIEW_SIDE_BOTTOM;
    }
    request->crop = args->part != NULL ? CP_VIEW_PART : args->net != NULL ? CP_VIEW_NET
        : args->area != NULL ? CP_VIEW_AREA
        : args->object_count > 0U ? CP_VIEW_OBJECTS : CP_VIEW_BOARD;
    request->name = args->part != NULL ? args->part : args->net;
    for (size_t i = 0U; i < args->object_count; ++i) {
        request->objects[i] = args->objects[i];
    }
    request->object_count = args->object_count;
    request->note = args->note;
    request->layers = args->layers;
    request->size = (int32_t)size;
    return true;
}

/* Write a new file and check its size. Remove it again after an error, because
 * a part of a picture has no use. */
static bool write_picture(const char *path, const CpView *view, CpError *error)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    unsigned long long size = 0U;
    CpEntryKind kind = cp_platform_entry_kind(path);
    if (kind == CP_ENTRY_ERROR) {
        return fail_destination(error);
    }
    if (kind != CP_ENTRY_NONE) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "destination_exists",
            "The picture file already exists. Copperline never overwrites it.",
            "Name a new .png file in an existing directory.");
        return false;
    }
    if (cp_platform_file_create(&file, NULL, path) != CP_FILE_OK) {
        return fail_destination(error);
    }
    /* The bytes of a PNG file are not text, but the writer only copies them. */
    CpFileResult wrote = cp_platform_file_write(&file, (const char *)view->file, view->file_size);
    bool closed = cp_platform_file_close(&file);
    if (wrote == CP_FILE_OK && closed && cp_platform_file_size(path, &size)
        && size == (unsigned long long)view->file_size) {
        return true;
    }
    bool removed = cp_platform_unlink(path);
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "write_failed",
        removed ? "The picture file cannot be written completely. It was removed."
            : "The picture file cannot be written completely, and it cannot be removed.",
        "Check the free space of the destination, then retry.");
    return false;
}

/* Draw the picture, write the text and then the file. The file is the last
 * step, so there is no file after an error. */
static bool make_view(const ViewArgs *args, const CpViewRequest *request,
                      const CpBoardIndex *index, CpViewResult *result)
{
    static CpView view;
    static CpViewFacts facts;
    if (!cp_view_render(&view, index, request, &result->error)) {
        return false;
    }
    if (!cp_view_facts_write(&facts, &view, index, result->first_line, &result->error)) {
        return false;
    }
    if (result->first_line > facts.total) {
        return fail_value(&result->error, "The text has fewer lines than the value of --line.");
    }
    if (args->output != NULL) {
        if (!cp_view_encode(&view, &result->error)
            || !write_picture(args->output, &view, &result->error)) {
            return false;
        }
        result->output = args->output;
    }
    result->view = &view;
    result->facts = &facts;
    return true;
}

static void run_view(const ViewArgs *args, const CpViewRequest *request,
                     CpViewResult *result)
{
    static CpBoardIndex index;
    static CpBoardInfo info;
    CpBoardWorkspace board;
    cp_board_info_init(&info);
    if (!cp_board_workspace_open_indexed(&board, args->path, 0U, &result->error)) {
        return;
    }
    result->hash = board.hash;
    result->opened = true;
    if (cp_board_read(board.data, board.len, NULL, &info, &result->error)
        && cp_board_index_build(&index, &board, &result->error)) {
        (void)make_view(args, request, &index, result);
    }
    result->line = info.line;
    result->column = info.column;
    cp_board_workspace_release(&board);
}

int cp_view_cli_run(int argc, char **argv, FILE *out)
{
    static const CpViewResult nothing = {0};
    static const ViewArgs no_args = {0};
    static const CpViewRequest no_request = {0};
    /* Too large for the stack. */
    static CpViewResult result;
    ViewArgs args = no_args;
    CpViewRequest request = no_request;
    result = nothing;
    result.first_line = 1U;
    parse_args(argc, argv, &args);
    result.path = args.path;
    if (make_request(&args, &request, &result.first_line, &result.error)) {
        run_view(&args, &request, &result);
    }
    return cp_view_report(&result, out) ? (int)result.error.status : (int)CP_STATUS_INTERNAL;
}
