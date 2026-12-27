/* Copperline's side of the comparison of two routers (#69). adapters/router-trial
 * starts this program. It is not part of the engine.
 *
 *   copperline-router-trial job <board> <directory> <milliseconds>
 *   copperline-router-trial check <board> <directory>
 *
 * "job" writes the design file and the settings of Freerouting. Both routers get
 * them. "check" reads the session copperline.ses of one router with the check that
 * the engine uses for Freerouting. Both print one line of JSON. "job" also writes
 * which pads are connected already, for a router without zones.
 *
 * <board> is generated:<seed>:<parts>:<layers>, or a KiCad board that
 * adapters/router-trial prepared. */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "router_trial_board.h"
#include "router_trial_kicad.h"
#include "../src/dsn_write.h"
#include "../src/freerouting_run.h"
#include "../src/ses_check.h"
#include "../src/ses_read.h"
#include "../src/text.h"

enum {
    TEXT_CAP = 16 * 1024 * 1024,
    ITEM_CAP = 200000,
    NET_CAP = 20000,
    LINK_CAP = 100000
};

static TrialJob made;
static CpDsnBoard opened;
static const CpDsnJob *board_job = &made.job;
static char text[TEXT_CAP];
static uint32_t links[LINK_CAP];
static CpSesWire wires[ITEM_CAP];
static CpSesVia vias[ITEM_CAP];
static unsigned char components[NET_CAP];
static CpSesItem items[ITEM_CAP];
static uint32_t order[ITEM_CAP];
static uint32_t open_nets[NET_CAP];
static const CpSesWork work = {items, order, ITEM_CAP, open_nets, NET_CAP, 0U};

static int stop(const char *reason, const char *message)
{
    printf("{\"ok\":false,\"reason\":\"%s\",\"message\":\"%s\"}\n", reason, message);
    return 1;
}

static bool number(const char **at, uint32_t *out)
{
    char *end = NULL;
    unsigned long value = strtoul(*at, &end, 10);
    if (end == *at || value > 1000000UL || (*end != ':' && *end != '\0')) {
        return false;
    }
    *out = (uint32_t)value;
    *at = *end == ':' ? end + 1 : end;
    return true;
}

static bool is_kicad(const char *name)
{
    return strstr(name, ".kicad_pcb") != NULL;
}

static bool make_board(const char *name, CpError *error)
{
    static const char prefix[] = "generated:";
    if (is_kicad(name)) {
        board_job = &opened.job;
        return trial_kicad_open(name, &opened, error);
    }
    TrialBoard board = {0U, 0U, 0U};
    if (strncmp(name, prefix, sizeof prefix - 1U) != 0) {
        return false;
    }
    const char *at = name + sizeof prefix - 1U;
    return (bool)(number(&at, &board.seed) && number(&at, &board.parts)
                  && number(&at, &board.layers) && *at == '\0'
                  && trial_board_make(&board, &made) && cp_dsn_job_check(board_job, error));
}

static bool save(const char *directory, const char *name, const CpText *content)
{
    char path[CP_PATH_CAP];
    FILE *file = !content->failed && cp_path_join(path, directory, name)
        ? fopen(path, "wb") : NULL;
    if (file == NULL) {
        return false;
    }
    bool wrote = fwrite(content->data, 1U, content->len, file) == content->len;
    return (bool)(fclose(file) == 0 && wrote);
}

/* The pads that are connected without a router, as cp_ses_count joined them: one
 * number for each pad, equal for connected pads. The pieces of copper of the pads
 * are first in work.items, in the order of the pads. */
static bool save_groups(const char *directory, uint32_t connections)
{
    char path[CP_PATH_CAP];
    FILE *file = cp_path_join(path, directory, "groups.json") ? fopen(path, "wb") : NULL;
    uint32_t item = 0U;
    if (file == NULL) {
        return false;
    }
    bool ok = fprintf(file, "{\"connections\":%u,\"groups\":[", (unsigned)connections) > 0;
    for (uint32_t pad = 0U; pad < board_job->pad_count; ++pad) {
        uint32_t root = item;
        for (uint32_t step = 0U; step < (uint32_t)ITEM_CAP && items[root].parent != root; ++step) {
            root = items[root].parent;
        }
        ok = (bool)(ok && items[item].kind == CP_SES_PAD
                    && fprintf(file, "%s%u", pad == 0U ? "" : ",", (unsigned)root) > 0);
        item += board_job->pads[pad].copper_count;
    }
    ok = (bool)(ok && fputs("]}\n", file) >= 0);
    return (bool)(fclose(file) == 0 && ok);
}

static int write_job(const char *directory, unsigned timeout_ms, CpError *error)
{
    const CpDsnWork memory = {links, LINK_CAP};
    CpSesResult before;
    CpText out;
    char result[CP_PATH_CAP];
    if (!cp_ses_count(board_job, &work, &before, error)) {
        return stop(error->reason, error->message);
    }
    if (!save_groups(directory, before.connections)) {
        return stop("write_failed", "The connected pads cannot be written.");
    }
    cp_text_init(&out, text, sizeof text);
    if (!cp_dsn_write(board_job, &memory, &out, error)) {
        return stop(error->reason, error->message);
    }
    if (!save(directory, "copperline.dsn", &out)) {
        return stop("write_failed", "The design file cannot be written.");
    }
    cp_text_init(&out, text, sizeof text);
    if (!cp_path_join(result, directory, "result.json")
        || !cp_freerouting_settings(board_job, result, timeout_ms, &out)
        || !save(directory, "freerouting.json", &out)) {
        return stop("write_failed", "The settings file cannot be written.");
    }
    if (board_job == &opened.job && !trial_kicad_names(directory, &opened)) {
        return stop("write_failed", "The names cannot be written.");
    }
    printf("{\"ok\":true,\"pads\":%u,\"layers\":%u,\"nets\":%u,\"skipped_nets\":%u,"
           "\"locked\":%u,\"connections\":%u}\n", (unsigned)board_job->pad_count,
           (unsigned)board_job->layer_count, (unsigned)before.nets,
           (unsigned)before.skipped_nets,
           (unsigned)(board_job->wire_count + board_job->via_count),
           (unsigned)before.connections);
    return 0;
}

static double length_mm(const CpRouterSession *session)
{
    double sum = 0.0;
    for (uint32_t i = 0U; i < session->wire_count; ++i) {
        const CpSesWire *wire = &session->wires[i];
        double x = (double)wire->ends[0].x - (double)wire->ends[1].x;
        double y = (double)wire->ends[0].y - (double)wire->ends[1].y;
        sum += wire->added ? sqrt(x * x + y * y) / 1e6 : 0.0;
    }
    return sum;
}

static double grid_um(int32_t nm)
{
    return (double)cp_dsn_grid(nm) / 10.0;
}

/* The tracks and vias that Copperline would put on the board, in the units of the
 * design file. */
static bool save_tracks(const char *directory, const CpRouterSession *session)
{
    char path[CP_PATH_CAP];
    const char *comma = "";
    double x = grid_um(board_job->origin.x);
    double y = grid_um(board_job->origin.y);
    FILE *file = cp_path_join(path, directory, "tracks.json") ? fopen(path, "wb") : NULL;
    if (file == NULL) {
        return false;
    }
    bool ok = fputs("{\"wires\":[", file) >= 0;
    for (uint32_t i = 0U; i < session->wire_count; ++i) {
        const CpSesWire *wire = &session->wires[i];
        if (wire->added) {
            ok = (bool)(ok && fprintf(file, "%s{\"net\":\"n%u\",\"layer\":\"l%u\",\"width\":%.1f,"
                "\"points\":[{\"x\":%.1f,\"y\":%.1f},{\"x\":%.1f,\"y\":%.1f}]}\n", comma,
                (unsigned)wire->net, (unsigned)wire->layer, grid_um(wire->width),
                grid_um(wire->ends[0].x) - x, y - grid_um(wire->ends[0].y),
                grid_um(wire->ends[1].x) - x, y - grid_um(wire->ends[1].y)) > 0);
            comma = ",";
        }
    }
    ok = (bool)(ok && fputs("],\"vias\":[", file) >= 0);
    comma = "";
    for (uint32_t i = 0U; i < session->via_count; ++i) {
        const CpSesVia *via = &session->vias[i];
        if (via->added) {
            ok = (bool)(ok && fprintf(file, "%s{\"net\":\"n%u\",\"stack\":\"v%u\",\"x\":%.1f,"
                "\"y\":%.1f}\n", comma, (unsigned)via->net, (unsigned)via->type,
                grid_um(via->position.x) - x, y - grid_um(via->position.y)) > 0);
            comma = ",";
        }
    }
    ok = (bool)(ok && fputs("]}\n", file) >= 0);
    return (bool)(fclose(file) == 0 && ok);
}

static int check_session(const char *directory, CpError *error)
{
    char path[CP_PATH_CAP];
    CpRouterSession session = {wires, ITEM_CAP, 0U, vias, ITEM_CAP, 0U,
                         components, sizeof components, 0U, CP_BOARD_NONE};
    CpSesResult result;
    FILE *file = cp_path_join(path, directory, "copperline.ses") ? fopen(path, "rb") : NULL;
    size_t len = file == NULL ? 0U : fread(text, 1U, sizeof text, file);
    if (file == NULL) {
        return stop("router_no_result", "The router made no session.");
    }
    bool failed = ferror(file) != 0;
    if (fclose(file) != 0 || failed || len == 0U || len == sizeof text) {
        return stop("read_failed", "The session cannot be read.");
    }
    if (!cp_ses_read(text, len, board_job, &session, error)
        || !cp_ses_check(board_job, &session, &work, &result, error)) {
        printf("{\"ok\":false,\"reason\":\"%s\",\"line\":%u,\"net\":%d}\n", error->reason,
               (unsigned)session.line,
               session.net == CP_BOARD_NONE ? -1 : (int)session.net);
        return 1;
    }
    if (!save_tracks(directory, &session)) {
        return stop("write_failed", "The accepted tracks cannot be written.");
    }
    printf("{\"ok\":true,\"connections\":%u,\"unrouted\":%u,\"by_zones\":%u,\"outside\":%u,"
           "\"tracks\":%u,\"vias\":%u,\"length_mm\":%.1f}\n", (unsigned)result.connections,
           (unsigned)result.unrouted, (unsigned)result.by_zones, (unsigned)result.outside,
           (unsigned)result.wires,
           (unsigned)result.vias, length_mm(&session));
    return 0;
}

int main(int argc, char **argv)
{
    CpError error;
    cp_error_clear(&error);
    bool job = argc == 5 && strcmp(argv[1], "job") == 0;
    if (!job && (argc != 4 || strcmp(argv[1], "check") != 0)) {
        (void)fputs("usage: copperline-router-trial job|check <board> <directory> [ms]\n", stderr);
        return 2;
    }
    if (!make_board(argv[2], &error)) {
        return stop(error.reason[0] == '\0' ? "invalid_board" : error.reason,
                    error.message[0] == '\0' ? "The board is not possible." : error.message);
    }
    unsigned long timeout_ms = job ? strtoul(argv[4], NULL, 10) : 0UL;
    if (job && (timeout_ms < 1000UL || timeout_ms > 7200000UL)) {
        return stop("invalid_timeout", "The time limit is from 1000 to 7200000 ms.");
    }
    return job ? write_job(argv[3], (unsigned)timeout_ms, &error)
               : check_session(argv[3], &error);
}
