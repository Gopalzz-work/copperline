#ifndef COPPERLINE_CP_LIMITS_H
#define COPPERLINE_CP_LIMITS_H

/* Fixed budgets for the read-only inspection slice. Keep these values in sync
 * with docs/inspect-cli.md. Validation is always active in release builds. */
enum {
    CP_PATH_CAP = 1024,
    CP_ENV_CAP = 8192,
    CP_NAME_CAP = 128,
    CP_LIB_ID_CAP = 128,
    CP_FOOTPRINT_CAP = 192,
    CP_UUID_CAP = 64,
    CP_VERSION_CAP = 32,
    CP_COMMIT_CAP = 64,
    CP_INSTANCE_CAP = 512,
    CP_SHEET_FILE_CAP = 512,
    CP_EXACT_BUILD_CAP = 104,
    CP_ERROR_CAP = 512,
    CP_SUMMARY_CAP = 512,
    CP_MAX_SHEETS = 32,
    CP_MAX_PARTS = 128,
    CP_MAX_LABELS = 256,
    CP_MAX_NETS = 64,
    CP_MAX_CANDIDATES = 8,
    CP_MAX_DISCOVERY = 16,
    CP_MAX_PROJECT_BYTES = 65536,
    CP_MAX_SHEET_BYTES = 131072,
    CP_MAX_PROFILE_BYTES = 8192,
    CP_MAX_TABLE_BYTES = 262144,
    CP_MAX_SAMPLE_BYTES = 8388608,
    CP_MAX_SEXPR_DEPTH = 32,
    CP_MAX_TOKENS = 262144,
    CP_MAX_JSON_DEPTH = 32,
    CP_MAX_SCAN_ENTRIES = 128,
    CP_DEFAULT_TIMEOUT_MS = 10000,
    CP_MIN_TIMEOUT_MS = 100,
    CP_MAX_TIMEOUT_MS = 60000
};

#endif
