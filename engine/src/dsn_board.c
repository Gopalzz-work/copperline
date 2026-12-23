#include "dsn_board.h"

#include "dsn_build.h"

enum {
    NAME_CAP = 4096,
    ALIGNMENT = 8
};

/* The memory of the caller. */
typedef struct {
    unsigned char *bytes;
    size_t size;
    size_t used;
    bool full;
} Arena;

static void *reserve(Arena *arena, uint32_t count, size_t record)
{
    size_t start = arena->used;
    size_t left = arena->size - start;
    if (count > left / record || (size_t)count * record > left - left % (size_t)ALIGNMENT) {
        arena->full = true;
        return NULL;
    }
    size_t wanted = (size_t)count * record;
    arena->used += wanted + ((size_t)ALIGNMENT - wanted % (size_t)ALIGNMENT)
        % (size_t)ALIGNMENT;
    return &arena->bytes[start];
}

static bool too_small(const CpDsnBuild *build)
{
    return cp_dsn_refuse(build, "limit_exceeded",
                         "The board is too large for the memory of the router job.");
}

/* ---- Rules of the nets ------------------------------------------------- */

/* The clearance of the copper of a via must be sufficient for its hole too. */
static void widen(const CpDsnBuild *build, CpDsnNetRule *rule, int32_t size, // NOLINT(bugprone-easily-swappable-parameters)
                  int32_t drill)
{
    int32_t ring = size > drill ? (size - drill) / 2 : 0;
    int32_t needed = build->minimums.hole_clearance - ring;
    if (drill > 0 && needed > rule->clearance) {
        rule->clearance = needed;
    }
}

static bool net_rules(CpDsnBuild *build, const CpDsnRules *rules)
{
    const CpBoardIndex *index = build->index;
    char name[NAME_CAP];
    if (!cp_dsn_rules_net(rules, "", &build->default_rule, build->error)) {
        return false;
    }
    build->minimums = rules->minimums;
    if (build->minimums.edge_clearance == (int32_t)CP_DSN_NO_VALUE) {
        build->minimums.edge_clearance = build->default_rule.clearance;
    }
    build->rules[index->net_count] = build->default_rule;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        if (!cp_board_text_copy(index, index->nets[i].name, name, sizeof name)) {
            return cp_dsn_refuse(build, "limit_exceeded", "A net name is too long.");
        }
        if (!cp_dsn_rules_net(rules, name, &build->rules[i], build->error)) {
            return false;
        }
        widen(build, &build->rules[i], build->rules[i].via_size, build->rules[i].via_drill);
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardVia *via = &index->vias[i];
        uint32_t net = via->net < index->net_count ? via->net : index->net_count;
        widen(build, &build->rules[net], via->size, via->drill);
    }
    build->least_clearance = build->default_rule.clearance;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        if (build->rules[i].clearance < build->least_clearance) {
            build->least_clearance = build->rules[i].clearance;
        }
    }
    return true;
}

/* ---- Nets that are not for the router ---------------------------------- */

static void close_net(CpDsnBuild *build, uint32_t net, CpDsnNetUse use)
{
    if (net < build->index->net_count && build->uses[net] == CP_DSN_NET_ROUTED) {
        build->uses[net] = use;
    }
}

static void first_uses(CpDsnBuild *build, const CpDsnBoardRequest *request)
{
    const CpBoardIndex *index = build->index;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        bool reserved = (bool)(request->reserved != NULL && request->reserved[i]);
        build->uses[i] = reserved ? CP_DSN_NET_RESERVED : CP_DSN_NET_ROUTED;
    }
    build->uses[index->net_count] = CP_DSN_NET_NONE;
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        const CpBoardShape *shape = &index->shapes[i];
        if (shape->parent.kind != CP_BOARD_KIND_PAD && shape->layer < index->copper_count) {
            close_net(build, shape->net, CP_DSN_NET_DRAWN);
        }
    }
    for (uint32_t i = 0U; i < index->counts.footprints; ++i) {
        const CpBoardFootprint *part = &index->footprints[i];
        for (uint32_t k = 0U; part->net_tie && k < part->pad_count; ++k) {
            close_net(build, index->pads[part->first_pad + k].net, CP_DSN_NET_TIED);
        }
    }
}

/* ---- Net classes ------------------------------------------------------- */

/* The router has one class for all nets with the same values. */
static uint32_t find_class(CpDsnBuild *build, const CpDsnNetRule *rule, bool routed)
{
    CpDsnClass wanted = {rule->track_width, rule->clearance, CP_BOARD_NONE, routed};
    if (routed) {
        CpDsnViaType type = {rule->via_size, cp_dsn_all_layers(build)};
        wanted.via = cp_dsn_via_type(build, type, rule->via_drill);
    }
    for (uint32_t i = 0U; i < build->class_count; ++i) {
        const CpDsnClass *one = &build->classes[i];
        if (one->width == wanted.width && one->clearance == wanted.clearance
            && one->via == wanted.via && one->routed == routed) {
            return i;
        }
    }
    build->classes[build->class_count] = wanted;
    return build->class_count++;
}

/* ---- The two passes ---------------------------------------------------- */

static bool run_pass(CpDsnBuild *build, const CpDsnBoardRequest *request)
{
    uint32_t nets = build->index->net_count;
    for (size_t i = 0U; i < (size_t)CP_DSN_LIST_COUNT; ++i) {
        build->lists[i].count = 0U;
    }
    build->has_arcs = false;
    build->class_count = 0U;
    build->via_type_count = 0U;
    build->left_out_zones = 0U;
    first_uses(build, request);
    if (!cp_dsn_edges(build)) {
        return false;
    }
    /* A line on the edge can be nearer than an arc of the edge. */
    build->minimums.edge_clearance += build->has_arcs && build->lists[0].bytes != NULL
        ? (int32_t)CP_DSN_ARC_ERROR_NM : 0;
    if (!cp_dsn_pads(build) || !cp_dsn_areas(build)) {
        return false;
    }
    (void)find_class(build, &build->default_rule, false);
    for (uint32_t i = 0U; i <= nets; ++i) {
        build->nets[i].net_class = find_class(build, &build->rules[i],
                                              (bool)(build->uses[i] == CP_DSN_NET_ROUTED));
    }
    return cp_dsn_tracks(build);
}

static bool reserve_fixed(CpDsnBuild *build, Arena *arena)
{
    const CpBoardIndex *index = build->index;
    uint32_t nets = index->net_count + 1U;
    uint32_t vias = nets + index->counts.vias;
    build->rules = reserve(arena, nets, sizeof *build->rules);
    build->uses = reserve(arena, nets, sizeof *build->uses);
    build->nets = reserve(arena, nets, sizeof *build->nets);
    build->classes = reserve(arena, nets + 1U, sizeof *build->classes);
    build->via_types = reserve(arena, vias, sizeof *build->via_types);
    build->drills = reserve(arena, vias, sizeof *build->drills);
    build->used_shapes = reserve(arena, index->counts.shapes + 1U, 1U);
    return (bool)!arena->full;
}

static bool reserve_lists(CpDsnBuild *build, Arena *arena)
{
    for (size_t i = 0U; i < (size_t)CP_DSN_LIST_COUNT; ++i) {
        CpDsnList *list = &build->lists[i];
        /* One more record, so that an empty list is not NULL in the second pass. */
        list->bytes = reserve(arena, list->count + 1U, cp_dsn_record_size((CpDsnListKind)i));
        list->capacity = list->count;
    }
    return (bool)!arena->full;
}

static bool complete_lists(const CpDsnBuild *build)
{
    for (size_t i = 0U; i < (size_t)CP_DSN_LIST_COUNT; ++i) {
        if (build->lists[i].count > build->lists[i].capacity) {
            return false;
        }
    }
    return true;
}

/* ---- Result ------------------------------------------------------------ */

static int32_t on_grid(int64_t value)
{
    return (int32_t)(value / (int64_t)CP_DSN_GRID_NM * (int64_t)CP_DSN_GRID_NM);
}

/* The middle of the board, as a point of the router grid. */
static CpBoardPoint middle_of(const CpDsnBuild *build)
{
    const CpBoardPoint *points = cp_dsn_points(build);
    const CpDsnContour *contours
        = (const CpDsnContour *)(const void *)build->lists[CP_DSN_LIST_CONTOURS].bytes;
    CpBoardPoint low = {INT32_MAX, INT32_MAX};
    CpBoardPoint high = {INT32_MIN, INT32_MIN};
    for (uint32_t i = 0U; i < build->lists[CP_DSN_LIST_CONTOURS].count; ++i) {
        for (uint32_t k = 0U; k < contours[i].point_count; ++k) {
            CpBoardPoint point = points[contours[i].first_point + k];
            low.x = point.x < low.x ? point.x : low.x;
            low.y = point.y < low.y ? point.y : low.y;
            high.x = point.x > high.x ? point.x : high.x;
            high.y = point.y > high.y ? point.y : high.y;
        }
    }
    CpBoardPoint middle = {on_grid(((int64_t)low.x + high.x) / 2),
                           on_grid(((int64_t)low.y + high.y) / 2)};
    return middle;
}

static void fill_job(const CpDsnBuild *build, CpDsnJob *job)
{
    const CpDsnList *lists = build->lists;
    *job = (CpDsnJob){0};
    job->layer_count = build->index->copper_count;
    job->routed_layers = build->routed_layers;
    job->origin = middle_of(build);
    job->edge_clearance = build->minimums.edge_clearance;
    job->hole_clearance = build->minimums.hole_clearance;
    job->hole_to_hole = build->minimums.hole_to_hole;
    job->classes = build->classes;
    job->class_count = build->class_count;
    job->nets = build->nets;
    job->net_count = build->index->net_count + 1U;
    job->via_types = build->via_types;
    job->via_type_count = build->via_type_count;
    job->components = (const CpDsnComponent *)(const void *)lists[CP_DSN_LIST_COMPONENTS].bytes;
    job->component_count = lists[CP_DSN_LIST_COMPONENTS].count;
    job->pads = (const CpDsnPad *)(const void *)lists[CP_DSN_LIST_PADS].bytes;
    job->pad_count = lists[CP_DSN_LIST_PADS].count;
    job->copper = (const CpDsnCopper *)(const void *)lists[CP_DSN_LIST_COPPER].bytes;
    job->copper_count = lists[CP_DSN_LIST_COPPER].count;
    job->wires = (const CpDsnWire *)(const void *)lists[CP_DSN_LIST_WIRES].bytes;
    job->wire_count = lists[CP_DSN_LIST_WIRES].count;
    job->vias = (const CpDsnVia *)(const void *)lists[CP_DSN_LIST_VIAS].bytes;
    job->via_count = lists[CP_DSN_LIST_VIAS].count;
    job->keepouts = (const CpDsnKeepout *)(const void *)lists[CP_DSN_LIST_KEEPOUTS].bytes;
    job->keepout_count = lists[CP_DSN_LIST_KEEPOUTS].count;
    job->contours = (const CpDsnContour *)(const void *)lists[CP_DSN_LIST_CONTOURS].bytes;
    job->contour_count = lists[CP_DSN_LIST_CONTOURS].count;
    job->planes = (const CpDsnPlane *)(const void *)lists[CP_DSN_LIST_PLANES].bytes;
    job->plane_count = lists[CP_DSN_LIST_PLANES].count;
    job->points = cp_dsn_points(build);
    job->point_count = lists[CP_DSN_LIST_POINTS].count;
}

static bool choose_layers(CpDsnBuild *build, const CpDsnBoardRequest *request)
{
    const CpBoardIndex *index = build->index;
    if (index->copper_count == 0U || index->copper_count > (uint32_t)CP_DSN_MAX_LAYERS) {
        return cp_dsn_refuse(build, "limit_exceeded",
                             "The router needs a board with 1 to 32 copper layers.");
    }
    build->routed_layers = cp_dsn_copper_layers(build, request->routed_layers);
    if (request->routed_layers.bits[0] == 0U && request->routed_layers.bits[1] == 0U) {
        for (uint32_t i = 0U; i < index->copper_count; ++i) {
            bool power = (bool)(index->layers[i].type == CP_BOARD_LAYER_POWER);
            build->routed_layers.bits[0] |= power ? 0U : (uint64_t)1U << i;
        }
    }
    if (build->routed_layers.bits[0] == 0U) {
        return cp_dsn_refuse(build, "invalid_route_layers",
                             "The board has no copper layer for new tracks.");
    }
    return true;
}

bool cp_dsn_board_job(const CpBoardIndex *index, const CpDsnRules *rules,
                      const CpDsnBoardRequest *request, const CpDsnMemory *memory,
                      CpDsnBoard *board, CpError *error)
{
    CpDsnBuild build = {0};
    Arena arena = {memory->bytes, memory->size, 0U, false};
    build.index = index;
    build.error = error;
    build.keep_tracks = request->keep_tracks;
    *board = (CpDsnBoard){0};
    if (!choose_layers(&build, request)) {
        return false;
    }
    if (!reserve_fixed(&build, &arena)) {
        return too_small(&build);
    }
    if (!net_rules(&build, rules) || !run_pass(&build, request)) {
        return false;
    }
    if (!reserve_lists(&build, &arena)) {
        return too_small(&build);
    }
    if (!run_pass(&build, request)) {
        return false;
    }
    if (!complete_lists(&build)) {
        return cp_dsn_refuse(&build, "internal_error", "The router job is not complete.");
    }
    fill_job(&build, &board->job);
    board->uses = build.uses;
    board->drills = build.drills;
    board->left_out_zones = build.left_out_zones;
    board->memory_used = arena.used;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        board->routed_nets += build.uses[i] == CP_DSN_NET_ROUTED ? 1U : 0U;
    }
    return cp_dsn_job_check(&board->job, error);
}
