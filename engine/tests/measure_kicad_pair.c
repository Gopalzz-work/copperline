#include "measure_kicad.h"
#include <math.h>
#include "measure_testing.h"

/* A separate calculation of the coupled length of a pair, for the known differences.
 *
 * KiCad takes each track of one line with each track of the other one. The coupled part is where
 * a line at a right angle from the first track meets the second one. It does not count if the two
 * lines meet at a point that has coordinates, so within 2.1 m: for a gap of 0.2 mm, the angle is
 * then more than 0.006 degrees. It also does not count if other copper is on the shortest line
 * between the two parts. See extractDiffPairCoupledItems in
 * drc_test_provider_diff_pair_coupling.cpp.
 *
 * The definition of CP_OBL_PAIR_GAP permits an angle of 1 degree. It does not count the parts
 * from two pads or two vias to the first bend, unless they are the only ones. */

typedef struct {
    double x;
    double y;
} Point;

static Point point(CpBoardPoint from)
{
    const Point result = {(double)from.x, (double)from.y};
    return result;
}

static double distance(Point one, Point two)
{
    return hypot(one.x - two.x, one.y - two.y);
}

/* The position of a point along a track: 0 at its start and 1 at its end. */
static double along(const CpBoardSegment *track, Point at)
{
    const Point from = point(track->start);
    const Point to = point(track->end);
    const double length = distance(from, to);
    return ((at.x - from.x) * (to.x - from.x) + (at.y - from.y) * (to.y - from.y))
        / (length * length);
}

static Point at_part(const CpBoardSegment *track, double part)
{
    const Point from = point(track->start);
    const Point to = point(track->end);
    const Point result = {from.x + part * (to.x - from.x), from.y + part * (to.y - from.y)};
    return result;
}

static double to_track(const CpBoardSegment *track, Point at)
{
    return distance(at, at_part(track, fmin(1.0, fmax(0.0, along(track, at)))));
}

/* An arc with 2 degrees or less has almost the length of a line. All arcs here have more. */
static double length_of(const CpBoardSegment *track)
{
    const double chord = distance(point(track->start), point(track->end));
    if (!track->arc) {
        return chord;
    }
    const double one = distance(point(track->start), point(track->mid));
    const double two = distance(point(track->mid), point(track->end));
    const double angle = acos((one * one + two * two - chord * chord) / (2.0 * one * two));
    return chord / sin(angle) * (acos(-1.0) - angle);
}

/* The angle between the two tracks is at most 1 degree. */
static bool beside(const CpBoardSegment *one, const CpBoardSegment *two)
{
    static const double limit = 0.01745241; /* The sine of 1 degree. */
    const double x1 = (double)one->end.x - one->start.x;
    const double y1 = (double)one->end.y - one->start.y;
    const double x2 = (double)two->end.x - two->start.x;
    const double y2 = (double)two->end.y - two->start.y;
    return (bool)(fabs(x1 * y2 - x2 * y1) <= limit * hypot(x1, y1) * hypot(x2, y2));
}

/* The lines of the two tracks meet at a point that KiCad can have as whole nanometres. */
static bool lines_meet(const CpBoardSegment *one, const CpBoardSegment *two)
{
    const double x1 = (double)one->end.x - one->start.x;
    const double y1 = (double)one->end.y - one->start.y;
    const double x2 = (double)two->end.x - two->start.x;
    const double y2 = (double)two->end.y - two->start.y;
    const double turn = x2 * y1 - x1 * y2;
    const double apart = x1 * ((double)two->start.y - one->start.y)
        - y1 * ((double)two->start.x - one->start.x);
    return (bool)(fabs(turn) > 0.0
                  && fabs((double)two->start.x + apart / turn * x2) <= (double)INT32_MAX
                  && fabs((double)two->start.y + apart / turn * y2) <= (double)INT32_MAX);
}

static bool inside(CpBoardBox box, CpBoardPoint at)
{
    return (bool)(at.x >= box.min.x && at.x <= box.max.x && at.y >= box.min.y
                  && at.y <= box.max.y);
}

unsigned mk_ends_in(const MkBoard *board, const CpBoardSegment *track, uint32_t part)
{
    const CpBoardNet *net = &board->index.nets[track->net];
    unsigned found = 0U;
    for (uint32_t i = net->first_item; i < net->first_item + net->item_count; ++i) {
        const CpBoardRef ref = board->index.net_items[i];
        const bool pad = (bool)(ref.kind == CP_BOARD_KIND_PAD);
        CpBoardFacts facts;
        if ((pad || ref.kind == CP_BOARD_KIND_VIA) && cp_board_facts(&board->index, ref, &facts)
            && (part == CP_BOARD_NONE || facts.footprint == part)
            && (inside(facts.box, track->start) || inside(facts.box, track->end))) {
            found |= pad ? 1U : 2U;
        }
    }
    return found;
}

/* ---- Two tracks ------------------------------------------------------------------------ */

/* The coupled part of two tracks: its ends on both, the nearest points of the two parts, and its
 * length on both. */
typedef struct {
    Point ends[2][2];
    Point near[2];
    double lengths[2];
} Part;

/* The point of a line from one end to the other one that is nearest to another point. */
static Point nearest(const Point ends[2], Point to)
{
    const double length = distance(ends[0], ends[1]);
    const double part = ((to.x - ends[0].x) * (ends[1].x - ends[0].x)
                         + (to.y - ends[0].y) * (ends[1].y - ends[0].y)) / (length * length);
    const double at = fmin(1.0, fmax(0.0, part));
    const Point result = {ends[0].x + at * (ends[1].x - ends[0].x),
                          ends[0].y + at * (ends[1].y - ends[0].y)};
    return result;
}

/* As KiCad does, compare each end with the other part, and keep the first of equal ones. All
 * points of KiCad are whole nanometres. */
static void find_nearest(Part *part)
{
    double least = INFINITY;
    for (int i = 0; i < 4; ++i) {
        const int own = i / 2;
        const Point from = part->ends[own][i % 2];
        const Point to = nearest(part->ends[1 - own], from);
        if (distance(from, to) < least - 1.0) {
            least = distance(from, to);
            part->near[own] = from;
            part->near[1 - own] = to;
        }
    }
}

static bool find_part(const CpBoardSegment *one, const CpBoardSegment *two, Part *part)
{
    const double a = along(one, point(two->start));
    const double b = along(one, point(two->end));
    const double low = fmax(0.0, fmin(a, b));
    const double high = fmin(1.0, fmax(a, b));
    if (one->layer != two->layer || one->arc || two->arc || high <= low) {
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        part->ends[0][i] = at_part(one, i == 0 ? low : high);
        part->ends[1][i] = at_part(two, along(two, part->ends[0][i]));
    }
    part->lengths[0] = distance(part->ends[0][0], part->ends[0][1]);
    part->lengths[1] = distance(part->ends[1][0], part->ends[1][1]);
    find_nearest(part);
    return true;
}

/* A third track of the pair is on the shortest line between the two parts, and no end of a part is
 * on it. KiCad then does not count the part. */
static bool is_hidden(const MkBoard *board, const uint32_t nets[2], const Part *part,
                      const CpBoardSegment *const own[2])
{
    enum { STEPS = 1000 };
    bool hidden = false;
    for (uint32_t i = 0U; !hidden && i < board->index.counts.tracks; ++i) {
        const CpBoardSegment *track = &board->index.tracks[i];
        const double reach = (double)track->width / 2.0;
        bool ends = (bool)(track == own[0] || track == own[1] || track->layer != own[0]->layer
                           || (track->net != nets[0] && track->net != nets[1]));
        for (int k = 0; !ends && k < 4; ++k) {
            ends = (bool)(to_track(track, part->ends[k / 2][k % 2]) <= reach);
        }
        for (int k = 0; !ends && !hidden && k <= (int)STEPS; ++k) {
            const Point from = part->near[0];
            const Point to = part->near[1];
            const double step = (double)k / (double)STEPS;
            const Point at = {from.x + step * (to.x - from.x), from.y + step * (to.y - from.y)};
            hidden = (bool)(to_track(track, at) <= reach);
        }
    }
    return hidden;
}

static void add_missed(MkMissed *missed, const Part *part, double copper)
{
    for (int i = 0; i < 2; ++i) {
        const double gap = distance(part->ends[0][i], part->ends[1][i]) - copper;
        missed->low = missed->length > 0.0 || i > 0 ? fmin(missed->low, gap) : gap;
        missed->high = missed->length > 0.0 || i > 0 ? fmax(missed->high, gap) : gap;
    }
    missed->length += part->lengths[1];
}

static void add_part(const MkBoard *board, const CpBoardSegment *const own[2], const Part *part,
                     bool hidden, MkAccount *sum)
{
    const bool arc = own[0]->arc;
    const bool start = (bool)((mk_ends_in(board, own[0], CP_BOARD_NONE)
                               & mk_ends_in(board, own[1], CP_BOARD_NONE)) != 0U
                              && !arc);
    const double copper = ((double)own[0]->width + (double)own[1]->width) / 2.0;
    if (!arc && !beside(own[0], own[1])) {
        return;
    }
    if (!arc && lines_meet(own[0], own[1])) {
        add_missed(&sum->angled, part, copper);
    } else if (hidden) {
        add_missed(&sum->hidden, part, copper);
    } else {
        sum->kicad += part->lengths[1];
        sum->arcs += arc ? part->lengths[1] : 0.0;
    }
    for (int i = 0; i < 2; ++i) {
        sum->native[i] += start ? 0.0 : part->lengths[arc ? 1 : i];
        sum->starts[i] += start ? part->lengths[i] : 0.0;
    }
}

/* Two arcs of a pair here have the same middle and the same angle. KiCad turns them so that the arc
 * of P starts at 0 degrees. If the other one then starts at 359.99999 degrees because of the
 * rounded coordinates, KiCad does not count the two arcs: see commonParallelProjection for arcs
 * in drc_test_provider_diff_pair_coupling.cpp. */
static bool find_arcs(const CpBoardSegment *one, const CpBoardSegment *two, Part *part)
{
    const Part none = {{{{0.0, 0.0}, {0.0, 0.0}}, {{0.0, 0.0}, {0.0, 0.0}}},
                       {{0.0, 0.0}, {0.0, 0.0}}, {0.0, 0.0}};
    const double apart = distance(point(one->mid), point(two->mid));
    *part = none;
    part->lengths[0] = length_of(one);
    part->lengths[1] = length_of(two);
    return (bool)(one->arc && two->arc && one->layer == two->layer && apart < 2.0 * (double)MM);
}

void mk_pair_account(const MkBoard *board, const uint32_t nets[2], MkAccount *account)
{
    const MkAccount empty = {.kicad = 0.0};
    *account = empty;
    for (uint32_t i = 0U; i < board->index.counts.tracks; ++i) {
        const CpBoardSegment *one = &board->index.tracks[i];
        account->lines[0] += one->net == nets[0] ? length_of(one) : 0.0;
        account->lines[1] += one->net == nets[1] ? length_of(one) : 0.0;
        for (uint32_t k = 0U; one->net == nets[0] && k < board->index.counts.tracks; ++k) {
            const CpBoardSegment *two = &board->index.tracks[k];
            const CpBoardSegment *const own[2] = {one, two};
            Part part;
            if (two->net == nets[1] && find_part(one, two, &part)) {
                add_part(board, own, &part, is_hidden(board, nets, &part, own), account);
            } else if (two->net == nets[1] && find_arcs(one, two, &part)) {
                add_part(board, own, &part, false, account);
            }
        }
    }
    for (int i = 0; account->native[0] <= 0.0 && i < 2; ++i) {
        account->native[i] += account->starts[i];
    }
}
