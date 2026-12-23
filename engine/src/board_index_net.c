#include "board_index_build.h"

/* The nets come from the records, because KiCad 10 boards have no list of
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

static uint32_t kind_count(const CpBoardIndex *index, CpBoardKind kind)
{
    switch (kind) {
    case CP_BOARD_KIND_PAD:
        return index->counts.pads;
    case CP_BOARD_KIND_TRACK:
        return index->counts.tracks;
    case CP_BOARD_KIND_VIA:
        return index->counts.vias;
    case CP_BOARD_KIND_ZONE:
        return index->counts.zones;
    case CP_BOARD_KIND_SHAPE:
        return index->counts.shapes;
    case CP_BOARD_KIND_NONE:
    case CP_BOARD_KIND_FOOTPRINT:
    case CP_BOARD_KIND_LABEL:
    case CP_BOARD_KIND_OTHER:
    default:
        return 0U;
    }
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
    uint32_t count = kind_count(index, kind);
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
        uint32_t count = kind_count(index, linked_kinds[i]);
        for (uint32_t j = 0U; j < count; ++j) {
            CpBoardRef ref = {linked_kinds[i], j};
            uint32_t net = *link_of(index, ref).net;
            if (net != CP_BOARD_NONE) {
                CpBoardNet *owner = &index->nets[net];
                index->net_items[owner->first_item + owner->item_count] = ref;
                owner->item_count++;
            }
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

/* Count the copper that has no outline in the index. A point is only a mark. */
static void count_unmeasured(CpBoardIndex *index)
{
    uint32_t copper = index->copper_count;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < index->counts.labels; ++i) {
        const CpBoardLabel *label = &index->labels[i];
        count += label->layer < copper && !label->hidden ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        const CpBoardOther *other = &index->others[i];
        count += other->layer < copper
            && !cp_board_text_is(index, other->type, "point") ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        const CpBoardShape *shape = &index->shapes[i];
        count += shape->layer < copper && shape->fill == CP_BOARD_FILL_HATCH ? 1U : 0U;
    }
    index->unmeasured_copper = count;
}

bool cp_board_index_link(CpBoardIndex *index)
{
    index->net_count = 0U;
    index->net_item_count = 0U;
    for (uint32_t i = 0U; i < index->net_table_size; ++i) {
        index->net_table[i] = 0U;
    }
    for (size_t i = 0U; i < sizeof linked_kinds / sizeof linked_kinds[0]; ++i) {
        if (!link_kind(index, linked_kinds[i])) {
            return false;
        }
    }
    list_items(index);
    link_primitives(index);
    count_unmeasured(index);
    return true;
}
