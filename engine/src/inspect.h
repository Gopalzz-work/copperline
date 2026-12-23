#ifndef COPPERLINE_INSPECT_H
#define COPPERLINE_INSPECT_H

#include <stdbool.h>
#include <stddef.h>
#include "kicad_adapter.h"
#include "sexpr.h"
#include "status.h"
#include "toolchain.h"

typedef enum {
    CP_SELECT_NONE = 0,
    CP_SELECT_PART = 1,
    CP_SELECT_NET = 2
} CpSelectionKind;

typedef enum {
    CP_SHEET_FORMATS_EXACT = 0,
    CP_SHEET_FORMATS_UPGRADE = 1
} CpSheetFormatMode;

typedef enum {
    CP_READ_OK = 0,
    CP_READ_MISSING = 1,
    CP_READ_UNREADABLE = 2,
    CP_READ_LIMIT = 3,
    CP_READ_CLOSE = 4
} CpReadStatus;

typedef struct {
    char name[CP_TEXT_CAP];
    char file[CP_SHEET_FILE_CAP];
    char uuid[CP_UUID_CAP];
    char file_uuid[CP_UUID_CAP];
    char page[16];
    char path[CP_INSTANCE_CAP];
    int parent_index;
    unsigned format_version;
    /* See SheetParseResult. */
    uint64_t connection_hash;
    size_t connection_count;
} CpSheetRecord;

typedef struct {
    char root_dir[CP_PATH_CAP];
    char project_path[CP_PATH_CAP];
    char root_sheet_path[CP_PATH_CAP];
    char project_name[CP_NAME_CAP];
    char project_filename[CP_NAME_CAP];
    char root_file[CP_SHEET_FILE_CAP];
    unsigned project_version;
    unsigned schematic_format;
    CpToolchain toolchain;
    CpSheetRecord sheets[CP_MAX_SHEETS];
    /* Work storage for the child sheets of the sheet that is read. */
    ParsedChildSheet children[CP_MAX_SHEETS];
    size_t sheet_count;
    ParsedPart parts[CP_MAX_PARTS];
    int part_sheet[CP_MAX_PARTS];
    size_t part_count;
    ParsedLabel labels[CP_MAX_LABELS];
    int label_sheet[CP_MAX_LABELS];
    size_t label_count;
    char net_names[CP_MAX_NETS][CP_TEXT_CAP];
    size_t net_count;
    CpSelectionKind selection_kind;
    char selection_query[CP_TEXT_CAP];
    bool selection_found;
    int selected_part_index;
    CpError error;
    /* NULL, or the canonical directory that must hold the project. */
    const char *allowed_root;
    char sheet_buffer[CP_MAX_SHEET_BYTES + 1];
} CpContext;

typedef struct {
    const char *project_path;
    const char *part_query;
    const char *net_query;
    /* When allowed_root is not NULL, the project must resolve inside this
     * canonical directory. */
    const char *allowed_root;
} CpInspectRequest;

void cp_context_init(CpContext *context);
int cp_inspect_run(CpContext *context, const CpInspectRequest *request);

/* Shared project loading steps for read-only and copy operations. */
bool cp_project_locate(CpContext *context, const char *input, CpError *error);
bool cp_project_load_profile(CpContext *context, CpError *error);
bool cp_project_load_meta(CpContext *context, CpError *error);
bool cp_project_scan_sheets(CpContext *context, CpSheetFormatMode mode,
                            CpError *error);
bool cp_project_open(CpContext *context, const char *input,
                     CpSheetFormatMode mode, CpError *error);
/* Read the files only. The caller has the toolchain from a run before. */
bool cp_project_open_files(CpContext *context, const char *input,
                           CpSheetFormatMode mode, CpError *error);
CpReadStatus cp_project_read_bounded(const char *root, const char *path,
                                     char *buffer, size_t max_bytes,
                                     size_t *length);

#endif
