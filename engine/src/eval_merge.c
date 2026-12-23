#include "eval.h"
#include "preview_files.h"
#include "text.h"

/* Decide each file of the three revisions, and stage the merged project. */

typedef struct {
    const char *name;
    /* The hash in the baseline, the current project and the proposal, or an
     * empty text for a revision that does not have the file. */
    const char *hash[3];
    bool derived;
} FileCase;

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static bool is_sheet(const char *name)
{
    static const char end[] = ".kicad_sch";
    const size_t length = length_of(name);
    return (bool)(length >= sizeof end
                  && cp_text_is(&name[length - (sizeof end - 1U)], end));
}

/* The records that a regeneration makes from the plan. Their changes follow
 * from the changes of the design. */
static bool is_derived(const char *name)
{
    static const char *const files[] = {"copperline-schematic.json",
        "copperline-pins.json", "copperline-generated.kicad_sym",
        "copperline-toolchain.json"};
    static const char folder[] = "copperline-review/";
    size_t i = 0U;
    for (size_t k = 0U; k < sizeof files / sizeof files[0]; ++k) {
        if (cp_text_is(name, files[k])) {
            return true;
        }
    }
    while (folder[i] != '\0' && name[i] == folder[i]) {
        i++;
    }
    return (bool)(folder[i] == '\0');
}

static const char *hash_in(const CpEval *e, CpEvalRevisionId id,
                           const char *name)
{
    const CpProjectFiles *files = &e->revisions[id].files;
    const size_t at = cp_project_files_find(files, name);
    return at < files->count ? files->hashes[at] : "";
}

/* Scope */

/* True when the part has this reference in one place of its sheet. The context
 * has the parts of the proposal. */
static bool has_reference(const CpEval *e, const char *uuid, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *reference)
{
    const CpContext *x = e->context;
    for (size_t i = 0U; i < x->part_count && uuid[0] != '\0'; ++i) {
        if (cp_text_is(x->parts[i].uuid, uuid)
            && cp_text_is(x->parts[i].reference, reference)) {
            return true;
        }
    }
    return false;
}

/* item is NULL for the complete file. */
static bool in_scope(const CpEval *e, const char *file,
                     const CpMergeItem *item)
{
    const CpEvalRequest *r = e->request;
    if (r->scope_all) {
        return true;
    }
    for (size_t i = 0U; i < r->scope_count; ++i) {
        const char *reference = r->scopes[i].reference;
        if (cp_text_is(r->scopes[i].file, file)
            && (reference[0] == '\0' || item == NULL
                || cp_text_is(reference, item->reference)
                || has_reference(e, item->uuid, reference))) {
            return true;
        }
    }
    return false;
}

/* The scope can name a part by each of its references. */
static bool read_parts(CpEval *e)
{
    cp_context_init(e->context);
    return cp_project_open_files(e->context,
        e->revisions[CP_REV_PROPOSED].directory, CP_SHEET_FORMATS_EXACT,
        &e->error);
}

static void add_outside(CpEval *e, const char *file, const char *reference) // NOLINT(bugprone-easily-swappable-parameters)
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

/* The changes of the proposal that a scope with a reference does not name. */
static void check_items(CpEval *e, size_t first, const char *file)
{
    for (size_t i = first; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (item->source != CP_MERGE_CURRENT
            && !in_scope(e, file, item)) {
            add_outside(e, file, item->reference);
        }
    }
}

/* Files that are not merged by their statements */

static void set_file_id(CpMergeItem *item, const FileCase *f)
{
    char digest[CP_SHA256_CAP];
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, "file");
    cp_sha256_line(&hash, f->name);
    for (size_t i = 0U; i < 3U; ++i) {
        cp_sha256_line(&hash, f->hash[i]);
    }
    cp_sha256_final(&hash, digest);
    for (size_t i = 0U; i + 1U < sizeof item->id; ++i) {
        item->id[i] = digest[i];
    }
    item->id[sizeof item->id - 1U] = '\0';
}

static void decide(CpEval *e, CpMergeItem *item)
{
    for (size_t i = 0U; i < e->choices.count; ++i) {
        if (cp_text_is(e->choices.items[i].id, item->id)) {
            e->choices.items[i].used = true;
            item->decision = e->choices.items[i].decision;
        }
    }
}

/* One item for the complete file. NULL when the list is full. */
static CpMergeItem *add_file(CpEval *e, const FileCase *f,
                             CpMergeSource source)
{
    const size_t from = source == CP_MERGE_PROPOSED ? 2U : 1U;
    if (e->items.count >= (size_t)CP_MERGE_MAX_ITEMS) {
        e->items.omitted++;
        return NULL;
    }
    CpMergeItem *item = &e->items.items[e->items.count];
    e->items.count++;
    cp_zero_bytes(item, sizeof *item);
    item->source = source;
    item->class_of = is_sheet(f->name) ? CP_MERGE_SHEET : CP_MERGE_OTHER;
    if (f->hash[from][0] == '\0') {
        item->action = CP_MERGE_REMOVED;
    } else {
        item->action = f->hash[0][0] == '\0' ? CP_MERGE_ADDED
                                             : CP_MERGE_CHANGED;
    }
    (void)cp_copy(item->file, sizeof item->file, f->name);
    (void)cp_copy(item->object, sizeof item->object, "file");
    (void)cp_copy(item->baseline, sizeof item->baseline, f->hash[0]);
    (void)cp_copy(item->current, sizeof item->current, f->hash[1]);
    (void)cp_copy(item->proposed, sizeof item->proposed, f->hash[2]);
    set_file_id(item, f);
    decide(e, item);
    return item;
}

/* Take the file of the proposal, or remove it as the proposal does. */
static bool take_file(CpEval *e, const FileCase *f)
{
    const char *root = e->revisions[CP_REV_MERGED].directory;
    char *text = e->texts[CP_REV_PROPOSED];
    size_t length = 0U;
    if (cp_text_is(f->hash[1], f->hash[2])) {
        return true;
    }
    if (f->hash[2][0] == '\0') {
        return cp_preview_take(root, f->name, &e->error);
    }
    return (bool)(cp_eval_read(e, CP_REV_PROPOSED, f->name, text, &length)
                  && cp_preview_put(root, f->name, text, length, &e->error));
}

static bool decide_file(CpEval *e, const FileCase *f, CpMergeSource source)
{
    const CpMergeItem *item = add_file(e, f, source);
    if (item == NULL) {
        return true;
    }
    const bool take = (bool)(item->decision == CP_MERGE_TAKE
        || (source == CP_MERGE_PROPOSED && item->decision != CP_MERGE_KEEP));
    return (bool)(!take || take_file(e, f));
}

/* Sheets */

static bool read_three(CpEval *e, const FileCase *f, CpMergeText texts[3])
{
    for (size_t i = 0U; i < 3U; ++i) {
        texts[i].text = e->texts[i];
        texts[i].length = 0U;
        e->texts[i][0] = '\0';
        if (f->hash[i][0] != '\0'
            && !cp_eval_read(e, (CpEvalRevisionId)i, f->name, e->texts[i],
                             &texts[i].length)) {
            return false;
        }
    }
    return true;
}

static bool has_decision(const CpMergeList *list, size_t first)
{
    for (size_t i = first; i < list->count; ++i) {
        if (list->items[i].decision != CP_MERGE_UNDECIDED) {
            return true;
        }
    }
    return false;
}

static bool merge_sheet(CpEval *e, const FileCase *f)
{
    CpMergeText texts[3];
    const char *root = e->revisions[CP_REV_MERGED].directory;
    const size_t first = e->items.count;
    char *out = e->texts[CP_REV_MERGED];
    size_t length = 0U;
    if (!read_three(e, f, texts)) {
        return false;
    }
    if (!cp_sheet_merge(f->name, &texts[0], &texts[1], &texts[2],
                        &e->choices, cp_merge_work(), &e->items, out,
                        sizeof e->texts[0], &length, &e->error)) {
        (void)cp_copy(e->problem_file, sizeof e->problem_file, f->name);
        return cp_eval_refuse(e, CP_STATUS_INTERNAL, "merge_failed",
            "A sheet cannot be merged.",
            "Report this defect with the command that you used.");
    }
    check_items(e, first, f->name);
    /* Without an edit of the person, the file of the proposal is the result.
     * It then has the bytes that the generator wrote. */
    if (cp_text_is(f->hash[0], f->hash[1])
        && !has_decision(&e->items, first)) {
        return take_file(e, f);
    }
    return cp_preview_put(root, f->name, out, length, &e->error);
}

static bool merge_file(CpEval *e, const FileCase *f)
{
    const bool person = (bool)!cp_text_is(f->hash[0], f->hash[1]);
    const bool proposal = (bool)!cp_text_is(f->hash[0], f->hash[2]);
    if (!person && !proposal) {
        return true;
    }
    if (f->derived) {
        return (bool)(!proposal || take_file(e, f));
    }
    if (proposal && !in_scope(e, f->name, NULL)) {
        add_outside(e, f->name, "");
        return true;
    }
    if (cp_text_is(f->hash[1], f->hash[2])) {
        return decide_file(e, f, CP_MERGE_AGREED);
    }
    if (is_sheet(f->name) && f->hash[1][0] != '\0'
        && f->hash[2][0] != '\0') {
        return merge_sheet(e, f);
    }
    if (person && proposal) {
        return decide_file(e, f, CP_MERGE_CONFLICT);
    }
    return decide_file(e, f, person ? CP_MERGE_CURRENT : CP_MERGE_PROPOSED);
}

static bool merge_name(CpEval *e, const char *name)
{
    const FileCase f = {name, {hash_in(e, CP_REV_BASELINE, name),
        hash_in(e, CP_REV_CURRENT, name), hash_in(e, CP_REV_PROPOSED, name)},
        is_derived(name)};
    return merge_file(e, &f);
}

/* Each name one time: from the first revision that has it. */
static bool merge_names(CpEval *e, CpEvalRevisionId id)
{
    const CpProjectFiles *files = &e->revisions[id].files;
    for (size_t i = 0U; i < files->count; ++i) {
        bool before = false;
        for (size_t k = 0U; k < (size_t)id; ++k) {
            before = (bool)(before
                || hash_in(e, (CpEvalRevisionId)k, files->names[i])[0]
                    != '\0');
        }
        if (!before && !merge_name(e, files->names[i])) {
            return false;
        }
    }
    return true;
}

static bool check_scope(CpEval *e)
{
    if (e->outside_count == 0U) {
        return true;
    }
    return cp_eval_refuse(e, CP_STATUS_SCOPE, "outside_scope",
        "The proposal changes more than the scope that you gave. outside_scope lists it.",
        "Correct the proposal, or add these files with --scope after you examined them.");
}

/* A direct edit is the proposal of itself. It only needs its list. */
static bool list_edit(CpEval *e)
{
    CpMergeText before = {e->texts[CP_REV_CURRENT], 0U};
    CpMergeText after = {e->texts[CP_REV_PROPOSED], 0U};
    size_t length = 0U;
    const char *file = e->edited;
    if (!cp_eval_read(e, CP_REV_CURRENT, file, e->texts[CP_REV_CURRENT],
                      &before.length)
        || !cp_eval_read(e, CP_REV_MERGED, file, e->texts[CP_REV_PROPOSED],
                         &after.length)) {
        return false;
    }
    if (!cp_sheet_merge(file, &before, &before, &after, &e->choices,
                        cp_merge_work(), &e->items, e->texts[CP_REV_MERGED],
                        sizeof e->texts[0], &length, &e->error)) {
        (void)cp_copy(e->problem_file, sizeof e->problem_file, file);
        return cp_eval_refuse(e, CP_STATUS_INTERNAL, "merge_failed",
            "The changes of the sheet cannot be listed.",
            "Report this defect with the command that you used.");
    }
    const CpMergeClass wanted = e->request->fit == CP_FIT_UNSTATED
        ? CP_MERGE_VALUE : CP_MERGE_FITTED;
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (e->items.items[i].class_of != wanted
            || !cp_text_is(e->items.items[i].uuid, e->items.items[0].uuid)) {
            return cp_eval_refuse(e, CP_STATUS_INTERNAL, "unexpected_change",
                "The edit changed another statement of the sheet.",
                "Report this defect with the command that you used.");
        }
    }
    return true;
}

static bool count_items(CpEval *e)
{
    if (e->items.omitted > 0U) {
        return cp_eval_refuse(e, CP_STATUS_INPUT, "limit_exceeded",
            "The revisions have more differences than the report can list.",
            "Change fewer sheets in one step, or use the last accepted revision as the baseline.");
    }
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (cp_merge_needs_decision(item)
            && item->decision == CP_MERGE_UNDECIDED) {
            e->open_decisions++;
        }
    }
    return true;
}

bool cp_eval_merge(CpEval *e)
{
    if (e == NULL) {
        return false;
    }
    CpEvalRevision *merged = &e->revisions[CP_REV_MERGED];
    if (e->mode == CP_EVAL_REGENERATE
        && (!read_parts(e) || !merge_names(e, CP_REV_BASELINE) || !merge_names(e, CP_REV_CURRENT)
            || !merge_names(e, CP_REV_PROPOSED) || !check_scope(e))) {
        return false;
    }
    if (!cp_project_files_read(merged->directory, &merged->files, &e->error)
        || (e->mode == CP_EVAL_EDIT && !list_edit(e)) || !count_items(e)) {
        return false;
    }
    if (!cp_tx_plan(&e->revisions[CP_REV_CURRENT].files, &merged->files,
                    &e->plan, &e->error)) {
        return false;
    }
    return (bool)(e->mode != CP_EVAL_EDIT || e->plan.count == 0U
        || (e->plan.count == 1U
            && cp_text_is(e->plan.entries[0].path, e->edited))
        || cp_eval_refuse(e, CP_STATUS_INPUT, "source_changed",
            "The project changed while the command read it.",
            "Finish the save in the other program, and run the command again."));
}
