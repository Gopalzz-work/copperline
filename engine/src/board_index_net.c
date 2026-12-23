#include "board_index_build.h"

/* The nets come from the records, because current boards have no list of
 * nets. The table is a hash table with the position of a net plus 1. It has at
 * least two times as many entries as there can be nets. */

static uint32_t hash_byte(uint32_t hash, int c)
{
    return (hash ^ (uint32_t)c) * 16777619U;
}

static const uint32_t hash_start = 2166136261U;

/* Find the net with this name, or add it. */
static uint32_t intern(CpBoardIndex *index, CpBoardText name)
{
    static const CpBoardNet empty = {0};
    CpBoardCursor cursor = cp_board_text_open(index, name);
    uint32_t hash = hash_start;
    uint32_t mask = index->net_table_size - 1U;
    for (int c = cp_board_text_next(&cursor); c >= 0; c = cp_board_text_next(&cursor)) {
        hash = hash_byte(hash, c);
    }
    for (uint32_t step = 0U; step <= mask; ++step) {
        uint32_t slot = (hash + step) & mask;
        uint32_t entry = index->net_table[slot];
        if (entry != 0U && cp_board_text_equal(index, index->nets[entry - 1U].name, name)) {
            return entry - 1U;
        }
        if (entry == 0U && index->net_count < index->net_capacity) {
            index->nets[index->net_count] = empty;
            index->nets[index->net_count].name = name;
            index->net_count++;
            index->net_table[slot] = index->net_count;
            return index->net_count - 1U;
        }
    }
    return CP_BOARD_NONE;
}

uint32_t cp_board_net_find(const CpBoardIndex *index, const char *name)
{
    uint32_t hash = hash_start;
    uint32_t mask = index->net_table_size - 1U;
    if (index->net_count == 0U) {
        return CP_BOARD_NONE;
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        hash = hash_byte(hash, (int)(unsigned char)name[i]);
    }
    for (uint32_t step = 0U; step <= mask; ++step) {
        uint32_t entry = index->net_table[(hash + step) & mask];
        if (entry == 0U) {
            return CP_BOARD_NONE;
        }
        if (cp_board_text_is(index, index->nets[entry - 1U].name, name)) {
            return entry - 1U;
        }
    }
    return CP_BOARD_NONE;
}

static const CpBoardKind linked_kinds[] = {
    CP_BOARD_KIND_PAD, CP_BOARD_KIND_TRACK, CP_BOARD_KIND_VIA, CP_BOARD_KIND_ZONE,
    CP_BOARD_KIND_SHAPE
};

/* The net fields of one record. */
typedef struct {
    CpBoardText name;
    uint32_t *net;
} Link;

static Link link_of(CpBoardIndex *index, CpBoardRef ref)
{
    Link link = {{0U, 0U}, NULL};
    if (ref.kind == CP_BOARD_KIND_PAD) {
        link.name = index->pads[ref.index].net_name;
        link.net = &index->pads[ref.index].net;
    } else if (ref.kind == CP_BOARD_KIND_TRACK) {
        link.name = index->tracks[ref.index].net_name;
        link.net = &index->tracks[ref.index].net;
    } else if (ref.kind == CP_BOARD_KIND_VIA) {
        link.name = index->vias[ref.index].net_name;
        link.net = &index->vias[ref.index].net;
    } else if (ref.kind == CP_BOARD_KIND_ZONE) {
        link.name = index->zones[ref.index].net_name;
        link.net = &index->zones[ref.index].net;
    } else {
        link.name = index->shapes[ref.index].net_name;
        link.net = &index->shapes[ref.index].net;
    }
    return link;
}

static uint32_t *kind_total(CpBoardNet *net, CpBoardKind kind)
{
    if (kind == CP_BOARD_KIND_PAD) {
        return &net->pad_count;
    }
    if (kind == CP_BOARD_KIND_TRACK) {
        return &net->track_count;
    }
    if (kind == CP_BOARD_KIND_VIA) {
        return &net->via_count;
    }
    return kind == CP_BOARD_KIND_ZONE ? &net->zone_count : &net->shape_count;
}

/* Give each record of a kind its net and count it. Neighbours in the file
 * often have the same net. */
static bool link_kind(CpBoardIndex *index, CpBoardKind kind)
{
    uint32_t count = cp_board_kind_count(index, kind);
    uint32_t last = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < count; ++i) {
        CpBoardRef ref = {kind, i};
        Link link = link_of(index, ref);
        *link.net = CP_BOARD_NONE;
        if (link.name.len == 0U) {
            continue;
        }
        if (last == CP_BOARD_NONE
            || !cp_board_text_equal(index, index->nets[last].name, link.name)) {
            last = intern(index, link.name);
        }
        if (last == CP_BOARD_NONE) {
            return false;
        }
        *link.net = last;
        index->nets[last].item_count++;
        (*kind_total(&index->nets[last], kind))++;
    }
    return true;
}

/* Add a record to the list of its net. */
static void list_item(CpBoardIndex *index, CpBoardRef ref)
{
    uint32_t net = *link_of(index, ref).net;
    if (net != CP_BOARD_NONE) {
        CpBoardNet *owner = &index->nets[net];
        index->net_items[owner->first_item + owner->item_count] = ref;
        owner->item_count++;
    }
}

/* List the records of each net, in the order of the kinds. item_count is the
 * next free position during this step. */
static void list_items(CpBoardIndex *index)
{
    uint32_t next = 0U;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        CpBoardNet *net = &index->nets[i];
        net->first_item = next;
        next += net->item_count;
        net->item_count = 0U;
    }
    index->net_item_count = next;
    for (size_t i = 0U; i < sizeof linked_kinds / sizeof linked_kinds[0]; ++i) {
        uint32_t count = cp_board_kind_count(index, linked_kinds[i]);
        for (uint32_t j = 0U; j < count; ++j) {
            CpBoardRef ref = {linked_kinds[i], j};
            list_item(index, ref);
        }
    }
}

/* The primitives of a pad have its net, but they are not items of the net. */
static void link_primitives(CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        CpBoardShape *shape = &index->shapes[i];
        if (shape->parent.kind == CP_BOARD_KIND_PAD) {
            shape->net = index->pads[shape->parent.index].net;
        }
    }
}

/* An object has copper on these layers, but the index does not have its outline.
 * A point is only a mark, and a generated object is a set of tracks that have
 * their own records. */
static bool unmeasured(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayerSet layers)
{
    if (ref.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &index->pads[ref.index];
        return (bool)(pad->drills.machined && cp_board_layer_overlap(pad->layers, layers));
    }
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &index->vias[ref.index];
        return (bool)(via->drills.machined && cp_board_layer_overlap(via->layers, layers));
    }
    if (ref.kind == CP_BOARD_KIND_LABEL) {
        const CpBoardLabel *label = &index->labels[ref.index];
        return (bool)(!label->hidden && cp_board_layer_has(layers, label->layer));
    }
    if (ref.kind == CP_BOARD_KIND_SHAPE) {
        const CpBoardShape *shape = &index->shapes[ref.index];
        return (bool)(shape->fill == CP_BOARD_FILL_HATCH
                      && cp_board_layer_has(layers, shape->layer));
    }
    const CpBoardOther *other = &index->others[ref.index];
    return (bool)(cp_board_layer_has(layers, other->layer)
                  && !cp_board_text_is(index, other->type, "point")
                  && !cp_board_text_is(index, other->type, "generated"));
}

uint32_t cp_board_unmeasured(const CpBoardIndex *index, CpBoardLayerSet layers)
{
    static const CpBoardKind kinds[] = {
        CP_BOARD_KIND_PAD, CP_BOARD_KIND_VIA, CP_BOARD_KIND_SHAPE, CP_BOARD_KIND_LABEL,
        CP_BOARD_KIND_OTHER
    };
    CpBoardLayerSet copper = cp_board_layer_range(0U, index->copper_count);
    uint32_t total = 0U;
    copper.bits[0] &= layers.bits[0];
    copper.bits[1] &= layers.bits[1];
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        uint32_t count = cp_board_kind_count(index, kinds[i]);
        for (uint32_t j = 0U; j < count; ++j) {
            CpBoardRef ref = {kinds[i], j};
            total += unmeasured(index, ref, copper) ? 1U : 0U;
        }
    }
    return total;
}

/* A current board has only the names of nets. An older one declares each net
 * with a number at its start: (net 1 "GND"). While the records are stored, the
 * table finds these declarations by their number. The table has the names of
 * the nets after that. */

/* Move a reader to the number in a net declaration. */
static bool open_number(const CpBoardBuilder *builder, uint32_t other, CpBoardBuilder *reader)
{
    const CpBoardOther *net = &builder->index->others[other];
    *reader = *builder;
    cp_board_lex_init(&reader->lexer, builder->lexer.text, net->source.end);
    reader->lexer.pos = net->type.start + net->type.len;
    return (bool)(cp_board_field_next(reader) == CP_BOARD_FIELD_VALUE
                  && reader->token.kind == CP_BOARD_NUMBER);
}

/* The value of a whole number. A net has no negative number. */
static uint32_t net_number(const char *text, const CpBoardToken *token)
{
    uint64_t value = 0U;
    size_t i = text[token->start] == '+' ? 1U : 0U;
    for (; i < token->len && value < UINT32_MAX; ++i) {
        char c = text[token->start + i];
        if (c < '0' || c > '9') {
            break;
        }
        value = value * 10U + (uint64_t)(unsigned char)(c - '0');
    }
    return value < UINT32_MAX ? (uint32_t)value : UINT32_MAX;
}

/* Find the entry of a number, or its free entry. Return the table size if there
 * is no entry. reader is then at the number of the found declaration. */
static uint32_t find_number(const CpBoardBuilder *builder, const CpBoardToken *number,
                            CpBoardBuilder *reader)
{
    const CpBoardIndex *index = builder->index;
    uint32_t mask = index->net_table_size - 1U;
    uint32_t value = net_number(index->text, number);
    uint32_t hash = hash_start;
    for (uint32_t rest = value; rest > 0U; rest >>= 8U) {
        hash = hash_byte(hash, (int)(rest & 0xFFU));
    }
    for (uint32_t step = 0U; step <= mask; ++step) {
        uint32_t slot = (hash + step) & mask;
        uint32_t entry = index->net_table[slot];
        if (entry == 0U || (open_number(builder, entry - 1U, reader)
                            && net_number(index->text, &reader->token) == value)) {
            return slot;
        }
    }
    return index->net_table_size;
}

void cp_board_declare_net(CpBoardBuilder *builder)
{
    CpBoardBuilder net;
    CpBoardBuilder reader;
    if (!cp_board_stored(builder) || !open_number(builder, builder->counts.others - 1U, &net)) {
        return;
    }
    uint32_t slot = find_number(builder, &net.token, &reader);
    /* The last declaration of a number is the valid one, as in KiCad. */
    if (slot < builder->index->net_table_size) {
        builder->index->net_table[slot] = builder->counts.others;
    }
}

void cp_board_declared_net(const CpBoardBuilder *builder, const CpBoardToken *number,
                           CpBoardText *name)
{
    CpBoardBuilder reader;
    if (!cp_board_stored(builder)) {
        return;
    }
    uint32_t slot = find_number(builder, number, &reader);
    if (slot < builder->index->net_table_size && builder->index->net_table[slot] != 0U
        && cp_board_field_next(&reader) == CP_BOARD_FIELD_VALUE) {
        *name = cp_board_token_text(&reader);
    }
}

void cp_board_clear_nets(CpBoardIndex *index)
{
    index->net_count = 0U;
    index->net_item_count = 0U;
    for (uint32_t i = 0U; i < index->net_table_size; ++i) {
        index->net_table[i] = 0U;
    }
}

bool cp_board_index_link(CpBoardIndex *index)
{
    static const CpBoardLayerSet every = {{UINT64_MAX, UINT64_MAX}};
    cp_board_clear_nets(index);
    for (size_t i = 0U; i < sizeof linked_kinds / sizeof linked_kinds[0]; ++i) {
        if (!link_kind(index, linked_kinds[i])) {
            return false;
        }
    }
    list_items(index);
    link_primitives(index);
    index->unmeasured_copper = cp_board_unmeasured(index, every);
    return true;
}
