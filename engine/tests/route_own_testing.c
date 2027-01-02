#include "route_own_testing.h"

enum {
    VIEW_BYTES = 1048576,
    PLAN_BYTES = 2097152,
    JOB_BYTES = 8388608,
    RECORD_BYTES = 16777216,
    OWN_BYTES = 1048576,
    EDITS = 512,
    EDIT_TEXT = 65536
};

typedef union {
    uint64_t align;
    unsigned char bytes[JOB_BYTES];
} JobMemory;

static union {
    uint64_t align;
    unsigned char bytes[VIEW_BYTES];
} view_memory;
static union {
    uint64_t align;
    unsigned char bytes[PLAN_BYTES];
} plan_bytes;
static JobMemory job_bytes;
static JobMemory board_bytes;
static union {
    uint64_t align;
    unsigned char bytes[RECORD_BYTES];
} record_bytes[2];
static union {
    uint64_t align;
    unsigned char bytes[OWN_BYTES];
} own_bytes;
static CpBoardInfo info;
static char batch_text[TEXT_CAP];
static CpBoardOp ops[EDITS];
static CpObjectSpec specs[EDITS];
static char edit_text[EDIT_TEXT];

char kept_text[TEXT_CAP];
size_t kept_len;
CpBoardBatch plan_batch;
size_t record_space = RECORD_BYTES;
char record_text[RECORD_CAP];
size_t record_len;
CpRouteRecord record;
CpRouteOwn own;
CpRoutePlan plan;
CpRouteTask tasks[TASKS];
CpRoutePlanOptions plan_options = {.board = {.new_capacity = (uint32_t)NEW_COPPER}};
CpRoutePlanMemory plan_memory = {
    {view_memory.bytes, sizeof view_memory.bytes},
    {job_bytes.bytes, sizeof job_bytes.bytes},
    {board_bytes.bytes, sizeof board_bytes.bytes},
    {NULL, 0U},
    {plan_bytes.bytes, sizeof plan_bytes.bytes},
    tracks, (uint32_t)TRACKS, vias, (uint32_t)VIAS
};

void fill_memory(int value)
{
    (void)memset(view_memory.bytes, value, sizeof view_memory.bytes);
    (void)memset(plan_bytes.bytes, value, sizeof plan_bytes.bytes);
    (void)memset(job_bytes.bytes, value, sizeof job_bytes.bytes);
    (void)memset(board_bytes.bytes, value, sizeof board_bytes.bytes);
    (void)memset(scratch.bytes, value, scratch.size);
}

bool start_board(const char *body)
{
    record_len = 0U;
    cp_error_clear(&error);
    const bool opened = open_text(body);
    check(opened, "the test board does not open");
    return opened && read_own();
}

bool read_own(void)
{
    const CpRouteMemory memory = {record_bytes[0].bytes, sizeof record_bytes[0].bytes};
    const CpRouteMemory space = {own_bytes.bytes, sizeof own_bytes.bytes};
    if (record_len == 0U) {
        const CpRouteRecord none = {.state = CP_ROUTE_RECORD_NONE};
        record = none;
    } else {
        (void)cp_route_record_parse(&record, record_text, record_len, "b.kicad_pcb", &memory);
    }
    return cp_route_own_find(&record, &board_index, &space, &own, &error);
}

uint32_t own_of(const char *net)
{
    const uint32_t number = cp_board_net_find(&board_index, net);
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < board_index.counts.tracks; ++i) {
        count += own.tracks[i] != CP_BOARD_NONE && board_index.tracks[i].net == number ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < board_index.counts.vias; ++i) {
        count += own.vias[i] != CP_BOARD_NONE && board_index.vias[i].net == number ? 1U : 0U;
    }
    return count;
}

CpRouteTask any_task(const char *net)
{
    const CpRouteTask task = {.net = net_named(net)};
    return task;
}

CpRouteTask front_task(const char *net)
{
    CpRouteTask task = any_task(net);
    task.net.layers = 1U;
    task.net.no_vias = true;
    return task;
}

bool run_tasks(uint32_t count)
{
    const CpRoutePlanSource source = {&board_index, &rules, &record, &own};
    plan_memory.scratch = scratch;
    cp_error_clear(&error);
    return cp_route_plan_run(&plan, &source, &plan_options, &plan_memory, tasks, count, &error);
}

/* Write the new record to the text. */
/* A smaller memory has a guard after it. */
enum { GUARD = 1024 };

static bool guard_is_good(void)
{
    bool good = true;
    for (size_t i = 0U; record_space < (size_t)RECORD_BYTES - (size_t)GUARD && i < (size_t)GUARD; ++i) {
        good = good && record_bytes[1].bytes[record_space + i] == 0x5AU;
    }
    return good;
}

bool make_record(void)
{
    static CpRouteRecord next;
    const CpRouteMemory memory = {record_bytes[1].bytes, record_space};
    CpSink sink;
    if (record_space < (size_t)RECORD_BYTES - (size_t)GUARD) {
        (void)memset(&record_bytes[1].bytes[record_space], 0x5A, (size_t)GUARD);
    }
    const bool made = cp_route_plan_record(&plan, &plan_batch, "b.kicad_pcb", &memory, &next, &error);
    check(guard_is_good(), "the new record is larger than its memory");
    if (!made) {
        return false;
    }
    cp_sink_buffer(&sink, record_text, sizeof record_text);
    record_len = 0U;
    if (!cp_route_record_write(&next, &sink)) {
        return false;
    }
    record_len = sink.len;
    return true;
}

bool make_batch(uint32_t *count)
{
    CpRouteBoardEdits edits = {ops, specs, (uint32_t)EDITS, edit_text, sizeof edit_text, 0U};
    CpBatchRequest request = {0};
    *count = 0U;
    if (!cp_route_plan_edits(&plan, &edits, &error)
        || !cp_board_read(workspace.data, workspace.len, NULL, &info, &error)) {
        return false;
    }
    *count = edits.count;
    request.board = &workspace;
    request.base = workspace.hash;
    request.info = &info;
    request.edits = ops;
    request.edit_count = edits.count;
    cp_board_batch_init(&plan_batch, batch_text, sizeof batch_text);
    return edits.count == 0U || cp_board_batch_plan(&plan_batch, &request, &error);
}

bool apply_plan(void)
{
    uint32_t count = 0U;
    if (!make_batch(&count)) {
        return false;
    }
    return count == 0U
        || (make_record() && cp_board_batch_apply(&plan_batch, &workspace, &info, &error)
            && index_text(workspace.len) && read_own());
}

bool route_own(const char *net)
{
    tasks[0] = front_task(net);
    return run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && apply_plan();
}

CpRouteBoardAnswer state_of(const char *net)
{
    const CpRouteBoardAnswer unknown = {CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_NO_CHECK,
                                        CP_BOARD_NONE, 0U};
    const CpRouteBoardOptions options = plan_options.board;
    const CpRouteBoardNet one = net_named(net);
    if (!open_index(&options) || !cp_route_board_check(&work, &scratch, &error)) {
        return unknown;
    }
    return cp_route_board_answer(&work, &one);
}

bool is_complete(const char *net)
{
    return state_of(net).state == CP_ROUTE_NET_COMPLETE;
}

void keep_text(void)
{
    (void)memcpy(kept_text, workspace.data, workspace.len);
    kept_len = workspace.len;
}

bool is_unchanged(void)
{
    return apply_plan() && workspace.len == kept_len
        && memcmp(kept_text, workspace.data, kept_len) == 0;
}

bool person(const char *from, const char *to)
{
    char *found = NULL;
    workspace.data[workspace.len] = '\0';
    found = strstr(workspace.data, from);
    const size_t old = strlen(from);
    const size_t new = strlen(to);
    if (found == NULL || workspace.len + new >= (size_t)TEXT_CAP) {
        check(false, from);
        return false;
    }
    (void)memmove(&found[new], &found[old], workspace.len - (size_t)(found - workspace.data) - old);
    (void)memcpy(found, to, new);
    return index_text(workspace.len - old + new) && read_own();
}

bool add_text(const char *text)
{
    const size_t size = strlen(text);
    size_t end = workspace.len;
    while (end > 0U && workspace.data[end - 1U] != ')') {
        end--;
    }
    if (end == 0U || end + size + 2U >= (size_t)TEXT_CAP) {
        return false;
    }
    (void)memcpy(&workspace.data[end - 1U], text, size);
    (void)memcpy(&workspace.data[end - 1U + size], ")\n", 2U);
    return index_text(end + size + 1U) && read_own();
}
