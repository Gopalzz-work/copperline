#include "eval.h"
#include "preview_files.h"
#include "roundtrip.h"
#include "sexpr_walk.h"
#include "text.h"

/* A direct edit of one part. The value goes through the lossless edit of the
 * round trip. The fitted state uses the same rules to find the part. */

static bool copy_edited(CpEval *e, const char *destination, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpEvalRequest *r = e->request;
    const CpRoundtripRequest request = {
        e->revisions[CP_REV_CURRENT].directory, destination, r->sheet,
        r->reference, value, true, CP_RT_MODE_ROUND_TRIP, false, false,
        NULL};
    cp_context_init(e->context);
    if (!cp_roundtrip_run(e->context, &request, &e->check->copy)) {
        e->error = e->context->error;
        if (cp_text_is(e->error.reason, "invalid_target")) {
            (void)cp_copy(e->error.recovery, sizeof e->error.recovery,
                "Find the sheet file and the reference with 'copperline inspect'. A sheet that is used more than once has a different reference in each place.");
        }
        return cp_eval_refuse(e, CP_STATUS_INTERNAL, "copy_failed",
            "The edited copy of the project cannot be made.",
            "Examine the project with 'copperline inspect'.");
    }
    return cp_copy(e->edited, sizeof e->edited, e->check->copy.edit_sheet);
}

/* Fitted state */

typedef struct {
    size_t start;
    size_t end;
    /* The statement (dnp ...), or an empty range at the place for it. */
    size_t from;
    size_t to;
    bool present;
} Fitted;

/* Find (dnp ...) in the symbol that starts at the open bracket. */
static CpKlibStatus read_symbol(CpSexprReader *r, size_t open, Fitted *f)
{
    char word[CP_WALK_WORD_CAP];
    CpKlibStatus status = CP_KLIB_OK;
    f->start = open;
    f->present = false;
    for (size_t i = 0U; i < (size_t)CP_MAX_SHEET_TOKENS; ++i) {
        const size_t before = r->pos;
        const unsigned depth = r->depth;
        status = cp_walk_child(r, word);
        if (status != CP_KLIB_OK) {
            break;
        }
        const bool found = cp_text_is(word, "dnp");
        status = cp_walk_skip(r, depth + 1U);
        if (status != CP_KLIB_OK) {
            return status;
        }
        if (found) {
            f->from = before;
            f->to = r->pos;
            f->present = true;
        }
    }
    f->end = r->pos;
    return status == CP_KLIB_END ? CP_KLIB_OK : CP_KLIB_MALFORMED;
}

/* The symbol that has this byte. */
static bool find_symbol(const char *text, size_t length, size_t at, // NOLINT(bugprone-easily-swappable-parameters)
                        Fitted *f)
{
    CpSexprReader r;
    char word[CP_WALK_WORD_CAP];
    if (cp_walk_open(&r, text, length, "kicad_sch") != CP_KLIB_OK) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_MAX_SHEET_TOKENS; ++i) {
        const size_t open = r.pos;
        const unsigned depth = r.depth;
        if (cp_walk_child(&r, word) != CP_KLIB_OK) {
            return false;
        }
        const bool symbol = cp_text_is(word, "symbol");
        const CpKlibStatus status = symbol ? read_symbol(&r, open, f)
                                           : cp_walk_skip(&r, depth + 1U);
        if (status != CP_KLIB_OK) {
            return false;
        }
        if (symbol && at > f->start && at < f->end) {
            return true;
        }
    }
    return false;
}

static size_t first_difference(const char *left, const char *right,
                               size_t length)
{
    size_t at = 0U;
    while (at < length && left[at] == right[at]) {
        at++;
    }
    return at;
}

/* Write the statement of the state. The file keeps all its other bytes. */
static size_t splice(const char *text, size_t length, const Fitted *f,
                     bool fitted, char *out)
{
    const char *statement = fitted ? "(dnp no)" : "(dnp yes)";
    size_t from = f->from;
    size_t used = 0U;
    if (f->present) {
        /* The range starts with the white space before the statement. */
        while (from < f->to && text[from] != '(') {
            from++;
        }
    } else {
        from = f->end - 1U;
    }
    for (size_t i = 0U; i < from; ++i, ++used) {
        out[used] = text[i];
    }
    for (size_t i = 0U; statement[i] != '\0'; ++i, ++used) {
        out[used] = statement[i];
    }
    for (size_t i = f->present ? f->to : from; i < length; ++i, ++used) {
        out[used] = text[i];
    }
    return used;
}

static bool set_fitted(CpEval *e, const char *probe)
{
    const char *file = e->edited;
    char *text = e->texts[CP_REV_CURRENT];
    char *other = e->texts[CP_REV_PROPOSED];
    char *out = e->texts[CP_REV_MERGED];
    CpEvalRevision *revision = &e->revisions[CP_REV_PROPOSED];
    Fitted found = {0U, 0U, 0U, 0U, false};
    size_t length = 0U;
    size_t changed = 0U;
    if (!cp_copy(revision->directory, sizeof revision->directory, probe)
        || !cp_project_files_read(probe, &revision->files, &e->error)
        || !cp_eval_read(e, CP_REV_CURRENT, file, text, &length)
        || !cp_eval_read(e, CP_REV_PROPOSED, file, other, &changed)) {
        return false;
    }
    const size_t least = length < changed ? length : changed;
    if (length + 16U > (size_t)CP_MAX_SHEET_BYTES
        || !find_symbol(text, length, first_difference(text, other, least),
                        &found)) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "invalid_target",
            "The statement of the fitted state cannot be found in the sheet.",
            "Change the fitted state in KiCad.");
    }
    const bool fitted = (bool)(e->request->fit == CP_FIT_YES);
    if (fitted && !found.present) {
        /* A part without the statement is fitted. */
        return true;
    }
    length = splice(text, length, &found, fitted, out);
    return cp_preview_put(e->revisions[CP_REV_MERGED].directory, file, out,
                          length, &e->error);
}

/* A value that no part has, so the copy always differs in the symbol. */
static const char marker[] = "copperline-fitted-state";

bool cp_eval_edit(CpEval *e)
{
    char probe[CP_PATH_CAP];
    if (e == NULL) {
        return false;
    }
    if (e->request->fit == CP_FIT_UNSTATED) {
        return copy_edited(e, e->revisions[CP_REV_MERGED].directory,
                           e->request->value);
    }
    return (bool)(cp_kicad_path(&e->check->kicad, "probe", probe, &e->error)
                  && copy_edited(e, probe, marker)
                  && cp_eval_stage(e) && set_fitted(e, probe));
}
