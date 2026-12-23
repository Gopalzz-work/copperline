#include "view_ring.h"

/* A square is 0.5 mm wide. An object on more squares than the limit gets one
 * mark that is valid for its net on the complete layer. One object that is
 * compared costs about as much time as 8 pixels. */
#define SQUARE_NM 500000
#define EVERYWHERE UINT32_MAX
enum {
    MAX_SQUARES = 1024,
    COMPARE_WORK = 8,
    WORD_BITS = 64
};

/* The squares of a box, from the first to the last one in each direction. */
typedef struct {
    uint32_t left;
    uint32_t top;
    uint32_t right;
    uint32_t bottom;
} Squares;

/* The net and the layer of a mark. */
typedef struct {
    uint32_t net;
    CpBoardLayer layer;
} Place;

/* A copper outline, as a rectangle around the origin that is turned by an
 * angle, or as a circle. */
typedef struct {
    CpBoardBox box;
    CpBoardPoint center;
    double half_width;
    double half_height;
    double angle;
    bool round;
} Outline;

typedef struct {
    double x;
    double y;
} Vector;

/* A straight track in the coordinates of an outline. radius is half of its
 * width. */
typedef struct {
    Vector from;
    Vector to;
    double radius;
} Track;

/* A part of a line, from 0 at its start to 1 at its end. */
typedef struct {
    double low;
    double high;
} Part;

static double larger(double a, double b)
{
    return a > b ? a : b;
}

static double smaller(double a, double b)
{
    return a < b ? a : b;
}

static bool boxes_touch(CpBoardBox a, CpBoardBox b)
{
    return (bool)(a.min.x <= b.max.x && b.min.x <= a.max.x
                  && a.min.y <= b.max.y && b.min.y <= a.max.y);
}

static double squared(Vector v)
{
    double xx = v.x * v.x;
    double yy = v.y * v.y;
    return xx + yy;
}

/* The vector from a place on the track to the origin. */
static Vector to_origin(const Track *track, double part)
{
    double dx = (track->to.x - track->from.x) * part;
    double dy = (track->to.y - track->from.y) * part;
    const Vector result = {track->from.x + dx, track->from.y + dy};
    return result;
}

/* Compare the distance between the track and the centre of a circle. */
static bool meets_circle(const Track *track, double radius)
{
    const Vector line = {track->to.x - track->from.x, track->to.y - track->from.y};
    double length = squared(line);
    double part = 0.0;
    if (length > 0.0) {
        double xx = track->from.x * line.x;
        double yy = track->from.y * line.y;
        part = smaller(larger(-(xx + yy) / length, 0.0), 1.0);
    }
    double reach = radius + track->radius;
    return (bool)(squared(to_origin(track, part)) <= reach * reach);
}

/* Keep the part of a line whose position is between -limit and limit. */
static void clip(Part *part, double from, double change, double limit)
{
    if (change > 0.0 || change < 0.0) {
        double first = (-limit - from) / change;
        double second = (limit - from) / change;
        part->low = larger(part->low, smaller(first, second));
        part->high = smaller(part->high, larger(first, second));
    } else if (from < -limit || from > limit) {
        part->high = -1.0;
    }
}

/* The corners of the larger rectangle are square and not round. The
 * difference is less than half the width of the track. */
static bool meets_rectangle(const Track *track, const Outline *outline)
{
    Part part = {0.0, 1.0};
    clip(&part, track->from.x, track->to.x - track->from.x,
         outline->half_width + track->radius);
    clip(&part, track->from.y, track->to.y - track->from.y,
         outline->half_height + track->radius);
    return (bool)(part.low <= part.high);
}

static Outline outline_of(const CpBoardIndex *index, CpBoardRef ref,
                          const CpBoardCopper *copper)
{
    Outline outline = {copper->box, copper->center, (double)copper->size.x / 2.0,
                       (double)copper->size.y / 2.0, 0.0,
                       (bool)(copper->outline == CP_BOARD_OUTLINE_CIRCLE)};
    if (copper->outline == CP_BOARD_OUTLINE_CUSTOM) {
        /* Use the box around the anchor and the primitives. */
        outline.half_width = ((double)copper->box.max.x - (double)copper->box.min.x) / 2.0;
        outline.half_height = ((double)copper->box.max.y - (double)copper->box.min.y) / 2.0;
        outline.center.x = (int32_t)(((int64_t)copper->box.min.x + copper->box.max.x) / 2);
        outline.center.y = (int32_t)(((int64_t)copper->box.min.y + copper->box.max.y) / 2);
    } else if (ref.kind == CP_BOARD_KIND_PAD) {
        outline.angle = index->pads[ref.index].angle;
    }
    return outline;
}

/* A board point relative to an outline and turned back by its angle. */
static Vector relative(const Outline *outline, CpBoardPoint point)
{
    int64_t x = (int64_t)point.x - outline->center.x;
    int64_t y = (int64_t)point.y - outline->center.y;
    Vector result = {(double)x, (double)y};
    if (!outline->round && x >= INT32_MIN && x <= INT32_MAX && y >= INT32_MIN
        && y <= INT32_MAX) {
        const CpBoardPoint local = {(int32_t)x, (int32_t)y};
        double back = outline->angle > 0.0 ? 360.0 - outline->angle : 0.0;
        CpBoardPoint turned = cp_board_rotate(local, back);
        result.x = (double)turned.x;
        result.y = (double)turned.y;
    }
    return result;
}

/* An arc counts when its box touches, which can be too often. */
static bool track_meets(const Outline *outline, const CpBoardSegment *track)
{
    if (!boxes_touch(outline->box, track->box)) {
        return false;
    }
    if (track->arc) {
        return true;
    }
    const Track line = {relative(outline, track->start), relative(outline, track->end),
                        (double)track->width / 2.0};
    return outline->round ? meets_circle(&line, outline->half_width)
        : meets_rectangle(&line, outline);
}

/* Another pad or via counts when it has copper of its own on this layer. */
static bool pad_meets(const CpBoardIndex *index, const Outline *outline, CpBoardRef other,
                      CpBoardLayer layer)
{
    const CpBoardCopper *copper = cp_board_copper_at(index, other, layer);
    if (copper == NULL || !boxes_touch(outline->box, copper->box)
        || cp_board_copper_state(index, other, layer) != CP_BOARD_COPPER_PRESENT) {
        return false;
    }
    if (!outline->round || copper->outline != CP_BOARD_OUTLINE_CIRCLE) {
        return true;
    }
    const Track place = {relative(outline, copper->center), relative(outline, copper->center),
                         (double)copper->size.x / 2.0};
    return meets_circle(&place, outline->half_width);
}

static bool is_connected(const CpBoardIndex *index, CpBoardRef ref, const Outline *outline,
                         CpBoardLayer layer)
{
    CpBoardFacts facts;
    if (!cp_board_facts(index, ref, &facts) || facts.net == CP_BOARD_NONE) {
        return false;
    }
    const CpBoardNet *net = &index->nets[facts.net];
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        CpBoardRef other = index->net_items[net->first_item + i];
        bool meets = false;
        if (other.kind == CP_BOARD_KIND_TRACK) {
            const CpBoardSegment *track = &index->tracks[other.index];
            meets = (bool)(track->layer == layer && track_meets(outline, track));
        } else if (other.kind == CP_BOARD_KIND_PAD || other.kind == CP_BOARD_KIND_VIA) {
            meets = (bool)((other.kind != ref.kind || other.index != ref.index)
                           && pad_meets(index, outline, other, layer));
        }
        if (meets) {
            return true;
        }
    }
    return false;
}

static uint32_t square_of(int32_t nm)
{
    return (uint32_t)(((int64_t)nm - INT32_MIN) / SQUARE_NM);
}

static Squares squares_of(CpBoardBox box)
{
    const Squares result = {square_of(box.min.x), square_of(box.min.y),
                            square_of(box.max.x), square_of(box.max.y)};
    return result;
}

static bool is_wide(Squares squares)
{
    uint64_t columns = (uint64_t)squares.right - squares.left + 1U;
    uint64_t rows = (uint64_t)squares.bottom - squares.top + 1U;
    return (bool)(columns * rows > (uint64_t)MAX_SQUARES);
}

static uint32_t mark_number(Place place, uint32_t column, uint32_t row)
{
    uint64_t hash = ((uint64_t)place.net << 32U) ^ (uint64_t)(uint32_t)place.layer;
    hash = (hash ^ (hash >> 29U)) * 0xBF58476D1CE4E5B9ULL;
    hash ^= ((uint64_t)column << 32U) | row;
    hash = (hash ^ (hash >> 30U)) * 0x94D049BB133111EBULL;
    hash ^= hash >> 31U;
    return (uint32_t)(hash % ((uint64_t)CP_VIEW_MARK_WORDS * (uint64_t)WORD_BITS));
}

static void set_mark(CpViewMarks *marks, uint32_t number)
{
    marks->bits[number / (uint32_t)WORD_BITS] |= (uint64_t)1U << (number % (uint32_t)WORD_BITS);
}

static bool has_mark(const CpViewMarks *marks, uint32_t number)
{
    uint64_t word = marks->bits[number / (uint32_t)WORD_BITS];
    return (bool)(((word >> (number % (uint32_t)WORD_BITS)) & 1U) != 0U);
}

static void mark_box(CpViewMarks *marks, Place place, CpBoardBox box, uint64_t *steps)
{
    Squares squares = squares_of(box);
    *steps += 1U;
    if (is_wide(squares)) {
        set_mark(marks, mark_number(place, EVERYWHERE, EVERYWHERE));
        return;
    }
    for (uint32_t row = squares.top; row <= squares.bottom; ++row) {
        for (uint32_t column = squares.left; column <= squares.right; ++column) {
            set_mark(marks, mark_number(place, column, row));
            *steps += 1U;
        }
    }
}

static bool row_has_mark(const CpViewMarks *marks, Place place, Squares squares, uint32_t row)
{
    for (uint32_t column = squares.left; column <= squares.right; ++column) {
        if (has_mark(marks, mark_number(place, column, row))) {
            return true;
        }
    }
    return false;
}

/* True when an object of the net can touch the box. */
static bool is_near(const CpViewMarks *marks, Place place, CpBoardBox box)
{
    Squares squares = squares_of(box);
    if (is_wide(squares) || has_mark(marks, mark_number(place, EVERYWHERE, EVERYWHERE))) {
        return true;
    }
    for (uint32_t row = squares.top; row <= squares.bottom; ++row) {
        if (row_has_mark(marks, place, squares, row)) {
            return true;
        }
    }
    return false;
}

/* Mark the layers where a pad or via always has its copper. */
static void mark_kept(CpViewMarks *marks, const CpBoardIndex *index, CpBoardRef ref,
                      uint64_t *steps)
{
    CpBoardFacts facts;
    if (!cp_board_facts(index, ref, &facts) || facts.net == CP_BOARD_NONE) {
        return;
    }
    for (uint32_t i = 0U; i < index->copper_count; ++i) {
        const Place place = {facts.net, (CpBoardLayer)i};
        const CpBoardCopper *copper = cp_board_copper_at(index, ref, place.layer);
        if (copper != NULL
            && cp_board_copper_state(index, ref, place.layer) == CP_BOARD_COPPER_PRESENT) {
            mark_box(marks, place, copper->box, steps);
        }
    }
}

void cp_view_marks_make(CpViewMarks *marks, const CpBoardIndex *index, uint64_t *steps)
{
    for (size_t i = 0U; i < (size_t)CP_VIEW_MARK_WORDS; ++i) {
        marks->bits[i] = 0U;
    }
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        const CpBoardSegment *track = &index->tracks[i];
        const Place place = {track->net, track->layer};
        if (track->net != CP_BOARD_NONE) {
            mark_box(marks, place, track->box, steps);
        }
    }
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, i};
        mark_kept(marks, index, ref, steps);
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_VIA, i};
        mark_kept(marks, index, ref, steps);
    }
}

const CpBoardCopper *cp_view_ring(const CpBoardIndex *index, const CpViewMarks *marks,
                                  CpBoardRef ref, CpBoardLayer layer, uint64_t *steps)
{
    CpBoardCopperState state = cp_board_copper_state(index, ref, layer);
    const CpBoardCopper *copper = cp_board_copper_at(index, ref, layer);
    CpBoardFacts facts;
    *steps += 1U;
    if (state == CP_BOARD_COPPER_NONE || copper == NULL) {
        return NULL;
    }
    if (state == CP_BOARD_COPPER_PRESENT) {
        return copper;
    }
    if (!cp_board_facts(index, ref, &facts) || facts.net == CP_BOARD_NONE) {
        return NULL;
    }
    const Place place = {facts.net, layer};
    Outline outline = outline_of(index, ref, copper);
    if (!is_near(marks, place, outline.box)) {
        return NULL;
    }
    *steps += (uint64_t)index->nets[facts.net].item_count * (uint64_t)COMPARE_WORK;
    return is_connected(index, ref, &outline, layer) ? copper : NULL;
}
