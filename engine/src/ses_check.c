#include "ses_check.h"
#include "ses_space.h"
#include "text.h"

typedef struct {
    const CpDsnJob *job;
    CpRouterSession *session;
    const CpSesWork *work;
    CpSesResult *result;
    CpError *error;
    uint32_t count;
    bool zones;
    /* The work that is left, so that no board or session needs a very long time. */
    uint64_t *steps;
    uint64_t areas;
    /* The session is the board without a change. Only the work is of interest. */
    bool trial;
    /* NULL for no permission. */
    const CpSesPermit *permit;
} Check;

/* A step is about 5 nanoseconds, so one count or check needs some seconds at most. */
static const uint64_t STEPS = 1073741824U;

enum {
    /* The work for two pieces of copper with boxes that overlap from left to right. */
    STEPS_PER_PAIR = 2,
    /* The work for two edges, for two tracks that can touch, and for two discs. */
    STEPS_PER_EDGE = 8,
    STEPS_PER_TRACK = 16,
    STEPS_PER_DISC = 4,
    /* The work for one point of an area or of the outline. */
    STEPS_PER_POINT = 3,
    /* The tracks and vias of the router for one connection. The largest number that we
     * measured is 7. */
    PIECES_PER_CONNECTION = 8
};

static bool spend(const Check *check, uint64_t steps)
{
    bool enough = (bool)(steps < *check->steps);
    *check->steps = enough ? *check->steps - steps : 0U;
    return enough;
}

/* A straight track of the board or of the session. */
typedef struct {
    const CpBoardPoint *ends;
    uint32_t net;
    int32_t width;
    CpBoardLayer layer;
} Track;

/* The locked tracks of the board, its other tracks, or the locked tracks of the
 * session. */
typedef enum {
    FROM_BOARD = 0,
    FROM_SESSION = 1,
    FROM_UNLOCKED = 2
} TrackSource;

enum {
    LINE_SAMPLES = 32,
    /* The parts of a track in the search for the place where it leaves a pad. */
    PARTS = 65536,
    /* The number of places in the search for one of these parts. */
    PART_TRIES = 17
};

/* The design file has an oval pad as a polygon that is up to 2 % larger. */
static const double OVAL_GROWTH = 1.02;

static bool refuse(const Check *check, const char *reason, const char *message)
{
    cp_error_set(check->error, CP_STATUS_TOOL, "router_session", reason, message,
        "The board is unchanged. Route again, or route these nets in KiCad.");
    return false;
}

static bool refuse_at(const Check *check, uint32_t line, uint32_t net, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *reason, const char *message)
{
    if (check->session != NULL) {
        check->session->line = line;
        check->session->net = net;
    }
    return refuse(check, reason, message);
}

static uint32_t track_count(const Check *check, TrackSource source)
{
    return source == FROM_SESSION ? check->session->wire_count : check->job->wire_count;
}

/* Get a track. Return false for a track that does not belong to the source. */
static bool track_at(const Check *check, TrackSource source, uint32_t index, // NOLINT(bugprone-easily-swappable-parameters)
                     Track *track)
{
    if (source != FROM_SESSION) {
        const CpDsnWire *wire = &check->job->wires[index];
        Track found = {wire->ends, wire->net, wire->width, wire->layer};
        *track = found;
        return (bool)(wire->locked == (source == FROM_BOARD));
    }
    const CpSesWire *wire = &check->session->wires[index];
    Track found = {wire->ends, wire->net, wire->width, wire->layer};
    *track = found;
    return wire->fixed;
}

/* ---- Tracks of one net -------------------------------------------------- */

/* Most work of the check is to compare tracks of one net. So order has the numbers of the
 * tracks of the board, sorted by their nets, and then those of the session. The pieces of
 * copper use this memory later. The tracks of one net keep their order. */
typedef struct {
    const uint32_t *list;
    uint32_t count;
} Tracks;

static uint32_t net_of(const Check *check, bool session, uint32_t index)
{
    return session ? check->session->wires[index].net : check->job->wires[index].net;
}

static bool before(const Check *check, bool session, uint32_t left, uint32_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t one = net_of(check, session, left);
    const uint32_t two = net_of(check, session, right);
    return (bool)(one < two || (one == two && left < right));
}

/* Move one entry down in the heap of the nets. */
static void sift_net(const Check *check, bool session, uint32_t *list, uint32_t start, // NOLINT(bugprone-easily-swappable-parameters)
                     uint32_t count)
{
    uint32_t at = start;
    while (at < count / 2U) {
        uint32_t child = 2U * at + 1U;
        if (child + 1U < count && before(check, session, list[child], list[child + 1U])) {
            child++;
        }
        if (!before(check, session, list[at], list[child])) {
            return;
        }
        const uint32_t moved = list[at];
        list[at] = list[child];
        list[child] = moved;
        at = child;
    }
}

static void sort_nets(const Check *check, bool session, uint32_t *list, uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        list[i] = i;
    }
    for (uint32_t i = count / 2U; i > 0U; --i) {
        sift_net(check, session, list, i - 1U, count);
    }
    for (uint32_t i = count; i > 1U; --i) {
        const uint32_t moved = list[0];
        list[0] = list[i - 1U];
        list[i - 1U] = moved;
        sift_net(check, session, list, 0U, i - 1U);
    }
}

static void sort_tracks(const Check *check)
{
    sort_nets(check, false, check->work->order, check->job->wire_count);
    sort_nets(check, true, &check->work->order[check->job->wire_count],
              check->session->wire_count);
}

/* The number of tracks with a smaller net than this one. */
static uint32_t tracks_below(const Check *check, bool session, uint64_t net, // NOLINT(bugprone-easily-swappable-parameters)
                             const uint32_t *list, uint32_t count)
{
    uint32_t low = 0U;
    uint32_t high = count;
    while (low < high) {
        const uint32_t middle = low + (high - low) / 2U;
        if (net_of(check, session, list[middle]) < net) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

/* Without sufficient work that is left, there are no tracks. */
static Tracks tracks_of(const Check *check, TrackSource source, uint32_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool session = (bool)(source == FROM_SESSION);
    const uint32_t *list = &check->work->order[session ? check->job->wire_count : 0U];
    const uint32_t all = track_count(check, source);
    const uint32_t first = tracks_below(check, session, net, list, all);
    const uint32_t end = tracks_below(check, session, (uint64_t)net + 1U, list, all);
    const bool enough = spend(check, (uint64_t)STEPS_PER_TRACK + end - first);
    const Tracks found = {&list[first], enough ? end - first : 0U};
    return found;
}

static bool near_width(int32_t left, int32_t right)
{
    int32_t diff = left - right;
    return (bool)(diff <= CP_DSN_TOLERANCE_NM && diff >= -CP_DSN_TOLERANCE_NM);
}

static bool near_points(CpBoardPoint left, CpBoardPoint right)
{
    double dx = (double)left.x - (double)right.x;
    double dy = (double)left.y - (double)right.y;
    double limit = (double)CP_DSN_TOLERANCE_NM;
    return (bool)(dx * dx + dy * dy <= limit * limit);
}

/* Are both ends of one range clearly outside the other range? */
static bool apart(int32_t a, int32_t b, int32_t c, int32_t d) // NOLINT(bugprone-easily-swappable-parameters)
{
    int32_t low = a < b ? a : b;
    int32_t high = a < b ? b : a;
    int32_t gap = 2 * CP_DSN_TOLERANCE_NM;
    return (bool)((c < low - gap && d < low - gap) || (c > high + gap && d > high + gap));
}

/* Is the point on the line of the track? */
static bool on_track(CpBoardPoint point, const Track *track)
{
    /* Most points are far away. This test is fast. */
    if (apart(track->ends[0].x, track->ends[1].x, point.x, point.x)
        || apart(track->ends[0].y, track->ends[1].y, point.y, point.y)) {
        return false;
    }
    CpSesShape disc = {&point, 1U, 0.0, false, false};
    CpSesShape line = {track->ends, 2U, 0.0, false, false};
    return cp_ses_closer(&disc, &line, (double)CP_DSN_TOLERANCE_NM);
}

/* The direction of a track, for positions along it. at is from 0 to 1. */
typedef struct {
    double dx;
    double dy;
    double square;
} Direction;

static Direction direction_of(const Track *track)
{
    Direction along = {(double)track->ends[1].x - (double)track->ends[0].x,
                       (double)track->ends[1].y - (double)track->ends[0].y, 0.0};
    along.square = along.dx * along.dx + along.dy * along.dy;
    return along;
}

static double position_of(const Track *track, const Direction *along,
                          CpBoardPoint point)
{
    double px = (double)point.x - (double)track->ends[0].x;
    double py = (double)point.y - (double)track->ends[0].y;
    double at = along->square > 0.0
        ? (px * along->dx + py * along->dy) / along->square : 0.0;
    if (at < 0.0) {
        return 0.0;
    }
    return at > 1.0 ? 1.0 : at;
}

static int32_t whole(double value)
{
    return (int32_t)(value < 0.0 ? value - 0.5 : value + 0.5);
}

static CpBoardPoint point_at(const Track *track, const Direction *along, double at)
{
    CpBoardPoint point = {whole((double)track->ends[0].x + at * along->dx),
                          whole((double)track->ends[0].y + at * along->dy)};
    return point;
}

/* Do both tracks have the same net, layer and width? */
static bool same_kind(const Track *left, const Track *right)
{
    return (bool)(left->net == right->net && left->layer == right->layer
                  && near_width(left->width, right->width));
}

/* Are both tracks of the same kind, and can they touch? */
static bool alike(const Track *left, const Track *right)
{
    return (bool)(same_kind(left, right)
                  && !apart(left->ends[0].x, left->ends[1].x, right->ends[0].x,
                            right->ends[1].x)
                  && !apart(left->ends[0].y, left->ends[1].y, right->ends[0].y,
                            right->ends[1].y));
}

/* Is there one track of the source on which both points are? */
static bool on_one(const Check *check, const Track *track, TrackSource source,
                   const CpBoardPoint ends[2])
{
    const Tracks near = tracks_of(check, source, track->net);
    for (uint32_t i = 0U; i < near.count; ++i) {
        Track other;
        if (track_at(check, source, near.list[i], &other) && alike(track, &other)
            && spend(check, (uint64_t)STEPS_PER_TRACK)
            && on_track(ends[0], &other) && on_track(ends[1], &other)) {
            return true;
        }
    }
    return false;
}

/* The part of the track from its start to the position "covered" is done. Move
 * this position with one more track, if that track is there. */
static void extend(double *covered, const Track *track, const Track *other)
{
    Direction along = direction_of(track);
    for (uint32_t k = 0U; k < 2U; ++k) {
        double end = position_of(track, &along, other->ends[k]);
        if (end > *covered && on_track(point_at(track, &along, end), other)) {
            *covered = end;
        }
    }
}

/* Is the position on this track? The work is small when the track is far away. */
static bool reaches(const Check *check, const Track *track, double covered,
                    const Track *other)
{
    const Direction along = direction_of(track);
    const CpBoardPoint point = point_at(track, &along, covered);
    return (bool)(spend(check, 1U)
                  && !apart(other->ends[0].x, other->ends[1].x, point.x, point.x)
                  && !apart(other->ends[0].y, other->ends[1].y, point.y, point.y)
                  && spend(check, 2U * (uint64_t)STEPS_PER_TRACK)
                  && on_track(point, other));
}

/* Move the position with the tracks of the source. The tracks of a line are usually in
 * one order, so the caller looks in both directions. */
static void add_tracks(const Check *check, const Track *track, TrackSource source,
                       bool backward, double *covered)
{
    const Tracks near = tracks_of(check, source, track->net);
    for (uint32_t i = 0U; i < near.count && *covered < 1.0; ++i) {
        const uint32_t place = backward ? near.count - 1U - i : i;
        Track other;
        if (track_at(check, source, near.list[place], &other)
            && alike(track, &other) && reaches(check, track, *covered, &other)) {
            extend(covered, track, &other);
        }
    }
}

static CpSesShape shape_of(const CpDsnJob *job, const CpDsnShape *shape)
{
    CpSesShape result = {&job->points[shape->first_point], shape->point_count,
                         (double)shape->width / 2.0, shape->filled, shape->filled};
    return result;
}

static CpBoardBox both_boxes(const CpBoardBox *left, const CpBoardBox *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpBoardBox box = *left;
    box.min.x = right->min.x < box.min.x ? right->min.x : box.min.x;
    box.min.y = right->min.y < box.min.y ? right->min.y : box.min.y;
    box.max.x = right->max.x > box.max.x ? right->max.x : box.max.x;
    box.max.y = right->max.y > box.max.y ? right->max.y : box.max.y;
    return box;
}

/* The box around a shape. */
static CpBoardBox box_of(const CpSesShape *shape)
{
    CpBoardBox box = {shape->points[0], shape->points[0]};
    int32_t grow = (int32_t)shape->radius + 1;
    for (uint32_t i = 1U; i < shape->count; ++i) {
        CpBoardPoint point = shape->points[i];
        box.min.x = point.x < box.min.x ? point.x : box.min.x;
        box.min.y = point.y < box.min.y ? point.y : box.min.y;
        box.max.x = point.x > box.max.x ? point.x : box.max.x;
        box.max.y = point.y > box.max.y ? point.y : box.max.y;
    }
    box.min.x -= grow;
    box.min.y -= grow;
    box.max.x += grow;
    box.max.y += grow;
    return box;
}

/* Is the point in the box around the shape? This test is fast, and most pads are far
 * away. */
static bool in_box(const Check *check, const CpSesShape *shape, CpBoardPoint point)
{
    const double reach = shape->radius + (double)CP_DSN_TOLERANCE_NM;
    bool low_x = false;
    bool high_x = false;
    bool low_y = false;
    bool high_y = false;
    const bool enough = spend(check, 1U + (uint64_t)shape->count);
    for (uint32_t i = 0U; enough && i < shape->count; ++i) {
        const double x = (double)shape->points[i].x - (double)point.x;
        const double y = (double)shape->points[i].y - (double)point.y;
        low_x = (bool)(low_x || x <= reach);
        high_x = (bool)(high_x || x >= -reach);
        low_y = (bool)(low_y || y <= reach);
        high_y = (bool)(high_y || y >= -reach);
    }
    return (bool)(low_x && high_x && low_y && high_y);
}

/* Is the point in the copper of the pad? */
static bool pad_has(const Check *check, const CpDsnPad *pad, uint32_t layer,
                    const CpSesShape *point)
{
    const CpDsnJob *job = check->job;
    for (uint32_t k = 0U; k < pad->copper_count; ++k) {
        const CpDsnCopper *copper = &job->copper[pad->first_copper + k];
        CpSesShape shape = shape_of(job, &copper->shape);
        shape.radius *= shape.count == 2U ? OVAL_GROWTH : 1.0;
        if (cp_dsn_layer_has(&copper->layers, layer)
            && in_box(check, &shape, point->points[0])
            && spend(check, (uint64_t)STEPS_PER_EDGE * shape.count)
            && cp_ses_closer(point, &shape, (double)CP_DSN_TOLERANCE_NM)) {
            return true;
        }
    }
    return false;
}

static bool via_has(const Check *check, const CpDsnVia *via, uint32_t layer,
                    const CpSesShape *point)
{
    const CpDsnViaType *type = &check->job->via_types[via->type];
    CpSesShape shape = {&via->position, 1U, (double)type->size / 2.0, false, false};
    return (bool)(cp_dsn_layer_has(&type->layers, layer)
                  && spend(check, (uint64_t)STEPS_PER_DISC)
                  && cp_ses_closer(point, &shape, (double)CP_DSN_TOLERANCE_NM));
}

/* The centre of a pad or via of the job. The vias are after the pads. */
static CpBoardPoint centre_of(const CpDsnJob *job, uint32_t index, uint32_t *net)
{
    if (index < job->pad_count) {
        *net = job->pads[index].net;
        return job->pads[index].position;
    }
    *net = job->vias[index - job->pad_count].net;
    return job->vias[index - job->pad_count].position;
}

/* Is the line in the copper of this pad or via? The line is examined at a number
 * of points. A line can be one point. */
static bool centre_has(const Check *check, uint32_t index, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                       const CpBoardPoint ends[2])
{
    const CpDsnJob *job = check->job;
    Track line = {ends, 0U, 0, 0U};
    Direction along = direction_of(&line);
    uint32_t steps = along.square > 0.0 ? (uint32_t)LINE_SAMPLES : 0U;
    for (uint32_t i = 0U; i <= steps; ++i) {
        CpBoardPoint point = point_at(&line, &along, (double)i / (double)LINE_SAMPLES);
        CpSesShape disc = {&point, 1U, 0.0, false, false};
        bool found = index < job->pad_count
            ? pad_has(check, &job->pads[index], layer, &disc)
            : via_has(check, &job->vias[index - job->pad_count], layer, &disc);
        if (!found) {
            return false;
        }
    }
    return true;
}

/* The box around the copper of a pad or via. The vias are after the pads. */
static CpBoardBox box_around(const Check *check, uint32_t index)
{
    const CpDsnJob *job = check->job;
    uint32_t net = CP_BOARD_NONE;
    const CpBoardPoint centre = centre_of(job, index, &net);
    CpBoardBox box = {centre, centre};
    const CpDsnPad none = {0};
    const CpDsnPad *pad = index < job->pad_count ? &job->pads[index] : &none;
    if (index >= job->pad_count) {
        const CpDsnVia *via = &job->vias[index - job->pad_count];
        const CpSesShape disc = {&via->position, 1U,
                                 (double)job->via_types[via->type].size / 2.0, false, false};
        box = box_of(&disc);
    }
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        CpSesShape shape = shape_of(job, &job->copper[pad->first_copper + i].shape);
        shape.radius *= OVAL_GROWTH;
        const CpBoardBox one = spend(check, shape.count) ? box_of(&shape) : box;
        box = both_boxes(&box, &one);
    }
    return box;
}

/* Look at the lines from one pad centre to the ends of the locked tracks. */
static bool stubs_from(const Check *check, const Track *track, uint32_t index,
                       double *covered)
{
    const CpDsnJob *job = check->job;
    uint32_t net = CP_BOARD_NONE;
    CpBoardPoint ends[2] = {centre_of(job, index, &net), {0, 0}};
    const CpBoardBox box = box_around(check, index);
    bool found = false;
    const Tracks near = tracks_of(check, FROM_BOARD, track->net);
    if (!spend(check, near.count)) {
        return false;
    }
    for (uint32_t k = 0U; k < 2U * near.count; ++k) {
        Track other;
        if (!track_at(check, FROM_BOARD, near.list[k / 2U], &other) || !same_kind(track, &other)) {
            continue;
        }
        ends[1] = other.ends[k % 2U];
        /* Such a line is completely in the copper. Most ends are far away. */
        if (apart(box.min.x, box.max.x, ends[1].x, ends[1].x)
            || apart(box.min.y, box.max.y, ends[1].y, ends[1].y)
            || !spend(check, 2U * (uint64_t)STEPS_PER_TRACK)) {
            continue;
        }
        Track stub = {ends, track->net, track->width, track->layer};
        double end = *covered;
        if (reaches(check, track, end, &stub)) {
            extend(&end, track, &stub);
        }
        bool complete = (bool)(on_track(track->ends[0], &stub)
                               && on_track(track->ends[1], &stub));
        if ((end > *covered || complete) && centre_has(check, index, track->layer, ends)) {
            *covered = end;
            found = (bool)(found || complete);
        }
    }
    return found;
}

/* Freerouting connects a locked track that ends beside the centre of a pad or
 * via: it adds a short locked track from that end to the centre. It can split
 * that track where a different track joins it. The track is in the pad, so it
 * changes nothing. Move the position with such tracks. Return true when one of
 * them covers the complete track. */
static bool add_stubs(const Check *check, const Track *track, double *covered)
{
    const CpDsnJob *job = check->job;
    bool found = false;
    if (!spend(check, (uint64_t)job->pad_count + job->via_count)) {
        return false;
    }
    for (uint32_t i = 0U; i < job->pad_count + job->via_count; ++i) {
        uint32_t net = CP_BOARD_NONE;
        (void)centre_of(job, i, &net);
        Direction along = direction_of(track);
        CpBoardPoint start = point_at(track, &along, *covered);
        const CpBoardPoint here[2] = {start, start};
        if (net == track->net && centre_has(check, i, track->layer, here)) {
            found = (bool)(stubs_from(check, track, i, covered) || found);
        }
    }
    return found;
}

/* A track without a length in the design file. */
static bool is_dot(const Track *track)
{
    return (bool)(cp_dsn_grid(track->ends[0].x) == cp_dsn_grid(track->ends[1].x)
                  && cp_dsn_grid(track->ends[0].y) == cp_dsn_grid(track->ends[1].y));
}

/* Is every part of this track on a track of the source? The router can join
 * tracks that are in line, and split a track at a connection. The part between a
 * locked track and the centre of its pad is accepted only for a track of the
 * session. A dot is accepted only for a track of the board: the router does not
 * return it. */
static bool is_covered(const Check *check, const Track *track, TrackSource source)
{
    double covered = 0.0;
    if (near_points(track->ends[0], track->ends[1])) {
        return (bool)(on_one(check, track, source, track->ends)
                      || (source == FROM_SESSION && is_dot(track))
                      || (source == FROM_BOARD && add_stubs(check, track, &covered)));
    }
    Direction along = direction_of(track);
    /* Each step moves the position to a different track end or pad centre. */
    uint32_t steps = 2U * track_count(check, source) + check->job->pad_count
                     + check->job->via_count + 2U;
    for (uint32_t i = 0U; i < steps && covered < 1.0; ++i) {
        double before = covered;
        add_tracks(check, track, source, (bool)(i % 2U == 1U), &covered);
        if (covered <= before && source == FROM_BOARD) {
            (void)add_stubs(check, track, &covered);
        }
        if (covered <= before) {
            return near_points(point_at(track, &along, covered), track->ends[1]);
        }
    }
    return (bool)(covered >= 1.0);
}

static bool via_returned(const Check *check, const CpDsnVia *via)
{
    const bool enough = spend(check, check->session->via_count);
    for (uint32_t i = 0U; enough && i < check->session->via_count; ++i) {
        const CpSesVia *other = &check->session->vias[i];
        if (other->fixed && other->net == via->net && other->type == via->type
            && near_points(other->position, via->position)) {
            return true;
        }
    }
    return false;
}

static bool via_on_board(const Check *check, const CpSesVia *via)
{
    const bool enough = spend(check, check->job->via_count);
    for (uint32_t i = 0U; enough && i < check->job->via_count; ++i) {
        const CpDsnVia *other = &check->job->vias[i];
        if (other->locked && other->net == via->net && other->type == via->type
            && near_points(other->position, via->position)) {
            return true;
        }
    }
    return false;
}

static bool check_locked(const Check *check)
{
    static const char message[] =
        "The router session moves, changes or removes a locked track or via.";
    Track track;
    for (uint32_t i = 0U; i < check->job->wire_count; ++i) {
        if (track_at(check, FROM_BOARD, i, &track)
            && !is_covered(check, &track, FROM_SESSION)) {
            return refuse_at(check, 0U, track.net, "session_locked", message);
        }
    }
    for (uint32_t i = 0U; i < check->job->via_count; ++i) {
        const CpDsnVia *via = &check->job->vias[i];
        if (via->locked && !via_returned(check, via)) {
            return refuse_at(check, 0U, via->net, "session_locked", message);
        }
    }
    return true;
}

/* Mark the tracks and vias that are not on the board. Such copper with the mark
 * of a locked track is a longer or changed locked track. */
static bool mark_added(const Check *check)
{
    static const char message[] =
        "The router session has a locked track or via that is not on the board.";
    Track track;
    for (uint32_t i = 0U; i < check->session->wire_count; ++i) {
        CpSesWire *wire = &check->session->wires[i];
        wire->kept = false;
        wire->added = (bool)!(track_at(check, FROM_SESSION, i, &track)
                              && is_covered(check, &track, FROM_BOARD));
        if (wire->added && wire->fixed) {
            return refuse_at(check, wire->line, wire->net, "session_locked", message);
        }
        check->result->wires += wire->added ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < check->session->via_count; ++i) {
        CpSesVia *via = &check->session->vias[i];
        via->kept = false;
        via->added = (bool)!(via->fixed && via_on_board(check, via));
        if (via->added && via->fixed) {
            return refuse_at(check, via->line, via->net, "session_locked", message);
        }
        check->result->vias += via->added ? 1U : 0U;
    }
    return true;
}

/* Freerouting can put copper over the edge near a pad at the edge, or in a zone that
 * is larger than the board. That copper is never used. */
typedef struct {
    uint32_t line;
    uint32_t net;
} Place;

static bool leave_out(const Check *check, const Place *place, bool *added, uint32_t *count)
{
    if (!check->job->drop_outside) {
        return refuse_at(check, place->line, place->net, "session_outline",
            "The router session has copper outside the board.");
    }
    *added = false;
    *count -= 1U;
    check->result->outside++;
    return true;
}

static bool foreign_net(const Check *check, uint32_t line, uint32_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    return refuse_at(check, line, net, "session_net",
        "The router session changes a net that is not for the router.");
}

static bool kept_out(const Check *check, uint32_t line, uint32_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    return refuse_at(check, line, net, "session_keepout",
        "The router session has a track or via in an area where it is not permitted.");
}

/* The router returns an unlocked track or via of the board with its own size. */
static bool old_width(const Check *check, const CpSesWire *wire)
{
    const CpDsnJob *job = check->job;
    const Tracks near = tracks_of(check, FROM_UNLOCKED, wire->net);
    for (uint32_t i = 0U; i < near.count; ++i) {
        const CpDsnWire *old = &job->wires[near.list[i]];
        if (!old->locked && near_width(old->width, wire->width)) {
            return true;
        }
    }
    return false;
}

/* The caller permits this narrow track. */
static bool is_permitted(const Check *check, const CpSesWire *wire)
{
    const int32_t least = check->permit == NULL ? 0 : check->permit->widths[wire->net];
    return (bool)(least > 0 && wire->width >= least);
}

static bool old_via(const Check *check, const CpSesVia *via, bool *same_place)
{
    const CpDsnJob *job = check->job;
    const bool enough = spend(check, job->via_count);
    bool found = false;
    *same_place = false;
    for (uint32_t i = 0U; enough && i < job->via_count && !*same_place; ++i) {
        const CpDsnVia *old = &job->vias[i];
        if (!old->locked && old->net == via->net && old->type == via->type) {
            found = true;
            *same_place = near_points(old->position, via->position);
        }
    }
    return found;
}

/* The place at this part of the track, from 0 to PARTS. */
static CpBoardPoint place_on(const CpBoardPoint ends[2], int64_t part)
{
    const int64_t x = (int64_t)ends[1].x - ends[0].x;
    const int64_t y = (int64_t)ends[1].y - ends[0].y;
    CpBoardPoint place = {(int32_t)(ends[0].x + x * part / PARTS),
                          (int32_t)(ends[0].y + y * part / PARTS)};
    return place;
}

/* The number of parts from the first end that are completely in this copper. */
static int64_t parts_in(const CpSesShape *copper, const CpBoardPoint ends[2], double radius)
{
    int64_t low = -1;
    int64_t high = (int64_t)PARTS + 1;
    while (high - low > 1) {
        const int64_t middle = (low + high) / 2;
        const CpBoardPoint line[2] = {ends[0], place_on(ends, middle)};
        const CpSesShape start = {line, 2U, radius, false, false};
        if (cp_ses_contains(copper, &start)) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return low;
}

/* The same for all copper of a pad on the layer of the track. */
static int64_t parts_in_pad(const Check *check, const CpDsnPad *pad, const CpSesWire *wire,
                            const CpBoardPoint ends[2])
{
    const CpDsnJob *job = check->job;
    int64_t most = 0;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &job->copper[pad->first_copper + i];
        const CpSesShape shape = shape_of(job, &copper->shape);
        /* KiCad can remove copper that only the hole connects. */
        if (!copper->hole_only && cp_dsn_layer_has(&copper->layers, wire->layer)
            && in_box(check, &shape, ends[0])
            && spend(check, (uint64_t)PART_TRIES * STEPS_PER_EDGE * shape.count)) {
            int64_t parts = parts_in(&shape, ends, (double)wire->width / 2.0);
            most = parts > most ? parts : most;
        }
    }
    return most;
}

/* Go from the first end of a track to the place where it leaves the pads of its net.
 * Return false when the complete track is in a pad. */
static bool leave_pads(const Check *check, const CpSesWire *wire, CpBoardPoint ends[2])
{
    const CpDsnJob *job = check->job;
    const bool enough = spend(check, job->pad_count);
    int64_t most = 0;
    for (uint32_t i = 0U; enough && i < job->pad_count; ++i) {
        if (job->pads[i].net == wire->net) {
            int64_t parts = parts_in_pad(check, &job->pads[i], wire, ends);
            most = parts > most ? parts : most;
        }
    }
    ends[0] = place_on(ends, most);
    return (bool)(most < PARTS);
}

/* An area for the copper of a text is larger than the text, and it can be on a pad.
 * A track in the copper of its own pad adds no copper there. An area without a
 * clearance is not copper, and it has no such exception. */
static bool avoids_areas(const Check *check, const CpSesWire *wire)
{
    const CpDsnJob *job = check->job;
    const CpBoardLayerSet layers = cp_dsn_layer_only(wire->layer);
    CpBoardPoint ends[2] = {wire->ends[1], wire->ends[0]};
    const CpSesShape complete = {wire->ends, 2U, (double)wire->width / 2.0, false, false};
    if (!cp_ses_in_area(job, &complete, &layers, CP_SES_FOR_TRACKS)) {
        return true;
    }
    /* Look at the areas two times more. */
    if (!spend(check, 2U * check->areas)
        || cp_ses_in_area(job, &complete, &layers, CP_SES_FOR_RULES)) {
        return false;
    }
    bool rest = leave_pads(check, wire, ends);
    const CpBoardPoint start = ends[0];
    ends[0] = wire->ends[0];
    ends[1] = start;
    rest = (bool)(rest && leave_pads(check, wire, ends));
    const CpSesShape shape = {ends, 2U, (double)wire->width / 2.0, false, false};
    return (bool)(!rest || !cp_ses_in_area(job, &shape, &layers, CP_SES_FOR_TRACKS));
}

/* Freerouting can draw a track in the zone of its own net on a power layer. */
static bool in_power_zone(const CpDsnJob *job, const CpSesWire *wire)
{
    for (uint32_t i = 0U; i < job->plane_count; ++i) {
        if (job->planes[i].layer == wire->layer && job->planes[i].net == wire->net
            && job->planes[i].use == CP_DSN_PLANE_JOINS) {
            return true;
        }
    }
    return false;
}

/* A track on a layer without routing is never used. */
static bool check_layer(const Check *check, CpSesWire *wire)
{
    if (!in_power_zone(check->job, wire)) {
        return refuse_at(check, wire->line, wire->net, "session_layer",
            "The router session has a track on a layer without routing.");
    }
    wire->added = false;
    check->result->wires--;
    check->result->zone_tracks++;
    return true;
}

static bool check_wire(const Check *check, CpSesWire *wire)
{
    const CpDsnJob *job = check->job;
    const CpDsnClass *rule = &job->classes[job->nets[wire->net].net_class];
    const Track track = {wire->ends, wire->net, wire->width, wire->layer};
    CpSesShape shape = {wire->ends, 2U, (double)wire->width / 2.0, false, false};
    if (!rule->routed) {
        return foreign_net(check, wire->line, wire->net);
    }
    wire->kept = is_covered(check, &track, FROM_UNLOCKED);
    if (wire->kept) {
        return true;
    }
    if (!spend(check, check->areas)) {
        return false;
    }
    if (!cp_dsn_layer_has(&job->routed_layers, wire->layer)) {
        return check_layer(check, wire);
    }
    if (wire->width < rule->width - CP_DSN_TOLERANCE_NM && !old_width(check, wire)
        && !is_permitted(check, wire)) {
        return refuse_at(check, wire->line, wire->net, "session_width",
            "The router session has a track that is narrower than its net class.");
    }
    if (!avoids_areas(check, wire)) {
        return kept_out(check, wire->line, wire->net);
    }
    if (!cp_ses_on_board(check->job, &shape)) {
        const Place place = {wire->line, wire->net};
        return leave_out(check, &place, &wire->added, &check->result->wires);
    }
    return true;
}

static bool check_via(const Check *check, CpSesVia *via)
{
    const CpDsnJob *job = check->job;
    const CpDsnClass *rule = &job->classes[job->nets[via->net].net_class];
    const CpDsnViaType *type = &job->via_types[via->type];
    CpSesShape shape = {&via->position, 1U, (double)type->size / 2.0, false, false};
    bool same_place = false;
    if (!rule->routed) {
        return foreign_net(check, via->line, via->net);
    }
    if (!old_via(check, via, &same_place) && via->type != rule->via) {
        return refuse_at(check, via->line, via->net, "session_via",
            "The router session has a via that is not the via of its net class.");
    }
    via->kept = same_place;
    if (same_place) {
        return true;
    }
    if (!spend(check, check->areas)) {
        return false;
    }
    if (cp_ses_in_area(job, &shape, &type->layers, CP_SES_FOR_VIAS)) {
        return kept_out(check, via->line, via->net);
    }
    if (!cp_ses_on_board(check->job, &shape)) {
        const Place place = {via->line, via->net};
        return leave_out(check, &place, &via->added, &check->result->vias);
    }
    return true;
}

/* The work to compare one track or via with the areas and with the outline. */
static uint64_t area_steps(const CpDsnJob *job)
{
    uint64_t steps = 1U;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const uint32_t points = job->keepouts[i].shape.point_count;
        steps += points == 1U ? 1U : (uint64_t)STEPS_PER_POINT * points;
    }
    for (uint32_t i = 0U; i < job->contour_count; ++i) {
        steps += (uint64_t)STEPS_PER_POINT * job->contours[i].point_count;
    }
    return steps;
}

/* The work for the new copper of a usual route: all unlocked tracks and vias change, or
 * the router adds some tracks and vias for each missing connection. */
static uint64_t route_steps(const Check *check)
{
    const uint64_t changed = (uint64_t)check->result->wires + check->result->vias;
    const uint64_t added = (uint64_t)PIECES_PER_CONNECTION * check->result->connections;
    return check->areas * (changed > added ? changed : added);
}

static bool check_added(Check *check)
{
    check->areas = area_steps(check->job);
    if (check->trial && !spend(check, route_steps(check))) {
        return false;
    }
    for (uint32_t i = 0U; i < check->session->wire_count; ++i) {
        CpSesWire *wire = &check->session->wires[i];
        if (wire->added && (!check_wire(check, wire) || *check->steps == 0U)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < check->session->via_count; ++i) {
        CpSesVia *via = &check->session->vias[i];
        if (via->added && (!check_via(check, via) || *check->steps == 0U)) {
            return false;
        }
    }
    return true;
}

/* Add one piece of copper. The number of pieces is checked before. */
static void add_item(Check *check, const CpSesItem *item)
{
    CpSesItem *slot = &check->work->items[check->count];
    *slot = *item;
    slot->box = box_of(&item->shape);
    slot->parent = check->count;
    slot->seen = false;
    check->work->order[check->count] = check->count;
    check->count++;
}

static CpSesItem make_item(CpSesKind kind, uint32_t net, CpBoardLayerSet layers) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSesShape none = {NULL, 0U, 0.0, false, false};
    CpSesItem item = {{{0, 0}, {0, 0}}, layers, none, none, layers, 0U, 0U, 0U, 0U, kind, net, 0,
                      CP_BOARD_NONE, CP_BOARD_NONE, 0U, 0U, false, false, false, 0U, false, false, false, false, false, false};
    return item;
}

static CpSesItem pad_item(const CpDsnJob *job, uint32_t index, const CpDsnCopper *copper)
{
    const CpDsnPad *pad = &job->pads[index];
    CpSesItem item = make_item(CP_SES_PAD, pad->net, copper->layers);
    item.pad = index;
    item.clearance = pad->clearance;
    item.shape = shape_of(job, &copper->shape);
    if (copper->hole_only) {
        item.hole = shape_of(job, &pad->hole);
    }
    item.no_zone = pad->no_zone;
    item.span = pad->span;
    item.vague = pad->vague;
    return item;
}

static int32_t limited(int64_t value)
{
    const int64_t least = value < INT32_MIN ? INT32_MIN : value;
    return (int32_t)(least > INT32_MAX ? INT32_MAX : least);
}

static CpBoardBox wider_box(const CpBoardBox *box, int64_t grow)
{
    const CpBoardBox wide = {{limited(box->min.x - grow), limited(box->min.y - grow)},
                             {limited(box->max.x + grow), limited(box->max.y + grow)}};
    return wide;
}

/* The longer side of a box. */
static int64_t side_of(const CpBoardBox *box)
{
    const int64_t wide = (int64_t)box->max.x - box->min.x;
    const int64_t high = (int64_t)box->max.y - box->min.y;
    return wide > high ? wide : high;
}

/* A via that touches the pad on one layer can bring the copper back on a different layer.
 * So all pieces of a pad with a hole have one box. It contains all copper of the pad, which
 * starts at first, and its holes. A part of a hole can be outside the copper. For a pad with a
 * form that KiCad possibly sees in a different way, the box is larger by its longer side. */
static void widen_pad(const Check *check, uint32_t first, const CpDsnPad *pad)
{
    CpSesItem *items = check->work->items;
    const CpDsnShape *const holes[2] = {&pad->hole, &pad->drill};
    CpBoardBox box = items[first].box;
    if (pad->hole.point_count == 0U && pad->drill.point_count == 0U && !pad->vague) {
        return;
    }
    for (uint32_t i = first + 1U; i < check->count; ++i) {
        box = both_boxes(&box, &items[i].box);
    }
    for (size_t i = 0U; i < 2U; ++i) {
        if (holes[i]->point_count > 0U) {
            const CpSesShape hole = shape_of(check->job, holes[i]);
            const CpBoardBox around = box_of(&hole);
            box = both_boxes(&box, &around);
        }
    }
    box = wider_box(&box, pad->vague ? side_of(&box) : 0);
    for (uint32_t i = first; i < check->count; ++i) {
        items[i].box = box;
    }
}

static void add_pads(Check *check)
{
    const CpDsnJob *job = check->job;
    uint32_t part = 0U;
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        const CpDsnPad *pad = &job->pads[i];
        uint32_t first = check->count;
        /* Each pad is in one component, in the order of the records. */
        if (part + 1U < job->component_count && i >= job->components[part + 1U].first_pad) {
            part++;
        }
        for (uint32_t k = 0U; k < pad->copper_count; ++k) {
            CpSesItem item = pad_item(job, i, &job->copper[pad->first_copper + k]);
            item.part = pad->via ? CP_BOARD_NONE : part;
            add_item(check, &item);
            check->work->items[check->count - 1U].parent = first;
        }
        widen_pad(check, first, pad);
    }
}

/* A via has the same copper on each of its layers. A narrow ring needs more space around it, for
 * the hole. */
static CpSesItem via_item(const CpDsnJob *job, CpSesKind kind, const CpBoardPoint *position,
                          uint32_t net, uint32_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnViaType *type = &job->via_types[index];
    const CpSesShape disc = {position, 1U, (double)type->size / 2.0, false, false};
    const int32_t rest = job->hole_clearance - (type->size - type->drill) / 2;
    CpSesItem item = make_item(kind, net, type->layers);
    item.shape = disc;
    item.clearance = rest > 0 ? rest : 0;
    return item;
}

static void add_board(Check *check)
{
    const CpDsnJob *job = check->job;
    add_pads(check);
    for (uint32_t i = 0U; i < job->plane_count; ++i) {
        const CpDsnPlane *plane = &job->planes[i];
        CpDsnShape shape = {plane->first_point, plane->point_count, 0, true};
        CpSesItem item = make_item(CP_SES_PLANE, plane->net,
                                   cp_dsn_layer_only(plane->layer));
        item.shape = shape_of(job, &shape);
        item.clearance = plane->clearance;
        item.no_zone = (bool)(plane->use != CP_DSN_PLANE_JOINS);
        /* KiCad fills the zone again, so its copper is not known. */
        item.vague = true;
        add_item(check, &item);
    }
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        CpSesItem item = make_item(CP_SES_LOCKED, wire->net,
                                   cp_dsn_layer_only(wire->layer));
        CpSesShape line = {wire->ends, 2U, (double)wire->width / 2.0, false, false};
        item.shape = line;
        item.arc = wire->arc;
        item.wire = i;
        if (wire->locked) {
            add_item(check, &item);
            CpBoardBox *box = &check->work->items[check->count - 1U].box;
            *box = wider_box(box, wire->opening);
        }
    }
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        const CpSesItem item = via_item(job, CP_SES_LOCKED, &via->position, via->net, via->type);
        if (via->locked) {
            add_item(check, &item);
        }
    }
}

static void add_session(Check *check)
{
    for (uint32_t i = 0U; i < check->session->wire_count; ++i) {
        const CpSesWire *wire = &check->session->wires[i];
        CpSesItem item = make_item(CP_SES_ADDED, wire->net,
                                   cp_dsn_layer_only(wire->layer));
        CpSesShape line = {wire->ends, 2U, (double)wire->width / 2.0, false, false};
        item.shape = line;
        item.line = wire->line;
        item.fresh = (bool)!wire->kept;
        if (wire->added) {
            add_item(check, &item);
        }
    }
    for (uint32_t i = 0U; i < check->session->via_count; ++i) {
        const CpSesVia *via = &check->session->vias[i];
        CpSesItem item = via_item(check->job, CP_SES_ADDED, &via->position, via->net, via->type);
        item.line = via->line;
        item.fresh = (bool)!via->kept;
        if (via->added) {
            add_item(check, &item);
        }
    }
}

/* Has the job copper that KiCad can remove? */
static bool has_rings(const CpDsnJob *job)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < job->copper_count; ++i) {
        found = job->copper[i].hole_only;
    }
    return found;
}

/* Add the areas with copper or a hole, and the rule areas. Only the copper that KiCad can
 * remove is compared with them. */
static void add_areas(Check *check)
{
    const CpDsnJob *job = check->job;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        const bool rule = (bool)(area->clearance == 0 && area->drill == 0);
        CpSesItem item = make_item(CP_SES_AREA, area->net, area->layers);
        item.shape = shape_of(job, &area->shape);
        item.span = area->span;
        item.clearance = area->clearance;
        /* An area can be larger than its copper. */
        item.vague = true;
        item.no_vias = (bool)(rule && area->vias);
        item.no_pads = (bool)(rule && area->pads);
        if (area->clearance > 0 || item.no_vias || item.no_pads) {
            add_item(check, &item);
        }
    }
}

/* Move one entry down in the heap of the left edges. */
static void sift(const CpSesItem *items, uint32_t *order, uint32_t start, // NOLINT(bugprone-easily-swappable-parameters)
                 uint32_t count)
{
    uint32_t at = start;
    while (at < count / 2U) {
        uint32_t child = 2U * at + 1U;
        if (child + 1U < count
            && items[order[child + 1U]].box.min.x > items[order[child]].box.min.x) {
            child++;
        }
        if (items[order[child]].box.min.x <= items[order[at]].box.min.x) {
            return;
        }
        uint32_t moved = order[at];
        order[at] = order[child];
        order[child] = moved;
        at = child;
    }
}

/* Sort the pieces by their left edge, without more memory. */
static void sort_items(const CpSesItem *items, uint32_t *order, uint32_t count)
{
    for (uint32_t i = count / 2U; i > 0U; --i) {
        sift(items, order, i - 1U, count);
    }
    for (uint32_t i = count; i > 1U; --i) {
        uint32_t moved = order[0];
        order[0] = order[i - 1U];
        order[i - 1U] = moved;
        sift(items, order, 0U, i - 1U);
    }
}

static uint32_t root_of(CpSesItem *items, uint32_t index)
{
    uint32_t at = index;
    while (items[at].parent != at) {
        items[at].parent = items[items[at].parent].parent;
        at = items[at].parent;
    }
    return at;
}

/* The zones are a second step, so that the connections by zones are known. */
static bool can_touch(const Check *check, const CpSesItem *left, const CpSesItem *right)
{
    bool zone = (bool)(left->kind == CP_SES_PLANE || right->kind == CP_SES_PLANE);
    if (zone && (left->no_zone || right->no_zone)) {
        return false;
    }
    return (bool)(zone == check->zones && left->box.min.y <= right->box.max.y
                  && right->box.min.y <= left->box.max.y
                  && cp_dsn_layers_overlap(&left->layers, &right->layers));
}

static uint64_t touch_steps(const CpSesItem *left, const CpSesItem *right)
{
    return (uint64_t)STEPS_PER_EDGE * left->shape.count * right->shape.count;
}

/* Is there a contact of two nets? KiCad removes the unused copper of a pad on a layer
 * where nothing connects to it. So an old track can be there, but not a new one. A ring
 * that comes back is examined later (cp_ses_rings). least is the overlap that they need: a
 * very small overlap is not a certain short circuit of the board. */
static bool is_short(const CpSesItem *left, const CpSesItem *right, int32_t least)
{
    const double overlap = -(double)least;
    if (!cp_ses_closer(&left->shape, &right->shape, overlap)) {
        return false;
    }
    const CpSesItem *pad = left->hole.count > 0U ? left : right;
    const CpSesItem *other = pad == left ? right : left;
    return (bool)(pad->hole.count == 0U || cp_ses_closer(&pad->hole, &other->shape, overlap)
                  || other->fresh);
}

/* Must the trial look for a contact of these pieces? A contact of two pads is a decision of
 * the person who made the footprints. The copper of a net that is not for the router can be
 * connected to a different net with purpose, such as in a net tie. */
static bool looks_for_short(const Check *check, const CpSesItem *left, const CpSesItem *right)
{
    const CpDsnJob *job = check->job;
    const bool added = (bool)(left->kind == CP_SES_ADDED || right->kind == CP_SES_ADDED);
    if (added || !check->trial || (left->pad != CP_BOARD_NONE && right->pad != CP_BOARD_NONE)) {
        return added;
    }
    return (bool)((left->net == CP_BOARD_NONE || job->classes[job->nets[left->net].net_class].routed)
                  && (right->net == CP_BOARD_NONE
                      || job->classes[job->nets[right->net].net_class].routed));
}

/* The copper that connects: only the hole, when KiCad can remove the other copper. The form of
 * a vague pad is not known, but its position is in its copper. */
static CpSesShape contact_of(const CpDsnJob *job, const CpSesItem *item)
{
    if (item->hole.count > 0U) {
        return item->hole;
    }
    if (item->vague && item->pad != CP_BOARD_NONE) {
        const CpSesShape position = {&job->pads[item->pad].position, 1U, 0.0, false, false};
        return position;
    }
    return item->shape;
}

/* Is the point in the shape, and farther from its edge than depth? */
static bool is_deep(const CpSesShape *shape, const CpBoardPoint *at, double depth)
{
    const CpSesShape point = {at, 1U, 0.0, false, false};
    const CpSesShape edge = {shape->points, shape->count, 0.0, true, false};
    if (!shape->solid) {
        return cp_ses_closer(shape, &point, -depth);
    }
    return (bool)(cp_ses_inside(shape->points, shape->count, *at)
                  && !cp_ses_closer(&edge, &point, depth));
}

static CpBoardPoint middle_of(CpBoardPoint from, CpBoardPoint to)
{
    const CpBoardPoint middle = {(int32_t)(((int64_t)from.x + to.x) / 2),
                                 (int32_t)(((int64_t)from.y + to.y) / 2)};
    return middle;
}

/* Is a corner of the first polygon deep in the second one? */
static bool has_deep_corner(const CpSesShape *from, const CpSesShape *into, double depth)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < from->count; ++i) {
        found = is_deep(into, &from->points[i], depth);
    }
    return found;
}

/* Is it a rectangle whose corners are the same in KiCad? Half of an odd size is rounded. */
static bool is_exact(const CpSesShape *shape)
{
    const CpBoardBox box = box_of(shape);
    bool exact = (bool)(shape->count == 4U
                        && ((int64_t)box.max.x - box.min.x) % 2 == 0
                        && ((int64_t)box.max.y - box.min.y) % 2 == 0);
    for (uint32_t i = 0U; exact && i < shape->count; ++i) {
        const CpBoardPoint to = shape->points[(i + 1U) % shape->count];
        exact = (bool)((shape->points[i].x == to.x) != (shape->points[i].y == to.y));
    }
    return exact;
}

/* The outlines of two polygons have an error. So one point must be deep in both of them: the
 * centre of the common part of their boxes, or a corner. Two exact rectangles can also have a
 * part of a side in common, such as the parts of a thermal pad. */
static bool overlap_deep(const CpSesShape *left, const CpSesShape *right, double depth)
{
    const CpBoardBox one = box_of(left);
    const CpBoardBox two = box_of(right);
    const CpBoardPoint low = {one.min.x > two.min.x ? one.min.x : two.min.x,
                              one.min.y > two.min.y ? one.min.y : two.min.y};
    const CpBoardPoint high = {one.max.x < two.max.x ? one.max.x : two.max.x,
                               one.max.y < two.max.y ? one.max.y : two.max.y};
    const CpBoardPoint centre = middle_of(low, high);
    if (is_exact(left) && is_exact(right)) {
        /* Each box is 1 nm larger at each side. */
        const double wide = (double)high.x - (double)low.x - 2.0;
        const double tall = (double)high.y - (double)low.y - 2.0;
        return (bool)(wide >= 0.0 && tall >= 0.0 && (wide > depth || tall > depth));
    }
    return (bool)((is_deep(left, &centre, depth) && is_deep(right, &centre, depth))
                  || has_deep_corner(left, right, depth)
                  || has_deep_corner(right, left, depth));
}

/* Is this part of an arc the next part of the one before it? */
static bool goes_on(const CpDsnJob *job, uint32_t index)
{
    const CpDsnWire *part = &job->wires[index];
    return (bool)(index > 0U && part->arc && part->follows
                  && part->ends[0].x == job->wires[index - 1U].ends[1].x
                  && part->ends[0].y == job->wires[index - 1U].ends[1].y);
}

/* The first and the last part of an arc. */
typedef struct {
    uint32_t first;
    uint32_t last;
} Parts;

/* Return false when the work limit is not sufficient. */
static bool parts_of(const Check *check, uint32_t index, Parts *parts)
{
    const CpDsnJob *job = check->job;
    parts->first = index;
    parts->last = index;
    while (goes_on(job, parts->first)) {
        parts->first--;
    }
    while (parts->last + 1U < job->wire_count && goes_on(job, parts->last + 1U)) {
        parts->last++;
    }
    return spend(check, (uint64_t)parts->last - parts->first + 1U);
}

static bool is_same(CpBoardPoint left, CpBoardPoint right)
{
    return (bool)(left.x == right.x && left.y == right.y);
}

/* KiCad sees each contact of two arcs only where they have the same end. */
static bool share_end(const Check *check, const CpSesItem *left, const CpSesItem *right)
{
    const CpDsnJob *job = check->job;
    Parts one;
    Parts two;
    if (!parts_of(check, left->wire, &one) || !parts_of(check, right->wire, &two)) {
        return false;
    }
    const CpBoardPoint a[2] = {job->wires[one.first].ends[0], job->wires[one.last].ends[1]};
    const CpBoardPoint b[2] = {job->wires[two.first].ends[0], job->wires[two.last].ends[1]};
    return (bool)(is_same(a[0], b[0]) || is_same(a[0], b[1])
                  || is_same(a[1], b[0]) || is_same(a[1], b[1]));
}

/* Is it a polygon with only vertical and horizontal sides, or almost? */
static bool is_upright(const CpSesShape *shape)
{
    bool upright = shape->solid;
    for (uint32_t i = 0U; upright && i < shape->count; ++i) {
        const CpBoardPoint to = shape->points[(i + 1U) % shape->count];
        const int64_t x = (int64_t)to.x - shape->points[i].x;
        const int64_t y = (int64_t)to.y - shape->points[i].y;
        upright = (bool)((x < CP_DSN_OUTLINE_ERROR_NM && x > -CP_DSN_OUTLINE_ERROR_NM)
                         || (y < CP_DSN_OUTLINE_ERROR_NM && y > -CP_DSN_OUTLINE_ERROR_NM));
    }
    return upright;
}

/* KiCad 10.0.9 does not see each contact of an arc with a pad or via. It sees each one where the
 * centre line of the arc goes through the edge, but not at an upright rectangle. */
static bool goes_through(const Check *check, const CpSesItem *arc, const CpSesShape *shape,
                         double depth)
{
    const CpDsnJob *job = check->job;
    Parts parts;
    bool inside = false;
    bool outside = false;
    if (is_upright(shape) || !parts_of(check, arc->wire, &parts)
        || !spend(check, 4U * (uint64_t)STEPS_PER_EDGE * shape->count
                             * ((uint64_t)parts.last - parts.first + 1U))) {
        return false;
    }
    for (uint32_t i = parts.first; !(inside && outside) && i <= parts.last; ++i) {
        for (size_t k = 0U; k < 2U; ++k) {
            const CpSesShape end = {&job->wires[i].ends[k], 1U, 0.0, false, false};
            inside = (bool)(inside || is_deep(shape, &job->wires[i].ends[k], depth));
            outside = (bool)(outside || !cp_ses_closer(shape, &end, depth));
        }
    }
    return (bool)(inside && outside);
}

/* Does KiCad see the contact of this piece with the other one? This is only a question for an
 * arc. A track and a zone have no such problem. */
static bool is_seen(const Check *check, const CpSesItem *item, const CpSesItem *other,
                    double depth)
{
    const CpSesShape shape = contact_of(check->job, other);
    const bool track = (bool)(other->pad == CP_BOARD_NONE && shape.count == 2U);
    return (bool)(!item->arc || track || other->kind == CP_SES_PLANE
                  || goes_through(check, item, &shape, depth));
}

/* Are the two pieces connected with certainty? The outlines of a polygon and of an arc have an
 * error, so they must overlap by more than it. A connection that KiCad does not see would make
 * a result complete. */
static bool are_joined(const Check *check, const CpSesItem *left, const CpSesItem *right)
{
    const CpSesShape one = contact_of(check->job, left);
    const CpSesShape two = contact_of(check->job, right);
    double depth = left->arc || right->arc
        ? 2.0 * (double)CP_DSN_ARC_ERROR_NM : (double)CP_DSN_TOLERANCE_NM;
    /* The error of one polygon is half of the sum. */
    depth = one.solid || two.solid ? (double)CP_DSN_OUTLINE_ERROR_NM / 2.0 : depth;
    if (left->arc && right->arc) {
        return share_end(check, left, right);
    }
    if (one.solid && two.solid) {
        /* The user must confirm each connection of a zone in KiCad (by_zones). */
        const bool zone = (bool)(left->kind == CP_SES_PLANE || right->kind == CP_SES_PLANE);
        return zone ? cp_ses_closer(&one, &two, 0.0)
                    : (bool)(spend(check, 4U * touch_steps(left, right))
                             && overlap_deep(&one, &two, depth));
    }
    if (one.radius + two.radius <= depth) {
        /* A position, or a very thin line. */
        return (bool)(is_deep(&one, two.points, depth) || is_deep(&two, one.points, depth));
    }
    return (bool)(cp_ses_closer(&one, &two, -depth) && is_seen(check, left, right, depth)
                  && is_seen(check, right, left, depth));
}

/* Look at two pieces of copper that can touch. */
static bool compare_items(const Check *check, uint32_t left_index, // NOLINT(bugprone-easily-swappable-parameters)
                          uint32_t right_index)
{
    CpSesItem *left = &check->work->items[left_index];
    CpSesItem *right = &check->work->items[right_index];
    if (left->net == right->net && left->net != CP_BOARD_NONE) {
        uint32_t left_root = root_of(check->work->items, left_index);
        uint32_t right_root = root_of(check->work->items, right_index);
        /* As in KiCad, copper that touches is connected. */
        if (left_root != right_root && spend(check, touch_steps(left, right))
            && are_joined(check, left, right)) {
            check->work->items[right_root].parent = left_root;
        }
        return true;
    }
    if (!looks_for_short(check, left, right) || check->zones
        || !spend(check, touch_steps(left, right))
        || !is_short(left, right, check->trial ? CP_DSN_OUTLINE_ERROR_NM : CP_DSN_TOLERANCE_NM)) {
        return true;
    }
    const CpSesItem *item = left->kind == CP_SES_ADDED ? left : right;
    if (check->trial) {
        /* The other pieces need work too, so do not stop. */
        check->session->net = item->net == CP_BOARD_NONE ? left->net : item->net;
        return true;
    }
    bool locked = (bool)(left->kind == CP_SES_LOCKED || right->kind == CP_SES_LOCKED);
    return locked
        ? refuse_at(check, item->line, item->net, "session_locked",
            "The router session puts copper on a locked track or via of a different net.")
        : refuse_at(check, item->line, item->net, "session_short",
            "The router session connects two different nets.");
}

/* Compare one piece with the pieces after it that have an overlapping box. */
static bool compare_from(const Check *check, uint32_t start)
{
    const CpSesItem *items = check->work->items;
    const uint32_t *order = check->work->order;
    const CpSesItem *left = &items[order[start]];
    for (uint32_t k = start + 1U; k < check->count
         && items[order[k]].box.min.x <= left->box.max.x; ++k) {
        if (!spend(check, (uint64_t)STEPS_PER_PAIR)
            || (can_touch(check, left, &items[order[k]])
                && !compare_items(check, order[start], order[k]))) {
            return false;
        }
    }
    return true;
}

/* Compare all pieces with overlapping boxes, from left to right. */
static bool compare_all(const Check *check)
{
    sort_items(check->work->items, check->work->order, check->count);
    for (uint32_t i = 0U; i < check->count; ++i) {
        if (!compare_from(check, i)) {
            return false;
        }
    }
    return true;
}

/* Count the groups of connected copper of each net, as KiCad does: a track that
 * touches no pad is a group too. A zone is not. One group is complete. */
static uint32_t count_open(const Check *check)
{
    const CpDsnJob *job = check->job;
    CpSesItem *items = check->work->items;
    uint32_t *open = check->work->open;
    uint32_t total = 0U;
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        open[i] = 0U;
    }
    for (uint32_t i = 0U; i < check->count; ++i) {
        items[i].seen = false;
    }
    for (uint32_t i = 0U; i < check->count; ++i) {
        uint32_t net = items[i].net;
        if (items[i].kind == CP_SES_PLANE || net == CP_BOARD_NONE
            || !job->classes[job->nets[net].net_class].routed) {
            continue;
        }
        uint32_t root = root_of(items, i);
        open[net] += items[root].seen ? 0U : 1U;
        items[root].seen = true;
    }
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        open[i] -= open[i] > 0U ? 1U : 0U;
        total += open[i];
    }
    return total;
}

/* Count the nets with two or more pads, for the router and not for it. */
static void count_nets(const Check *check)
{
    const CpDsnJob *job = check->job;
    uint32_t *pads = check->work->open;
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        pads[i] = 0U;
    }
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        if (job->pads[i].net != CP_BOARD_NONE) {
            pads[job->pads[i].net]++;
        }
    }
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        bool routed = job->classes[job->nets[i].net_class].routed;
        check->result->nets += routed && pads[i] >= 2U ? 1U : 0U;
        check->result->skipped_nets += !routed && pads[i] >= 2U ? 1U : 0U;
    }
}

/* Join all copper that touches, and count the missing connections. */
static bool connect(Check *check, uint32_t *missing)
{
    check->zones = false;
    if (!compare_all(check)) {
        return false;
    }
    uint32_t without_zones = count_open(check);
    check->zones = true;
    if (!compare_all(check)) {
        return false;
    }
    *missing = count_open(check);
    check->result->by_zones = without_zones - *missing;
    return true;
}

static bool too_large(const Check *check)
{
    cp_error_set(check->error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
        "The board has more copper than the documented limit.",
        "Route this board without the external router.");
    return false;
}

static bool session_too_large(const Check *check)
{
    /* No item of the session caused this. */
    check->session->line = 0U;
    check->session->net = CP_BOARD_NONE;
    return refuse(check, "session_limit",
        "The board and the router session have more copper than the documented limit.");
}

static bool fits(const Check *check)
{
    const CpDsnJob *job = check->job;
    uint64_t needed = (uint64_t)job->copper_count + job->plane_count
        + job->wire_count + job->via_count;
    if (check->session != NULL) {
        needed += (uint64_t)check->session->wire_count + check->session->via_count;
        needed += has_rings(job) ? job->keepout_count : 0U;
    }
    return (bool)(needed <= check->work->item_capacity
                  && job->net_count <= check->work->open_capacity);
}

static bool start(Check *check)
{
    CpSesResult empty = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, false, false,
                         check->job->custom_rules, false};
    *check->result = empty;
    if (fits(check)) {
        count_nets(check);
        return true;
    }
    return check->session != NULL ? session_too_large(check) : too_large(check);
}

/* Freerouting ends a track in the position of a pad. The end of the track must be
 * on the board there. count_nets put the number of pads of each net in open. */
static bool pads_in_board(const Check *check)
{
    const CpDsnJob *job = check->job;
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        const CpDsnPad *pad = &job->pads[i];
        const CpDsnClass *rule = pad->net == CP_BOARD_NONE
            ? NULL : &job->classes[job->nets[pad->net].net_class];
        if (rule == NULL || !rule->routed || check->work->open[pad->net] < 2U) {
            continue;
        }
        CpSesShape end = {&pad->position, 1U, (double)rule->width / 2.0, false, false};
        if (!cp_ses_on_board(check->job, &end)) {
            cp_error_set(check->error, CP_STATUS_INPUT, "invalid_input", "invalid_route_pad",
                "A track to the position of a pad leaves the board or enters a hole.",
                "Use a position in the pad that is farther from the edge, or exclude the net.");
            return false;
        }
    }
    return true;
}

static uint64_t steps_of(const CpSesWork *work)
{
    return work->steps > 0U && work->steps < STEPS ? work->steps : STEPS;
}

bool cp_ses_count(const CpDsnJob *job, const CpSesWork *work,
                  CpSesResult *result, CpError *error)
{
    uint64_t steps = steps_of(work);
    Check check = {job, NULL, work, result, error, 0U, false, &steps, 0U, false, NULL};
    if (!start(&check) || !pads_in_board(&check)) {
        return false;
    }
    add_board(&check);
    const bool connected = connect(&check, &result->connections);
    if (steps == 0U) {
        return too_large(&check);
    }
    if (!connected) {
        return false;
    }
    result->unrouted = result->connections;
    return true;
}

/* Has the session a track or via that was not on the board at its place? */
static bool has_fresh(const CpRouterSession *session)
{
    bool found = false;
    for (uint32_t i = 0U; i < session->wire_count; ++i) {
        found = (bool)(found || (session->wires[i].added && !session->wires[i].kept));
    }
    for (uint32_t i = 0U; i < session->via_count; ++i) {
        found = (bool)(found || (session->vias[i].added && !session->vias[i].kept));
    }
    return found;
}

/* Look at the distances that the router cannot know, after the pieces are complete. */
static bool check_space(Check *check)
{
    if (has_rings(check->job)) {
        add_areas(check);
        sort_items(check->work->items, check->work->order, check->count);
    }
    const CpSesSpace space = {check->job, check->work->items, check->work->order, check->count,
                              check->steps, check->trial};
    CpSesResult *result = check->result;
    result->near_vias = cp_ses_near_vias(check->job, check->session, check->steps);
    const CpSesRings rings = cp_ses_rings(&space);
    result->near_rings = rings.near;
    result->old_rings = rings.old;
    result->distances_open = has_fresh(check->session);
    result->refill_zones = rings.refill;
    if (check->trial) {
        check->session->net = rings.shorted ? rings.net : check->session->net;
        return true;
    }
    return rings.shorted
        ? refuse_at(check, rings.line, rings.net, "session_short",
            "The router session connects a pad on a layer where KiCad removed its unused "
            "copper. KiCad brings this copper back, and it is on copper of a different net.")
        : true;
}

static bool check_session(const CpDsnJob *job, CpRouterSession *session, const CpSesWork *work,
                          const CpSesPermit *permit, CpSesResult *result, CpError *error, bool trial)
{
    uint64_t steps = steps_of(work);
    Check check = {job, session, work, result, error, 0U, false, &steps, 0U, trial, permit};
    session->line = 0U;
    session->net = CP_BOARD_NONE;
    if (!start(&check) || !cp_ses_count(job, work, result, error)) {
        return false;
    }
    sort_tracks(&check);
    bool good = (bool)(check_locked(&check) && mark_added(&check) && check_added(&check));
    if (good) {
        add_board(&check);
        add_session(&check);
        good = (bool)(connect(&check, &result->unrouted) && check_space(&check));
    }
    /* Without work that is left, no answer of these functions has a meaning. */
    return steps == 0U ? session_too_large(&check) : good;
}

bool cp_ses_check(const CpDsnJob *job, CpRouterSession *session, const CpSesWork *work,
                  CpSesResult *result, CpError *error)
{
    result->checked = check_session(job, session, work, NULL, result, error, false);
    return result->checked;
}

bool cp_ses_check_permitted(const CpDsnJob *job, CpRouterSession *session, const CpSesWork *work,
                            const CpSesPermit *permit, CpSesResult *result, CpError *error)
{
    result->checked = check_session(job, session, work, permit, result, error, false);
    return result->checked;
}

/* The copper of the pads is first in the list of the pieces (add_pads). */
void cp_ses_parts(const CpDsnJob *job, const CpSesWork *work, uint32_t *parts)
{
    uint32_t piece = 0U;
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        parts[i] = root_of(work->items, piece);
        piece += job->pads[i].copper_count;
    }
}

bool cp_ses_complete(const CpSesResult *result)
{
    return (bool)(result->checked && result->nets > 0U && result->unrouted == 0U
                  && result->outside == 0U && result->near_vias == 0U
                  && result->near_rings == 0U);
}

/* Fill the session with the tracks and vias of the board. */
static void copy_board(const CpDsnJob *job, CpRouterSession *session)
{
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        const CpSesWire copy = {{wire->ends[0], wire->ends[1]}, wire->net, wire->width, 0U,
                                wire->layer, wire->locked, false, false};
        session->wires[i] = copy;
    }
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        const CpSesVia copy = {via->position, via->net, via->type, 0U, via->locked, false, false};
        session->vias[i] = copy;
    }
    session->wire_count = job->wire_count;
    session->via_count = job->via_count;
}

bool cp_ses_trial(const CpDsnJob *job, CpRouterSession *session, const CpSesWork *work,
                  CpError *error)
{
    CpSesResult result;
    CpError problem;
    cp_error_clear(&problem);
    bool good = (bool)(job->wire_count <= session->wire_capacity
                       && job->via_count <= session->via_capacity);
    if (good) {
        copy_board(job, session);
        /* Only the limit and a short circuit are of interest. */
        const bool checked = check_session(job, session, work, NULL, &result, &problem, true);
        good = (bool)(checked || (!cp_text_is(problem.reason, "session_limit")
                                  && !cp_text_is(problem.reason, "limit_exceeded")));
        /* A different reason is not a short circuit. */
        session->net = checked ? session->net : CP_BOARD_NONE;
    }
    session->wire_count = 0U;
    session->via_count = 0U;
    session->line = 0U;
    if (!good) {
        session->net = CP_BOARD_NONE;
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "Copperline cannot check a route of this board: it has too many tracks, vias or "
            "areas. The router did not start.",
            "Route this board without the external router.");
    } else if (session->net != CP_BOARD_NONE) {
        good = false;
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "board_short",
            "The board has a short circuit: a track or via of this net touches copper of a "
            "different net. The router did not start.",
            "Correct the board in KiCad (shorting_items in the design rule check), then route.");
    } else {
        /* The router can start. */
    }
    return good;
}
