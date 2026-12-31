#ifndef COPPERLINE_CP_LIMITS_H
#define COPPERLINE_CP_LIMITS_H

/* Fixed budgets for the read-only inspection slice. Keep these values in sync
 * with docs/inspect-cli.md. Validation is always active in release builds. */
enum {
    CP_PATH_CAP = 1024,
    CP_ENV_CAP = 8192,
    /* The search for KiCad reads PATH up to 32766 bytes and the null byte. That
     * is the greatest length that Windows can read. It reads at most 1024
     * entries, so an entry can have 32 bytes on average. Each entry is one
     * request to the file system, so this number also limits the time. */
    CP_PATH_LIST_CAP = 32767,
    CP_MAX_PATH_ENTRIES = 1024,
    CP_NAME_CAP = 128,
    /* A text of a sheet: 127 characters of any script and the null byte. */
    CP_TEXT_CAP = 512,
    CP_LIB_ID_CAP = 128,
    CP_SHEET_ID_CAP = 256,
    CP_FOOTPRINT_CAP = 192,
    CP_UUID_CAP = 64,
    CP_VERSION_CAP = 32,
    CP_COMMIT_CAP = 64,
    CP_INSTANCE_CAP = 512,
    CP_SHEET_FILE_CAP = 512,
    CP_EXACT_BUILD_CAP = 104,
    CP_ERROR_CAP = 512,
    CP_RECOVERY_CAP = 1024,
    CP_SUMMARY_CAP = 512,
    CP_MAX_SHEETS = 256,
    CP_MAX_PARTS = 2048,
    CP_MAX_LABELS = 16384,
    CP_MAX_NETS = 1024,
    CP_MAX_CANDIDATES = 8,
    CP_MAX_DISCOVERY = 16,
    CP_MAX_PROJECT_BYTES = 65536,
    CP_MAX_SHEET_BYTES = 16777216,
    CP_MAX_PROFILE_BYTES = 8192,
    CP_MAX_TABLE_BYTES = 262144,
    CP_MAX_SAMPLE_BYTES = 8388608,
    CP_MAX_PROJECT_DIRS = 16,
    CP_MAX_TREE_FILES = 256,
    CP_MAX_TREE_DEPTH = 8,
    CP_MAX_TREE_FILE_BYTES = 16777216,
    CP_MAX_TREE_TOTAL_BYTES = 67108864,
    /* All .kicad_pcb files of a project together. They are not in the total above. No
     * buffer has this size: a command reads a board in blocks, or allocates its size. */
    CP_MAX_TREE_BOARD_BYTES = 134217728,
    CP_MAX_SEXPR_DEPTH = 32,
    CP_MAX_TOKENS = 262144,
    CP_MAX_SHEET_TOKENS = 4194304,
    CP_MAX_JSON_DEPTH = 32,
    CP_MAX_SCAN_ENTRIES = 128,
    /* A list of the names with one ending reads this many names at most. */
    CP_MAX_MATCH_ENTRIES = 1048576,
    CP_DEFAULT_TIMEOUT_MS = 10000,
    CP_MIN_TIMEOUT_MS = 100,
    CP_MAX_TIMEOUT_MS = 60000
};

#endif
