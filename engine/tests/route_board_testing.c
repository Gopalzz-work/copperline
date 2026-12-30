#include "route_board_testing.h"

static union {
    double align;
    uint64_t number;
    unsigned char bytes[INDEX_BYTES];
} index_memory;
static union {
    uint64_t align;
    unsigned char bytes[WORK_BYTES];
} job_memory;
static union {
    uint64_t align;
    unsigned char bytes[WORK_BYTES];
} work_memory;
static union {
    uint64_t align;
    unsigned char bytes[CP_ROUTE_MEMORY];
} search_memory;
static char text[TEXT_CAP];
static char edit_memory[TEXT_CAP];
static CpBoardBatch batch;
static CpBoardOp ops[NEW_COPPER];
static CpObjectSpec specs[NEW_COPPER];
static char names[NAME_BYTES];
CpBoardWorkspace workspace;
CpBoardIndex board_index;
CpDsnRules rules;
CpDsnBoard board;
CpRouteBoard work;
CpRouteTrack tracks[TRACKS];
CpRouteVia vias[VIAS];
CpRouteResult result;
CpError error;
int failures;
const char *outline_corner;
CpRouteMemory scratch = {search_memory.bytes, sizeof search_memory.bytes};
CpRouteMemory work_space = {work_memory.bytes, sizeof work_memory.bytes};

void check(bool ok, const char *label)
{
    if (!ok) {
        (void)printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
        ++failures;
    }
}

static void append(size_t *len, const char *part)
{
    const size_t count = strlen(part);
    if (*len + count < sizeof text) {
        (void)memcpy(&text[*len], part, count + 1U);
        *len += count;
    } else {
        check(false, "the text of the test is too long");
    }
}

static const char PROJECT[] = "{\"board\":{\"design_settings\":{\"rules\":{"
    "\"min_clearance\":0.1,\"min_track_width\":0.15,\"min_via_diameter\":0.5,"
    "\"min_through_hole_diameter\":0.3,\"min_via_annular_width\":0.1,"
    "\"min_copper_edge_clearance\":0.3,\"min_hole_clearance\":0.25,"
    "\"min_hole_to_hole\":0.25}}},\"net_settings\":{\"meta\":{\"version\":5},\"classes\":["
    "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.25,\"via_diameter\":0.8,"
    "\"via_drill\":0.4,\"priority\":2147483647},"
    "{\"name\":\"HV\",\"clearance\":1.0,\"track_width\":0.5,\"via_diameter\":0.8,"
    "\"via_drill\":0.4,\"priority\":0}],"
    "\"netclass_patterns\":[{\"netclass\":\"HV\",\"pattern\":\"HV\"}]}}";

bool index_text(size_t len)
{
    workspace.data = text;
    workspace.capacity = sizeof text;
    workspace.len = len;
    workspace.index = index_memory.bytes;
    workspace.index_size = sizeof index_memory.bytes;
    workspace.hash = cp_board_hash_start();
    cp_hash_fnv1a_update(&workspace.hash, (const unsigned char *)text, len);
    return cp_board_index_build(&board_index, &workspace, &error);
}

bool open_text(const char *body)
{
    size_t len = 0U;
    append(&len, "(kicad_pcb (version 20260206) (generator \"pcbnew\")"
                 " (generator_version \"10.0\") (general (thickness 1.6)) (paper \"A4\")"
                 " (layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" power)"
                 " (2 \"B.Cu\" signal) (1 \"F.Mask\" user) (3 \"B.Mask\" user)"
                 " (5 \"F.SilkS\" user) (25 \"Edge.Cuts\" user) (27 \"Margin\" user))\n(setup (pad_to_mask_clearance 0))"
                 "(gr_rect (start 0 0) (end ");
    append(&len, outline_corner == NULL ? "40 30" : outline_corner);
    append(&len, ") (stroke (width 0.1) (type solid)) (fill no) (layer \"Edge.Cuts\"))");
    append(&len, body);
    append(&len, ")\n");
    return index_text(len);
}

CpRouteBoardOptions usual_options(void)
{
    CpRouteBoardOptions options = {0};
    options.new_capacity = (uint32_t)NEW_COPPER;
    return options;
}

CpRouteBoardSource board_source(void)
{
    const CpRouteBoardSource source = {&board_index, &rules, &board};
    return source;
}

bool open_index(const CpRouteBoardOptions *options)
{
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, true};
    const CpDsnMemory space = {job_memory.bytes, sizeof job_memory.bytes};
    const CpRouteBoardSource source = board_source();
    return cp_dsn_board_job(&board_index, &rules, &request, &space, &board, &error)
        && cp_route_board_open(&work, &source, options, &work_space, &scratch, &error);
}

bool open_with(const char *body, const CpRouteBoardOptions *options)
{
    cp_error_clear(&error);
    const bool opened = open_text(body) && open_index(options);
    check(opened, "the test board does not open");
    return opened;
}

bool open_board(const char *body)
{
    const CpRouteBoardOptions options = usual_options();
    return open_with(body, &options);
}

CpRouteBoardNet net_named(const char *name)
{
    CpRouteBoardNet net = {0};
    net.net = cp_board_net_find(&board_index, name);
    return net;
}

static void clear_arrays(void)
{
    const CpRouteResult empty = {0};
    result = empty;
    result.tracks = tracks;
    result.track_capacity = (uint32_t)TRACKS;
    result.vias = vias;
    result.via_capacity = (uint32_t)VIAS;
    cp_error_clear(&error);
}

CpRouteOutcome route(const CpRouteBoardNet *net)
{
    clear_arrays();
    if (!cp_route_board_net(&work, net, &error)) {
        return CP_ROUTE_REFUSED;
    }
    return cp_route_connect(&work.scene, &work.rule, &scratch, &result);
}

CpRouteOutcome run(const CpRouteBoardNet *net)
{
    clear_arrays();
    return cp_route_board_run(&work, net, &scratch, &result, &error);
}

CpRouteOutcome run_net(const char *name)
{
    const CpRouteBoardNet net = net_named(name);
    return run(&net);
}

CpRouteOutcome route_net(const char *name)
{
    const CpRouteBoardNet net = net_named(name);
    return route(&net);
}

/* Route on the front only. This is much faster than a search on four layers. */
bool route_in_front(const char *name)
{
    CpRouteBoardNet net = net_named(name);
    net.layers = 1U;
    net.no_vias = true;
    return (bool)(route(&net) == CP_ROUTE_COMPLETE);
}

void read_project(void)
{
    if (!cp_dsn_rules_read(&rules, PROJECT, sizeof PROJECT - 1U, &error)) {
        check(false, "the project of the test is not readable");
    }
    cp_dsn_rules_custom(&rules, NULL, 0U);
}

bool check_all(void)
{
    cp_error_clear(&error);
    return cp_route_board_check(&work, &scratch, &error);
}

bool save_copper(void)
{
    static CpBoardInfo info;
    CpRouteBoardEdits edits = {ops, specs, (uint32_t)NEW_COPPER, names, sizeof names, 0U};
    CpBatchRequest request = {0};
    if (!cp_route_board_check(&work, &scratch, &error)
        || !cp_route_board_edits(&work, &edits, &error)
        || !cp_board_read(text, workspace.len, NULL, &info, &error)) {
        return false;
    }
    request.board = &workspace;
    request.base = workspace.hash;
    request.info = &info;
    request.edits = ops;
    request.edit_count = edits.count;
    cp_board_batch_init(&batch, edit_memory, sizeof edit_memory);
    return cp_board_batch_plan(&batch, &request, &error)
        && cp_board_batch_apply(&batch, &workspace, &info, &error)
        && index_text(workspace.len);
}

CpBoardPoint at(double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBoardPoint point = {MM(x), MM(y)};
    return point;
}
