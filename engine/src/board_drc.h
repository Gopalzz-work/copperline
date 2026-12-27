#ifndef COPPERLINE_BOARD_DRC_H
#define COPPERLINE_BOARD_DRC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_pull.h"
#include "status.h"

/* The JSON report of "kicad-cli pcb drc --severity-all --units=mm". KiCad cuts
 * each list at a fixed length and gives no message about it. See
 * docs/board-proof.md. */
enum {
    /* The two list lengths of KiCad. */
    CP_DRC_LIMIT = 199,
    CP_DRC_LONG_LIMIT = 499,
    /* All lists of KiCad together have less than 15000 findings. */
    CP_DRC_MAX_FINDINGS = 16384,
    CP_DRC_MAX_ITEMS = 65536,
    /* Checks that the catalog does not have. */
    CP_DRC_MAX_NEW_CHECKS = 16,
    CP_DRC_MAX_CHECKS = 96,
    CP_DRC_KEY_CAP = 64,
    CP_DRC_ID_BYTES = 16,
    /* A UUID as text. */
    CP_DRC_UUID_CAP = 37
};

/* The names of the canary. The rule is the last rule of each rules file that
 * Copperline gives to KiCad, and it fails for the canary footprint only. */
#define CP_DRC_CANARY_NAME "copperline_canary"
/* The rules that find a net with two net classes. See CpRulesClasses. */
#define CP_DRC_CLASSES_NAME CP_DRC_CANARY_NAME "_classes"
#define CP_DRC_PAIRS_NAME CP_DRC_CANARY_NAME "_pairs"
#define CP_DRC_CANARY_UUID "5c0bbe41-14e5-4a7e-9c1d-5a5e0fca7a1e"
/* The start of the UUID of a copied teardrop. A teardrop has no UUID in the
 * board file, so the copy gets one from its shape. */
#define CP_DRC_COPY_UUID "5c0bbe41-14e5-4b7e-"

/* The kinds of board objects that a check examines, as bits. */
enum {
    CP_DRC_OBJ_TRACK = 1,
    CP_DRC_OBJ_VIA = 2,
    CP_DRC_OBJ_PAD = 4,
    CP_DRC_OBJ_ZONE = 8,
    CP_DRC_OBJ_FOOTPRINT = 16,
    CP_DRC_OBJ_OTHER = 32,
    /* Vias and pads with a hole, and those of them with copper. */
    CP_DRC_OBJ_HOLE = 64,
    CP_DRC_OBJ_PLATED = 128
};

/* How a custom rule can hide a finding of a check. LIMIT: a weaker limit or a
 * severity. SEVERITY: only a severity, because each of these rules applies. */
typedef enum {
    CP_DRC_RULE_NONE = 0,
    CP_DRC_RULE_LIMIT = 1,
    CP_DRC_RULE_SEVERITY = 2
} CpDrcRuleUse;

/* One check of KiCad. mandatory: a finding blocks a release with each severity,
 * and the check must be on. */
typedef struct {
    const char *key;
    /* The objects that the check examines. 0: KiCad examines an object only in
     * a case that its report does not show, for example a differential pair or
     * a text on a silkscreen. */
    unsigned objects;
    bool long_list;
    bool mandatory;
    CpDrcRuleUse rule;
    /* A comparison with the schematic. */
    bool parity;
    /* KiCad does this check only if a custom rule has this constraint, or
     * NULL. */
    const char *constraint;
} CpDrcCheck;

size_t cp_drc_check_count(void);
const CpDrcCheck *cp_drc_check_at(size_t index);
/* Return cp_drc_check_count() for an unknown key. */
size_t cp_drc_check_find(const char *key);

typedef enum {
    CP_DRC_ERROR = 0,
    CP_DRC_WARNING = 1
} CpDrcSeverity;

/* A part of the report text. */
typedef struct {
    const char *text;
    size_t len;
} CpDrcText;

/* One object of a finding: its UUID, or a digest of its text and position when
 * the board file has no UUID for it. */
typedef struct {
    unsigned char id[CP_DRC_ID_BYTES];
    bool has_uuid;
} CpDrcItem;

typedef struct {
    /* An index below cp_drc_check_count(), or this count and an index of
     * new_keys in the report. */
    size_t check;
    CpDrcSeverity severity;
    /* A person excluded this finding in KiCad. */
    bool excluded;
    /* One of the objects is the canary footprint, or a rule of Copperline found
     * it. It is not a finding of the board. */
    bool canary;
    /* A weaker rule or a local value hides this finding in KiCad. */
    bool hidden;
    size_t first_item;
    size_t item_count;
    /* The JSON strings and numbers of the report, not decoded. */
    CpDrcText description;
    /* The text that a person gave for the exclusion. */
    CpDrcText comment;
    CpDrcText x;
    CpDrcText y;
} CpDrcFinding;

/* The findings point into the text of the report, so the text must stay. */
typedef struct {
    CpDrcFinding findings[CP_DRC_MAX_FINDINGS];
    size_t count;
    CpDrcItem items[CP_DRC_MAX_ITEMS];
    size_t item_count;
    char new_keys[CP_DRC_MAX_NEW_CHECKS][CP_DRC_KEY_CAP];
    size_t new_count;
    /* For each check: the length of its list in the report, with the findings
     * of the canary, and if KiCad ignores the check. */
    size_t listed[CP_DRC_MAX_CHECKS];
    bool ignored[CP_DRC_MAX_CHECKS];
    /* The canary rule and the comparison with the schematic did their work. */
    bool rule_fired;
    bool parity_fired;
    /* A net has two net classes, and KiCad uses the smaller limit. */
    bool classes_fired;
    /* The gap of a differential pair replaces the clearance of a net class. */
    bool pairs_fired;
} CpDrcReport;

typedef struct {
    CpJsonPull pull;
    size_t order[CP_DRC_MAX_ITEMS];
    CpDrcItem items[CP_DRC_MAX_ITEMS];
} CpDrcWork;

/* What the report must say about itself. source is the name of the board file
 * without its directory. */
typedef struct {
    const char *source;
    const char *version;
} CpDrcExpected;

/* Read a complete report. A report for another board or release, with another
 * unit, without all severities, or with an unknown member is refused. */
bool cp_drc_read(const char *text, size_t length, const CpDrcExpected *expected,
                 CpDrcReport *report, CpDrcWork *work, CpError *error);
/* The key of a check of this report. */
const char *cp_drc_key(const CpDrcReport *report, size_t check);
/* The length at which KiCad cuts the list of this check. */
size_t cp_drc_limit(size_t check);
/* True when KiCad possibly cut the list of this check. */
bool cp_drc_cut(const CpDrcReport *report, size_t check);
/* True for a check that a release needs. An unknown check is one. */
bool cp_drc_mandatory(size_t check);
/* True when the finding blocks a release. Each excluded finding does, because
 * KiCad then reports the severity of the project, not that of the rule. */
bool cp_drc_blocks(const CpDrcFinding *finding);

/* The order of two findings by check and objects. 0 is the same defect. The
 * text has an effect only for a finding without objects. */
int cp_drc_order(const CpDrcReport *left_report, const CpDrcFinding *left,
                 const CpDrcReport *right_report, const CpDrcFinding *right);

/* The order of the texts of two findings. */
int cp_drc_text_order(const CpDrcFinding *left, const CpDrcFinding *right);

/* Convert a UUID text to its 16 bytes. */
bool cp_drc_uuid(const char *text, unsigned char out[CP_DRC_ID_BYTES]);

#endif
