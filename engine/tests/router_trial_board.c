#include "router_trial_board.h"
#include <string.h>

#define MM(value) ((int32_t)((value) * 1000000))

enum {
    CLASS_SIGNAL = 0,
    CLASS_POWER = 1,
    CLASS_LOCKED = 2,
    GROUND = 0,
    CELL_NM = 8000000,
    /* Of 100 pads: the first ones are ground, then power. */
    GROUND_SHARE = 18,
    POWER_SHARE = 26,
    POWER_NETS = 3,
    /* The drill of a pad, in percent of its width. */
    HOLE_SHARE = 60,
    /* The clearance of a net and the copper ring of a via, less the tolerance of the grid. */
    VIA_SPACE = 349600
};

static const CpDsnClass classes[] = {
    {MM(0.2), MM(0.2), 0U, true},
    {MM(0.4), MM(0.2), 0U, true},
    {MM(0.25), MM(0.3), 0U, false}
};

typedef struct {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} PadPlan;

typedef struct {
    const PadPlan *pads;
    uint32_t count;
    bool hole;
} PartPlan;

static const PadPlan ic_pads[] = {
    {MM(-2.7), MM(-1.905), MM(1.5), MM(0.6)}, {MM(-2.7), MM(-0.635), MM(1.5), MM(0.6)},
    {MM(-2.7), MM(0.635), MM(1.5), MM(0.6)}, {MM(-2.7), MM(1.905), MM(1.5), MM(0.6)},
    {MM(2.7), MM(1.905), MM(1.5), MM(0.6)}, {MM(2.7), MM(0.635), MM(1.5), MM(0.6)},
    {MM(2.7), MM(-0.635), MM(1.5), MM(0.6)}, {MM(2.7), MM(-1.905), MM(1.5), MM(0.6)}
};
static const PadPlan chip_pads[] = {
    {MM(-0.775), 0, MM(0.8), MM(0.95)}, {MM(0.775), 0, MM(0.8), MM(0.95)}
};
static const PadPlan transistor_pads[] = {
    {MM(-1), MM(-0.95), MM(1.2), MM(0.6)}, {MM(-1), MM(0.95), MM(1.2), MM(0.6)},
    {MM(1), 0, MM(1.2), MM(0.6)}
};
static const PadPlan hole_pads[] = {
    {0, MM(-1.27), MM(1.7), MM(1.7)}, {0, MM(1.27), MM(1.7), MM(1.7)}
};
static const PartPlan plans[] = {
    {ic_pads, 8U, false}, {chip_pads, 2U, false}, {chip_pads, 2U, false},
    {transistor_pads, 3U, false}, {hole_pads, 2U, true}
};

static uint32_t next_value(uint32_t *state, uint32_t limit)
{
    *state = *state * 1664525U + 1013904223U;
    return (*state >> 16U) % limit;
}

static bool add_pad(TrialJob *out, uint32_t net, CpBoardPoint at, const PadPlan *plan,
                    CpBoardLayerSet layers)
{
    CpDsnJob *job = &out->job;
    uint32_t index = job->pad_count;
    if (index >= (uint32_t)TRIAL_PADS) {
        return false;
    }
    CpBoardPoint *corner = &out->points[job->point_count];
    int32_t x = plan->width / 2;
    int32_t y = plan->height / 2;
    corner[0] = (CpBoardPoint){at.x - x, at.y - y};
    corner[1] = (CpBoardPoint){at.x + x, at.y - y};
    corner[2] = (CpBoardPoint){at.x + x, at.y + y};
    corner[3] = (CpBoardPoint){at.x - x, at.y + y};
    /* A pad on more than one layer has a hole. The board for KiCad has the same drill. */
    const CpBoardLayerSet front = cp_dsn_layer_only(0U);
    const bool hole = layers.bits[0] != front.bits[0];
    corner[4] = at;
    out->pads[index] = (CpDsnPad){.net = net, .position = at, .first_copper = index,
                                  .copper_count = 1U, .span = layers, .plated = hole};
    if (hole) {
        const int32_t drill = plan->width / 100 * HOLE_SHARE;
        out->pads[index].hole = (CpDsnShape){job->point_count + 4U, 1U, drill, false};
        /* As cp_dsn_via_area does for a KiCad board. */
        out->holes[job->keepout_count] = (CpDsnKeepout){.layers = layers,
            .shape = {job->point_count + 4U, 1U, drill + 2 * (job->hole_to_hole - VIA_SPACE), false},
            .vias = true, .drill = drill, .net = CP_BOARD_NONE};
        job->keepout_count++;
    }
    out->copper[index] = (CpDsnCopper){.layers = layers, .shape = {job->point_count, 4U, 0, true}};
    job->point_count += 5U;
    job->pad_count++;
    job->copper_count++;
    return true;
}

/* A net of the last parts, a new net, ground or power. */
static uint32_t pick_net(TrialJob *out, uint32_t *state)
{
    CpDsnJob *job = &out->job;
    uint32_t value = next_value(state, 100U);
    uint32_t first = 1U + (uint32_t)POWER_NETS;
    uint32_t recent = job->net_count > first + 12U ? job->net_count - 12U : first;
    if (value < (uint32_t)GROUND_SHARE) {
        return (uint32_t)GROUND;
    }
    if (value < (uint32_t)POWER_SHARE) {
        return 1U + next_value(state, (uint32_t)POWER_NETS);
    }
    if ((value < 62U && job->net_count > recent) || job->net_count >= (uint32_t)TRIAL_NETS) {
        return recent + next_value(state, job->net_count - recent);
    }
    out->nets[job->net_count] = (CpDsnNet){CLASS_SIGNAL};
    job->net_count++;
    return job->net_count - 1U;
}

static void start_job(const TrialBoard *board, TrialJob *out)
{
    (void)memset(out, 0, sizeof *out);
    CpDsnJob *job = &out->job;
    job->layer_count = board->layers;
    job->routed_layers.bits[0] = board->layers == 4U ? 9U : 3U;
    job->edge_clearance = MM(0.3);
    job->hole_clearance = MM(0.25);
    job->hole_to_hole = MM(0.25);
    job->classes = classes;
    job->class_count = 3U;
    job->nets = out->nets;
    job->net_count = 1U + (uint32_t)POWER_NETS;
    out->via = (CpDsnViaType){MM(0.6), {{(UINT64_C(1) << board->layers) - 1U, 0U}}, MM(0.3)};
    job->bare_net = CP_BOARD_NONE;
    job->custom_rules = CP_DSN_CUSTOM_NONE;
    job->via_types = &out->via;
    job->via_type_count = 1U;
    job->components = out->components;
    job->pads = out->pads;
    job->copper = out->copper;
    job->keepouts = out->holes;
    job->wires = out->wires;
    job->contours = &out->outline;
    job->contour_count = 1U;
    job->planes = &out->ground;
    job->plane_count = board->layers == 4U ? 1U : 0U;
    job->points = out->points;
    job->point_count = 8U;
    for (uint32_t i = 1U; i <= (uint32_t)POWER_NETS; ++i) {
        out->nets[i] = (CpDsnNet){CLASS_POWER};
    }
}

static void set_outline(TrialJob *out, uint32_t columns, uint32_t rows)
{
    int32_t right = (int32_t)(columns + 1U) * CELL_NM;
    int32_t bottom = (int32_t)(rows + 1U) * CELL_NM;
    int32_t gap = MM(0.5);
    out->points[1] = (CpBoardPoint){right, 0};
    out->points[2] = (CpBoardPoint){right, bottom};
    out->points[3] = (CpBoardPoint){0, bottom};
    out->points[4] = (CpBoardPoint){gap, gap};
    out->points[5] = (CpBoardPoint){right - gap, gap};
    out->points[6] = (CpBoardPoint){right - gap, bottom - gap};
    out->points[7] = (CpBoardPoint){gap, bottom - gap};
    out->outline = (CpDsnContour){0U, 4U, false};
    out->ground = (CpDsnPlane){(uint32_t)GROUND, 1U, 4U, 4U, MM(0.2), CP_DSN_PLANE_JOINS};
}

static bool add_parts(const TrialBoard *board, TrialJob *out, uint32_t columns, uint32_t *state)
{
    CpDsnJob *job = &out->job;
    CpBoardLayerSet all = {{(UINT64_C(1) << board->layers) - 1U, 0U}};
    for (uint32_t i = 0U; i < board->parts; ++i) {
        const PartPlan *plan = &plans[next_value(state, 5U)];
        CpBoardLayerSet layers = plan->hole ? all : cp_dsn_layer_only(0U);
        CpBoardPoint middle = {(int32_t)(i % columns + 1U) * CELL_NM,
                               (int32_t)(i / columns + 1U) * CELL_NM};
        out->components[job->component_count] = (CpDsnComponent){job->pad_count, plan->count};
        job->component_count++;
        for (uint32_t k = 0U; k < plan->count; ++k) {
            CpBoardPoint at = {middle.x + plan->pads[k].x, middle.y + plan->pads[k].y};
            if (!add_pad(out, pick_net(out, state), at, &plan->pads[k], layers)) {
                return false;
            }
        }
    }
    return true;
}

/* One locked track below every second row, over 60 % of the width. */
static bool add_locked(TrialJob *out, uint32_t columns, uint32_t rows)
{
    static const PadPlan end = {0, 0, MM(0.8), MM(0.8)};
    CpDsnJob *job = &out->job;
    int32_t step = (int32_t)(columns + 1U) * (CELL_NM / 10);
    for (uint32_t row = 0U; row < rows; row += 2U) {
        int32_t y = (int32_t)(row + 1U) * CELL_NM + CELL_NM / 2;
        CpBoardPoint ends[2] = {{2 * step, y}, {8 * step, y}};
        uint32_t net = job->net_count;
        if (job->wire_count >= (uint32_t)TRIAL_LOCKED || net >= (uint32_t)TRIAL_NETS) {
            return false;
        }
        out->nets[net] = (CpDsnNet){CLASS_LOCKED};
        job->net_count++;
        for (size_t i = 0U; i < 2U; ++i) {
            out->components[job->component_count] = (CpDsnComponent){job->pad_count, 1U};
            job->component_count++;
            if (!add_pad(out, net, ends[i], &end, cp_dsn_layer_only(0U))) {
                return false;
            }
        }
        out->wires[job->wire_count] = (CpDsnWire){.ends = {ends[0], ends[1]}, .net = net,
                                                  .width = MM(0.25), .layer = 0U, .locked = true};
        job->wire_count++;
    }
    return true;
}

bool trial_board_make(const TrialBoard *board, TrialJob *out)
{
    uint32_t state = board->seed;
    uint32_t columns = 1U;
    if (board->parts == 0U || board->parts > (uint32_t)TRIAL_PARTS
        || (board->layers != 2U && board->layers != 4U)) {
        return false;
    }
    while (columns * columns < board->parts) {
        columns++;
    }
    uint32_t rows = (board->parts + columns - 1U) / columns;
    start_job(board, out);
    set_outline(out, columns, rows);
    return (bool)(add_parts(board, out, columns, &state) && add_locked(out, columns, rows));
}
