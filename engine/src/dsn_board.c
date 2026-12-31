#include "dsn_board.h"

#include "dsn_build.h"

enum {
    NAME_CAP = 4096,
    ALIGNMENT = 8,
    /* The value of KiCad for a board without another one. */
    CURVE_ERROR_NM = 5000,
    /* No board has more. */
    CURVE_ERROR_MAX_NM = 100000000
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
    double ring = ((double)size - (double)drill) / 2.0;
    double needed = (double)build->minimums.hole_clearance - ring;
    if (drill > 0 && needed > (double)rule->clearance) {
        rule->clearance = cp_dsn_whole(needed);
    }
}

/* The largest distance between a curve and the lines of KiCad. A board of an old KiCad has the value
 * in its setup. */
static void find_curve_error(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    build->curve_error = build->minimums.max_error > (int32_t)CURVE_ERROR_NM
        ? build->minimums.max_error : (int32_t)CURVE_ERROR_NM;
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        CpDsnField field = {"max_error", {0U, 0U}};
        int32_t value = 0;
        if (index->others[i].footprint == CP_BOARD_NONE
            && cp_board_text_is(index, index->others[i].type, "setup")) {
            cp_dsn_fields(build, &index->others[i].source, &field, 1U);
            (void)cp_dsn_field_length(build, &field, &value);
            value = value < (int32_t)CURVE_ERROR_MAX_NM ? value : (int32_t)CURVE_ERROR_MAX_NM;
            build->curve_error = value > build->curve_error ? value : build->curve_error;
        }
    }
}

static bool net_rules(CpDsnBuild *build, const CpDsnRules *rules)
{
    const CpBoardIndex *index = build->index;
    char name[NAME_CAP];
    if (!cp_dsn_rules_net(rules, "", &build->default_rule, &build->steps, build->error)) {
        return false;
    }
    build->minimums = rules->minimums;
    if (build->minimums.edge_clearance == (int32_t)CP_DSN_NO_VALUE) {
        build->minimums.edge_clearance = build->default_rule.clearance;
    }
    find_curve_error(build);
    build->rules[index->net_count] = build->default_rule;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        if (!cp_board_text_copy(index, index->nets[i].name, name, sizeof name)) {
            return cp_dsn_refuse(build, "limit_exceeded", "A net name is too long.");
        }
        if (!cp_dsn_rules_net(rules, name, &build->rules[i], &build->steps, build->error)) {
            return false;
        }
        widen(build, &build->rules[i], build->rules[i].via_size, build->rules[i].via_drill);
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardVia *via = &index->vias[i];
        uint32_t net = via->net < index->net_count ? via->net : index->net_count;
        widen(build, &build->rules[net], via->size, via->drill);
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
        build->uses[i] = build->rules[i].tuned ? CP_DSN_NET_TUNED : CP_DSN_NET_ROUTED;
        build->uses[i] = reserved ? CP_DSN_NET_RESERVED : build->uses[i];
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

static void take_space(CpDsnBuild *build, uint32_t net, int32_t size, int32_t drill) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double space = ((double)size - (double)drill) / 2.0
        + (double)build->rules[net].clearance;
    if (build->uses[net] == CP_DSN_NET_ROUTED && space < (double)build->via_space) {
        build->via_space = cp_dsn_whole(space);
    }
}

/* The router can put a via of the net class, or an old via of the board, at a new
 * place. */
static void measure_vias(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    build->via_space = INT32_MAX;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        take_space(build, i, build->rules[i].via_size, build->rules[i].via_drill);
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardVia *via = &index->vias[i];
        if (via->net < index->net_count) {
            take_space(build, via->net, via->size, via->drill);
        }
    }
}

/* ---- Net classes ------------------------------------------------------- */

/* The router has one class for all nets with the same values. */
static uint32_t find_class(CpDsnBuild *build, const CpDsnNetRule *rule, bool routed)
{
    CpDsnClass wanted = {rule->track_width, rule->clearance, CP_BOARD_NONE, routed};
    if (routed) {
        CpDsnViaType type = {rule->via_size, cp_dsn_all_layers(build), rule->via_drill};
        wanted.via = cp_dsn_via_type(build, type);
    }
    const bool compare = cp_dsn_spend(build, build->class_count);
    for (uint32_t i = 0U; compare && i < build->class_count; ++i) {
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

static void measure_outline(CpDsnBuild *build)
{
    const CpBoardPoint *points = cp_dsn_points(build);
    CpBoardPoint low = {INT32_MAX, INT32_MAX};
    CpBoardPoint high = {INT32_MIN, INT32_MIN};
    /* The points of the outline are the first ones of the job. */
    for (uint32_t i = 0U; points != NULL && i < build->lists[CP_DSN_LIST_POINTS].count; ++i) {
        low.x = points[i].x < low.x ? points[i].x : low.x;
        low.y = points[i].y < low.y ? points[i].y : low.y;
        high.x = points[i].x > high.x ? points[i].x : high.x;
        high.y = points[i].y > high.y ? points[i].y : high.y;
    }
    build->outline.min = low;
    build->outline.max = high;
}

static bool run_pass(CpDsnBuild *build, const CpDsnBoardRequest *request)
{
    uint32_t nets = build->index->net_count;
    for (size_t i = 0U; i < (size_t)CP_DSN_LIST_COUNT; ++i) {
        build->lists[i].count = 0U;
    }
    build->path_error = 0;
    build->class_count = 0U;
    build->via_type_count = 0U;
    build->left_out_zones = 0U;
    first_uses(build, request);
    measure_vias(build);
    if (!cp_dsn_edges(build)) {
        return false;
    }
    measure_outline(build);
    cp_dsn_far_tracks(build);
    /* A line on the edge can be nearer than an arc or a curve of the edge. */
    build->minimums.edge_clearance += build->lists[0].bytes != NULL ? build->path_error : 0;
    if (!cp_dsn_pads(build) || !cp_dsn_via_pads(build) || !cp_dsn_areas(build)) {
        return false;
    }
    (void)find_class(build, &build->default_rule, false);
    for (uint32_t i = 0U; i <= nets; ++i) {
        build->nets[i].net_class = find_class(build, &build->rules[i],
                                              (bool)(build->uses[i] == CP_DSN_NET_ROUTED));
    }
    if (build->steps == 0U) {
        return cp_dsn_too_complex(build);
    }
    if (!cp_dsn_tracks(build)) {
        return false;
    }
    cp_dsn_touching_drawings(build);
    return true;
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
    build->kept_tracks = reserve(arena, index->counts.tracks, sizeof *build->kept_tracks);
    build->kept_vias = reserve(arena, index->counts.vias, sizeof *build->kept_vias);
    build->pad_clearances = reserve(arena, index->counts.pads, sizeof *build->pad_clearances);
    build->edges = reserve(arena, index->counts.shapes + 1U, sizeof *build->edges);
    return (bool)!arena->full;
}

static bool find_locked(CpDsnBuild *build, Arena *arena)
{
    uint32_t slots = cp_dsn_locked_slots(build);
    build->locked = reserve(arena, slots, sizeof *build->locked);
    unsigned char *done = reserve(arena, slots > 0U ? build->index->counts.others : 0U, 1U);
    if (arena->full) {
        return too_small(build);
    }
    build->locked_slots = slots;
    return slots == 0U || cp_dsn_lock_groups(build, done);
}

static bool reserve_lists(CpDsnBuild *build, Arena *arena)
{
    static const CpDsnListKind named[] = {CP_DSN_LIST_PADS, CP_DSN_LIST_WIRES, CP_DSN_LIST_VIAS,
                                          CP_DSN_LIST_KEEPOUTS};
    for (size_t i = 0U; i < (size_t)CP_DSN_LIST_COUNT; ++i) {
        CpDsnList *list = &build->lists[i];
        /* One more record, so that an empty list is not NULL in the second pass. */
        list->bytes = reserve(arena, list->count + 1U, cp_dsn_record_size((CpDsnListKind)i));
        list->capacity = list->count;
    }
    for (size_t i = 0U; i < sizeof named / sizeof named[0]; ++i) {
        build->sources[named[i]] = reserve(arena, build->lists[named[i]].capacity,
                                           sizeof *build->sources[named[i]]);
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

static bool is_small(const CpDsnShape *shape)
{
    return (bool)(shape->width <= CP_DSN_MAX_NM
                  && shape->point_count <= (uint32_t)CP_DSN_MAX_SHAPE_POINTS);
}

/* cp_dsn_job_check refuses these jobs too, but its reason is a wrong job. */
static bool within_limits(const CpDsnJob *job)
{
    const uint32_t counts[] = {
        job->net_count, job->via_type_count, job->pad_count, job->copper_count,
        job->wire_count, job->via_count, job->keepout_count, job->contour_count,
        job->plane_count, job->point_count
    };
    bool small = (bool)(job->contact_margin <= CP_DSN_MAX_NM);
    for (size_t i = 0U; i < sizeof counts / sizeof counts[0]; ++i) {
        small = (bool)(small && counts[i] <= (uint32_t)CP_DSN_MAX_RECORDS);
    }
    for (uint32_t i = 0U; small && i < job->pad_count; ++i) {
        small = (bool)(job->pads[i].clearance <= CP_DSN_MAX_NM && is_small(&job->pads[i].hole));
    }
    for (uint32_t i = 0U; small && i < job->via_type_count; ++i) {
        small = (bool)(job->via_types[i].size <= CP_DSN_MAX_NM
                       && job->via_types[i].drill <= CP_DSN_MAX_NM);
    }
    for (uint32_t i = 0U; small && i < job->copper_count; ++i) {
        small = is_small(&job->copper[i].shape);
    }
    for (uint32_t i = 0U; small && i < job->keepout_count; ++i) {
        small = (bool)(is_small(&job->keepouts[i].shape)
                       && job->keepouts[i].clearance <= CP_DSN_MAX_NM);
    }
    for (uint32_t i = 0U; small && i < job->wire_count; ++i) {
        small = (bool)(job->wires[i].width <= CP_DSN_MAX_NM
                       && job->wires[i].opening <= CP_DSN_MAX_NM);
    }
    for (uint32_t i = 0U; small && i < job->plane_count; ++i) {
        small = (bool)(job->planes[i].point_count <= (uint32_t)CP_DSN_MAX_SHAPE_POINTS
                       && job->planes[i].clearance <= CP_DSN_MAX_NM);
    }
    return small;
}

/* ---- Result ------------------------------------------------------------ */

static int32_t on_grid(int64_t value)
{
    return (int32_t)(value / (int64_t)CP_DSN_GRID_NM * (int64_t)CP_DSN_GRID_NM);
}

/* The middle of the board, as a point of the router grid. */
static CpBoardPoint middle_of(const CpDsnBuild *build)
{
    const CpBoardBox *box = &build->outline;
    CpBoardPoint middle = {on_grid(((int64_t)box->min.x + box->max.x) / 2),
                           on_grid(((int64_t)box->min.y + box->max.y) / 2)};
    return middle;
}

static void fill_job(const CpDsnBuild *build, CpDsnJob *job)
{
    const CpDsnList *lists = build->lists;
    *job = (CpDsnJob){0};
    job->drop_outside = true;
    job->layer_count = build->index->copper_count;
    job->routed_layers = build->routed_layers;
    job->origin = middle_of(build);
    job->edge_clearance = build->minimums.edge_clearance;
    job->hole_clearance = build->minimums.hole_clearance;
    job->hole_to_hole = build->minimums.hole_to_hole;
    job->contact_margin = build->contact_margin;
    job->bare_net = build->index->net_count;
    job->classes = build->classes;
    job->class_count = build->class_count;
    job->nets = build->nets;
    job->net_count = build->index->net_count + 1U;
    job->via_types = build->via_types;
    job->via_type_count = build->via_type_count;
    job->components = lists[CP_DSN_LIST_COMPONENTS].bytes;
    job->component_count = lists[CP_DSN_LIST_COMPONENTS].count;
    job->pads = lists[CP_DSN_LIST_PADS].bytes;
    job->pad_count = lists[CP_DSN_LIST_PADS].count;
    job->copper = lists[CP_DSN_LIST_COPPER].bytes;
    job->copper_count = lists[CP_DSN_LIST_COPPER].count;
    job->wires = lists[CP_DSN_LIST_WIRES].bytes;
    job->wire_count = lists[CP_DSN_LIST_WIRES].count;
    job->vias = lists[CP_DSN_LIST_VIAS].bytes;
    job->via_count = lists[CP_DSN_LIST_VIAS].count;
    job->keepouts = lists[CP_DSN_LIST_KEEPOUTS].bytes;
    job->keepout_count = lists[CP_DSN_LIST_KEEPOUTS].count;
    job->contours = lists[CP_DSN_LIST_CONTOURS].bytes;
    job->contour_count = lists[CP_DSN_LIST_CONTOURS].count;
    job->planes = lists[CP_DSN_LIST_PLANES].bytes;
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
    build.steps = CP_DSN_STEPS;
    *board = (CpDsnBoard){0};
    if (!choose_layers(&build, request)) {
        return false;
    }
    if (!reserve_fixed(&build, &arena)) {
        return too_small(&build);
    }
    if (!net_rules(&build, rules) || !find_locked(&build, &arena)
        || !run_pass(&build, request)) {
        return false;
    }
    if (build.lists[CP_DSN_LIST_POINTS].count > (uint32_t)CP_DSN_DRAFT_POINTS) {
        return cp_dsn_too_complex(&build);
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
    board->job.custom_rules = rules->custom;
    board->uses = build.uses;
    board->drills = build.drills;
    board->kept_tracks = build.kept_tracks;
    board->kept_vias = build.kept_vias;
    board->pad_clearances = build.pad_clearances;
    board->curve_error = build.curve_error;
    board->pad_sources = build.sources[CP_DSN_LIST_PADS];
    board->wire_sources = build.sources[CP_DSN_LIST_WIRES];
    board->via_sources = build.sources[CP_DSN_LIST_VIAS];
    board->area_sources = build.sources[CP_DSN_LIST_KEEPOUTS];
    board->left_out_zones = build.left_out_zones;
    board->memory_used = arena.used;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        board->routed_nets += build.uses[i] == CP_DSN_NET_ROUTED ? 1U : 0U;
    }
    if (!within_limits(&board->job)) {
        return cp_dsn_refuse(&build, "limit_exceeded",
            "The board has a copper item that is too large, or too many of them.");
    }
    if (!cp_dsn_keep_fixed(&build, &board->job)) {
        return false;
    }
    if (!complete_lists(&build)) {
        return cp_dsn_refuse(&build, "internal_error", "The router job is not complete.");
    }
    return cp_dsn_job_check(&board->job, error);
}
