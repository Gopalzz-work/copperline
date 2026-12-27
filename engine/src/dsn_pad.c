#include "dsn_build.h"
#include "ses_geom.h"

#include <math.h>

/* The pads, tracks and vias of a board for the router. */

enum {
    /* The places in a pad where the router can end a track, in each direction. */
    PLACES = 17,
    /* The number 1 in the file, read as a length. */
    NUMBER_ONE = 1000000,
    /* KiCad does not see the contact of an arc larger than half of a circle, when the distance
     * between its ends is less than half of the width of the other track. */
    SMALL_OPENING_NM = 1000000
};

/* The layers where a pad or via has copper, or gets it with a connection. */
typedef struct {
    CpBoardLayerSet present;
    CpBoardLayerSet with_connection;
} Layers;

/* The file says where a zone connects to a pad. This changes when KiCad fills the zones, so
 * the copper there comes back like all other unused copper. unused is the rule of the pad,
 * and ends has the layers that it keeps. */
static bool can_go(CpBoardUnused unused, uint64_t ends, uint64_t bit)
{
    return (bool)(unused == CP_BOARD_UNUSED_REMOVE_ALL
                  || (unused == CP_BOARD_UNUSED_KEEP_ENDS && (ends & bit) == 0U));
}

static Layers find_layers(const CpDsnBuild *build, CpBoardRef ref, CpBoardUnused unused,
                          uint64_t ends)
{
    Layers result = {{{0U, 0U}}, {{0U, 0U}}};
    for (uint32_t i = 0U; i < build->index->copper_count; ++i) {
        CpBoardCopperState state = cp_board_copper_state(build->index, ref, (CpBoardLayer)i);
        uint64_t bit = (uint64_t)1U << i;
        result.present.bits[0] |= state != CP_BOARD_COPPER_NONE ? bit : 0U;
        result.with_connection.bits[0] |= state == CP_BOARD_COPPER_IF_CONNECTED
            || (state == CP_BOARD_COPPER_PRESENT && can_go(unused, ends, bit)) ? bit : 0U;
    }
    return result;
}

/* The hole of a pad or via. An oval hole is a line. */
typedef struct {
    CpBoardPoint center;
    CpBoardPoint size;
    double angle;
} Hole;

/* KiCad compares the two sizes. An oval drill with equal sizes is a round hole. */
static bool is_slot(const CpBoardPad *pad)
{
    return (bool)(pad->drill_oval && pad->drill.x != pad->drill.y);
}

static Hole pad_hole(const CpBoardPad *pad)
{
    Hole hole = {pad->position, pad->drill, pad->angle};
    if (!pad->drill_oval) {
        hole.size.y = hole.size.x;
    }
    return hole;
}

static int32_t short_side(CpBoardPoint size)
{
    return size.x < size.y ? size.x : size.y;
}

/* Make the path of a hole: a point, or a line for an oval hole. */
static void hole_path(CpDsnBuild *build, const Hole *hole)
{
    int32_t small = short_side(hole->size);
    CpBoardPoint half = {(int32_t)(((int64_t)hole->size.x - small) / 2),
                         (int32_t)(((int64_t)hole->size.y - small) / 2)};
    CpBoardPoint turned = cp_board_rotate(half, hole->angle);
    CpBoardPoint from = {cp_dsn_whole((double)hole->center.x - (double)turned.x),
                         cp_dsn_whole((double)hole->center.y - (double)turned.y)};
    CpBoardPoint to = {cp_dsn_whole((double)hole->center.x + (double)turned.x),
                       cp_dsn_whole((double)hole->center.y + (double)turned.y)};
    cp_dsn_path_start(build, from);
    cp_dsn_path_line(build, to);
}

/* The layers of a hole without copper are an area for the router. */
static void add_bare_hole(CpDsnBuild *build, const Hole *hole, CpBoardLayerSet bare,
                          int32_t clearance)
{
    int32_t small = short_side(hole->size);
    if (small <= 0 || bare.bits[0] == 0U) {
        return;
    }
    build->target = CP_DSN_TARGET_KEEPOUT;
    build->layers = bare;
    build->area_clearance = clearance;
    hole_path(build, hole);
    cp_dsn_path_lines(build, small);
}

/* New vias must have a distance between their hole and this one, also in the same net.
 * The router knows only copper, so the hole is an area without vias. The router keeps
 * the clearance of a net to the area. KiCad does not look at slots. */
void cp_dsn_via_area(CpDsnBuild *build, CpBoardPoint center, int32_t drill)
{
    const double rest = (double)build->minimums.hole_to_hole - (double)build->via_space
        + 2.0 * (double)CP_DSN_TOLERANCE_NM;
    const int32_t width = cp_dsn_whole((double)drill + 2.0 * rest);
    cp_dsn_path_start(build, center);
    const CpDsnShape disc = {build->path.first, 1U,
                             width > (int32_t)CP_DSN_MIN_WIDTH_NM
                                 ? width : (int32_t)CP_DSN_MIN_WIDTH_NM, false};
    const CpDsnKeepout area = {cp_dsn_all_layers(build), disc, false, true, 0, drill, false,
                               CP_BOARD_NONE, {{0U, 0U}}};
    cp_dsn_put(build, CP_DSN_LIST_KEEPOUTS, &area);
}

/* ---- Pads -------------------------------------------------------------- */

static uint32_t net_slot(const CpDsnBuild *build, uint32_t net)
{
    return net < build->index->net_count ? net : build->index->net_count;
}

/* The values of a pad in the board file. */
typedef struct {
    int32_t clearance;
    bool no_zone;
    CpDsnShape hole;
    CpBoardLayerSet span;
    bool via;
    CpDsnShape drill;
    bool plated;
    /* The first area of the pad. */
    uint32_t first_area;
} PadText;

/* The value 0 is no connection. KiCad reads a whole number. */
static bool zone_mode(const CpDsnBuild *build, const CpDsnField *field, bool *no_zone)
{
    int32_t value = -1;
    if (!cp_dsn_field_length(build, field, &value) || value < 0) {
        return false;
    }
    *no_zone = (bool)(value < NUMBER_ONE);
    return true;
}

/* A pad can have a clearance of its own, and a rule for the zones. If not, it has
 * the values of its footprint. */
static PadText read_pad_text(CpDsnBuild *build, const CpBoardPad *pad)
{
    CpDsnField fields[3] = {{"clearance", {0U, 0U}}, {"zone_connect", {0U, 0U}},
                            {"solder_mask_margin", {0U, 0U}}};
    PadText text = {0, build->part_no_zone, {0U, 0U, 0, false},
                    cp_dsn_copper_layers(build, pad->layers), false, {0U, 0U, 0, false},
                    (bool)(pad->type == CP_BOARD_PAD_THRU_HOLE), 0U};
    cp_dsn_fields(build, &pad->source, fields, 3U);
    cp_dsn_mask_margin(build, &fields[2]);
    if (!cp_dsn_field_length(build, &fields[0], &text.clearance)) {
        text.clearance = build->part_clearance;
    }
    (void)zone_mode(build, &fields[1], &text.no_zone);
    return text;
}

static double length_of(double x, double y)
{
    return sqrt(x * x + y * y);
}

static double smaller(double left, double right)
{
    return left < right ? left : right;
}

/* The copper around the hole of a pad, at its narrow place. The value is negative
 * when a part of the hole is outside the copper. It is never too large. */
static double ring_of(const CpBoardPad *pad, const CpBoardCopper *copper)
{
    const CpBoardPoint hole = pad_hole(pad).size;
    const bool custom = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM);
    const CpBoardOutline outline = custom ? copper->anchor : copper->outline;
    CpBoardPoint size = copper->size;
    if (outline == CP_BOARD_OUTLINE_CIRCLE) {
        /* A circle has one size. The file can have a second one. */
        size.y = size.x;
    }
    double slope_x = fabs((double)copper->delta.x);
    double slope_y = fabs((double)copper->delta.y);
    double slope = slope_x > slope_y ? slope_x : slope_y;
    double wide = ((double)size.x - slope - (double)hole.x) / 2.0;
    double high = ((double)size.y - slope - (double)hole.y) / 2.0;
    double ring = smaller(wide, high);
    if (copper->chamfer != 0U) {
        /* The line of the cut corner has an angle of 45 degrees. */
        double cut = (double)short_side(size) * copper->chamfer_ratio;
        double sides = ((double)size.x + (double)size.y) / 2.0 - cut;
        double length = fabs((double)hole.x - (double)hole.y) / 2.0;
        ring = smaller(ring, (sides - length) / sqrt(2.0) - (double)short_side(hole) / 2.0);
    }
    return ring - length_of((double)copper->center.x - (double)pad->position.x,
                            (double)copper->center.y - (double)pad->position.y);
}

/* The clearance that KiCad needs around the copper of a pad. A value of the pad
 * that is smaller than the one of its net class is not used. around_hole is the
 * clearance of the hole. The copper ring can be so narrow, or the hole so far from
 * the middle, that the clearance of the copper is not sufficient for the hole. */
static int32_t pad_clearance(const CpDsnBuild *build, const CpBoardPad *pad,
                             CpBoardLayerSet present, int32_t own, int32_t around_hole) // NOLINT(bugprone-easily-swappable-parameters)
{
    int32_t needed = cp_dsn_net_clearance(build, pad->net);
    needed = own > needed ? own : needed;
    for (uint32_t i = 0U; pad->drill.x > 0 && i < pad->copper_count; ++i) {
        const CpBoardCopper *copper = &build->index->copper[pad->first_copper + i];
        double rest = (double)around_hole - ring_of(pad, copper);
        if (cp_board_layer_overlap(copper->layers, present) && rest > (double)needed) {
            needed = cp_dsn_whole(rest);
        }
    }
    return needed;
}

static const CpDsnCopper *pad_copper(const CpDsnBuild *build, uint32_t first)
{
    const CpDsnCopper *copper = build->lists[CP_DSN_LIST_COPPER].bytes;
    return &copper[first];
}

/* A place for the end of a track. */
typedef struct {
    uint32_t first_copper;
    uint32_t copper_count;
    int32_t width;
    /* The number of points to look at for one place. */
    uint64_t steps;
} Landing;

static bool lands(CpDsnBuild *build, const Landing *landing, CpBoardPoint point)
{
    CpDsnJob board = {0};
    const CpDsnList *contours = &build->lists[CP_DSN_LIST_CONTOURS];
    if (!cp_dsn_spend(build, landing->steps)
        || !cp_dsn_pad_holds(pad_copper(build, landing->first_copper), landing->copper_count,
                             cp_dsn_points(build), point)) {
        return false;
    }
    if (landing->width == 0) {
        return true;
    }
    CpSesShape end = {&point, 1U, (double)landing->width / 2.0, false, false};
    board.contours = contours->bytes;
    board.contour_count = contours->count;
    board.points = cp_dsn_points(build);
    return cp_ses_on_board(&board, &end);
}

/* Find the place nearest to the middle of the pad. */
static bool find_landing(CpDsnBuild *build, const Landing *landing,
                         const CpBoardPad *pad, CpBoardPoint *position)
{
    const CpBoardPoint middle = pad->drill.x > 0
        ? pad->position : build->index->copper[pad->first_copper].center;
    double best = -1.0;
    if (lands(build, landing, middle)) {
        *position = middle;
        return true;
    }
    double wide = (double)pad->box.max.x - (double)pad->box.min.x;
    double high = (double)pad->box.max.y - (double)pad->box.min.y;
    for (uint32_t i = 0U; i < (uint32_t)PLACES * (uint32_t)PLACES; ++i) {
        uint32_t row = i / (uint32_t)PLACES;
        double part_x = ((double)(i % (uint32_t)PLACES) + 0.5) / (double)PLACES;
        double part_y = ((double)row + 0.5) / (double)PLACES;
        CpBoardPoint point = {cp_dsn_whole((double)pad->box.min.x + wide * part_x),
                              cp_dsn_whole((double)pad->box.min.y + high * part_y)};
        double x = (double)point.x - (double)middle.x;
        double y = (double)point.y - (double)middle.y;
        double distance = x * x + y * y;
        if ((best < 0.0 || distance < best) && lands(build, landing, point)) {
            best = distance;
            *position = point;
        }
    }
    return (bool)(best >= 0.0);
}

static int32_t longer_side(const CpBoardBox *box)
{
    const double wide = (double)box->max.x - (double)box->min.x;
    const double high = (double)box->max.y - (double)box->min.y;
    return cp_dsn_whole(wide > high ? wide : high);
}

/* A pad without a place for a track is an area for the router. */
static void close_pad(CpDsnBuild *build, const CpBoardPad *pad, uint32_t first, int32_t clearance)
{
    CpDsnList *copper = &build->lists[CP_DSN_LIST_COPPER];
    if (build->has_curve) {
        cp_dsn_contact_margin(build, longer_side(&pad->box));
    }
    build->target = CP_DSN_TARGET_KEEPOUT;
    for (uint32_t i = first; i < copper->count; ++i) {
        const CpDsnCopper *part = pad_copper(build, i);
        CpDsnKeepout area = {part->layers, part->shape, true, true, clearance, 0, false,
                             build->area_net, build->area_span};
        cp_dsn_put(build, CP_DSN_LIST_KEEPOUTS, &area);
    }
    copper->count = first;
}

static void close_net(CpDsnBuild *build, uint32_t net)
{
    if (net != CP_BOARD_NONE && build->uses[net] == CP_DSN_NET_ROUTED) {
        build->uses[net] = CP_DSN_NET_PAD;
    }
}

static uint64_t landing_steps(const CpDsnBuild *build, uint32_t first)
{
    const CpDsnList *contours = &build->lists[CP_DSN_LIST_CONTOURS];
    const CpDsnContour *lines = contours->bytes;
    uint64_t steps = 1U;
    if (cp_dsn_points(build) == NULL) {
        return steps;
    }
    for (uint32_t i = 0U; i < contours->count; ++i) {
        steps += lines[i].point_count;
    }
    for (uint32_t i = first; i < build->lists[CP_DSN_LIST_COPPER].count; ++i) {
        steps += pad_copper(build, i)->shape.point_count;
    }
    return steps;
}

/* Has the pad copper on more than one layer? Without plating, KiCad connects only its first
 * layer, and the router and the check use a pad as one piece of copper. */
static bool joins_layers(const CpDsnBuild *build, uint32_t first)
{
    uint64_t layers = 0U;
    for (uint32_t i = first; cp_dsn_points(build) != NULL
         && i < build->lists[CP_DSN_LIST_COPPER].count; ++i) {
        layers |= pad_copper(build, i)->layers.bits[0];
    }
    return (bool)((layers & (layers - 1U)) != 0U);
}

/* The areas of a pad with a record connect nothing: the record does it. first is the first area
 * of the pad. */
static void part_areas(CpDsnBuild *build, uint32_t first)
{
    CpDsnKeepout *areas = build->lists[CP_DSN_LIST_KEEPOUTS].bytes;
    for (uint32_t i = first; areas != NULL && i < build->lists[CP_DSN_LIST_KEEPOUTS].count; ++i) {
        areas[i].span.bits[0] = 0U;
    }
}

/* Add the pad record, after its copper. */
static void finish_pad(CpDsnBuild *build, const CpBoardPad *pad, uint32_t first,
                       const PadText *text)
{
    uint32_t count = build->lists[CP_DSN_LIST_COPPER].count - first;
    bool routed = (bool)(pad->net != CP_BOARD_NONE
                         && build->uses[pad->net] == CP_DSN_NET_ROUTED);
    CpDsnPad record = {pad->net, pad->position, first, count, text->clearance,
                       text->no_zone, text->hole, text->span,
                       (bool)(pad->unused == CP_BOARD_UNUSED_REMOVE_ALL
                              || pad->unused == CP_BOARD_UNUSED_KEEP_ENDS), text->via,
                       text->drill, text->plated,
                       (bool)(build->has_curve || text->drill.point_count > 0U)};
    Landing landing = {first, count, routed ? build->rules[pad->net].track_width : 0,
                       landing_steps(build, first)};
    if (text->clearance == cp_dsn_net_clearance(build, pad->net)) {
        record.clearance = 0;
    }
    if (count == 0U || (!text->plated && joins_layers(build, first))) {
        close_net(build, pad->net);
    }
    if (count == 0U) {
        return;
    }
    if (cp_dsn_points(build) == NULL) {
        /* It is not known yet if the copper becomes a pad or an area. */
        build->lists[CP_DSN_LIST_KEEPOUTS].count += count;
        cp_dsn_put(build, CP_DSN_LIST_PADS, &record);
        cp_dsn_put(build, CP_DSN_LIST_BOXES, &pad->box);
        return;
    }
    bool found = find_landing(build, &landing, pad, &record.position);
    if (!found) {
        close_net(build, pad->net);
        landing.width = 0;
        found = (bool)(routed && find_landing(build, &landing, pad, &record.position));
    }
    if (found) {
        cp_dsn_put(build, CP_DSN_LIST_PADS, &record);
        cp_dsn_put(build, CP_DSN_LIST_BOXES, &pad->box);
        part_areas(build, text->first_area);
    } else {
        close_pad(build, pad, first, text->clearance);
    }
}

/* The clearance of a hole in a layer without copper of the pad or via. */
static int32_t hole_clearance(const CpDsnBuild *build, uint32_t net, int32_t own) // NOLINT(bugprone-easily-swappable-parameters)
{
    int32_t needed = cp_dsn_net_clearance(build, net);
    needed = own > needed ? own : needed;
    return build->minimums.hole_clearance > needed ? build->minimums.hole_clearance : needed;
}

/* Add the copper of a pad on its layers. */
static void add_copper(CpDsnBuild *build, const CpBoardPad *pad, const Layers *layers)
{
    const CpBoardLayerSet *with_connection = &layers->with_connection;
    build->target = CP_DSN_TARGET_PAD;
    for (uint32_t i = 0U; i < 2U * pad->copper_count; ++i) {
        const CpBoardCopper *copper = &build->index->copper[pad->first_copper + i / 2U];
        build->hole_only = (bool)(i % 2U == 1U);
        build->layers = copper->layers;
        build->layers.bits[0] &= layers->present.bits[0];
        build->layers.bits[0] &= build->hole_only ? with_connection->bits[0]
                                                  : ~with_connection->bits[0];
        build->layers.bits[1] = 0U;
        if (build->layers.bits[0] != 0U) {
            cp_dsn_outline(build, copper, pad->angle);
        }
    }
    build->hole_only = false;
}

/* A disc around the hole of the back drill and all copper of the pad. */
static CpDsnShape drilled_area(CpDsnBuild *build, const CpBoardPad *pad)
{
    double radius = (double)pad->drills.size / 2.0;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpBoardBox *box = &build->index->copper[pad->first_copper + i].box;
        const double left = (double)pad->position.x - (double)box->min.x;
        const double right = (double)box->max.x - (double)pad->position.x;
        const double up = (double)pad->position.y - (double)box->min.y;
        const double down = (double)box->max.y - (double)pad->position.y;
        const double reach = length_of(left > right ? left : right, up > down ? up : down);
        radius = reach > radius ? reach : radius;
    }
    cp_dsn_path_start(build, pad->position);
    const int32_t width = cp_dsn_whole(2.0 * radius);
    const CpDsnShape disc = {build->path.first, build->path.count,
                             width > (int32_t)CP_DSN_MIN_WIDTH_NM
                                 ? width : (int32_t)CP_DSN_MIN_WIDTH_NM, false};
    return disc;
}

/* Add a pad, or a via as a pad. bare has the layers with a hole but no copper. */
static bool add_body(CpDsnBuild *build, const CpBoardPad *pad, const Layers *layers,
                     CpBoardLayerSet bare, PadText *text)
{
    uint32_t first = build->lists[CP_DSN_LIST_COPPER].count;
    Hole hole = pad_hole(pad);
    CpDsnShape core = {0U, 0U, 0, false};
    if (pad->drills.machined) {
        return cp_dsn_refuse(build, "unsupported_board_copper",
            "A pad or via has a counterbore or a countersink.");
    }
    text->first_area = build->lists[CP_DSN_LIST_KEEPOUTS].count;
    build->has_curve = false;
    build->area_net = pad->net;
    build->area_span = text->span;
    if (layers->with_connection.bits[0] != 0U || short_side(hole.size) > 0) {
        hole_path(build, &hole);
        core.first_point = build->path.first;
        core.point_count = build->path.count;
        core.width = short_side(hole.size) > (int32_t)CP_DSN_MIN_WIDTH_NM
            ? short_side(hole.size) : (int32_t)CP_DSN_MIN_WIDTH_NM;
    }
    if (pad->drills.size > 0) {
        text->drill = drilled_area(build, pad);
    }
    if (pad->drills.size > short_side(hole.size) && hole.size.x > 0) {
        hole.size.x = pad->drills.size;
        hole.size.y = pad->drills.size;
    }
    int32_t needed = hole_clearance(build, pad->net, text->clearance);
    if (is_slot(pad) && pad->type == CP_BOARD_PAD_NP_THRU_HOLE
        && build->minimums.edge_clearance > needed) {
        /* A slot without plating is an edge of the board. */
        needed = build->minimums.edge_clearance;
    }
    add_bare_hole(build, &hole, bare, needed);
    if (hole.size.x > 0 && !is_slot(pad)) {
        cp_dsn_via_area(build, pad->position, hole.size.x);
    }
    if (layers->present.bits[0] == 0U) {
        if (text->span.bits[0] != 0U) {
            /* KiCad needs a connection to this pad, but there is no copper for it. */
            close_net(build, pad->net);
        }
        return true;
    }
    add_copper(build, pad, layers);
    text->clearance = pad_clearance(build, pad, layers->present, text->clearance, needed);
    text->hole = core;
    finish_pad(build, pad, first, text);
    return build->steps > 0U || cp_dsn_too_complex(build);
}

static bool add_pad(CpDsnBuild *build, uint32_t index)
{
    const CpBoardPad *pad = &build->index->pads[index];
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, index};
    const uint64_t ends = (uint64_t)1U | (uint64_t)1U << (build->index->copper_count - 1U);
    const Layers layers = find_layers(build, ref, pad->type == CP_BOARD_PAD_THRU_HOLE
                                                      ? pad->unused : CP_BOARD_UNUSED_ALWAYS, ends);
    CpBoardLayerSet bare = cp_dsn_all_layers(build);
    PadText text = read_pad_text(build, pad);
    bare.bits[0] &= ~layers.present.bits[0];
    return add_body(build, pad, &layers, bare, &text);
}

static bool add_footprint(CpDsnBuild *build, const CpBoardFootprint *footprint)
{
    CpDsnComponent part = {build->lists[CP_DSN_LIST_PADS].count, 0U};
    /* A footprint can have a long text, so read it one time for all its pads. */
    CpDsnField fields[3] = {{"clearance", {0U, 0U}}, {"zone_connect", {0U, 0U}},
                            {"solder_mask_margin", {0U, 0U}}};
    cp_dsn_fields(build, &footprint->source, fields, 3U);
    cp_dsn_mask_margin(build, &fields[2]);
    build->part_clearance = 0;
    build->part_no_zone = false;
    (void)cp_dsn_field_length(build, &fields[0], &build->part_clearance);
    (void)zone_mode(build, &fields[1], &build->part_no_zone);
    for (uint32_t i = 0U; i < footprint->pad_count; ++i) {
        if (!add_pad(build, footprint->first_pad + i)) {
            return false;
        }
    }
    part.pad_count = build->lists[CP_DSN_LIST_PADS].count - part.first_pad;
    if (part.pad_count > 0U) {
        cp_dsn_put(build, CP_DSN_LIST_COMPONENTS, &part);
    }
    return true;
}

bool cp_dsn_pads(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    for (uint32_t i = 0U; i < index->counts.footprints; ++i) {
        if (!add_footprint(build, &index->footprints[i])) {
            return false;
        }
    }
    return true;
}

/* ---- Tracks and vias --------------------------------------------------- */

uint32_t cp_dsn_via_type(CpDsnBuild *build, CpDsnViaType type)
{
    if (!cp_dsn_spend(build, build->via_type_count)) {
        return 0U;
    }
    for (uint32_t i = 0U; i < build->via_type_count; ++i) {
        const CpDsnViaType *one = &build->via_types[i];
        if (one->size == type.size && one->layers.bits[0] == type.layers.bits[0]
            && one->drill == type.drill) {
            return i;
        }
    }
    build->via_types[build->via_type_count] = type;
    build->drills[build->via_type_count] = type.drill;
    return build->via_type_count++;
}

/* The result of the router has only the size, the drill and the layers of a via.
 * These say if KiCad calls the via through, blind or buried. */
static bool has_usual_type(const CpDsnBuild *build, const CpBoardVia *via)
{
    const CpBoardLayerSet copper = cp_dsn_all_layers(build);
    const uint64_t all = copper.bits[0];
    const uint64_t layers = via->layers.bits[0] & all;
    const uint64_t outer = (uint64_t)1U | (uint64_t)1U << (build->index->copper_count - 1U);
    CpBoardViaType type = (layers & outer) == 0U ? CP_BOARD_VIA_BURIED : CP_BOARD_VIA_BLIND;
    return (bool)(via->type == (layers == all ? CP_BOARD_VIA_THROUGH : type));
}

/* Has the via the same round copper on all its layers, and no other hole? */
static bool is_plain(const CpDsnBuild *build, const CpBoardVia *via, const Layers *layers)
{
    const CpBoardLayerSet all = cp_dsn_all_layers(build);
    const uint64_t span = via->layers.bits[0] & all.bits[0];
    bool plain = (bool)(via->unused == CP_BOARD_UNUSED_ALWAYS && layers->present.bits[0] == span
                        && layers->with_connection.bits[0] == 0U && via->drills.size <= via->drill);
    for (uint32_t i = 0U; i < via->copper_count; ++i) {
        const CpBoardCopper *copper = &build->index->copper[via->first_copper + i];
        plain = (bool)(plain && copper->size.x == via->size && copper->size.y == via->size);
    }
    return plain;
}

/* Does the board or the request keep this track or via in its place? */
static bool stays(CpDsnBuild *build, bool locked, CpBoardText uuid)
{
    return (bool)(locked || build->keep_tracks || cp_dsn_in_locked_group(build, uuid));
}

static bool via_stays(CpDsnBuild *build, const CpBoardVia *via)
{
    return (bool)(stays(build, via->locked, via->source.uuid) || !has_usual_type(build, via));
}

static bool is_routed(const CpDsnBuild *build, uint32_t net)
{
    return (bool)(build->uses[net] == CP_DSN_NET_ROUTED);
}

/* Freerouting ignores a track that has an end beyond the box of the outline. */
static bool is_far(const CpDsnBuild *build, CpBoardPoint point)
{
    const CpBoardBox *box = &build->outline;
    return (bool)(point.x < box->min.x || point.x > box->max.x || point.y < box->min.y
                  || point.y > box->max.y);
}

/* The angle between the lines from a point of an arc to its ends is 90 degrees for half of a
 * circle, and smaller for a larger arc. These are limits for its cosine: for an arc that is
 * half of a circle or almost, and for one that is certainly larger. */
static const double ALMOST_HALF = -0.2;
static const double MORE_THAN_HALF = 0.01;

/* The distance between the ends of an arc that is larger than this limit, or 0. */
static int32_t opening_of(const CpBoardSegment *arc, double limit)
{
    const double x = (double)arc->start.x - (double)arc->mid.x;
    const double y = (double)arc->start.y - (double)arc->mid.y;
    const double to_x = (double)arc->end.x - (double)arc->mid.x;
    const double to_y = (double)arc->end.y - (double)arc->mid.y;
    const bool large = (bool)(x * to_x + y * to_y
                              > limit * length_of(x, y) * length_of(to_x, to_y));
    return large ? cp_dsn_whole(length_of(x - to_x, y - to_y)) + 1 : 0;
}

/* KiCad does not see each contact of an arc that is larger than half of a circle, or of a small
 * arc that is almost so large. */
static bool is_doubtful(const CpBoardSegment *arc)
{
    const int32_t opening = opening_of(arc, ALMOST_HALF);
    return (bool)((opening > 0 && opening < (int32_t)SMALL_OPENING_NM)
                  || opening_of(arc, MORE_THAN_HALF) > 0);
}

void cp_dsn_far_tracks(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    if (cp_dsn_points(build) == NULL) {
        return;
    }
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        const CpBoardSegment *track = &index->tracks[i];
        bool far = (bool)(is_far(build, track->start) || is_far(build, track->end)
                          || (track->arc && is_far(build, track->mid)));
        if ((track->arc && is_doubtful(track))
            || (far && (track->arc || stays(build, track->locked, track->source.uuid)))) {
            close_net(build, track->net);
        }
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardVia *via = &index->vias[i];
        if (is_far(build, via->position) && via_stays(build, via)) {
            close_net(build, via->net);
        }
    }
}

/* Reserve space for a track or via that can become an area. The first pass does not know
 * the outline and the locked vias. A via can have one more area, for its hole. */
static void count_track(CpDsnBuild *build, CpDsnListKind kind)
{
    build->lists[kind].count += 1U;
    build->lists[CP_DSN_LIST_KEEPOUTS].count += kind == CP_DSN_LIST_VIAS ? 2U : 1U;
    build->lists[CP_DSN_LIST_POINTS].count += 2U;
}

/* Remember the object of the index for the next record of the job. */
static void put_source(const CpDsnBuild *build, CpDsnListKind kind, uint32_t *sources,
                       uint32_t index)
{
    const CpDsnList *list = &build->lists[kind];
    if (cp_dsn_points(build) != NULL && list->count < list->capacity) {
        sources[list->count] = index;
    }
}

/* A locked track beyond the outline is an area for the router, and an unlocked
 * one is not in the job. */
static void put_wire(CpDsnBuild *build, const CpDsnWire *wire)
{
    if (cp_dsn_points(build) == NULL) {
        count_track(build, CP_DSN_LIST_WIRES);
    } else if (!is_far(build, wire->ends[0]) && !is_far(build, wire->ends[1])) {
        cp_dsn_put(build, CP_DSN_LIST_WIRES, wire);
    } else if (wire->locked) {
        build->target = CP_DSN_TARGET_KEEPOUT;
        build->area_clearance = cp_dsn_net_clearance(build, wire->net);
        build->layers.bits[0] = (uint64_t)1U << wire->layer;
        build->area_net = wire->net;
        build->area_span = build->layers;
        cp_dsn_contact_margin(build, wire->opening);
        cp_dsn_path_start(build, wire->ends[0]);
        cp_dsn_path_line(build, wire->ends[1]);
        cp_dsn_path_lines(build, wire->width);
    } else {
        /* The router replaces this track. */
    }
}

static void add_arc(CpDsnBuild *build, const CpBoardPoint arc[3], CpDsnWire wire)
{
    cp_dsn_path_start(build, arc[0]);
    cp_dsn_path_arc(build, arc);
    const uint32_t first = build->path.first;
    const uint32_t count = build->path.count;
    /* The router has no arcs, so it must not move the parts of one. */
    wire.width = cp_dsn_whole((double)wire.width + 2.0 * (double)CP_DSN_ARC_ERROR_NM);
    wire.locked = true;
    wire.arc = true;
    for (uint32_t i = 0U; i + 1U < count; ++i) {
        const CpBoardPoint *points = cp_dsn_points(build);
        if (points != NULL) {
            wire.ends[0] = points[first + i];
            wire.ends[1] = points[first + i + 1U];
        }
        wire.follows = (bool)(i > 0U);
        put_wire(build, &wire);
    }
}

static void add_track(CpDsnBuild *build, uint32_t index)
{
    const CpBoardSegment *track = &build->index->tracks[index];
    const CpBoardPoint arc[3] = {track->start, track->mid, track->end};
    uint32_t net = net_slot(build, track->net);
    int32_t width = track->width < (int32_t)CP_DSN_MIN_WIDTH_NM
        ? (int32_t)CP_DSN_MIN_WIDTH_NM : track->width;
    CpDsnWire wire = {{track->start, track->end}, net, width, track->layer,
                      (bool)(stays(build, track->locked, track->source.uuid)
                             || !is_routed(build, net)), false,
                      track->arc ? opening_of(track, ALMOST_HALF) : 0, false};
    CpDsnField margin = {"solder_mask_margin", {0U, 0U}};
    build->kept_tracks[index] = (bool)(track->arc || wire.locked
                                       || track->layer >= build->index->copper_count);
    if (track->layer >= build->index->copper_count) {
        return;
    }
    cp_dsn_fields(build, &track->source, &margin, 1U);
    cp_dsn_mask_margin(build, &margin);
    if (track->arc) {
        add_arc(build, arc, wire);
    } else {
        put_source(build, CP_DSN_LIST_WIRES, build->wire_tracks, index);
        put_wire(build, &wire);
    }
}

/* The same for the copper of a via. */
static void put_via(CpDsnBuild *build, uint32_t index, CpDsnViaType type)
{
    const CpBoardVia *via = &build->index->vias[index];
    uint32_t net = net_slot(build, via->net);
    CpDsnVia record = {via->position, net, cp_dsn_via_type(build, type),
                       (bool)(via_stays(build, via) || !is_routed(build, net))};
    build->kept_vias[index] = record.locked;
    if (cp_dsn_points(build) == NULL) {
        count_track(build, CP_DSN_LIST_VIAS);
    } else if (!is_far(build, via->position)) {
        put_source(build, CP_DSN_LIST_VIAS, build->job_vias, index);
        cp_dsn_put(build, CP_DSN_LIST_VIAS, &record);
    } else if (record.locked) {
        build->target = CP_DSN_TARGET_KEEPOUT;
        build->area_clearance = cp_dsn_net_clearance(build, net);
        build->layers = type.layers;
        build->area_net = net;
        build->area_span = type.layers;
        cp_dsn_path_start(build, via->position);
        cp_dsn_path_lines(build, type.size);
    } else {
        /* The router replaces this via. */
    }
    if (cp_dsn_points(build) != NULL && record.locked && via->drill > 0) {
        cp_dsn_via_area(build, via->position, via->drill);
    }
}

static uint64_t via_ends(const CpBoardVia *via)
{
    return (uint64_t)1U << via->top | (uint64_t)1U << via->bottom;
}

static bool add_via(CpDsnBuild *build, uint32_t index)
{
    const CpBoardVia *via = &build->index->vias[index];
    const CpBoardRef ref = {CP_BOARD_KIND_VIA, index};
    const Layers layers = find_layers(build, ref, via->unused, via_ends(via));
    const CpDsnViaType type = {via->size, layers.present, via->drill};
    /* The others are pads. */
    build->kept_vias[index] = true;
    if (is_plain(build, via, &layers) && layers.present.bits[0] != 0U) {
        put_via(build, index, type);
    }
    return build->steps > 0U || cp_dsn_too_complex(build);
}

/* A via has the hole and the copper of a round pad. */
static bool add_via_pad(CpDsnBuild *build, uint32_t index)
{
    const CpBoardVia *via = &build->index->vias[index];
    const CpBoardRef ref = {CP_BOARD_KIND_VIA, index};
    const Layers layers = find_layers(build, ref, via->unused, via_ends(via));
    CpBoardPad pad = {0};
    PadText text = {0, false, {0U, 0U, 0, false}, cp_dsn_copper_layers(build, via->layers), true,
                     {0U, 0U, 0, false}, true, 0U};
    CpBoardLayerSet bare = cp_dsn_all_layers(build);
    if (is_plain(build, via, &layers) && !via->drills.machined) {
        return true;
    }
    pad.net = via->net;
    pad.position = via->position;
    pad.drill.x = via->drill;
    pad.drill.y = via->drill;
    pad.first_copper = via->first_copper;
    pad.copper_count = via->copper_count;
    pad.type = CP_BOARD_PAD_THRU_HOLE;
    pad.unused = via->unused;
    pad.drills = via->drills;
    pad.box = via->box;
    /* The hole of a blind via ends at its last layer. */
    bare.bits[0] &= ~layers.present.bits[0] & via->layers.bits[0];
    return add_body(build, &pad, &layers, bare, &text);
}

bool cp_dsn_via_pads(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    CpDsnComponent part = {build->lists[CP_DSN_LIST_PADS].count, 0U};
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (!add_via_pad(build, i)) {
            return false;
        }
    }
    part.pad_count = build->lists[CP_DSN_LIST_PADS].count - part.first_pad;
    if (part.pad_count > 0U) {
        cp_dsn_put(build, CP_DSN_LIST_COMPONENTS, &part);
    }
    return true;
}

bool cp_dsn_tracks(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        add_track(build, i);
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (!add_via(build, i)) {
            return false;
        }
    }
    return build->steps > 0U || cp_dsn_too_complex(build);
}
