#include "sheet_merge_internal.h"
#include "text.h"

/* The list of the changes. The texts are only for a person. The merge itself
 * compares hashes. */

static const char *const class_names[CP_MERGE_CLASS_COUNT] = {
    "geometry", "note", "reference", "field", "value", "footprint",
    "part_number", "fitted", "use", "symbol", "definition", "wiring", "sheet",
    "other"};

const char *cp_merge_class_name(CpMergeClass class_of)
{
    return (unsigned)class_of < (unsigned)CP_MERGE_CLASS_COUNT
        ? class_names[class_of] : "unknown";
}

const char *cp_merge_source_name(CpMergeSource source)
{
    static const char *const names[] = {"current", "proposed", "agreed",
                                        "conflict"};
    return (unsigned)source < sizeof names / sizeof names[0] ? names[source]
                                                             : "unknown";
}

bool cp_merge_is_electrical(CpMergeClass class_of)
{
    return (bool)((class_of >= CP_MERGE_VALUE
                   && class_of <= CP_MERGE_DEFINITION)
                  || class_of == CP_MERGE_SHEET);
}

/* A definition that only the person has says nothing: the symbol says it. */
bool cp_merge_needs_decision(const CpMergeItem *item)
{
    if (item->overruled) {
        return false;
    }
    if (item->source == CP_MERGE_CONFLICT) {
        return true;
    }
    return (bool)(item->source == CP_MERGE_CURRENT && !item->position_kept
                  && cp_merge_is_electrical(item->class_of)
                  && (item->class_of != CP_MERGE_DEFINITION
                      || item->action == CP_MERGE_CHANGED));
}

/* A statement in one line. Each white space is one space. */
typedef struct {
    const char *text;
    size_t at;
    size_t end;
    bool started;
    bool gap;
} Line;

static const char dots[] = "...";

static Line line_of(const CpMergeSide *s, CpMergeSpan span)
{
    const Line line = {s->text, span.start, span.end, false, false};
    return line;
}

static bool next_byte(Line *line, char *out)
{
    for (; line->at < line->end; line->at++) {
        const char c = line->text[line->at];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            line->gap = line->started;
            continue;
        }
        if (line->gap && c != ')') {
            line->gap = false;
            *out = ' ';
            return true;
        }
        line->gap = false;
        line->started = true;
        line->at++;
        *out = c;
        return true;
    }
    return false;
}

static bool is_inner(char c)
{
    return (bool)(((unsigned char)c & 0xC0U) == 0x80U);
}

/* Go to this byte, and then to the start of a character. */
static void skip_bytes(Line *line, size_t count)
{
    char c = '\0';
    for (size_t i = 0U; i < count && next_byte(line, &c); ++i) {
        /* The byte is before the window. */
    }
    for (size_t i = 0U; i < 4U; ++i) {
        Line probe = *line;
        if (!next_byte(&probe, &c) || !is_inner(c)) {
            return;
        }
        *line = probe;
    }
}

/* Copy the line from this byte. "..." shows each end that is cut. */
static void copy_window(char *out, size_t cap, Line line, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t used = 0U;
    char c = '\0';
    if (start > 0U) {
        skip_bytes(&line, start);
        (void)cp_copy(out, cap, dots);
        used = sizeof dots - 1U;
    }
    while (used + 1U < cap && next_byte(&line, &c)) {
        out[used] = c;
        used++;
    }
    out[used] = '\0';
    if (!next_byte(&line, &c)) {
        return;
    }
    used = used < cap - sizeof dots ? used : cap - sizeof dots;
    while (used > 0U && is_inner(out[used])) {
        used--;
    }
    (void)cp_copy(&out[used], cap - used, dots);
}

static void copy_line(char *out, size_t cap, const CpMergeSide *s,
                      CpMergeSpan span)
{
    copy_window(out, cap, line_of(s, span), 0U);
}

/* The first byte that is different, or SIZE_MAX for equal lines. */
static size_t first_difference(Line left, Line right)
{
    char a = '\0';
    char b = '\0';
    const size_t end = left.end - left.at + right.end - right.at;
    for (size_t i = 0U; i <= end; ++i) {
        const bool more = next_byte(&left, &a);
        if (next_byte(&right, &b) != more || (more && a != b)) {
            return i;
        }
        if (!more) {
            break;
        }
    }
    return SIZE_MAX;
}

static bool is_long(Line line)
{
    char c = '\0';
    for (size_t i = 0U; i + 1U < (size_t)CP_MERGE_TEXT_CAP; ++i) {
        if (!next_byte(&line, &c)) {
            return false;
        }
    }
    return next_byte(&line, &c);
}

static void copy_words(char *out, size_t cap, const CpMergeSide *s,
                       CpMergeSpan span, const char *before)
{
    char text[CP_NAME_CAP];
    copy_line(text, sizeof text, s, span);
    (void)cp_append(out, cap, before);
    (void)cp_append(out, cap, text);
}

/* The name of a statement for a person: "Value", "Value.at", "pin 3.alternate"
 * or "reference". */
static void name_attribute(char *out, size_t cap, const CpMergeSide *s, // NOLINT(bugprone-easily-swappable-parameters)
                           const CpMergeObject *object,
                           const CpMergeNode *node)
{
    const CpMergeNode *parent = node->parent < 0 ? NULL
        : &s->nodes[node->parent];
    const CpMergeNode *box = node->kind == (uint8_t)CP_NODE_CONTAINER ? node
                                                                      : parent;
    const char *dot = "";
    out[0] = '\0';
    if (box != NULL && cp_merge_span_is(s, box->word, "property")) {
        copy_words(out, cap, s, box->name, "");
        dot = ".";
    } else if (node->kind == (uint8_t)CP_NODE_GROUP && node->name.end != 0U) {
        copy_words(out, cap, s, node->word, "");
        copy_words(out, cap, s, node->name, " ");
        return;
    } else if (box != NULL && cp_merge_span_is(s, box->word, "pin")) {
        const bool numbered = (bool)(object->class_of
                                     != (uint8_t)CP_MERGE_SHEET);
        copy_words(out, cap, s, box->word, "");
        if (numbered) {
            copy_words(out, cap, s, box->name, " ");
        }
        dot = ".";
    }
    if (node->kind == (uint8_t)CP_NODE_WORDS && parent == NULL) {
        copy_words(out, cap, s, object->word, "");
    } else if (node->kind == (uint8_t)CP_NODE_GROUP
               || (box == node && dot[0] == '\0')) {
        copy_words(out, cap, s, node->word, dot);
    }
}

static void name_instance(char *out, size_t cap, const CpMergeSide *s,
                          const CpMergeNode *node)
{
    const CpMergeNode *at = node;
    for (size_t i = 0U; i < (size_t)CP_MERGE_LEVELS && at != NULL; ++i) {
        if (at->kind == (uint8_t)CP_NODE_CONTAINER
            && cp_merge_span_is(s, at->word, "path")) {
            copy_line(out, cap, s, at->name);
            return;
        }
        at = at->parent < 0 ? NULL : &s->nodes[at->parent];
    }
}

static const CpMergeSide *side_of(const CpMergeWork *work, size_t index)
{
    const CpMergeSide *const sides[3] = {&work->baseline, &work->current,
                                         &work->proposed};
    return sides[index];
}

static uint64_t hash_side(const CpMergeTriple *at, size_t i, bool position)
{
    if (at->object[i] == NULL) {
        return 0U;
    }
    if (position) {
        return cp_merge_mix(at->object[i]->position, 17U);
    }
    const uint64_t hash = at->node[i] != NULL ? at->node[i]->hash
        : (at->whole ? at->object[i]->hash : 0U);
    return cp_merge_mix(hash, 19U);
}

static void make_id(const CpMergeWork *work, const CpMergeTriple *at,
                    CpMergeItem *item)
{
    static const char digits[] = "0123456789abcdef";
    const bool position = (bool)(item->class_of == CP_MERGE_GEOMETRY);
    uint64_t hash = cp_merge_hash_text(work->file);
    uint64_t object = 0U;
    uint64_t key = 0U;
    for (size_t i = 0U; i < 3U; ++i) {
        object = at->object[i] != NULL ? at->object[i]->id : object;
        key = at->node[i] != NULL ? at->node[i]->key : key;
    }
    hash = cp_merge_mix(hash, object);
    hash = cp_merge_mix(hash, position ? 0U : key);
    hash = cp_merge_mix(hash, (uint64_t)item->source);
    for (size_t i = 0U; i < 3U; ++i) {
        hash = cp_merge_mix(hash, hash_side(at, i, position));
    }
    for (size_t i = 0U; i < (size_t)CP_MERGE_ID_CAP - 1U; ++i) {
        item->id[i] = digits[(hash >> (4U * i)) & 15U];
    }
    item->id[CP_MERGE_ID_CAP - 1] = '\0';
}

static void name_object(const CpMergeSide *s, const CpMergeObject *object,
                        CpMergeItem *item)
{
    if (object->definition) {
        (void)cp_copy(item->object, sizeof item->object, "lib_symbol");
        copy_line(item->reference, sizeof item->reference, s, object->uuid);
        return;
    }
    copy_line(item->object, sizeof item->object, s, object->word);
    if (object->uuid.end != 0U) {
        copy_line(item->uuid, sizeof item->uuid, s, object->uuid);
    }
    if (object->reference.end != 0U) {
        copy_line(item->reference, sizeof item->reference, s,
                  object->reference);
    }
}

/* The part of a long text of one revision that a person must see: the start of
 * its own change, or else that of the other revision. */
static size_t window_of(const Line lines[3], const bool present[3], size_t i)
{
    const size_t context = (size_t)CP_MERGE_TEXT_CAP / 4U;
    const size_t base = present[CP_SIDE_BASELINE] ? (size_t)CP_SIDE_BASELINE
        : (size_t)(CP_SIDE_CURRENT + CP_SIDE_PROPOSED) - i;
    size_t first = present[base] ? first_difference(lines[base], lines[i])
                                 : SIZE_MAX;
    for (size_t k = 0U; k < 3U && first == SIZE_MAX; ++k) {
        first = present[k] ? first_difference(lines[i], lines[k]) : SIZE_MAX;
    }
    return first == SIZE_MAX || first < context ? 0U : first - context;
}

static void show_texts(const CpMergeWork *work, const CpMergeTriple *at,
                       CpMergeItem *item)
{
    char *const texts[3] = {item->baseline, item->current, item->proposed};
    Line lines[3];
    bool present[3];
    for (size_t i = 0U; i < 3U; ++i) {
        const CpMergeSpan none = {0U, 0U};
        const CpMergeObject *object = at->object[i];
        const CpMergeNode *node = object == NULL ? NULL : at->node[i];
        present[i] = (bool)(node != NULL || (object != NULL && at->whole));
        lines[i] = line_of(side_of(work, i), !present[i] ? none
            : (node != NULL ? node->span : object->span));
    }
    for (size_t i = 0U; i < 3U; ++i) {
        if (present[i]) {
            copy_window(texts[i], (size_t)CP_MERGE_TEXT_CAP, lines[i],
                        is_long(lines[i]) ? window_of(lines, present, i)
                                          : 0U);
        }
    }
}

/* The names come from the current file, or else from the proposal. */
static void describe(const CpMergeWork *work, const CpMergeTriple *at,
                     CpMergeItem *item)
{
    static const size_t order[3] = {CP_SIDE_BASELINE, CP_SIDE_PROPOSED,
                                    CP_SIDE_CURRENT};
    (void)cp_copy(item->file, sizeof item->file, work->file);
    for (size_t k = 0U; k < 3U; ++k) {
        const size_t i = order[k];
        const CpMergeSide *s = side_of(work, i);
        const CpMergeObject *object = at->object[i];
        const CpMergeNode *node = at->node[i];
        if (object == NULL) {
            continue;
        }
        name_object(s, object, item);
        if (node != NULL && !at->whole) {
            name_attribute(item->attribute, sizeof item->attribute, s, object,
                           node);
            name_instance(item->instance, sizeof item->instance, s, node);
        }
    }
    show_texts(work, at, item);
}

static CpMergeDecision choose(CpMergeChoices *choices, const char *id)
{
    CpMergeDecision decision = CP_MERGE_UNDECIDED;
    for (size_t i = 0U; choices != NULL && i < choices->count
             && i < (size_t)CP_MERGE_MAX_CHOICES; ++i) {
        if (cp_text_is(choices->items[i].id, id)) {
            choices->items[i].used = true;
            decision = choices->items[i].decision;
        }
    }
    return decision;
}

CpMergeDecision cp_merge_record(CpMergeWork *work, const CpMergeTriple *at,
                                const CpMergeFinding *finding)
{
    CpMergeList *list = work->list;
    size_t *place = &work->places[finding->source];
    if (finding->class_of == CP_MERGE_GEOMETRY && *place < list->count) {
        CpMergeItem *item = &list->items[*place];
        item->position_kept = (bool)(item->position_kept
                                     || finding->position_kept);
        return item->decision;
    }
    if (list->count >= (size_t)CP_MERGE_MAX_ITEMS) {
        list->omitted++;
        return CP_MERGE_UNDECIDED;
    }
    CpMergeItem *item = &list->items[list->count];
    cp_zero_bytes(item, sizeof *item);
    item->source = finding->source;
    item->class_of = finding->class_of;
    item->action = finding->action;
    item->position_kept = finding->position_kept;
    describe(work, at, item);
    make_id(work, at, item);
    item->decision = choose(work->choices, item->id);
    if (finding->class_of == CP_MERGE_GEOMETRY) {
        *place = list->count;
    }
    list->count++;
    return item->decision;
}

void cp_merge_overrule(CpMergeWork *work)
{
    CpMergeList *list = work->list;
    if (list->count > 0U && list->omitted == 0U) {
        list->items[list->count - 1U].overruled = true;
    }
}
