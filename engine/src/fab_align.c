#include "fab.h"
#include <stdlib.h>

/* KiCad writes the netlist relative to the drill origin that is saved in the
 * board, also when the other files are absolute. This file finds the origin that
 * agrees with the most holes and pads of the package. The netlist gives the
 * position of a pad, and the copper of the pad can have an offset from it. The holes
 * show the origin exactly, and so do the pads when the board gives their offsets.
 * Without them, all pads can have one common offset, so the pads show only that an
 * origin is possible. Such an origin is used only when it puts each point in its pad:
 * it can support a pass, but never a failure. */

enum {
    ALIGN_SAMPLE = 64,
    ALIGN_TRIES = 8,
    /* A tenth of all steps. The other checks need the rest. */
    ALIGN_STEPS = 100000000,
    ORDER_STEPS = 16,
    /* The time to compare a point with one pad. */
    FIT_STEPS = 8,
    /* The largest offset of a pad without a name. */
    OFFSET_NM = 3000000,
    /* The shapes of a pad that count for its box. */
    PAD_SHAPES = 4,
    /* The characters of a part and of a pin in the netlist. */
    PART_BYTES = CP_FAB_NETLIST_PART,
    PIN_BYTES = CP_FAB_NETLIST_PIN
};

/* The copper that a row of the netlist is for. Another row is for a hole without
 * plating, for a via or for an inner layer. */
enum { ROW_BOTH = 0, ROW_TOP, ROW_BOTTOM, ROW_OTHER };

typedef enum { FIT_NONE = 0, FIT_INSIDE, FIT_MIDDLE } Fit;

/* Some points from all parts of the netlist, and the number of all such points. */
typedef struct {
    uint32_t points[ALIGN_SAMPLE];
    size_t count;
    size_t used;
} Sample;

/* The points that an origin leaves without a hole, outside of their pad, and in
 * their pad but not in its middle. */
typedef struct {
    size_t holes;
    size_t pads;
    size_t aside;
} Misses;

typedef struct {
    int64_t left;
    int64_t bottom;
    int64_t right;
    int64_t top;
} Range;

typedef struct {
    CpFabWork *work;
    /* The drill files have holes without plating, and plated holes. */
    bool drilled[2];
    /* The points with a hole, and those with a pad. */
    Sample holes;
    Sample pads;
    /* The best origin. given is true when it is zero or comes from the board. */
    CpGerberPoint origin;
    Misses misses;
    bool given;
    bool tried;
    /* An origin puts most points in their pads. */
    bool possible;
    /* Different pads have one name in the netlist. */
    bool mixed;
    /* An origin that agrees with all holes, and if there is another one. Few holes can
     * agree with a wrong origin. */
    CpGerberPoint all_holes;
    bool agrees;
    bool several;
    /* The search tried the names of the pads, and it used all its steps. */
    bool named;
    bool ended;
} Align;

/* The position of the name as the netlist has it: its first characters without
 * the spaces around them. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t short_name(CpGerberStore *store, uint32_t name, size_t most)
{
    char text[PART_BYTES + 1] = {0};
    const char *full = &store->names[name];
    size_t len = 0U;
    while (len < most && full[len] != '\0') {
        text[len] = full[len];
        len++;
    }
    if (full[len] == '\0' && len > 0U && text[0] != ' ' && text[len - 1U] != ' ') {
        return name;
    }
    size_t first = 0U;
    while (first < len && text[first] == ' ') {
        first++;
    }
    while (len > first && text[len - 1U] == ' ') {
        len--;
    }
    return cp_gerber_name(store, &text[first], len - first);
}

static uint64_t name_key(uint32_t part, uint32_t pin) // NOLINT(bugprone-easily-swappable-parameters)
{
    return ((uint64_t)part << 32U) | pin;
}

static uint64_t key_at(const CpFabWork *work, size_t index)
{
    return name_key(work->pad_names[index].part, work->pad_names[index].pin);
}

/* Keep the pads of one outer layer. A pad without a name is a hole without a
 * diameter, and the number of its object is in the place of the file. */
static void add_pads(CpFabWork *work, const CpFabLayer *layer)
{
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        bool named = (bool)(object->part != 0U && object->pin != 0U);
        bool image = (bool)(object->kind == CP_GERBER_FLASH || (object->kind == CP_GERBER_REGION && named));
        if (!image || object->function == CP_GERBER_FUNCTION_VIA_PAD || object->shapes == 0U || work->pad_name_count >= (size_t)CP_DRILL_MAX_HOLES
            || work->pads.count >= (size_t)CP_DRILL_MAX_HOLES) {
            continue;
        }
        if (named) {
            CpFabPadName *pad = &work->pad_names[work->pad_name_count];
            pad->part = short_name(&work->store, object->part, (size_t)PART_BYTES);
            pad->pin = short_name(&work->store, object->pin, (size_t)PIN_BYTES);
            pad->object = (uint32_t)i;
            pad->at = object->a;
            pad->offset = CP_FAB_OFFSET_UNKNOWN;
            work->pad_name_count++;
        } else {
            CpDrillHole pad = {object->a, object->a, 0, (uint32_t)i, 0U, 0U, false, false};
            work->pads.holes[work->pads.count] = pad;
            work->pads.count++;
        }
    }
}

/* One step of the sort: put a pad at its position between the pads that are gap
 * apart. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void sink_name(CpFabWork *work, size_t at, size_t gap)
{
    CpFabPadName moved = work->pad_names[at];
    uint64_t key = name_key(moved.part, moved.pin);
    while (at >= gap && key_at(work, at - gap) > key) {
        work->pad_names[at] = work->pad_names[at - gap];
        at -= gap;
    }
    work->pad_names[at] = moved;
}

static void sort_names(CpFabWork *work)
{
    for (size_t gap = cp_fab_first_gap(work->pad_name_count); gap > 0U; gap /= 3U) {
        for (size_t i = gap; i < work->pad_name_count; ++i) {
            sink_name(work, i, gap);
        }
    }
}

/* Two pads of the files have one name in the netlist, but they are not the same pin. */
static bool names_mixed(const CpFabWork *work)
{
    bool mixed = false;
    for (size_t i = 1U; i < work->pad_name_count && !mixed; ++i) {
        const CpGerberObject *a = &work->store.objects[work->pad_names[i - 1U].object];
        const CpGerberObject *b = &work->store.objects[work->pad_names[i].object];
        mixed = (bool)(key_at(work, i - 1U) == key_at(work, i)
                       && (a->part != b->part || a->pin != b->pin || a->net != b->net));
    }
    return mixed;
}

/* Without a place for all pads, use only the holes. */
static void find_pads(CpFabWork *work)
{
    work->pads.count = 0U;
    work->pad_name_count = 0U;
    if (work->layer_count > 0U) {
        add_pads(work, &work->layers[0]);
    }
    if (work->layer_count > 1U) {
        add_pads(work, &work->layers[work->layer_count - 1U]);
    }
    if (work->pads.count >= (size_t)CP_DRILL_MAX_HOLES
        || work->pad_name_count >= (size_t)CP_DRILL_MAX_HOLES) {
        work->pads.count = 0U;
        work->pad_name_count = 0U;
    }
    cp_fab_sort_holes(&work->pads, work->pad_order);
    sort_names(work);
}

/* The first pad with the name of a point, or pad_name_count. */
static size_t first_name(const CpFabWork *work, const CpFabPoint *point)
{
    uint64_t key = name_key(point->part, point->pin);
    size_t low = 0U;
    size_t high = work->pad_name_count;
    while (low < high) {
        size_t middle = low + ((high - low) / 2U);
        if (key_at(work, middle) < key) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    bool found = (bool)(point->part != 0U && point->pin != 0U && low < work->pad_name_count
                        && key_at(work, low) == key);
    return found ? low : work->pad_name_count;
}

/* This pad has the name of the point too. */
static bool same_name(const CpFabWork *work, size_t index, const CpFabPoint *point)
{
    return (bool)(index < work->pad_name_count
                  && key_at(work, index) == name_key(point->part, point->pin));
}

/* The short name of a pad of the board. */
static CpFabPoint board_name(CpFabWork *work, uint32_t pad)
{
    const CpBoardPad *record = &work->board.pads[pad];
    char text[CP_FAB_CELL_CAP];
    char name[CP_FAB_OBJECT_CAP];
    CpFabPoint point = {0};
    size_t len = 0U;
    if (record->footprint >= work->board.counts.footprints
        || !cp_fab_board_text(work, record->number, text)) {
        return point;
    }
    while (len < sizeof text && text[len] != '\0') {
        len++;
    }
    uint32_t part = cp_fab_reference(work, &work->board.footprints[record->footprint], name);
    point.part = short_name(&work->store, part, (size_t)PART_BYTES);
    point.pin = short_name(&work->store, cp_gerber_name(&work->store, text, len), (size_t)PIN_BYTES);
    return point;
}

/* The files have a pad with the name and the net of this pad of the board. */
static bool has_net_pad(CpFabWork *work, uint32_t pad, const CpFabPoint *point, const CpFabLayer *layer)
{
    bool found = false;
    for (size_t i = first_name(work, point); same_name(work, i, point) && !found
         && cp_gerber_step(&work->grid, 1U); ++i) {
        uint32_t object = work->pad_names[i].object;
        found = (bool)(object >= layer->first && object < layer->end
                       && cp_fab_same_net(work, object, work->board.pads[pad].net_name));
    }
    return found;
}

/* The board gives the offset of the copper from the position of a pad. Pads of one pin
 * can have different nets and different offsets. */
static void give_offset(CpFabWork *work, uint32_t pad, const CpFabPoint *point, size_t side)
{
    const CpFabLayer *layer = &work->layers[side];
    CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const CpBoardCopper *copper = cp_board_copper_at(&work->board, ref, (CpBoardLayer)side);
    if (copper == NULL) {
        return;
    }
    int32_t x = copper->center.x - work->board.pads[pad].position.x;
    int32_t y = work->board.pads[pad].position.y - copper->center.y;
    bool nets = has_net_pad(work, pad, point, layer);
    for (size_t i = first_name(work, point); same_name(work, i, point)
         && cp_gerber_step(&work->grid, 1U); ++i) {
        CpFabPadName *name = &work->pad_names[i];
        const CpGerberObject *object = &work->store.objects[name->object];
        if (name->object < layer->first || name->object >= layer->end
            || object->kind != CP_GERBER_FLASH
            || (nets && !cp_fab_same_net(work, name->object, work->board.pads[pad].net_name))) {
            continue;
        }
        CpGerberPoint at = {object->a.x - x, object->a.y - y};
        bool other = (bool)(name->offset == CP_FAB_OFFSET_KNOWN
                            && (name->at.x != at.x || name->at.y != at.y));
        name->offset = other || name->offset == CP_FAB_OFFSET_MIXED ? CP_FAB_OFFSET_MIXED
            : CP_FAB_OFFSET_KNOWN;
        name->at = at;
    }
}

static void give_offsets(CpFabWork *work)
{
    if (!work->has_board || work->layer_count == 0U || work->board.copper_count != work->layer_count) {
        return;
    }
    for (uint32_t i = 0U; i < work->board.counts.pads; ++i) {
        const CpFabPoint point = board_name(work, i);
        give_offset(work, i, &point, 0U);
        if (work->layer_count > 1U) {
            give_offset(work, i, &point, work->layer_count - 1U);
        }
    }
}

static bool in_range(int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(x <= CP_GERBER_MAX_NM && x >= -(int64_t)CP_GERBER_MAX_NM
                  && y <= CP_GERBER_MAX_NM && y >= -(int64_t)CP_GERBER_MAX_NM);
}

static bool same_middle(CpGerberPoint left, CpGerberPoint right)
{
    return (bool)(cp_fab_difference(left.x, right.x) <= (int64_t)CP_FAB_POSITION_NM
                  && cp_fab_difference(left.y, right.y) <= (int64_t)CP_FAB_POSITION_NM);
}

/* The hole of a point in the coordinates of the files, or CP_DRILL_MAX_HOLES. */
static size_t hole_of(CpFabWork *work, const CpFabPoint *point)
{
    const CpDrillList *list = &work->drills;
    size_t i = cp_fab_first_hole(list, work->hole_order, point->at.x - (int32_t)CP_FAB_POSITION_NM);
    while (i < list->count) {
        uint32_t index = work->hole_order[i];
        if (cp_fab_hole_middle(&list->holes[index]).x > point->at.x + (int32_t)CP_FAB_POSITION_NM
            || !cp_gerber_step(&work->grid, 1U)) {
            break;
        }
        if (cp_fab_same_hole(point, &list->holes[index])) {
            return index;
        }
        i++;
    }
    return CP_DRILL_MAX_HOLES;
}

/* The box of a pad. The netlist rounds a position, so the box is a little larger:
 * an offset can put the position on the edge. */
static Range pad_range(const CpFabWork *work, uint32_t object)
{
    const CpGerberObject *pad = &work->store.objects[object];
    Range range = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    for (uint32_t i = 0U; i < pad->shapes && i < (uint32_t)PAD_SHAPES; ++i) {
        const CpGerberShape *shape = &work->store.shapes[pad->shape + i];
        /* The box has only the points of the shape. A round pad is one point. */
        int64_t left = (int64_t)shape->box.left - shape->radius;
        int64_t bottom = (int64_t)shape->box.bottom - shape->radius;
        int64_t right = (int64_t)shape->box.right + shape->radius;
        int64_t top = (int64_t)shape->box.top + shape->radius;
        range.left = left < range.left ? left : range.left;
        range.bottom = bottom < range.bottom ? bottom : range.bottom;
        range.right = right > range.right ? right : range.right;
        range.top = top > range.top ? top : range.top;
    }
    range.left -= (int64_t)CP_FAB_POSITION_NM;
    range.bottom -= (int64_t)CP_FAB_POSITION_NM;
    range.right += (int64_t)CP_FAB_POSITION_NM;
    range.top += (int64_t)CP_FAB_POSITION_NM;
    return range;
}

/* The gap between the copper of a pad and a circle around a point. The connections
 * use the same true shape. */
static double pad_gap(CpFabWork *work, uint32_t object, CpGerberPoint at, int32_t radius)
{
    const CpGerberProbe probe = {at, at, radius};
    return cp_gerber_probe_gap(&work->grid, &probe, object);
}

static Fit fit_of(CpFabWork *work, const CpFabPadName *pad, CpGerberPoint at)
{
    bool flash = (bool)(work->store.objects[pad->object].kind == CP_GERBER_FLASH);
    if (flash && pad->offset != CP_FAB_OFFSET_MIXED && same_middle(pad->at, at)) {
        return FIT_MIDDLE;
    }
    Range range = pad_range(work, pad->object);
    bool near = (bool)(at.x >= range.left && at.x <= range.right && at.y >= range.bottom
                       && at.y <= range.top);
    return near && pad_gap(work, pad->object, at, (int32_t)CP_FAB_POSITION_NM) <= 0.0
        ? FIT_INSIDE : FIT_NONE;
}

/* The pad of a point in the coordinates of the files. A pad with a name belongs
 * only to the points with this name. */
static Fit pad_of(CpFabWork *work, const CpFabPoint *point, CpGerberPoint *middle)
{
    Fit best = FIT_NONE;
    size_t i = first_name(work, point);
    bool named = (bool)(i < work->pad_name_count);
    while (named && best != FIT_MIDDLE && same_name(work, i, point)
           && cp_gerber_step(&work->grid, FIT_STEPS)) {
        Fit fit = fit_of(work, &work->pad_names[i], point->at);
        *middle = fit > best ? work->pad_names[i].at : *middle;
        best = fit > best ? fit : best;
        i++;
    }
    const CpDrillList *list = &work->pads;
    i = named ? list->count
        : cp_fab_first_hole(list, work->pad_order, point->at.x - (int32_t)OFFSET_NM);
    while (i < list->count && best != FIT_MIDDLE && cp_gerber_step(&work->grid, FIT_STEPS)) {
        const CpDrillHole *pad = &list->holes[work->pad_order[i]];
        if (pad->a.x > point->at.x + (int32_t)OFFSET_NM) {
            break;
        }
        const CpFabPadName nameless = {0U, 0U, pad->file, pad->a, CP_FAB_OFFSET_UNKNOWN};
        Fit fit = fit_of(work, &nameless, point->at);
        *middle = fit > best ? pad->a : *middle;
        best = fit > best ? fit : best;
        i++;
    }
    return best;
}

/* When a drill file is missing, its holes do not speak against an origin. The copper
 * of a pad with a hole counts only if the files have its name. */
static bool uses(const Align *align, const CpFabPoint *point, bool hole)
{
    const CpFabWork *work = align->work;
    if (hole) {
        return (bool)(point->drill > 0 && align->drilled[point->plated ? 1 : 0]);
    }
    return point->drill > 0 ? (bool)(first_name(work, point) < work->pad_name_count)
        : (bool)(work->pads.count + work->pad_name_count > 0U);
}

static void add_point(Align *align, size_t index, bool hole, CpGerberPoint origin, Misses *misses)
{
    CpFabWork *work = align->work;
    CpFabPoint moved = work->netlist.points[index];
    int64_t x = (int64_t)moved.at.x + origin.x;
    int64_t y = (int64_t)moved.at.y + origin.y;
    CpGerberPoint middle = {0, 0};
    Fit fit = FIT_NONE;
    if (in_range(x, y) && cp_gerber_step(&work->grid, ORDER_STEPS)) {
        moved.at.x = (int32_t)x;
        moved.at.y = (int32_t)y;
        if (hole) {
            fit = hole_of(work, &moved) < (size_t)CP_DRILL_MAX_HOLES ? FIT_MIDDLE : FIT_NONE;
        } else {
            fit = pad_of(work, &moved, &middle);
        }
    }
    misses->holes += hole && fit == FIT_NONE ? 1U : 0U;
    misses->pads += !hole && fit == FIT_NONE ? 1U : 0U;
    misses->aside += fit == FIT_INSIDE ? 1U : 0U;
}

static size_t total(const Misses *misses)
{
    return misses->holes + misses->pads;
}

/* Less than half of the points are missed. */
static bool most(size_t missed, size_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(2U * missed < count);
}

/* The holes or the middles of the pads show the origin exactly. */
static bool certain(const Align *align, const Misses *misses)
{
    return (bool)(most(misses->holes, align->holes.used)
                  || most(misses->pads + misses->aside, align->pads.used));
}

/* An origin that KiCad can use for this board needs only the boxes of the pads. */
static bool accepted(const Align *align, const Misses *misses, bool given)
{
    return (bool)(certain(align, misses) || (given && most(misses->pads, align->pads.used)));
}

/* Most points of a sample agree with the origin. */
static bool sample_agrees(Align *align, bool hole, CpGerberPoint origin)
{
    const Sample *sample = hole ? &align->holes : &align->pads;
    Misses misses = {0U, 0U, 0U};
    for (size_t i = 0U; i < sample->count; ++i) {
        add_point(align, sample->points[i], hole, origin, &misses);
        if (2U * total(&misses) >= sample->count) {
            return false;
        }
    }
    return (bool)(sample->count > 0U);
}

/* Compare all points. In a regular grid, an origin that is wrong by one row agrees
 * with most of them. Stop when there are more misses than for an accepted origin, but
 * not before a hole speaks against the origin. */
static bool count_misses(Align *align, CpGerberPoint origin, Misses *misses)
{
    CpFabWork *work = align->work;
    bool before = (bool)(align->tried && accepted(align, &align->misses, align->given));
    size_t least = before ? total(&align->misses) : SIZE_MAX;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        if (!cp_gerber_step(&work->grid, ORDER_STEPS) || work->grid.steps >= (uint64_t)ALIGN_STEPS) {
            return false;
        }
        bool holes = (bool)(align->holes.used == 0U || misses->holes > align->misses.holes);
        if (total(misses) > least && holes) {
            return false;
        }
        const CpFabPoint *point = &work->netlist.points[i];
        if (uses(align, point, true)) {
            add_point(align, i, true, origin, misses);
        }
        if (uses(align, point, false)) {
            add_point(align, i, false, origin, misses);
        }
    }
    return (bool)!work->grid.incomplete;
}

/* Without a pad, only the holes speak against the origin of the board. Then the
 * drill files can be the wrong ones. When as many points agree with both origins,
 * the middles of the pads can have a common offset, so keep the given one. */
static bool better(const Align *align, const Misses *misses, bool given)
{
    bool now = accepted(align, misses, given);
    bool before = (bool)(align->tried && accepted(align, &align->misses, align->given));
    if (!align->tried || now != before) {
        return (bool)(!align->tried || now);
    }
    bool prior = (bool)(before && align->given && !given);
    if (prior && align->work->has_board && align->pads.used == 0U) {
        return false;
    }
    /* A hole is always at its position, but the copper of a pad can have an offset. */
    bool holes = most(misses->holes, align->holes.used);
    if (holes != most(align->misses.holes, align->holes.used)) {
        return holes;
    }
    if (total(misses) == total(&align->misses)) {
        return (bool)(!prior && misses->aside < align->misses.aside);
    }
    return (bool)(total(misses) < total(&align->misses));
}

static void try_origin(Align *align, CpGerberPoint origin, bool given)
{
    Misses misses = {0U, 0U, 0U};
    if (!given && !sample_agrees(align, true, origin) && !sample_agrees(align, false, origin)) {
        return;
    }
    if (!count_misses(align, origin, &misses)) {
        return;
    }
    bool possible = most(misses.pads, align->pads.used);
    align->possible = (bool)(align->possible || possible);
    if (align->holes.used > 0U && misses.holes == 0U) {
        align->several = (bool)(align->several
                                || (align->agrees && !same_middle(align->all_holes, origin)));
        align->all_holes = align->agrees ? align->all_holes : origin;
        align->agrees = true;
    }
    if (better(align, &misses, given)) {
        align->origin = origin;
        align->misses = misses;
        align->given = given;
        align->tried = true;
    }
}

/* The search can find a better origin and has steps for it. The netlist has only the
 * first characters of a name, so the names alone do not end the search. */
static bool can_try(const Align *align)
{
    bool done = (bool)(align->tried && accepted(align, &align->misses, align->given)
                       && total(&align->misses) == 0U);
    return (bool)(!done && !align->work->grid.incomplete
                  && align->work->grid.steps < (uint64_t)ALIGN_STEPS);
}

static void add_corner(CpGerberBox *box, CpGerberPoint at)
{
    box->left = at.x < box->left ? at.x : box->left;
    box->right = at.x > box->right ? at.x : box->right;
    box->bottom = at.y < box->bottom ? at.y : box->bottom;
    box->top = at.y > box->top ? at.y : box->top;
}

/* Try the origins that put the outer points on the outer holes, or on the outer
 * pads without a name. If nothing is missing there, one of them is correct, also in
 * a large grid. The netlist does not have each hole without plating. */
static void try_corners(Align *align, bool hole)
{
    const CpFabWork *work = align->work;
    const CpDrillList *list = hole ? &work->drills : &work->pads;
    CpGerberBox points = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    CpGerberBox places = points;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        if (uses(align, point, hole) && (!hole || point->plated)) {
            add_corner(&points, point->at);
        }
    }
    for (size_t i = 0U; i < list->count; ++i) {
        if (!hole || list->holes[i].plated) {
            add_corner(&places, cp_fab_hole_middle(&list->holes[i]));
        }
    }
    if (points.left > points.right || places.left > places.right) {
        return;
    }
    const int64_t x[2] = {(int64_t)places.left - points.left, (int64_t)places.right - points.right};
    const int64_t y[2] = {(int64_t)places.bottom - points.bottom, (int64_t)places.top - points.top};
    for (size_t i = 0U; i < 4U && can_try(align); ++i) {
        if (in_range(x[i % 2U], y[i / 2U])) {
            CpGerberPoint origin = {(int32_t)x[i % 2U], (int32_t)y[i / 2U]};
            try_origin(align, origin, false);
        }
    }
}

/* Try the origin that puts one point on each hole, or on each pad without a name,
 * in turn. */
static void try_places(Align *align, const CpFabPoint *point, bool hole)
{
    const CpDrillList *list = hole ? &align->work->drills : &align->work->pads;
    CpGerberPoint last = {0, 0};
    for (size_t i = 0U; i < list->count && can_try(align); ++i) {
        const CpDrillHole *place = &list->holes[i];
        CpFabPoint moved = *point;
        moved.at = cp_fab_hole_middle(place);
        int64_t x = (int64_t)moved.at.x - point->at.x;
        int64_t y = (int64_t)moved.at.y - point->at.y;
        if ((hole && !cp_fab_same_hole(&moved, place)) || !in_range(x, y)) {
            continue;
        }
        CpGerberPoint origin = {(int32_t)x, (int32_t)y};
        if (origin.x != last.x || origin.y != last.y) {
            try_origin(align, origin, false);
        }
        last = origin;
    }
}

/* The origins that put the point in the box of the pad. */
static Range origins_of(const CpFabWork *work, const CpFabPoint *point, size_t index)
{
    Range range = pad_range(work, work->pad_names[index].object);
    range.left -= point->at.x;
    range.right -= point->at.x;
    range.bottom -= point->at.y;
    range.top -= point->at.y;
    return range;
}

static Range common_part(const Range *left, const Range *right)
{
    Range both;
    both.left = left->left > right->left ? left->left : right->left;
    both.bottom = left->bottom > right->bottom ? left->bottom : right->bottom;
    both.right = left->right < right->right ? left->right : right->right;
    both.top = left->top < right->top ? left->top : right->top;
    return both;
}

/* Keep the origins that agree with a point too. Parts can have one short name, so
 * the point is used only when one of the pads with its name is possible. */
static void narrow(CpFabWork *work, const CpFabPoint *point, Range *all)
{
    Range kept = *all;
    size_t found = 0U;
    for (size_t i = first_name(work, point); same_name(work, i, point) && found < 2U
         && cp_gerber_step(&work->grid, 1U); ++i) {
        Range next = origins_of(work, point, i);
        Range both = common_part(all, &next);
        if (both.left <= both.right && both.bottom <= both.top) {
            kept = both;
            found++;
        }
    }
    *all = found == 1U ? kept : *all;
}

/* When all pads have an offset, no middle shows the origin. Then look for an origin
 * that puts all points in their pads. */
static void try_boxes(Align *align, Range range)
{
    CpFabWork *work = align->work;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        if (!cp_gerber_step(&work->grid, ORDER_STEPS) || work->grid.steps >= (uint64_t)ALIGN_STEPS) {
            return;
        }
        narrow(work, &work->netlist.points[i], &range);
    }
    int64_t x = (range.left + range.right) / 2;
    int64_t y = (range.bottom + range.top) / 2;
    if (in_range(x, y)) {
        CpGerberPoint origin = {(int32_t)x, (int32_t)y};
        try_origin(align, origin, false);
    }
}

/* Try the origins that put a point on the pads with its name. */
static void try_names(Align *align, const CpFabPoint *point)
{
    const CpFabWork *work = align->work;
    for (size_t i = first_name(work, point); same_name(work, i, point) && can_try(align); ++i) {
        CpGerberPoint at = work->pad_names[i].at;
        int64_t x = (int64_t)at.x - point->at.x;
        int64_t y = (int64_t)at.y - point->at.y;
        if (in_range(x, y)) {
            CpGerberPoint origin = {(int32_t)x, (int32_t)y};
            try_origin(align, origin, false);
        }
        if (can_try(align)) {
            try_boxes(align, origins_of(work, point, i));
        }
    }
}

static void take_sample(const Align *align, bool hole, Sample *sample)
{
    const CpFabWork *work = align->work;
    size_t seen = 0U;
    *sample = (Sample){{0U}, 0U, 0U};
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        sample->used += uses(align, &work->netlist.points[i], hole) ? 1U : 0U;
    }
    size_t step = (sample->used / (size_t)ALIGN_SAMPLE) + 1U;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        if (!uses(align, &work->netlist.points[i], hole)) {
            continue;
        }
        if (seen % step == 0U && sample->count < (size_t)ALIGN_SAMPLE) {
            sample->points[sample->count] = (uint32_t)i;
            sample->count++;
        }
        seen++;
    }
}

/* KiCad uses the drill origin of the board or no origin for the other files, so a
 * board leaves two possible origins. Without a board, or when it has another drill
 * origin now, compare the holes and the pads. */
static void find_origin(Align *align)
{
    CpBoardPoint board = {0, 0};
    const CpGerberPoint zero = {0, 0};
    const CpFabPoint *points = align->work->netlist.points;
    for (size_t i = 0U; i < align->work->drills.count; ++i) {
        align->drilled[align->work->drills.holes[i].plated ? 1 : 0] = true;
    }
    take_sample(align, true, &align->holes);
    take_sample(align, false, &align->pads);
    try_origin(align, zero, true);
    if (cp_fab_drill_origin(align->work, &board)) {
        CpGerberPoint origin = {board.x, -board.y};
        try_origin(align, origin, true);
    }
    /* One point can be a pad or a hole that is missing in the files. */
    for (size_t i = 0U; i < align->pads.count && i < (size_t)ALIGN_TRIES; ++i) {
        try_names(align, &points[align->pads.points[i]]);
    }
    align->named = (bool)(align->work->pad_name_count > 0U
                          && align->work->grid.steps < (uint64_t)ALIGN_STEPS);
    try_corners(align, true);
    try_corners(align, false);
    for (size_t i = 0U; i < align->holes.count && i < (size_t)ALIGN_TRIES; ++i) {
        try_places(align, &points[align->holes.points[i]], true);
    }
    for (size_t i = 0U; i < align->pads.count && i < (size_t)ALIGN_TRIES; ++i) {
        try_places(align, &points[align->pads.points[i]], false);
    }
    align->ended = (bool)(align->work->grid.steps >= (uint64_t)ALIGN_STEPS);
}

/* The place in the files that belongs to a point, if they have the same middle. */
static bool place_of(const Align *align, const CpFabPoint *point, CpGerberPoint *place)
{
    CpFabWork *work = align->work;
    CpFabPoint moved = *point;
    bool hole = most(align->misses.holes, align->holes.used);
    int64_t x = (int64_t)moved.at.x + align->origin.x;
    int64_t y = (int64_t)moved.at.y + align->origin.y;
    if (!uses(align, point, hole) || !in_range(x, y) || !cp_gerber_step(&work->grid, ORDER_STEPS)) {
        return false;
    }
    moved.at.x = (int32_t)x;
    moved.at.y = (int32_t)y;
    if (hole) {
        size_t index = hole_of(work, &moved);
        if (index < (size_t)CP_DRILL_MAX_HOLES) {
            *place = cp_fab_hole_middle(&work->drills.holes[index]);
        }
        return (bool)(index < (size_t)CP_DRILL_MAX_HOLES);
    }
    return (bool)(pad_of(work, &moved, place) == FIT_MIDDLE);
}

/* Each position of the netlist is rounded, so use the mean of all pairs, if as many
 * points agree with it. */
static CpGerberPoint mean_origin(Align *align)
{
    int64_t x = 0;
    int64_t y = 0;
    int64_t count = 0;
    for (size_t i = 0U; i < align->work->netlist.count; ++i) {
        const CpFabPoint *point = &align->work->netlist.points[i];
        CpGerberPoint place = {0, 0};
        if (place_of(align, point, &place)) {
            x += (int64_t)place.x - point->at.x;
            y += (int64_t)place.y - point->at.y;
            count++;
        }
    }
    CpGerberPoint mean = align->origin;
    if (count > 0) {
        mean.x = (int32_t)(x / count);
        mean.y = (int32_t)(y / count);
    }
    Misses misses = {0U, 0U, 0U};
    bool counted = count_misses(align, mean, &misses);
    return counted && total(&misses) <= total(&align->misses) ? mean : align->origin;
}

static void move_netlist(CpFabWork *work, CpGerberPoint origin)
{
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        CpGerberPoint *at = &work->netlist.points[i].at;
        int64_t x = (int64_t)at->x + origin.x;
        int64_t y = (int64_t)at->y + origin.y;
        at->x = (int32_t)(x > CP_GERBER_MAX_NM ? CP_GERBER_MAX_NM : x);
        at->y = (int32_t)(y > CP_GERBER_MAX_NM ? CP_GERBER_MAX_NM : y);
        at->x = at->x < -(int32_t)CP_GERBER_MAX_NM ? -(int32_t)CP_GERBER_MAX_NM : at->x;
        at->y = at->y < -(int32_t)CP_GERBER_MAX_NM ? -(int32_t)CP_GERBER_MAX_NM : at->y;
    }
}

/* Without the origin, a comparison of the positions would give false failures. */
static void leave_netlist(CpFabWork *work, bool ended)
{
    CpFabCode reason = ended ? CP_FAB_LIMIT_REACHED : CP_FAB_MISSING_INPUT;
    const char *object = work->has_board ? "--board with the drill origin of the export" : "--board";
    object = ended ? "origin of the netlist" : object;
    cp_fab_count_holes(work);
    cp_fab_block(&work->results, CP_FAB_DRILL, reason, object);
    cp_fab_block(&work->results, CP_FAB_CONNECTIONS, reason, object);
    work->netlist_ready = false;
}

/* The drill files have holes for most points, but no origin puts them there. */
static bool other_holes(const Align *align)
{
    return (bool)(align->holes.used > 0U && 2U * align->work->drills.count > align->holes.used);
}

/* The holes show the origin. The pads do it only when the board gives their offsets, or
 * when they agree with an origin that KiCad can use for this board. */
static bool exact(const Align *align)
{
    const CpFabWork *work = align->work;
    size_t known = 0U;
    for (size_t i = 0U; i < work->pad_name_count; ++i) {
        known += work->pad_names[i].offset == CP_FAB_OFFSET_KNOWN ? 1U : 0U;
    }
    bool offsets = (bool)(align->given || 2U * known > work->pad_name_count);
    return (bool)((!align->several && most(align->misses.holes, align->holes.used))
                  || (work->has_board && offsets && certain(align, &align->misses)));
}

/* Each point of a correct netlist is near the pads with its name for one origin. Look
 * if this is so for most points, with the origin of one of them. */
static bool near_names(const Align *align, CpGerberPoint origin)
{
    CpFabWork *work = align->work;
    const int64_t reach = 2 * (int64_t)OFFSET_NM;
    size_t used = 0U;
    size_t near = 0U;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        size_t first = first_name(work, point);
        bool found = false;
        for (size_t j = first; same_name(work, j, point) && !found
             && cp_gerber_step(&work->grid, 1U); ++j) {
            CpGerberPoint at = work->pad_names[j].at;
            found = (bool)(llabs((int64_t)at.x - point->at.x - origin.x) <= reach
                           && llabs((int64_t)at.y - point->at.y - origin.y) <= reach);
        }
        used += first < work->pad_name_count ? 1U : 0U;
        near += found ? 1U : 0U;
    }
    return (bool)(2U * near > used);
}

static bool can_be_near(const Align *align)
{
    const CpFabWork *work = align->work;
    bool near = false;
    for (size_t i = 0U; i < align->pads.count && i < (size_t)ALIGN_TRIES && !near; ++i) {
        const CpFabPoint *point = &work->netlist.points[align->pads.points[i]];
        size_t first = first_name(work, point);
        if (first < work->pad_name_count) {
            CpGerberPoint at = work->pad_names[first].at;
            int64_t x = (int64_t)at.x - point->at.x;
            int64_t y = (int64_t)at.y - point->at.y;
            CpGerberPoint origin = {(int32_t)x, (int32_t)y};
            near = (bool)(in_range(x, y) && near_names(align, origin));
        }
    }
    return near;
}

/* The files cannot be correct with the best origin, or nothing speaks against it. */
static bool usable(const Align *align, bool found)
{
    bool inside = (bool)(total(&align->misses) == 0U && !align->mixed);
    bool wrong = (bool)(!align->ended && other_holes(align));
    return (bool)(found && (exact(align) || inside || wrong));
}

static bool unknown_origin(const Align *align, bool found)
{
    if (found) {
        return (bool)!usable(align, found);
    }
    return (bool)((align->ended && !align->named)
                  || (!other_holes(align) && (align->possible || can_be_near(align))));
}

void cp_fab_align_netlist(CpFabWork *work)
{
    static Align align;
    align = (Align){.work = work};
    work->netlist_origin = align.origin;
    if (!work->netlist_ready) {
        return;
    }
    find_pads(work);
    give_offsets(work);
    align.mixed = names_mixed(work);
    find_origin(&align);
    if (work->grid.incomplete || align.holes.used + align.pads.used == 0U) {
        return;
    }
    bool found = (bool)(align.tried && accepted(&align, &align.misses, align.given));
    if (unknown_origin(&align, found)) {
        leave_netlist(work, (bool)(align.ended && !align.possible));
        return;
    }
    /* A netlist of another board stays in its place and gives failures. */
    if (!found) {
        return;
    }
    CpGerberPoint origin = mean_origin(&align);
    if (cp_fab_difference(origin.x, 0) > (int64_t)CP_FAB_POSITION_NM
        || cp_fab_difference(origin.y, 0) > (int64_t)CP_FAB_POSITION_NM) {
        work->netlist_origin = origin;
        move_netlist(work, origin);
    }
}

static bool same_net(const CpFabWork *work, const CpFabPoint *point, uint32_t object)
{
    uint32_t net = work->store.objects[object].net;
    return cp_fab_no_net(work, net) ? (bool)(point->net == 0U)
        : cp_fab_short_net(&work->store.names[point->net_name], &work->store.names[net]);
}

CpFabNamed cp_fab_named_pad(CpFabWork *work, const CpFabPoint *point, const CpFabLayer *layer,
                            uint32_t *object)
{
    CpFabNamed best = CP_FAB_NAMED_NONE;
    /* Pads of one pin can cover each other. Then the pad with the net of the point is
     * better, and then the pad at the position, and the pad that has no point yet. */
    int rank = -1;
    int32_t radius = point->drill > 0 ? point->drill / 2 : (int32_t)CP_FAB_POSITION_NM;
    for (size_t i = first_name(work, point); same_name(work, i, point)
         && cp_gerber_step(&work->grid, 1U); ++i) {
        const CpFabPadName *pad = &work->pad_names[i];
        if (pad->object < layer->first || pad->object >= layer->end) {
            continue;
        }
        double gap = pad_gap(work, pad->object, point->at, radius);
        bool middle = (bool)(pad->offset != CP_FAB_OFFSET_MIXED && same_middle(pad->at, point->at));
        bool known = (bool)(pad->offset == CP_FAB_OFFSET_KNOWN);
        CpFabNamed next = !known && gap <= (double)OFFSET_NM ? CP_FAB_NAMED_NEAR : CP_FAB_NAMED_NONE;
        next = gap <= 0.0 ? CP_FAB_NAMED_HERE : next;
        next = middle && (known || gap <= 0.0) ? CP_FAB_NAMED_MIDDLE : next;
        int order = (same_net(work, point, pad->object) ? 8 : 0) + (next >= CP_FAB_NAMED_HERE ? 4 : 0)
            + (next == CP_FAB_NAMED_MIDDLE ? 2 : 0) + (work->matched[pad->object] ? 0 : 1);
        if (next != CP_FAB_NAMED_NONE && order > rank) {
            best = next;
            rank = order;
            *object = pad->object;
        }
    }
    return best;
}

/* The place of the copper of a pad, as a row of the netlist gives it. */
static size_t side_of_pad(const CpFabWork *work, uint32_t pad)
{
    const CpBoardIndex *board = &work->board;
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    bool top = (bool)(cp_board_copper_at(board, ref, (CpBoardLayer)0) != NULL);
    bool bottom = (bool)(board->copper_count > 1U
                         && cp_board_copper_at(board, ref, (CpBoardLayer)(board->copper_count - 1U)) != NULL);
    if (top && bottom) {
        return ROW_BOTH;
    }
    return top ? ROW_TOP : (bottom ? ROW_BOTTOM : ROW_OTHER);
}

static size_t side_of_row(const CpFabWork *work, const CpFabPoint *point)
{
    if ((point->drill > 0 && !point->plated) || point->part == 0U || point->pin == 0U) {
        return ROW_OTHER;
    }
    if (point->side <= 1U) {
        return point->side == 0U ? ROW_BOTH : ROW_TOP;
    }
    return point->side >= work->board.copper_count ? ROW_BOTTOM : ROW_OTHER;
}

/* Put the pads of the board in the place of the pads of the files. */
static void take_board_pads(CpFabWork *work)
{
    const CpBoardIndex *board = &work->board;
    work->pad_name_count = 0U;
    for (uint32_t i = 0U; i < board->counts.pads; ++i) {
        const CpFabPoint name = board_name(work, i);
        if (name.part != 0U && name.pin != 0U && board->pads[i].type != CP_BOARD_PAD_NP_THRU_HOLE
            && side_of_pad(work, i) != ROW_OTHER) {
            const CpFabPadName pad = {name.part, name.pin, i, {0, 0}, CP_FAB_OFFSET_UNKNOWN};
            work->pad_names[work->pad_name_count] = pad;
            work->matched[work->pad_name_count] = false;
            work->pad_name_count++;
        }
    }
    sort_names(work);
}

/* Mark a pad with this name that has no row yet. */
static void take_row(CpFabWork *work, const CpFabPoint *point)
{
    size_t side = side_of_row(work, point);
    bool open = (bool)(side != ROW_OTHER);
    for (size_t k = first_name(work, point); open && same_name(work, k, point)
         && cp_gerber_step(&work->grid, 1U); ++k) {
        if (!work->matched[k] && side_of_pad(work, work->pad_names[k].object) == side) {
            work->matched[k] = true;
            open = false;
        }
    }
}

void cp_fab_missing_rows(CpFabWork *work)
{
    if (work->board.counts.pads > (uint32_t)CP_DRILL_MAX_HOLES) {
        cp_fab_block(&work->results, CP_FAB_CONNECTIONS, CP_FAB_LIMIT_REACHED, "pads of the board");
        return;
    }
    take_board_pads(work);
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        take_row(work, &work->netlist.points[i]);
    }
    /* After the last step, a row can be without its pad. */
    for (size_t k = 0U; k < work->pad_name_count && !work->grid.incomplete; ++k) {
        const CpBoardPad *pad = &work->board.pads[work->pad_names[k].object];
        if (!work->matched[k]) {
            CpFabFinding finding;
            cp_fab_finding_init(&finding, CP_FAB_CONNECTIONS, CP_FAB_POINT_MISSING);
            cp_fab_pad_name(work, work->pad_names[k].object, finding.object);
            cp_fab_board_name(work, pad->net_name, finding.other);
            finding.has_position = true;
            finding.x = pad->position.x;
            finding.y = pad->position.y;
            cp_fab_fail(&work->results, &finding);
        }
    }
}
