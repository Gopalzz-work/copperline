#include "fab_cli.h"
#include "command_storage.h"
#include "fab_report.h"
#include "platform/platform.h"
#include "text.h"

typedef enum {
    COMMAND_PACKAGE = 0,
    COMMAND_SAME,
    COMMAND_PROFILE,
    COMMAND_ROTATIONS,
    COMMAND_PLACEMENT,
    COMMAND_COUNT
} Command;

typedef struct {
    const char *verb;
    const char *noun;
    const char *schema;
    const char *usage;
    /* The number of paths without an option. */
    int paths;
} CommandText;

static const CommandText commands[COMMAND_COUNT] = {
    {"check", "package", "copperline.fab-check.v1",
     "Usage: copperline check package <directory> --profile <profile.json> [--board <board.kicad_pcb>] [--rotations <records.json>] [--access <plan.json>]", 1},
    {"check", "same-package", "copperline.fab-same.v1",
     "Usage: copperline check same-package <directory> <directory>", 2},
    {"check", "fab-profile", "copperline.fab-profile-check.v1",
     "Usage: copperline check fab-profile <profile.json>", 1},
    {"check", "rotations", "copperline.rotation-check.v1",
     "Usage: copperline check rotations <records.json>", 1},
    {"export", "placement", "copperline.placement-export.v1",
     "Usage: copperline export placement <placement.csv> --rotations <records.json> --output <new.csv>", 1}};

typedef struct {
    Command command;
    const char *paths[2];
    int path_count;
    const char *profile;
    const char *board;
    const char *rotations;
    const char *access;
    const char *output;
} Arguments;

static Command find_command(int argc, char **argv)
{
    size_t i = 0U;
    while (i < (size_t)COMMAND_COUNT
           && (argc < 3 || !cp_text_is(argv[1], commands[i].verb)
               || !cp_text_is(argv[2], commands[i].noun))) {
        i++;
    }
    return (Command)i;
}

bool cp_fab_cli_accepts(int argc, char **argv)
{
    return (bool)(find_command(argc, argv) != COMMAND_COUNT);
}

static const char **option_slot(Arguments *args, const char *name)
{
    bool package = (bool)(args->command == COMMAND_PACKAGE);
    bool placement = (bool)(args->command == COMMAND_PLACEMENT);
    if (package && cp_text_is(name, "--profile")) {
        return &args->profile;
    }
    if (package && cp_text_is(name, "--board")) {
        return &args->board;
    }
    if (package && cp_text_is(name, "--access")) {
        return &args->access;
    }
    if ((package || placement) && cp_text_is(name, "--rotations")) {
        return &args->rotations;
    }
    return placement && cp_text_is(name, "--output") ? &args->output : NULL;
}

static bool add_path(Arguments *args, const char *path)
{
    if (args->path_count >= commands[args->command].paths || path[0] == '\0') {
        return false;
    }
    args->paths[args->path_count] = path;
    args->path_count++;
    return true;
}

static bool parse(int argc, char **argv, Arguments *args)
{
    args->command = find_command(argc, argv);
    for (int i = 3; i < argc; ++i) {
        bool option = (bool)(argv[i][0] == '-');
        if (!option && !add_path(args, argv[i])) {
            return false;
        }
        if (!option) {
            continue;
        }
        const char **slot = option_slot(args, argv[i]);
        if (slot == NULL || *slot != NULL || i + 1 >= argc || argv[i + 1][0] == '-'
            || argv[i + 1][0] == '\0') {
            return false;
        }
        i++;
        *slot = argv[i];
    }
    bool package = (bool)(args->command != COMMAND_PACKAGE || args->profile != NULL);
    bool placement = (bool)(args->command != COMMAND_PLACEMENT
                            || (args->rotations != NULL && args->output != NULL));
    return (bool)(package && placement && args->path_count == commands[args->command].paths);
}

static bool check_package(const Arguments *args, CpSink *sink, CpError *error, CpStatus *status)
{
    CpFabInputs inputs = {args->paths[0], args->profile, args->board, args->rotations, args->access,
                          0U};
    if (!cp_fab_check(&cp_command_storage.fab, &inputs, error)) {
        return false;
    }
    const CpFabResults *results = &cp_command_storage.fab.results;
    bool done = (bool)(cp_fab_ok(results) && cp_fab_complete(results));
    *status = done ? CP_STATUS_OK : CP_STATUS_GATE;
    return cp_fab_report(&cp_command_storage.fab, sink);
}

static bool check_same(const Arguments *args, CpSink *sink, CpError *error, CpStatus *status)
{
    /* Too large for the stack. */
    static CpFabSame same;
    if (!cp_fab_same_package(&cp_command_storage.fab, args->paths[0], args->paths[1], &same, error)) {
        return false;
    }
    *status = cp_fab_same_ok(&same) ? CP_STATUS_OK : CP_STATUS_GATE;
    return cp_fab_same_report(&same, sink);
}

static bool check_rotations(const Arguments *args, CpSink *sink, CpError *error, CpStatus *status)
{
    if (!cp_fab_load_rotations(&cp_command_storage.fab, args->paths[0], error)) {
        return false;
    }
    *status = cp_fab_rotations_reviewed(&cp_command_storage.fab) ? CP_STATUS_OK : CP_STATUS_GATE;
    return cp_fab_rotation_report(&cp_command_storage.fab, sink);
}

static bool run_command(const Arguments *args, CpSink *sink, CpError *error, CpStatus *status)
{
    switch (args->command) {
    case COMMAND_PACKAGE:
        return check_package(args, sink, error, status);
    case COMMAND_SAME:
        return check_same(args, sink, error, status);
    case COMMAND_PROFILE:
        return (bool)(cp_fab_load_profile(&cp_command_storage.fab, args->paths[0], error)
                      && cp_fab_profile_report(&cp_command_storage.fab, sink));
    case COMMAND_ROTATIONS:
        return check_rotations(args, sink, error, status);
    case COMMAND_PLACEMENT:
        if (!cp_fab_load_rotations(&cp_command_storage.fab, args->rotations, error)
            || !cp_fab_placement_file(&cp_command_storage.fab, args->paths[0], error)
            || !cp_fab_placement_write(&cp_command_storage.fab, args->output, error)) {
            return false;
        }
        *status = cp_fab_placement_reviewed(&cp_command_storage.fab) ? CP_STATUS_OK : CP_STATUS_GATE;
        return cp_fab_placement_report(&cp_command_storage.fab, args->output, sink);
    case COMMAND_COUNT:
    default:
        return false;
    }
}

int cp_fab_cli_run(int argc, char **argv, FILE *out)
{
    Arguments args = {COMMAND_COUNT, {NULL, NULL}, 0, NULL, NULL, NULL, NULL, NULL};
    CpStatus status = CP_STATUS_OK;
    CpError error;
    CpSink sink;
    cp_error_clear(&error);
    cp_sink_file(&sink, out);
    bool done = false;
    if (parse(argc, argv, &args)) {
        done = run_command(&args, &sink, &error, &status);
    } else {
        cp_error_set(&error, CP_STATUS_INPUT, "invalid_input", "usage",
                     "An argument is missing, repeated or not known.",
                     commands[args.command].usage);
    }
    if (!done && error.status == CP_STATUS_OK) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (!done) {
        status = error.status;
        done = cp_fab_error_report(commands[args.command].schema, &error, &sink);
    }
    return done && cp_sink_flush(&sink) ? (int)status : (int)CP_STATUS_INTERNAL;
}
