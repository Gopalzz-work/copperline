#ifndef COPPERLINE_NET_MEMBERS_H
#define COPPERLINE_NET_MEMBERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "drawings_map.h"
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
 * A finding on a net that cannot be followed keeps the items of KiCad. Its text
 * says so, and it is never equal to another finding. */
enum {
    /* A larger net has these members and one hash of all of them. */
    CP_MEMBERS_LISTED = 8,
    CP_MEMBER_TEXT_CAP = 160,
    CP_MEMBERS_MAX_NODES = 524288,
    CP_MEMBERS_MAX_NAMES = 524288,
    CP_MEMBERS_MAX_SPOTS = (2 * CP_RV_MAX_ITEMS) + CP_RV_MAX_PINS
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
    /* The texts in the snapshot, after the first use. */
    bool stored;
    CpSnapText text;
    CpSnapItem items[CP_MEMBERS_LISTED + 1];
} CpMemberGroup;

/* A place where an object connects. node is as in cp_rv_group. */
typedef struct {
    int64_t x;
    int64_t y;
    size_t node;
} CpMemberSpot;

typedef struct {
    uint64_t hash;
    uint32_t node;
} CpMemberName;

typedef struct {
    CpMemberGroup groups[CP_SNAP_MAX_FINDINGS];
    size_t group_count;
    CpMembersState states[CP_SNAP_MAX_FINDINGS];
    size_t rules[CP_SNAP_MAX_FINDINGS];
    size_t finding_group[CP_SNAP_MAX_FINDINGS];
    uint32_t finding_node[CP_SNAP_MAX_FINDINGS];
    /* One sheet file. first is the first group of a net of the sheet, plus one,
     * and compact numbers its nets from one. */
    CpMemberSpot spots[CP_MEMBERS_MAX_SPOTS];
    size_t spot_order[CP_MEMBERS_MAX_SPOTS];
    size_t spot_count;
    uint32_t first[CP_RV_MAX_DRIVERS];
    uint32_t compact[CP_RV_MAX_DRIVERS];
    size_t compact_count;
    size_t use_of[CP_RV_MAX_ITEMS];
    bool pin_seen[CP_RV_MAX_PINS];
    /* All sheets. A node is a net of the netlist, or a net of one sheet. */
    uint32_t above[CP_MEMBERS_MAX_NODES];
    uint32_t net_first[CP_MEMBERS_MAX_NODES];
    size_t node_count;
    size_t base[CP_SNAP_MAX_SHEETS];
    CpMemberName names[CP_MEMBERS_MAX_NAMES];
    size_t name_order[CP_MEMBERS_MAX_NAMES];
    size_t name_count;
    size_t component_order[CP_SNAP_MAX_COMPONENTS];
    size_t pin_order[CP_SNAP_MAX_PINS];
    bool net_wide;
    bool net_lost;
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
/* Read the nets of one sheet file. map is from cp_rv_names_read. */
void cp_members_sheet(CpNetMembers *work, const CpSnapshot *snapshot,
                      const CpRvMap *map, const char *file, bool second);
/* The file cannot be read, or it is over a limit. */
void cp_members_lose(CpNetMembers *work, const CpSnapshot *snapshot,
                     const char *file);
void cp_members_join(CpNetMembers *work, const CpSnapshot *snapshot);
/* Write the members to the findings. */
void cp_members_finish(CpNetMembers *work, CpSnapshot *snapshot);

/* True for a rule whose findings have the members of a net. Their texts are from
 * Copperline, so they are a part of the identity. */
bool cp_members_has_rule(const char *rule);
/* True for a rule that KiCad examines with only one object of the net, which it
 * takes at random. The finding can go away while the fault stays. */
bool cp_members_is_partial(const char *rule);
/* True for the text of a finding on a net that cannot be followed. */
bool cp_members_is_lost(const char *text);

#endif
