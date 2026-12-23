#include "view_ring.h"
#include "view_touch.h"

/* Marks have squares of 0.5 mm. A track on more squares than the limit gets one
 * mark that is valid for its net on the complete layer. The lists have squares
 * of 2 mm, and an object that reaches farther than 1 mm from its middle is in
 * a separate list of its net. One object that is compared costs about as much
 * time as 8 pixels. */
#define MARK_NM 500000
#define LIST_NM 2000000
#define REACH_NM 1000000
#define EVERYWHERE UINT32_MAX
#define NO_ITEM UINT32_MAX
enum {
    MAX_SQUARES = 1024,
    COMPARE_WORK = 8,
    WORD_BITS = 64
};

/* Squares from the first to the last one in each direction. */
typedef struct {
    uint32_t left;
    uint32_t top;
    uint32_t right;
    uint32_t bottom;
} Squares;

/* One square of a net. */
typedef struct {
    uint32_t net;
    uint32_t layer;
    uint32_t column;
    uint32_t row;
} Square;

/* The question that cp_view_ring answers. */
typedef struct {
    const CpBoardIndex *index;
    const CpViewNear *table;
    CpBoardRef ref;
    CpBoardLayer layer;
    uint32_t net;
    CpBoardBox box;
    uint64_t *steps;
} Search;

static int32_t limited(int64_t value)
{
    int64_t low = value < -INT32_MAX ? -INT32_MAX : value;
    return (int32_t)(low > INT32_MAX ? INT32_MAX : low);
}

static CpBoardBox larger_box(CpBoardBox box, int64_t margin)
{
    const CpBoardBox result = {{limited(box.min.x - margin), limited(box.min.y - margin)},
                               {limited(box.max.x + margin), limited(box.max.y + margin)}};
    return result;
}

static CpBoardBox both(CpBoardBox a, CpBoardBox b)
{
    const CpBoardBox result = {
        {a.min.x < b.min.x ? a.min.x : b.min.x, a.min.y < b.min.y ? a.min.y : b.min.y},
        {a.max.x > b.max.x ? a.max.x : b.max.x, a.max.y > b.max.y ? a.max.y : b.max.y}
    };
    return result;
}

static bool boxes_touch(CpBoardBox a, CpBoardBox b)
{
    return (bool)(a.min.x <= b.max.x && b.min.x <= a.max.x
                  && a.min.y <= b.max.y && b.min.y <= a.max.y);
}

static CpBoardBox around(CpBoardPoint point, int64_t reach)
{
    const CpBoardBox place = {point, point};
    return larger_box(place, reach);
}

/* The space for the hole of a pad or via, for each angle. */
static CpBoardBox hole_box(const CpBoardIndex *index, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &index->vias[ref.index];
        return around(via->position, ((int64_t)via->drill / 2) + 1);
    }
    const CpBoardPad *pad = &index->pads[ref.index];
    int32_t size = pad->drill.x > pad->drill.y ? pad->drill.x : pad->drill.y;
    return around(pad->position, ((int64_t)size / 2) + 1);
}

/* The space for the copper and the hole. KiCad compares these boxes first, and a
 * back drill that is larger than the copper is not in them. The box of the
 * object in the index also has the back drill. */
static CpBoardBox space_of(const CpBoardIndex *index, CpBoardRef ref)
{
    bool via = (bool)(ref.kind == CP_BOARD_KIND_VIA);
    uint32_t first = via ? index->vias[ref.index].first_copper
        : index->pads[ref.index].first_copper;
    uint32_t count = via ? index->vias[ref.index].copper_count
        : index->pads[ref.index].copper_count;
    CpBoardBox box = hole_box(index, ref);
    for (uint32_t i = first; i < first + count; ++i) {
        box = both(box, index->copper[i].box);
    }
    return box;
}

static uint32_t net_of(const CpBoardIndex *index, CpBoardRef ref)
{
    return ref.kind == CP_BOARD_KIND_VIA ? index->vias[ref.index].net
        : index->pads[ref.index].net;
}

static uint32_t square_of(int32_t nm, int64_t size)
{
    return (uint32_t)(((int64_t)nm - INT32_MIN) / size);
}

static Squares squares_of(CpBoardBox box, int64_t size)
{
    const Squares result = {square_of(box.min.x, size), square_of(box.min.y, size),
                            square_of(box.max.x, size), square_of(box.max.y, size)};
    return result;
}

static bool is_wide(Squares squares)
{
    uint64_t columns = (uint64_t)squares.right - squares.left + 1U;
    uint64_t rows = (uint64_t)squares.bottom - squares.top + 1U;
    return (bool)(columns * rows > (uint64_t)MAX_SQUARES);
}

static uint64_t hash_of(Square square)
{
    uint64_t hash = ((uint64_t)square.net << 32U) ^ square.layer;
    hash = (hash ^ (hash >> 29U)) * 0xBF58476D1CE4E5B9ULL;
    hash ^= ((uint64_t)square.column << 32U) | square.row;
    hash = (hash ^ (hash >> 30U)) * 0x94D049BB133111EBULL;
    return hash ^ (hash >> 31U);
}

/* ---- Marks for tracks ----------------------------------------------------- */

static uint32_t mark_number(Square square)
{
    return (uint32_t)(hash_of(square) % ((uint64_t)CP_VIEW_MARK_WORDS * (uint64_t)WORD_BITS));
}

static void set_mark(CpViewNear *table, Square square)
{
    uint32_t number = mark_number(square);
    table->bits[number / (uint32_t)WORD_BITS] |= (uint64_t)1U << (number % (uint32_t)WORD_BITS);
}

static bool has_mark(const CpViewNear *table, Square square)
{
    uint32_t number = mark_number(square);
    uint64_t word = table->bits[number / (uint32_t)WORD_BITS];
    return (bool)(((word >> (number % (uint32_t)WORD_BITS)) & 1U) != 0U);
}

static void mark_track(CpViewNear *table, const CpBoardSegment *track, uint64_t *steps)
{
    Squares squares = squares_of(track->box, MARK_NM);
    Square square = {track->net, (uint32_t)track->layer, EVERYWHERE, EVERYWHERE};
    *steps += 1U;
    if (is_wide(squares)) {
        set_mark(table, square);
        return;
    }
    for (square.row = squares.top; square.row <= squares.bottom; ++square.row) {
        for (square.column = squares.left; square.column <= squares.right; ++square.column) {
            set_mark(table, square);
            *steps += 1U;
        }
    }
}

static bool row_has_mark(const CpViewNear *table, Square square, Squares squares)
{
    for (square.column = squares.left; square.column <= squares.right; ++square.column) {
        if (has_mark(table, square)) {
            return true;
        }
    }
    return false;
}

/* True when a track of the net can touch a box on the layer. */
static bool track_is_near(const Search *search, CpBoardBox box)
{
    Squares squares = squares_of(box, MARK_NM);
    Square square = {search->net, (uint32_t)search->layer, EVERYWHERE, EVERYWHERE};
    if (is_wide(squares) || has_mark(search->table, square)) {
        return true;
    }
    for (square.row = squares.top; square.row <= squares.bottom; ++square.row) {
        if (row_has_mark(search->table, square, squares)) {
            return true;
        }
    }
    return false;
}

/* A track of the net, by its number in the net. Tracks without a net are not
 * in a list, so there all tracks of the board are compared. */
static const CpBoardSegment *track_of(const Search *search, uint32_t at)
{
    const CpBoardIndex *index = search->index;
    if (search->net == CP_BOARD_NONE) {
        return &index->tracks[at];
    }
    /* The items of a net are its pads, its tracks and then the other kinds. */
    const CpBoardNet *net = &index->nets[search->net];
    return &index->tracks[index->net_items[net->first_item + net->pad_count + at].index];
}

static bool has_track(const Search *search, const CpViewSolid *hole)
{
    const CpBoardIndex *index = search->index;
    uint32_t count = search->net == CP_BOARD_NONE ? index->counts.tracks
        : index->nets[search->net].track_count;
    CpBoardBox box = hole_box(index, search->ref);
    if (!track_is_near(search, box)) {
        return false;
    }
    *search->steps += (uint64_t)count * (uint64_t)COMPARE_WORK;
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardSegment *track = track_of(search, i);
        if (track->net == search->net && track->layer == search->layer
            && boxes_touch(box, track->box) && cp_view_track_touches(track, hole)) {
            return true;
        }
    }
    return false;
}

/* ---- Lists of pads and vias ------------------------------------------------ */

static uint32_t list_number(uint32_t net, uint32_t column, uint32_t row)
{
    const Square square = {net, 0U, column, row};
    return (uint32_t)(hash_of(square) % (uint64_t)CP_VIEW_NEAR_HEADS);
}

static CpBoardRef ref_of(const CpBoardIndex *index, uint32_t item)
{
    const CpBoardRef pad = {CP_BOARD_KIND_PAD, item};
    const CpBoardRef via = {CP_BOARD_KIND_VIA, item - index->counts.pads};
    return item < index->counts.pads ? pad : via;
}

static void add_item(CpViewNear *table, const CpBoardIndex *index, uint32_t item)
{
    CpBoardRef ref = ref_of(index, item);
    uint32_t net = net_of(index, ref);
    CpBoardBox box = space_of(index, ref);
    const CpBoardPoint middle = {
        (int32_t)(((int64_t)box.min.x + box.max.x) / 2),
        (int32_t)(((int64_t)box.min.y + box.max.y) / 2)
    };
    CpBoardBox reach = around(middle, REACH_NM);
    bool small = (bool)(box.min.x >= reach.min.x && box.min.y >= reach.min.y
                        && box.max.x <= reach.max.x && box.max.y <= reach.max.y);
    uint32_t list = small
        ? list_number(net, square_of(middle.x, LIST_NM), square_of(middle.y, LIST_NM))
        : list_number(net, EVERYWHERE, EVERYWHERE);
    table->next[item] = table->heads[list];
    table->heads[list] = item;
}

static bool can_lose_copper(const CpBoardIndex *index, CpBoardRef pad)
{
    return (bool)(index->pads[pad.index].unused != CP_BOARD_UNUSED_ALWAYS);
}

/* True for two pads that KiCad does not connect, also not when they are in the
 * same place: pads of one part, and pads that can both lose copper. */
static bool stay_apart(const CpBoardIndex *index, CpBoardRef first, CpBoardRef second)
{
    if (first.kind != CP_BOARD_KIND_PAD || second.kind != CP_BOARD_KIND_PAD) {
        return false;
    }
    return (bool)(index->pads[first.index].footprint == index->pads[second.index].footprint
                  || (can_lose_copper(index, first) && can_lose_copper(index, second)));
}

static bool is_plated(const CpBoardIndex *index, CpBoardRef ref)
{
    return (bool)(ref.kind == CP_BOARD_KIND_VIA
                  || index->pads[ref.index].type == CP_BOARD_PAD_THRU_HOLE);
}

/* True when an object has copper on a layer without any connection. A connection
 * to a zone keeps the copper, but KiCad does not use this copper to connect other
 * objects. */
static bool is_always_there(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer layer)
{
    bool via = (bool)(ref.kind == CP_BOARD_KIND_VIA);
    CpBoardUnused unused = via ? index->vias[ref.index].unused : index->pads[ref.index].unused;
    CpBoardLayer first = via ? index->vias[ref.index].top : (CpBoardLayer)0;
    CpBoardLayer last = via ? index->vias[ref.index].bottom
        : (CpBoardLayer)(index->copper_count - 1U);
    bool end = (bool)(layer == first || layer == last);
    return (bool)(cp_board_copper_state(index, ref, layer) == CP_BOARD_COPPER_PRESENT
                  && (!is_plated(index, ref) || unused == CP_BOARD_UNUSED_ALWAYS
                      || (end && unused != CP_BOARD_UNUSED_REMOVE_ALL)));
}

/* The form of a pad or via on a layer for the connection: its copper if it is
 * always there, otherwise its hole. */
static bool form_on(const Search *search, CpBoardRef ref, CpBoardLayer layer,
                    CpViewSolid *solid)
{
    const CpBoardCopper *copper = cp_board_copper_at(search->index, ref, layer);
    if (copper == NULL) {
        return false;
    }
    if (is_always_there(search->index, ref, layer)) {
        *solid = cp_view_solid_copper(search->index, ref, copper);
        return true;
    }
    return cp_view_solid_hole(search->index, ref, layer, solid);
}

/* True when an object connects others on a layer. A pad without a plated hole
 * does this only on its first copper layer, and only if it has copper there. */
static bool connects_on(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer layer)
{
    if (cp_board_copper_at(index, ref, layer) == NULL) {
        return false;
    }
    if (is_plated(index, ref)) {
        return true;
    }
    for (uint32_t i = 0U; i < (uint32_t)layer; ++i) {
        if (cp_board_copper_at(index, ref, (CpBoardLayer)i) != NULL) {
            return false;
        }
    }
    return (bool)(cp_board_copper_state(index, ref, layer) == CP_BOARD_COPPER_PRESENT);
}

/* Compare the object with another pad or via on each copper layer. */
static bool item_connects(const Search *search, CpBoardRef other)
{
    const CpBoardIndex *index = search->index;
    *search->steps += (uint64_t)COMPARE_WORK;
    if ((other.kind == search->ref.kind && other.index == search->ref.index)
        || net_of(index, other) != search->net
        || stay_apart(index, search->ref, other)
        || !boxes_touch(search->box, space_of(index, other))
        || !connects_on(index, other, search->layer)) {
        return false;
    }
    for (uint32_t i = 0U; i < index->copper_count; ++i) {
        CpViewSolid mine;
        CpViewSolid theirs;
        *search->steps += (uint64_t)COMPARE_WORK;
        if (form_on(search, search->ref, (CpBoardLayer)i, &mine)
            && form_on(search, other, (CpBoardLayer)i, &theirs)
            && cp_view_solids_touch(&mine, &theirs)) {
            return true;
        }
    }
    return false;
}

static bool list_connects(const Search *search, uint32_t list)
{
    uint32_t item = search->table->heads[list];
    for (uint32_t i = 0U; i < (uint32_t)CP_VIEW_NEAR_ITEMS && item != NO_ITEM; ++i) {
        if (item_connects(search, ref_of(search->index, item))) {
            return true;
        }
        item = search->table->next[item];
    }
    return false;
}

static bool any_item_connects(const Search *search)
{
    uint32_t count = search->index->counts.pads + search->index->counts.vias;
    for (uint32_t item = 0U; item < count; ++item) {
        if (item_connects(search, ref_of(search->index, item))) {
            return true;
        }
    }
    return false;
}

static bool row_connects(const Search *search, Squares squares, uint32_t row)
{
    for (uint32_t column = squares.left; column <= squares.right; ++column) {
        if (list_connects(search, list_number(search->net, column, row))) {
            return true;
        }
    }
    return false;
}

static bool has_item(const Search *search)
{
    Squares squares = squares_of(larger_box(search->box, REACH_NM), LIST_NM);
    if (!search->table->complete || is_wide(squares)) {
        return any_item_connects(search);
    }
    if (list_connects(search, list_number(search->net, EVERYWHERE, EVERYWHERE))) {
        return true;
    }
    for (uint32_t row = squares.top; row <= squares.bottom; ++row) {
        if (row_connects(search, squares, row)) {
            return true;
        }
    }
    return false;
}

/* ---- Interface -------------------------------------------------------------- */

void cp_view_near_make(CpViewNear *table, const CpBoardIndex *index, uint64_t *steps)
{
    uint64_t count = (uint64_t)index->counts.pads + index->counts.vias;
    for (size_t i = 0U; i < (size_t)CP_VIEW_MARK_WORDS; ++i) {
        table->bits[i] = 0U;
    }
    for (size_t i = 0U; i < (size_t)CP_VIEW_NEAR_HEADS; ++i) {
        table->heads[i] = NO_ITEM;
    }
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        mark_track(table, &index->tracks[i], steps);
    }
    table->complete = (bool)(count <= (uint64_t)CP_VIEW_NEAR_ITEMS);
    for (uint32_t i = 0U; table->complete && i < (uint32_t)count; ++i) {
        add_item(table, index, i);
    }
    *steps += count;
}

const CpBoardCopper *cp_view_ring(const CpBoardIndex *index, const CpViewNear *table,
                                  CpBoardRef ref, CpBoardLayer layer, uint64_t *steps)
{
    CpBoardCopperState state = cp_board_copper_state(index, ref, layer);
    const CpBoardCopper *copper = cp_board_copper_at(index, ref, layer);
    CpViewSolid hole;
    *steps += 1U;
    if (state == CP_BOARD_COPPER_NONE || copper == NULL) {
        return NULL;
    }
    if (state == CP_BOARD_COPPER_PRESENT) {
        return copper;
    }
    const Search search = {index, table, ref, layer, net_of(index, ref), space_of(index, ref),
                           steps};
    if (!cp_view_solid_hole(index, ref, layer, &hole)) {
        return NULL;
    }
    return has_track(&search, &hole) || has_item(&search) ? copper : NULL;
}
