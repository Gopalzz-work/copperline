#ifndef COPPERLINE_BOARD_PROOF_H
#define COPPERLINE_BOARD_PROOF_H

#include <stdbool.h>
#include <stddef.h>
#include "board.h"
#include "board_drc.h"
#include "board_proof_copy.h"
#include "board_proof_env.h"
#include "board_rules.h"
#include "cp_limits.h"
#include "json_pull.h"
#include "sha256.h"
#include "sink.h"
#include "status.h"

/* The judge of the design rules checks of KiCad. It never says that a check
 * passed if the check did not run, examined nothing or has an incomplete list.
 * See docs/board-proof.md. */
enum {
    CP_PROOF_MAX_FINDINGS = 3 * CP_DRC_MAX_FINDINGS,
    CP_PROOF_MAX_PROBLEMS = 4 * CP_DRC_MAX_CHECKS,
    /* The checks of the saved report, and the new ones of the two others. */
    CP_PROOF_MAX_CHECKS = CP_DRC_MAX_CHECKS + 2 * CP_DRC_MAX_NEW_CHECKS,
    /* The board, the project, the rules, the library table, the drawing sheet and
     * the sheets. */
    CP_PROOF_MAX_FILES = CP_MAX_SHEETS + 5
};

/* One file of the project. hash is "" for a file that does not exist: a rules
 * file that appears during the proof changes the project too. */
typedef struct {
    char name[CP_SHEET_FILE_CAP];
    char hash[CP_SHA256_CAP];
} CpProofFile;

typedef struct {
    /* The canonical directory of the project. */
    char root[CP_PATH_CAP];
    CpProofFile items[CP_PROOF_MAX_FILES];
    size_t count;
    /* The file that caused an error, or "". */
    char refused[CP_SHEET_FILE_CAP];
} CpProofFiles;

typedef enum {
    CP_PROOF_PASS = 0,
    CP_PROOF_NOT_CHECKED = 1,
    CP_PROOF_FAIL = 2
} CpProofVerdict;

/* The project file. */
typedef struct {
    /* The project file has the severity "ignore" for this check. A check that
     * KiCad ignores by default and that the project does not name is not here. */
    bool ignored[CP_DRC_MAX_CHECKS];
    /* Two objects can have the clearance 0. */
    bool zero_clearance;
    /* A net class has a tuning profile. */
    bool tuning_profile;
    /* The same, and the project has a profile for differential pairs. It has one
     * gap for each layer. */
    bool pair_profile;
    /* A net class has a microvia diameter below the minimum of the board. KiCad
     * then uses the smaller value. */
    bool small_microvia;
    /* The clearance to the board edge or to the silkscreen is below 0, so KiCad
     * does not do the check. */
    bool edge_off;
    bool silk_off;
    /* The minimum clearances of copper to the board edge and of the silkscreen
     * in nanometres. */
    int64_t edge;
    int64_t silk;
    /* The minimum clearance of copper to an opening of the solder mask. */
    int64_t mask;
    /* A variable of the project can use the place of the board file. */
    bool place_text;
    /* A footprint that is not equal to that of its library is an error. */
    bool library_error;
    CpRulesClasses classes;
} CpProofProject;

/* The stricter checks that a board needs. See docs/board-proof.md. */
typedef struct {
    bool limits;
    bool strictest;
    /* The checks whose strictest limit Copperline cannot prove for this board,
     * also when all reports are complete. */
    bool open[CP_DRC_MAX_CHECKS];
    /* A profile replaces the width and clearance limits of a class. KiCad turns
     * these limits off when the check of the profiles is ignored. */
    bool tuning_profile;
} CpProofNeeds;

/* The reports of one board. limits and strictest are NULL if they did not
 * run. */
typedef struct {
    const CpDrcReport *saved;
    const CpDrcReport *limits;
    const CpDrcReport *strictest;
    CpProofNeeds needs;
} CpProofReports;

/* The number of objects on the board. */
typedef struct {
    size_t tracks;
    size_t vias;
    size_t pads;
    size_t zones;
    size_t footprints;
    size_t others;
    /* Vias and pads with a hole, and those of them with copper. */
    size_t holes;
    size_t plated;
    /* Pads with copper, and filled areas. */
    size_t copper_pads;
    size_t fills;
} CpProofObjects;

typedef struct {
    /* The file names in the result, without a directory. rules is "" if the
     * board has no custom rules. */
    const char *board_name;
    const char *rules_name;
    const char *version;
    CpProofReports reports;
    const CpRules *rules;
    const CpRulesFacts *facts;
    /* The facts of the board that KiCad saved after it filled the zones. */
    const CpProofCopyFacts *copy;
    /* The variables of the environment that texts use, or NULL. */
    const CpProofVariables *variables;
    CpProofObjects objects;
    CpProofProject project;
    /* An earlier state of the board, or saved is NULL. It has an effect on the
     * comparison only, not on the verdict. */
    CpProofReports baseline;
    /* The files that KiCad examined, or NULL. */
    const CpProofFiles *files;
} CpProofInput;

typedef enum {
    CP_PROOF_NO_COMPARISON = 0,
    CP_PROOF_SAME = 1,
    /* The same check and objects, with another text, for example another
     * distance. */
    CP_PROOF_CHANGED = 2,
    CP_PROOF_NEW = 3,
    CP_PROOF_RESOLVED = 4,
    /* One of the two lists is not complete. */
    CP_PROOF_UNKNOWN = 5
} CpProofChange;

typedef struct {
    const CpDrcReport *report;
    const CpDrcFinding *finding;
    /* Only a stricter check found it: a weaker rule, a local clearance or a
     * severity hides it in KiCad. */
    bool hidden;
    CpProofChange change;
} CpProofFinding;

typedef struct {
    CpProofFinding items[CP_PROOF_MAX_FINDINGS];
    size_t count;
} CpProofList;

typedef enum {
    CP_PROOF_CHECK_PASSED = 0,
    CP_PROOF_CHECK_WARNED = 1,
    CP_PROOF_CHECK_FAILED = 2,
    CP_PROOF_CHECK_IGNORED = 3,
    CP_PROOF_CHECK_NO_OBJECTS = 4,
    /* No custom rule starts this check. */
    CP_PROOF_CHECK_NO_RULE = 5,
    /* KiCad found nothing and does not say if it examined an object. */
    CP_PROOF_CHECK_UNPROVEN = 6,
    CP_PROOF_CHECK_NOT_CHECKED = 7
} CpProofCheckState;

/* What the report shows about the objects of one check. The state of a check can
 * be "failed" or "warned" although a part of the board was not examined, so this
 * value is separate. Only the first three values after 0 say that no object is
 * left out. */
typedef enum {
    CP_PROOF_EXTENT_UNKNOWN = 0,
    /* KiCad examined each object. */
    CP_PROOF_EXTENT_ALL,
    /* The board has no object for the check, or no rule starts it. */
    CP_PROOF_EXTENT_NO_OBJECTS,
    CP_PROOF_EXTENT_NO_RULE,
    CP_PROOF_EXTENT_IGNORED,
    CP_PROOF_EXTENT_CUT,
    /* A check did not run, or its strictest limit is not proven. */
    CP_PROOF_EXTENT_NOT_PROVEN,
    /* KiCad leaves out objects of this board, for example slots. */
    CP_PROOF_EXTENT_LEFT_OUT,
    /* KiCad does not say if it examined an object. */
    CP_PROOF_EXTENT_SILENT,
    /* KiCad did not find the library of a footprint, or it does not say so. */
    CP_PROOF_EXTENT_LIBRARY,
    /* Copperline does not know the check. */
    CP_PROOF_EXTENT_NEW_CHECK
} CpProofExtent;

typedef enum {
    CP_PROOF_RULES_NOT_LOADED = 0,
    CP_PROOF_MANDATORY_IGNORED,
    CP_PROOF_VIOLATIONS,
    CP_PROOF_EXCLUDED,
    CP_PROOF_HIDDEN,
    CP_PROOF_LIST_CUT,
    CP_PROOF_NOTHING_TO_CHECK,
    CP_PROOF_PARITY_NOT_RUN,
    CP_PROOF_RULES_NOT_UNDERSTOOD,
    CP_PROOF_RULE_ORDER,
    CP_PROOF_STRICTER_NOT_RUN,
    CP_PROOF_STRICTER_NOT_LOADED,
    CP_PROOF_FILLS_NOT_COPIED,
    CP_PROOF_ZONE_RULES,
    CP_PROOF_ZERO_CLEARANCE,
    CP_PROOF_TUNING_PROFILE,
    CP_PROOF_CLASS_PRIORITY,
    CP_PROOF_MICROVIA_SIZE,
    CP_PROOF_PAIR_CLEARANCE,
    CP_PROOF_NEGATIVE_CLEARANCE,
    CP_PROOF_NOT_EXAMINED,
    CP_PROOF_PLACE_TEXT,
    CP_PROOF_FONT_TEXT,
    CP_PROOF_VARIANT_TEXT,
    CP_PROOF_ENVIRONMENT_VARIABLE,
    CP_PROOF_LIBRARY_MISSING,
    CP_PROOF_UNKNOWN_CHECK
} CpProofCode;

/* One reason against a pass. subject is a check key, a constraint type, a file
 * name, the name of a variable or "". count and limit are 0 if they have no meaning. */
typedef struct {
    CpProofCode code;
    CpProofVerdict verdict;
    const char *subject;
    size_t count;
    size_t limit;
} CpProofProblem;

/* key is in the catalog or in a report. */
typedef struct {
    const char *key;
    CpProofExtent extent;
} CpProofExamined;

typedef struct {
    CpProofVerdict verdict;
    CpProofProblem problems[CP_PROOF_MAX_PROBLEMS];
    size_t problem_count;
    /* For each check of the saved report. */
    CpProofCheckState states[CP_DRC_MAX_CHECKS];
    size_t check_count;
    /* Each check of each report one time, also a new check that only a stricter
     * report has. The first ones are those of the saved report. */
    CpProofExamined examined[CP_PROOF_MAX_CHECKS];
    size_t examined_count;
    CpProofList findings;
    /* The findings of the earlier state, when there is one. */
    CpProofList earlier;
    size_t changes[CP_PROOF_UNKNOWN + 1];
    bool compared;
    /* False if one part of the comparison is not known. */
    bool comparison_complete;
    size_t order[CP_PROOF_MAX_FINDINGS];
    CpProofFinding scratch[CP_PROOF_MAX_FINDINGS];
} CpProofResult;

/* copy has the facts of the board that KiCad saved after it filled the zones. */
CpProofNeeds cp_proof_needs(const CpRules *rules, const CpRulesFacts *facts,
                            const CpProofCopyFacts *copy,
                            const CpProofProject *project);
/* The check of the tuning profiles. Its severity is that of their rules. */
#define CP_PROOF_TUNING_CHECK "tuning_profile_track_geometries"
/* The constraint type of the gap in a differential pair. */
#define CP_PROOF_PAIR_GAP "diff_pair_gap"
/* Count the objects of a board that cp_board_read accepted. */
CpProofObjects cp_proof_objects(const CpBoardInfo *info,
                                const CpProofCopyFacts *copy);
/* Read the project file (.kicad_pro). */
bool cp_proof_project_read(const char *text, size_t len, CpJsonPull *pull,
                           CpProofProject *project, CpError *error);
/* The drawing sheet file (.kicad_wks) of the board, relative to the project, or
 * "" if the project has none of its own. KiCad looks for text variables without
 * a value in it. False for a file in another directory. */
bool cp_proof_project_drawing_sheet(const char *text, size_t len,
                                    CpJsonPull *pull,
                                    char file[CP_SHEET_FILE_CAP],
                                    CpError *error);
/* KiCad can have more top-level sheets than the root sheet. Copperline does not
 * read them, so a comparison with the schematic would not have their parts. True
 * if the project has only this one. */
bool cp_proof_project_root_only(const char *text, size_t len, CpJsonPull *pull,
                                const char *file, CpError *error);
void cp_proof_judge(const CpProofInput *input, CpProofResult *result);
/* CP_PROOF_EXTENT_UNKNOWN for a check that no report of this proof has. */
CpProofExtent cp_proof_extent(const CpProofResult *result, const char *key);
/* No object of the check is left out. False for an unknown value. */
bool cp_proof_extent_full(CpProofExtent extent);
/* A check that the problem is about has no full extent. False shows that the
 * problem is a gap that no check shows. */
bool cp_proof_explained(const CpProofResult *result, const CpProofProblem *problem);
/* The name of a code in the JSON result, for example "list_cut". */
const char *cp_proof_code_name(CpProofCode code);
/* What the code means and how to correct the project. */
const char *cp_proof_code_message(CpProofCode code);
const char *cp_proof_verdict_name(CpProofVerdict verdict);
const char *cp_proof_state_name(CpProofCheckState state);
const char *cp_proof_change_name(CpProofChange change);
/* The UUID of an object. False if the board file has none for it. */
bool cp_proof_uuid(const CpDrcItem *item, char text[CP_DRC_UUID_CAP]);

/* The parts of the judge. */

/* A clearance rule does not match the copies of the filled areas. KiCad keeps the
 * distance of a rule for clearance when it fills the zones, so only a weaker rule
 * can hide it. It does not do this for physical_clearance and one net. */
bool cp_proof_zone_rules(const CpRulesFacts *facts, const CpProofCopyFacts *copy);
/* Something can hide the limit of a rule of this type, and its condition possibly
 * has another result on the board of the stricter checks. */
bool cp_proof_moved_rule(const CpRulesFacts *facts, const CpProofCopyFacts *copy,
                         size_t type);
/* A rule of this constraint type changes the limits of the check. */
bool cp_proof_type_limits(const char *type, const char *check);
/* A rule has a constraint of this type. */
bool cp_proof_uses_type(const CpRules *rules, const char *type);
/* The number of vias and holes that KiCad does not stop at a rule area. */
size_t cp_proof_free_objects(const CpRules *rules, const CpProofCopyFacts *copy);
/* The clearance of copper to an opening of the solder mask is larger than the
 * distance in which KiCad looks for copper. */
bool cp_proof_mask_range(const CpRules *rules, const CpProofCopyFacts *copy,
                         const CpProofProject *project);
/* A silkscreen limit is larger than the distance in which KiCad looks for the
 * board edge. */
bool cp_proof_silk_range(const CpRules *rules, const CpProofProject *project);
/* A net has two net classes, and KiCad uses the smaller limit, or Copperline
 * cannot test this. limits can be NULL. */
bool cp_proof_class_priority(const CpProofProject *project,
                             const CpDrcReport *limits);
/* KiCad turned the limits of the tuning profiles off. */
bool cp_proof_profile_off(const CpDrcReport *report);

/* Collect the findings of all reports without the canary, sorted by check and
 * objects. */
void cp_proof_collect(const CpProofReports *reports, CpProofList *list,
                      CpProofResult *work);
/* Compare the findings with the earlier state. */
void cp_proof_compare(const CpProofInput *input, CpProofResult *result);
/* True for a check that KiCad does together with "clearance". */
bool cp_proof_with_clearance(const char *key);
/* True when all needed reports are complete for this check. */
bool cp_proof_complete(const CpProofReports *reports, const char *key);

/* Write the complete record as copperline.board-proof.v1. */
bool cp_proof_write(const CpProofInput *input, const CpProofResult *result,
                    CpSink *sink);

#endif
