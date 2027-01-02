#include "measure_mechanics.h"
#include "measure_yard.h"

/* The outlines of the parts: overlapping courtyards, and the height of the parts in an area. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    /* What the outlines of the parts depend on: also the names of the layers and the edge. */
    YARD_READS = CP_MEASURE_READ_PARTS | CP_MEASURE_READ_EDGE | CP_MEASURE_READ_STACK,
    FRONT = 1,
    BACK = 2,
    RINGS = 24,       /* Places for a part: rings around its old place, 0.5 mm apart. */
    RING_PLACES = 32,
    RING_STEP = 500000,
    TRIES = 4,        /* Pairs for which a new place is searched. */
    POINTS_MAX = 512  /* A part with more points in its outlines is a drawing in copper. */
};

/* ---- All parts ----------------------------------------------------------------------- */

/* The parts that could not be read. */
typedef struct {
    size_t count;
    uint32_t first;
    bool full;
} Unread;

/* An open courtyard, or neither a courtyard nor shapes. A part with only pads has no shapes. */
static CpYardState read_part(CpMeasure *m, uint32_t part)
{
    const CpYardSide front = {part, false};
    const CpYardSide back = {part, true};
    const uint32_t yards = m->yard_count;
    const CpYardState one = cp_yard_read(m, front);
    const CpYardState two = cp_yard_read(m, back);
    const CpYardState state = one > two ? one : two;
    if (state != CP_YARD_FOUND) {
        m->yard_count = yards;
    }
    return state;
}

/* A part that is not fitted has no body. */
static Unread read_parts(CpMeasure *m)
{
    Unread unread = {0U, CP_BOARD_NONE, false};
    cp_yard_clear(m);
    for (uint32_t i = 0U; !unread.full && i < m->index->counts.footprints; ++i) {
        const CpYardState state = cp_measure_is_fitted(m, i) ? read_part(m, i) : CP_YARD_EMPTY;
        unread.full = (bool)(state == CP_YARD_FULL);
        if (state == CP_YARD_PADS || state == CP_YARD_UNKNOWN) {
            unread.first = unread.count == 0U ? i : unread.first;
            unread.count++;
        }
    }
    return unread;
}

/* ---- Overlapping courtyards ---------------------------------------------------------- */

/* The step through the pairs of outlines that overlap. Start with {0}. */
typedef struct {
    uint32_t one;
    uint32_t two;
    CpBoardPoint at;
} Overlap;

/* The outline of the same part on the front, or the same number. */
static uint32_t front_of(const CpMeasure *m, uint32_t yard)
{
    if (yard == 0U || yard >= m->yard_count) {
        return yard;
    }
    const bool pair = (bool)(m->yards[yard].bottom
                             && m->yards[yard - 1U].part == m->yards[yard].part);
    return pair ? yard - 1U : yard;
}

/* The two parts already count on the front. */
static bool is_repeated(const CpMeasure *m, const Overlap *step)
{
    const uint32_t one = front_of(m, step->one);
    const uint32_t two = front_of(m, step->two);
    CpBoardPoint at = {0, 0};
    return (bool)(one != step->one && two != step->two
                  && cp_yard_overlap(m, &m->yards[one], &m->yards[two], &at));
}

/* With subjects, one part of the pair must be a subject. */
static bool is_wanted(const CpMeasure *m, const Overlap *step)
{
    uint32_t i = 0U;
    return (bool)(!cp_measure_object_next(m, (unsigned)SUBJECT, &i)
                  || cp_measure_is_subject_part(m, m->yards[step->one].part)
                  || cp_measure_is_subject_part(m, m->yards[step->two].part));
}

static bool is_overlap(const CpMeasure *m, Overlap *step)
{
    const CpMeasureYard *one = &m->yards[step->one];
    const CpMeasureYard *two = &m->yards[step->two];
    return (bool)(one->bottom == two->bottom && one->part != two->part
                  && cp_yard_overlap(m, one, two, &step->at) && is_wanted(m, step)
                  && !is_repeated(m, step));
}

static bool overlap_next(const CpMeasure *m, Overlap *step)
{
    while (step->one < m->yard_count) {
        step->two = step->two < step->one ? step->one + 1U : step->two + 1U;
        if (step->two >= m->yard_count) {
            step->one++;
            step->two = step->one;
        } else if (is_overlap(m, step)) {
            return true;
        }
    }
    return false;
}

static CpBoardRef part_ref(uint32_t part)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    return ref;
}

static void say_overlap(CpMeasure *m, const Overlap *step)
{
    cp_measure_say(m, "The courtyards of ");
    cp_measure_say_object(m, part_ref(m->yards[step->one].part));
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, part_ref(m->yards[step->two].part));
    cp_measure_say(m, " overlap.");
}

static void place_overlap(CpMeasure *m, const Overlap *step)
{
    const CpBoardLayer layer =
        m->yards[step->one].bottom ? (CpBoardLayer)(m->index->copper_count - 1U) : 0U;
    const CpMeasurePlace place = {step->at, layer, part_ref(m->yards[step->one].part),
                                  part_ref(m->yards[step->two].part)};
    cp_measure_place(m, &place);
}

static void say_unread(CpMeasure *m, const Unread *unread)
{
    if (unread->count == 0U) {
        return;
    }
    cp_measure_skipped(m, unread->count);
    cp_measure_say_object(m, part_ref(unread->first));
    if (unread->count > 1U) {
        cp_measure_say(m, " and ");
        cp_measure_say_count(m, unread->count - 1U, "other part");
    }
    cp_measure_say(m, unread->count > 1U
                   ? " have an open courtyard, or no courtyard and no shapes."
                   : " has an open courtyard, or no courtyard and no shapes.");
}

/* The parts that were compared. */
static size_t count_parts(const CpMeasure *m)
{
    size_t parts = 0U;
    for (uint32_t i = 0U; i < m->yard_count; ++i) {
        parts += front_of(m, i) == i ? 1U : 0U;
    }
    return parts;
}

void cp_mech_overlaps(CpMeasure *m)
{
    Overlap step = {0U, 0U, {0, 0}};
    size_t pairs = 0U;
    cp_measure_reads(m, (unsigned)YARD_READS);
    const Unread unread = read_parts(m);
    if (unread.full) {
        cp_measure_give_up(m, "The courtyards have too many points.");
        return;
    }
    cp_measure_examined(m, count_parts(m));
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        if (m->objects[i].part != CP_BOARD_NONE) {
            cp_measure_compared(m, &m->objects[i]); /* A net has no courtyard. */
        }
    }
    while (overlap_next(m, &step)) {
        if (pairs == 0U) {
            say_overlap(m, &step);
        }
        place_overlap(m, &step);
        pairs++;
    }
    cp_measure_count(m, pairs);
    say_unread(m, &unread);
}

/* ---- A new place --------------------------------------------------------------------- */

/* The outline is not on that of another part, and not in the area number area of
 * CpMeasure.yards. */
static bool is_yard_clear(const CpMeasure *m, const CpMeasureYard *own, uint32_t area)
{
    bool clear = true;
    for (uint32_t i = 0U; clear && i < m->yard_count; ++i) {
        const CpMeasureYard *other = &m->yards[i];
        CpBoardPoint at = {0, 0};
        clear = (bool)(other->part == own->part || (i != area && other->bottom != own->bottom)
                       || !cp_yard_overlap(m, own, other, &at));
    }
    return clear;
}

/* The same for all outlines of a part. It is not known for a part without one, such as a part with
 * only pads. */
static bool is_clear(const CpMeasure *m, uint32_t part, uint32_t area)
{
    bool clear = true;
    bool found = false;
    for (uint32_t i = 0U; clear && i < m->yard_count; ++i) {
        found = (bool)(found || m->yards[i].part == part);
        clear = (bool)(m->yards[i].part != part || is_yard_clear(m, &m->yards[i], area));
    }
    return (bool)(found && clear);
}

/* One place on a square ring. The first one is to the right. */
static CpBoardPoint ring_place(uint32_t number)
{
    const int32_t size = (int32_t)(number / (uint32_t)RING_PLACES + 1U) * RING_STEP;
    const int32_t quarter = RING_PLACES / 4;
    const int32_t at = (int32_t)(number % (uint32_t)RING_PLACES);
    const int32_t along = (at % quarter - quarter / 2) * (size / (quarter / 2));
    const CpBoardPoint places[4] = {{size, along}, {-along, size}, {-size, -along},
                                    {along, -size}};
    return places[at / quarter];
}

static void move_part(CpMeasure *m, uint32_t part, CpBoardPoint by)
{
    for (uint32_t i = 0U; i < m->yard_count; ++i) {
        if (m->yards[i].part == part) {
            cp_yard_move(m, &m->yards[i], by);
        }
    }
}

/* Move the part to the nearest place that is clear and free. */
static bool find_place(CpMeasure *m, uint32_t part, uint32_t area)
{
    CpBoardPoint *places = m->counted[1].points;
    const CpBoardPoint own = m->index->footprints[part].position;
    CpBoardPoint now = {0, 0};
    CpMeasurePut put = {places, 0U, part};
    uint32_t used = 0U;
    for (uint32_t i = 0U; i < (uint32_t)RINGS * (uint32_t)RING_PLACES; ++i) {
        const CpBoardPoint by = ring_place(i);
        move_part(m, part, cp_measure_apart(now, by));
        now = by;
        if (is_clear(m, part, area)) {
            places[put.count] = cp_measure_moved(own, by);
            put.count++;
        }
    }
    const CpBoardPoint back = {-now.x, -now.y};
    move_part(m, part, back);
    return cp_measure_fix_put(m, &put, &used);
}

/* The corners of all outlines of a part. */
static size_t count_points(const CpMeasure *m, uint32_t part)
{
    size_t points = 0U;
    for (uint32_t i = 0U; i < m->yard_count; ++i) {
        const CpMeasureYard *yard = &m->yards[i];
        for (uint32_t k = 0U; yard->part == part && k < yard->count; ++k) {
            points += m->counted[0].shapes[yard->first + k].count;
        }
    }
    return points;
}

/* A part that a person or the housing fixes stays where it is. */
static bool can_move(const CpMeasure *m, uint32_t part)
{
    return (bool)(!m->index->footprints[part].locked
                  && count_points(m, part) <= (size_t)POINTS_MAX
                  && !cp_measure_reference_is(m, part, "J,P,CN,CON,CONN,USB,JST,H,MH,SW,X,"));
}

/* The part of the pair that is easier to move, or CP_BOARD_NONE. */
static uint32_t choose(const CpMeasure *m, const Overlap *step)
{
    const uint32_t one = m->yards[step->one].part;
    const uint32_t two = m->yards[step->two].part;
    const bool first = (bool)(m->index->footprints[one].pad_count
                              < m->index->footprints[two].pad_count);
    const uint32_t best = first ? one : two;
    const uint32_t other = first ? two : one;
    if (can_move(m, best)) {
        return best;
    }
    return can_move(m, other) ? other : CP_BOARD_NONE;
}

/* The pairs without this part, which can be CP_BOARD_NONE. */
static size_t count_pairs(const CpMeasure *m, uint32_t part)
{
    Overlap step = {0U, 0U, {0, 0}};
    size_t pairs = 0U;
    while (overlap_next(m, &step)) {
        pairs += m->yards[step.one].part == part || m->yards[step.two].part == part ? 0U : 1U;
    }
    return pairs;
}

bool cp_mech_fix_overlaps(CpMeasure *m, int64_t *value)
{
    Overlap step = {0U, 0U, {0, 0}};
    cp_measure_reads(m, (unsigned)YARD_READS);
    if (read_parts(m).full) {
        return false;
    }
    for (int i = 0; i < (int)TRIES && overlap_next(m, &step); ++i) {
        const uint32_t part = choose(m, &step);
        if (part != CP_BOARD_NONE && find_place(m, part, CP_BOARD_NONE)) {
            *value = (int64_t)count_pairs(m, part) * CP_OBL_SCALE;
            return true;
        }
    }
    return false;
}

/* ---- The height ---------------------------------------------------------------------- */

/* The parts in the areas. */
typedef struct {
    unsigned sides; /* Of the last area. */
    uint32_t area;  /* Its number in CpMeasure.yards. */
    size_t areas;
    size_t known;
    size_t unknown;
    uint32_t first_unknown;
    uint32_t highest;
    int64_t height;
    int64_t second; /* The next lower part. */
} Heights;

/* The sides of the board that the layers of the area name. */
static unsigned sides_of(const CpMeasure *m, uint32_t zone)
{
    unsigned sides = 0U;
    for (uint32_t i = 0U; i < m->index->layer_count; ++i) {
        char name[4] = "";
        if (cp_board_layer_has(m->index->zones[zone].layers, (CpBoardLayer)i)) {
            (void)cp_board_text_copy(m->index, m->index->layers[i].name, name, sizeof name);
            sides |= name[0] == 'F' && name[1] == '.' ? (unsigned)FRONT : 0U;
            sides |= name[0] == 'B' && name[1] == '.' ? (unsigned)BACK : 0U;
        }
    }
    return sides;
}

/* The part has an outline in the area. other_side is true if this is not the side on which
 * the part is. */
static bool is_in_area(CpMeasure *m, const Heights *heights, uint32_t part, bool *other_side)
{
    bool inside = false;
    for (uint32_t i = heights->area + 1U; i < m->yard_count; ++i) {
        const CpMeasureYard *yard = &m->yards[i];
        const unsigned side = yard->bottom ? (unsigned)BACK : (unsigned)FRONT;
        CpBoardPoint at = {0, 0};
        if ((heights->sides & side) != 0U
            && cp_yard_overlap(m, &m->yards[heights->area], yard, &at)) {
            inside = true;
            *other_side = (bool)(*other_side
                                 || yard->bottom != m->index->footprints[part].bottom);
        }
    }
    return inside;
}

/* A part without an outline is possibly in the area if nothing of it is far away. */
static bool can_be_inside(const CpMeasure *m, const Heights *heights, uint32_t part)
{
    const CpBoardRef ref = part_ref(part);
    const CpBoardBox area = m->yards[heights->area].box;
    const unsigned side = m->index->footprints[part].bottom ? (unsigned)BACK : (unsigned)FRONT;
    CpBoardFacts facts;
    if ((heights->sides & side) == 0U || !cp_board_facts(m->index, ref, &facts)) {
        return false;
    }
    const bool empty = (bool)(facts.box.min.x > facts.box.max.x
                              || (m->index->footprints[part].pad_count == 0U
                                  && m->index->footprints[part].shape_count == 0U));
    return (bool)(empty || (facts.box.min.x <= area.max.x && area.min.x <= facts.box.max.x
                            && facts.box.min.y <= area.max.y && area.min.y <= facts.box.max.y));
}

static void add_height(CpMeasure *m, Heights *heights, uint32_t part, bool known)
{
    int64_t height = 0;
    if (!known || !cp_mech_part_height(m, part, &height)) {
        heights->first_unknown = heights->unknown == 0U ? part : heights->first_unknown;
        heights->unknown++;
        return;
    }
    heights->known++;
    if (heights->highest == CP_BOARD_NONE || height > heights->height) {
        heights->second = heights->highest == CP_BOARD_NONE ? 0 : heights->height;
        heights->highest = part;
        heights->height = height;
    } else if (part != heights->highest && height > heights->second) {
        heights->second = height;
    }
}

/* Look at one fitted part at a time: the area is the first outline of CpMeasure.yards. */
static bool look_at_parts(CpMeasure *m, Heights *heights)
{
    for (uint32_t i = 0U; i < m->index->counts.footprints; ++i) {
        const CpYardSide front = {i, false};
        const CpYardSide back = {i, true};
        const uint32_t first = heights->area + 1U;
        if (!cp_measure_is_fitted(m, i)) {
            continue;
        }
        m->yard_count = first;
        const CpYardState one = cp_yard_read(m, front);
        const CpYardState two = cp_yard_read(m, back);
        bool other_side = false;
        if (one == CP_YARD_FULL || two == CP_YARD_FULL) {
            return false;
        }
        if (is_in_area(m, heights, i, &other_side)) {
            add_height(m, heights, i, (bool)!other_side);
        } else if ((one == CP_YARD_UNKNOWN || two == CP_YARD_UNKNOWN)
                   && can_be_inside(m, heights, i)) {
            add_height(m, heights, i, false);
        }
        if (m->yard_count > first) {
            cp_yard_drop(m, &m->yards[first]);
        }
    }
    return true;
}

/* Return false if an area cannot be measured. */
static bool read_heights(CpMeasure *m, Heights *heights)
{
    bool good = true;
    for (uint32_t i = 0U; good && cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const CpBoardRef ref = m->objects[i].ref;
        cp_yard_clear(m);
        good = (bool)(ref.kind == CP_BOARD_KIND_ZONE && m->index->zones[ref.index].rule_area);
        heights->sides = good ? sides_of(m, ref.index) : 0U;
        heights->area = 0U;
        good = (bool)(heights->sides != 0U && cp_yard_zone(m, ref.index) == CP_YARD_FOUND
                      && look_at_parts(m, heights));
        heights->areas++;
        cp_measure_compared(m, &m->objects[i]);
    }
    return (bool)(good && heights->areas > 0U);
}

void cp_mech_height(CpMeasure *m)
{
    Heights heights = {.highest = CP_BOARD_NONE, .first_unknown = CP_BOARD_NONE};
    cp_measure_reads(m, (unsigned)YARD_READS | (unsigned)CP_MEASURE_READ_ALL);
    if (!read_heights(m, &heights)) {
        cp_measure_incomplete(m, "The check needs a rule area with an outline on an outer"
                                 " layer.");
        return;
    }
    const CpMeasureRange range = {heights.height, heights.height, 0};
    cp_measure_examined(m, heights.areas + heights.known);
    cp_measure_skipped(m, heights.unknown);
    cp_measure_value(m, range);
    if (heights.highest != CP_BOARD_NONE) {
        const CpMeasurePlace place = {
            m->index->footprints[heights.highest].position,
            m->index->footprints[heights.highest].bottom
                ? (CpBoardLayer)(m->index->copper_count - 1U) : 0U,
            part_ref(heights.highest), {CP_BOARD_KIND_NONE, 0U}};
        cp_measure_place(m, &place);
        cp_measure_say_object(m, part_ref(heights.highest));
        cp_measure_say(m, " is the highest part with ");
        cp_measure_say_mm(m, heights.height);
        cp_measure_say(m, ".");
    }
    if (heights.unknown > 0U) {
        cp_measure_say(m, "The height is not known for ");
        cp_measure_say_object(m, part_ref(heights.first_unknown));
        if (heights.unknown > 1U) {
            cp_measure_say(m, " and ");
            cp_measure_say_count(m, heights.unknown - 1U, "other part");
        }
        cp_measure_say(m, ". Give the part a field Height, for example 1.2 mm.");
    }
}

/* Move the highest part out of the area. */
bool cp_mech_fix_height(CpMeasure *m, int64_t *value)
{
    Heights heights = {.highest = CP_BOARD_NONE, .first_unknown = CP_BOARD_NONE};
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    if (!read_heights(m, &heights) || heights.areas != 1U || heights.highest == CP_BOARD_NONE
        || !can_move(m, heights.highest)) {
        return false;
    }
    uint32_t i = 0U;
    (void)cp_measure_object_next(m, (unsigned)SUBJECT, &i);
    if (read_parts(m).full || cp_yard_zone(m, m->objects[i].ref.index) != CP_YARD_FOUND) {
        return false;
    }
    *value = heights.second;
    return find_place(m, heights.highest, m->yard_count - 1U);
}
