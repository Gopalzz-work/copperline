#include "board_index_build.h"
#include "fab.h"
#include <float.h>
#include <math.h>

/* The arcs that KiCad draws as straight lines. When KiCad 10.0.9 reads an arc, it
 * calculates the middle of its circle. If the three points are on one line, or if the middle
 * is outside of the numbers of KiCad, the arc becomes a straight line from its start to its
 * end (IsStraightArc in trigo.cpp). The middle has the coordinates of the file, so this
 * depends on the place of the arc, and not only on its radius. It is about 2.1 m. A track is
 * also a straight line when its radius is 1.07 m or more, or when it is very small
 * (PCB_ARC::IsDegenerated in pcb_track.cpp). */

typedef CpFabLocal Point;

/* The largest number of KiCad, less its reserve. */
static const double largest = 2147483647.0;
static const double reserve = 100.0;
/* The square root of one half. */
static const double half_root = 0.70710678118654752440;
static const double pi = 3.14159265358979323846;

/* A value and its rounding error. */
typedef struct {
    double value;
    double error;
} Estimate;

static double both(double left, double right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return sqrt(left * left + right * right);
}

/* The slope of a line. The coordinates of its ends are rounded. */
static Estimate slope_of(double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    Estimate slope = {y / x, 0.0};
    slope.error = slope.value * both(0.5 / y, 0.5 / x);
    return slope;
}

/* A slope multiplied by a sum of two coordinates. */
static Estimate scaled(Estimate slope, double sum)
{
    Estimate result = {slope.value * sum, 0.0};
    result.error = result.value * both(slope.error / slope.value, half_root / sum);
    return result;
}

static bool near_round(Point middle, Point error, double step, Point *result)
{
    result->x = floor((middle.x + step / 2.0) / step) * step;
    result->y = floor((middle.y + step / 2.0) / step) * step;
    return (bool)(fabs(result->x - middle.x) < error.x && fabs(result->y - middle.y) < error.y);
}

/* The middle of the circle from the two slopes, as CalcArcCenter in trigo.cpp calculates it.
 * The rounding of the coordinates gives an error. In this error KiCad prefers a round
 * number. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static Point middle_of(Point start, Point mid, Point end, Estimate a, Estimate b)
{
    double height = start.y - end.y;
    double product = a.value * b.value * height;
    double parts = both(both(a.error / a.value, b.error / b.value), half_root / height);
    Estimate one = scaled(b, start.x + mid.x);
    Estimate two = scaled(a, mid.x + end.x);
    double top = product + one.value - two.value;
    double top_error = both(both(product * parts, one.error), two.error);
    double bottom = 2.0 * (b.value - a.value);
    double bottom_error = 2.0 * both(b.error, a.error);
    Point middle;
    Point error;
    middle.x = top / bottom;
    error.x = middle.x * both(top_error / top, bottom_error / bottom);
    double side = (start.x + mid.x) / 2.0 - middle.x;
    double side_error = sqrt(1.0 / 8.0 + error.x * error.x);
    double first = side / a.value;
    double first_error = first * both(side_error / side, a.error / a.value);
    middle.y = first + (start.y + mid.y) / 2.0;
    error.y = sqrt(first_error * first_error + 1.0 / 8.0);
    Point rounded;
    if (near_round(middle, error, 100.0, &rounded) || near_round(middle, error, 10.0, &rounded)) {
        return rounded;
    }
    return middle;
}

static Point arc_middle(Point start, Point mid, Point end) // NOLINT(bugprone-easily-swappable-parameters)
{
    double x = mid.x - start.x;
    double y = mid.y - start.y;
    double next_x = end.x - mid.x;
    double next_y = end.y - mid.y;
    bool right = (bool)((x == 0.0 && next_y == 0.0) || (y == 0.0 && next_x == 0.0));
    bool full = (bool)(start.x == end.x && start.y == end.y);
    if (right || full) {
        const Point other = right ? end : mid;
        const Point half = {(start.x + other.x) / 2.0, (start.y + other.y) / 2.0};
        return half;
    }
    Estimate a = slope_of(x == 0.0 ? DBL_EPSILON : x, y);
    Estimate b = slope_of(next_x == 0.0 ? -DBL_EPSILON : next_x, next_y);
    bool same = (bool)(a.value == b.value);
    a.value += same ? DBL_EPSILON : 0.0;
    b.value -= same ? DBL_EPSILON : 0.0;
    a.value = a.value == 0.0 ? 1e-10 : a.value;
    b.value = b.value == 0.0 ? 1e-10 : b.value;
    return middle_of(start, mid, end, a, b);
}

static bool in_numbers(double value)
{
    return (bool)(value >= reserve - largest - 1.0 && value <= largest - reserve);
}

bool cp_fab_straight_arc(CpBoardPoint start, CpBoardPoint mid, CpBoardPoint end) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Point a = {(double)start.x, (double)start.y};
    const Point b = {(double)mid.x, (double)mid.y};
    const Point c = {(double)end.x, (double)end.y};
    /* Each side has at most 33 bits, so compare the products as whole numbers. */
    int64_t x = (int64_t)mid.x - start.x;
    int64_t y = (int64_t)mid.y - start.y;
    int64_t far_x = (int64_t)end.x - start.x;
    int64_t far_y = (int64_t)end.y - start.y;
    if (far_x == 0 && far_y == 0) {
        return false;
    }
    double turn = (double)x * (double)far_y - (double)y * (double)far_x;
    /* The products are exact only for a board of a normal size. The lowest 32 bits of the
     * whole numbers show if a very small result is 0. */
    uint64_t rest = (uint64_t)x * (uint64_t)far_y - (uint64_t)y * (uint64_t)far_x;
    if (fabs(turn) < 65536.0 && rest == 0U) {
        return true;
    }
    Point middle = arc_middle(a, b, c);
    return (bool)!(in_numbers(middle.x) && in_numbers(middle.y));
}

/* The middle of the circle as KiCad keeps it: whole numbers in its range. */
static Point kept_middle(CpBoardPoint start, CpBoardPoint mid, CpBoardPoint end) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Point a = {(double)start.x, (double)start.y};
    const Point b = {(double)mid.x, (double)mid.y};
    const Point c = {(double)end.x, (double)end.y};
    Point middle = arc_middle(a, b, c);
    middle.x = round(fmin(fmax(middle.x, reserve - largest - 1.0), largest - reserve));
    middle.y = round(fmin(fmax(middle.y, reserve - largest - 1.0), largest - reserve));
    return middle;
}

static double span(CpBoardPoint a, CpBoardPoint b) // NOLINT(bugprone-easily-swappable-parameters)
{
    return hypot((double)a.x - (double)b.x, (double)a.y - (double)b.y);
}

/* The track has no arc in the files of KiCad. */
static bool straight_track(const CpBoardSegment *track)
{
    enum { SMALL_NM = 10 };
    if (cp_fab_straight_arc(track->start, track->mid, track->end)) {
        return true;
    }
    Point middle = kept_middle(track->start, track->mid, track->end);
    double radius = hypot((double)track->start.x - middle.x, (double)track->start.y - middle.y);
    return (bool)(radius >= largest / 2.0
        || (span(track->mid, track->start) < (double)SMALL_NM
            && span(track->mid, track->end) < (double)SMALL_NM));
}

/* The angle between two directions from the middle. */
static double angle_of(Point middle, CpBoardPoint a, CpBoardPoint b) // NOLINT(bugprone-easily-swappable-parameters)
{
    double x = (double)a.x - middle.x;
    double y = (double)a.y - middle.y;
    double other_x = (double)b.x - middle.x;
    double other_y = (double)b.y - middle.y;
    return atan2(x * other_y - y * other_x, x * other_x + y * other_y);
}

bool cp_fab_short_arc(const CpBoardSegment *track)
{
    /* GERBER_PLOTTER::Arc draws a straight line for less than 0.1 degrees or 100 nm. */
    const double least_angle = 0.1 * pi / 180.0;
    const double least_length = 100.0;
    Point middle = kept_middle(track->start, track->mid, track->end);
    double radius = hypot((double)track->start.x - middle.x, (double)track->start.y - middle.y);
    double angle = fabs(angle_of(middle, track->start, track->mid)
                        + angle_of(middle, track->mid, track->end));
    return (bool)(angle < least_angle || angle * radius < least_length);
}

/* A point of a polygon in the coordinates of its footprint or pad. */
static CpBoardPoint own_point(const CpBoardIndex *board, const CpBoardShape *shape, uint32_t index)
{
    CpBoardPoint at = board->points[shape->first_point + index % shape->point_count];
    CpBoardPoint parent = {0, 0};
    double angle = 0.0;
    if (shape->parent.kind == CP_BOARD_KIND_PAD && shape->parent.index < board->counts.pads) {
        parent = board->pads[shape->parent.index].position;
        angle = board->pads[shape->parent.index].angle;
    } else if (shape->parent.kind == CP_BOARD_KIND_FOOTPRINT
               && shape->parent.index < board->counts.footprints) {
        parent = board->footprints[shape->parent.index].position;
        angle = board->footprints[shape->parent.index].angle;
    }
    double turn = angle * pi / 180.0;
    double x = (double)at.x - (double)parent.x;
    double y = (double)at.y - (double)parent.y;
    CpBoardPoint own = {(int32_t)round(fmin(fmax(x * cos(turn) - y * sin(turn), -largest), largest)),
                        (int32_t)round(fmin(fmax(y * cos(turn) + x * sin(turn), -largest), largest))};
    return own;
}

bool cp_fab_far_arc(const CpBoardIndex *board, const CpBoardShape *shape)
{
    bool found = false;
    for (uint32_t i = 0U; shape->kind == CP_BOARD_SHAPE_POLYGON && i < shape->arc_count && !found; ++i) {
        uint32_t first = board->arcs[shape->first_arc + i];
        found = cp_fab_straight_arc(own_point(board, shape, first), own_point(board, shape, first + 1U),
                                    own_point(board, shape, first + 2U));
    }
    return found;
}

/* Read a point of the file. An item of a footprint or a pad has the coordinates of its
 * parent there, and KiCad uses them for its decision. */
static bool read_point(const CpFabWork *work, const CpBoardSource *source, const char *name,
                       CpBoardPoint *point)
{
    CpFabField field = {"", 0U};
    return (bool)(cp_fab_find_field(work, source, name, &field)
        && cp_fab_take_number(&field, &point->x) == CP_FAB_READ_VALUE
        && cp_fab_take_number(&field, &point->y) == CP_FAB_READ_VALUE);
}

static void change_shape(CpFabWork *work, CpBoardShape *shape, const CpBoardSource *source)
{
    CpBoardPoint start = {0, 0};
    CpBoardPoint mid = {0, 0};
    CpBoardPoint end = {0, 0};
    if (shape->point_count > 2U && read_point(work, source, "start", &start)
        && read_point(work, source, "mid", &mid) && read_point(work, source, "end", &end)
        && cp_fab_straight_arc(start, mid, end)) {
        shape->kind = CP_BOARD_SHAPE_LINE;
        shape->point_count = 2U;
        work->board.points[shape->first_point + 1U] = work->board.points[shape->first_point + 2U];
    }
}

static int32_t to_number(double value)
{
    return (int32_t)round(fmin(fmax(value, -largest), largest));
}

/* Put the mid point of an arc of a pad in the middle of the arc that KiCad draws. This is
 * another arc when the mid point of the board is not in the middle.
 *
 * KiCad goes from the start to the end with a positive angle. If the middle of this arc is
 * farther from the mid point than the radius, it takes the arc on the other side of the
 * circle (EDA_SHAPE::SetArcGeometry). If not, it draws the arc only from the two ends and from
 * the distance of the mid point to the line between them (ARC_CHORD_PARAMS). */
static void center_arc(CpBoardIndex *board, CpBoardShape *shape)
{
    const CpBoardPoint start = board->points[shape->first_point];
    CpBoardPoint *mid = &board->points[shape->first_point + 1U];
    const CpBoardPoint end = board->points[shape->first_point + 2U];
    double x = (double)end.x - (double)start.x;
    double y = (double)end.y - (double)start.y;
    double chord = hypot(x, y);
    if (!(chord > 0.0)) {
        /* KiCad draws no circle here, but only the end of the line. */
        *mid = end;
        shape->kind = CP_BOARD_SHAPE_LINE;
        shape->point_count = 2U;
        return;
    }
    const Point middle = kept_middle(start, *mid, end);
    double turn = angle_of(middle, start, end);
    turn = (turn > 0.0 ? turn : turn + 2.0 * pi) / 2.0;
    double from_x = (double)start.x - middle.x;
    double from_y = (double)start.y - middle.y;
    /* From the middle of the circle to the middle of the arc. */
    const Point half = {from_x * cos(turn) - from_y * sin(turn), from_x * sin(turn) + from_y * cos(turn)};
    double away = hypot(middle.x + half.x - (double)mid->x, middle.y + half.y - (double)mid->y);
    if (away > hypot(half.x, half.y)) {
        mid->x = to_number(middle.x - half.x);
        mid->y = to_number(middle.y - half.y);
        return;
    }
    double height = (x * ((double)mid->y - (double)start.y) - y * ((double)mid->x - (double)start.x)) / chord;
    mid->x = to_number((double)start.x + x / 2.0 - y / chord * height);
    mid->y = to_number((double)start.y + y / 2.0 + x / chord * height);
}

/* The box of the pad must contain the arc of KiCad. */
static void read_pad_arc(CpBoardIndex *board, uint32_t index)
{
    CpBoardShape *shape = &board->shapes[index];
    const CpBoardPad *pad = &board->pads[shape->parent.index];
    if (shape->kind != CP_BOARD_SHAPE_ARC || shape->point_count < 3U) {
        return;
    }
    center_arc(board, shape);
    cp_board_shape_box(board, shape);
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        CpBoardCopper *copper = &board->copper[pad->first_copper + i];
        if (index >= copper->first_primitive && index - copper->first_primitive < copper->primitive_count) {
            cp_board_box_merge(&copper->box, shape->box);
        }
    }
}

/* The next arc in the text of a pad. The index has no source for it. */
static bool next_arc(const CpFabWork *work, CpBoardSource *source)
{
    static const char name[] = "(gr_arc";
    const char *text = work->board.text;
    bool quoted = false;
    for (size_t at = source->start; at + sizeof name <= source->end; ++at) {
        size_t same = 0U;
        while (!quoted && name[same] != '\0' && text[at + same] == name[same]) {
            same++;
        }
        if (name[same] == '\0') {
            source->start = (uint32_t)at;
            return true;
        }
        if (quoted && text[at] == '\\') {
            at++;
        } else if (text[at] == '"') {
            quoted = (bool)!quoted;
        }
    }
    return false;
}

void cp_fab_read_arcs(CpFabWork *work)
{
    CpBoardIndex *board = &work->board;
    CpBoardSource inner = {0};
    uint32_t pad = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < board->counts.tracks; ++i) {
        CpBoardSegment *track = &board->tracks[i];
        if (track->arc && straight_track(track)) {
            track->arc = false;
            track->mid = track->start;
        }
    }
    for (uint32_t i = 0U; i < board->counts.shapes; ++i) {
        CpBoardShape *shape = &board->shapes[i];
        if (shape->kind != CP_BOARD_SHAPE_ARC) {
            continue;
        }
        if (shape->parent.kind != CP_BOARD_KIND_PAD) {
            change_shape(work, shape, &shape->source);
            continue;
        }
        /* The arcs of a pad have the order of its text. */
        if (shape->parent.index != pad) {
            pad = shape->parent.index;
            inner = board->pads[pad].source;
        }
        if (next_arc(work, &inner)) {
            change_shape(work, shape, &inner);
            inner.start++;
        }
        read_pad_arc(board, i);
    }
}
