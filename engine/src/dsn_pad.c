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

/* A hole goes through all layers, also those without copper. */
static void add_bare_hole(CpDsnBuild *build, const Hole *hole, CpBoardLayerSet present,
                          int32_t clearance)
{
    int32_t small = short_side(hole->size);
    CpBoardPoint half = {(hole->size.x - small) / 2, (hole->size.y - small) / 2};
    CpBoardPoint turned = cp_board_rotate(half, hole->angle);
    CpBoardPoint from = {cp_dsn_whole((double)hole->center.x - (double)turned.x),
                         cp_dsn_whole((double)hole->center.y - (double)turned.y)};
    CpBoardPoint to = {cp_dsn_whole((double)hole->center.x + (double)turned.x),
                       cp_dsn_whole((double)hole->center.y + (double)turned.y)};
    CpBoardLayerSet bare = cp_dsn_all_layers(build);
    bare.bits[0] &= ~present.bits[0];
    if (small <= 0 || bare.bits[0] == 0U) {
        return;
    }
    build->target = CP_DSN_TARGET_KEEPOUT;
    build->layers = bare;
    build->area_clearance = clearance;
    cp_dsn_path_start(build, from);
    cp_dsn_path_line(build, to);
    cp_dsn_path_lines(build, small);
    build->area_clearance = 0;
}

/* ---- Pads -------------------------------------------------------------- */

static uint32_t net_slot(const CpDsnBuild *build, uint32_t net)
{
    return net < build->index->net_count ? net : build->index->net_count;
}

/* The clearance that KiCad needs around a pad. A pad or its footprint can have a
 * value of its own. A smaller value than the one of the net class is not used. */
static int32_t own_clearance(const CpDsnBuild *build, const CpBoardPad *pad)
{
    int32_t clearance = 0;
    if (!cp_dsn_own_clearance(build, &pad->source, &clearance)) {
        clearance = build->part_clearance;
    }
    return clearance;
}

/* The copper ring of a pad can be so narrow that the clearance of the net is not
 * sufficient for the hole. */
static int32_t pad_clearance(const CpDsnBuild *build, const CpBoardPad *pad,
                             CpBoardLayerSet present)
{
    int32_t usual = pad->net == CP_BOARD_NONE
        ? build->default_rule.clearance : build->rules[pad->net].clearance;
    int32_t needed = own_clearance(build, pad);
    const CpBoardPoint drill = pad_hole(pad).size;
    double hole = (double)(drill.x > drill.y ? drill.x : drill.y);
    for (uint32_t i = 0U; hole > 0.0 && i < pad->copper_count; ++i) {
        const CpBoardCopper *copper = &build->index->copper[pad->first_copper + i];
        double x = (double)copper->center.x - (double)pad->position.x;
        double y = (double)copper->center.y - (double)pad->position.y;
        double ring = ((double)short_side(copper->size) - hole) / 2.0
            - ((x < 0.0 ? -x : x) + (y < 0.0 ? -y : y));
        double rest = (double)build->minimums.hole_clearance - (ring > 0.0 ? ring : 0.0);
        if (cp_board_layer_overlap(copper->layers, present) && rest > (double)needed) {
            needed = cp_dsn_whole(rest);
        }
    }
    return needed > usual ? needed : 0;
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
    board.contours = contours->bytes;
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

/* A pad without a place for a track is an area for the router. */
static void close_pad(CpDsnBuild *build, uint32_t first, int32_t clearance)
{
    CpDsnList *copper = &build->lists[CP_DSN_LIST_COPPER];
    build->target = CP_DSN_TARGET_KEEPOUT;
    for (uint32_t i = first; i < copper->count; ++i) {
        const CpDsnCopper *part = pad_copper(build, i);
        CpDsnKeepout area = {part->layers, part->shape, true, true, clearance};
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
static void finish_pad(CpDsnBuild *build, const CpBoardPad *pad, uint32_t first,
                       int32_t clearance)
{
    uint32_t count = build->lists[CP_DSN_LIST_COPPER].count - first;
    bool routed = (bool)(pad->net != CP_BOARD_NONE
                         && build->uses[pad->net] == CP_DSN_NET_ROUTED);
    CpDsnPad record = {pad->net, pad->position, first, count, clearance};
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
        close_pad(build, first, clearance);
    }
}

/* The clearance of a hole in a layer without copper of the pad. A slot without
 * plating is an edge of the board. */
static int32_t hole_clearance(const CpDsnBuild *build, const CpBoardPad *pad)
{
    int32_t needed = own_clearance(build, pad);
    if (build->minimums.hole_clearance > needed) {
        needed = build->minimums.hole_clearance;
    }
    if (pad->drill_oval && pad->type == CP_BOARD_PAD_NP_THRU_HOLE
        && build->minimums.edge_clearance > needed) {
        needed = build->minimums.edge_clearance;
    }
    return needed;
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
    add_bare_hole(build, &hole, present, hole_clearance(build, pad));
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
    finish_pad(build, pad, first, pad_clearance(build, pad, present));
    return true;
}

static bool add_footprint(CpDsnBuild *build, const CpBoardFootprint *footprint)
{
    CpDsnComponent part = {build->lists[CP_DSN_LIST_PADS].count, 0U};
    /* A footprint can have a long text, so read it one time for all its pads. */
    build->part_clearance = 0;
    (void)cp_dsn_own_clearance(build, &footprint->source, &build->part_clearance);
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

/* Freerouting ignores a track that has an end beyond the box of the outline. */
static bool is_far(const CpDsnBuild *build, CpBoardPoint point)
{
    const CpBoardBox *box = &build->outline;
    return (bool)(point.x < box->min.x || point.x > box->max.x || point.y < box->min.y
                  || point.y > box->max.y);
}

void cp_dsn_far_tracks(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    if (cp_dsn_points(build) == NULL) {
        return;
    }
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        const CpBoardSegment *track = &index->tracks[i];
        bool stays = (bool)(track->arc || track->locked || build->keep_tracks);
        if (stays && (is_far(build, track->start) || is_far(build, track->end)
                      || (track->arc && is_far(build, track->mid)))) {
            close_net(build, track->net);
        }
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardVia *via = &index->vias[i];
        if ((via->locked || build->keep_tracks) && is_far(build, via->position)) {
            close_net(build, via->net);
        }
    }
}

/* Reserve space for a track or via that can become an area. The first pass does
 * not know the outline. */
static void count_track(CpDsnBuild *build, CpDsnListKind kind)
{
    build->lists[kind].count += 1U;
    build->lists[CP_DSN_LIST_KEEPOUTS].count += 1U;
    build->lists[CP_DSN_LIST_POINTS].count += 2U;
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
        build->layers.bits[0] = (uint64_t)1U << wire->layer;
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
    for (uint32_t i = 0U; i + 1U < count; ++i) {
        const CpBoardPoint *points = cp_dsn_points(build);
        if (points != NULL) {
            wire.ends[0] = points[first + i];
            wire.ends[1] = points[first + i + 1U];
        }
        put_wire(build, &wire);
    }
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
    if (track->arc) {
        add_arc(build, arc, wire);
    } else {
        put_wire(build, &wire);
    }
}

/* The same for the copper of a via. */
static void put_via(CpDsnBuild *build, const CpBoardVia *via, CpDsnViaType type)
{
    uint32_t net = net_slot(build, via->net);
    CpDsnVia record = {via->position, net, cp_dsn_via_type(build, type, via->drill),
                       is_locked(build, net, via->locked)};
    if (cp_dsn_points(build) == NULL) {
        count_track(build, CP_DSN_LIST_VIAS);
    } else if (!is_far(build, via->position)) {
        cp_dsn_put(build, CP_DSN_LIST_VIAS, &record);
    } else if (record.locked) {
        build->target = CP_DSN_TARGET_KEEPOUT;
        build->layers = type.layers;
        cp_dsn_path_start(build, via->position);
        cp_dsn_path_lines(build, type.size);
    } else {
        /* The router replaces this via. */
    }
}

static bool add_via(CpDsnBuild *build, uint32_t index)
{
    const CpBoardVia *via = &build->index->vias[index];
    const CpBoardRef ref = {CP_BOARD_KIND_VIA, index};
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
    add_bare_hole(build, &hole, closed, build->minimums.hole_clearance);
    if (type.layers.bits[0] != 0U) {
        put_via(build, via, type);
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
