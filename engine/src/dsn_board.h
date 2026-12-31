#ifndef COPPERLINE_DSN_BOARD_H
#define COPPERLINE_DSN_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_index.h"
#include "dsn_job.h"
#include "dsn_rules.h"
#include "status.h"

/* Make a job for an external router from an open KiCad board:
 *
 *     cp_board_index_build(&index, &workspace, &error)
 *     cp_dsn_rules_read(&rules, project_text, project_len, &error)
 *     cp_dsn_rules_custom(&rules, custom_rules_text, custom_rules_len)
 *     cp_dsn_board_job(&index, &rules, &request, &memory, &board, &error)
 *
 * The job is accepted by cp_dsn_job_check. Its drop_outside is true: the caller
 * can set it to false to refuse a session with copper over the edge. The job never
 * permits copper that the board or the net classes forbid, but it can forbid
 * more. It does not use the custom rules (.kicad_dru), and job.custom_rules only says
 * if the project has some. It does not know the layer "Margin", the
 * openings of the solder mask and the distance between the holes of two new vias.
 * Thus always check the routed board with KiCad. */

/* The reason that the router gets a net or not. The router never gets a net
 * that has copper which it cannot connect correctly. */
typedef enum {
    CP_DSN_NET_ROUTED = 0,
    /* The request keeps this net from the router. */
    CP_DSN_NET_RESERVED = 1,
    /* The net has a line, area or text of copper that is not a track, or drawn copper
     * without a net is on one of its pads. */
    CP_DSN_NET_DRAWN = 2,
    /* A footprint connects this net to another net. */
    CP_DSN_NET_TIED = 3,
    /* A pad of the net has no position that the router can use, no copper, or copper on two
     * layers without plating. Or a locked track or via of the net is outside the board, or an
     * arc of the net is larger than half of a circle. */
    CP_DSN_NET_PAD = 4,
    /* The last net of the job: the tracks and vias without a net. */
    CP_DSN_NET_NONE = 5,
    /* A net class of the net has a tuning profile. The router has one track width
     * for all layers, so it cannot obey the widths of the profile. */
    CP_DSN_NET_TUNED = 6
} CpDsnNetUse;

typedef struct {
    /* One value for each net of the index: true keeps the net from the router.
     * NULL is no such net. */
    const bool *reserved;
    /* The copper layers for new tracks. An empty set is every copper layer that
     * the board does not call a power layer. */
    CpBoardLayerSet routed_layers;
    /* The router must keep all tracks and vias. If false, it can move or remove
     * the unlocked tracks and vias of the nets that it gets. */
    bool keep_tracks;
} CpDsnBoardRequest;

/* The caller gives the memory. It must be aligned for a pointer. The arrays of
 * the job are in it. A board with 5,000 pads needs about 6 MiB. */
typedef struct {
    void *bytes;
    size_t size;
} CpDsnMemory;

/* The nets of the job have the numbers of the index, and one more at the end.
 * The layers have the numbers of the index too. The router names a net or layer
 * with this number, so index->nets[net].name is the name of the net of a new
 * track. */
typedef struct {
    CpDsnJob job;
    /* One value for each net of the job. */
    const CpDsnNetUse *uses;
    /* The drill of each via type of the job, for the new vias. */
    const int32_t *drills;
    /* One value for each track and via of the index. true means that it stays on the
     * board: it is locked, it is an arc, its net is not for the router, the router
     * cannot make it again, or the request keeps it. A via also stays when it has more
     * than one size, two end layers and a drill, such as a back drill. The tracks and
     * vias of a complete or partial result replace all others. When the router did
     * not run (CP_ROUTER_NOTHING), remove nothing. */
    const bool *kept_tracks;
    const bool *kept_vias;
    /* The clearance that each pad of the index, or its footprint, has in the file, or 0. The
     * clearances of the job are for a router that does not know holes. When the copper around a
     * hole is narrow, the job has a larger value for a net class, a pad or an area, and it does not
     * have a smaller value of the file at all. */
    const int32_t *pad_clearances;
    /* The largest distance between a curve and the lines that KiCad uses for it: 0.005 mm, or
     * more when the board has a larger value. The shapes of the job have this margin. */
    int32_t curve_error;
    /* The object of the index for each pad, wire, via and area of the job. A via that is a pad
     * in the job has its via. */
    const CpBoardRef *pad_sources;
    const CpBoardRef *wire_sources;
    const CpBoardRef *via_sources;
    const CpBoardRef *area_sources;
    uint32_t routed_nets;
    /* Copper zones that are not in the job, such as a zone that does not connect its
     * pads. The router then connects them with tracks. */
    uint32_t left_out_zones;
    size_t memory_used;
} CpDsnBoard;

/* On an error, the board has no valid job. The function refuses a board that it
 * cannot describe completely: no closed outline, or copper on any layer that the
 * index cannot measure. It also refuses a board that needs too much work. */
bool cp_dsn_board_job(const CpBoardIndex *index, const CpDsnRules *rules,
                      const CpDsnBoardRequest *request, const CpDsnMemory *memory,
                      CpDsnBoard *board, CpError *error);

#endif
