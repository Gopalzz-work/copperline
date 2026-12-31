#include "index_sort.h"
#include "sheet_merge_internal.h"

/* The result is the text of the current file with some spans replaced. */

static bool is_white(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static size_t before_white(const CpMergeSide *s, size_t at)
{
    size_t start = at;
    while (start > 0U && is_white(s->text[start - 1U])) {
        start--;
    }
    return start;
}

static void add_splice(CpMergeWork *work, CpMergeSpan target, // NOLINT(bugprone-easily-swappable-parameters)
                       CpMergeSpan source)
{
    if (work->splice_count >= (size_t)CP_MERGE_MAX_SPLICES) {
        work->overflow = true;
        return;
    }
    CpMergeSplice *splice = &work->splices[work->splice_count];
    splice->target = target;
    splice->source = source;
    splice->sequence = (uint32_t)work->splice_count;
    work->splice_count++;
}

static void insert_at(CpMergeWork *work, size_t at, CpMergeSpan source)
{
    const CpMergeSpan target = {(uint32_t)at, (uint32_t)at};
    CpMergeSpan text = source;
    text.start = (uint32_t)before_white(&work->proposed, source.start);
    add_splice(work, target, text);
}

static void remove_at(CpMergeWork *work, CpMergeSpan target)
{
    const CpMergeSpan nothing = {0U, 0U};
    CpMergeSpan all = target;
    all.start = (uint32_t)before_white(&work->current, target.start);
    add_splice(work, all, nothing);
}

/* Nodes */

static uint64_t weight_in(const CpMergeSide *s, const CpMergeTriple *at,
                          size_t side)
{
    return cp_merge_node_weight(s, at->object[side],
                                (size_t)(at->node[side] - s->nodes));
}

/* An equal object without a UUID can have another identity in the proposal,
 * but its nodes go to the object of the current file. */
static void expect_node(CpMergeWork *work, const CpMergeTriple *at)
{
    CpMergeObject target = *at->object[CP_SIDE_PROPOSED];
    CpMergeTriple moved = *at;
    target.bind = at->object[CP_SIDE_CURRENT]->bind;
    moved.object[CP_SIDE_PROPOSED] = &target;
    work->expected += weight_in(&work->proposed, &moved, CP_SIDE_PROPOSED);
}

void cp_merge_replace_node(CpMergeWork *work, const CpMergeTriple *at)
{
    work->expected -= weight_in(&work->current, at, CP_SIDE_CURRENT);
    expect_node(work, at);
    add_splice(work, at->node[CP_SIDE_CURRENT]->span,
               at->node[CP_SIDE_PROPOSED]->span);
}

void cp_merge_remove_node(CpMergeWork *work, const CpMergeTriple *at)
{
    work->expected -= weight_in(&work->current, at, CP_SIDE_CURRENT);
    remove_at(work, at->node[CP_SIDE_CURRENT]->span);
}

/* The place is after the nearest earlier statement of the same container that
 * the current file also has, or else after the words of the container. */
void cp_merge_insert_node(CpMergeWork *work, const CpMergeTriple *at)
{
    const CpMergeSide *c = &work->current;
    const CpMergeSide *p = &work->proposed;
    const CpMergeObject *object = at->object[CP_SIDE_CURRENT];
    const CpMergeNode *node = at->node[CP_SIDE_PROPOSED];
    const size_t first = at->object[CP_SIDE_PROPOSED]->first;
    size_t place = object->words_end;
    if (node->parent >= 0) {
        const int parent = cp_merge_find_node(c, object,
                                              p->nodes[node->parent].key);
        if (parent < 0) {
            return;
        }
        place = c->nodes[parent].words_end;
    }
    for (size_t i = (size_t)(node - p->nodes); i > first; --i) {
        const CpMergeNode *other = &p->nodes[i - 1U];
        const int index = other->parent != node->parent ? CP_MERGE_NO_NODE
            : cp_merge_find_node(c, object, other->key);
        if (other == work->inserted && other->parent == node->parent) {
            place = work->inserted_at;
            break;
        }
        if (index >= 0) {
            place = c->nodes[index].span.end;
            break;
        }
    }
    work->inserted = node;
    work->inserted_at = place;
    expect_node(work, at);
    insert_at(work, place, node->span);
}

/* Objects */

void cp_merge_remove_object(CpMergeWork *work, const CpMergeObject *object)
{
    work->expected -= cp_merge_object_weight(&work->current, object);
    remove_at(work, object->span);
}

void cp_merge_insert_object(CpMergeWork *work, const CpMergeObject *object)
{
    const CpMergeSide *p = &work->proposed;
    work->expected += cp_merge_object_weight(p, object);
    insert_at(work, work->anchor[object - p->objects], object->span);
}

void cp_merge_replace_object(CpMergeWork *work, const CpMergeObject *current,
                             const CpMergeObject *proposed)
{
    work->expected -= cp_merge_object_weight(&work->current, current);
    work->expected += cp_merge_object_weight(&work->proposed, proposed);
    add_splice(work, current->span, proposed->span);
}

/* The end of the last object with each keyword in the current file. */
typedef struct {
    uint64_t word[CP_MERGE_KINDS];
    size_t end[CP_MERGE_KINDS];
    size_t count;
} KindTable;

static uint64_t kind_of(const CpMergeObject *object)
{
    return cp_merge_mix(object->kind, object->definition ? 1U : 0U);
}

static size_t find_kind(const KindTable *table, uint64_t word)
{
    size_t i = 0U;
    while (i < table->count && table->word[i] != word) {
        i++;
    }
    return i;
}

static void list_kinds(const CpMergeSide *s, KindTable *table)
{
    table->count = 0U;
    for (size_t i = 0U; i < s->object_count; ++i) {
        const uint64_t word = kind_of(&s->objects[i]);
        const size_t at = find_kind(table, word);
        if (at == table->count && at < (size_t)CP_MERGE_KINDS) {
            table->word[at] = word;
            table->count++;
        }
        if (at < table->count) {
            table->end[at] = s->objects[i].span.end;
        }
    }
}

/* The place before the end of the library group, or before the end of the
 * file. A proposal with a library group needs one in the current file. The
 * white space before a closing bracket stays there. */
static size_t last_place(const CpMergeSide *s, bool definition)
{
    const size_t close = definition && s->library.end != 0U
        ? (size_t)s->library.end - 1U : s->close;
    return before_white(s, close);
}

/* A new object goes after the last object of its kind. Without one, it goes
 * after the object that is before it in the proposal. */
void cp_merge_place_objects(CpMergeWork *work)
{
    const CpMergeSide *c = &work->current;
    const CpMergeSide *p = &work->proposed;
    KindTable table;
    size_t running = 0U;
    list_kinds(c, &table);
    for (size_t i = 0U; i < p->object_count; ++i) {
        const CpMergeObject *object = &p->objects[i];
        const int index = cp_merge_find(c, object->id);
        const size_t at = find_kind(&table, kind_of(object));
        if (index >= 0 && !object->definition) {
            running = c->objects[index].span.end;
        }
        if (at < table.count) {
            work->anchor[i] = table.end[at];
        } else if (object->definition || running == 0U) {
            work->anchor[i] = last_place(c, object->definition);
        } else {
            work->anchor[i] = running;
        }
    }
}

/* Writing */

typedef struct {
    char *data;
    size_t cap;
    size_t used;
    bool full;
} Output;

static void put(Output *out, const char *text, size_t length)
{
    if (out->full || length > out->cap - out->used) {
        out->full = true;
        return;
    }
    for (size_t i = 0U; i < length; ++i) {
        out->data[out->used + i] = text[i];
    }
    out->used += length;
}

/* Text of the proposal gets the line ends of the current file. */
static void put_proposed(const CpMergeWork *work, Output *out,
                         CpMergeSpan span)
{
    const char *text = work->proposed.text;
    for (size_t i = span.start; i < span.end; ++i) {
        const bool end = (bool)(text[i] == '\r' && i + 1U < span.end
                                && text[i + 1U] == '\n');
        if (text[i] == '\n' && work->current.returns) {
            put(out, "\r\n", 2U);
        } else if (!end) {
            put(out, &text[i], 1U);
        }
    }
}

/* An insertion comes before a change that starts at the same place. */
static int order_splice(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpMergeWork *work = context;
    const CpMergeSplice *l = &work->splices[left];
    const CpMergeSplice *r = &work->splices[right];
    if (l->target.start != r->target.start) {
        return l->target.start < r->target.start ? -1 : 1;
    }
    if ((l->target.end == l->target.start)
        != (r->target.end == r->target.start)) {
        return l->target.end == l->target.start ? -1 : 1;
    }
    if (l->sequence == r->sequence) {
        return 0;
    }
    return l->sequence < r->sequence ? -1 : 1;
}

bool cp_merge_write(CpMergeWork *work, char *data, size_t cap, size_t *length)
{
    const CpMergeSide *c = &work->current;
    Output out = {data, cap, 0U, false};
    size_t at = 0U;
    cp_index_order(work->splice_order, work->splice_count, order_splice, work);
    for (size_t i = 0U; i < work->splice_count; ++i) {
        const CpMergeSplice *splice = &work->splices[work->splice_order[i]];
        /* Two changes of one place are a defect. The final check finds it. */
        if (splice->target.start > at) {
            put(&out, &c->text[at], splice->target.start - at);
        }
        put_proposed(work, &out, splice->source);
        at = splice->target.end > at ? splice->target.end : at;
    }
    put(&out, &c->text[at], c->length - at);
    *length = out.used;
    return (bool)!out.full;
}
