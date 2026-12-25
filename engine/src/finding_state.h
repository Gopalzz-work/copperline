#ifndef COPPERLINE_FINDING_STATE_H
#define COPPERLINE_FINDING_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "label_pairs.h"
#include "net_state.h"
#include "object_inputs.h"
#include "rule_inputs.h"

/* The state of the inputs of each finding.
 *
 * KiCad names one or two objects of a finding, and for most rules it says nothing
 * about the other faults that the same inputs can have. So a finding is the same
 * one only if each input that the rule reads is the same (rule_inputs.h). The
 * state is a hash of these inputs.
 *
 * If Copperline does not know an input or cannot read it, the state is a word that
 * says why, with the digest of all files of the project. Such a finding is the same
 * one only if no file of the project is different. */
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
    CpObjectInputs objects;
    CpLabelPairs pairs;
    const CpRuleInputs *rules[CP_SNAP_MAX_FINDINGS];
    /* True when two sheet files have the object. */
    bool twice[CP_SNAP_MAX_FINDINGS];
    /* The hash of the reference, or a value of the object itself. */
    uint64_t keys[CP_SNAP_MAX_FINDINGS];
    size_t key_order[CP_SNAP_MAX_FINDINGS];
    size_t key_count;
    /* For each part: the placed units and their definitions. */
    uint64_t units[CP_SNAP_MAX_FINDINGS];
    /* True when a unit has no definition. */
    bool unknown[CP_SNAP_MAX_FINDINGS];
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

/* The snapshot has the findings, the settings, the sheets, the netlist and the
 * digest of the files. The members objects.variables to objects.project_lost are
 * those of the project before the start. */
void cp_findings_start(CpFindingStates *work, const CpSnapshot *snapshot);
/* False when no finding needs a sheet file. */
bool cp_findings_need(const CpFindingStates *work);
/* The two steps for each sheet file, first its text. x has the map and the places
 * of the file, and its sheet is not used. */
void cp_findings_text(CpFindingStates *work, const char *file,
                      const char *text, size_t length, bool second);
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
/* True when the state is a word that says why the inputs are not sure. */
bool cp_finding_is_unsure(const CpSnapshot *snapshot,
                          const CpSnapFinding *finding);
/* True when nobody can say if the finding is the same one as another finding,
 * because its inputs are not sure and the state has no digest. */
bool cp_finding_is_lost(const CpSnapshot *snapshot,
                        const CpSnapFinding *finding);
/* Write the reason before the text of each such finding, as the last step. */
void cp_findings_explain(CpSnapshot *snapshot, char *buffer, size_t cap);

#endif
