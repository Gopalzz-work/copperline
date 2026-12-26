#ifndef COPPERLINE_CHECK_H
#define COPPERLINE_CHECK_H

#include <stdbool.h>
#include <stddef.h>
#include "erc_report.h"
#include "expectation.h"
#include "inspect.h"
#include "kicad_run.h"
#include "finding_state.h"
#include "net_members.h"
#include "net_names.h"
#include "netlist_read.h"
#include "roundtrip.h"
#include "sheet_marks.h"
#include "sheet_pins.h"
#include "snapshot_compare.h"

/* The checks that need KiCad: a schematic against an expectation, and a
 * project before and after an upgrade. Each one works on private copies. */

typedef enum {
    CP_CHECK_DESIGN = 0,
    CP_CHECK_UPGRADE = 1,
    CP_CHECK_BASELINE = 2
} CpCheckMode;

/* second is the upgraded copy, or NULL to make one. evidence is an
 * expectation file of the source, or NULL. */
typedef struct {
    CpCheckMode mode;
    const char *project;
    const char *second;
    const char *expectation;
    /* NULL, or the canonical directory that must hold all inputs. */
    const char *allowed_root;
    /* The caller speaks about the board, so the summary does not. */
    bool board_elsewhere;
} CpCheckRequest;

typedef enum {
    CP_RESULT_NOT_CHECKED = 0,
    CP_RESULT_PASS = 1,
    CP_RESULT_FAIL = 2,
    CP_RESULT_REVIEW = 3
} CpCheckResult;

typedef enum {
    CP_VERDICT_INCOMPLETE = 0,
    CP_VERDICT_PASS = 1,
    CP_VERDICT_FAIL = 2,
    CP_VERDICT_REVIEW = 3,
    CP_VERDICT_INSPECTION = 4
} CpVerdict;

/* Where the statement about the source comes from. */
typedef enum {
    CP_SOURCE_NONE = 0,
    CP_SOURCE_RECORDED = 1,
    CP_SOURCE_EVIDENCE = 2
} CpSourceBasis;

/* One private copy of a project and what KiCad read from it. */
typedef struct {
    char name[16];
    char directory[CP_PATH_CAP];
    char schematic[CP_PATH_CAP];
    char project[CP_NAME_CAP];
    CpCopyList files;
    char digest[32];
    bool older;
    bool board;
    CpSnapshot snapshot;
} CpCheckSide;

typedef struct {
    CpCheckMode mode;
    CpContext *context;
    const char *allowed_root;
    CpRoundtripResult copy;
    CpKicadRun kicad;
    CpCheckSide sides[2];
    CpSnapshot expected;
    CpExpectation expectation;
    bool has_expectation;
    /* The recorded profile of the source, if there is one. */
    RecordedProfile recorded;
    CpSourceBasis basis;
    char evidence_problem[40];
    CpExpectWork expect_work;
    CpNetlistWork netlist_work;
    CpErcWork erc_work;
    CpCompareWork compare_work;
    CpMarks marks[2];
    CpPinWork pins;
    CpNetNames names;
    CpNetMembers members;
    CpNetPlaces places;
    CpFindingStates states;
    /* comparison is against the intent or the source. resave is the project,
     * or the target of an upgrade, before and after KiCad saved it again. */
    CpComparison comparison;
    CpComparison resave;
    bool done[CP_PART_COUNT];
    char files[CP_MAX_SHEETS][CP_SHEET_FILE_CAP];
    size_t file_count;
    /* True for a sheet file that has more pins during the rules check. */
    bool pins_kept[CP_MAX_SHEETS];
    /* True for an item of a finding with a UUID that a file has. */
    bool item_known[CP_SNAP_MAX_ITEMS];
    /* True for a sheet file with a difference in its objects. */
    bool file_differs[CP_MAX_SHEETS];
    /* True for a sheet file with an identifier that only the target has. */
    bool ids_added[CP_MAX_SHEETS];
    /* For each sheet of the first side: the sheet above it, the statements of
     * its sheet symbol, and those of the rule areas on it. */
    size_t sheet_parent[CP_MAX_SHEETS];
    unsigned sheet_state[CP_MAX_SHEETS];
    unsigned area_state[CP_MAX_SHEETS];
    /* For each unit of the first side: its sheet, and its statements. */
    size_t unit_sheet[CP_SNAP_MAX_UNITS];
    unsigned unit_state[CP_SNAP_MAX_UNITS];
    /* The attributes that the comparison of the units uses. */
    unsigned unit_states;
    char drawings[CP_MAX_SHEETS + 1][CP_NAME_CAP];
    char text[CP_JSON_PULL_BYTES + 1];
    char other[CP_CONVERT_MAX_BYTES + 1];
    CpConvertWork convert;
    CpCheckResult parts[CP_PART_COUNT];
    bool complete;
    bool board_elsewhere;
    CpVerdict verdict;
    char summary[CP_SUMMARY_CAP];
    CpError error;
} CpCheck;

/* Run one check. context is work storage. The result is the exit status: OK
 * only for a complete check without a blocking difference. */
CpStatus cp_check_run(const CpCheckRequest *request, CpContext *context,
                      CpCheck *check);
/* Read a project with KiCad and state it as an expectation. */
CpStatus cp_check_baseline(const CpCheckRequest *request, CpContext *context,
                           CpCheck *check);
/* Read only the netlist of a project. After success, sides[0] has the digest
 * and the parts with their nets, text has the exported netlist and its null
 * byte, and kicad.tool is the KiCad that exported it. */
CpStatus cp_check_netlist(const CpCheckRequest *request, CpContext *context,
                          CpCheck *check);

/* Compare the units of each part of the first side. states has the CpMarkState
 * bits to compare. The comparison has the differences. False when the state of
 * a unit is not known. */
bool cp_check_units(CpCheck *check, unsigned states);

/* Steps of a side, in check_side.c. */
bool cp_side_copy(CpCheck *check, CpCheckSide *side, const char *project,
                  CpRoundtripMode mode, bool older);
/* Open the copy, and note its libraries and its sheet files. */
bool cp_side_open(CpCheck *check, CpCheckSide *side);
/* The sheets, the components and the netlist. */
bool cp_side_netlist(CpCheck *check, CpCheckSide *side, const char *output);
/* The findings of the rules check, in check_rules.c. The same files give the
 * same findings in each run. */
bool cp_side_rules(CpCheck *check, CpCheckSide *side, const char *output);
bool cp_side_draw(CpCheck *check, CpCheckSide *side, const char *output);
/* The name of an output file. It has the name of the side. */
bool cp_side_output(const CpCheckSide *side, const char *output,
                    const char *end, char out[CP_NAME_CAP]);
/* Read the objects of one sheet file. */
bool cp_side_marks(CpCheck *check, const CpCheckSide *side, const char *file,
                   CpMarks *marks);
/* Save one sheet file again with KiCad. */
bool cp_side_resave(CpCheck *check, const CpCheckSide *side, const char *file);
/* False with an error if the directory for temporary files is in this project. */
bool cp_check_temporary(const char *root, CpError *error);
/* Start the run of KiCad with a private directory. It must not be in one of the
 * projects, so this is before the directory exists. A project can be NULL. */
bool cp_check_open_kicad(CpCheck *check, const char *const projects[],
                         size_t count);
/* True when the project has a file with this name. */
bool cp_side_has_file(const CpCheckSide *side, const char *file);
/* True for the file with the local state of the KiCad window. It is not part of
 * the design. */
bool cp_side_is_local_state(const char *file);

/* The files of an upgrade, in check_files.c. */
bool cp_check_files(CpCheck *check);

/* The verdict and the summary, in check_verdict.c. */
CpStatus cp_check_conclude(CpCheck *check);
const char *cp_check_result_name(CpCheckResult result);

/* The one step that gives an accepted source, or NULL if there is one. */
const char *cp_check_next_step(const CpCheck *check);
/* True when a board exists, so that no result about it is a gap. */
bool cp_check_has_board(const CpCheck *check);

/* What no check examines. */
typedef struct {
    const char *code;
    const char *message;
} CpCheckLimit;

size_t cp_check_limit_count(void);
const CpCheckLimit *cp_check_limit_at(size_t index);

/* The report, in check_report.c. */
bool cp_check_report_write(const CpCheck *check, CpSink *sink);

#endif
