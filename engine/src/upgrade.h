#ifndef COPPERLINE_UPGRADE_H
#define COPPERLINE_UPGRADE_H

#include <stdbool.h>
#include <stddef.h>
#include "check.h"
#include "json_write.h"
#include "preview_binding.h"
#include "project_files.h"
#include "review_affected.h"
#include "roundtrip.h"

/* copperline upgrade: a preview of a project with a newer KiCad, the separate
 * adoption of exactly that preview as a new copy, and the way back to the
 * original. No step changes the original project, its recorded toolchain or an
 * installation. */

#define CP_UPGRADE_SCHEMA "copperline.upgrade.v1"
#define CP_UPGRADE_RECORD_SCHEMA "copperline.upgrade-record.v1"
#define CP_UPGRADE_RECORD "copperline-upgrade.json"
#define CP_UPGRADE_EVIDENCE "evidence.json"
#define CP_UPGRADE_DIR_SUFFIX ".copperline-upgrade"

enum {
    CP_UPGRADE_COMMAND_CAP = 4 * CP_PATH_CAP,
    CP_UPGRADE_NEWER_SHOWN = 16,
    CP_UPGRADE_BOARD_SHOWN = 16,
    CP_UPGRADE_BOARD_OBJECTS = 2,
    CP_UPGRADE_BOARD_KEY = 64,
    /* The checks of one proof, and the new ones of each report of the other. */
    CP_UPGRADE_BOARD_CHECKS = 176,
    CP_UPGRADE_BOARD_NAMES = 4,
    CP_UPGRADE_BOARD_TEXT = 512
};

/* The board of the project before and after the upgrade. KiCad does the design
 * rules check with each of the two builds. */
typedef struct {
    /* The same paths of the source and of the staged copy, and the two programs.
     * source_tool is NULL if the recorded KiCad is not here. */
    const char *source_board;
    const char *target_board;
    const char *source_tool;
    const char *target_tool;
} CpUpgradeBoardJob;

/* One difference: a finding of KiCad, a reason against a proof, or a check that is
 * off in one build only ("check_ignored"), or a footprint whose library only one
 * build lacks ("library_missing"). change is "same" for a reason of both
 * builds that leaves a gap in the comparison, and "not_compared" if only the new
 * KiCad examined the board. */
typedef struct {
    const char *kind;
    const char *change;
    char check[CP_UPGRADE_BOARD_KEY];
    bool blocking;
    /* The severity in both KiCad builds, or "hidden" in one of them, if only that
     * is different. Otherwise NULL. */
    const char *level_before;
    const char *level_after;
    /* The two states of a check for "check_state". Otherwise NULL. */
    const char *state_before;
    const char *state_after;
    /* A JSON string of KiCad, or "" if there is none or it is too long. */
    char text[CP_UPGRADE_BOARD_TEXT];
    char objects[CP_UPGRADE_BOARD_OBJECTS][CP_UUID_CAP];
    /* The library and the name of a footprint, or "". */
    char footprint[CP_FOOTPRINT_CAP];
} CpUpgradeBoardItem;

/* A check that does not show in both builds that it examined all its objects,
 * with the reason of each build. before is NULL without the old KiCad. */
typedef struct {
    char check[CP_UPGRADE_BOARD_KEY];
    const char *before;
    const char *after;
} CpUpgradeBoardCheck;

/* The first names of a list for the summary, and the number of all. A name that is
 * too long is "". */
typedef struct {
    char names[CP_UPGRADE_BOARD_NAMES][CP_FOOTPRINT_CAP];
    size_t count;
} CpUpgradeBoardNames;

typedef struct {
    /* The verdicts of the proof, or NULL if it did not run or did not end. */
    const char *before;
    const char *after;
    /* Both proofs ended. complete: each check examined all its objects in both
     * builds, or the project ignores it in both. */
    bool compared;
    bool complete;
    CpUpgradeBoardCheck gaps[CP_UPGRADE_BOARD_CHECKS];
    size_t gap_count;
    /* What is different between the two builds: checks with a finding that is not
     * the same, checks with another state, footprints without a library in one build, and reasons
     * against the proof of one build. */
    CpUpgradeBoardNames found;
    CpUpgradeBoardNames states;
    CpUpgradeBoardNames libraries;
    CpUpgradeBoardNames reasons;
    /* The equal gaps of both builds: those of this board, and those that KiCad has
     * for each board. */
    CpUpgradeBoardNames gaps_here;
    CpUpgradeBoardNames gaps_usual;
    /* The checks that the project itself ignores in both builds. */
    const char *ignored[CP_UPGRADE_BOARD_CHECKS];
    size_t ignored_count;
    CpUpgradeBoardNames ignored_names;
    /* The new KiCad does not apply the custom rules, and nothing shows that the
     * old one also does not. */
    bool rules_lost;
    /* No KiCad applies the custom rules. */
    bool rules_wrong;
    size_t same;
    size_t changed;
    size_t added;
    size_t resolved;
    size_t unknown;
    /* Reasons against a proof that the old KiCad did not have. */
    size_t problems;
    CpUpgradeBoardItem items[CP_UPGRADE_BOARD_SHOWN];
    size_t item_count;
    /* The list is full, and there are more differences. */
    bool cut;
    /* The cause if a proof did not end. */
    CpError error;
} CpUpgradeBoard;

/* A build without the board parts has no such step. The step can use the storage
 * of the check, so it runs before the check. */
typedef void (*CpUpgradeBoardStep)(const CpUpgradeBoardJob *job,
                                   CpUpgradeBoard *board);

typedef enum {
    CP_UPGRADE_PREVIEW = 0,
    CP_UPGRADE_ADOPT = 1,
    CP_UPGRADE_BACK = 2
} CpUpgradeMode;

typedef struct {
    CpUpgradeMode mode;
    const char *project;
    /* <version> or <version>+<start of the commit>, or NULL. */
    const char *target;
    const char *evidence;
    /* NULL for "<project>.copperline-upgrade". */
    const char *preview;
    const char *digest;
    /* NULL for "<project>-kicad-<version>". */
    const char *output;
    /* For the way back: the directory of the last good revision, or NULL. */
    const char *from;
    bool reviewed;
    /* NULL: the board is not compared. */
    CpUpgradeBoardStep board;
} CpUpgradeRequest;

typedef enum {
    CP_EVIDENCE_NONE = 0,
    /* The recorded KiCad read the source for this preview. */
    CP_EVIDENCE_MADE = 1,
    /* An expectation file that the user gave. */
    CP_EVIDENCE_GIVEN = 2,
    /* "<project>.copperline-evidence.json". */
    CP_EVIDENCE_STORED = 3
} CpEvidenceKind;

/* The content of copperline-upgrade.json in an adopted copy. */
typedef struct {
    char project[CP_NAME_CAP];
    char preview[CP_SHA256_CAP];
    /* The source directory, relative to the copy, with "/". */
    char source_directory[CP_PATH_CAP];
    char source_digest[CP_SHA256_CAP];
    /* The files of the copy at the adoption, without this record. */
    char target_digest[CP_SHA256_CAP];
    CpPreviewTool source_tool;
    CpPreviewTool target_tool;
    /* The two approval statements must be false. */
} CpUpgradeRecord;

/* One design file with a newer format than the supported one. */
typedef struct {
    char name[CP_SHEET_FILE_CAP];
    const char *kind;
    unsigned format;
    unsigned supported;
    /* The KiCad that wrote the file, for example "12.0", or an empty text. */
    char version[CP_VERSION_CAP];
} CpUpgradeNewerFile;

/* What a newer KiCad saved. files has the first ones of total. */
typedef struct {
    CpUpgradeNewerFile files[CP_UPGRADE_NEWER_SHOWN];
    size_t total;
    size_t sheets;
    size_t boards;
    size_t libraries;
    /* The board with the name of the project is newer. */
    bool own_board;
    /* The project is a copy of --adopt, and its original can be opened. */
    bool copy;
    bool original;
    /* The newest KiCad, and one file that it saved. */
    char version[CP_VERSION_CAP];
    char example[CP_SHEET_FILE_CAP];
} CpUpgradeNewer;

/* State and result of one command. It is too large for the stack. */
typedef struct {
    const CpUpgradeRequest *request;
    CpContext *context;
    CpCheck *check;
    char directory[CP_PATH_CAP];
    char project[CP_NAME_CAP];
    RecordedProfile recorded;
    /* Each installation, also one that is not the target. */
    CpToolchain tools;
    /* The index of the installation, or the number of installations. */
    size_t source_index;
    size_t target_index;
    size_t untested_index;
    CpPreviewTool source_tool;
    CpPreviewTool target_tool;
    CpProjectFiles files;
    CpProjectFiles staged;
    CpRoundtripResult copy;
    CpPreviewBinding binding;
    CpUpgradeRecord record;
    /* What the copy means for the reviews next to the project. */
    CpAffected affected;
    CpUpgradeNewer newer;
    char digest[CP_SHA256_CAP];
    char preview[CP_PATH_CAP];
    char output[CP_PATH_CAP];
    CpEvidenceKind evidence;
    bool conversion;
    /* The name of the board of the project, or "" if it was not examined. */
    char board_name[CP_NAME_CAP];
    CpUpgradeBoard board;
    bool checked;
    bool copy_changed;
    char state[32];
    char summary[CP_SUMMARY_CAP * 2];
    char next[CP_UPGRADE_COMMAND_CAP];
    char back[CP_UPGRADE_COMMAND_CAP];
    CpError error;
} CpUpgrade;

/* context and check are work storage. The result is the exit status. */
CpStatus cp_upgrade_run(const CpUpgradeRequest *request, CpContext *context,
                        CpCheck *check, CpUpgrade *upgrade);
/* Write the summary and the commands that can follow. */
void cp_upgrade_describe(CpUpgrade *upgrade);
/* stored selects the report in the preview: it has the complete check, but no
 * path, no digest and no command. */
bool cp_upgrade_report_write(const CpUpgrade *upgrade, bool stored,
                             CpSink *sink);

/* The steps of the three commands. */
bool cp_upgrade_preview(CpUpgrade *upgrade);
bool cp_upgrade_adopt(CpUpgrade *upgrade);
bool cp_upgrade_back(CpUpgrade *upgrade);
/* The way back to the revision of --from, after a newer KiCad saved the project. */
bool cp_upgrade_return(CpUpgrade *upgrade);

/* Shared steps. Each returns false after it set the error. */
bool cp_upgrade_refuse(CpUpgrade *upgrade, CpStatus status, const char *reason,
                       const char *message, const char *recovery);
bool cp_upgrade_locate(CpUpgrade *upgrade, const char *project);
/* Find all installations. root is the project that they must not write to. */
bool cp_upgrade_find_tools(CpUpgrade *upgrade, const char *root);
/* The index of an installation with this build and these libraries. */
size_t cp_upgrade_find_tool(const CpUpgrade *upgrade,
                            const CpPreviewTool *tool);
/* True when the build is installed, also with other libraries. */
bool cp_upgrade_has_build(const CpUpgrade *upgrade, const CpPreviewTool *tool);
bool cp_upgrade_choose_target(CpUpgrade *upgrade);
/* Refuse a project with the lock file of an open editor. */
bool cp_upgrade_check_lock(CpUpgrade *upgrade, const CpProjectFiles *files);
/* Refuse a project with an interrupted transaction. */
bool cp_upgrade_is_settled(CpUpgrade *upgrade);
/* Read a project with the KiCad at source_index. */
bool cp_upgrade_read_recorded(CpUpgrade *upgrade, const char *directory);
/* A path next to the project directory: its name and the suffix. */
bool cp_upgrade_sibling(const CpUpgrade *upgrade, const char *suffix,
                        char out[CP_PATH_CAP]);
/* The canonical path of a new directory. It must be outside the project and
 * outside each installed library. */
bool cp_upgrade_new_path(CpUpgrade *upgrade, const char *path,
                         char out[CP_PATH_CAP]);
bool cp_upgrade_write_file(CpUpgrade *upgrade, const char *directory,
                           const char *name, const char *text, size_t length);
/* The request of the preview: the target, the kind of the evidence, and the
 * digest of the reviews that the person sees in the report. */
void cp_upgrade_request_digest(const CpPreviewTool *target,
                               CpEvidenceKind evidence, const char *reviews,
                               char out[CP_SHA256_CAP]);

/* Open the revision in output with the KiCad of source_tool, and prove that its
 * files still have the digest of the record. */
bool cp_upgrade_open_kept(CpUpgrade *upgrade);
/* True when the original of an upgraded copy is at its place without a change.
 * The error must be clear, and it stays clear. */
bool cp_upgrade_original_ready(CpUpgrade *upgrade);

/* A project that a newer KiCad saved. The first function refuses a newer board
 * of the project. The second one is for a preview that stopped with an error: if
 * newer files are the reason, or no supported KiCad is installed for them, it
 * sets the state "newer_project" and both choices. It always returns false. */
bool cp_upgrade_check_board(CpUpgrade *upgrade);
bool cp_upgrade_explain_newer(CpUpgrade *upgrade);
/* The format of a schematic, board, symbol library or footprint, or 0. */
unsigned cp_upgrade_format(const char *directory, const char *name);
void cp_upgrade_newer_summary(const CpUpgrade *upgrade, CpText *out);
void cp_upgrade_newer_command(const CpUpgrade *upgrade, CpText *out);
void cp_upgrade_newer_write(const CpUpgrade *upgrade, CpJsonWriter *writer);

/* copperline-upgrade.json */
bool cp_upgrade_record_write(CpUpgrade *upgrade, const char *directory);
bool cp_upgrade_record_read(CpUpgrade *upgrade, const char *directory);
/* The path from the directory "from" to the directory "to", with "/". Both are
 * canonical. False if there is none, for example on another drive. */
bool cp_upgrade_relative(const char *from, const char *to,
                         char out[CP_PATH_CAP]);
/* True for "../" one or more times, and then plain names. */
bool cp_upgrade_relative_ok(const char *path);
/* The digest of the files without one file of the project root. */
void cp_upgrade_digest_without(const CpProjectFiles *files, const char *name,
                               char out[CP_SHA256_CAP]);

#ifdef COPPERLINE_TEST_FAULTS
/* End the process without a cleanup, as after a loss of power. */
void cp_upgrade_test_stop(const char *step);
#define CP_UPGRADE_STOP(step) cp_upgrade_test_stop(step)
#else
#define CP_UPGRADE_STOP(step) (void)0
#endif

#endif
