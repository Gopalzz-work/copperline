#ifndef COPPERLINE_FINDING_STATE_H
#define COPPERLINE_FINDING_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "net_state.h"

/* The state of the connections of each finding.
 *
 * KiCad names one or two objects of a finding, and some rules say nothing about
 * the other faulty objects of the net. So a finding is the same one only if the
 * complete state of its net is the same. The state is a hash in the finding.
 *
 * A rule that is not in the list of this file gets the state of its net. Only a
 * rule that gives one finding for each faulty object, and names it, has no
 * state. A finding whose net is not sure gets a word that says why, and then it
 * is never equal to another finding. */
enum { CP_FINDINGS_MAX_ANCHORS = 262144 };

/* A net of a finding. owner is the finding, or a part after all findings. item
 * is the item of KiCad that gave the net, and level says how sure this is. */
typedef struct {
    uint32_t owner;
    uint32_t node;
    uint32_t item;
    uint32_t level;
} CpFindingAnchor;

typedef struct {
    CpNetState net;
    uint8_t modes[CP_SNAP_MAX_FINDINGS];
    bool anywhere[CP_SNAP_MAX_FINDINGS];
    /* True when two sheet files have the object. */
    bool twice[CP_SNAP_MAX_FINDINGS];
    /* The hash of the reference, or a value of the object itself. */
    uint64_t keys[CP_SNAP_MAX_FINDINGS];
    size_t key_order[CP_SNAP_MAX_FINDINGS];
    size_t key_count;
    uint64_t units[CP_SNAP_MAX_FINDINGS];
    uint8_t levels[CP_SNAP_MAX_ITEMS];
    uint32_t files[CP_SNAP_MAX_ITEMS];
    uint32_t file;
    CpFindingAnchor anchors[CP_FINDINGS_MAX_ANCHORS];
    size_t anchor_order[CP_FINDINGS_MAX_ANCHORS];
    size_t anchor_count;
    /* The findings, and then the parts. */
    uint64_t sums[2 * CP_SNAP_MAX_FINDINGS];
    uint8_t doubts[2 * CP_SNAP_MAX_FINDINGS];
    int64_t grid;
    bool active;
} CpFindingStates;

/* The snapshot has the findings, the settings, the sheets and the netlist. */
void cp_findings_start(CpFindingStates *work, const CpSnapshot *snapshot);
/* False when no finding needs a sheet file. */
bool cp_findings_need(const CpFindingStates *work);
/* The two steps for each sheet file. x has the map and the places of the file,
 * and its sheet is not used. text is the sheet file. */
void cp_findings_text(CpFindingStates *work, const char *file,
                      const char *text, size_t length);
void cp_findings_read(CpFindingStates *work, const CpNetSheet *x,
                      const char *file, bool second);
/* The file cannot be read, or it is over a limit. */
void cp_findings_lose(CpFindingStates *work);
/* Between the two steps. */
void cp_findings_join(CpFindingStates *work, const CpSnapshot *snapshot);
/* Write the states to the findings. */
void cp_findings_finish(CpFindingStates *work, CpSnapshot *snapshot);

/* Say that the net of the finding cannot be followed. */
void cp_finding_lose(CpSnapshot *snapshot, CpSnapFinding *finding);
/* True when the state is a word that says why the net is not sure. */
bool cp_finding_is_unsure(const CpSnapshot *snapshot,
                          const CpSnapFinding *finding);
/* Write the reason before the text of each such finding, as the last step. */
void cp_findings_explain(CpSnapshot *snapshot, char *buffer, size_t cap);
/* True for a text with such a reason. */
bool cp_finding_has_reason(const char *text);

#endif
