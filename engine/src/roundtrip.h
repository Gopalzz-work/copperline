#ifndef COPPERLINE_ROUNDTRIP_H
#define COPPERLINE_ROUNDTRIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cp_limits.h"
#include "inspect.h"
#include "library_convert.h"
#include "project_files.h"
#include "status.h"

/* Each sheet, each converted symbol library, and the recorded profile. */
enum { CP_RT_MAX_CHANGED = CP_MAX_SHEETS + CP_CONVERT_MAX_LIBRARIES + 1 };

typedef enum {
    CP_RT_MODE_ROUND_TRIP = 0,
    CP_RT_MODE_TOOLCHAIN_ONLY = 1,
    CP_RT_MODE_CONVERT = 2
} CpRoundtripMode;

/* The files of the source project and the hashes of their bytes. */
typedef struct {
    char names[CP_MAX_TREE_FILES][CP_SHEET_FILE_CAP];
    uint64_t hashes[CP_MAX_TREE_FILES];
    size_t count;
    bool board_present;
} CpCopyList;

typedef struct {
    const char *project_path;
    const char *copy_path;
    const char *edit_sheet;
    const char *edit_reference;
    const char *edit_value;
    bool edit_requested;
    CpRoundtripMode mode;
    /* Copy older formats without a conversion. Only for a private copy that a
     * check reads. */
    bool keep_formats;
    /* The selected KiCad can have another tested version and other libraries
     * than the recorded one. Only for the preview of an upgrade, which compares
     * the copy with its source. */
    bool other_release;
    /* NULL, or the place for the list of the copied files. */
    CpCopyList *copied;
} CpRoundtripRequest;

typedef struct {
    bool recorded_present;
    char recorded_schema[48];
    char recorded_adapter[32];
    char recorded_profile_id[48];
    char recorded_build_version[CP_VERSION_CAP];
    char recorded_build_commit[CP_COMMIT_CAP];
    char recorded_symbols_fp[32];
    char recorded_footprints_fp[32];
    bool selected_present;
    char selected_cli[CP_PATH_CAP];
    char selected_library_root[CP_PATH_CAP];
    char selected_source[24];
    char selected_version[CP_VERSION_CAP];
    char selected_commit[CP_COMMIT_CAP];
    char selected_exact_build[CP_EXACT_BUILD_CAP];
    char selected_compatibility[24];
    char selection_reason[32];
    bool symbols_ok;
    bool footprints_ok;
    char symbols_fp[32];
    char footprints_fp[32];
    unsigned symbols_table_format;
    unsigned symbols_sample_format;
    unsigned footprints_table_format;
    unsigned footprints_sample_format;
} CpRoundtripToolchain;

typedef struct {
    CpRoundtripMode mode;
    char source_directory[CP_PATH_CAP];
    char copy_directory[CP_PATH_CAP];
    char project_name[CP_NAME_CAP];
    unsigned project_version;
    unsigned root_format;
    size_t sheet_count;
    size_t parts_count;
    size_t nets_count;
    size_t file_count;
    CpRoundtripToolchain toolchain;
    bool edit_present;
    char edit_sheet[CP_SHEET_FILE_CAP];
    char edit_reference[CP_TEXT_CAP];
    char edit_old_value[CP_TEXT_CAP];
    char edit_new_value[CP_TEXT_CAP];
    size_t edit_instance_sheets[CP_MAX_SHEETS];
    char edit_instance_references[CP_MAX_SHEETS][CP_TEXT_CAP];
    size_t edit_instance_count;
    char edit_uuid[CP_UUID_CAP];
    bool formats_unchanged;
    bool libraries_unchanged;
    bool patch;
    bool conversion_required;
    bool conversion_performed;
    bool semantic_identity_preserved;
    unsigned format_schematic;
    unsigned format_symbol;
    unsigned format_footprint;
    unsigned format_table;
    unsigned source_formats[CP_MAX_SHEETS];
    size_t source_format_count;
    char converted_sheets[CP_MAX_SHEETS][CP_SHEET_FILE_CAP];
    size_t converted_sheet_count;
    unsigned source_symbol_formats[CP_CONVERT_MAX_LIBRARIES];
    size_t source_symbol_format_count;
    char converted_libraries[CP_CONVERT_MAX_LIBRARIES][CP_SHEET_FILE_CAP];
    size_t converted_library_count;
    char changed_files[CP_RT_MAX_CHANGED][CP_SHEET_FILE_CAP];
    size_t changed_count;
    char summary[CP_SUMMARY_CAP];
} CpRoundtripResult;

void cp_roundtrip_result_init(CpRoundtripResult *result);
const char *cp_roundtrip_mode_name(CpRoundtripMode mode);
/* The limits of a command that copies a project: 16 MiB for each file, also for a
 * board, and 64 MiB for all files. total has the bytes of this file and of the files
 * before it. False with an error that names the limit, the file and its size. */
bool cp_project_copy_permits(const char *name, unsigned long long size,
                             unsigned long long total, CpError *error);
/* The same limit of one file for each file in the list. */
bool cp_project_files_copy_permits(const char *directory,
                                   const CpProjectFiles *files, CpError *error);
/* Examine the files of a canonical project directory with the limits of the copy. A
 * command that replaces an earlier preview calls this before it removes that one. */
bool cp_roundtrip_permits(const char *directory, CpError *error);
bool cp_roundtrip_run(CpContext *context, const CpRoundtripRequest *request,
                      CpRoundtripResult *result);

#endif
