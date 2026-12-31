#ifndef COPPERLINE_SYSTEM_OMC_H
#define COPPERLINE_SYSTEM_OMC_H

#include <stdbool.h>
#include <stddef.h>
#include "requirements.h"
#include "sim_result.h"
#include "sim_tool.h"
#include "status.h"

/* Compile one Modelica model with OpenModelica and run it. omc ends without an
 * error also for a model that it cannot compile, and a compiled model ends
 * without an error also if it ignored a parameter or stopped early. Thus a
 * step is good only if each statement of the program is known and good.
 *
 * Use: cp_omc_open, cp_omc_compile, cp_omc_run for each corner, cp_omc_close.
 * The caller reads the files with cp_sim_stage_read before the close. */
enum {
    CP_OMC_MAX_VARIABLES = 16,
    CP_OMC_MAX_OVERRIDES = 32,
    CP_OMC_MAX_INTERVALS = 100000,
    CP_OMC_NAME_CAP = 64,
    CP_OMC_TEXT_CAP = 8192,
    CP_OMC_MAX_SERIES_BYTES = 16777216,
    CP_OMC_DEFAULT_TIMEOUT_MS = 60000
};

typedef struct {
    CpSimTool tool;
    CpSimStage stage;
    CpSimEnv env;
    char version[CP_NAME_CAP];
    char model[CP_OMC_NAME_CAP];
    char program[CP_PATH_CAP];
    char text[CP_OMC_TEXT_CAP];
    bool compiled;
} CpOmc;

/* model is the name of a class of the source text. A variable is a component
 * path, for example a.b[2].v. tolerance is a text that
 * cp_system_is_tolerance accepts. */
typedef struct {
    const char *model;
    CpQuantity stop;
    unsigned intervals;
    const char *tolerance;
    const char *variables[CP_OMC_MAX_VARIABLES];
    size_t variable_count;
} CpOmcBuild;

/* The caller checks that the unit of the parameter is the SI unit of value. */
typedef struct {
    const char *name;
    CpQuantity value;
} CpOmcOverride;

/* reason is CP_SIM_REASON_NONE for a good step. messages is what the program
 * said, without the path of the private directory. After a timeout or too much
 * output there is no text. */
typedef struct {
    CpSimReason reason;
    char detail[CP_SIM_DETAIL_CAP];
    char messages[CP_SIM_MESSAGES_CAP];
    bool messages_cut;
} CpOmcResult;

/* What a process left. has_files is true if each expected file is there. */
typedef struct {
    CpSpawnResult spawn;
    int exit_code;
    const char *text;
    size_t length;
    bool has_files;
} CpOmcOutcome;

/* Find omc, make the private directory, set the environment and ask omc for
 * its version. tools has the same meaning as for cp_sim_stage_private. Call
 * cp_omc_close also after a failure. */
bool cp_omc_open(CpOmc *omc, const CpToolchain *tools, CpError *error);
/* Restore the environment and remove the directory. */
bool cp_omc_close(CpOmc *omc, CpError *error);

/* Write the source and the script, and compile. False is a refused argument or
 * a failed write, and error has the reason. True means that result is valid:
 * read its reason. One directory compiles one model. */
bool cp_omc_compile(CpOmc *omc, const CpOmcBuild *build, const char *source,
                    size_t length, CpOmcResult *result, CpError *error);
/* Run the compiled model one time. number is unique in the directory. */
bool cp_omc_run(CpOmc *omc, size_t number, const CpOmcOverride *overrides,
                size_t count, CpOmcResult *result, CpError *error);
/* The file with the list of variables, and the file with the values of a run,
 * in the stage. */
bool cp_omc_list_name(const CpOmc *omc, char out[CP_NAME_CAP]);
bool cp_omc_series_name(size_t number, char out[CP_NAME_CAP]);

/* The texts and the rules of the steps. They have no effect on a file. */
bool cp_omc_script(const CpOmcBuild *build, char *out, size_t cap,
                   size_t *length, CpError *error);
bool cp_omc_overrides(const CpOmcOverride *overrides, size_t count, char *out,
                      size_t cap, size_t *length, CpError *error);
bool cp_omc_version_text(const char *text, size_t length,
                         char out[CP_NAME_CAP]);
/* detail gets a constant text. A warning of the compile is an error. */
CpSimReason cp_omc_compile_reason(const CpOmcOutcome *outcome,
                                  const char *model, const char **detail);
CpSimReason cp_omc_run_reason(const CpOmcOutcome *outcome, const char **detail);
/* Remove the directory and each control character, and replace each byte that
 * is not valid UTF-8. Return false if the text was cut. */
bool cp_omc_clean(const char *text, size_t length, const char *directory,
                  char out[CP_SIM_MESSAGES_CAP]);

#endif
