#include "stock_cli.h"
#include "status.h"
#include "stock.h"
#include "stock_report.h"
#include "text.h"

/* The file text and the tree are too large for the process stack. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpStockWork cli_work;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpStockCheck cli_check;

static bool path_valid(const char *path)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && path[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && path[0] != '-' && cp_printable(path));
}

static int write_help(FILE *out)
{
    const char *text =
        "Usage: copperline check stock <request.json> [--response <response.json>]\n"
        "                              [--max-age-hours N]\n"
        "                              [--as-of <YYYY-MM-DDTHH:MM:SSZ>]\n"
        "Read-only, offline comparison of the quantities for a build with the\n"
        "stock in one saved provider response. It is not an electrical check.\n"
        "Copperline does not order, reserve or replace a part.\n"
        "--response gives the saved response. Without it, each item is unknown,\n"
        "because live lookup is off and not verified.\n"
        "--max-age-hours is the largest age of the response, from 1 to 168.\n"
        "The default is 24.\n"
        "--as-of gives the time of the check. The default is the system clock.\n"
        "Exits: 0 sufficient stock for each item, 1 internal error,\n"
        "       2 invalid input, 3 insufficient, zero or unknown stock.\n";
    if (fputs(text, out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_OK;
}

static int usage_error(FILE *out, const char *message)
{
    cp_zero_bytes(&cli_check, sizeof cli_check);
    cp_error_set(&cli_check.error, CP_STATUS_INPUT, "invalid_input", "usage",
        message,
        "Usage: copperline check stock <request.json> [--response <response.json>] [--max-age-hours N] [--as-of <YYYY-MM-DDTHH:MM:SSZ>]");
    return cp_stock_report_write(&cli_check, out) ? (int)CP_STATUS_INPUT
                                                  : (int)CP_STATUS_INTERNAL;
}

typedef struct {
    CpStockCheckRequest request;
    const char *problem;
    bool help;
} CliArguments;

/* Read one to three digits. Return 0 for each other text. */
static unsigned read_hours(const char *text)
{
    unsigned value = 0U;
    size_t length = 0U;
    while (length < 3U && text[length] >= '0' && text[length] <= '9') {
        value = value * 10U + (unsigned)(text[length] - '0');
        length++;
    }
    bool valid = (bool)(length > 0U && text[length] == '\0' && text[0] != '0'
                        && value <= (unsigned)CP_STOCK_MAX_AGE_HOURS);
    return valid ? value : 0U;
}

static void set_response(CliArguments *a, const char *value)
{
    if (a->request.response_path != NULL || value == NULL
        || !path_valid(value)) {
        a->problem = "Invalid, missing or repeated --response value.";
        return;
    }
    a->request.response_path = value;
}

static void set_hours(CliArguments *a, const char *value)
{
    unsigned hours = value == NULL ? 0U : read_hours(value);
    if (a->request.max_age_hours != 0U || hours == 0U) {
        a->problem = "State --max-age-hours one time, with a whole number from 1 to 168.";
        return;
    }
    a->request.max_age_hours = hours;
}

static void set_time(CliArguments *a, const char *value)
{
    int64_t seconds = 0;
    if (a->request.clock.known || value == NULL
        || !cp_stock_time_parse(value, &seconds)) {
        a->problem = "State --as-of one time, with a UTC time such as 2026-12-01T12:00:00Z.";
        return;
    }
    a->request.clock = cp_stock_clock_from(seconds, true);
}

/* Read the argument at index. Return the index of its last value. */
static int read_argument(int argc, char **argv, int index, CliArguments *a)
{
    const char *arg = argv[index];
    const char *value = index + 1 < argc ? argv[index + 1] : NULL;
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (cp_text_is(arg, "--response")) {
        set_response(a, value);
        return index + 1;
    }
    if (cp_text_is(arg, "--max-age-hours")) {
        set_hours(a, value);
        return index + 1;
    }
    if (cp_text_is(arg, "--as-of")) {
        set_time(a, value);
        return index + 1;
    }
    if (arg[0] == '-') {
        a->problem = "Unknown option.";
    } else if (a->request.request_path != NULL || !path_valid(arg)) {
        a->problem = "Provide exactly one stock request path.";
    } else {
        a->request.request_path = arg;
    }
    return index;
}

int cp_stock_cli_run(int argc, char **argv, FILE *out)
{
    if (argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    CliArguments arguments;
    cp_zero_bytes(&arguments, sizeof arguments);
    for (int i = 3; i < argc && arguments.problem == NULL && !arguments.help;
         ++i) {
        i = read_argument(argc, argv, i, &arguments);
    }
    if (arguments.help) {
        return write_help(out);
    }
    if (arguments.problem == NULL && arguments.request.request_path == NULL) {
        arguments.problem = "A stock request path is required.";
    }
    if (arguments.problem != NULL) {
        return usage_error(out, arguments.problem);
    }
    if (arguments.request.max_age_hours == 0U) {
        arguments.request.max_age_hours = (unsigned)CP_STOCK_DEFAULT_AGE_HOURS;
    }
    if (!arguments.request.clock.known) {
        arguments.request.clock = cp_stock_clock_now();
    }
    CpStatus status = cp_stock_check_run(&arguments.request, &cli_work,
                                         &cli_check);
    if (!cp_stock_report_write(&cli_check, out)) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)status;
}
