#include "eval.h"
#include "text.h"

/* The files and the parts that the request permits a proposal to change. */

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

bool cp_eval_is_sheet(const char *file)
{
    static const char end[] = ".kicad_sch";
    const size_t length = file == NULL ? 0U : length_of(file);
    return (bool)(length >= sizeof end
                  && cp_text_is(&file[length - (sizeof end - 1U)], end));
}

/* The changes of these records follow from the changes of the design. */
bool cp_eval_is_record(const char *file)
{
    static const char *const files[] = {"copperline-schematic.json",
        "copperline-pins.json", "copperline-generated.kicad_sym",
        "copperline-toolchain.json"};
    static const char folder[] = "copperline-review/";
    size_t i = 0U;
    if (file == NULL) {
        return false;
    }
    for (size_t k = 0U; k < sizeof files / sizeof files[0]; ++k) {
        if (cp_text_is(file, files[k])) {
            return true;
        }
    }
    while (folder[i] != '\0' && file[i] == folder[i]) {
        i++;
    }
    return (bool)(folder[i] == '\0');
}

/* A scope with a reference permits only statements of a sheet that each
 * revision has. */
bool cp_eval_in_scope(const CpEval *e, const char *file, bool complete)
{
    const CpEvalRequest *r = e->request;
    if (r->scope_all) {
        return true;
    }
    for (size_t i = 0U; i < r->scope_count; ++i) {
        if (cp_text_is(r->scopes[i].file, file)
            && (!complete || r->scopes[i].reference[0] == '\0')) {
            return true;
        }
    }
    return false;
}

void cp_eval_outside(CpEval *e, const char *file, const char *reference) // NOLINT(bugprone-easily-swappable-parameters)
{
    char name[CP_SHEET_FILE_CAP];
    if (!cp_copy(name, sizeof name, file)
        || (reference[0] != '\0'
            && (!cp_append(name, sizeof name, ":")
                || !cp_append(name, sizeof name, reference)))) {
        (void)cp_copy(name, sizeof name, file);
    }
    for (size_t i = 0U; i < e->outside_count
         && i < (size_t)CP_EVAL_MAX_SCOPES; ++i) {
        if (cp_text_is(e->outside[i], name)) {
            return;
        }
    }
    if (e->outside_count < (size_t)CP_EVAL_MAX_SCOPES) {
        (void)cp_copy(e->outside[e->outside_count], sizeof e->outside[0],
                      name);
    }
    e->outside_count++;
}

/* Parts */

/* What a reference of a scope means in one revision. Bit i is for scope i. */
typedef struct {
    /* Another part has the reference, or the same one. */
    uint64_t used;
    uint64_t same[CP_MERGE_MAX_ITEMS];
} Names;

/* A part without a UUID is not the same as any other one. */
static void read_name(const CpEval *e, const CpEvalScope *scope, uint64_t bit,
                      Names *names)
{
    const CpContext *x = e->context;
    for (size_t k = 0U; k < x->part_count; ++k) {
        const int sheet = x->part_sheet[k];
        if (sheet < 0 || !cp_text_is(x->parts[k].reference, scope->reference)
            || !cp_text_is(x->sheets[sheet].file, scope->file)) {
            continue;
        }
        names->used |= bit;
        for (size_t n = 0U; n < e->items.count
             && x->parts[k].uuid[0] != '\0'; ++n) {
            names->same[n] |= cp_text_is(e->items.items[n].uuid,
                                         x->parts[k].uuid) ? bit : 0U;
        }
    }
}

static void read_names(const CpEval *e, Names *names)
{
    const CpEvalRequest *r = e->request;
    cp_zero_bytes(names, sizeof *names);
    for (size_t i = 0U; i < r->scope_count; ++i) {
        if (r->scopes[i].reference[0] != '\0') {
            read_name(e, &r->scopes[i], (uint64_t)1U << i, names);
        }
    }
}

/* The reference must mean the same part in the current project and in the
 * proposal. One of them can have no part with this reference. */
static bool permits(const CpEval *e, const Names names[2], size_t index)
{
    const CpEvalRequest *r = e->request;
    const CpMergeItem *item = &e->items.items[index];
    for (size_t i = 0U; i < r->scope_count; ++i) {
        const uint64_t bit = (uint64_t)1U << i;
        bool same = false;
        bool other = false;
        if (!cp_text_is(r->scopes[i].file, item->file)) {
            continue;
        }
        for (size_t k = 0U; k < 2U; ++k) {
            const bool found = (bool)((names[k].same[index] & bit) != 0U);
            same = (bool)(same || found);
            other = (bool)(other || (!found && (names[k].used & bit) != 0U));
        }
        if (r->scopes[i].reference[0] == '\0' || (same && !other)) {
            return true;
        }
    }
    return false;
}

bool cp_eval_check_scope(CpEval *e)
{
    static Names names[2]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    if (e->request->scope_all) {
        return true;
    }
    read_names(e, &names[0]);
    cp_context_init(e->context);
    if (!cp_project_open_files(e->context,
                               e->revisions[CP_REV_CURRENT].directory,
                               CP_SHEET_FORMATS_EXACT, &e->error)) {
        return false;
    }
    read_names(e, &names[1]);
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (item->source != CP_MERGE_CURRENT
            && !cp_text_is(item->object, "file") && !permits(e, names, i)) {
            cp_eval_outside(e, item->file, item->reference);
        }
    }
    if (e->outside_count == 0U) {
        return true;
    }
    return cp_eval_refuse(e, CP_STATUS_SCOPE, "outside_scope",
        "The proposal changes more than the scope that you gave. outside_scope lists it.",
        "Correct the proposal, or add these files with --scope after you examined them.");
}
