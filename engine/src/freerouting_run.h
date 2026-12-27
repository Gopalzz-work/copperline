#ifndef COPPERLINE_FREEROUTING_RUN_H
#define COPPERLINE_FREEROUTING_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dsn_job.h"
#include "dsn_write.h"
#include "ses_check.h"
#include "ses_read.h"
#include "status.h"

/* The only version that Copperline uses. */
#define CP_FREEROUTING_VERSION "2.6.0"

typedef enum {
    /* The router ran, and the session has no safe result. See the error. */
    CP_ROUTER_FAILED = 0,
    /* The nets for the router have all connections. The router did not run.
     * copper.by_zones of the connections are true only if the zones connect. */
    CP_ROUTER_NOTHING = 1,
    /* Copperline accepted the session. The nets for the router have all
     * connections. copper.by_zones of them are true only if the zones
     * connect. copper.distances_open says that KiCad must check the distances. */
    CP_ROUTER_COMPLETE = 2,
    /* Copperline accepted the session. Some connections are still missing, some copper
     * of the session was not used (copper.outside), or KiCad will report an error
     * (copper.near_vias and copper.near_rings). */
    CP_ROUTER_PARTIAL = 3
} CpRouterOutcome;

/* program is the absolute path of the Freerouting command line program.
 * directory is an existing directory for temporary files, outside the project.
 * timeout_ms is for the complete run of the router, from 100 to
 * CP_CHILD_MAX_TIMEOUT_MS (30 minutes). The router gets a shorter limit, so that it can
 * save a part of the result. */
typedef struct {
    const char *program;
    const char *directory;
    unsigned timeout_ms;
} CpRouterRequest;

/* Memory of the caller. text holds the design file, the settings, the result
 * and the session, one after the other. log is the output of the router. */
typedef struct {
    char *text;
    size_t text_capacity;
    char *log;
    size_t log_capacity;
    CpDsnWork links;
    CpSesWork work;
    CpRouterSession session;
} CpRouterStorage;

/* router_ms is the time of the router process. engine_ms is all other time.
 * stopped is true when the router reached its own time limit and saved what it
 * had. exit_code is from the router. */
typedef struct {
    CpRouterOutcome outcome;
    CpSesResult copper;
    uint64_t router_ms;
    uint64_t engine_ms;
    int exit_code;
    bool stopped;
} CpRouterReport;

/* Route a job with Freerouting: write the design file, run the router in its
 * own process, and check its session. The arguments send each network request of
 * the router to a closed port of this computer. Copperline changes nothing outside request->directory, and it
 * removes its temporary directory. The router has its own temporary files there too.
 *
 * The caller can stop the route with cp_platform_set_interrupt. Then the router and its
 * child processes end, the directory is removed, and the error is router_stopped. While
 * the router runs, no other part can use cp_platform_set_cleanup.
 * report->copper.custom_rules says if the project has custom rules (.kicad_dru). The router and
 * Copperline do not use them, so a command must show this to the user.
 *
 * Return true for every outcome except CP_ROUTER_FAILED. Then the tracks and
 * vias in storage->session with added = true replace all tracks and vias that are
 * not locked in the job, except after CP_ROUTER_NOTHING. For a KiCad board,
 * CpDsnBoard.kept_tracks and kept_vias name the others. storage->work.open has the
 * missing connections of each net. report->copper.skipped_nets were not
 * examined. A job without a net for the router is an error. */
bool cp_freerouting_route(const CpDsnJob *job, const CpRouterRequest *request,
                          CpRouterStorage *storage, CpRouterReport *report,
                          CpError *error);

/* Write the settings file of Freerouting for a job. result is the path of its
 * result file. */
bool cp_freerouting_settings(const CpDsnJob *job, const char *result,
                             unsigned timeout_ms, CpText *out);

#endif
