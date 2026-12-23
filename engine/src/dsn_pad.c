#include "dsn_build.h"
#include "ses_geom.h"

/* The pads, tracks and vias of a board for the router. */

enum {
    /* The places in a pad where the router can end a track, in each direction. */
    PLACES = 17
};

/* The layers where a pad or via has copper, or gets it with a connection. */
static CpBoardLayerSet present_layers(const CpDsnBuild *build, CpBoardRef ref)
{
    CpBoardLayerSet result = {{0U, 0U}};
    for (uint32_t i = 0U; i < build->index->copper_count; ++i) {
        if (cp_board_copper_state(build->index, ref, (CpBoardLayer)i)
            != CP_BOARD_COPPER_NONE) {
            result.bits[0] |= (uint64_t)1U << i;
        }
    }
    return result;
}

/* The hole of a pad or via. An oval hole is a line. */
typedef struct {
    CpBoardPoint center;
    CpBoardPoint size;
    double angle;
} Hole;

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

/* Add a hole with a margin on all sides to the open target. */
static void add_hole(CpDsnBuild *build, const Hole *hole, int32_t margin)
{
    int32_t small = short_side(hole->size);
    CpBoardPoint half = {(hole->size.x - small) / 2, (hole->size.y - small) / 2};
    CpBoardPoint turned = cp_board_rotate(half, hole->angle);
    CpBoardPoint from = {cp_dsn_whole((double)hole->center.x - (double)turned.x),
                         cp_dsn_whole((double)hole->center.y - (double)turned.y)};
    CpBoardPoint to = {cp_dsn_whole((double)hole->center.x + (double)turned.x),
                       cp_dsn_whole((double)hole->center.y + (double)turned.y)};
    cp_dsn_path_start(build, from);
    cp_dsn_path_line(build, to);
    cp_dsn_path_lines(build, cp_dsn_whole((double)small + 2.0 * (double)margin));
}

/* The router keeps the clearance of a net class from an area. A hole can need
 * more. */
static int32_t hole_margin(const CpDsnBuild *build, bool slot)
{
    int32_t needed = build->minimums.hole_clearance;
    if (slot && build->minimums.edge_clearance > needed) {
        needed = build->minimums.edge_clearance;
    }
    return needed > build->least_clearance ? needed - build->least_clearance : 0;
}

/* A hole goes through all layers, also those without copper. */
static void add_bare_hole(CpDsnBuild *build, const Hole *hole, CpBoardLayerSet present,
                          bool slot)
{
    CpBoardLayerSet bare = cp_dsn_all_layers(build);
    bare.bits[0] &= ~present.bits[0];
    if (hole->size.x > 0 && hole->size.y > 0 && bare.bits[0] != 0U) {
        build->target = CP_DSN_TARGET_KEEPOUT;
        build->layers = bare;
        add_hole(build, hole, hole_margin(build, slot));
    }
}

/* ---- Pads -------------------------------------------------------------- */

static uint32_t net_slot(const CpDsnBuild *build, uint32_t net)
{
    return net < build->index->net_count ? net : build->index->net_count;
}

/* The copper ring of a pad can be so narrow that the clearance of the net is not
 * sufficient for the hole. Then add copper around the hole. */
static void add_ring(CpDsnBuild *build, const CpBoardPad *pad, CpBoardLayerSet present)
{
    const Hole hole = pad_hole(pad);
    int32_t clearance = pad->net == CP_BOARD_NONE
        ? build->default_rule.clearance : build->rules[pad->net].clearance;
    int32_t margin = build->minimums.hole_clearance - clearance;
    double ring = (double)INT32_MAX;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpBoardCopper *copper = &build->index->copper[pad->first_copper + i];
        double x = (double)copper->center.x - (double)pad->position.x;
        double y = (double)copper->center.y - (double)pad->position.y;
        double offset = (x < 0.0 ? -x : x) + (y < 0.0 ? -y : y);
        double own = ((double)short_side(copper->size)
                      - (double)(hole.size.x > hole.size.y ? hole.size.x : hole.size.y)) / 2.0
            - offset;
        ring = cp_board_layer_overlap(copper->layers, present) && own < ring ? own : ring;
    }
    if (hole.size.x > 0 && hole.size.y > 0 && margin > 0 && ring < (double)margin) {
        build->layers = present;
        add_hole(build, &hole, margin);
    }
}

static const CpDsnCopper *pad_copper(const CpDsnBuild *build, uint32_t first)
{
    const unsigned char *bytes = build->lists[CP_DSN_LIST_COPPER].bytes;
    return &((const CpDsnCopper *)(const void *)bytes)[first];
}

/* A place for the end of a track. */
typedef struct {
    uint32_t first_copper;
    uint32_t copper_count;
    int32_t width;
} Landing;

static bool lands(const CpDsnBuild *build, const Landing *landing, CpBoardPoint point)
{
    CpDsnJob board = {0};
    const CpDsnList *contours = &build->lists[CP_DSN_LIST_CONTOURS];
    if (!cp_dsn_pad_holds(pad_copper(build, landing->first_copper), landing->copper_count,
                          cp_dsn_points(build), point)) {
        return false;
    }
    if (landing->width == 0) {
        return true;
    }
    CpSesShape end = {&point, 1U, (double)landing->width / 2.0, false, false};
    board.contours = (const CpDsnContour *)(const void *)contours->bytes;
    board.contour_count = contours->count;
    board.points = cp_dsn_points(build);
    return cp_ses_on_board(&board, &end);
}

/* Find the place nearest to the middle of the pad. */
static bool find_landing(const CpDsnBuild *build, const Landing *landing,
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
        double part_x = ((double)(i % (uint32_t)PLACES) + 0.5) / (double)PLACES;
        double part_y = ((double)(i / (uint32_t)PLACES) + 0.5) / (double)PLACES;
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

/* A pad without a place for a track is an area for the router. */
static void close_pad(CpDsnBuild *build, uint32_t first)
{
    CpDsnList *copper = &build->lists[CP_DSN_LIST_COPPER];
    build->target = CP_DSN_TARGET_KEEPOUT;
    for (uint32_t i = first; i < copper->count; ++i) {
        const CpDsnCopper *part = pad_copper(build, i);
        CpDsnKeepout area = {part->layers, part->shape, true, true};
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

/* Add the pad record, after its copper. */
static void finish_pad(CpDsnBuild *build, const CpBoardPad *pad, uint32_t first)
{
    uint32_t count = build->lists[CP_DSN_LIST_COPPER].count - first;
    bool routed = (bool)(pad->net != CP_BOARD_NONE
                         && build->uses[pad->net] == CP_DSN_NET_ROUTED);
    CpDsnPad record = {pad->net, pad->position, first, count};
    Landing landing = {first, count, routed ? build->rules[pad->net].track_width : 0};
    if (count == 0U) {
        close_net(build, pad->net);
        return;
    }
    if (cp_dsn_points(build) == NULL) {
        /* It is not known yet if the copper becomes a pad or an area. */
        build->lists[CP_DSN_LIST_KEEPOUTS].count += count;
        cp_dsn_put(build, CP_DSN_LIST_PADS, &record);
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
    } else {
        close_pad(build, first);
    }
}

static bool add_pad(CpDsnBuild *build, uint32_t index)
{
    const CpBoardPad *pad = &build->index->pads[index];
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, index};
    CpBoardLayerSet present = present_layers(build, ref);
    uint32_t first = build->lists[CP_DSN_LIST_COPPER].count;
    Hole hole = pad_hole(pad);
    if (pad->drills.machined) {
        return cp_dsn_refuse(build, "unsupported_board_copper",
            "A pad or via has a counterbore or a countersink.");
    }
    if (pad->drills.size > short_side(hole.size) && hole.size.x > 0) {
        hole.size.x = pad->drills.size;
        hole.size.y = pad->drills.size;
    }
    add_bare_hole(build, &hole, present,
                  (bool)(pad->drill_oval && pad->type == CP_BOARD_PAD_NP_THRU_HOLE));
    if (present.bits[0] == 0U) {
        return true;
    }
    build->target = CP_DSN_TARGET_PAD;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpBoardCopper *copper = &build->index->copper[pad->first_copper + i];
        build->layers = copper->layers;
        build->layers.bits[0] &= present.bits[0];
        build->layers.bits[1] = 0U;
        if (build->layers.bits[0] != 0U) {
            cp_dsn_outline(build, copper, pad->angle);
        }
    }
    add_ring(build, pad, present);
    finish_pad(build, pad, first);
    return true;
}

bool cp_dsn_pads(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    for (uint32_t i = 0U; i < index->counts.footprints; ++i) {
        const CpBoardFootprint *footprint = &index->footprints[i];
        CpDsnComponent part = {build->lists[CP_DSN_LIST_PADS].count, 0U};
        for (uint32_t k = 0U; k < footprint->pad_count; ++k) {
            if (!add_pad(build, footprint->first_pad + k)) {
                return false;
            }
        }
        part.pad_count = build->lists[CP_DSN_LIST_PADS].count - part.first_pad;
        if (part.pad_count > 0U) {
            cp_dsn_put(build, CP_DSN_LIST_COMPONENTS, &part);
        }
    }
    return true;
}

/* ---- Tracks and vias --------------------------------------------------- */

uint32_t cp_dsn_via_type(CpDsnBuild *build, CpDsnViaType type, int32_t drill)
{
    for (uint32_t i = 0U; i < build->via_type_count; ++i) {
        const CpDsnViaType *one = &build->via_types[i];
        if (one->size == type.size && one->layers.bits[0] == type.layers.bits[0]
            && build->drills[i] == drill) {
            return i;
        }
    }
    build->via_types[build->via_type_count] = type;
    build->drills[build->via_type_count] = drill;
    return build->via_type_count++;
}

static bool is_locked(const CpDsnBuild *build, uint32_t net, bool locked)
{
    return (bool)(locked || build->keep_tracks || build->uses[net] != CP_DSN_NET_ROUTED);
}

static void add_track(CpDsnBuild *build, const CpBoardSegment *track)
{
    const CpBoardPoint arc[3] = {track->start, track->mid, track->end};
    uint32_t net = net_slot(build, track->net);
    int32_t width = track->width < (int32_t)CP_DSN_MIN_WIDTH_NM
        ? (int32_t)CP_DSN_MIN_WIDTH_NM : track->width;
    CpDsnWire wire = {{track->start, track->end}, net, width, track->layer,
                      is_locked(build, net, track->locked)};
    if (track->layer >= build->index->copper_count) {
        return;
    }
    if (!track->arc) {
        cp_dsn_put(build, CP_DSN_LIST_WIRES, &wire);
        return;
    }
    /* The router has no arcs, so it must not move the parts of one. */
    cp_dsn_path_start(build, arc[0]);
    cp_dsn_path_arc(build, arc);
    const CpBoardPoint *points = cp_dsn_points(build);
    wire.width = cp_dsn_whole((double)width + 2.0 * (double)CP_DSN_ARC_ERROR_NM);
    wire.locked = true;
    for (uint32_t i = 0U; i + 1U < build->path.count; ++i) {
        if (points != NULL) {
            wire.ends[0] = points[build->path.first + i];
            wire.ends[1] = points[build->path.first + i + 1U];
        }
        cp_dsn_put(build, CP_DSN_LIST_WIRES, &wire);
    }
}

static bool add_via(CpDsnBuild *build, uint32_t index)
{
    const CpBoardVia *via = &build->index->vias[index];
    const CpBoardRef ref = {CP_BOARD_KIND_VIA, index};
    uint32_t net = net_slot(build, via->net);
    CpDsnViaType type = {via->size, present_layers(build, ref)};
    int32_t drill = via->drills.size > via->drill ? via->drills.size : via->drill;
    const Hole hole = {via->position, {drill, drill}, 0.0};
    if (via->drills.machined) {
        return cp_dsn_refuse(build, "unsupported_board_copper",
            "A pad or via has a counterbore or a countersink.");
    }
    for (uint32_t i = 0U; i < via->copper_count; ++i) {
        int32_t size = build->index->copper[via->first_copper + i].size.x;
        type.size = size > type.size ? size : type.size;
    }
    /* The hole of a blind via ends at its last layer. */
    CpBoardLayerSet closed = cp_dsn_all_layers(build);
    closed.bits[0] &= type.layers.bits[0] | ~via->layers.bits[0];
    add_bare_hole(build, &hole, closed, false);
    if (type.layers.bits[0] != 0U) {
        CpDsnVia record = {via->position, net, cp_dsn_via_type(build, type, via->drill),
                           is_locked(build, net, via->locked)};
        cp_dsn_put(build, CP_DSN_LIST_VIAS, &record);
    }
    return true;
}

bool cp_dsn_tracks(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        add_track(build, &index->tracks[i]);
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (!add_via(build, i)) {
            return false;
        }
    }
    return true;
}
