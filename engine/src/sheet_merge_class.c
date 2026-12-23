#include "sheet_merge_internal.h"
#include "text.h"

/* The class of each statement. It says who can decide a change. */

typedef struct {
    const char *word;
    CpMergeClass class_of;
} ClassRow;

/* The class of a complete object. */
static const ClassRow objects[] = {
    {"symbol", CP_MERGE_SYMBOL}, {"sheet", CP_MERGE_SHEET},
    {"wire", CP_MERGE_WIRING}, {"bus", CP_MERGE_WIRING},
    {"bus_entry", CP_MERGE_WIRING}, {"junction", CP_MERGE_WIRING},
    {"no_connect", CP_MERGE_WIRING}, {"label", CP_MERGE_WIRING},
    {"global_label", CP_MERGE_WIRING},
    {"hierarchical_label", CP_MERGE_WIRING},
    {"directive_label", CP_MERGE_WIRING},
    {"netclass_flag", CP_MERGE_WIRING}, {"bus_alias", CP_MERGE_WIRING},
    {"text", CP_MERGE_NOTE}, {"text_box", CP_MERGE_NOTE},
    {"polyline", CP_MERGE_NOTE}, {"rectangle", CP_MERGE_NOTE},
    {"circle", CP_MERGE_NOTE}, {"arc", CP_MERGE_NOTE},
    {"ellipse", CP_MERGE_NOTE}, {"ellipse_arc", CP_MERGE_NOTE},
    {"bezier", CP_MERGE_NOTE}, {"image", CP_MERGE_NOTE},
    {"table", CP_MERGE_NOTE}, {"group", CP_MERGE_NOTE},
    {"title_block", CP_MERGE_NOTE}, {"paper", CP_MERGE_NOTE},
    {"sheet_instances", CP_MERGE_NOTE}, {NULL, CP_MERGE_OTHER}};

static const ClassRow symbols[] = {
    {"lib_id", CP_MERGE_SYMBOL}, {"lib_name", CP_MERGE_SYMBOL},
    {"unit", CP_MERGE_SYMBOL}, {"body_style", CP_MERGE_SYMBOL},
    {"convert", CP_MERGE_SYMBOL}, {"pin", CP_MERGE_SYMBOL},
    {"alternate", CP_MERGE_SYMBOL}, {"dnp", CP_MERGE_FITTED},
    {"exclude_from_sim", CP_MERGE_USE}, {"in_bom", CP_MERGE_USE},
    {"on_board", CP_MERGE_USE}, {"in_pos_files", CP_MERGE_USE},
    {"reference", CP_MERGE_REFERENCE}, {"instances", CP_MERGE_REFERENCE},
    {"project", CP_MERGE_REFERENCE}, {"path", CP_MERGE_REFERENCE},
    {NULL, CP_MERGE_OTHER}};

static const ClassRow sheets[] = {
    {"pin", CP_MERGE_WIRING}, {"dnp", CP_MERGE_FITTED},
    {"exclude_from_sim", CP_MERGE_USE}, {"in_bom", CP_MERGE_USE},
    {"on_board", CP_MERGE_USE}, {"in_pos_files", CP_MERGE_USE},
    {"instances", CP_MERGE_NOTE}, {"project", CP_MERGE_NOTE},
    {"path", CP_MERGE_NOTE}, {"page", CP_MERGE_NOTE}, {NULL, CP_MERGE_OTHER}};

static const ClassRow fields[] = {
    {"Reference", CP_MERGE_REFERENCE}, {"Value", CP_MERGE_VALUE},
    {"Footprint", CP_MERGE_FOOTPRINT}, {"MPN", CP_MERGE_PART_NUMBER},
    {"Manufacturer", CP_MERGE_PART_NUMBER},
    {"Sheetname", CP_MERGE_REFERENCE}, {"Sheet name", CP_MERGE_REFERENCE},
    {"Sheetfile", CP_MERGE_SHEET}, {"Sheet file", CP_MERGE_SHEET},
    {NULL, CP_MERGE_FIELD}};

static const ClassRow places[] = {
    {"at", CP_MERGE_GEOMETRY}, {"pts", CP_MERGE_GEOMETRY},
    {"size", CP_MERGE_GEOMETRY}, {"mirror", CP_MERGE_GEOMETRY},
    {"locked", CP_MERGE_GEOMETRY}, {"effects", CP_MERGE_GEOMETRY},
    {"stroke", CP_MERGE_GEOMETRY}, {"fill", CP_MERGE_GEOMETRY},
    {"color", CP_MERGE_GEOMETRY}, {"diameter", CP_MERGE_GEOMETRY},
    {"length", CP_MERGE_GEOMETRY}, {"margins", CP_MERGE_GEOMETRY},
    {"start", CP_MERGE_GEOMETRY}, {"mid", CP_MERGE_GEOMETRY},
    {"end", CP_MERGE_GEOMETRY}, {"center", CP_MERGE_GEOMETRY},
    {"radius", CP_MERGE_GEOMETRY}, {"scale", CP_MERGE_GEOMETRY},
    {"hide", CP_MERGE_GEOMETRY}, {"show_name", CP_MERGE_GEOMETRY},
    {"do_not_autoplace", CP_MERGE_GEOMETRY},
    {"fields_autoplaced", CP_MERGE_GEOMETRY}, {NULL, CP_MERGE_OTHER}};

static CpMergeClass find_class(const CpMergeSide *s, CpMergeSpan span,
                               const ClassRow *rows)
{
    while (rows->word != NULL && !cp_merge_span_is(s, span, rows->word)) {
        rows++;
    }
    return rows->class_of;
}

static bool is_field(const CpMergeSide *s, const CpMergeNode *node)
{
    return (bool)(node->kind == (uint8_t)CP_NODE_CONTAINER
                  && cp_merge_span_is(s, node->word, "property"));
}

static CpMergeClass field_class(const CpMergeSide *s,
                                const CpMergeObject *object,
                                const CpMergeNode *field)
{
    const CpMergeClass class_of = find_class(s, field->name, fields);
    return class_of == CP_MERGE_VALUE && object->power ? CP_MERGE_WIRING
                                                       : class_of;
}

/* The position of a wire or of a label can change a connection. */
static bool is_connected(const CpMergeSide *s, const CpMergeNode *node)
{
    static const char *const words[] = {"at", "pts", "size"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_merge_span_is(s, node->word, words[i])) {
            return true;
        }
    }
    return false;
}

/* True for a statement of a variant that says nothing electrical: its name,
 * or a field without an electrical meaning. */
static bool is_harmless(const CpMergeSide *s, const CpSexprReader *r,
                        const char *word)
{
    CpSexprToken token;
    CpMergeSpan name;
    if (!cp_text_is(word, "field")) {
        return cp_text_is(word, "name");
    }
    if (cp_merge_child(r, "name", &token) != CP_KLIB_OK) {
        return false;
    }
    name.start = (uint32_t)(r->text - s->text) + (uint32_t)token.start;
    name.end = name.start + (uint32_t)token.len;
    return (bool)!cp_merge_is_electrical(find_class(s, name, fields));
}

/* A variant can have another fitted state, use or value of the part. An
 * unknown statement of it can be electrical too. */
static CpMergeClass variant_class(const CpMergeSide *s,
                                  const CpMergeNode *node)
{
    CpSexprReader r;
    CpSexprToken token;
    char word[CP_WALK_WORD_CAP];
    const size_t length = node->span.end - node->span.start;
    if (!cp_sexpr_reader_init(&r, &s->text[node->span.start], length, length)
        || cp_walk_next(&r, &token) != CP_KLIB_OK
        || cp_walk_next(&r, &token) != CP_KLIB_OK) {
        return CP_MERGE_USE;
    }
    for (size_t i = 0U; i < length; ++i) {
        const CpKlibStatus status = cp_walk_child(&r, word);
        if (status == CP_KLIB_END) {
            return CP_MERGE_FIELD;
        }
        if (status != CP_KLIB_OK || !is_harmless(s, &r, word)
            || cp_walk_skip(&r, 2U) != CP_KLIB_OK) {
            break;
        }
    }
    return CP_MERGE_USE;
}

static CpMergeClass node_class(const CpMergeSide *s,
                               const CpMergeObject *object, CpMergeNode *node)
{
    const CpMergeClass whole = (CpMergeClass)object->class_of;
    const CpMergeNode *parent = node->parent < 0 ? NULL
        : &s->nodes[node->parent];
    if (is_field(s, node)) {
        return field_class(s, object, node);
    }
    if (parent != NULL && is_field(s, parent)) {
        return node->kind == (uint8_t)CP_NODE_WORDS
            ? field_class(s, object, parent) : CP_MERGE_GEOMETRY;
    }
    if (node->kind == (uint8_t)CP_NODE_WORDS) {
        return whole == CP_MERGE_SHEET ? CP_MERGE_WIRING : whole;
    }
    if (parent != NULL && cp_merge_span_is(s, node->word, "variant")) {
        return variant_class(s, node);
    }
    if (find_class(s, node->word, places) == CP_MERGE_GEOMETRY) {
        node->place = (bool)(whole == CP_MERGE_WIRING
                             && is_connected(s, node));
        return node->place ? CP_MERGE_WIRING : CP_MERGE_GEOMETRY;
    }
    if (whole == CP_MERGE_SYMBOL || object->power) {
        return find_class(s, node->word, symbols);
    }
    return whole == CP_MERGE_SHEET ? find_class(s, node->word, sheets) : whole;
}

/* KiCad makes this field of a global label from the other sheets. */
static bool is_made_by_kicad(const CpMergeSide *s, const CpMergeNode *node)
{
    return (bool)(is_field(s, node)
                  && (cp_merge_span_is(s, node->name, "Intersheetrefs")
                      || cp_merge_span_is(s, node->name,
                                          "Intersheet References")));
}

/* The first word of a statement after its keyword. */
static bool first_word(const CpMergeSide *s, const CpMergeNode *node,
                       CpMergeSpan *span, uint64_t *hash)
{
    CpSexprReader r;
    CpSexprToken token;
    const uint32_t from = node->kind == (uint8_t)CP_NODE_WORDS
        ? node->span.start : node->word.end;
    if (node->span.end <= from
        || !cp_sexpr_reader_init(&r, &s->text[from], node->span.end - from,
                                 4U)
        || !cp_sexpr_reader_next(&r, &token)
        || (token.kind != CP_SEXPR_TOKEN_ATOM
            && token.kind != CP_SEXPR_TOKEN_STRING)) {
        return false;
    }
    span->start = from + (uint32_t)token.start;
    span->end = span->start + (uint32_t)token.len;
    *hash = cp_merge_hash_word(r.text, &token);
    return true;
}

static bool starts_with(const CpMergeSide *s, CpMergeSpan span,
                        const char *text)
{
    size_t i = 0U;
    while (text[i] != '\0' && span.start + i < span.end
           && s->text[span.start + i] == text[i]) {
        i++;
    }
    return (bool)(text[i] == '\0');
}

static void inspect_statement(CpMergeSide *s, CpMergeObject *object,
                              const CpMergeNode *node)
{
    CpMergeSpan span = {0U, 0U};
    uint64_t hash = 0U;
    const bool name = cp_merge_span_is(s, node->word, "lib_name");
    const bool identity = cp_merge_span_is(s, node->word, "lib_id");
    if ((!name && !identity) || !first_word(s, node, &span, &hash)) {
        return;
    }
    if (name) {
        object->library_name = hash;
        return;
    }
    object->library = hash;
    object->power = (bool)(object->power || starts_with(s, span, "power:"));
}

/* The instances have the reference. The field shows only one of them. */
static void inspect_reference(CpMergeSide *s, CpMergeObject *object,
                              const CpMergeNode *node)
{
    const CpMergeNode *parent = node->parent < 0 ? NULL
        : &s->nodes[node->parent];
    CpMergeSpan span = {0U, 0U};
    uint64_t hash = 0U;
    if (parent == NULL || !first_word(s, node, &span, &hash)) {
        return;
    }
    const bool instance = (bool)(node->kind == (uint8_t)CP_NODE_GROUP
        && cp_merge_span_is(s, node->word, "reference"));
    const bool field = (bool)(node->kind == (uint8_t)CP_NODE_WORDS
        && is_field(s, parent)
        && find_class(s, parent->name, fields) == CP_MERGE_REFERENCE);
    if (!object->instanced && (instance || field)) {
        object->reference = span;
        object->instanced = instance;
        object->power = (bool)(object->power || starts_with(s, span, "#"));
    }
}

static bool is_empty_text(const CpMergeSide *s, const CpMergeNode *node)
{
    CpMergeSpan span = {0U, 0U};
    uint64_t hash = 0U;
    return (bool)(first_word(s, node, &span, &hash)
                  && (span.start == span.end
                      || cp_merge_span_is(s, span, "~")));
}

/* A field without a text is equal to a missing field. A tilde is the empty
 * text of earlier KiCad versions. */
static void hide_values(CpMergeSide *s, const CpMergeObject *object,
                        CpMergeNode *node)
{
    const CpMergeNode *parent = node->parent < 0 ? NULL
        : &s->nodes[node->parent];
    if (parent == NULL
        && node->kind == (uint8_t)CP_NODE_WORDS
        && cp_merge_span_is(s, object->word, "embedded_fonts")
        && cp_merge_span_is(s, node->span, "no")) {
        node->hash = 0U;
    }
    if (parent == NULL || !is_field(s, parent)) {
        return;
    }
    if (is_made_by_kicad(s, parent)) {
        node->hash = 0U;
    } else if (node->kind == (uint8_t)CP_NODE_WORDS) {
        node->hash = is_empty_text(s, node) ? 0U : node->hash;
        node->silent = (bool)(object->instanced
            && object->class_of != (uint8_t)CP_MERGE_SHEET
            && cp_merge_span_is(s, parent->name, "Reference"));
    }
}

static void add_sums(CpMergeSide *s, CpMergeObject *object,
                     CpMergeNode *node)
{
    CpMergeNode *parent = node->parent < 0 ? NULL : &s->nodes[node->parent];
    const bool leaf = (bool)(node->kind != (uint8_t)CP_NODE_CONTAINER);
    const bool place = (bool)(node->place
        || node->class_of == (uint8_t)CP_MERGE_GEOMETRY);
    if (leaf) {
        node->essence = place ? 0U : node->hash;
    } else if (is_field(s, node) && node->essence == 0U) {
        node->hash = 0U;
    }
    const uint64_t hash = node->hash == 0U ? 0U
        : cp_merge_mix(node->key, node->hash);
    const uint64_t essence = node->essence == 0U ? 0U
        : cp_merge_mix(node->key, node->essence);
    object->position += leaf && place ? hash : 0U;
    if (parent != NULL) {
        parent->hash += hash;
        parent->essence += essence;
        parent->silent = (bool)(parent->silent || node->silent);
    } else {
        object->hash += hash;
        object->essence += node->silent ? 0U : essence;
    }
}

void cp_merge_classify(CpMergeSide *s, CpMergeObject *object)
{
    const size_t end = (size_t)object->first + (size_t)object->count;
    object->class_of = object->definition ? (uint8_t)CP_MERGE_DEFINITION
        : (uint8_t)find_class(s, object->word, objects);
    if (object->definition) {
        CpMergeNode *node = &s->nodes[object->first];
        node->class_of = object->class_of;
        node->essence = node->hash;
        object->hash = node->hash;
        object->essence = node->hash;
        return;
    }
    for (size_t i = object->first; i < end; ++i) {
        const CpMergeNode *node = &s->nodes[i];
        if (node->parent < 0 && object->class_of == (uint8_t)CP_MERGE_SYMBOL) {
            inspect_statement(s, object, node);
        }
        inspect_reference(s, object, node);
        object->locked = (bool)(object->locked
            || (node->parent < 0 && node->hash != 0U
                && cp_merge_span_is(s, node->word, "locked")));
    }
    object->power = (bool)(object->power
        && object->class_of == (uint8_t)CP_MERGE_SYMBOL);
    if (object->power) {
        object->class_of = (uint8_t)CP_MERGE_WIRING;
    }
    for (size_t i = object->first; i < end; ++i) {
        CpMergeNode *node = &s->nodes[i];
        node->class_of = (uint8_t)node_class(s, object, node);
        hide_values(s, object, node);
    }
    for (size_t i = end; i > (size_t)object->first; --i) {
        add_sums(s, object, &s->nodes[i - 1U]);
    }
    object->essence += object->kind;
}

/* Weights */

static uint64_t weigh_one(const CpMergeObject *object, const CpMergeNode *node)
{
    const uint64_t bind = cp_merge_mix(object->bind, node->path);
    return cp_merge_mix(bind, node->raw + (uint64_t)node->kind);
}

uint64_t cp_merge_node_weight(const CpMergeSide *s,
                              const CpMergeObject *object, size_t index)
{
    const size_t end = cp_merge_after(s, object, index);
    uint64_t sum = 0U;
    for (size_t i = index; i < end; ++i) {
        sum += weigh_one(object, &s->nodes[i]);
    }
    return sum;
}

uint64_t cp_merge_object_weight(const CpMergeSide *s,
                                const CpMergeObject *object)
{
    const size_t end = (size_t)object->first + (size_t)object->count;
    uint64_t sum = cp_merge_mix(object->bind, 13U);
    for (size_t i = object->first; i < end; ++i) {
        sum += weigh_one(object, &s->nodes[i]);
    }
    return sum;
}

uint64_t cp_merge_weigh(const CpMergeSide *s)
{
    uint64_t sum = 0U;
    for (size_t i = 0U; i < s->object_count; ++i) {
        sum += cp_merge_object_weight(s, &s->objects[i]);
    }
    return sum;
}
