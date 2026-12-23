#ifndef COPPERLINE_LAYOUT_OBLIGATION_H
#define COPPERLINE_LAYOUT_OBLIGATION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cp_limits.h"
#include "status.h"

/* A layout obligation is one measurable statement about the finished board.
 *
 * The circuit recognition adds obligations. The checkers measure them. This
 * module selects the limit, gives the state and says what blocks an approval.
 * The file holds statements, limits and decisions. It never holds a state or
 * a measured value, so an old PASS cannot come from a file.
 * layout_obligation_file.h reads and writes the file and the reports.
 * Keep docs/layout-obligations.md in step. */

enum {
    CP_OBL_MAX_OBLIGATIONS = 4096,
    CP_OBL_MAX_OBJECTS = 16384,
    CP_OBL_MAX_LIMITS = 8192,
    CP_OBL_MAX_DECISIONS = 8192,
    CP_OBL_OBJECTS_EACH = 64,
    CP_OBL_LIMITS_EACH = 8,
    CP_OBL_TEXT_CAP = 256,
    CP_OBL_PIN_CAP = 32,
    CP_OBL_ID_CAP = 48,
    CP_OBL_NUMBER_MAX = 999999,
    CP_OBL_FILE_MAX_BYTES = 8388608,
    CP_OBL_SCALE = 1000000
};

/* ---- Values ------------------------------------------------------------ */

/* Each value is an integer in millionths of the base unit of its quantity.
 * Thus a length is in nanometres, and one via is CP_OBL_SCALE. */
typedef enum {
    CP_OBL_COUNT = 0,       /* count */
    CP_OBL_LENGTH = 1,      /* mm, so the value is in nm */
    CP_OBL_AREA = 2,        /* mm2 */
    CP_OBL_RATIO = 3,       /* ratio */
    CP_OBL_INDUCTANCE = 4,  /* nH */
    CP_OBL_RESISTANCE = 5,  /* ohm, also for an impedance */
    CP_OBL_VOLTAGE = 6,     /* V */
    CP_OBL_DENSITY = 7,     /* A/mm2 */
    CP_OBL_TEMPERATURE = 8, /* degC */
    CP_OBL_QUANTITY_COUNT = 9
} CpOblQuantity;

/* A limit in plane heights is a multiple of the distance from the trace to
 * its reference plane. It applies to a length only. */
typedef enum {
    CP_OBL_ABSOLUTE = 0,
    CP_OBL_PLANE_HEIGHTS = 1
} CpOblScale;

typedef struct {
    CpOblScale scale;
    bool has_min;
    bool has_max;
    int64_t min;
    int64_t max;
} CpOblLimit;

/* ---- Rules ------------------------------------------------------------- */

typedef enum {
    CP_OBL_FAMILY_DECOUPLING = 0,
    CP_OBL_FAMILY_SWITCHING = 1,
    CP_OBL_FAMILY_OSCILLATOR = 2,
    CP_OBL_FAMILY_MATCHING = 3,
    CP_OBL_FAMILY_PAIR = 4,
    CP_OBL_FAMILY_IMPEDANCE = 5,
    CP_OBL_FAMILY_RETURN = 6,
    CP_OBL_FAMILY_STACKUP = 7,
    CP_OBL_FAMILY_CRITICAL = 8,
    CP_OBL_FAMILY_CURRENT = 9,
    CP_OBL_FAMILY_HEAT = 10,
    CP_OBL_FAMILY_PROTECTION = 11,
    CP_OBL_FAMILY_ISOLATION = 12,
    CP_OBL_FAMILY_SENSE = 13,
    CP_OBL_FAMILY_MECHANICS = 14,
    CP_OBL_FAMILY_COUNT = 15
} CpOblFamily;

/* What a checker measures. cp_obl_rule gives the name, the quantity and
 * the exact definition. A rule that permits nothing counts the violations. */
typedef enum {
    CP_OBL_DECOUPLING_PIN_DISTANCE = 0,
    CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
    CP_OBL_DECOUPLING_OWN_GROUND_VIA,
    CP_OBL_DECOUPLING_THIN_CONNECTION,
    CP_OBL_DECOUPLING_VALUE_RATIO,
    CP_OBL_DECOUPLING_VALUE_ORDER,
    CP_OBL_SWITCHING_LOOP_LENGTH,
    CP_OBL_SWITCHING_LOOP_LAYERS,
    CP_OBL_SWITCHING_NODE_AREA,
    CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
    CP_OBL_OSCILLATOR_CHIP_DISTANCE,
    CP_OBL_OSCILLATOR_OTHER_SIDE,
    CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE,
    CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
    CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE,
    CP_OBL_OSCILLATOR_GROUND_GAPS,
    CP_OBL_OSCILLATOR_SIGNALS_BENEATH,
    CP_OBL_OSCILLATOR_SIGNAL_DISTANCE,
    CP_OBL_MATCHING_GROUP_SPREAD,
    CP_OBL_MATCHING_PAIR_SKEW,
    CP_OBL_MATCHING_VIA_DIFFERENCE,
    CP_OBL_MATCHING_LAYERS,
    CP_OBL_PAIR_WIDTH,
    CP_OBL_PAIR_GAP,
    CP_OBL_PAIR_UNCOUPLED_LENGTH,
    CP_OBL_PAIR_UNPAIRED_VIAS,
    CP_OBL_PAIR_SPACING,
    CP_OBL_IMPEDANCE_SINGLE,
    CP_OBL_IMPEDANCE_DIFFERENTIAL,
    CP_OBL_IMPEDANCE_TRACE_WIDTH,
    CP_OBL_RETURN_PLANE_CROSSINGS,
    CP_OBL_RETURN_MISSING_GROUND_VIA,
    CP_OBL_RETURN_GROUND_VIA_DISTANCE,
    CP_OBL_RETURN_UNCONNECTED_COPPER,
    CP_OBL_RETURN_GROUND_SPLITS,
    CP_OBL_STACKUP_PLANE_DISTANCE,
    CP_OBL_STACKUP_ASYMMETRY,
    CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE,
    CP_OBL_CRITICAL_RESET_EDGE_DISTANCE,
    CP_OBL_CRITICAL_LAYERS,
    CP_OBL_CRITICAL_SPACING,
    CP_OBL_CRITICAL_GUARD_RING_GAPS,
    CP_OBL_CURRENT_COPPER_WIDTH,
    CP_OBL_CURRENT_VIA_COUNT,
    CP_OBL_CURRENT_VOLTAGE_DROP,
    CP_OBL_CURRENT_DENSITY,
    CP_OBL_HEAT_PAD_VIAS,
    CP_OBL_HEAT_PLANE_CONTACT,
    CP_OBL_HEAT_COPPER_AREA,
    CP_OBL_HEAT_SENSITIVE_DISTANCE,
    CP_OBL_HEAT_TEMPERATURE,
    CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
    CP_OBL_PROTECTION_PATH_ORDER,
    CP_OBL_PROTECTION_SIDE_BRANCH,
    CP_OBL_PROTECTION_TRACE_WIDTH,
    CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
    CP_OBL_PROTECTION_FILTER_COUPLING,
    CP_OBL_ISOLATION_CLEARANCE,
    CP_OBL_ISOLATION_CREEPAGE,
    CP_OBL_ISOLATION_BRIDGES,
    CP_OBL_SENSE_OFF_PAD_STARTS,
    CP_OBL_SENSE_UNPAIRED_LENGTH,
    CP_OBL_SENSE_PARTS_BETWEEN,
    CP_OBL_MECHANICS_MOVED_LOCKS,
    CP_OBL_MECHANICS_HEIGHT,
    CP_OBL_MECHANICS_COURTYARD_OVERLAPS,
    CP_OBL_MECHANICS_POLARITY,
    CP_OBL_MECHANICS_TEST_ACCESS,
    CP_OBL_RULE_COUNT
} CpOblRuleId;

typedef enum {
    CP_OBL_BOUND_MAX = 0,
    CP_OBL_BOUND_MIN = 1,
    CP_OBL_BOUND_RANGE = 2 /* A minimum, a maximum or both. */
} CpOblBound;

/* How the board can be too small for the limit. */
typedef enum {
    CP_OBL_FIT_BY_NONE = 0,
    CP_OBL_FIT_BY_EDGE = 1,  /* The distance applies to two opposite edges. */
    CP_OBL_FIT_BY_SPAN = 2,  /* The distance is between two objects. */
    CP_OBL_FIT_BY_PLANE = 3  /* The limit is the plane height itself. */
} CpOblFitBy;

/* mandatory: only an engineer can remove or relax the obligation. kicad: an
 * approval also needs a KiCad proof. board_wide: no object is necessary. */
typedef struct {
    CpOblRuleId id;
    CpOblFamily family;
    const char *name;
    CpOblQuantity quantity;
    CpOblBound bound;
    CpOblFitBy fit_by;
    bool mandatory;
    bool kicad;
    bool board_wide;
    const char *measures;
} CpOblRule;

/* Return NULL for a value outside the table. */
const CpOblRule *cp_obl_rule(CpOblRuleId id);
const CpOblRule *cp_obl_rule_find(const char *name);
const char *cp_obl_family_name(CpOblFamily family);
const char *cp_obl_unit(CpOblQuantity quantity);

/* ---- Obligations ------------------------------------------------------- */

/* Objects have the UUID that KiCad gives them. A net has no UUID in KiCad, so
 * it has its name. uuid of a pin is that of its footprint. The two symbol
 * kinds are for a circuit without a board: the footprint with this symbol in
 * the last part of its "path" is the object. */
typedef enum {
    CP_OBL_OBJECT_NET = 0,
    CP_OBL_OBJECT_PART = 1,
    CP_OBL_OBJECT_PIN = 2,
    CP_OBL_OBJECT_SYMBOL = 3,
    CP_OBL_OBJECT_SYMBOL_PIN = 4,
    CP_OBL_OBJECT_ZONE = 5,
    CP_OBL_OBJECT_TRACK = 6,
    CP_OBL_OBJECT_VIA = 7,
    CP_OBL_OBJECT_KIND_COUNT = 8
} CpOblObjectKind;

typedef enum {
    CP_OBL_ROLE_SUBJECT = 0,   /* What the rule measures, for example C12.1. */
    CP_OBL_ROLE_SERVES = 1,    /* What the subject is for, for example U3.7. */
    CP_OBL_ROLE_REFERENCE = 2, /* The return net or plane. */
    CP_OBL_ROLE_AWAY_FROM = 3, /* What the subject must stay away from. */
    CP_OBL_ROLE_COUNT = 4
} CpOblRole;

/* name is the net name, or a label for a person such as "U3.7". The label of
 * an object with a UUID does not identify it. */
typedef struct {
    CpOblObjectKind kind;
    CpOblRole role;
    char uuid[CP_UUID_CAP];
    char pin[CP_OBL_PIN_CAP];
    char name[CP_NAME_CAP];
} CpOblObject;

/* In order of precedence. A limit of the profile is never in an obligation. */
typedef enum {
    CP_OBL_SOURCE_DATASHEET = 0,
    CP_OBL_SOURCE_HANDOFF = 1,
    CP_OBL_SOURCE_CALCULATION = 2,
    CP_OBL_SOURCE_PROFILE = 3,
    CP_OBL_SOURCE_COUNT = 4
} CpOblSourceKind;

/* evidence names the document and the page, or the calculation. */
typedef struct {
    CpOblSourceKind source;
    CpOblLimit limit;
    char evidence[CP_OBL_TEXT_CAP];
} CpOblStated;

typedef enum {
    CP_OBL_ORIGIN_ENGINE = 0,
    CP_OBL_ORIGIN_AGENT = 1,
    CP_OBL_ORIGIN_HANDOFF = 2,
    CP_OBL_ORIGIN_COUNT = 3
} CpOblOrigin;

/* match says why the circuit needs the obligation. An obligation is "open"
 * without a limit: the state is then NOT CHECKED and the reply asks for one. */
typedef struct {
    CpOblRuleId rule;
    CpOblOrigin origin;
    bool mandatory; /* Adds to the rule. It cannot make a rule optional. */
    const char *statement;
    const char *match;
    const CpOblObject *objects;
    size_t object_count;
    const CpOblStated *limits;
    size_t limit_count;
} CpOblDraft;

typedef struct {
    uint32_t number; /* 14 is shown as "OB-014". */
    CpOblRuleId rule;
    CpOblOrigin origin;
    bool mandatory;
    uint64_t key; /* The rule and the objects. */
    size_t first_object;
    size_t object_count;
    size_t limits[CP_OBL_LIMITS_EACH];
    size_t limit_count;
    char statement[CP_OBL_TEXT_CAP];
    char match[CP_OBL_TEXT_CAP];
    char dispute[CP_OBL_TEXT_CAP];
    char dispute_by[CP_OBL_ID_CAP];
} CpObligation;

/* ---- Decisions --------------------------------------------------------- */

typedef enum {
    CP_OBL_DECISION_REMOVE = 0, /* The obligation does not apply. */
    CP_OBL_DECISION_WAIVE = 1,  /* A stated result is accepted. */
    CP_OBL_DECISION_ACCEPT = 2, /* The limits and their evidence are correct. */
    CP_OBL_DECISION_ADOPT = 3,  /* The project uses the layout profile. */
    CP_OBL_DECISION_COUNT = 4
} CpOblDecisionKind;

/* number is 0 for a profile. record names the signed record of the engineer.
 * A decision of a file is only a claim until cp_obl_verify proves it. A
 * waiver with has_accepted covers a value that is not worse than accepted. A
 * waiver without it covers a missing check only. */
typedef struct {
    CpOblDecisionKind kind;
    uint32_t number;
    bool proven;
    bool has_accepted;
    int64_t accepted;
    char by[CP_OBL_ID_CAP];
    char record[CP_NAME_CAP];
    char reason[CP_OBL_TEXT_CAP];
} CpOblDecision;

/* The exact content that an engineer decides on. content is the text of the
 * obligation without a dispute, or all bytes of the profile file. */
typedef struct {
    const CpOblDecision *decision;
    const char *target;
    const char *content;
    size_t content_len;
} CpOblAct;

/* Prove that an engineer signed this act. The approvals (#25) supply it.
 * Without an authority, no decision of an engineer has an effect. */
typedef struct {
    void *context;
    bool (*proves)(void *context, const CpOblAct *act);
} CpOblAuthority;

/* All obligations of one project: about 9 MB, so keep it in static storage. */
typedef struct {
    CpObligation items[CP_OBL_MAX_OBLIGATIONS];
    size_t count;
    CpOblObject objects[CP_OBL_MAX_OBJECTS];
    size_t object_count;
    CpOblStated limits[CP_OBL_MAX_LIMITS];
    size_t limit_count;
    CpOblDecision decisions[CP_OBL_MAX_DECISIONS];
    size_t decision_count;
    uint32_t next;    /* The next number. A number is never used again. */
    size_t missing;   /* Numbers below next without an obligation. */
    char profile_id[CP_OBL_ID_CAP];
    char profile_revision[CP_OBL_ID_CAP];
} CpOblSet;

struct CpLayoutProfile; /* See layout_profile.h. */

void cp_obl_init(CpOblSet *set);

/* Add one obligation. If the set has one with the same rule and objects,
 * return its number and change nothing. Thus a second recognition adds
 * nothing, and it does not bring back what an engineer removed. */
bool cp_obl_add(CpOblSet *set, const CpOblDraft *draft,
                uint32_t *number, CpError *error);
/* Answer an open obligation, or add a source that disagrees. */
bool cp_obl_state_limit(CpOblSet *set, uint32_t number,
                        const CpOblStated *stated, CpError *error);
/* An agent can dispute an obligation. It stays in force. */
bool cp_obl_dispute(CpOblSet *set, uint32_t number, const char *by,
                    const char *reason, CpError *error);
/* Record a decision. authority can be NULL. Anyone can remove an obligation
 * that is not mandatory. Each other decision needs the proof of an engineer,
 * and is refused with CP_STATUS_GATE and engineer_required without it. */
bool cp_obl_decide(CpOblSet *set, const CpOblDecision *decision,
                   const struct CpLayoutProfile *profile,
                   const CpOblAuthority *authority, CpError *error);

/* Return the position, or the number of obligations if it is not there. */
size_t cp_obl_find(const CpOblSet *set, uint32_t number);
const CpOblObject *cp_obl_object(const CpOblSet *set,
                                 const CpObligation *item,
                                 size_t index);
/* False after a valid removal. Do not measure such an obligation. */
bool cp_obl_active(const CpOblSet *set, const CpObligation *item);
/* Write "OB-014". */
bool cp_obl_id(uint32_t number, char *out, size_t cap);

/* Prove each decision again, for example after a load. Return the number of
 * decisions that have no proof. */
size_t cp_obl_verify(CpOblSet *set, const struct CpLayoutProfile *profile,
                     const CpOblAuthority *authority);

/* ---- Limits ------------------------------------------------------------ */

/* Facts of the board for one obligation. plane_height is the distance from
 * the measured trace to its reference plane. */
typedef struct {
    bool has_outline;
    int64_t width;
    int64_t height;
    bool has_plane_height;
    int64_t plane_height;
    unsigned copper_layers; /* 0 is unknown. */
} CpOblBoardFacts;

/* One source that was compared. */
typedef struct {
    CpOblSourceKind source;
    CpOblLimit limit;
    const char *evidence;
    bool used;
} CpOblView;

typedef enum {
    CP_OBL_LIMIT_FOUND = 0,
    CP_OBL_LIMIT_ASKED = 1,        /* No source has a number. */
    CP_OBL_LIMIT_CONFLICT = 2,     /* Two equal sources exclude each other. */
    CP_OBL_LIMIT_PLANE_HEIGHT = 3, /* The height of the plane is not known. */
    CP_OBL_LIMIT_OVERFLOW = 4
} CpOblLimitState;

enum {
    CP_OBL_VIEWS_MAX = 12
};

/* limit is absolute. views has all sources, also those that were not used.
 * reason is the reason of the profile for its choice. */
typedef struct {
    CpOblLimitState state;
    CpOblSourceKind source;
    CpOblLimit limit;
    bool disagree;
    const char *reason;
    CpOblView views[CP_OBL_VIEWS_MAX];
    size_t view_count;
} CpOblChoice;

/* A data sheet has priority over the handoff, a calculation and the profile,
 * in this order. Sources of one kind must all be met. */
void cp_obl_choose(const CpOblSet *set, const CpObligation *item,
                   const struct CpLayoutProfile *profile,
                   const CpOblBoardFacts *board, CpOblChoice *choice);

typedef enum {
    CP_OBL_FIT_UNKNOWN = 0,
    CP_OBL_FIT_POSSIBLE = 1,
    CP_OBL_FIT_IMPOSSIBLE = 2
} CpOblFitState;

/* needed and available are lengths. What would fit: a plane height of at most
 * plane_height_max, or a board of at least side_min in both directions. 0 is
 * no suggestion. profile_height is the plane distance of the profile when it
 * fits, and profile_needed is what the rule then needs. */
typedef struct {
    CpOblFitState state;
    int64_t needed;
    int64_t available;
    int64_t plane_height_max;
    int64_t side_min;
    int64_t profile_height;
    int64_t profile_needed;
    bool more_layers; /* A two-layer board cannot meet the limit. */
} CpOblFit;

/* Compare the limit with the board. Possible does not mean that a layout
 * exists. It means only that the outline or the stackup does not exclude it. */
void cp_obl_fit(const CpOblRule *rule, const CpOblChoice *choice,
                const struct CpLayoutProfile *profile,
                const CpOblBoardFacts *board, CpOblFit *fit);

/* ---- Results ----------------------------------------------------------- */

typedef enum {
    CP_OBL_NOT_CHECKED = 0,
    CP_OBL_PASS = 1,
    CP_OBL_FAIL = 2,
    CP_OBL_NOT_APPLICABLE = 3,
    CP_OBL_WAIVED = 4
} CpOblState;

typedef enum {
    CP_OBL_REASON_NONE = 0,
    CP_OBL_REASON_NO_MEASUREMENT,
    CP_OBL_REASON_NO_LIMIT,
    CP_OBL_REASON_LIMIT_CONFLICT,
    CP_OBL_REASON_NO_PLANE_HEIGHT,
    CP_OBL_REASON_VALUE_OVERFLOW,
    CP_OBL_REASON_OTHER_BOARD,
    CP_OBL_REASON_OBJECT_MISSING,
    CP_OBL_REASON_NOTHING_EXAMINED,
    CP_OBL_REASON_INCOMPLETE,
    CP_OBL_REASON_ESTIMATE_ONLY,
    CP_OBL_REASON_ABOVE_MAX,
    CP_OBL_REASON_BELOW_MIN,
    CP_OBL_REASON_NOT_APPLICABLE,
    CP_OBL_REASON_COUNT
} CpOblReason;

typedef enum {
    CP_OBL_PROOF_NATIVE = 0,
    CP_OBL_PROOF_KICAD = 1
} CpOblProof;

/* What a checker reports for one obligation. A zeroed measurement is a check
 * that did not run. For a rule with a maximum, value is the largest value that
 * was found. For a minimum, it is the smallest one. For a range, low and high
 * are the two ends; for the other bounds, set both to the value. */
typedef struct {
    bool ran;
    uint64_t board_hash;   /* CpBoardWorkspace.hash of the measured board. */
    size_t examined;       /* The number of items that were compared. */
    bool object_missing;   /* An object of the obligation is not there. */
    bool incomplete;       /* Items were skipped or a list was cut short. */
    bool estimate;         /* An estimate never gives PASS. */
    bool not_applicable;   /* The rule has no meaning here; give a note. */
    int64_t low;
    int64_t high;
    CpOblProof proof;
    const char *note;
} CpOblMeasurement;

/* advisory: the limit has no approval of an engineer. original is the state
 * before a waiver. */
typedef struct {
    uint32_t number;
    CpOblState state;
    CpOblState original;
    CpOblReason reason;
    bool advisory;
    bool kicad_missing;
    bool has_value;
    int64_t value;
    const char *note;
    CpOblChoice choice;
    CpOblFit fit;
} CpOblResult;

/* Give the state of one obligation. measured and board can be NULL.
 * board_hash is the hash of the current board. */
void cp_obl_judge(const CpOblSet *set, const CpObligation *item,
                  const struct CpLayoutProfile *profile,
                  const CpOblBoardFacts *board,
                  const CpOblMeasurement *measured, uint64_t board_hash,
                  CpOblResult *result);

const char *cp_obl_state_name(CpOblState state);
const char *cp_obl_reason_name(CpOblReason reason);

/* ---- Release ----------------------------------------------------------- */

typedef enum {
    CP_OBL_BLOCK_NOTHING_CHECKED = 0,
    CP_OBL_BLOCK_FAILED,
    CP_OBL_BLOCK_NOT_CHECKED,
    CP_OBL_BLOCK_RESULT_MISSING,
    CP_OBL_BLOCK_OBLIGATION_MISSING,
    CP_OBL_BLOCK_PROFILE_MISSING,
    CP_OBL_BLOCK_PROFILE_OTHER,
    CP_OBL_BLOCK_PROFILE_UNCONFIRMED,
    CP_OBL_BLOCK_PROFILE_NOT_ADOPTED,
    CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED,
    CP_OBL_BLOCK_KICAD_PROOF_MISSING,
    CP_OBL_BLOCK_DECISION_UNPROVEN,
    CP_OBL_BLOCK_COUNT
} CpOblBlock;

/* blocks has the number of items for each reason. approvable means that this
 * check does not prevent an approval. It is never an approval. */
typedef struct {
    size_t passed;
    size_t failed;
    size_t not_checked;
    size_t not_applicable;
    size_t waived;
    size_t removed;
    size_t disputed;
    bool advisory;
    bool approvable;
    size_t blocks[CP_OBL_BLOCK_COUNT];
} CpOblRelease;

/* Collect the results of all obligations. Start with a zeroed release, call
 * cp_obl_release_add one time for each active obligation in the order of
 * the set, and then cp_obl_release_end. A missing result blocks. */
void cp_obl_release_begin(CpOblRelease *release);
void cp_obl_release_add(CpOblRelease *release, const CpOblSet *set,
                        const CpOblResult *result);
void cp_obl_release_end(CpOblRelease *release, const CpOblSet *set,
                        const struct CpLayoutProfile *profile);
const char *cp_obl_block_name(CpOblBlock block);

#endif
