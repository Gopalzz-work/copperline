#ifndef COPPERLINE_KICAD_ADAPTER_H
#define COPPERLINE_KICAD_ADAPTER_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"

typedef enum {
    CP_LIB_OK = 0,
    CP_LIB_MISSING = 1,
    CP_LIB_UNREADABLE = 2,
    CP_LIB_EMPTY = 3,
    CP_LIB_FORMAT = 4,
    CP_LIB_SAMPLE = 5,
    CP_LIB_LIMIT = 6
} CpLibStatus;

typedef struct {
    CpLibStatus status;
    unsigned table_format;
    unsigned sample_format;
    unsigned long long sample_bytes;
    bool table_format_ok;
    bool sample_format_ok;
    bool sample_found;
    bool fingerprint_valid;
    char fingerprint[32];
} CpLibReport;

typedef enum {
    CP_PROJECT_LIB_SYMBOLS = 0,
    CP_PROJECT_LIB_FOOTPRINTS = 1,
    CP_PROJECT_LIB_TABLE_SYMBOLS = 2,
    CP_PROJECT_LIB_TABLE_FOOTPRINTS = 3
} CpProjectLibKind;

typedef struct {
    char path[CP_PATH_CAP];
    char launch_path[CP_PATH_CAP];
    char library_root[CP_PATH_CAP];
    char source[24];
    bool explicit_setting;
    bool exists;
    bool probe_failed;
    bool timed_out;
    char version[CP_VERSION_CAP];
    char commit[CP_COMMIT_CAP];
    char exact_build[CP_EXACT_BUILD_CAP];
    char compatibility[24];
    bool supported;
    bool libraries_checked;
    CpLibReport symbols;
    CpLibReport footprints;
    bool selected;
    bool recorded_match;
} CpCandidate;

typedef struct {
    const char *version;
    const char *commit;
} CpBuildId;

/* Versioned tested build list for the kicad-10 adapter. The first builds are
 * those of the newest tested version. */
typedef struct {
    const char *version;
    const char *commit;
} CpTestedBuild;

const char *cp_adapter_profile_id(void);
const char *cp_adapter_report_schema(void);
unsigned cp_adapter_schematic_format(void);
unsigned cp_adapter_symbol_format(void);
unsigned cp_adapter_footprint_format(void);
unsigned cp_adapter_table_format(void);
size_t cp_adapter_operation_count(void);
const char *cp_adapter_operation(size_t index);
const char *cp_adapter_symbol_id(void);
const char *cp_adapter_symbol_name(void);
const char *cp_adapter_footprint_id(void);
const char *cp_adapter_footprint_name(void);
const char *cp_adapter_tested_version(void);
size_t cp_adapter_tested_build_count(void);
const CpTestedBuild *cp_adapter_tested_build(size_t index);
bool cp_adapter_is_tested_build(const char *version, const char *commit);
/* Compare X.Y.Z by its numbers: 10.0.9 is before 10.0.10. */
int cp_adapter_version_compare(const char *left, const char *right);
bool cp_adapter_parse_version(const char *text, size_t len, char out[CP_VERSION_CAP]);
bool cp_adapter_parse_commit(const char *text, size_t len, char out[CP_COMMIT_CAP]);
void cp_adapter_classify(const CpBuildId *build, char out[24], bool *supported);
bool cp_adapter_derive_share(const char *cli, char out[CP_PATH_CAP]);
bool cp_adapter_symbol_paths(const char *share, char table[CP_PATH_CAP],
                             char sample[CP_PATH_CAP]);
bool cp_adapter_footprint_paths(const char *share, char table[CP_PATH_CAP],
                                char sample[CP_PATH_CAP]);
void cp_adapter_check_library(const char *share, bool symbols, CpLibReport *report);
CpLibStatus cp_adapter_project_format(const char *root, const char *path,
                                      CpProjectLibKind kind, unsigned *version);
bool cp_adapter_upgrade_argv(const char *cli, const char *path, bool library,
                             const char *argv[5]);

#endif
