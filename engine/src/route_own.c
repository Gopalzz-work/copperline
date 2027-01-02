#include "route_own.h"

#include "board_object.h"
#include "route_board_inner.h"
#include "text.h"

/* Compare the record of the router with the board. In case of doubt, an object is not own. */

enum {
    UUID_LENGTH = CP_OBJECT_UUID_CAP - 1,
    /* The digits in one half of a UUID, and the bits of a digit. */
    HALF_DIGITS = 16,
    DIGIT_BITS = 4,
    LETTER = 10
};

/* A UUID as a number, and the object that has it. */
typedef struct {
    uint64_t id[2];
    CpBoardRef ref;
    bool grouped;
} Key;

typedef struct {
    Key *items;
    uint32_t count;
    uint32_t capacity;
} Keys;

typedef struct {
    const CpRouteRecord *record;
    const CpBoardIndex *index;
    CpRouteOwn *own;
    /* The objects of the board, and those of the record. */
    Keys board;
    Keys known;
} Match;

/* ---- UUIDs ----------------------------------------------------------------- */

static int digit_of(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + (int)LETTER;
    }
    return c >= 'A' && c <= 'F' ? c - 'A' + (int)LETTER : -1;
}

/* Letter case has no meaning. False for a text that is not a UUID. */
static bool read_id(const char *text, size_t length, uint64_t id[2])
{
    size_t digits = 0U;
    id[0] = 0U;
    id[1] = 0U;
    if (length != (size_t)UUID_LENGTH) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        const bool line = (bool)(i == 8U || i == 13U || i == 18U || i == 23U);
        const int digit = digit_of(text[i]);
        if (line ? text[i] != '-' : digit < 0) {
            return false;
        }
        if (!line) {
            const size_t half = digits / (size_t)HALF_DIGITS;
            id[half] = id[half] << (unsigned)DIGIT_BITS | (uint64_t)digit;
            digits++;
        }
    }
    return true;
}

static int compare(const uint64_t first[2], const uint64_t second[2])
{
    const size_t part = first[0] == second[0] ? 1U : 0U;
    if (first[part] == second[part]) {
        return 0;
    }
    return first[part] < second[part] ? -1 : 1;
}

static void sift(Key *items, uint32_t start, uint32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t at = start;
    for (uint32_t child = 2U * at + 1U; child < count; child = 2U * at + 1U) {
        if (child + 1U < count && compare(items[child].id, items[child + 1U].id) < 0) {
            child++;
        }
        if (compare(items[at].id, items[child].id) >= 0) {
            return;
        }
        const Key kept = items[at];
        items[at] = items[child];
        items[child] = kept;
        at = child;
    }
}

static void sort(Keys *keys)
{
    for (uint32_t i = keys->count / 2U; i > 0U; --i) {
        sift(keys->items, i - 1U, keys->count);
    }
    for (uint32_t end = keys->count; end > 1U; --end) {
        const Key kept = keys->items[0];
        keys->items[0] = keys->items[end - 1U];
        keys->items[end - 1U] = kept;
        sift(keys->items, 0U, end - 1U);
    }
}

/* The first entry with this UUID, and the number of all of them. */
static uint32_t find(const Keys *keys, const uint64_t id[2], Key **first)
{
    uint32_t low = 0U;
    uint32_t high = keys->count;
    uint32_t count = 0U;
    while (low < high) {
        const uint32_t middle = low + (high - low) / 2U;
        if (compare(keys->items[middle].id, id) < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    while (low + count < keys->count && compare(keys->items[low + count].id, id) == 0) {
        count++;
    }
    *first = count > 0U ? &keys->items[low] : NULL;
    return count;
}

static void add_key(Keys *keys, const uint64_t id[2], CpBoardRef ref)
{
    const Key key = {{id[0], id[1]}, ref, false};
    if (keys->count < keys->capacity) {
        keys->items[keys->count] = key;
        keys->count++;
    }
}

/* ---- The board -------------------------------------------------------------- */

static uint32_t count_of(const CpBoardIndex *index, CpBoardKind kind)
{
    const uint32_t counts[] = {
        0U, index->counts.footprints, index->counts.pads, index->counts.tracks, index->counts.vias,
        index->counts.zones, index->counts.shapes, index->counts.labels, index->counts.others
    };
    return counts[(size_t)kind];
}

static const CpBoardSource *source_of(const CpBoardIndex *index, CpBoardRef ref)
{
    switch (ref.kind) {
    case CP_BOARD_KIND_FOOTPRINT:
        return &index->footprints[ref.index].source;
    case CP_BOARD_KIND_PAD:
        return &index->pads[ref.index].source;
    case CP_BOARD_KIND_TRACK:
        return &index->tracks[ref.index].source;
    case CP_BOARD_KIND_VIA:
        return &index->vias[ref.index].source;
    case CP_BOARD_KIND_ZONE:
        return &index->zones[ref.index].source;
    case CP_BOARD_KIND_SHAPE:
        /* A primitive has the source of its pad, and no UUID of its own. */
        return &index->shapes[ref.index].source;
    case CP_BOARD_KIND_LABEL:
        return &index->labels[ref.index].source;
    case CP_BOARD_KIND_OTHER:
        return &index->others[ref.index].source;
    case CP_BOARD_KIND_NONE:
    default:
        return NULL;
    }
}

static uint32_t object_count(const CpBoardIndex *index)
{
    uint32_t count = 0U;
    for (int kind = (int)CP_BOARD_KIND_FOOTPRINT; kind <= (int)CP_BOARD_KIND_OTHER; ++kind) {
        count += count_of(index, (CpBoardKind)kind);
    }
    return count;
}

static void add_object(Match *m, CpBoardRef ref)
{
    const CpBoardSource *source = source_of(m->index, ref);
    uint64_t id[2];
    if (source != NULL && read_id(&m->index->text[source->uuid.start], source->uuid.len, id)) {
        add_key(&m->board, id, ref);
    }
}

static void add_board(Match *m)
{
    for (int kind = (int)CP_BOARD_KIND_FOOTPRINT; kind <= (int)CP_BOARD_KIND_OTHER; ++kind) {
        const uint32_t count = count_of(m->index, (CpBoardKind)kind);
        for (uint32_t i = 0U; i < count; ++i) {
            const CpBoardRef ref = {(CpBoardKind)kind, i};
            add_object(m, ref);
        }
    }
    sort(&m->board);
}

static void add_known(Match *m)
{
    for (uint32_t i = 0U; i < m->record->object_count; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_NONE, i};
        uint64_t id[2];
        if (read_id(m->record->objects[i].uuid, (size_t)UUID_LENGTH, id)) {
            add_key(&m->known, id, ref);
        }
    }
    sort(&m->known);
}

/* Mark each object with this UUID. The value can have quote marks. */
static void mark_value(Match *m, const char *value, size_t length)
{
    const size_t marks = length >= 2U && value[0] == '"' ? 1U : 0U;
    uint64_t id[2];
    Key *first = NULL;
    if (!read_id(&value[marks], length - 2U * marks, id)) {
        return;
    }
    const uint32_t count = find(&m->board, id, &first);
    for (uint32_t i = 0U; i < count; ++i) {
        first[i].grouped = true;
    }
}

/* Mark each object whose UUID is a value in this list: a group, or the result of a generator. A mark
 * too much is no fault. */
static void mark_members(Match *m, const CpBoardSource *source)
{
    const CpObjectText text = {&m->index->text[source->start], source->end - source->start};
    CpObjectWalk walk;
    CpWalkEvent event = CP_WALK_OPEN;
    cp_object_init(&walk, text);
    /* Each token has at least one byte, so the length is the limit of the steps. */
    for (size_t step = 0U; step <= text.len && event != CP_WALK_END && event != CP_WALK_BAD; ++step) {
        event = cp_object_next(&walk);
        if (event == CP_WALK_VALUE) {
            mark_value(m, &text.data[walk.token.start], walk.token.len);
        }
    }
}

static void mark_groups(Match *m)
{
    for (uint32_t i = 0U; i < m->index->counts.others; ++i) {
        const CpBoardOther *other = &m->index->others[i];
        if (cp_board_text_is(m->index, other->type, "group")
            || cp_board_text_is(m->index, other->type, "generated")) {
            mark_members(m, &other->source);
        }
    }
}

/* ---- One object -------------------------------------------------------------- */

/* The bit of this name, or 0. */
static uint32_t name_bit(const CpObjectName *names, uint32_t count, CpObjectName name) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t bit = 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        bit |= name == names[i] ? 1U << i : 0U;
    }
    return bit;
}

/* The router writes each of these lists one time and nothing else, and KiCad 10 keeps this form. */
static bool has_form(const CpBoardIndex *index, const CpBoardSource *source, bool via)
{
    static const CpObjectName track_names[] = {CP_NAME_START, CP_NAME_END, CP_NAME_WIDTH,
                                               CP_NAME_LAYER, CP_NAME_NET, CP_NAME_UUID};
    static const CpObjectName via_names[] = {CP_NAME_AT, CP_NAME_SIZE, CP_NAME_DRILL,
                                             CP_NAME_LAYERS, CP_NAME_NET, CP_NAME_UUID};
    enum { NAMES = 6 };
    const CpObjectName *names = via ? via_names : track_names;
    const CpObjectText text = {&index->text[source->start], source->end - source->start};
    CpObjectWalk walk;
    uint32_t seen = 0U;
    CpWalkEvent event = CP_WALK_OPEN;
    cp_object_init(&walk, text);
    for (size_t step = 0U; step <= text.len && event != CP_WALK_END; ++step) {
        event = cp_object_next(&walk);
        if (event == CP_WALK_BAD || (event == CP_WALK_VALUE && walk.depth == 1U)
            || (event == CP_WALK_OPEN && walk.depth > 2U)) {
            return false;
        }
        const bool opens = (bool)(event == CP_WALK_OPEN && walk.depth == 2U);
        const uint32_t bit = opens ? name_bit(names, (uint32_t)NAMES, walk.names[walk.depth]) : 0U;
        if (opens && (bit == 0U || (seen & bit) != 0U)) {
            return false;
        }
        seen |= bit;
    }
    return (bool)(seen == (1U << (uint32_t)NAMES) - 1U);
}

static bool is_same_point(CpBoardPoint first, CpBoardPoint second)
{
    return (bool)(first.x == second.x && first.y == second.y);
}

static bool is_same_net(const Match *m, uint32_t net, const char *name)
{
    return (bool)(net < m->index->net_count && cp_board_text_is(m->index, m->index->nets[net].name, name));
}

static bool is_same_track(const Match *m, uint32_t number, const CpRouteRecordObject *object,
                          const char *net)
{
    const CpBoardSegment *track = &m->index->tracks[number];
    return (bool)(object->drill == 0 && !track->arc && !track->mask_open
                  && track->width == object->size && track->layer < m->index->copper_count
                  && cp_board_text_is(m->index, m->index->layers[track->layer].name, object->layer)
                  && is_same_point(track->start, object->points[0])
                  && is_same_point(track->end, object->points[1]) && is_same_net(m, track->net, net)
                  && has_form(m->index, &track->source, false));
}

/* KiCad reads the via as one through all layers, also when its text has other layers. */
static bool has_outer_layers(const CpBoardIndex *index, const CpBoardSource *source)
{
    const CpObjectText text = {&index->text[source->start], source->end - source->start};
    CpObjectSpan first = {0U, 0U};
    CpObjectSpan last = {0U, 0U};
    return (bool)(cp_object_child_value(text, CP_NAME_LAYERS, 0U, &first)
                  && cp_object_child_value(text, CP_NAME_LAYERS, 1U, &last)
                  && cp_object_is(text, first, "F.Cu") && cp_object_is(text, last, "B.Cu"));
}

static bool is_same_via(const Match *m, uint32_t number, const CpRouteRecordObject *object,
                        const char *net)
{
    const CpBoardVia *via = &m->index->vias[number];
    return (bool)(object->drill > 0 && via->type == CP_BOARD_VIA_THROUGH && via->top == 0U
                  && (uint32_t)via->bottom + 1U == m->index->copper_count
                  && via->unused == CP_BOARD_UNUSED_ALWAYS && via->drills.size == 0
                  && !via->drills.machined && via->size == object->size
                  && via->drill == object->drill && is_same_point(via->position, object->points[0])
                  && is_same_net(m, via->net, net) && has_form(m->index, &via->source, true)
                  && has_outer_layers(m->index, &via->source));
}

/* The number of the object is own now, or a reason counts. */
static void match_object(Match *m, uint32_t number, const char *net)
{
    const CpRouteRecordObject *object = &m->record->objects[number];
    CpRouteOwnLost *lost = &m->own->lost;
    uint64_t id[2] = {0U, 0U};
    Key *known = NULL;
    Key *key = NULL;
    if (!read_id(object->uuid, (size_t)UUID_LENGTH, id) || find(&m->known, id, &known) != 1U) {
        lost->doubled++;
        return;
    }
    const uint32_t count = find(&m->board, id, &key);
    if (count != 1U) {
        lost->missing += count == 0U ? 1U : 0U;
        lost->doubled += count > 1U ? 1U : 0U;
        return;
    }
    const uint32_t at = key->ref.index;
    const bool track = (bool)(key->ref.kind == CP_BOARD_KIND_TRACK);
    const bool via = (bool)(key->ref.kind == CP_BOARD_KIND_VIA);
    if ((track && m->index->tracks[at].locked) || (via && m->index->vias[at].locked)) {
        lost->locked++;
    } else if (!(track && is_same_track(m, at, object, net))
               && !(via && is_same_via(m, at, object, net))) {
        lost->changed++;
    } else if (key->grouped) {
        lost->grouped++;
    } else {
        *(track ? &m->own->tracks[at] : &m->own->vias[at]) = number;
        m->own->count++;
    }
}

/* ---- All objects --------------------------------------------------------------- */

static bool reserve(Match *m, const CpRouteMemory *memory, CpError *error)
{
    CpRouteArena arena = {memory->bytes, memory->size, 0U, false};
    CpRouteOwn *own = m->own;
    m->board.capacity = object_count(m->index);
    m->known.capacity = m->record->object_count;
    own->tracks = cp_route_reserve(&arena, m->index->counts.tracks, sizeof *own->tracks);
    own->vias = cp_route_reserve(&arena, m->index->counts.vias, sizeof *own->vias);
    m->board.items = cp_route_reserve(&arena, m->board.capacity, sizeof *m->board.items);
    m->known.items = cp_route_reserve(&arena, m->known.capacity, sizeof *m->known.items);
    return !arena.full || cp_route_refuse(error, "limit_exceeded",
        "The board is too large for the memory of the search for own tracks.");
}

bool cp_route_own_find(const CpRouteRecord *record, const CpBoardIndex *index,
                       const CpRouteMemory *memory, CpRouteOwn *own, CpError *error)
{
    static const CpRouteOwn empty = {0};
    Match m = {record, index, own, {NULL, 0U, 0U}, {NULL, 0U, 0U}};
    *own = empty;
    if (!reserve(&m, memory, error)) {
        *own = empty;
        return false;
    }
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        own->tracks[i] = CP_BOARD_NONE;
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        own->vias[i] = CP_BOARD_NONE;
    }
    if (record->state != CP_ROUTE_RECORD_GOOD) {
        return true;
    }
    add_board(&m);
    add_known(&m);
    mark_groups(&m);
    for (uint32_t i = 0U; i < record->route_count; ++i) {
        const CpRouteRecordRoute *route = &record->routes[i];
        for (uint32_t k = 0U; k < route->object_count; ++k) {
            match_object(&m, route->first_object + k, route->net);
        }
    }
    return true;
}
