#include "sheet_merge_internal.h"
#include "text.h"

/* The rules of the merge. Each function handles one statement or one object
 * in the three revisions. */

CpMergeWork *cp_merge_work(void)
{
    static CpMergeWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    return &work;
}

static bool refuse(CpError *error, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *recovery)
{
    cp_error_set(error, cp_text_is(reason, "merge_failed")
                     ? CP_STATUS_INTERNAL : CP_STATUS_INPUT,
                 cp_text_is(reason, "merge_failed") ? "internal_error"
                                                    : "invalid_input",
                 reason, message, recovery);
    return false;
}

static CpMergeAction action_of(uint64_t before, uint64_t after) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (before == 0U) {
        return CP_MERGE_ADDED;
    }
    return after == 0U ? CP_MERGE_REMOVED : CP_MERGE_CHANGED;
}

static bool takes(const CpMergeFinding *finding, CpMergeDecision decision)
{
    return (bool)(decision == CP_MERGE_TAKE
                  || (decision == CP_MERGE_UNDECIDED
                      && finding->source == CP_MERGE_PROPOSED));
}

/* The meaning of one statement in a revision. Without the complete container
 * in one of the files, its position says nothing. */
static uint64_t value_of(const CpMergeTriple *at, size_t side)
{
    const CpMergeNode *node = at->node[side];
    if (node == NULL) {
        return 0U;
    }
    const bool missing = (bool)(at->node[CP_SIDE_CURRENT] == NULL
                                || at->node[CP_SIDE_PROPOSED] == NULL);
    return node->kind == (uint8_t)CP_NODE_CONTAINER && missing
        ? node->essence : node->hash;
}

static const CpMergeNode *first_node(const CpMergeTriple *at)
{
    if (at->node[CP_SIDE_CURRENT] != NULL) {
        return at->node[CP_SIDE_CURRENT];
    }
    return at->node[CP_SIDE_PROPOSED] != NULL ? at->node[CP_SIDE_PROPOSED]
                                              : at->node[CP_SIDE_BASELINE];
}

/* A variant is electrical if it is so in one of the revisions. */
static CpMergeClass class_of_change(const CpMergeTriple *at,
                                    const CpMergeNode *first)
{
    for (size_t i = 0U; i < 3U; ++i) {
        const CpMergeNode *node = at->node[i];
        if (node != NULL
            && cp_merge_is_electrical((CpMergeClass)node->class_of)) {
            return (CpMergeClass)node->class_of;
        }
    }
    return (CpMergeClass)first->class_of;
}

/* Compare one statement and say who changed it. False means that there is no
 * difference that needs an item. */
static bool compare(const CpMergeWork *work, const CpMergeTriple *at,
                    CpMergeFinding *finding)
{
    const uint64_t before = value_of(at, CP_SIDE_BASELINE);
    const uint64_t current = value_of(at, CP_SIDE_CURRENT);
    const uint64_t proposed = value_of(at, CP_SIDE_PROPOSED);
    const CpMergeNode *node = first_node(at);
    const CpMergeObject *object = at->object[CP_SIDE_CURRENT];
    if (node == NULL || (before == current && before == proposed)) {
        return false;
    }
    const bool place = (bool)(node->place
        || node->class_of == (uint8_t)CP_MERGE_GEOMETRY);
    const bool locked = (bool)(object != NULL && object->locked && place);
    finding->class_of = class_of_change(at, node);
    finding->position_kept = false;
    finding->action = action_of(before, current);
    if (current == proposed) {
        finding->source = CP_MERGE_AGREED;
    } else if (current == before && work->baseline.length != 0U) {
        finding->source = locked ? CP_MERGE_CONFLICT : CP_MERGE_PROPOSED;
        finding->action = action_of(before, proposed);
    } else if (proposed == before && work->baseline.length != 0U) {
        finding->source = CP_MERGE_CURRENT;
    } else {
        finding->position_kept = (bool)(place && !locked
                                        && work->baseline.length != 0U);
        finding->source = finding->position_kept ? CP_MERGE_CURRENT
                                                 : CP_MERGE_CONFLICT;
    }
    return true;
}

static void take_node(CpMergeWork *work, const CpMergeTriple *at)
{
    const CpMergeNode *current = at->node[CP_SIDE_CURRENT];
    const CpMergeNode *proposed = at->node[CP_SIDE_PROPOSED];
    if (current != NULL && proposed != NULL) {
        cp_merge_replace_node(work, at);
    } else if (current != NULL) {
        cp_merge_remove_node(work, at);
    } else if (proposed != NULL) {
        cp_merge_insert_node(work, at);
    }
}

static bool is_silent(const CpMergeTriple *at)
{
    for (size_t i = 0U; i < 3U; ++i) {
        if (at->node[i] != NULL && at->node[i]->silent) {
            return true;
        }
    }
    return false;
}

static void note_taken(CpMergeWork *work, const CpMergeTriple *at)
{
    const CpMergeSide *const sides[3] = {&work->baseline, &work->current,
                                         &work->proposed};
    const size_t side = at->node[CP_SIDE_CURRENT] != NULL
        ? (size_t)CP_SIDE_CURRENT : (size_t)CP_SIDE_PROPOSED;
    const CpMergeSpan word = at->node[side]->word;
    uint8_t *taken = &work->taken[at->object[CP_SIDE_CURRENT]
                                  - work->current.objects];
    if (cp_merge_span_is(sides[side], word, "lib_id")) {
        *taken = (uint8_t)(*taken | (uint8_t)CP_TAKEN_LIBRARY);
    } else if (cp_merge_span_is(sides[side], word, "lib_name")) {
        *taken = (uint8_t)(*taken | (uint8_t)CP_TAKEN_NAME);
    } else if (at->node[side]->class_of == (uint8_t)CP_MERGE_REFERENCE) {
        *taken = (uint8_t)(*taken | (uint8_t)CP_TAKEN_REFERENCE);
    }
}

static void merge_node(CpMergeWork *work, const CpMergeTriple *at)
{
    CpMergeFinding finding = {CP_MERGE_AGREED, CP_MERGE_OTHER,
                              CP_MERGE_CHANGED, false};
    if (!compare(work, at, &finding)) {
        return;
    }
    /* An object that both added is one item, or none in a new file. */
    if (finding.source == CP_MERGE_AGREED
        && at->object[CP_SIDE_BASELINE] == NULL) {
        return;
    }
    if (is_silent(at)) {
        work->silent = *at;
        return;
    }
    const CpMergeDecision decision = cp_merge_record(work, at, &finding);
    if (finding.source != CP_MERGE_AGREED && takes(&finding, decision)) {
        take_node(work, at);
        note_taken(work, at);
    }
}

/* The reference field shows the reference of one instance. It follows the
 * proposal only together with an instance. */
static void merge_silent(CpMergeWork *work)
{
    const CpMergeTriple *at = &work->silent;
    const CpMergeNode *current = at->node[CP_SIDE_CURRENT];
    if (current != NULL && at->node[CP_SIDE_PROPOSED] != NULL
        && (work->taken[at->object[CP_SIDE_CURRENT] - work->current.objects]
            & (unsigned)CP_TAKEN_REFERENCE) != 0U) {
        cp_merge_replace_node(work, at);
    }
}

static const CpMergeNode *find_node(const CpMergeSide *s,
                                    const CpMergeObject *object, uint64_t key)
{
    const int index = object == NULL ? CP_MERGE_NO_NODE
        : cp_merge_find_node(s, object, key);
    return index < 0 ? NULL : &s->nodes[index];
}

/* Compare the nodes of one revision, but not those of an earlier one. A
 * container that both files have is open, so its nodes come next. */
static void merge_nodes(CpMergeWork *work, const CpMergeTriple *whole,
                        size_t side)
{
    const CpMergeSide *const sides[3] = {&work->baseline, &work->current,
                                         &work->proposed};
    const CpMergeSide *s = sides[side];
    const CpMergeObject *object = whole->object[side];
    if (object == NULL) {
        return;
    }
    const size_t end = (size_t)object->first + (size_t)object->count;
    size_t i = object->first;
    while (i < end) {
        const CpMergeNode *node = &s->nodes[i];
        CpMergeTriple at = *whole;
        at.whole = object->definition;
        for (size_t k = 0U; k < 3U; ++k) {
            at.node[k] = find_node(sides[k], at.object[k], node->key);
        }
        const bool open = (bool)(node->kind == (uint8_t)CP_NODE_CONTAINER
            && at.node[CP_SIDE_CURRENT] != NULL
            && at.node[CP_SIDE_PROPOSED] != NULL);
        const bool seen = (bool)(side != (size_t)CP_SIDE_CURRENT
            && (at.node[CP_SIDE_CURRENT] != NULL
                || (side == (size_t)CP_SIDE_BASELINE
                    && at.node[CP_SIDE_PROPOSED] != NULL)));
        if (!open && !seen) {
            merge_node(work, &at);
        }
        i = open ? i + 1U : cp_merge_after(s, object, i);
    }
}

/* An object that not all files have */

/* A statement about the file with the default is equal to a missing one. */
static bool is_default(const CpMergeTriple *at)
{
    for (size_t i = 0U; i < 3U; ++i) {
        const CpMergeObject *object = at->object[i];
        if (object != NULL && (object->definition || !object->named
                               || object->unique != 0U
                               || object->hash != 0U)) {
            return false;
        }
    }
    return true;
}

/* A symbol of the result needs its definition in one of the files. The merge
 * adds one only for a symbol that it changes. */
static void need_definition(CpMergeWork *work, uint64_t library, bool changed)
{
    const uint64_t id = cp_merge_mix(library, 6U);
    const int current = cp_merge_find(&work->current, id);
    const int proposed = cp_merge_find(&work->proposed, id);
    if (current >= 0) {
        work->used[current] = true;
    } else if (proposed >= 0 && changed) {
        work->needed[proposed] = true;
    }
}

static void take_object(CpMergeWork *work, const CpMergeTriple *at)
{
    const CpMergeObject *current = at->object[CP_SIDE_CURRENT];
    const CpMergeObject *proposed = at->object[CP_SIDE_PROPOSED];
    if (current != NULL) {
        work->taken[current - work->current.objects] =
            (uint8_t)CP_TAKEN_OBJECT;
    }
    if (current != NULL && proposed != NULL) {
        cp_merge_replace_object(work, current, proposed);
    } else if (current != NULL) {
        cp_merge_remove_object(work, current);
    } else if (proposed != NULL) {
        cp_merge_insert_object(work, proposed);
    }
    if (proposed != NULL) {
        need_definition(work, proposed->library_name != 0U
            ? proposed->library_name : proposed->library, true);
    }
}

/* One file does not have the object, so the position alone is no change. */
static bool is_changed(const CpMergeObject *object,
                       const CpMergeObject *baseline)
{
    return (bool)(object != NULL && object->essence != baseline->essence);
}

/* The files have the object in different kinds, or some do not have it. */
static CpMergeSource source_of(const CpMergeWork *work,
                               const CpMergeTriple *at)
{
    const CpMergeObject *baseline = at->object[CP_SIDE_BASELINE];
    const CpMergeObject *current = at->object[CP_SIDE_CURRENT];
    const CpMergeObject *proposed = at->object[CP_SIDE_PROPOSED];
    if (current == NULL && proposed == NULL) {
        return CP_MERGE_AGREED;
    }
    if (baseline == NULL) {
        if (work->baseline.length == 0U
            || (current != NULL && proposed != NULL)) {
            return CP_MERGE_CONFLICT;
        }
        return current != NULL ? CP_MERGE_CURRENT : CP_MERGE_PROPOSED;
    }
    const bool person = (bool)(current == NULL
                               || is_changed(current, baseline));
    const bool other = (bool)(proposed == NULL
                              || is_changed(proposed, baseline));
    if ((person && other) || (!person && current != NULL && current->locked)) {
        return CP_MERGE_CONFLICT;
    }
    return person ? CP_MERGE_CURRENT : CP_MERGE_PROPOSED;
}

/* A definition stays if a symbol of the result uses it, and it comes with a
 * symbol of the proposal that needs it. No decision can change that. */
static bool settle(const CpMergeWork *work, const CpMergeTriple *at, bool take)
{
    const CpMergeObject *current = at->object[CP_SIDE_CURRENT];
    const CpMergeObject *proposed = at->object[CP_SIDE_PROPOSED];
    if (current != NULL && current->definition) {
        return (bool)(take && !work->used[current - work->current.objects]);
    }
    if (current == NULL && proposed != NULL && proposed->definition) {
        return (bool)(take
                      || work->needed[proposed - work->proposed.objects]);
    }
    return take;
}

static void merge_rest(CpMergeWork *work, const CpMergeTriple *at)
{
    const CpMergeObject *any = at->object[CP_SIDE_CURRENT];
    for (size_t i = 0U; i < 3U && any == NULL; ++i) {
        any = at->object[i];
    }
    if (any == NULL || is_default(at)) {
        return;
    }
    CpMergeFinding finding = {source_of(work, at),
                              (CpMergeClass)any->class_of, CP_MERGE_REMOVED,
                              false};
    const bool person = (bool)(finding.source != CP_MERGE_PROPOSED);
    const CpMergeObject *after = person ? at->object[CP_SIDE_CURRENT]
                                        : at->object[CP_SIDE_PROPOSED];
    if (after != NULL) {
        finding.action = at->object[CP_SIDE_BASELINE] == NULL
            ? CP_MERGE_ADDED : CP_MERGE_CHANGED;
    }
    const bool wanted = takes(&finding, cp_merge_record(work, at, &finding));
    const bool take = settle(work, at, wanted);
    if (take) {
        take_object(work, at);
    }
    if (take != wanted) {
        cp_merge_overrule(work);
    }
}

static const CpMergeObject *find_object(const CpMergeSide *s, uint64_t id)
{
    const int index = cp_merge_find(s, id);
    return index < 0 ? NULL : &s->objects[index];
}

static void merge_object(CpMergeWork *work, const CpMergeObject *object)
{
    CpMergeTriple at = {{find_object(&work->baseline, object->id),
                         find_object(&work->current, object->id),
                         find_object(&work->proposed, object->id)},
                        {NULL, NULL, NULL}, true};
    for (size_t i = 0U; i < sizeof work->places / sizeof work->places[0];
         ++i) {
        work->places[i] = SIZE_MAX;
    }
    cp_zero_bytes(&work->silent, sizeof work->silent);
    const CpMergeObject *current = at.object[CP_SIDE_CURRENT];
    const CpMergeObject *proposed = at.object[CP_SIDE_PROPOSED];
    if (current == NULL || proposed == NULL
        || current->kind != proposed->kind) {
        merge_rest(work, &at);
        return;
    }
    if (at.object[CP_SIDE_BASELINE] != NULL
        && at.object[CP_SIDE_BASELINE]->kind != current->kind) {
        at.object[CP_SIDE_BASELINE] = NULL;
    }
    if (at.object[CP_SIDE_BASELINE] == NULL && work->baseline.length != 0U
        && current->hash == proposed->hash) {
        const CpMergeFinding finding = {CP_MERGE_AGREED,
            (CpMergeClass)object->class_of, CP_MERGE_ADDED, false};
        (void)cp_merge_record(work, &at, &finding);
    }
    merge_nodes(work, &at, CP_SIDE_CURRENT);
    merge_nodes(work, &at, CP_SIDE_PROPOSED);
    merge_nodes(work, &at, CP_SIDE_BASELINE);
    merge_silent(work);
}

/* The objects of one revision that no earlier one has. */
static void merge_side(CpMergeWork *work, const CpMergeSide *s,
                       bool definitions)
{
    for (size_t i = 0U; i < s->object_count; ++i) {
        const CpMergeObject *object = &s->objects[i];
        const bool seen = (bool)((s != &work->current
                && cp_merge_find(&work->current, object->id) >= 0)
            || (s == &work->baseline
                && cp_merge_find(&work->proposed, object->id) >= 0));
        if (object->definition == definitions && !object->ignored && !seen) {
            merge_object(work, object);
        }
    }
}

static void merge_all(CpMergeWork *work, bool definitions)
{
    merge_side(work, &work->current, definitions);
    merge_side(work, &work->proposed, definitions);
    merge_side(work, &work->baseline, definitions);
}

/* Find the definitions of all symbols that stay in the result. */
static void note_definitions(CpMergeWork *work)
{
    const CpMergeSide *s = &work->current;
    for (size_t i = 0U; i < s->object_count; ++i) {
        const CpMergeObject *object = &s->objects[i];
        const CpMergeObject *other = find_object(&work->proposed, object->id);
        const unsigned taken = work->taken[i];
        if (object->definition || taken == (unsigned)CP_TAKEN_OBJECT
            || object->library == 0U) {
            continue;
        }
        const uint64_t name = other != NULL
            && (taken & (unsigned)CP_TAKEN_NAME) != 0U
            ? other->library_name : object->library_name;
        const uint64_t library = other != NULL
            && (taken & (unsigned)CP_TAKEN_LIBRARY) != 0U
            ? other->library : object->library;
        need_definition(work, name != 0U ? name : library,
                        (bool)((taken & ((unsigned)CP_TAKEN_LIBRARY
                                         | (unsigned)CP_TAKEN_NAME)) != 0U));
    }
}

/* Files */

static bool read_side(CpMergeSide *s, const CpMergeText *text,
                      const char *name, CpError *error)
{
    char message[CP_NAME_CAP];
    const CpKlibStatus status = cp_merge_read(s, text->text, text->length);
    message[0] = '\0';
    (void)cp_append(message, sizeof message, "The ");
    (void)cp_append(message, sizeof message, name);
    if (status == CP_KLIB_LIMIT) {
        (void)cp_append(message, sizeof message,
                        " sheet has more objects or text than the merge can"
                        " read.");
        return refuse(error, "limit_exceeded", message,
                      "Divide the sheet into smaller sheets.");
    }
    if (status != CP_KLIB_OK) {
        (void)cp_append(message, sizeof message,
                        " sheet is not a KiCad sheet that the merge can"
                        " read.");
        return refuse(error, "malformed_sheet", message,
                      "Open the sheet in KiCad and save it.");
    }
    if (s->ambiguous) {
        (void)cp_append(message, sizeof message,
                        " sheet has two objects with one UUID or name.");
        return refuse(error, "ambiguous_identity", message,
                      "Open the sheet in KiCad, remove one of the objects,"
                      " and save it.");
    }
    return true;
}

static uint64_t hash_span(const CpMergeSide *s, CpMergeSpan span)
{
    CpSexprToken token = {CP_SEXPR_TOKEN_STRING, span.start,
                          span.end - span.start};
    if (token.len > 1U && s->text[token.start] == '"') {
        token.start++;
        token.len -= 2U;
    }
    return cp_merge_hash_word(s->text, &token);
}

static bool same_file(const CpMergeWork *work, CpError *error)
{
    const CpMergeSide *c = &work->current;
    const CpMergeSide *p = &work->proposed;
    if (c->library.end == 0U && p->library.end != 0U) {
        return refuse(error, "malformed_sheet",
                      "The current sheet has no list of symbol definitions.",
                      "Open the sheet in KiCad and save it.");
    }
    if (c->version.end == 0U || p->version.end == 0U
        || hash_span(c, c->version) != hash_span(p, p->version)) {
        return refuse(error, "other_format",
                      "The current and the proposed sheet have different"
                      " format versions.",
                      "Save the project with the same KiCad version, and make"
                      " a new preview.");
    }
    if (hash_span(c, c->file_uuid) != hash_span(p, p->file_uuid)) {
        return refuse(error, "other_sheet",
                      "The current and the proposed file are not the same"
                      " sheet.",
                      "Give each new sheet a file name that the project does"
                      " not use.");
    }
    return true;
}

static void reset(CpMergeWork *work, const char *file, CpMergeChoices *choices,
                  CpMergeList *list)
{
    work->splice_count = 0U;
    work->overflow = false;
    work->inserted = NULL;
    work->file = file;
    work->choices = choices;
    work->list = list;
    work->expected = cp_merge_weigh(&work->current);
    cp_zero_bytes(work->needed,
                  work->proposed.object_count * sizeof work->needed[0]);
    cp_zero_bytes(work->used,
                  work->current.object_count * sizeof work->used[0]);
    cp_zero_bytes(work->taken,
                  work->current.object_count * sizeof work->taken[0]);
}

/* Read the result again. Its statements must be those of the plan. */
static bool check(CpMergeWork *work, const char *out, size_t length,
                  CpError *error)
{
    if (cp_merge_read(&work->result, out, length) != CP_KLIB_OK
        || work->result.ambiguous
        || cp_merge_weigh(&work->result) != work->expected) {
        return refuse(error, "merge_failed",
                      "The merged sheet does not have the planned statements.",
                      "Keep the current files, and report this as a defect.");
    }
    return true;
}

bool cp_sheet_merge(const char *file, const CpMergeText *baseline,
                    const CpMergeText *current, const CpMergeText *proposed,
                    CpMergeChoices *choices, CpMergeWork *work,
                    CpMergeList *list, char *out, size_t cap, size_t *length,
                    CpError *error)
{
    if (!read_side(&work->baseline, baseline, "accepted", error)
        || !read_side(&work->current, current, "current", error)
        || !read_side(&work->proposed, proposed, "proposed", error)
        || !same_file(work, error)) {
        return false;
    }
    cp_merge_adopt(&work->baseline, &work->current);
    cp_merge_adopt(&work->proposed, &work->current);
    reset(work, file, choices, list);
    cp_merge_place_objects(work);
    merge_all(work, false);
    note_definitions(work);
    merge_all(work, true);
    if (work->overflow || !cp_merge_write(work, out, cap, length)) {
        return refuse(error, "limit_exceeded",
                      "The merged sheet is larger than the limit.",
                      "Divide the sheet into smaller sheets.");
    }
    return check(work, out, *length, error);
}
