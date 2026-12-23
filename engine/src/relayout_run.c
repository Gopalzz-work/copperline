#include "relayout.h"
#include "schem_symbol.h"
#include "text.h"

/* The steps of one layout change and the comparison of the copy. */

static void reset(CpRelayout *run, CpContext *context)
{
    run->context = context;
    run->tree.folder_count = 0U;
    run->tree.file_count = 0U;
    run->tree.bytes = 0U;
    run->before.node_count = 0U;
    run->after.node_count = 0U;
    cp_zero_bytes(&run->counts, sizeof run->counts);
    cp_zero_bytes(&run->error, sizeof run->error);
    run->sheet[0] = '\0';
    run->destination[0] = '\0';
    run->source_length = 0U;
    run->instance_count = 0U;
    run->published = false;
}

/* Facts of a project */

static void hash_flag(uint64_t *hash, unsigned long long value)
{
    unsigned char bytes[8];
    for (size_t i = 0U; i < sizeof bytes; ++i) {
        bytes[i] = (unsigned char)((value >> (8U * i)) & 0xFFU);
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

/* The zero byte divides two texts. */
static void hash_text(uint64_t *hash, const char *text)
{
    cp_hash_fnv1a_text(hash, text);
    cp_hash_fnv1a_update(hash, (const unsigned char *)"", 1U);
}

static void hash_symbol(const CpReadProject *p, const CpReadSymbol *s,
                        uint64_t *hash)
{
    const char *const texts[] = {s->id, s->value, s->footprint,
        s->manufacturer, s->mpn, p->definitions[s->definition].hash};
    const bool flags[] = {s->fitted, s->use.exclude_from_sim, s->use.in_bom,
                          s->use.on_board, s->use.in_pos_files};
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        hash_text(hash, texts[i]);
    }
    for (size_t i = 0U; i < sizeof flags / sizeof flags[0]; ++i) {
        hash_flag(hash, flags[i] ? 1U : 0U);
    }
    hash_flag(hash, s->unit);
    for (size_t i = 0U; i < s->uses.count; ++i) {
        const CpReadUse *use = &p->uses[s->uses.start + i];
        hash_text(hash, use->path);
        hash_text(hash, use->reference);
        hash_flag(hash, use->unit);
    }
}

static unsigned net_of(const CpReadProject *p, size_t node)
{
    size_t at = node;
    while (p->set[at] != at) {
        at = p->set[at];
    }
    return (unsigned)at;
}

/* The first node of a net names it, so equal numbers mean equal groups. */
static void take_facts(const CpReadProject *p, CpRelayoutFacts *facts)
{
    const uint64_t start = 14695981039346656037ULL;
    facts->node_count = p->set_count;
    for (size_t i = 0U; i < p->set_count; ++i) {
        facts->nets[i] = net_of(p, i);
    }
    facts->symbols = start;
    for (size_t i = 0U; i < p->symbol_count; ++i) {
        hash_symbol(p, &p->symbols[i], &facts->symbols);
    }
    facts->names = start;
    for (size_t i = 0U; i < p->point_count; ++i) {
        hash_flag(&facts->names, (unsigned long long)p->points[i].kind);
        hash_text(&facts->names, p->points[i].name);
    }
    for (size_t i = 0U; i < p->child_count; ++i) {
        hash_text(&facts->names, p->children[i].name);
        hash_text(&facts->names, p->children[i].file);
    }
    facts->identifiers = start;
    for (size_t i = 0U; i < p->uuid_count; ++i) {
        hash_text(&facts->identifiers, p->uuids[i]);
    }
}

/* The refusals of the reader name the generator in their recovery. */
static bool read_failed(CpRelayout *run)
{
    if (run->error.error.status == CP_STATUS_INPUT) {
        (void)cp_copy(run->error.error.recovery,
            sizeof run->error.error.recovery,
            "Nothing was written. The project must have the documented KiCad 10 subset. See docs/relayout-cli.md.");
    }
    return false;
}

bool cp_relayout_read(CpRelayout *run, const CpReadSource *source,
                      CpRelayoutFacts *facts)
{
    if (run == NULL || source == NULL || facts == NULL) {
        return false;
    }
    if (!cp_read_project(&run->project, run->context->project_name, source,
                         &run->error)
        || !cp_read_connect(&run->project, &run->error)) {
        return read_failed(run);
    }
    take_facts(&run->project, facts);
    return true;
}

/* Comparison */

static bool differs(CpRelayout *run, const char *subject)
{
    if (run->error.error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&run->error.error, CP_STATUS_INTERNAL, "internal",
            "readback_mismatch", "The copy differs from the source project.",
            "Nothing was written. Report this defect with the project.");
        cp_text_init(&text, run->error.subject, sizeof run->error.subject);
        cp_text_add(&text, subject);
    }
    return false;
}

static const CpReadSheet *find_file(const CpRelayout *run)
{
    for (size_t i = 0U; i < run->project.file_count; ++i) {
        if (cp_text_is(run->project.files[i].name, run->sheet)) {
            return &run->project.files[i];
        }
    }
    return NULL;
}

static bool at_place(const CpMoveElement *e, size_t end, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(x == e->at[end].x + e->shift[end].x
                  && y == e->at[end].y + e->shift[end].y);
}

/* The electrical reader finds each element at its new place. A locked element
 * has no shift. */
static bool placed(const CpRelayout *run, const CpReadSheet *file,
                   const CpMoveElement *e)
{
    const CpReadProject *p = &run->project;
    if (e->kind == CP_MOVE_TEXT || e->kind == CP_MOVE_SHEET) {
        return true;
    }
    if (e->kind == CP_MOVE_SYMBOL) {
        const CpReadSymbol *s = &p->symbols[file->symbols.start + e->order];
        return at_place(e, 0U, s->x, s->y);
    }
    if (e->kind == CP_MOVE_WIRE) {
        const CpReadWire *w = &p->wires[file->wires.start + e->order];
        return (bool)(at_place(e, 0U, w->x1, w->y1)
                      && at_place(e, 1U, w->x2, w->y2));
    }
    const CpReadPoint *point = &p->points[file->points.start + e->order];
    return at_place(e, 0U, point->x, point->y);
}

static bool same_nets(const CpRelayout *run)
{
    bool same = (bool)(run->before.node_count == run->after.node_count);
    for (size_t i = 0U; i < run->before.node_count && same; ++i) {
        same = (bool)(run->before.nets[i] == run->after.nets[i]);
    }
    return same;
}

bool cp_relayout_compare(CpRelayout *run)
{
    if (run == NULL) {
        return false;
    }
    const CpReadSheet *file = find_file(run);
    if (!same_nets(run)) {
        return differs(run, "nets");
    }
    if (run->before.symbols != run->after.symbols) {
        return differs(run, "symbols");
    }
    if (run->before.names != run->after.names) {
        return differs(run, "names");
    }
    if (run->before.identifiers != run->after.identifiers) {
        return differs(run, "identifiers");
    }
    for (size_t i = 0U; i < run->map.element_count; ++i) {
        if (file == NULL || !placed(run, file, &run->map.elements[i])) {
            return differs(run, run->map.elements[i].uuid);
        }
    }
    return true;
}

/* Splice */

static bool put_length(int64_t value, CpRelayoutPut put, void *context)
{
    char buffer[32];
    CpText text;
    cp_text_init(&text, buffer, sizeof buffer);
    cp_symbol_put_length(&text, value);
    return (bool)(!text.failed && put(context, buffer, text.len));
}

/* The text before the next change starts at position at. */
typedef struct {
    const char *text;
    size_t length;
    size_t at;
    CpRelayoutPut put;
    void *context;
} Splicer;

/* Replace one number. A number that does not change keeps its bytes. */
static bool splice_number(Splicer *s, size_t start, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                          int64_t value, int64_t shift)
{
    if (start < s->at || length > s->length || start > s->length - length) {
        return false;
    }
    if (shift == 0) {
        return true;
    }
    if (!s->put(s->context, &s->text[s->at], start - s->at)
        || !put_length(value + shift, s->put, s->context)) {
        return false;
    }
    s->at = start + length;
    return true;
}

bool cp_relayout_splice(const CpMoveMap *map, const char *text, size_t length,
                        CpRelayoutPut put, void *context)
{
    if (map == NULL || text == NULL || put == NULL) {
        return false;
    }
    Splicer s = {text, length, 0U, put, context};
    for (size_t i = 0U; i < map->spot_count; ++i) {
        const CpMoveSpot *spot = &map->spots[i];
        const CpMovePoint by = map->elements[spot->element].shift[spot->end];
        if (!splice_number(&s, spot->x_start, spot->x_length, spot->at.x, by.x)
            || !splice_number(&s, spot->y_start, spot->y_length, spot->at.y,
                              by.y)) {
            return false;
        }
    }
    return put(context, &text[s.at], length - s.at);
}

/* Run */

static bool read_source(void *context, const char *name, char *text,
                        size_t cap, size_t *length)
{
    const CpContext *c = context;
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, c->root_dir, name)
                  && cp_project_read_bounded(c->root_dir, path, text, cap - 1U,
                                             length) == CP_READ_OK);
}

static bool open_project(CpRelayout *run, const char *path)
{
    CpError *error = &run->error.error;
    if (!cp_project_locate(run->context, path, error)
        || !cp_project_load_meta(run->context, error)) {
        CpText text;
        cp_text_init(&text, run->error.subject, sizeof run->error.subject);
        cp_text_add(&text, path);
        return false;
    }
    return true;
}

static bool read_sheet(CpRelayout *run, const char *sheet)
{
    const CpReadSource source = {read_source, run->context};
    if (!cp_relayout_read(run, &source, &run->before)) {
        return false;
    }
    const CpReadSheet *file = cp_copy(run->sheet, sizeof run->sheet, sheet)
        ? find_file(run) : NULL;
    if (file == NULL) {
        return cp_move_refuse(&run->error, "unknown_sheet", sheet,
            "The project does not use a sheet file with this name.");
    }
    if (!read_source(run->context, sheet, run->context->sheet_buffer,
                     sizeof run->context->sheet_buffer, &run->source_length)) {
        return cp_move_refuse(&run->error, "source_changed", sheet,
            "The sheet changed while it was read.");
    }
    if (!cp_move_map_read(&run->map, run->context->sheet_buffer,
                          run->source_length, sheet, &run->error)) {
        return false;
    }
    run->blocks.project = &run->project;
    run->blocks.file = file;
    run->blocks.map = &run->map;
    run->blocks.error = &run->error;
    return true;
}

static bool lock_block(CpRelayout *run, const CpRelayoutRequest *request,
                       size_t index)
{
    const char *uuid = request->locks[index];
    for (size_t i = 0U; i < index; ++i) {
        if (cp_text_is(request->locks[i], uuid)) {
            return cp_move_refuse(&run->error, "repeated_lock", uuid,
                                  "The same identifier is locked twice.");
        }
    }
    return cp_blocks_lock(&run->blocks, uuid);
}

static bool lock_blocks(CpRelayout *run, const CpRelayoutRequest *request)
{
    for (size_t i = 0U; i < request->lock_count; ++i) {
        if (!lock_block(run, request, i)) {
            return false;
        }
    }
    return true;
}

static void count_element(CpRelayout *run, size_t index)
{
    const CpBlocks *b = &run->blocks;
    const CpMoveElement *e = &run->map.elements[index];
    CpRelayoutCounts *c = &run->counts;
    const bool moved = (bool)(e->shift[0].x != 0 || e->shift[0].y != 0
                              || e->shift[1].x != 0 || e->shift[1].y != 0);
    const bool locked = (bool)(b->block[index] != CP_SCHEM_NONE
                               && b->blocks[b->block[index]].locked);
    const bool longer = (bool)(e->shift[0].x != e->shift[1].x
                               || e->shift[0].y != e->shift[1].y);
    const bool text = (bool)(e->kind == CP_MOVE_TEXT);
    c->elements++;
    c->moved_elements += moved ? 1U : 0U;
    c->locked_elements += locked ? 1U : 0U;
    c->longer_wires += e->kind == CP_MOVE_WIRE && longer ? 1U : 0U;
    c->free_texts += text ? 1U : 0U;
    c->moved_texts += text && moved ? 1U : 0U;
}

static bool block_moved(const CpBlocks *b, const CpBlock *block)
{
    for (size_t i = 0U; i < block->count; ++i) {
        const CpMoveElement *e =
            &b->map->elements[b->member[block->first + i]];
        if (e->shift[0].x != 0 || e->shift[0].y != 0) {
            return true;
        }
    }
    return false;
}

static void count_result(CpRelayout *run)
{
    const CpBlocks *b = &run->blocks;
    CpRelayoutCounts *c = &run->counts;
    for (size_t i = 0U; i < run->map.element_count; ++i) {
        count_element(run, i);
    }
    c->blocks = b->block_count;
    for (size_t i = 0U; i < b->block_count; ++i) {
        c->moved_blocks += block_moved(b, &b->blocks[i]) ? 1U : 0U;
        c->stretched_blocks += b->blocks[i].stretched ? 1U : 0U;
        c->locked_blocks += b->blocks[i].locked ? 1U : 0U;
    }
    c->changed_files = c->moved_elements > 0U ? 1U : 0U;
}

/* Keep the instances, because the comparison reads the project again. */
static void take_instances(CpRelayout *run)
{
    const CpReadProject *p = &run->project;
    for (size_t i = 0U; i < p->instance_count; ++i) {
        if (cp_text_is(p->files[p->instances[i].file].name, run->sheet)) {
            (void)cp_copy(run->instances[run->instance_count],
                          CP_INSTANCE_CAP, p->instances[i].path);
            run->instance_count++;
        }
    }
}

static bool change_layout(CpRelayout *run, const CpRelayoutRequest *request)
{
    CpBlocks *b = &run->blocks;
    if (!read_sheet(run, request->sheet) || !cp_blocks_find(b)
        || !lock_blocks(run, request) || !cp_blocks_space(b)
        || !cp_blocks_place(b) || !cp_blocks_check(b)) {
        return false;
    }
    count_result(run);
    take_instances(run);
    return true;
}

CpStatus cp_relayout_run(CpContext *context, const CpRelayoutRequest *request,
                         CpRelayout *run)
{
    if (context == NULL || request == NULL || run == NULL
        || request->lock_count > (size_t)CP_RELAYOUT_MAX_LOCKS) {
        return CP_STATUS_INTERNAL;
    }
    reset(run, context);
    const bool done = (bool)(open_project(run, request->project)
        && cp_relayout_destination(request->output, run)
        && change_layout(run, request)
        && cp_relayout_publish(request->output, run));
    if (!done && run->error.error.status == CP_STATUS_OK) {
        cp_error_set(&run->error.error, CP_STATUS_INTERNAL, "internal",
            "internal_error", "The layout change stopped without a reason.",
            "Report this defect with the project.");
    }
    return run->error.error.status;
}
