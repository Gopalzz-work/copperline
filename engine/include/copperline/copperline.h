#ifndef COPPERLINE_COPPERLINE_H
#define COPPERLINE_COPPERLINE_H

#define COPPERLINE_VERSION "1.0.0"
#define COPPERLINE_REPORT_SCHEMA "copperline.inspect.v1"
/* The schema of the requirements file. Its report has another schema. */
#define COPPERLINE_REQUIREMENTS_SCHEMA "copperline.requirements/1"
#define COPPERLINE_REQUIREMENTS_REPORT_SCHEMA "copperline.requirements.v1"
#define COPPERLINE_PART_SCHEMA "copperline.part.v1"
#define COPPERLINE_RAIL_MODEL_SCHEMA "copperline.rail-model.v1"
#define COPPERLINE_RAIL_REPORT_SCHEMA "copperline.rail-check.v1"
#define COPPERLINE_CONSTRAINT_MODEL_SCHEMA "copperline.constraint-model.v1"
#define COPPERLINE_PROCESS_PROFILE_SCHEMA "copperline.process-profile.v1"
#define COPPERLINE_CONSTRAINT_REPORT_SCHEMA "copperline.constraints.v1"
#define COPPERLINE_STRESS_MODEL_SCHEMA "copperline.stress-model.v1"
#define COPPERLINE_STRESS_REPORT_SCHEMA "copperline.stress-check.v1"

/* Run the command line entry point. Returns the process exit code. */
int copperline_main(int argc, char **argv);

#endif
