#include "inspect.h"
#include "schem_run.h"
#include "schem_symbol.h"
#include "text.h"

/* Resolve the parts. A local symbol of the previous revision stays when the
 * evidence is the same, also after an edit by a person. Each other change
 * needs an explicit decision. */

typedef struct {
    const CpSchemRequest *request;
    CpSchemRun *run;
    size_t index;
    const CpSchemOldPart *old;
    /* The described changes of the earlier symbol, or NULL. */
    const CpSchemSymbolReview *review;
} Step;

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

static CpSchemPart *part_of(const Step *s)
{
    return &s->run->design.parts[s->index];
}

static bool was_local(const CpSchemOldPart *old)
{
    return (bool)(old != NULL && !cp_text_is(old->origin, "stock"));
}

static bool is_miss(const CpSchemPart *part)
{
    return cp_text_is(part->outcome, "confirmed_miss");
}

/* Changes */

typedef struct {
    const char *item;
    const char *before;
    const char *after;
} Change;

static bool add_change(CpSchemRun *run, const char *part, const Change *change)
{
    CpSchemChanges *list = &run->changes;
    if (list->count >= (size_t)CP_SCHEM_MAX_CHANGES) {
        return cp_schem_limit(&run->error, part);
    }
    CpSchemChange *item = &list->items[list->count];
    put(item->part, sizeof item->part, part);
    put(item->item, sizeof item->item, change->item);
    put(item->before, sizeof item->before, change->before);
    put(item->after, sizeof item->after, change->after);
    list->count++;
    return true;
}

static bool changed(const Step *s, const char *item, const char *before, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *after)
{
    const Change change = {item, before, after};
    return (bool)(cp_text_is(before, after) || add_change(s->run, part_of(s)->id, &change));
}

/* Compare with the previous revision before a symbol is selected. */
static bool compare(const Step *s)
{
    const CpSchemOldPart *old = s->old;
    const CpSchemPart *part = part_of(s);
    if (old == NULL) {
        return true;
    }
    bool local = was_local(old);
    if (local && (!changed(s, "manufacturer", old->manufacturer,
                           part->manufacturer)
                  || !changed(s, "orderable_id", old->orderable_id,
                              part->orderable_id))) {
        return false;
    }
    if (local && !is_miss(part)) {
        return changed(s, "stock_symbol_available", old->library_id,
                       part->library_id);
    }
    if (local) {
        return (bool)(changed(s, "part_record", old->content_hash,
                              part->content_hash)
                      && changed(s, "miss_basis", old->miss_basis,
                                 part->miss_basis));
    }
    if (is_miss(part)) {
        return changed(s, "stock_symbol_missing", old->library_id, "");
    }
    return (bool)(changed(s, "stock_symbol", old->library_id, part->library_id)
                  && changed(s, "stock_definition", old->definition_hash,
                             part->definition_hash));
}

/* Symbols */

static bool verify(const Step *s, CpSchemError *error)
{
    return cp_symbol_verify(&s->run->design, s->index, &s->run->check,
                            &s->run->work, error);
}

static bool embed_local(const Step *s, CpSchemError *error)
{
    CpSchemRun *run = s->run;
    const CpSchemPart *part = part_of(s);
    size_t length = 0U;
    if (!cp_symbol_write_library(&run->design, &run->work, &length)) {
        return cp_schem_limit(error, part->id);
    }
    return (bool)(cp_symbol_embed(&run->design, s->index, part->symbol_name,
                                  length, &run->work, error)
                  && verify(s, error));
}

static bool use_generated(const Step *s)
{
    return (bool)(cp_symbol_generate(&s->run->design, s->index, &s->run->error)
                  && embed_local(s, &s->run->error));
}

static bool use_stock(const Step *s)
{
    CpSchemRun *run = s->run;
    return (bool)(cp_symbol_embed_stock(&run->design, s->index,
                                        run->toolchain.library_root,
                                        &run->work, &run->error)
                  && verify(s, &run->error));
}

/* Use the local symbol of the previous revision without a change. On a failure
 * the part and the design get their earlier state. */
static bool use_previous(const Step *s, CpSchemError *error)
{
    CpSchematic *d = &s->run->design;
    CpSchemPart *part = part_of(s);
    const CpSchemPart before = *part;
    size_t pins = d->symbol_pin_count;
    size_t used = d->definition_used;
    size_t length = 0U;
    char hash[32] = {0};
    if (!cp_symbol_name_local(part) || !cp_schem_old_library(s->run, &length)) {
        (void)cp_schem_refuse(error, "local_symbol_missing", part->id,
            "The previous project library cannot be read.");
    } else if (cp_symbol_keep(d, s->index, length, &s->run->work, error)
               && embed_local(s, error)
               && cp_symbol_token_hash(&d->definitions[part->local.start],
                                       part->local.length, hash)) {
        put(part->generated_hash, sizeof part->generated_hash,
            s->old->generated_hash);
        part->generated = cp_schem_old_generated(s->run, s->old);
        part->hand_edited = (bool)!cp_text_is(hash, part->generated_hash);
        if (s->review == NULL || cp_text_is(hash, s->review->current_hash)) {
            return true;
        }
        (void)cp_schem_refuse(error, "stale_review", part->id,
            "The local symbol changed during the operation.");
    }
    *part = before;
    d->symbol_pin_count = pins;
    d->definition_used = used;
    return false;
}

/* Describe the change of the earlier local symbol. */
static bool describe(Step *s)
{
    const CpSchemChanges *list = &s->run->changes;
    if (!cp_schem_describe(s->run, s->old, (int)s->index)) {
        return false;
    }
    s->review = &list->symbols[list->symbol_count - 1U];
    return true;
}

static bool select_changed(const Step *s)
{
    if (s->request->local == CP_LOCAL_KEEP && was_local(s->old)) {
        return use_previous(s, &s->run->error);
    }
    return is_miss(part_of(s)) ? use_generated(s) : use_stock(s);
}

/* Without a change the previous local symbol stays. One that is not usable any
 * more is a change. */
static bool select_unchanged(const Step *s)
{
    if (!was_local(s->old)) {
        return is_miss(part_of(s)) ? use_generated(s) : use_stock(s);
    }
    CpSchemError problem;
    cp_zero_bytes(&problem, sizeof problem);
    if (use_previous(s, &problem)) {
        return true;
    }
    const Change change = {"local_symbol", s->old->library_id,
                           problem.error.reason};
    return add_change(s->run, part_of(s)->id, &change);
}

static bool same_part_twice(const Step *s)
{
    const CpSchemPart *part = part_of(s);
    for (size_t i = 0U; i < s->index; ++i) {
        const CpSchemPart *other = &s->run->design.parts[i];
        if (cp_text_is(other->manufacturer, part->manufacturer)
            && cp_text_is(other->orderable_id, part->orderable_id)) {
            return true;
        }
    }
    return false;
}

/* Two parts from different manufacturers can have one name in the library. */
static bool same_local_name(const Step *s)
{
    char name[CP_LIB_ID_CAP];
    char other[CP_LIB_ID_CAP];
    const CpSchematic *d = &s->run->design;
    if (!is_miss(part_of(s))
        || !cp_symbol_local_name(part_of(s)->orderable_id, name)) {
        return false;
    }
    for (size_t i = 0U; i < s->index; ++i) {
        if (is_miss(&d->parts[i])
            && cp_symbol_local_name(d->parts[i].orderable_id, other)
            && cp_text_is(name, other)) {
            return true;
        }
    }
    return false;
}

/* Check */

static bool take_error(const Step *s)
{
    CpSchemError *error = &s->run->error;
    error->error = s->run->check.error;
    put(error->subject, sizeof error->subject, part_of(s)->id);
    return false;
}

/* All parts must come from one installation. */
static bool take_toolchain(const Step *s)
{
    CpSchemRun *run = s->run;
    const CpToolchain *tc = &run->check.toolchain;
    if (!run->check.toolchain_ok || tc->selected_index < 0) {
        return cp_schem_refuse(&run->error, "part_not_resolved",
            part_of(s)->id,
            "The part record is not complete. Run check part for this record.");
    }
    const CpCandidate *selected = &tc->candidates[tc->selected_index];
    if (s->index == 0U) {
        run->toolchain = *selected;
        run->timeout_ms = tc->timeout_ms;
        return true;
    }
    return (bool)((cp_text_is(selected->exact_build, run->toolchain.exact_build)
                   && cp_text_is(selected->library_root,
                                 run->toolchain.library_root))
                  || cp_schem_refuse(&run->error, "toolchain_changed",
                         part_of(s)->id,
                         "The selected KiCad installation changed during the operation."));
}

static bool check_part(const Step *s)
{
    CpSchemRun *run = s->run;
    const CpPlanPart *planned = &run->plan.parts[s->index];
    char record[CP_PATH_CAP];
    char reviewed[CP_PATH_CAP];
    CpPartRequest request;
    cp_zero_bytes(&request, sizeof request);
    if (!cp_path_join(record, run->root, planned->record)
        || (planned->reviewed[0] != '\0'
            && !cp_path_join(reviewed, run->root, planned->reviewed))) {
        return cp_schem_limit(&run->error, planned->id);
    }
    request.record_path = record;
    request.reviewed_path = planned->reviewed[0] == '\0' ? NULL : reviewed;
    request.root = run->root;
    (void)cp_part_check_run(&request, &run->work, &run->check);
    if (run->check.error.status != CP_STATUS_OK) {
        return take_error(s);
    }
    return (bool)(take_toolchain(s)
                  && cp_symbol_take_part(&run->design, s->index, &run->check,
                                         &run->error));
}

/* A decision is valid only with the digest of the changes that were shown. The
 * parts are resolved again, so the first run finds the changes. */
static bool resolve_part(Step *s)
{
    CpSchemRun *run = s->run;
    CpSchemPart *part = part_of(s);
    cp_zero_bytes(part, sizeof *part);
    put(part->id, sizeof part->id, run->plan.parts[s->index].id);
    if (!check_part(s)) {
        return false;
    }
    if (same_part_twice(s)) {
        return cp_schem_refuse(&run->error, "duplicate_part_record", part->id,
            "Two parts of the plan have the same manufacturer and part number.");
    }
    if (same_local_name(s)) {
        return cp_schem_refuse(&run->error, "duplicate_local_symbol", part->id,
            "Two parts of the plan get the same symbol name in the project library.");
    }
    s->old = cp_schem_old_find(&run->old, part);
    size_t changes = run->changes.count;
    if (!compare(s)) {
        return false;
    }
    if (run->changes.count == changes) {
        return (bool)(select_unchanged(s) && (run->changes.count == changes
                                              || describe(s)));
    }
    if (was_local(s->old) && !describe(s)) {
        return false;
    }
    return s->request->local == CP_LOCAL_UNSTATED ? true : select_changed(s);
}

/* An earlier local symbol does not disappear without a decision. */
static bool finish_unused(const CpSchemRequest *request, CpSchemRun *run,
                          const CpSchemOldPart *old)
{
    if (old->unused && cp_schem_keep_unused(run, old, NULL)) {
        return true;
    }
    if (run->error.error.status != CP_STATUS_OK) {
        return false;
    }
    const Change change = {old->unused ? "unused_symbol_missing"
                                       : "part_removed", old->library_id, ""};
    if (!add_change(run, old->id, &change)
        || !cp_schem_describe(run, old, CP_SCHEM_NONE)) {
        return false;
    }
    const CpSchemChanges *list = &run->changes;
    return (bool)(request->local != CP_LOCAL_KEEP
                  || cp_schem_keep_unused(run, old,
                         &list->symbols[list->symbol_count - 1U])
                  || cp_schem_refuse(&run->error, "local_symbol_not_usable",
                         old->id,
                         "The previous local symbol cannot be kept. Correct it, or use replace."));
}

static void digest_changes(CpSchemChanges *changes)
{
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0U; i < changes->count; ++i) {
        const CpSchemChange *item = &changes->items[i];
        cp_part_digest_text(&hash, item->part);
        cp_part_digest_text(&hash, item->item);
        cp_part_digest_text(&hash, item->before);
        cp_part_digest_text(&hash, item->after);
    }
    /* The hash of the current definition: an edit after the preview needs a
     * new review. */
    for (size_t i = 0U; i < changes->symbol_count; ++i) {
        const CpSchemSymbolReview *item = &changes->symbols[i];
        cp_part_digest_text(&hash, item->part);
        cp_part_digest_text(&hash, item->library_id);
        cp_part_digest_text(&hash, item->current_hash);
        cp_part_digest_text(&hash, item->generated_hash);
        cp_part_digest_text(&hash, item->replacement_id);
        cp_part_digest_text(&hash, item->replacement_hash);
    }
    (void)cp_hash_format(changes->digest, hash);
}

static bool decide(const CpSchemRequest *request, CpSchemRun *run)
{
    if (run->changes.count == 0U) {
        return (bool)(request->local == CP_LOCAL_UNSTATED
            || cp_schem_refuse(&run->error, "nothing_to_review", "",
                "The project has no change that needs a decision. Run the command without --local-symbols."));
    }
    digest_changes(&run->changes);
    run->preview = (bool)(request->local == CP_LOCAL_UNSTATED);
    if (run->preview) {
        return true;
    }
    return (bool)(cp_text_is(request->review, run->changes.digest)
        || cp_schem_refuse(&run->error, "stale_review", request->review,
            "The digest is not the digest of the current changes. Review the preview again."));
}

/* After replace, a previous symbol that cannot be used is generated again. */
static bool finish_part(Step *s)
{
    const CpSchemPart *part = part_of(s);
    if (part->embedded.length > 0U) {
        return true;
    }
    if (s->request->local != CP_LOCAL_REPLACE) {
        return cp_schem_refuse(&s->run->error, "local_symbol_not_usable",
            part->id,
            "The previous local symbol cannot be kept. Correct it, or use replace.");
    }
    return false;
}

static bool resolve_all(const CpSchemRequest *request, CpSchemRun *run)
{
    for (size_t i = 0U; i < run->plan.part_count; ++i) {
        Step step = {request, run, i, NULL, NULL};
        run->design.part_count = i + 1U;
        if (!resolve_part(&step)) {
            return false;
        }
        const CpSchemPart *part = &run->design.parts[i];
        if (request->local == CP_LOCAL_REPLACE && part->embedded.length == 0U
            && !use_generated(&step)) {
            return false;
        }
        if (request->local != CP_LOCAL_UNSTATED && !finish_part(&step)) {
            return false;
        }
        run->local_library = (bool)(run->local_library
                                    || part->local.length > 0U);
    }
    for (size_t i = 0U; i < run->old.count; ++i) {
        const CpSchemOldPart *old = &run->old.parts[i];
        if (!old->matched && was_local(old)
            && !finish_unused(request, run, old)) {
            return false;
        }
    }
    run->local_library = (bool)(run->local_library
                                || run->design.kept_count > 0U);
    return true;
}

bool cp_schem_resolve_parts(const CpSchemRequest *request, CpSchemRun *run)
{
    if (request == NULL || run == NULL) {
        return false;
    }
    if (!resolve_all(request, run) || !decide(request, run)) {
        return false;
    }
    if (run->preview) {
        return true;
    }
    if (run->local_library
        && !cp_symbol_nickname_free(run->toolchain.library_root, &run->work)) {
        return cp_schem_refuse(&run->error, "library_name_conflict",
            cp_symbol_local_nickname(),
            "An installed library already has the name of the project library.");
    }
    return (bool)(run->plan.power_flag_count == 0U
                  || cp_symbol_embed_flag(&run->design,
                                          run->toolchain.library_root,
                                          &run->work, &run->error));
}
