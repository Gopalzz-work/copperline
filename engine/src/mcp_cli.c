#include "mcp_cli.h"
#include <stdio.h>
#include "copperline_parts_mcp.h"
#include "mcp_server.h"
#include "platform/platform.h"
#include "status.h"
#include "text.h"

/* About 9 MiB: too large for the process stack. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpMcpServer server;

static const char usage[] =
    "Usage: copperline mcp --root <directory> [--time-limit-ms N]\n"
    "                      [--report-limit-bytes N]\n"
    "Model Context Protocol server on standard input and output. It changes no design file.\n"
    "--root is the only directory from which the tools read input files.\n"
    "--time-limit-ms bounds one tool call: 100 to 600000, default 120000.\n"
    "--report-limit-bytes bounds one report: 4096 to 4194304, default 1048576.\n"
    "Protocol revisions: 2026-07-28, 2025-11-25 and 2025-06-18.\n"
    "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
    "Exits: 0 end of input, 1 input or output failure, 2 invalid arguments.\n";

static CpStreamStatus stream_read(void *context, char *buffer, size_t cap,
                                  bool wait, size_t *got)
{
    (void)context;
    return cp_platform_stdin_read(buffer, cap, wait, got);
}

static bool stream_write(void *context, const char *data, size_t len)
{
    (void)context;
    return cp_platform_stdout_write(data, len);
}

static bool stream_clock(void *context, uint64_t *now)
{
    (void)context;
    return cp_platform_clock_ms(now);
}

static bool number_read(const char *text, size_t low, size_t high, size_t *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t value = 0U;
    size_t i = 0U;
    for (; i < 8U && text[i] >= '0' && text[i] <= '9'; ++i) {
        value = value * 10U + (size_t)(text[i] - '0');
    }
    *out = value;
    return (bool)(i > 0U && text[i] == '\0' && value >= low && value <= high);
}

static const char *root_read(const char *path, CpMcpConfig *config)
{
    if (config->root[0] != '\0') {
        return "Use --root one time.";
    }
    if (!cp_platform_path_ok(path) || !cp_platform_canonical(config->root, path)
        || cp_platform_path_kind(config->root) != CP_FS_DIR) {
        config->root[0] = '\0';
        return "The --root value is not a readable directory.";
    }
    return NULL;
}

/* Read one option and its value. Return the problem, or NULL. */
static const char *option_read(const char *name, const char *value, // NOLINT(bugprone-easily-swappable-parameters)
                               CpMcpConfig *config)
{
    size_t number = 0U;
    if (cp_text_is(name, "--root")) {
        return root_read(value, config);
    }
    if (cp_text_is(name, "--time-limit-ms")) {
        if (config->time_limit_ms != 0U
            || !number_read(value, (size_t)CP_MCP_MIN_TIME_LIMIT_MS,
                            (size_t)CP_MCP_MAX_TIME_LIMIT_MS, &number)) {
            return "Invalid or repeated --time-limit-ms value.";
        }
        config->time_limit_ms = (unsigned)number;
        return NULL;
    }
    if (cp_text_is(name, "--report-limit-bytes")) {
        if (config->report_limit != 0U
            || !number_read(value, (size_t)CP_MCP_MIN_REPORT_LIMIT,
                            (size_t)CP_MCP_REPORT_MAX, &number)) {
            return "Invalid or repeated --report-limit-bytes value.";
        }
        config->report_limit = number;
        return NULL;
    }
    return "Unknown option.";
}

static int usage_error(const char *problem)
{
    if (fputs("copperline mcp: ", stderr) == EOF
        || fputs(problem, stderr) == EOF || fputc('\n', stderr) == EOF
        || fputs(usage, stderr) == EOF) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_INPUT;
}

int cp_mcp_cli_run(int argc, char **argv)
{
    static CpMcpConfig config; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    cp_zero_bytes(&config, sizeof config);
    if (argc == 3 && (cp_text_is(argv[2], "--help")
                      || cp_text_is(argv[2], "-h"))) {
        return fputs(usage, stdout) == EOF || fflush(stdout) != 0
            ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    for (int i = 2; i < argc; i += 2) {
        const char *problem = i + 1 < argc
            ? option_read(argv[i], argv[i + 1], &config)
            : "An option has no value, or an argument is not known.";
        if (problem != NULL) {
            return usage_error(problem);
        }
    }
    if (config.root[0] == '\0') {
        return usage_error("The --root option is required.");
    }
    if (config.time_limit_ms == 0U) {
        config.time_limit_ms = (unsigned)CP_MCP_DEFAULT_TIME_LIMIT_MS;
    }
    if (config.report_limit == 0U) {
        config.report_limit = (size_t)CP_MCP_DEFAULT_REPORT_LIMIT;
    }
    config.extension = CP_PARTS_MCP;
    if (!cp_platform_stdout_open()) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (!cp_platform_stdin_open()) {
        return (int)CP_STATUS_OK;
    }
    const CpMcpIo io = {stream_read, stream_write, stream_clock, NULL};
    return cp_mcp_server_run(&server, &config, &io);
}
