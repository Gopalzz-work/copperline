#ifndef COPPERLINE_MEASURE_KICAD_H
#define COPPERLINE_MEASURE_KICAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "../src/board.h"
#include "../src/board_drc.h"
#include "../src/measure.h"

/* Paired runs of Copperline and KiCad (#58, C7): see measure_kicad_tool.c.
 *
 * A check is one rule for one object of the board: a net, two or three nets, two sides of an
 * isolation, or a part. It has up to three limits near the native value. Both programs must
 * accept the limit MK_PASS, and refuse MK_LOW (a minimum just above the value) and MK_HIGH (a
 * maximum just below it). KiCad uses only the last custom rule that matches an object, so each
 * run of KiCad has one limit of each check. A run is a round. MK_READ is a limit of 0, which
 * makes KiCad write its own value: it explains the known differences of the uncoupled length. */

enum {
    MK_CHECKS = 8192,
    MK_NETS_EACH = 3,
    MK_ROUNDS = 6,
    MK_NO_ROUND = MK_ROUNDS,
    MK_FINDINGS = 16384,
    MK_GROOVE = 500000, /* The smallest groove width of the project, in nanometres. */
    MK_LAMINATE = 1500000, /* Between the outer copper layers of a generated board. */
    MK_NOTE_CAP = CP_MEASURE_NOTE_CAP
};

typedef enum {
    MK_PASS = 0,
    MK_LOW = 1,
    MK_HIGH = 2,
    MK_READ = 3,
    MK_SIDES = 4
} MkSide;

/* nets has the subject nets. For an isolation, they are the two reference nets, and barrier is
 * its number in the names of the nets. part is the subject of a check of the courtyards, or
 * CP_BOARD_NONE for the complete board. used is false for a side that has no limit. */
typedef struct {
    CpOblRuleId rule;
    uint32_t nets[MK_NETS_EACH];
    uint32_t net_count;
    uint32_t part;
    unsigned barrier;
    bool has_value;
    int64_t low;
    int64_t high;
    int64_t error;
    int64_t least; /* The smallest number of vias of a group. */
    bool used[MK_SIDES];
    CpOblLimit limits[MK_SIDES];
    CpOblState states[MK_SIDES];
    CpOblReason reasons[MK_SIDES];
    CpBoardRef places[2]; /* The objects at the first place of the native result. */
    char note[MK_NOTE_CAP];
} MkCheck;

/* The open board and its checks. */
typedef struct {
    CpBoardWorkspace workspace;
    CpBoardInfo info;
    CpBoardIndex index;
    CpMeasure measure;
    CpOblSet set;
    MkCheck checks[MK_CHECKS];
    uint32_t count;
    uint32_t ground; /* The net GND, or CP_BOARD_NONE. */
} MkBoard;

/* One finding of KiCad. check is the number of the check whose rule it names, or
 * CP_BOARD_NONE. The objects are the first two, or have no kind. */
typedef struct {
    unsigned round;
    size_t type; /* cp_drc_check_find */
    uint32_t check;
    CpBoardRef objects[2];
    uint32_t nets[2];
    char text[MK_NOTE_CAP];
} MkFinding;

typedef struct {
    MkFinding items[MK_FINDINGS];
    uint32_t count;
} MkFindings;

/* Open the board and make a list of all checks with their native results. */
bool mk_open(MkBoard *board, const char *path);
/* The round that has this limit, or MK_NO_ROUND. */
unsigned mk_round(CpOblRuleId rule, MkSide side);
/* Write the custom rules of a round. Return false if the round has no rule. */
bool mk_write_rules(const MkBoard *board, unsigned round, FILE *out);
/* The name of the rule at the end of the file. It shows that KiCad compiled all rules. */
#define MK_CANARY "mkcanary"

/* Why KiCad and Copperline can have two verdicts. docs/layout-measurements.md has each of them
 * in its list of the known differences. */
typedef enum {
    MK_WHY_DEFECT = 0, /* No known reason: the test fails. */
    MK_WHY_FAN_OUT,
    MK_WHY_NOT_PARALLEL,
    MK_WHY_START,
    MK_WHY_CORNER,
    MK_WHY_TRACK,
    MK_WHY_BRANCH,
    MK_WHY_ZONES,
    MK_WHY_LAYERS,
    MK_WHY_EDGE,
    MK_WHY_ARC,
    MK_WHY_TOUCH,
    MK_WHY_SMALL,
    MK_WHY_ROUND,
    MK_WHY_OTHER_NET,
    MK_WHY_COUNT
} MkWhy;

/* Parts that run beside each other by the definition of CP_OBL_PAIR_GAP, and that KiCad does not
 * count: their length, and their smallest and largest gap. */
typedef struct {
    double length;
    double low;
    double high;
} MkMissed;

/* The length where KiCad takes the two lines of a pair as coupled, and where the definition of
 * CP_OBL_PAIR_GAP does. This is a separate calculation for tracks that do not touch each other:
 * each track of one line with each track of the other one. */
typedef struct {
    double lines[2];  /* The length of each line. */
    double kicad;     /* The sum for KiCad. */
    double arcs;      /* The part of it that KiCad does not count if it loses the arcs. */
    double native[2]; /* The sum for the definition, on each line. Arcs count as in KiCad. */
    double starts[2]; /* Its parts from two pads or two vias to the first bend. */
    MkMissed angled;  /* The angle between the lines is too large for KiCad. */
    MkMissed hidden;  /* Other copper is on the shortest line between the parts. */
} MkAccount;

void mk_pair_account(const MkBoard *board, const uint32_t nets[2], MkAccount *account);
/* The object with an end of the track in it: a pad (1), a via (2), both (3) or none (0). */
unsigned mk_ends_in(const MkBoard *board, const CpBoardSegment *track, uint32_t part);

/* One of the two objects is an arc, and the other one is an arc, a via or a round pad. The distance
 * of KiCad is then not always the smallest one: see measure_kicad_arc.c. It explains why KiCad
 * accepts the limit. */
bool mk_other_arc(const MkBoard *board, const MkCheck *check);
/* Two objects of the net only just touch, or almost, on the layer that the text of KiCad names,
 * and wider copper connects them too. KiCad then has a narrow connection there. width is the one
 * that it gives. Its lines for curves are outside of the copper. */
bool mk_only_touch(const MkBoard *board, uint32_t net, const char *text, double width);
/* KiCad can name an object of this net for a narrow place in the copper of another net, because the hole of a via is
 * near it. This object has no copper on the layer that the text of KiCad names. */
bool mk_is_elsewhere(const MkBoard *board, const MkFinding *finding, uint32_t net);
/* The narrowest copper is where the edge of a pad goes into other copper, and KiCad finds nothing.
 * MK_WHY_SMALL: the pad is smaller than the limit. KiCad has a narrow connection only between two
 * pieces of copper that are larger than the limit in x and in y, from both corners: see
 * isSubstantial in drc_test_provider_connection_width.cpp. MK_WHY_ROUND: the lines of KiCad are
 * outside of the round edges, so the copper is wider there. */
MkWhy mk_why_neck(const MkBoard *board, const MkCheck *check);

/* Separate calculations of a native value: see measure_kicad_value.c. A known difference has a name
 * only if they agree with it.
 *
 * The distance between the two objects of the check, seen from above. */
bool mk_gap_agrees(const MkBoard *board, const MkCheck *check);
/* The tracks with at least the width of the check connect the same pads as all tracks, and wider ones
 * connect less. */
bool mk_width_agrees(const MkBoard *board, const MkCheck *check);
/* The shortest way between the two objects on the two faces of a board with this thickness, and over
 * the edge. */
bool mk_edge_agrees(const MkBoard *board, const MkCheck *check, double thickness);

const char *mk_why_name(MkWhy why);
/* The verdict of KiCad for this limit. */
bool mk_violated(const MkBoard *board, const MkFindings *findings, uint32_t check, MkSide side);
/* The reason of a difference. */
MkWhy mk_why(const MkBoard *board, const MkFindings *findings, uint32_t check, MkSide side);

/* Write a generated board. Return false for an unknown name. */
bool mk_make_board(const char *name, const char *path, uint32_t seed);
/* The results of the board that KiCad filled are also right without a fill, or not checked (measure_kicad_fills.c). other is
 * the path for the boards without a fill. Return 0 or 1 for the program. */
int mk_compare_fills(const char *path, const char *other);

#endif
