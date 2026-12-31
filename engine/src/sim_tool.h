#ifndef COPPERLINE_SIM_TOOL_H
#define COPPERLINE_SIM_TOOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "platform/platform.h"
#include "sim_result.h"
#include "toolchain.h"

/* The directory, the environment and the program of a simulator. */
enum {
    CP_SIM_MAX_ENV = 16,
    CP_SIM_DEFAULT_TIMEOUT_MS = 10000,
    CP_SIM_TOTAL_MS = 600000,
    CP_SIM_PRINT_CAP = 65536
};

/* A new directory that only this process uses. A private stage is in the
 * directory for temporary files and is always removed. An output stage is next
 * to its final name, and cp_sim_stage_publish gives it that name. Thus an
 * evidence directory is complete or it does not exist. */
typedef struct {
    char parent_path[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    char final_name[CP_NAME_CAP];
    CpDirRef parent;
    CpDirRef root;
    CpDirIdentity owned;
    bool open;
} CpSimStage;

/* False with an error if the directory for temporary files is in the libraries of
 * an installation of tools. A simulator does not need KiCad. So tools comes from
 * cp_toolchain_search, and an incomplete list refuses nothing. */
bool cp_sim_temporary_ok(const CpToolchain *tools, CpError *error);
/* After success, the caller must call cp_sim_stage_close, also after
 * cp_sim_stage_publish. A stage that is not open closes without an effect. The two
 * open functions refuse a directory in the libraries of tools. tools is NULL if
 * the caller examined the directory before. */
bool cp_sim_stage_private(CpSimStage *stage, const CpToolchain *tools,
                          CpError *error);
/* output is the path of a directory that does not exist. Its parent exists and
 * is not in the protected directory, which is canonical or NULL. */
bool cp_sim_stage_output(CpSimStage *stage, const char *output,
                         const char *protected_root, const CpToolchain *tools,
                         CpError *error);
bool cp_sim_stage_path(const CpSimStage *stage, const char *name,
                       char out[CP_PATH_CAP], CpError *error);
/* Write a new file. */
bool cp_sim_stage_store(CpSimStage *stage, const char *name, const char *text,
                        size_t length, CpError *error);
typedef enum {
    CP_SIM_READ_OK = 0,
    CP_SIM_READ_MISSING = 1,
    CP_SIM_READ_LIMIT = 2,
    CP_SIM_READ_FAILED = 3
} CpSimRead;
/* Read a file that the simulator wrote. cap includes the null byte. */
CpSimRead cp_sim_stage_read(const CpSimStage *stage, const char *name,
                            char *text, size_t cap, size_t *length);
/* Name a file of the stage and its hash. */
bool cp_sim_file_make(CpSimFile *file, const char *role, const char *name,
                      const char *text, size_t length);
/* Give the stage its final name. False means that the final name does not
 * exist. A directory that cannot be closed after the change of the name is not
 * a failure, because the complete evidence already has its final name. */
bool cp_sim_stage_publish(CpSimStage *stage, CpError *error);
bool cp_sim_stage_close(CpSimStage *stage, CpError *error);

/* The variables of the simulator. Each value is restored later. */
typedef struct {
    char names[CP_SIM_MAX_ENV][CP_SIM_ID_CAP];
    char values[CP_SIM_MAX_ENV][CP_ENV_CAP];
    bool present[CP_SIM_MAX_ENV];
    size_t count;
} CpSimEnv;

void cp_sim_env_init(CpSimEnv *env);
/* value is NULL to remove the variable. */
bool cp_sim_env_set(CpSimEnv *env, const char *name, const char *value,
                    CpError *error);
bool cp_sim_env_restore(CpSimEnv *env, CpError *error);

/* path is the canonical program. The variable, for example COPPERLINE_NGSPICE,
 * gives an absolute path. Without it, the search uses the absolute directories
 * of PATH. The time limit comes from COPPERLINE_SIM_TIMEOUT_MS. */
typedef struct {
    char path[CP_PATH_CAP];
    unsigned timeout_ms;
    uint64_t started;
    char print[CP_SIM_PRINT_CAP];
    size_t print_length;
    int exit_code;
} CpSimTool;

bool cp_sim_tool_find(CpSimTool *tool, const char *variable,
                      const char *program, CpError *error);
/* True if the time of all runs is used, so the next run cannot start. Ask
 * before a run: a run that was too slow can also use the rest of the time. */
bool cp_sim_tool_expired(CpSimTool *tool);
/* Run argv, whose first item is tool->path. print has what the program wrote
 * to its standard output. The time limit is the smaller of timeout_ms and the
 * rest of CP_SIM_TOTAL_MS for all calls. With a rest of less than
 * CP_MIN_TIMEOUT_MS, the result is a timeout without a start of the program. */
CpSpawnResult cp_sim_tool_run(CpSimTool *tool, const char *const *argv,
                              const char *protected_root);

#endif
