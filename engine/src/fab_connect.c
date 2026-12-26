#include "fab.h"
#include "text.h"

/* The steps to compare the net names of a pad. */
#define NAME_STEPS 128U

uint32_t cp_fab_root(CpFabWork *work, uint32_t object)
{
    uint32_t root = object;
    while (work->parents[root] != root) {
        work->parents[root] = work->parents[work->parents[root]];
        root = work->parents[root];
    }
    return root;
}

/* The lower number becomes the root, so the result does not depend on the
 * order of the joins. */
void cp_fab_join(CpFabWork *work, uint32_t left, uint32_t right)
{
    uint32_t a = cp_fab_root(work, left);
    uint32_t b = cp_fab_root(work, right);
    if (a < b) {
        work->parents[b] = a;
    } else {
        work->parents[a] = b;
    }
}

bool cp_fab_one_net(CpFabWork *work, uint32_t left, uint32_t right)
{
    const CpGerberObject *a = &work->store.objects[left];
    const CpGerberObject *b = &work->store.objects[right];
    if (cp_fab_one_pin(work, left, right)) {
        return true;
    }
    if (cp_fab_root(work, left) == cp_fab_root(work, right)) {
        return (bool)(a->net == b->net || a->net == 0U || b->net == 0U);
    }
    return (bool)(cp_fab_touch(work, left, right) == CP_FAB_TOUCH_TIE);
}

bool cp_fab_load_gerber(CpFabWork *work, size_t file, CpGerberFile *facts)
{
    CpGerberError error = {CP_GERBER_OK, 0U,
                           "The file is too large, or it changed during the check."};
    size_t len = 0U;
    if (cp_fab_file_load(&work->files, file, work->text, &len)
        && cp_gerber_read(work->text, len, (uint32_t)file, &work->tables, &work->store,
                          facts, &error)) {
        return true;
    }
    if (!work->files.files[file].unreadable) {
        cp_fab_file_bad(&work->results, &work->files.files[file], &error);
    }
    return false;
}

static void block_copper(CpFabWork *work, CpFabCode reason, const char *object)
{
    static const CpFabCheckId checks[] = {
        CP_FAB_CONNECTIONS, CP_FAB_COPPER, CP_FAB_TEST_ACCESS, CP_FAB_TRACK_WIDTH,
        CP_FAB_CLEARANCE, CP_FAB_VIA_DIAMETER, CP_FAB_ANNULAR_WIDTH,
        CP_FAB_VIA_ANNULAR_WIDTH, CP_FAB_HOLE_CLEARANCE, CP_FAB_VIA_HOLE_CLEARANCE,
        CP_FAB_NPTH_HOLE_CLEARANCE, CP_FAB_INNER_HOLE_CLEARANCE,
        CP_FAB_INNER_VIA_HOLE_CLEARANCE, CP_FAB_EDGE_CLEARANCE,
        CP_FAB_PLATED_HOLE_TOLERANCE, CP_FAB_NPTH_HOLE_TOLERANCE};
    for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
        cp_fab_block(&work->results, checks[i], reason, object);
    }
}

/* The outline and the width of the legend say themselves that their search ended. */
static void block_search(CpFabWork *work, const char *object)
{
    for (size_t i = 0U; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        bool own = (bool)(i == (size_t)CP_FAB_OUTLINE || i == (size_t)CP_FAB_SILK_LINE_WIDTH);
        if (!own && cp_fab_needs_search((CpFabCheckId)i)) {
            cp_fab_block(&work->results, (CpFabCheckId)i, CP_FAB_LIMIT_REACHED, object);
        }
    }
}

void cp_fab_check_search(CpFabWork *work)
{
    if (work->grid.incomplete) {
        block_search(work, "objects near each other");
    }
    /* A lost name is the same as no name. */
    if (work->store.names_lost) {
        block_search(work, "names");
        cp_fab_block(&work->results, CP_FAB_PLACEMENT, CP_FAB_LIMIT_REACHED, "names");
        cp_fab_block(&work->results, CP_FAB_ROTATION, CP_FAB_LIMIT_REACHED, "names");
        cp_fab_block(&work->results, CP_FAB_BOM, CP_FAB_LIMIT_REACHED, "names");
    }
}

/* KiCad can leave out the names of the nets. */
static bool find_nets(const CpFabWork *work)
{
    bool found = false;
    for (size_t i = 0U; i < work->store.object_count && !found; ++i) {
        found = (bool)(work->store.objects[i].net != 0U);
    }
    return found;
}

void cp_fab_read_copper(CpFabWork *work)
{
    work->copper_ready = (bool)(work->layer_count > 0U);
    if (!work->copper_ready) {
        block_copper(work, CP_FAB_BLOCKED_BY_FILE, "copper");
    }
    for (size_t i = 0U; i < work->layer_count; ++i) {
        CpFabLayer *layer = &work->layers[i];
        CpGerberFile facts = {0};
        layer->first = work->store.object_count;
        layer->end = layer->first;
        layer->complete = false;
        if (layer->file == (size_t)CP_FAB_MAX_FILES
            || !cp_fab_load_gerber(work, layer->file, &facts)) {
            work->copper_ready = false;
            block_copper(work, CP_FAB_BLOCKED_BY_FILE,
                layer->file == (size_t)CP_FAB_MAX_FILES ? "copper"
                    : work->files.files[layer->file].name);
            continue;
        }
        layer->end = work->store.object_count;
        layer->decimals = facts.decimals;
        layer->complete = (bool)(facts.clear_objects == 0U && !facts.negative);
        if (!layer->complete) {
            work->copper_ready = false;
            block_copper(work, CP_FAB_CLEAR_IMAGE, work->files.files[layer->file].name);
        }
    }
    work->has_nets = find_nets(work);
    cp_fab_find_pins(work);
}

/* Two objects touch, so they are one piece of copper, but for a net tie. */
static void touch(CpFabWork *work, uint32_t left, uint32_t right)
{
    CpFabTouch kind = cp_fab_touch(work, left, right);
    if (kind == CP_FAB_TOUCH_JOIN) {
        cp_fab_join(work, left, right);
    } else if (kind == CP_FAB_TOUCH_FOREIGN) {
        cp_fab_tie_short(work, left, right);
    }
}

/* Join the objects of one layer that touch. An object that is complete inside
 * an area has no edge near it, so also look around its first point. */
static void join_layer(CpFabWork *work, const CpFabLayer *layer)
{
    CpGerberPairs pairs;
    cp_gerber_pairs_start(&pairs);
    while (cp_gerber_pairs_next(&work->grid, &pairs)) {
        uint32_t left = work->store.shapes[work->store.owners[pairs.a]].object;
        uint32_t right = work->store.shapes[work->store.owners[pairs.b]].object;
        if (cp_fab_root(work, left) != cp_fab_root(work, right)
            && cp_gerber_pair_gap(&work->grid, &pairs)
                <= (double)CP_GERBER_TOUCH_NM) {
            touch(work, left, right);
        }
    }
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->shapes == 0U) {
            continue;
        }
        CpGerberPoint at = work->store.points[work->store.shapes[object->shape].first];
        CpGerberProbe probe = {at, at, 0};
        cp_gerber_find(&work->grid, &probe, 0, &work->hits);
        for (size_t j = 0U; j < work->hits.count; ++j) {
            touch(work, (uint32_t)i, work->hits.objects[j]);
        }
    }
}

/* Join the objects at a probe. Return the first of them with a net, or known. */
static uint32_t join_at(CpFabWork *work, const CpGerberProbe *probe, uint32_t known)
{
    uint32_t first = known;
    cp_gerber_find(&work->grid, probe, (int32_t)CP_GERBER_TOUCH_NM, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        uint32_t object = work->hits.objects[i];
        if (cp_fab_tie_drawing(work, object)) {
            continue;
        }
        first = first == CP_GERBER_NO_OBJECT ? object : first;
        touch(work, first, object);
        first = work->store.objects[first].net == 0U ? object : first;
    }
    return first;
}

/* The plating of a hole connects its layers. */
static void join_holes(CpFabWork *work, size_t layer)
{
    for (size_t i = 0U; i < work->drills.count; ++i) {
        const CpDrillHole *hole = &work->drills.holes[i];
        if (hole->plated && layer + 1U >= (size_t)hole->from && layer < (size_t)hole->to) {
            CpGerberProbe probe = cp_fab_hole_probe(hole);
            work->hole_objects[i] = join_at(work, &probe, work->hole_objects[i]);
        }
    }
}

static bool on_layer(const CpFabWork *work, const CpFabPoint *point, size_t layer)
{
    size_t side = point->side;
    if (point->drill > 0 && !point->plated) {
        return false;
    }
    return (bool)(side == 0U || side == layer + 1U
                  || (side > work->layer_count && layer + 1U == work->layer_count));
}

/* The netlist and the flash of a pad must have the same net. */
static void check_point_net(CpFabWork *work, const CpFabPoint *point, uint32_t object)
{
    const CpGerberObject *pad = &work->store.objects[object];
    const char *net = &work->store.names[pad->net];
    bool none = cp_fab_no_net(work, pad->net);
    if (!work->has_nets || pad->kind != CP_GERBER_FLASH || pad->pin == 0U || (none && work->false_net)
        || (none ? point->net == 0U : cp_fab_short_net(&work->store.names[point->net_name], net))) {
        return;
    }
    CpFabFinding finding;
    cp_fab_finding_init(&finding, CP_FAB_CONNECTIONS, CP_FAB_NET_DIFFERS);
    cp_fab_point_name(work, point, finding.object);
    cp_fab_text(finding.other, none ? "no net" : net);
    cp_fab_place(&finding, point->at);
    cp_fab_fail(&work->results, &finding);
}

/* The other pad or the drawing of a net tie can cover a pad of the tie. */
static bool other_side(const CpFabWork *work, const CpFabPoint *point, uint32_t object)
{
    const CpGerberObject *pad = &work->store.objects[object];
    return (bool)(cp_fab_tie_drawing(work, object)
        || (work->tied[object] && point->net != 0U
            && !cp_fab_short_net(&work->store.names[point->net_name], &work->store.names[pad->net])));
}

/* The board does not say where the copper of a point must be, so it is not known if the
 * files are correct. */
static void unknown_offset(CpFabWork *work)
{
    const char *names = work->pad_name_count == 0U ? "names of the pads in the copper files"
                                                   : "one offset for the pads with one number";
    cp_fab_block(&work->results, CP_FAB_CONNECTIONS, CP_FAB_MISSING_INPUT,
                 work->has_board ? names : "--board");
}

/* The copper with the name of the point belongs to it, also when an offset puts it at
 * another place. */
static bool find_named(CpFabWork *work, size_t index, const CpFabLayer *layer)
{
    const CpFabPoint *point = &work->netlist.points[index];
    uint32_t object = CP_GERBER_NO_OBJECT;
    CpFabNamed named = cp_fab_named_pad(work, point, layer, &object);
    if (named == CP_FAB_NAMED_NONE || object == CP_GERBER_NO_OBJECT) {
        return false;
    }
    if (named == CP_FAB_NAMED_NEAR) {
        unknown_offset(work);
    }
    uint32_t *first = &work->point_objects[index];
    *first = *first == CP_GERBER_NO_OBJECT ? object : *first;
    work->matched[object] = true;
    if (cp_gerber_step(&work->grid, NAME_STEPS)) {
        check_point_net(work, point, object);
    }
    return true;
}

/* Find the copper of a point without a name. Only a hole connects the layers of a pad,
 * so keep the first object only. Mark all of them for missing_points. */
static void find_point(CpFabWork *work, size_t index)
{
    const CpFabPoint *point = &work->netlist.points[index];
    /* An offset can put the position of a pad on its edge. */
    CpGerberProbe probe = {point->at, point->at, (int32_t)CP_FAB_POSITION_NM};
    uint32_t *first = &work->point_objects[index];
    probe.radius = point->drill > 0 ? point->drill / 2 : probe.radius;
    cp_gerber_find(&work->grid, &probe, 0, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        uint32_t object = work->hits.objects[i];
        if (!cp_gerber_step(&work->grid, NAME_STEPS)) {
            return;
        }
        if (!other_side(work, point, object)) {
            *first = *first == CP_GERBER_NO_OBJECT ? object : *first;
            work->matched[object] = true;
            check_point_net(work, point, object);
        }
    }
}

static void find_points(CpFabWork *work, size_t layer)
{
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        if (on_layer(work, &work->netlist.points[i], layer)
            && !find_named(work, i, &work->layers[layer])) {
            find_point(work, i);
        }
    }
}

static void name_of(const CpFabWork *work, uint32_t name, char out[CP_FAB_OBJECT_CAP])
{
    cp_fab_text(out, name == 0U ? "no net" : &work->store.names[name]);
}

/* Pads of one part without a net can be connected in the part. mixed means that the
 * piece of the first point has such pads of more than one pin. */
static CpFabOnePin allowed(const CpFabWork *work, uint32_t known, uint32_t index, bool mixed)
{
    const CpFabPoint *first = &work->netlist.points[known];
    const CpFabPoint *point = &work->netlist.points[index];
    if (first->net == point->net) {
        return first->net != 0U || first->part == point->part ? CP_FAB_PIN_SAME : CP_FAB_PIN_OTHER;
    }
    return mixed ? CP_FAB_PIN_OTHER : cp_fab_one_point(work, known, index);
}

static uint64_t order_key(CpFabWork *work, uint32_t point)
{
    uint32_t object = work->point_objects[point];
    uint32_t root = object == CP_GERBER_NO_OBJECT ? UINT32_MAX : cp_fab_root(work, object);
    return ((uint64_t)work->netlist.points[point].net << 32U) | root;
}

/* One step of the sort: put a point at its position between the points that
 * are gap apart. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void sink_point(CpFabWork *work, size_t at, size_t gap)
{
    uint32_t moved = work->order[at];
    uint64_t key = order_key(work, moved);
    while (at >= gap && order_key(work, work->order[at - gap]) > key) {
        work->order[at] = work->order[at - gap];
        at -= gap;
    }
    work->order[at] = moved;
}

static void sort_points(CpFabWork *work)
{
    size_t count = work->netlist.count;
    for (size_t i = 0U; i < count; ++i) {
        work->order[i] = (uint32_t)i;
    }
    for (size_t gap = cp_fab_first_gap(count); gap > 0U; gap /= 3U) {
        for (size_t i = gap; i < count; ++i) {
            sink_point(work, i, gap);
        }
    }
}

/* Compare a point with the first point of its piece of copper. */
static void check_short(CpFabWork *work, uint32_t index)
{
    const CpFabPoint *point = &work->netlist.points[index];
    uint32_t root = cp_fab_root(work, work->point_objects[index]);
    uint32_t known = work->piece_points[root];
    if (known == UINT32_MAX) {
        work->piece_points[root] = index;
        return;
    }
    const CpFabPoint *first = &work->netlist.points[known];
    CpFabOnePin kind = allowed(work, known, index, work->matched[root]);
    /* Without the names, nothing shows which copper is a net tie of the board. */
    if (kind == CP_FAB_PIN_OTHER && !work->has_nets && work->tie_part_count > 0U) {
        kind = CP_FAB_PIN_UNKNOWN;
    }
    if (kind == CP_FAB_PIN_UNKNOWN) {
        cp_fab_block(&work->results, CP_FAB_CONNECTIONS, CP_FAB_MISSING_INPUT,
                     cp_fab_pin_input(work));
    }
    if (kind != CP_FAB_PIN_OTHER) {
        /* The points without a net come first. Compare the next points with a net. */
        work->matched[root] = (bool)(work->matched[root]
                                     || (point->net == 0U && first->pin != point->pin));
        work->piece_points[root] = first->net == 0U ? index : known;
    } else {
        CpFabFinding finding;
        cp_fab_finding_init(&finding, CP_FAB_CONNECTIONS, CP_FAB_SHORT);
        name_of(work, first->net_name, finding.object);
        name_of(work, point->net_name, finding.other);
        cp_fab_place(&finding, point->at);
        cp_fab_fail(&work->results, &finding);
    }
}

/* The points are in the order of their nets and pieces, so each net of a piece
 * is compared one time. */
static void find_shorts(CpFabWork *work)
{
    uint64_t last = UINT64_MAX;
    for (size_t i = 0U; i < work->store.object_count; ++i) {
        work->piece_points[i] = UINT32_MAX;
        work->matched[i] = false;
    }
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        uint32_t index = work->order[i];
        uint64_t key = order_key(work, index);
        if (work->point_objects[index] != CP_GERBER_NO_OBJECT
            && (key != last || work->netlist.points[index].net == 0U)) {
            check_short(work, index);
        }
        last = key;
    }
}

/* One piece of a net: points start to end in the order. pad is its first pad. */
typedef struct {
    size_t start;
    size_t end;
    uint32_t pad;
    size_t pads;
} Piece;

static Piece next_piece(CpFabWork *work, size_t start)
{
    Piece piece = {start, start, UINT32_MAX, 0U};
    uint64_t key = order_key(work, work->order[start]);
    while (piece.end < work->netlist.count
           && order_key(work, work->order[piece.end]) == key) {
        uint32_t point = work->order[piece.end];
        if (!work->netlist.points[point].via && (uint32_t)key != UINT32_MAX) {
            piece.pad = piece.pads == 0U || point < piece.pad ? point : piece.pad;
            piece.pads++;
        }
        piece.end++;
    }
    return piece;
}

static void open_net(CpFabWork *work, const Piece *piece)
{
    const CpFabPoint *point = &work->netlist.points[piece->pad];
    CpFabFinding finding;
    cp_fab_finding_init(&finding, CP_FAB_CONNECTIONS, CP_FAB_OPEN_NET);
    name_of(work, point->net_name, finding.object);
    cp_fab_point_name(work, point, finding.other);
    cp_fab_place(&finding, point->at);
    cp_fab_fail(&work->results, &finding);
}

/* Report each piece of a net with pads, except the largest one. A via without
 * a pad is not an open connection. */
static size_t net_pieces(CpFabWork *work, size_t start)
{
    uint32_t net = work->netlist.points[work->order[start]].net;
    Piece largest = {0U, 0U, UINT32_MAX, 0U};
    size_t pos = start;
    while (pos < work->netlist.count
           && work->netlist.points[work->order[pos]].net == net) {
        Piece piece = next_piece(work, pos);
        pos = piece.end;
        if (piece.pads == 0U || net == 0U) {
            continue;
        }
        bool more = (bool)(piece.pads > largest.pads);
        const Piece *smaller = more ? &largest : &piece;
        if (smaller->pads > 0U) {
            open_net(work, smaller);
        }
        largest = more ? piece : largest;
    }
    return pos;
}

/* KiCad can remove the copper of a plated hole from each layer without a
 * connection. Then only the board says if the copper is missing. */
static bool can_be_bare(const CpFabWork *work)
{
    const CpBoardIndex *board = &work->board;
    bool bare = (bool)!work->has_board;
    for (uint32_t i = 0U; work->has_board && i < board->counts.pads && !bare; ++i) {
        bare = (bool)(board->pads[i].unused == CP_BOARD_UNUSED_REMOVE_ALL);
    }
    for (uint32_t i = 0U; work->has_board && i < board->counts.vias && !bare; ++i) {
        bare = (bool)(board->vias[i].unused == CP_BOARD_UNUSED_REMOVE_ALL);
    }
    return bare;
}

static void missing_copper(CpFabWork *work)
{
    bool bare = can_be_bare(work);
    bool unknown = false;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        if (point->drill > 0 && !point->plated) {
            continue;
        }
        work->results.checks[CP_FAB_CONNECTIONS].examined++;
        if (work->point_objects[i] != CP_GERBER_NO_OBJECT) {
            continue;
        }
        if (bare && point->drill > 0) {
            unknown = true;
            continue;
        }
        /* Without the names in the files, an offset can put a point outside of its pad. */
        if (work->pad_name_count == 0U && !point->via) {
            unknown_offset(work);
            continue;
        }
        CpFabFinding finding;
        cp_fab_finding_init(&finding, CP_FAB_CONNECTIONS, CP_FAB_POINT_WITHOUT_COPPER);
        cp_fab_point_name(work, point, finding.object);
        name_of(work, point->net_name, finding.other);
        cp_fab_place(&finding, point->at);
        cp_fab_fail(&work->results, &finding);
    }
    if (unknown && !work->has_board) {
        cp_fab_block(&work->results, CP_FAB_CONNECTIONS, CP_FAB_MISSING_INPUT, "--board");
    }
}

/* The rows of the netlist for the name of a pad on the layer. If it has a row for each
 * pad with this name, no row is missing, but it is not known which of them belongs to
 * this pad. */
typedef enum { ROWS_NONE = 0, ROWS_SOME, ROWS_ALL } Rows;

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static Rows rows_of(CpFabWork *work, size_t layer, uint32_t object)
{
    CpFabPadName name = {0U, 0U, 0U, {0, 0}, CP_FAB_OFFSET_UNKNOWN};
    size_t pads = 0U;
    size_t rows = 0U;
    if (!cp_gerber_step(&work->grid, 2U * work->pad_name_count + work->netlist.count)) {
        return ROWS_ALL;
    }
    for (size_t i = 0U; i < work->pad_name_count; ++i) {
        name = work->pad_names[i].object == object ? work->pad_names[i] : name;
    }
    for (size_t i = 0U; i < work->pad_name_count; ++i) {
        const CpFabPadName *pad = &work->pad_names[i];
        pads += pad->part == name.part && pad->pin == name.pin
            && pad->object >= work->layers[layer].first && pad->object < work->layers[layer].end ? 1U : 0U;
    }
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        rows += point->part == name.part && point->pin == name.pin && on_layer(work, point, layer) ? 1U : 0U;
    }
    if (name.part == 0U || rows == 0U) {
        return ROWS_NONE;
    }
    return rows >= pads ? ROWS_ALL : ROWS_SOME;
}

static bool same_pad(const CpGerberObject *left, const CpGerberObject *right)
{
    return (bool)(left->kind == CP_GERBER_FLASH && right->kind == CP_GERBER_FLASH
                  && left->a.x == right->a.x && left->a.y == right->a.y && left->part == right->part
                  && left->pin == right->pin && left->net == right->net);
}

/* KiCad flashes the separate pieces of a free pad one after the other at its middle, and the
 * netlist has one row for them. Return true when another piece has this row. */
static bool has_row(CpFabWork *work, const CpFabLayer *layer, size_t index)
{
    const CpGerberObject *objects = work->store.objects;
    bool found = false;
    for (size_t i = index; i > layer->first && same_pad(&objects[i - 1U], &objects[index]) && !found
         && cp_gerber_step(&work->grid, 1U); --i) {
        found = work->matched[i - 1U];
    }
    for (size_t i = index + 1U; i < layer->end && same_pad(&objects[i], &objects[index]) && !found
         && cp_gerber_step(&work->grid, 1U); ++i) {
        found = work->matched[i];
    }
    return found;
}

/* A pad of a part that the netlist does not have. The connection check looks
 * only at the pads of the netlist, so it would not see its faults. The areas of one
 * pad can be several objects, so only a name without a row is certainly missing.
 * With the board, cp_fab_missing_rows reports the pads. */
static void missing_points(CpFabWork *work, size_t index)
{
    const CpFabLayer *layer = &work->layers[index];
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        bool flash = (bool)(object->kind == CP_GERBER_FLASH);
        if (!(flash || object->kind == CP_GERBER_REGION) || object->pin == 0U || work->matched[i]
            || has_row(work, layer, i)) {
            continue;
        }
        Rows rows = rows_of(work, index, (uint32_t)i);
        if (flash ? rows == ROWS_ALL : rows == ROWS_SOME) {
            unknown_offset(work);
        } else if (!work->has_board && rows != ROWS_ALL) {
            CpFabFinding finding;
            CpText text;
            cp_fab_finding_init(&finding, CP_FAB_CONNECTIONS, CP_FAB_POINT_MISSING);
            cp_text_init(&text, finding.object, sizeof finding.object);
            cp_text_add(&text, &work->store.names[object->part]);
            cp_text_add(&text, " pin ");
            cp_text_add(&text, &work->store.names[object->pin]);
            cp_fab_text(finding.other, cp_fab_net_name(work, (uint32_t)i));
            cp_fab_place(&finding, object->a);
            cp_fab_fail(&work->results, &finding);
        }
    }
}

/* Look for the points of the netlist only if they can be compared. */
static bool connect_layers(CpFabWork *work, bool with_points)
{
    for (size_t i = 0U; i < work->layer_count; ++i) {
        const CpFabLayer *layer = &work->layers[i];
        if (!cp_gerber_grid_build(&work->grid, &work->store, layer->first, layer->end,
                                  (int32_t)CP_GERBER_TOUCH_NM)) {
            block_copper(work, CP_FAB_LIMIT_REACHED, work->files.files[layer->file].name);
            return false;
        }
        join_layer(work, layer);
        join_holes(work, i);
        if (with_points) {
            find_points(work, i);
        }
    }
    return true;
}

/* The netlist has another name for a net N/C, because it uses this name for no net. */
static bool named_no_net(const CpFabWork *work)
{
    bool found = false;
    for (size_t i = 0U; i < work->netlist.alias_count && !found; ++i) {
        found = cp_text_is(&work->store.names[work->netlist.aliases[i].net], "N/C");
    }
    return found;
}

/* The copper files have one name for the net N/C and for no net. */
static void block_nets(CpFabWork *work)
{
    static const CpFabCheckId checks[] = {
        CP_FAB_CONNECTIONS, CP_FAB_COPPER, CP_FAB_CLEARANCE, CP_FAB_HOLE_CLEARANCE,
        CP_FAB_VIA_HOLE_CLEARANCE, CP_FAB_INNER_HOLE_CLEARANCE, CP_FAB_INNER_VIA_HOLE_CLEARANCE};
    for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
        cp_fab_block(&work->results, checks[i], CP_FAB_MISSING_INPUT, "another name for the net N/C");
    }
}

void cp_fab_connect(CpFabWork *work)
{
    CpFabResults *results = &work->results;
    /* The plated holes connect the layers. Without them, each net would be open. */
    bool with_points = (bool)(work->netlist_ready && work->drills_ready
                              && !cp_fab_no_plated_holes(work));
    work->false_net = (bool)(work->false_net || named_no_net(work));
    if (work->false_net) {
        block_nets(work);
    }
    for (size_t i = 0U; i < work->store.object_count; ++i) {
        work->parents[i] = (uint32_t)i;
        work->matched[i] = false;
    }
    for (size_t i = 0U; i < work->drills.count; ++i) {
        work->hole_objects[i] = CP_GERBER_NO_OBJECT;
    }
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        work->point_objects[i] = CP_GERBER_NO_OBJECT;
    }
    if (!work->copper_ready) {
        return;
    }
    work->copper_ready = (bool)(connect_layers(work, with_points) && !work->grid.incomplete);
    cp_fab_check_search(work);
    if (!work->copper_ready || !with_points) {
        cp_fab_block(results, CP_FAB_CONNECTIONS, CP_FAB_BLOCKED_BY_FILE,
                     work->netlist_ready ? "drill" : "netlist");
        return;
    }
    results->checks[CP_FAB_CONNECTIONS].run = true;
    missing_copper(work);
    missing_points(work, 0U);
    if (work->layer_count > 1U) {
        missing_points(work, work->layer_count - 1U);
    }
    if (work->has_board) {
        cp_fab_missing_rows(work);
    }
    sort_points(work);
    find_shorts(work);
    size_t pos = 0U;
    while (pos < work->netlist.count) {
        pos = net_pieces(work, pos);
    }
}
