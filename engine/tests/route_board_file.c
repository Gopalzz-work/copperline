#include "route_board_testing.h"

#include <stdlib.h>
#include <time.h>
#include "../src/board.h"

/* Route the nets of a real board file. A script compares the routed board with KiCad. */

enum {
    FILE_TRACKS = 16384,
    FILE_VIAS = 4096,
    FILE_NETS = 256,
    FILE_NEW = 16384,
    FILE_TEXT = 1048576,
    FILE_PATH = 4096,
    FILE_BLOCKS = 16,
    MANY_BYTES = 268435456
};

static CpBoardWorkspace file_space;
static CpBoardInfo info;
static CpBoardBatch file_batch;
static CpBoardOp file_ops[FILE_NEW];
static CpObjectSpec file_specs[FILE_NEW];
static CpRouteTrack file_tracks[FILE_TRACKS];
static CpRouteVia file_vias[FILE_VIAS];
static char file_text[FILE_TEXT];
static CpRouteBoardNet requests[FILE_NETS];
static const char *request_names[FILE_NETS];

static int stop(const char *where)
{
    printf("refused %s %s\n", where, error.reason);
    return 0;
}

static void *blocks[FILE_BLOCKS];
static size_t block_count;

static void free_blocks(void)
{
    while (block_count > 0U) {
        block_count--;
        free(blocks[block_count]);
    }
}

/* The memory is free at the end of the program, so that a search for lost memory has no report. */
static void *memory_of(size_t size)
{
    void *bytes = block_count < (size_t)FILE_BLOCKS ? malloc(size) : NULL;
    if (bytes == NULL) {
        fputs("no memory\n", stderr);
        exit(3);
    }
    if (block_count == 0U) {
        (void)atexit(free_blocks);
    }
    blocks[block_count] = bytes;
    block_count++;
    return bytes;
}

/* Read a file beside the board. A missing file gives NULL. */
static char *read_beside(const char *input, const char *end, size_t *size)
{
    char path[FILE_PATH];
    const char *dot = strrchr(input, '.');
    *size = 0U;
    if (dot == NULL || (size_t)(dot - input) + strlen(end) + 1U > sizeof path) {
        return NULL;
    }
    memcpy(path, input, (size_t)(dot - input));
    memcpy(&path[dot - input], end, strlen(end) + 1U);
    FILE *stream = fopen(path, "rb");
    if (stream == NULL) {
        return NULL;
    }
    char *bytes = memory_of((size_t)FILE_TEXT * 16U);
    *size = fread(bytes, 1U, (size_t)FILE_TEXT * 16U, stream);
    (void)fclose(stream);
    return bytes;
}

static bool open_file(const char *input, const char **project, size_t *project_size)
{
    size_t custom_size = 0U;
    *project = read_beside(input, ".kicad_pro", project_size);
    const char *custom = read_beside(input, ".kicad_dru", &custom_size);
    if (!cp_board_workspace_open_indexed(&file_space, input, CP_BOARD_MAX_EDIT, &error)
        || !cp_board_read(file_space.data, file_space.len, NULL, &info, &error)
        || !cp_board_index_build(&board_index, &file_space, &error)
        || !cp_dsn_rules_read(&rules, *project == NULL ? "" : *project, *project_size, &error)) {
        return false;
    }
    cp_dsn_rules_custom(&rules, custom, custom_size);
    return true;
}

static double milliseconds(clock_t from)
{
    return 1000.0 * (double)(clock() - from) / (double)CLOCKS_PER_SEC;
}

/* Apply edits to the board and make its index again. */
static bool apply(size_t count, const char *project, size_t project_size)
{
    static void *bytes;
    const CpBatchRequest request = {&file_space, file_space.hash, &info, file_ops, count,
                                    {project, project_size}};
    bytes = bytes == NULL ? memory_of(MANY_BYTES) : bytes;
    cp_board_batch_init(&file_batch, bytes, MANY_BYTES);
    return cp_board_batch_plan(&file_batch, &request, &error)
        && cp_board_batch_apply(&file_batch, &file_space, &info, &error)
        && cp_board_index_build(&board_index, &file_space, &error);
}

/* Remove all tracks and vias of a net. A locked one stays, and then the complete net stays. */
static bool strip_net(uint32_t net, const char *project, size_t project_size)
{
    static char names_of[FILE_NEW][40];
    const CpBoardNet *record = &board_index.nets[net];
    size_t count = 0U;
    for (uint32_t i = 0U; i < record->item_count && count < (size_t)FILE_NEW; ++i) {
        const CpBoardRef ref = board_index.net_items[record->first_item + i];
        CpBoardFacts facts;
        if ((ref.kind == CP_BOARD_KIND_TRACK || ref.kind == CP_BOARD_KIND_VIA)
            && cp_board_facts(&board_index, ref, &facts)
            && cp_board_text_copy(&board_index, facts.source->uuid, names_of[count],
                                  sizeof names_of[count])) {
            const CpBoardOp op = {.kind = CP_EDIT_DELETE, .uuid = names_of[count]};
            file_ops[count] = op;
            count++;
        }
    }
    return count == 0U || apply(count, project, project_size);
}

/* Choose random nets of the board with 2 to 6 pads, remove their tracks, and route them again. */
static uint32_t choose_nets(uint32_t wanted, uint32_t seed, const char *project,
                            size_t project_size)
{
    static char chosen[FILE_NETS][FILE_PATH];
    uint32_t count = 0U;
    uint64_t state = seed + 1U;
    for (uint32_t i = 0U; i < 100000U && board_index.net_count > 0U && count < wanted
             && count < (uint32_t)FILE_NETS; ++i) {
        state = state * 6364136223846793005U + 1442695040888963407U;
        const uint32_t net = (uint32_t)((state >> 33U) % board_index.net_count);
        const CpBoardNet *record = &board_index.nets[net];
        if (record->pad_count < 2U || record->pad_count > 6U || record->zone_count > 0U
            || record->track_count == 0U || record->name.len == 0U
            || !cp_board_text_copy(&board_index, record->name, chosen[count], FILE_PATH)
            || !strip_net(net, project, project_size)) {
            continue;
        }
        request_names[count] = chosen[count];
        count++;
    }
    return count;
}

static void write_board(const char *output)
{
    FILE *stream = fopen(output, "wb");
    if (stream == NULL || fwrite(file_space.data, 1U, file_space.len, stream) != file_space.len) {
        fputs("cannot write\n", stderr);
        exit(3);
    }
    (void)fclose(stream);
}

static bool save_file(const char *output, const char *project, size_t project_size)
{
    CpRouteBoardEdits edits = {file_ops, file_specs, FILE_NEW, file_text, sizeof file_text, 0U};
    if (!cp_route_board_edits(&work, &edits, &error)) {
        return false;
    }
    if (edits.count > 0U && !apply(edits.count, project, project_size)) {
        return false;
    }
    write_board(output);
    return true;
}

static bool is_word(const char *word, const char *name, const char **value)
{
    const size_t length = strlen(name);
    *value = strncmp(word, name, length) == 0 ? &word[length] : NULL;
    return *value != NULL;
}

/* Read a setting for the next nets. */
static void set_request(const char *word, CpRouteBoardNet *net)
{
    const char *value = NULL;
    if (is_word(word, "width=", &value)) {
        net->width = (int32_t)atol(value);
    } else if (is_word(word, "min=", &value)) {
        net->min_width = (int32_t)atol(value);
    } else if (is_word(word, "layers=", &value)) {
        net->layers = (uint32_t)atol(value);
    } else if (is_word(word, "no_vias=", &value)) {
        net->no_vias = *value == '1';
    } else if (is_word(word, "via_in_pad=", &value)) {
        net->via_in_pad = *value == '1';
    } else {
        fprintf(stderr, "unknown word %s\n", word);
        exit(3);
    }
}

/* The longer side of the box around the pads of a net, in millimetres. */
static double size_of(uint32_t net)
{
    int64_t low[2] = {INT64_MAX, INT64_MAX};
    int64_t high[2] = {INT64_MIN, INT64_MIN};
    for (uint32_t i = 0U; i < board_index.counts.pads; ++i) {
        const int64_t place[2] = {board_index.pads[i].position.x, board_index.pads[i].position.y};
        for (size_t k = 0U; board_index.pads[i].net == net && k < 2U; ++k) {
            low[k] = place[k] < low[k] ? place[k] : low[k];
            high[k] = place[k] > high[k] ? place[k] : high[k];
        }
    }
    if (low[0] == INT64_MAX) {
        return 0.0;
    }
    const int64_t wide = high[0] - low[0];
    const int64_t tall = high[1] - low[1];
    return (double)(wide > tall ? wide : tall) / 1e6;
}

static void route_one(const char *name, const CpRouteBoardNet *net, uint64_t limit)
{
    result = (CpRouteResult){.tracks = file_tracks, .track_capacity = FILE_TRACKS,
                             .vias = file_vias, .via_capacity = FILE_VIAS, .work_limit = limit};
    cp_error_clear(&error);
    const clock_t start = clock();
    const CpRouteOutcome outcome = cp_route_board_run(&work, net, &scratch, &result, &error);
    printf("net %s size %.1f outcome %d reason %d connections %u missing %d work %.0f ms %.2f %s\n", name,
           size_of(net->net), (int)outcome, (int)result.reason, result.connections,
           result.missing == CP_BOARD_NONE ? -1 : (int)result.missing, (double)result.work,
           milliseconds(start), outcome == CP_ROUTE_REFUSED ? error.reason : "-");
}

static void print_answers(uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        const CpRouteBoardAnswer answer = cp_route_board_answer(&work, &requests[i]);
        printf("answer %s state %d doubt %d missing %d by_zones %u\n", request_names[i],
               (int)answer.state, (int)answer.doubt,
               answer.missing == CP_BOARD_NONE ? -1 : (int)answer.missing, answer.by_zones);
    }
}

int route_file(const char *input, const char *output, const char *const *words, size_t count)
{
    const CpDsnBoardRequest job = {NULL, {{0U, 0U}}, true};
    const CpDsnMemory space = {memory_of(MANY_BYTES), MANY_BYTES};
    CpRouteBoardOptions options = {FILE_NEW, 0, 0, false};
    CpRouteBoardNet next = {0};
    const char *project = NULL;
    const char *value = NULL;
    size_t project_size = 0U;
    uint32_t nets = 0U;
    uint64_t limit = 0U;
    work_space = (CpRouteMemory){memory_of(MANY_BYTES), MANY_BYTES};
    scratch = (CpRouteMemory){memory_of(MANY_BYTES), MANY_BYTES};
    if (!open_file(input, &project, &project_size)) {
        return stop("board");
    }
    size_t first = 0U;
    for (; first < count && (is_word(words[first], "through=", &value)
                             || is_word(words[first], "limit=", &value)); ++first) {
        options.through_zones = words[first][0] == 't' ? *value == '1' : options.through_zones;
        limit = words[first][0] == 'l' ? (uint64_t)atol(value) : limit;
    }
    uint32_t local = 0U;
    if (first + 1U < count && is_word(words[first], "local=", &value)) {
        local = choose_nets((uint32_t)atol(value), (uint32_t)atol(words[first + 1U]), project,
                            project_size);
        first += 2U;
        if (first < count) {
            /* The board before the route, for a comparison. */
            write_board(words[first]);
            first++;
        }
    }
    const CpRouteBoardSource source = board_source();
    clock_t start = clock();
    if (!cp_dsn_board_job(&board_index, &rules, &job, &space, &board, &error)) {
        return stop("job");
    }
    printf("job ms %.2f\n", milliseconds(start));
    start = clock();
    if (!cp_route_board_open(&work, &source, &options, &work_space, &scratch, &error)) {
        return stop("open");
    }
    printf("open ms %.2f items %u memory %zu\n", milliseconds(start), work.item_count,
           work.memory_used);
    for (; nets < local; ++nets) {
        requests[nets].net = cp_board_net_find(&board_index, request_names[nets]);
        route_one(request_names[nets], &requests[nets], limit);
    }
    for (size_t i = first; i < count && nets < (uint32_t)FILE_NETS; ++i) {
        if (!is_word(words[i], "net=", &value)) {
            set_request(words[i], &next);
            continue;
        }
        next.net = cp_board_net_find(&board_index, value);
        requests[nets] = next;
        request_names[nets] = value;
        route_one(value, &next, limit);
        nets++;
    }
    start = clock();
    if (!cp_route_board_check(&work, &scratch, &error)) {
        print_answers(nets);
        return stop("check");
    }
    printf("check ms %.2f near_vias %u near_rings %u old_rings %u by_zones %u refill %d new %u\n",
           milliseconds(start), work.facts.near_vias, work.facts.near_rings, work.facts.old_rings,
           work.facts.by_zones, (int)work.facts.refill_zones, work.copper_count);
    print_answers(nets);
    return save_file(output, project, project_size) ? 0 : stop("edits");
}
