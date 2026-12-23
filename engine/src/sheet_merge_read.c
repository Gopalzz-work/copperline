#include "index_sort.h"
#include "sheet_merge_internal.h"
#include "text.h"

/* The open container of the reader. */
typedef struct {
    int node;
    uint64_t key;
    uint64_t path;
    bool words;
    CpMergeSpan span;
    uint64_t hash;
} Level;

typedef struct {
    CpMergeSide *side;
    CpMergeObject *object;
    Level levels[CP_MERGE_LEVELS];
    size_t used;
} Parser;

bool cp_merge_span_is(const CpMergeSide *side, CpMergeSpan span,
                      const char *word)
{
    size_t i = 0U;
    while (span.start + i < span.end && word[i] != '\0'
           && side->text[span.start + i] == word[i]) {
        i++;
    }
    return (bool)(span.start + i == span.end && word[i] == '\0');
}

static CpMergeSpan token_span(const CpSexprToken *token)
{
    const CpMergeSpan span = {(uint32_t)token->start,
                              (uint32_t)(token->start + token->len)};
    return span;
}

/* A string token has no quotation marks in its span, but the text has. */
static CpMergeSpan whole_token(const CpSexprToken *token)
{
    const uint32_t quote = token->kind == CP_SEXPR_TOKEN_STRING ? 1U : 0U;
    CpMergeSpan span = token_span(token);
    span.start -= quote;
    span.end += quote;
    return span;
}

static CpKlibStatus next_word(CpSexprReader *r, CpSexprToken *token)
{
    const CpKlibStatus status = cp_walk_next(r, token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    return token->kind == CP_SEXPR_TOKEN_ATOM
        || token->kind == CP_SEXPR_TOKEN_STRING ? CP_KLIB_OK
                                                : CP_KLIB_MALFORMED;
}

/* Nodes */

/* A repeated statement gets another key by its place in the container. */
static void name_node(const Parser *p, CpMergeNode *node, uint64_t name)
{
    const Level *top = &p->levels[p->used - 1U];
    node->parent = top->node;
    node->path = cp_merge_mix(top->path, name);
    node->key = cp_merge_mix(top->key, name);
    for (size_t i = (size_t)(node - p->side->nodes);
         i > (size_t)p->object->first; --i) {
        const CpMergeNode *other = &p->side->nodes[i - 1U];
        if (other->parent == node->parent && other->path == node->path) {
            node->ordinal = other->ordinal + 1U;
            node->key = cp_merge_mix(node->key, node->ordinal);
            return;
        }
    }
}

static int add_node(Parser *p, CpMergeNodeKind kind, uint64_t name, // NOLINT(bugprone-easily-swappable-parameters)
                    CpMergeSpan word)
{
    CpMergeSide *s = p->side;
    if (s->node_count >= (size_t)CP_MERGE_MAX_ATTRIBUTES
        || p->object->count >= (uint32_t)CP_MERGE_OBJECT_ATTRIBUTES) {
        return CP_MERGE_NO_NODE;
    }
    const size_t at = s->node_count;
    CpMergeNode *node = &s->nodes[at];
    cp_zero_bytes(node, sizeof *node);
    node->kind = (uint8_t)kind;
    node->word = word;
    name_node(p, node, name);
    s->node_count++;
    p->object->count++;
    return (int)at;
}

/* The words before the first group become one node. */
static CpKlibStatus end_words(Parser *p)
{
    Level *top = &p->levels[p->used - 1U];
    if (top->words) {
        return CP_KLIB_OK;
    }
    top->words = true;
    if (top->span.end == 0U) {
        return CP_KLIB_OK;
    }
    const int index = add_node(p, CP_NODE_WORDS, 3U, top->span);
    if (index < 0) {
        return CP_KLIB_LIMIT;
    }
    CpMergeNode *node = &p->side->nodes[index];
    node->span = top->span;
    node->hash = top->hash;
    node->raw = top->hash;
    return CP_KLIB_OK;
}

/* KiCad writes no word after a group. */
static CpKlibStatus add_word(Parser *p, const CpSexprToken *token)
{
    Level *top = &p->levels[p->used - 1U];
    const CpMergeSpan span = whole_token(token);
    if (top->words) {
        return CP_KLIB_MALFORMED;
    }
    if (top->span.end == 0U) {
        top->span.start = span.start;
        top->hash = 7U;
    }
    top->span.end = span.end;
    top->hash = cp_merge_mix(top->hash,
        cp_merge_hash_word(p->side->reader.text, token));
    if (top->node >= 0) {
        p->side->nodes[top->node].words_end = span.end;
    } else {
        p->object->words_end = span.end;
    }
    return CP_KLIB_OK;
}

/* Containers */

typedef enum {
    NAME_NONE = 0,
    NAME_FIRST = 1,
    NAME_FIELD = 2,
    NAME_UUID = 3
} NameKind;

static bool in_instances(const Parser *p)
{
    const CpMergeNode *node = &p->side->nodes[p->levels[1].node];
    return cp_merge_span_is(p->side, node->word, "instances");
}

static bool is_container(const Parser *p, const CpSexprToken *word,
                         NameKind *name)
{
    static const struct {
        const char *word;
        size_t level;
        NameKind name;
    } known[] = {{"property", 1U, NAME_FIELD}, {"pin", 1U, NAME_FIRST},
                 {"instances", 1U, NAME_NONE}, {"project", 2U, NAME_FIRST},
                 {"path", 3U, NAME_FIRST}};
    const CpSexprReader *r = &p->side->reader;
    for (size_t i = 0U; i < sizeof known / sizeof known[0]; ++i) {
        if (p->used == known[i].level
            && cp_sexpr_token_is(r, word, known[i].word)) {
            const bool sheet_pin = (bool)(i == 1U
                && cp_merge_span_is(p->side, p->object->word, "sheet"));
            *name = sheet_pin ? NAME_UUID : known[i].name;
            return (bool)(known[i].level == 1U || in_instances(p));
        }
    }
    return false;
}

CpKlibStatus cp_merge_child(const CpSexprReader *reader, const char *keyword,
                            CpSexprToken *token)
{
    CpSexprReader probe = *reader;
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = probe.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < probe.max_tokens; ++i) {
        status = cp_walk_child(&probe, word);
        if (status != CP_KLIB_OK || cp_text_is(word, keyword)) {
            break;
        }
        status = cp_walk_skip(&probe, depth + 1U);
        if (status != CP_KLIB_OK) {
            break;
        }
    }
    return status == CP_KLIB_OK ? next_word(&probe, token) : status;
}

/* The UUID of a sheet pin comes after its name. */
static CpKlibStatus find_uuid(const CpSexprReader *reader, CpSexprToken *token)
{
    CpSexprReader probe = *reader;
    const CpKlibStatus status = cp_merge_child(reader, "uuid", token);
    return status == CP_KLIB_END ? next_word(&probe, token) : status;
}

static CpKlibStatus read_name(Parser *p, NameKind kind, CpSexprToken *token)
{
    CpSexprReader *r = &p->side->reader;
    if (kind == NAME_UUID) {
        return find_uuid(r, token);
    }
    CpKlibStatus status = next_word(r, token);
    if (status == CP_KLIB_OK && kind == NAME_FIELD
        && cp_sexpr_token_is(r, token, "private")) {
        status = next_word(r, token);
    }
    return status;
}

static CpKlibStatus open_container(Parser *p, const CpSexprToken *word,
                                   NameKind kind, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSexprReader *r = &p->side->reader;
    CpSexprToken name = {CP_SEXPR_TOKEN_EOF, 0U, 0U};
    uint64_t key = cp_merge_hash_word(r->text, word);
    CpMergeSpan words_end = token_span(word);
    if (kind != NAME_NONE) {
        const CpKlibStatus status = read_name(p, kind, &name);
        if (status != CP_KLIB_OK) {
            return status;
        }
        key = cp_merge_mix(key, cp_merge_hash_word(r->text, &name));
        words_end = kind == NAME_UUID ? words_end : whole_token(&name);
    }
    if (p->used >= (size_t)CP_MERGE_LEVELS) {
        return CP_KLIB_LIMIT;
    }
    const int index = add_node(p, CP_NODE_CONTAINER, key, token_span(word));
    if (index < 0) {
        return CP_KLIB_LIMIT;
    }
    CpMergeNode *node = &p->side->nodes[index];
    /* An object has one list of instances. */
    if (node->ordinal > 0U
        && cp_merge_span_is(p->side, node->word, "instances")) {
        return CP_KLIB_MALFORMED;
    }
    node->name = token_span(&name);
    node->span.start = (uint32_t)start;
    node->words_end = words_end.end;
    Level *level = &p->levels[p->used];
    cp_zero_bytes(level, sizeof *level);
    level->node = index;
    level->key = node->key;
    level->path = node->path;
    p->used++;
    return CP_KLIB_OK;
}

/* A comment of the title block has a number, and a variant of an instance has
 * a name. Another repeated statement is known by its place. */
static uint64_t group_key(const CpSexprReader *r, const CpSexprToken *word,
                          CpMergeSpan *name)
{
    const uint64_t key = cp_merge_hash_word(r->text, word);
    CpSexprReader probe = *r;
    CpSexprToken token;
    if (cp_sexpr_token_is(r, word, "comment")) {
        return next_word(&probe, &token) != CP_KLIB_OK ? key
            : cp_merge_mix(key, cp_merge_hash_word(r->text, &token));
    }
    if (cp_sexpr_token_is(r, word, "variant")
        && cp_merge_child(r, "name", &token) == CP_KLIB_OK) {
        *name = token_span(&token);
        return cp_merge_mix(key, cp_merge_hash_word(r->text, &token));
    }
    return key;
}

/* A statement without nodes. */
static CpKlibStatus read_group(Parser *p, const CpSexprToken *word,
                               size_t start)
{
    CpSexprReader *r = &p->side->reader;
    CpMergeSpan known = {0U, 0U};
    const uint64_t name = cp_merge_hash_word(r->text, word);
    const uint64_t key = group_key(r, word, &known);
    const int index = add_node(p, CP_NODE_GROUP, key, token_span(word));
    if (index < 0) {
        return CP_KLIB_LIMIT;
    }
    CpMergeNode *node = &p->side->nodes[index];
    node->name = known;
    node->span.start = (uint32_t)start;
    const CpKlibStatus status = cp_merge_hash_group(r, name, &node->hash,
                                                    &node->raw);
    /* A variant has only what is different from its symbol, so "(dnp no)" in
     * it is not a default. */
    node->hash = known.end != 0U ? node->raw : node->hash;
    node->span.end = (uint32_t)r->pos;
    return status;
}

static CpKlibStatus read_uuid(Parser *p)
{
    CpSexprReader *r = &p->side->reader;
    CpSexprToken token;
    const unsigned depth = r->depth;
    const CpKlibStatus status = next_word(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (token.len >= (size_t)CP_UUID_CAP || token.len == 0U) {
        return CP_KLIB_MALFORMED;
    }
    if (p->used == 1U && p->object->named) {
        return CP_KLIB_MALFORMED;
    }
    if (p->used == 1U) {
        p->object->uuid = token_span(&token);
        p->object->unique = cp_merge_hash_word(r->text, &token);
        p->object->named = true;
    }
    return cp_walk_skip(r, depth);
}

static CpKlibStatus open_group(Parser *p, size_t start)
{
    CpSexprReader *r = &p->side->reader;
    CpSexprToken word = {CP_SEXPR_TOKEN_EOF, 0U, 0U};
    NameKind name = NAME_NONE;
    CpKlibStatus status = end_words(p);
    if (status == CP_KLIB_OK) {
        status = cp_walk_next(r, &word);
    }
    if (status != CP_KLIB_OK || word.kind != CP_SEXPR_TOKEN_ATOM) {
        return status == CP_KLIB_OK ? CP_KLIB_MALFORMED : status;
    }
    /* The UUID of a pin says nothing to a person, and KiCad adds it. */
    if (cp_sexpr_token_is(r, &word, "uuid") && p->used <= 2U) {
        return read_uuid(p);
    }
    return is_container(p, &word, &name)
        ? open_container(p, &word, name, start) : read_group(p, &word, start);
}

static CpKlibStatus close_group(Parser *p)
{
    const CpKlibStatus status = end_words(p);
    p->used--;
    if (p->used > 0U) {
        p->side->nodes[p->levels[p->used].node].span.end =
            (uint32_t)p->side->reader.pos;
    }
    return status;
}

/* Objects */

static CpMergeObject *add_object(CpMergeSide *s, const CpSexprToken *word,
                                 size_t start)
{
    if (s->object_count >= (size_t)CP_MERGE_MAX_OBJECTS) {
        return NULL;
    }
    CpMergeObject *object = &s->objects[s->object_count];
    cp_zero_bytes(object, sizeof *object);
    object->word = token_span(word);
    object->span.start = (uint32_t)start;
    object->first = (uint32_t)s->node_count;
    object->words_end = object->word.end;
    s->object_count++;
    return object;
}

static CpKlibStatus read_part(Parser *p)
{
    CpSexprToken token;
    const CpKlibStatus status = cp_walk_next(&p->side->reader, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (token.kind == CP_SEXPR_TOKEN_OPEN) {
        return open_group(p, token.start);
    }
    return token.kind == CP_SEXPR_TOKEN_CLOSE ? close_group(p)
                                              : add_word(p, &token);
}

static CpKlibStatus read_nodes(Parser *p)
{
    const size_t max_tokens = p->side->reader.max_tokens;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i <= max_tokens && status == CP_KLIB_OK; ++i) {
        status = read_part(p);
        if (p->used == 0U) {
            return status;
        }
    }
    return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
}

/* A statement about the complete file has its word as its identity. The merge
 * does not change the first four. */
static size_t header_of(const CpMergeSide *s, const CpSexprToken *word)
{
    static const char *const words[] = {"version", "generator",
        "generator_version", "uuid", "paper", "title_block", "sheet_instances",
        "symbol_instances", "embedded_fonts", "embedded_files"};
    size_t i = 0U;
    while (i < sizeof words / sizeof words[0]
           && !cp_sexpr_token_is(&s->reader, word, words[i])) {
        i++;
    }
    return i < sizeof words / sizeof words[0] ? i : SIZE_MAX;
}

static void name_object(CpMergeSide *s, CpMergeObject *object,
                        const CpSexprToken *word)
{
    const uint64_t kind = cp_merge_hash_word(s->text, word);
    const size_t header = header_of(s, word);
    if (header != SIZE_MAX) {
        object->id = cp_merge_mix(kind, 5U);
        object->unique = 0U;
        object->named = true;
        object->ignored = (bool)(header < 4U);
    } else if (cp_sexpr_token_is(&s->reader, word, "bus_alias")
               && object->count > 0U) {
        object->id = cp_merge_mix(kind, s->nodes[object->first].hash);
        object->named = true;
    } else {
        object->id = cp_merge_mix(object->unique, 8U);
    }
    object->kind = kind;
    object->bind = cp_merge_mix(object->id, kind);
}

static void sort_nodes(CpMergeSide *s, const CpMergeObject *object);

static CpKlibStatus read_object(CpMergeSide *s, const CpSexprToken *word,
                                size_t start)
{
    Parser p;
    cp_zero_bytes(&p, sizeof p);
    p.side = s;
    p.object = add_object(s, word, start);
    p.used = 1U;
    p.levels[0].node = CP_MERGE_NO_NODE;
    if (p.object == NULL) {
        return CP_KLIB_LIMIT;
    }
    if (word->kind != CP_SEXPR_TOKEN_ATOM) {
        return CP_KLIB_MALFORMED;
    }
    const CpKlibStatus status = read_nodes(&p);
    p.object->span.end = (uint32_t)s->reader.pos;
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (cp_sexpr_token_is(&s->reader, word, "uuid") && p.object->count > 0U) {
        s->file_uuid = s->nodes[p.object->first].span;
    }
    if (cp_sexpr_token_is(&s->reader, word, "version")
        && p.object->count > 0U) {
        s->version = s->nodes[p.object->first].span;
    }
    name_object(s, p.object, word);
    cp_merge_classify(s, p.object);
    sort_nodes(s, p.object);
    return CP_KLIB_OK;
}

/* One node has the complete definition. */
static CpKlibStatus read_definition(CpMergeSide *s, const CpSexprToken *word,
                                    size_t start)
{
    Parser p;
    CpSexprToken name;
    cp_zero_bytes(&p, sizeof p);
    p.side = s;
    p.object = add_object(s, word, start);
    p.used = 1U;
    p.levels[0].node = CP_MERGE_NO_NODE;
    if (p.object == NULL) {
        return CP_KLIB_LIMIT;
    }
    CpSexprReader probe = s->reader;
    CpKlibStatus status = next_word(&probe, &name);
    if (status == CP_KLIB_OK) {
        status = read_group(&p, word, start);
    }
    if (status != CP_KLIB_OK) {
        return status;
    }
    p.object->span.end = (uint32_t)s->reader.pos;
    p.object->uuid = token_span(&name);
    p.object->library = cp_merge_hash_word(s->text, &name);
    p.object->id = cp_merge_mix(p.object->library, 6U);
    p.object->bind = p.object->id;
    p.object->named = true;
    p.object->definition = true;
    cp_merge_classify(s, p.object);
    sort_nodes(s, p.object);
    return CP_KLIB_OK;
}

static CpKlibStatus read_definitions(CpMergeSide *s, size_t start)
{
    CpSexprReader *r = &s->reader;
    if (s->library.end != 0U) {
        return CP_KLIB_MALFORMED;
    }
    for (size_t i = 0U; i <= r->max_tokens; ++i) {
        CpSexprToken token;
        CpSexprToken word;
        CpKlibStatus status = cp_walk_next(r, &token);
        if (status == CP_KLIB_OK && token.kind == CP_SEXPR_TOKEN_CLOSE) {
            s->library.start = (uint32_t)start;
            s->library.end = (uint32_t)r->pos;
            return CP_KLIB_OK;
        }
        if (status != CP_KLIB_OK || token.kind != CP_SEXPR_TOKEN_OPEN) {
            return status == CP_KLIB_OK ? CP_KLIB_MALFORMED : status;
        }
        status = cp_walk_next(r, &word);
        if (status == CP_KLIB_OK) {
            status = cp_sexpr_token_is(r, &word, "symbol")
                ? read_definition(s, &word, token.start) : CP_KLIB_MALFORMED;
        }
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_LIMIT;
}

static CpKlibStatus read_root(CpMergeSide *s)
{
    CpSexprReader *r = &s->reader;
    for (size_t i = 0U; i <= r->max_tokens; ++i) {
        CpSexprToken token;
        CpSexprToken word;
        CpKlibStatus status = cp_walk_next(r, &token);
        if (status == CP_KLIB_OK && token.kind == CP_SEXPR_TOKEN_CLOSE) {
            s->close = token.start;
            return cp_walk_close(r);
        }
        if (status != CP_KLIB_OK || token.kind != CP_SEXPR_TOKEN_OPEN) {
            return status == CP_KLIB_OK ? CP_KLIB_MALFORMED : status;
        }
        status = cp_walk_next(r, &word);
        if (status == CP_KLIB_OK) {
            status = cp_sexpr_token_is(r, &word, "lib_symbols")
                ? read_definitions(s, token.start)
                : read_object(s, &word, token.start);
        }
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_LIMIT;
}

/* Orders */

static int compare_hash(uint64_t left, uint64_t right)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

static int compare_index(size_t left, size_t right)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

static int order_key(const void *context, size_t left, size_t right)
{
    const CpMergeSide *s = context;
    const int order = compare_hash(s->nodes[left].key, s->nodes[right].key);
    return order != 0 ? order : compare_index(left, right);
}

static void sort_nodes(CpMergeSide *s, const CpMergeObject *object)
{
    for (size_t i = 0U; i < (size_t)object->count; ++i) {
        s->by_key[(size_t)object->first + i] = (size_t)object->first + i;
    }
    cp_index_sort(&s->by_key[object->first], object->count, order_key, s);
}

int cp_merge_find_node(const CpMergeSide *s, const CpMergeObject *object,
                       uint64_t key)
{
    size_t low = object->first;
    const size_t end = low + (size_t)object->count;
    size_t high = end;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (s->nodes[s->by_key[middle]].key < key) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < end && s->nodes[s->by_key[low]].key == key
        ? (int)s->by_key[low] : CP_MERGE_NO_NODE;
}

size_t cp_merge_after(const CpMergeSide *s, const CpMergeObject *object,
                      size_t index)
{
    const size_t end = (size_t)object->first + (size_t)object->count;
    size_t next = index + 1U;
    while (next < end && s->nodes[next].span.start < s->nodes[index].span.end) {
        next++;
    }
    return next;
}

static int order_unique(const void *context, size_t left, size_t right)
{
    const CpMergeSide *s = context;
    return compare_hash(s->objects[left].unique, s->objects[right].unique);
}

static int order_id(const void *context, size_t left, size_t right)
{
    const CpMergeSide *s = context;
    const int order = compare_hash(s->objects[left].id, s->objects[right].id);
    return order != 0 ? order : compare_index(left, right);
}

static uint64_t content_of(const CpMergeObject *object)
{
    return cp_merge_mix(object->kind, object->hash);
}

static int order_content(const void *context, size_t left, size_t right)
{
    const CpMergeSide *s = context;
    const int order = compare_hash(content_of(&s->objects[left]),
                                   content_of(&s->objects[right]));
    return order != 0 ? order : compare_index(left, right);
}

/* Equal objects without a UUID get a number. */
static void name_alike(CpMergeSide *s)
{
    uint64_t last = 0U;
    uint64_t number = 0U;
    cp_index_order(s->alike, s->object_count, order_content, s);
    for (size_t i = 0U; i < s->object_count; ++i) {
        CpMergeObject *object = &s->objects[s->alike[i]];
        const uint64_t content = content_of(object);
        if (object->named) {
            continue;
        }
        number = content == last ? number + 1U : 0U;
        last = content;
        object->id = cp_merge_mix(content, number + 11U);
        object->bind = content;
    }
}

void cp_merge_sort(CpMergeSide *s)
{
    cp_index_order(s->order, s->object_count, order_id, s);
    s->ambiguous = false;
    for (size_t i = 1U; i < s->object_count; ++i) {
        s->ambiguous = (bool)(s->ambiguous
            || s->objects[s->order[i - 1U]].id == s->objects[s->order[i]].id);
    }
}

int cp_merge_find(const CpMergeSide *s, uint64_t id)
{
    size_t low = 0U;
    size_t high = s->object_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (s->objects[s->order[middle]].id < id) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < s->object_count && s->objects[s->order[low]].id == id
        ? (int)s->order[low] : CP_MERGE_NO_NODE;
}

/* Both orders have equal content in one run, so one pass finds the partners. */
void cp_merge_adopt(CpMergeSide *s, const CpMergeSide *current)
{
    size_t k = 0U;
    for (size_t i = 0U; i < s->object_count; ++i) {
        CpMergeObject *object = &s->objects[s->alike[i]];
        const uint64_t content = content_of(object);
        if (object->named || cp_merge_find(current, object->id) >= 0) {
            continue;
        }
        while (k < current->object_count
               && content_of(&current->objects[current->alike[k]])
                   < content) {
            k++;
        }
        while (k < current->object_count
               && content_of(&current->objects[current->alike[k]])
                   == content
               && cp_merge_find(s, current->objects[current->alike[k]].id)
                   >= 0) {
            k++;
        }
        if (k < current->object_count
            && content_of(&current->objects[current->alike[k]])
                == content) {
            object->id = current->objects[current->alike[k]].id;
            k++;
        }
    }
    cp_merge_sort(s);
}

/* Two objects with one UUID have no clear partner in another revision. */
static bool has_repeated_uuid(CpMergeSide *s)
{
    cp_index_order(s->order, s->object_count, order_unique, s);
    for (size_t i = 1U; i < s->object_count; ++i) {
        const uint64_t unique = s->objects[s->order[i]].unique;
        if (unique != 0U && unique == s->objects[s->order[i - 1U]].unique) {
            return true;
        }
    }
    return false;
}

CpKlibStatus cp_merge_read(CpMergeSide *s, const char *text, size_t length)
{
    CpSexprToken token;
    s->text = text;
    s->length = length;
    s->node_count = 0U;
    s->object_count = 0U;
    s->library = (CpMergeSpan){0U, 0U};
    s->file_uuid = s->library;
    s->version = s->library;
    s->close = 0U;
    s->returns = false;
    s->ambiguous = false;
    if (length == 0U) {
        return CP_KLIB_OK;
    }
    if (length > (size_t)CP_MAX_SHEET_BYTES) {
        return CP_KLIB_LIMIT;
    }
    if (!cp_sexpr_reader_init(&s->reader, text, length,
                              (size_t)CP_MAX_SHEET_TOKENS)) {
        return CP_KLIB_MALFORMED;
    }
    CpKlibStatus status = cp_walk_next(&s->reader, &token);
    if (status == CP_KLIB_OK && token.kind == CP_SEXPR_TOKEN_OPEN) {
        status = cp_walk_next(&s->reader, &token);
    }
    if (status != CP_KLIB_OK
        || !cp_sexpr_token_is(&s->reader, &token, "kicad_sch")) {
        return status == CP_KLIB_OK ? CP_KLIB_MALFORMED : status;
    }
    status = read_root(s);
    if (status != CP_KLIB_OK) {
        return status;
    }
    for (size_t i = 0U; i < length && text[i] != '\n'; ++i) {
        s->returns = (bool)(text[i] == '\r');
    }
    name_alike(s);
    const bool repeated = has_repeated_uuid(s);
    cp_merge_sort(s);
    s->ambiguous = (bool)(s->ambiguous || repeated);
    return CP_KLIB_OK;
}
