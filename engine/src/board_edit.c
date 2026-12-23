#include "board_edit.h"
#include "board_lex.h"
#include "text.h"

enum {
    TRACK_DEPTH = 2,
    FIELD_DEPTH = 2,
    FOUND_START = 1,
    FOUND_END = 2,
    FOUND_WIDTH = 4,
    FOUND_ALL = 7
};

static bool fail_input(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Name one track segment or arc of the board by its UUID.");
    return false;
}

static bool refuse(CpError *error, const char *message)
{
    cp_error_set(error, CP_STATUS_SCOPE, "unsupported_scope", "edit_refused", message,
        "Nothing was written. Use an edit that stays inside one object of the supported board format.");
    return false;
}

static bool name_is(const char *text, const CpBoardToken *token, const char *name)
{
    size_t i = 0U;
    while (i < token->len && name[i] != '\0' && text[token->start + i] == name[i]) {
        i++;
    }
    return (bool)(i == token->len && name[i] == '\0');
}

/* Read count lengths after a field name. */
static bool read_lengths(CpBoardLexer *lexer, int32_t *values, size_t count,
                         CpBoardToken *last)
{
    for (size_t i = 0U; i < count; ++i) {
        cp_board_lex_next(lexer, last);
        if (last->kind != CP_BOARD_NUMBER
            || !cp_board_length_nm(lexer->text + last->start, last->len, &values[i])) {
            return false;
        }
    }
    return true;
}

/* Read one field of the track. Return its flag, or 0 for another field. */
static unsigned read_field(CpBoardLexer *lexer, const CpBoardToken *name,
                           CpBoardTrack *track, bool *valid)
{
    int32_t values[2] = {0, 0};
    CpBoardToken last;
    if (name_is(lexer->text, name, "width")) {
        *valid = read_lengths(lexer, values, 1U, &last);
        track->width = values[0];
        track->width_start = last.start;
        track->width_end = last.start + last.len;
        return FOUND_WIDTH;
    }
    if (name_is(lexer->text, name, "start")) {
        *valid = read_lengths(lexer, values, 2U, &last);
        track->start_x = values[0];
        track->start_y = values[1];
        return FOUND_START;
    }
    if (name_is(lexer->text, name, "end")) {
        *valid = read_lengths(lexer, values, 2U, &last);
        track->end_x = values[0];
        track->end_y = values[1];
        return FOUND_END;
    }
    return 0U;
}

static bool read_fields(const char *text, const CpBoardObject *object,
                        CpBoardTrack *track)
{
    CpBoardLexer lexer;
    CpBoardToken token;
    size_t depth = 0U;
    unsigned found = 0U;
    bool valid = true;
    size_t len = object->end - object->start;
    cp_board_lex_init(&lexer, text + object->start, len);
    for (size_t step = 0U; step < len && valid; ++step) {
        cp_board_lex_next(&lexer, &token);
        if (token.kind == CP_BOARD_END || token.kind == CP_BOARD_BAD) {
            break;
        }
        if (token.kind == CP_BOARD_CLOSE) {
            depth--;
        } else if (token.kind == CP_BOARD_OPEN) {
            depth++;
            cp_board_lex_next(&lexer, &token);
            unsigned field = depth == (size_t)FIELD_DEPTH
                ? read_field(&lexer, &token, track, &valid) : 0U;
            valid = (bool)(valid && (found & field) == 0U);
            found |= field;
        }
    }
    track->width_start += object->start;
    track->width_end += object->start;
    return (bool)(valid && depth == 0U && found == (unsigned)FOUND_ALL);
}

bool cp_board_track_read(const char *text, const CpBoardInfo *info,
                         CpBoardTrack *track, CpError *error)
{
    static const CpBoardTrack empty = {0};
    const CpBoardObject *object = &info->object;
    *track = empty;
    if (object->matches == 0U) {
        return fail_input(error, "object_not_found",
            "No object on the board has this UUID.");
    }
    if (object->matches > 1U) {
        return fail_input(error, "object_ambiguous",
            "More than one object on the board has this UUID.");
    }
    if (object->depth != (size_t)TRACK_DEPTH
        || (!cp_text_is(object->type, "segment") && !cp_text_is(object->type, "arc"))) {
        return fail_input(error, "object_not_a_track",
            "The object with this UUID is not a track segment or arc.");
    }
    if (!read_fields(text, object, track)) {
        return fail_input(error, "object_incomplete",
            "The track does not have exactly one start, one end and one width.");
    }
    return true;
}

bool cp_board_width_parse(const char *text, int32_t *nm, CpError *error)
{
    char canonical[CP_BOARD_LENGTH_CAP];
    size_t len = 0U;
    bool plain = true;
    while (len < (size_t)CP_BOARD_LENGTH_CAP && text[len] != '\0') {
        plain = (bool)(plain && ((text[len] >= '0' && text[len] <= '9')
                                 || text[len] == '.'));
        len++;
    }
    if (!plain || len == 0U || !cp_board_length_nm(text, len, nm)
        || !cp_board_length_format(canonical, *nm) || !cp_text_is(text, canonical)) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_width",
            "The track width is not a positive number of millimetres in the form that KiCad writes.",
            "Use whole nanometres and no unnecessary zeros, for example 0.25. The largest width is 2147.483637.");
        return false;
    }
    return true;
}

static size_t text_length(const char *text)
{
    size_t len = 0U;
    while (len <= (size_t)CP_BOARD_EDIT_SLACK && text[len] != '\0') {
        len++;
    }
    return len;
}

static void replace_bytes(CpBoardWorkspace *workspace, const CpBoardEdit *edit,
                          size_t added)
{
    char *data = workspace->data;
    size_t removed = edit->end - edit->start;
    size_t tail = workspace->len - edit->end;
    if (added > removed) {
        for (size_t i = tail; i > 0U; --i) {
            data[edit->start + added + i - 1U] = data[edit->end + i - 1U];
        }
    } else {
        for (size_t i = 0U; i < tail; ++i) {
            data[edit->start + added + i] = data[edit->end + i];
        }
    }
    for (size_t i = 0U; i < added; ++i) {
        data[edit->start + i] = edit->text[i];
    }
    workspace->len = workspace->len - removed + added;
}

static bool same_counts(const CpBoardInfo *before, const CpBoardInfo *after)
{
    for (size_t i = 0U; i < (size_t)CP_BOARD_MAX_COUNTS; ++i) {
        if (before->counts[i] != after->counts[i]) {
            return false;
        }
    }
    return true;
}

bool cp_board_edit_apply(CpBoardWorkspace *workspace, const CpBoardEdit *edit,
                         const CpBoardQuery *query, const CpBoardInfo *before,
                         CpBoardInfo *after, CpError *error)
{
    const CpBoardObject *old = &before->object;
    size_t added = text_length(edit->text);
    if (old->matches != 1U || edit->start <= old->start || edit->end >= old->end
        || edit->start > edit->end || old->end > workspace->len
        || added > (size_t)CP_BOARD_EDIT_SLACK
        || workspace->capacity - workspace->len < added) {
        return refuse(error, "The edit is not inside one object.");
    }
    size_t end = old->end - (edit->end - edit->start) + added;
    replace_bytes(workspace, edit, added);
    if (!cp_board_read(workspace->data, workspace->len, query, after, error)) {
        return refuse(error,
            "The edited board is not valid in the supported board format.");
    }
    if (after->object.matches != 1U || after->object.start != old->start
        || after->object.end != end || !same_counts(before, after)) {
        return refuse(error, "The edit changes more than one object.");
    }
    return true;
}
