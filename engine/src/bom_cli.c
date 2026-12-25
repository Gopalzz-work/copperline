#include "bom.h"
#include "command_storage.h"
#include "json_write.h"
#include "text.h"

/* Too large for the stack. One process runs one command. */
static CpBom *const cli_bom = &cp_command_storage.bom; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char usage[] =
    "Usage: copperline generate bom <project> --output <new-directory>";

static const char help[] =
    "\nWrite " CP_BOM_FILE " and " CP_BOM_POINTS_FILE " for a KiCad 10 project. KiCad exports the\n"
    "netlist from a private copy. The project is not changed.\n"
    "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
    "Exits: 0 written, 1 internal error, 2 invalid input, 4 unsupported format,\n"
    "       5 external tool failure, 6 timeout, 7 unavailable installation.\n";

static void write_file(CpJsonWriter *w, const char *name, const char *hash, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t lines)
{
    if (hash[0] == '\0') {
        return;
    }
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "path", name);
    cp_json_write_text(w, "sha256", hash);
    cp_json_write_uint(w, "lines", (unsigned long long)lines);
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_uint(w, "code", (unsigned long long)error->status);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

bool cp_bom_report(const CpBom *b, CpSink *sink)
{
    CpJsonWriter w;
    if (b == NULL || sink == NULL) {
        return false;
    }
    const bool good = (bool)(b->error.status == CP_STATUS_OK);
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_BOM_REPORT_SCHEMA);
    cp_json_write_text(&w, "operation", "generate_bom");
    cp_json_write_bool(&w, "ok", good);
    cp_json_write_text(&w, "summary", good
        ? "The files list the parts and the test points of this project."
        : b->error.message);
    cp_json_write_optional(&w, "project",
                           good ? b->check.sides[0].project : "");
    cp_json_write_optional(&w, "kicad",
                           good ? b->check.kicad.tool.version : "");
    cp_json_write_uint(&w, "parts", b->parts);
    cp_json_write_uint(&w, "unidentified_lines", b->unidentified);
    cp_json_write_array(&w, "files");
    write_file(&w, CP_BOM_FILE, good ? b->bom_hash : "", b->lines);
    write_file(&w, CP_BOM_POINTS_FILE, good ? b->points_hash : "", b->points);
    cp_json_write_end(&w);
    write_error(&w, &b->error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

static bool value_ok(const char *value)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && value[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && value[0] != '-' && cp_platform_path_ok(value));
}

/* Return NULL, or what is wrong. */
static const char *read_arguments(int argc, char **argv, const char **project,
                                  const char **output)
{
    for (int i = 3; i < argc; ++i) {
        const bool option = cp_text_is(argv[i], "--output");
        const char **slot = option ? output : project;
        i += option ? 1 : 0;
        if (*slot != NULL || i >= argc || !value_ok(argv[i])) {
            return "Unknown or repeated option, or an option without a value.";
        }
        *slot = argv[i];
    }
    return *project == NULL || *output == NULL
        ? "A project path and --output are required." : NULL;
}

int cp_bom_cli_run(int argc, char **argv, CpContext *context, FILE *out)
{
    const char *project = NULL;
    const char *output = NULL;
    CpSink sink;
    if (argc < 3 || argv == NULL || context == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    for (int i = 3; i < argc; ++i) {
        if (cp_text_is(argv[i], "--help") || cp_text_is(argv[i], "-h")) {
            return fputs(usage, out) == EOF || fputs(help, out) == EOF
                || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL
                                    : (int)CP_STATUS_OK;
        }
    }
    const char *problem = read_arguments(argc, argv, &project, &output);
    if (problem != NULL) {
        cp_error_set(&cli_bom->error, CP_STATUS_INPUT, "invalid_input",
                     "usage", problem, usage);
    } else {
        (void)cp_bom_run(project, output, context, cli_bom);
    }
    cp_sink_file(&sink, out);
    return cp_bom_report(cli_bom, &sink) && cp_sink_flush(&sink)
        ? (int)cli_bom->error.status : (int)CP_STATUS_INTERNAL;
}
