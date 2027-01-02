#include "route_own_testing.h"

#include <stdlib.h>
#include "../src/board.h"
#include "../src/board_batch_save.h"
#include "../src/project_tx.h"

/* The complete flow on a project directory: read the board and its record, route, and save both files in
 * one preview. A script compares the result with KiCad and stops the transaction at each step. */

enum {
    FILE_TRACKS = 16384,
    FILE_VIAS = 4096,
    FILE_NEW = 16384,
    FILE_TASKS = 64,
    FILE_PADS = 64,
    FILE_TEXT = 4194304,
    FILE_RECORD = CP_ROUTE_RECORD_MAX_BYTES,
    FILE_BLOCKS = 32,
    MANY_BYTES = 134217728,
    SMALL_BYTES = 33554432
};

static CpBoardWorkspace file_space;
static CpBoardInfo info;
static CpBoardBatch file_batch;
static CpBoardSave save;
static CpContext context;
static CpToolchain toolchain;
static CpTxPlan tx_plan;
static CpBoardOp ops[FILE_NEW];
static CpObjectSpec specs[FILE_NEW];
static CpRouteTrack file_tracks[FILE_TRACKS];
static CpRouteVia file_vias[FILE_VIAS];
static CpRouteTask requests[FILE_TASKS];
static const char *request_names[FILE_TASKS];
static uint32_t request_pads[FILE_TASKS][FILE_PADS];
static CpRouteRecord next_record;
static char record_hash[CP_SHA256_CAP];
static void *blocks[FILE_BLOCKS];
static size_t block_count;

static void free_blocks(void)
{
    while (block_count > 0U) {
        block_count--;
        free(blocks[block_count]);
    }
}

static CpRouteMemory memory_of(size_t size)
{
    const CpRouteMemory memory = {block_count < (size_t)FILE_BLOCKS ? malloc(size) : NULL, size};
    if (memory.bytes == NULL) {
        fputs("no memory\n", stderr);
        exit(3);
    }
    if (block_count == 0U) {
        (void)atexit(free_blocks);
    }
    blocks[block_count] = memory.bytes;
    block_count++;
    return memory;
}

static int stop(const char *where)
{
    printf("refused %s %s\n", where, error.reason);
    return 0;
}

static size_t read_file(const char *path, char *out, size_t cap)
{
    FILE *stream = fopen(path, "rb");
    if (stream == NULL) {
        return 0U;
    }
    const size_t size = fread(out, 1U, cap, stream);
    (void)fclose(stream);
    return size;
}

/* Open the board and find its own tracks. */
static bool open_project(const char *directory, const char *name, char *project, size_t *project_size)
{
    char path[CP_PATH_CAP];
    char root[CP_PATH_CAP];
    char file[CP_SHEET_FILE_CAP];
    const CpRouteMemory text = memory_of((size_t)FILE_RECORD + 1U);
    const CpRouteMemory space = memory_of((size_t)SMALL_BYTES);
    const CpRouteMemory marks = memory_of((size_t)SMALL_BYTES);
    (void)snprintf(file, sizeof file, "%s.kicad_pcb", name);
    (void)snprintf(path, sizeof path, "%s/%s.kicad_pro", directory, name);
    *project_size = read_file(path, project, (size_t)FILE_TEXT);
    (void)snprintf(path, sizeof path, "%s/%s", directory, file);
    if (!cp_platform_canonical(root, directory)
        || !cp_board_workspace_open_indexed(&file_space, path, CP_BOARD_MAX_EDIT, &error)
        || !cp_board_read(file_space.data, file_space.len, NULL, &info, &error)
        || !cp_board_index_build(&board_index, &file_space, &error)
        || !cp_dsn_rules_read(&rules, project, *project_size, &error)) {
        return false;
    }
    (void)snprintf(path, sizeof path, "%s/%s.kicad_dru", directory, name);
    const size_t custom = read_file(path, text.bytes, text.size);
    cp_dsn_rules_custom(&rules, custom == 0U ? NULL : text.bytes, custom);
    const CpRouteRecordPlace place = {root, file, text.bytes, text.size};
    const CpRouteRecordState state = cp_route_record_load(&record, &place, &space, record_hash);
    if (!cp_route_own_find(&record, &board_index, &marks, &own, &error)) {
        return false;
    }
    printf("record %s own %u missing %u changed %u locked %u grouped %u doubled %u\n",
           state == CP_ROUTE_RECORD_GOOD ? "good" : cp_route_record_reason(state), own.count,
           own.lost.missing, own.lost.changed, own.lost.locked, own.lost.grouped, own.lost.doubled);
    return true;
}

static void print_uuid(CpBoardText uuid)
{
    printf("own %.*s\n", (int)uuid.len, &board_index.text[uuid.start]);
}

static int list_own(const char *directory, const char *name)
{
    char *project = memory_of((size_t)FILE_TEXT).bytes;
    size_t size = 0U;
    if (!open_project(directory, name, project, &size)) {
        return stop("board");
    }
    for (uint32_t i = 0U; i < board_index.counts.tracks; ++i) {
        if (own.tracks[i] != CP_BOARD_NONE) {
            print_uuid(board_index.tracks[i].source.uuid);
        }
    }
    for (uint32_t i = 0U; i < board_index.counts.vias; ++i) {
        if (own.vias[i] != CP_BOARD_NONE) {
            print_uuid(board_index.vias[i].source.uuid);
        }
    }
    return 0;
}

static bool is_word(const char *word, const char *name, const char **value)
{
    const size_t length = strlen(name);
    *value = strncmp(word, name, length) == 0 ? &word[length] : NULL;
    return *value != NULL;
}

/* Name the first pads of the net in the request. */
static void name_pads(uint32_t number, uint32_t count)
{
    CpRouteBoardNet *net = &requests[number].net;
    for (uint32_t i = 0U; i < board_index.counts.pads && net->pad_count < count
             && net->pad_count < (uint32_t)FILE_PADS; ++i) {
        if (board_index.pads[i].net == net->net) {
            request_pads[number][net->pad_count] = i;
            net->pad_count++;
        }
    }
    net->pads = request_pads[number];
    net->pad_count = net->pad_count < 2U ? 0U : net->pad_count;
}

/* The words are those of route_file, and "pads=COUNT". */
static uint32_t read_words(const char *const *words, size_t count, CpRoutePlanOptions *options)
{
    CpRouteBoardNet next = {0};
    const char *value = NULL;
    uint32_t pads = 0U;
    uint32_t tasks_found = 0U;
    for (size_t i = 0U; i < count && tasks_found < (uint32_t)FILE_TASKS; ++i) {
        if (is_word(words[i], "through=", &value)) {
            options->board.through_zones = *value == '1';
        } else if (is_word(words[i], "limit=", &value)) {
            options->work_limit = (uint64_t)atol(value);
        } else if (is_word(words[i], "opens=", &value)) {
            options->open_limit = (uint32_t)atol(value);
        } else if (is_word(words[i], "width=", &value)) {
            next.width = (int32_t)atol(value);
        } else if (is_word(words[i], "min=", &value)) {
            next.min_width = (int32_t)atol(value);
        } else if (is_word(words[i], "layers=", &value)) {
            next.layers = (uint32_t)atol(value);
        } else if (is_word(words[i], "no_vias=", &value)) {
            next.no_vias = *value == '1';
        } else if (is_word(words[i], "via_in_pad=", &value)) {
            next.via_in_pad = *value == '1';
        } else if (is_word(words[i], "pads=", &value)) {
            pads = (uint32_t)atol(value);
        } else if (is_word(words[i], "net=", &value)) {
            next.net = cp_board_net_find(&board_index, value);
            requests[tasks_found].net = next;
            request_names[tasks_found] = value;
            if (pads > 0U) {
                name_pads(tasks_found, pads);
            }
            tasks_found++;
        } else {
            fprintf(stderr, "unknown word %s\n", words[i]);
            exit(3);
        }
    }
    return tasks_found;
}

static void print_nets(const char *word, const bool *list)
{
    for (uint32_t i = 0U; i < board_index.net_count; ++i) {
        if (list[i]) {
            printf("%s %.*s\n", word, (int)board_index.nets[i].name.len,
                   &board_index.text[board_index.nets[i].name.start]);
        }
    }
}

static void print_plan(uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        const CpRouteTask *task = &requests[i];
        printf("answer %s state %d doubt %d missing %d by_zones %u moved %u added %d limit %d blockers %u %s\n",
               request_names[i], (int)task->answer.state, (int)task->answer.doubt,
               task->answer.missing == CP_BOARD_NONE ? -1 : (int)task->answer.missing,
               task->answer.by_zones, task->moved, (int)task->added, (int)task->limit, task->blocker_count,
               task->error.reason[0] == '\0' ? "-" : task->error.reason);
    }
    print_nets("moved", plan.moved);
    print_nets("cut", plan.cut);
    /* Each net of the board, also without a request. */
    for (uint32_t i = 0U; i < board_index.net_count; ++i) {
        const CpRouteBoardNet net = {.net = i};
        if (cp_route_board_answer(&plan.work, &net).state == CP_ROUTE_NET_COMPLETE) {
            printf("complete %.*s\n", (int)board_index.nets[i].name.len, &board_index.text[board_index.nets[i].name.start]);
        }
    }
    printf("plan new %u opens %u work %.0f\n", plan.work.copper_count, plan.opens, (double)plan.steps);
}

/* Make the preview with the new board and the new record. */
static bool save_project(const char *directory, const char *name, const char *project,
                         size_t project_size)
{
    const CpRouteMemory names = memory_of((size_t)FILE_TEXT);
    const CpRouteMemory bytes = memory_of((size_t)MANY_BYTES);
    const CpRouteMemory space = memory_of((size_t)SMALL_BYTES);
    const CpRouteMemory text = memory_of((size_t)FILE_RECORD);
    CpRouteBoardEdits edits = {ops, specs, FILE_NEW, names.bytes, names.size, 0U};
    char file[2][CP_SHEET_FILE_CAP];
    CpSink sink;
    (void)snprintf(file[0], sizeof file[0], "%s.kicad_pcb", name);
    if (!cp_route_plan_edits(&plan, &edits, &error)) {
        return false;
    }
    if (edits.count == 0U) {
        printf("no edit\n");
        return true;
    }
    const CpBatchRequest request = {&file_space, file_space.hash, &info, ops, edits.count,
                                    {project, project_size}};
    cp_board_batch_init(&file_batch, bytes.bytes, bytes.size);
    if (!cp_board_batch_plan(&file_batch, &request, &error)) {
        return false;
    }
    const bool recorded = cp_route_record_can_replace(record.state);
    if (recorded && (!cp_route_plan_record(&plan, &file_batch, file[0], &space, &next_record, &error)
                     || !cp_route_record_name(file[0], file[1]))) {
        return false;
    }
    cp_sink_buffer(&sink, text.bytes, text.size);
    if (recorded && !cp_route_record_write(&next_record, &sink)) {
        return false;
    }
    const CpBoardSaveRecord beside = {file[1], text.bytes, sink.len, record_hash};
    const CpBoardSaveRequest place = {directory, NULL, &toolchain, &file_space, &file_batch,
                                      recorded ? &beside : NULL};
    printf("edits %zu recorded %d\n", (size_t)edits.count, (int)recorded);
    return cp_board_batch_apply(&file_batch, &file_space, &info, &error)
        && cp_board_save_preview(&place, &context, &save, &error);
}

static bool apply_preview(void)
{
    char checkpoint[CP_TX_NAME_CAP];
    return cp_tx_plan(&save.current, &save.merged, &tx_plan, &error)
        && cp_copy(tx_plan.kind, sizeof tx_plan.kind, "edit")
        && cp_copy(tx_plan.preview, sizeof tx_plan.preview, save.digest)
        && cp_tx_apply(save.directory, save.staged, &tx_plan, checkpoint, &error);
}

int route_project(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "list") == 0) {
        return list_own(argv[2], argv[3]);
    }
    const bool apply = strcmp(argv[1], "apply") == 0;
    CpRoutePlanOptions options = {.board = {.new_capacity = FILE_NEW}};
    const CpRouteMemory job = memory_of((size_t)MANY_BYTES);
    const CpRoutePlanMemory memory = {
        memory_of((size_t)SMALL_BYTES), {job.bytes, job.size}, memory_of((size_t)MANY_BYTES),
        memory_of((size_t)MANY_BYTES), memory_of((size_t)MANY_BYTES), file_tracks, FILE_TRACKS,
        file_vias, FILE_VIAS};
    char *project = memory_of((size_t)FILE_TEXT).bytes;
    size_t project_size = 0U;
    toolchain.candidate_count = 1U;
    if (!open_project(argv[2], argv[3], project, &project_size)) {
        return stop("board");
    }
    const uint32_t count = read_words((const char *const *)&argv[4], (size_t)(argc - 4), &options);
    const CpRoutePlanSource source = {&board_index, &rules, &record, &own};
    if (!cp_route_plan_run(&plan, &source, &options, &memory, requests, count, &error)) {
        return stop("plan");
    }
    print_plan(count);
    if (!save_project(argv[2], argv[3], project, project_size)) {
        return stop("save");
    }
    if (apply && file_batch.count > 0U && !apply_preview()) {
        return stop("apply");
    }
    printf("done\n");
    return 0;
}
