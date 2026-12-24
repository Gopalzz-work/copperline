#ifndef COPPERLINE_NET_MEMBERS_H
#define COPPERLINE_NET_MEMBERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "net_graph.h"
#include "snapshot.h"

/* The findings of the rules that KiCad gives one time for a net.
 *
 * KiCad names one or two objects of the net, for some rules at random. A new
 * faulty object on the same net then changes nothing in the report. So the items
 * of such a finding become all objects of the net that the rule concerns, from
 * the sheet files. Then another member of the net makes another finding.
 *
 * A rule of a sheet concerns the objects of one sheet that are connected. Names
 * with one text on a sheet count as connected. A rule of a net concerns the pins
 * on all sheets. Two nets that KiCad does not connect can be one net here, and
 * that only makes more reviews. The netlist of KiCad joins what buses connect.
 *
 * The list is for a person, and the state of the finding is what must be equal
 * (finding_state.h). A finding on a net that cannot be followed keeps the items of
 * KiCad, and its state says so. */
enum {
    /* A larger net has these members and one hash of all of them. */
    CP_MEMBERS_LISTED = 8,
    CP_MEMBER_TEXT_CAP = 160
};

typedef enum {
    /* The items of KiCad are certain. */
    CP_MEMBERS_KEEP = 0,
    CP_MEMBERS_WAIT = 1,
    CP_MEMBERS_LIST = 2,
    CP_MEMBERS_LOST = 3
} CpMembersState;

typedef struct {
    char uuid[CP_UUID_CAP];
    char text[CP_MEMBER_TEXT_CAP];
    int64_t x;
    int64_t y;
    size_t sheet;
} CpMember;

/* The members that one rule concerns on one net. sum does not depend on the
 * order of the members. next is the next group of the same net, plus one. */
typedef struct {
    size_t rule;
    size_t count;
    uint64_t sum;
    bool spread;
    CpMember members[CP_MEMBERS_LISTED];
    size_t listed;
    uint32_t next;
    /* The first finding that has this group, plus one. */
    uint32_t findings;
    /* The texts in the snapshot, after the first use. */
    bool stored;
    CpSnapText text;
    CpSnapItem items[CP_MEMBERS_LISTED + 1];
} CpMemberGroup;

typedef struct {
    CpMemberGroup groups[CP_SNAP_MAX_FINDINGS];
    size_t group_count;
    CpMembersState states[CP_SNAP_MAX_FINDINGS];
    size_t rules[CP_SNAP_MAX_FINDINGS];
    size_t finding_group[CP_SNAP_MAX_FINDINGS];
    uint32_t finding_node[CP_SNAP_MAX_FINDINGS];
    CpSnapFinding written[CP_SNAP_MAX_FINDINGS];
    uint32_t next_finding[CP_SNAP_MAX_FINDINGS];
    /* One sheet file. first is the first group of a net of the sheet, plus one. */
    uint32_t first[CP_RV_MAX_DRIVERS];
    bool pin_seen[CP_RV_MAX_PINS];
    /* All sheets, with the lines of CP_RV_WIRES. */
    CpNetGraph graph;
    uint32_t net_first[CP_GRAPH_MAX_NODES];
    bool net_wide;
    CpSnapItem items[CP_SNAP_MAX_ITEMS];
    char text[CP_RV_TEXT_CAP + 1024];
} CpNetMembers;

/* Find the findings of these rules. The snapshot has the sheets and the netlist
 * too. */
void cp_members_start(CpNetMembers *work, const CpSnapshot *snapshot);
/* True when a step needs this sheet file. The first step is for each sheet, and
 * the second one is only for the rules of a net, after cp_members_join. */
bool cp_members_need(const CpNetMembers *work, const CpSnapshot *snapshot,
                     const char *file, bool second);
/* Read the nets of one sheet file. sheet has the map of cp_rv_names_read and the
 * places of the file, and its sheet is not used. */
void cp_members_sheet(CpNetMembers *work, const CpNetSheet *sheet,
                      const char *file, bool second);
/* The file cannot be read, or it is over a limit. */
void cp_members_lose(CpNetMembers *work, const CpSnapshot *snapshot,
                     const char *file);
void cp_members_join(CpNetMembers *work, const CpSnapshot *snapshot);
/* Write the members to the findings, after cp_findings_finish. */
void cp_members_finish(CpNetMembers *work, CpSnapshot *snapshot);

/* True for a rule whose findings have the members of a net. Their texts are from
 * Copperline, so they are a part of the identity. */
bool cp_members_has_rule(const char *rule);
/* True for a rule that KiCad examines with only one object of the net, which it
 * takes at random. The finding can go away while the fault stays. */
bool cp_members_is_partial(const char *rule);

#endif
