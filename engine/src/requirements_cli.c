#include "requirements_cli.h"
#include <stdint.h>
#include "platform/platform.h"
#include "requirements_operation.h"
#include "status.h"
#include "text.h"

typedef struct {
    CpRequirementsCheckResult result;
    CpRequirementEvidence evidence[CP_REQ_OP_MAX_EVIDENCE];
    char text[CP_REQ_JSON_MAX_BYTES + 1U];
    char json[CP_REQ_OP_JSON_CAP];
} ReqCliStorage;

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static ReqCliStorage cli_state;

typedef enum {
    CLI_PARSE_OK = 0,
    CLI_PARSE_ERROR = 1,
    CLI_PARSE_LIMIT = 2
} CliParseResult;

typedef struct {
    const char *reason;
    const char *message;
} CliParseError;

typedef enum {
    CLI_READ_OK = 0,
    CLI_READ_MISSING = 1,
    CLI_READ_UNREADABLE = 2,
    CLI_READ_LIMIT = 3
} CliReadStatus;

static void cli_zero(void *object, size_t size)
{
    if (object == NULL) {
        return;
    }
    unsigned char *bytes = (unsigned char *)object;
    for (size_t i = 0U; i < size; ++i) {
        bytes[i] = 0U;
    }
}

static void cli_copy(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    size_t i = 0U;
    while (i + 1U < cap && src != NULL && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static size_t cli_text_len(const char *text, size_t cap)
{
    size_t len = 0U;
    if (text == NULL) {
        return 0U;
    }
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static bool cli_text_equal(const char *left, const char *right, size_t cap)
{
    if (left == NULL || right == NULL || cap == 0U) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
        if (left[i] == '\0') {
            return true;
        }
    }
    return false;
}

static bool cli_id_valid(const char *text)
{
    if (text == NULL) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_REQ_ID_CAP; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            return (bool)(i > 0U);
        }
        bool letter = (bool)((c >= (unsigned char)'A' && c <= (unsigned char)'Z')
                             || (c >= (unsigned char)'a'
                                 && c <= (unsigned char)'z'));
        bool digit = (bool)(c >= (unsigned char)'0' && c <= (unsigned char)'9');
        bool punctuation = (bool)(c == (unsigned char)'.'
                                  || c == (unsigned char)'_'
                                  || c == (unsigned char)'-');
        if (!letter && !digit && !punctuation) {
            return false;
        }
    }
    return false;
}

static bool cli_point_parse(const char *text, CpOperatingPoint *point)
{
    if (point == NULL) {
        return false;
    }
    *point = CP_OPERATING_NOMINAL;
    if (text == NULL) {
        return false;
    }
    if (cli_text_equal(text, "nominal", 16U)) {
        *point = CP_OPERATING_NOMINAL;
        return true;
    }
    if (cli_text_equal(text, "worst_case", 16U)) {
        *point = CP_OPERATING_WORST_CASE;
        return true;
    }
    if (cli_text_equal(text, "transient", 16U)) {
        *point = CP_OPERATING_TRANSIENT;
        return true;
    }
    return false;
}

static bool cli_mode_parse(const char *text, CpLoadMode *mode)
{
    if (mode == NULL) {
        return false;
    }
    *mode = CP_LOAD_MODE_UNSPECIFIED;
    if (text == NULL) {
        return false;
    }
    if (cli_text_equal(text, "continuous", 16U)) {
        *mode = CP_LOAD_MODE_CONTINUOUS;
        return true;
    }
    if (cli_text_equal(text, "peak", 16U)) {
        *mode = CP_LOAD_MODE_PEAK;
        return true;
    }
    return false;
}

static bool cli_source_valid(const char *text)
{
    if (text == NULL) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_REQ_SOURCE_CAP; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            return (bool)(i > 0U);
        }
        if (c < 33U || c > 126U) {
            return false;
        }
    }
    return false;
}

static bool cli_path_valid(const char *path)
{
    if (path == NULL) {
        return false;
    }
    size_t len = cli_text_len(path, (size_t)CP_PATH_CAP);
    return (bool)(len > 0U && len < (size_t)CP_PATH_CAP && cp_printable(path));
}

static bool cli_known_option(const char *arg)
{
    return (bool)(cli_text_equal(arg, "--measure", 16U)
                  || cli_text_equal(arg, "--resolve", 16U)
                  || cli_text_equal(arg, "--help", 16U)
                  || cli_text_equal(arg, "-h", 8U));
}

static bool cli_has_option_token(char **argv, int start)
{
    for (size_t i = 0U; i < 4U; ++i) {
        if (cli_known_option(argv[start + (int)i])) {
            return true;
        }
    }
    return false;
}

typedef struct {
    size_t index;
    uint64_t whole;
    uint64_t frac;
} CliNumber;

static bool cli_parse_whole(const char *text, CliNumber *number)
{
    size_t start = number->index;
    uint64_t value = UINT64_C(0);
    for (size_t count = 0U; count < 13U; ++count) {
        char c = text[number->index];
        if (c < '0' || c > '9') {
            break;
        }
        uint64_t digit = (uint64_t)(unsigned char)(c - '0');
        value = value * UINT64_C(10) + digit;
        number->index++;
    }
    if (number->index == start
        || (text[number->index] >= '0' && text[number->index] <= '9')) {
        return false;
    }
    number->whole = value;
    return true;
}

static bool cli_parse_frac(const char *text, CliNumber *number)
{
    uint64_t value = UINT64_C(0);
    size_t digits = 0U;
    if (text[number->index] != '.') {
        number->frac = UINT64_C(0);
        return true;
    }
    number->index++;
    while (text[number->index] >= '0' && text[number->index] <= '9') {
        if (digits >= 6U) {
            return false;
        }
        uint64_t digit = (uint64_t)(unsigned char)(text[number->index] - '0');
        value = value * UINT64_C(10) + digit;
        digits++;
        number->index++;
    }
    if (digits == 0U) {
        return false;
    }
    while (digits < 6U) {
        value *= UINT64_C(10);
        digits++;
    }
    number->frac = value;
    return true;
}

static bool cli_parse_micro(const char *text, int64_t *out)
{
    if (text == NULL || out == NULL) {
        return false;
    }
    *out = 0;
    CliNumber number = {0U, UINT64_C(0), UINT64_C(0)};
    bool negative = false;
    if (text[0] == '-') {
        negative = true;
        number.index = 1U;
    }
    if (!cli_parse_whole(text, &number)
        || !cli_parse_frac(text, &number)
        || text[number.index] != '\0') {
        return false;
    }
    uint64_t limit = negative ? UINT64_C(9223372036854775808)
                              : UINT64_C(9223372036854775807);
    if (number.whole > limit / UINT64_C(1000000)) {
        return false;
    }
    uint64_t micro = number.whole * UINT64_C(1000000) + number.frac;
    if (micro > limit) {
        return false;
    }
    if (!negative || micro == 0ULL) {
        *out = (int64_t)micro;
        return true;
    }
    if (micro == UINT64_C(9223372036854775808)) {
        *out = INT64_MIN;
        return true;
    }
    *out = -(int64_t)micro;
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_requirements_cli_parse_quantity(const char *value, const char *unit,
                                        CpQuantity *out)
{
    if (out == NULL) {
        return false;
    }
    out->value_micro = 0;
    out->unit = CP_UNIT_NONE;
    if (value == NULL || unit == NULL) {
        return false;
    }
    CpUnit parsed_unit = CP_UNIT_NONE;
    if (!cp_unit_parse(unit, &parsed_unit)) {
        return false;
    }
    int64_t micro = 0;
    if (!cli_parse_micro(value, &micro)) {
        return false;
    }
    out->value_micro = micro;
    out->unit = parsed_unit;
    return true;
}

static void cli_append_text(char *out, size_t cap, size_t *used,
                            const char *text)
{
    if (out == NULL || used == NULL || text == NULL || cap == 0U) {
        return;
    }
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (*used + 1U >= cap) {
            return;
        }
        out[*used] = text[i];
        *used = *used + 1U;
        out[*used] = '\0';
    }
}

static void cli_build_summary(char *out, size_t cap, const char *reason)
{
    size_t used = 0U;
    if (out == NULL || cap == 0U) {
        return;
    }
    out[0] = '\0';
    cli_append_text(out, cap, &used, "Requirements check failed: ");
    cli_append_text(out, cap, &used,
                    reason == NULL || reason[0] == '\0' ? "error" : reason);
    cli_append_text(out, cap, &used, ".");
}

static void cli_prepare_error(CpRequirementsCheckResult *result,
                              CpRequirementsOperationStatus status,
                              const char *reason, const char *message)
{
    cp_requirements_check_init(result);
    result->status = status;
    cli_copy(result->error.category, sizeof result->error.category,
             "invalid_input");
    cli_copy(result->error.reason, sizeof result->error.reason, reason);
    cli_copy(result->error.message, sizeof result->error.message, message);
    cli_build_summary(result->summary, sizeof result->summary, reason);
}

static int cli_emit_json(FILE *out, const char *json, size_t len)
{
    if (out == NULL || json == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (len > 0U && fwrite(json, 1U, len, out) != len) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (fputc('\n', out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_OK;
}

static bool cli_write_state(FILE *out)
{
    size_t len = 0U;
    if (!cp_requirements_check_write_json(&cli_state.result, cli_state.json,
                                          sizeof cli_state.json, &len)) {
        return false;
    }
    return cli_emit_json(out, cli_state.json, len) == 0;
}

static int cli_fail(FILE *out, CpRequirementsOperationStatus status,
                    const char *reason, const char *message)
{
    cli_prepare_error(&cli_state.result, status, reason, message);
    if (!cli_write_state(out)) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_INPUT;
}

static bool cli_write_help(FILE *out)
{
    const char *text =
        "Usage: copperline check requirements <file> "
        "[--measure ID POINT VALUE UNIT]... "
        "[--resolve ID POINT MODE SOURCE]\n"
        "Read-only check of structured requirements with optional measured "
        "evidence.\n"
        "POINT is nominal, worst_case or transient. MODE is continuous or peak.\n"
        "VALUE is an exact decimal with at most six fractional digits. "
        "UNIT is a supported unit name.\n"
        "Exits: 0 check ran, 2 invalid input or rejected document, 1 internal error.\n";
    if (out == NULL) {
        return false;
    }
    if (fputs(text, out) == EOF) {
        return false;
    }
    return (bool)(fflush(out) == 0);
}

static CliParseResult cli_parse_measure(int argc, char **argv, int *index,
                                        CpRequirementsCheckRequest *request,
                                        const char **message)
{
    int base = *index;
    *message = "Missing --measure arguments.";
    if (base > argc - 5) {
        return CLI_PARSE_ERROR;
    }
    if (cli_has_option_token(argv, base + 1)) {
        return CLI_PARSE_ERROR;
    }
    if (request->evidence_count >= (size_t)CP_REQ_OP_MAX_EVIDENCE) {
        *message = "Too many --measure options.";
        return CLI_PARSE_LIMIT;
    }
    const char *id = argv[base + 1];
    const char *point_text = argv[base + 2];
    const char *value_text = argv[base + 3];
    const char *unit_text = argv[base + 4];
    if (!cli_id_valid(id)) {
        *message = "Invalid --measure requirement ID.";
        return CLI_PARSE_ERROR;
    }
    CpOperatingPoint point = CP_OPERATING_NOMINAL;
    if (!cli_point_parse(point_text, &point)) {
        *message = "Invalid --measure operating point.";
        return CLI_PARSE_ERROR;
    }
    CpQuantity quantity = {0, CP_UNIT_NONE};
    if (!cp_requirements_cli_parse_quantity(value_text, unit_text, &quantity)) {
        *message = "Invalid --measure value or unit.";
        return CLI_PARSE_ERROR;
    }
    CpRequirementEvidence *item = &cli_state.evidence[request->evidence_count];
    cli_zero(item, sizeof *item);
    cli_copy(item->requirement_id, sizeof item->requirement_id, id);
    item->point = point;
    item->measured = quantity;
    request->evidence_count++;
    *index = base + 4;
    return CLI_PARSE_OK;
}

static CliParseResult cli_parse_resolve(int argc, char **argv, int *index,
                                        CpRequirementsCheckRequest *request,
                                        const char **message)
{
    int base = *index;
    *message = "Missing --resolve arguments.";
    if (base > argc - 5) {
        return CLI_PARSE_ERROR;
    }
    if (cli_has_option_token(argv, base + 1)) {
        return CLI_PARSE_ERROR;
    }
    if (request->apply_resolution) {
        *message = "Only one --resolve option is allowed.";
        return CLI_PARSE_ERROR;
    }
    const char *id = argv[base + 1];
    const char *point_text = argv[base + 2];
    const char *mode_text = argv[base + 3];
    const char *source = argv[base + 4];
    if (!cli_id_valid(id)) {
        *message = "Invalid --resolve requirement ID.";
        return CLI_PARSE_ERROR;
    }
    CpOperatingPoint point = CP_OPERATING_NOMINAL;
    if (!cli_point_parse(point_text, &point)) {
        *message = "Invalid --resolve operating point.";
        return CLI_PARSE_ERROR;
    }
    CpLoadMode mode = CP_LOAD_MODE_UNSPECIFIED;
    if (!cli_mode_parse(mode_text, &mode)) {
        *message = "Invalid --resolve mode.";
        return CLI_PARSE_ERROR;
    }
    if (!cli_source_valid(source)) {
        *message = "Invalid --resolve source.";
        return CLI_PARSE_ERROR;
    }
    request->apply_resolution = true;
    cli_copy(request->requirement_id, sizeof request->requirement_id, id);
    request->point = point;
    request->mode = mode;
    cli_copy(request->resolution_source, sizeof request->resolution_source,
             source);
    *index = base + 4;
    return CLI_PARSE_OK;
}

static bool cli_apply_measure(int argc, char **argv, int *index,
                              CpRequirementsCheckRequest *request,
                              CliParseError *error)
{
    const char *message = "Missing --measure arguments.";
    CliParseResult result = cli_parse_measure(argc, argv, index, request,
                                              &message);
    if (result == CLI_PARSE_OK) {
        return true;
    }
    error->reason = result == CLI_PARSE_LIMIT ? "limit_exceeded" : "usage";
    error->message = message;
    return false;
}

static bool cli_apply_resolve(int argc, char **argv, int *index,
                              CpRequirementsCheckRequest *request,
                              CliParseError *error)
{
    const char *message = "Missing --resolve arguments.";
    CliParseResult result = cli_parse_resolve(argc, argv, index, request,
                                              &message);
    if (result == CLI_PARSE_OK) {
        return true;
    }
    error->reason = "usage";
    error->message = message;
    return false;
}

static bool cli_usage_error(CliParseError *error, const char *message)
{
    error->reason = "usage";
    error->message = message;
    return false;
}

static bool cli_parse_one_arg(int argc, char **argv, int *index,
                              const char **path,
                              CpRequirementsCheckRequest *request,
                              CliParseError *error)
{
    const char *arg = argv[*index];
    if (cli_text_equal(arg, "--measure", 16U)) {
        return cli_apply_measure(argc, argv, index, request, error);
    }
    if (cli_text_equal(arg, "--resolve", 16U)) {
        return cli_apply_resolve(argc, argv, index, request, error);
    }
    if (arg[0] == '-') {
        return cli_usage_error(error, "Unknown option.");
    }
    if (*path != NULL) {
        return cli_usage_error(error,
            "Provide exactly one requirements file.");
    }
    if (!cli_path_valid(arg)) {
        return cli_usage_error(error, "Invalid requirements file path.");
    }
    *path = arg;
    return true;
}

static bool cli_parse_args(int argc, char **argv, const char **path_out,
                           CpRequirementsCheckRequest *request,
                           CliParseError *error)
{
    const char *path = NULL;
    for (int i = 3; i < argc; ++i) {
        if (!cli_parse_one_arg(argc, argv, &i, &path, request, error)) {
            return false;
        }
    }
    if (path == NULL) {
        return cli_usage_error(error,
            "A requirements file path is required.");
    }
    *path_out = path;
    request->evidence = request->evidence_count > 0U ? cli_state.evidence
                                                     : NULL;
    return true;
}

static CliReadStatus cli_read_file(const char *path, char *buffer,
                                   size_t max_bytes, size_t *length_out)
{
    if (path == NULL || buffer == NULL || length_out == NULL) {
        return CLI_READ_UNREADABLE;
    }
    CpPlatformFile file = {-1, NULL, false, {0}};
    CpFileResult opened = cp_platform_file_open(&file, NULL, path);
    if (opened == CP_FILE_MISSING) {
        return CLI_READ_MISSING;
    }
    if (opened != CP_FILE_OK) {
        return CLI_READ_UNREADABLE;
    }
    size_t total = 0U;
    CliReadStatus status = CLI_READ_OK;
    for (size_t step = 0U; step <= max_bytes; ++step) {
        size_t got = 0U;
        size_t want = max_bytes + 1U - total;
        if (cp_platform_file_read(&file, buffer + total, want, &got)
            != CP_FILE_OK) {
            status = CLI_READ_UNREADABLE;
            break;
        }
        if (got == 0U) {
            break;
        }
        total += got;
        if (total > max_bytes) {
            status = CLI_READ_LIMIT;
            break;
        }
    }
    if (!cp_platform_file_close(&file) && status == CLI_READ_OK) {
        status = CLI_READ_UNREADABLE;
    }
    if (status != CLI_READ_OK) {
        return status;
    }
    buffer[total] = '\0';
    *length_out = total;
    return CLI_READ_OK;
}

static int cli_read_failure(FILE *out, CliReadStatus read)
{
    if (read == CLI_READ_MISSING) {
        return cli_fail(out, CP_REQ_OP_LOAD_FAILED, "missing_file",
                        "The requirements file is missing.");
    }
    if (read == CLI_READ_LIMIT) {
        return cli_fail(out, CP_REQ_OP_LOAD_FAILED, "limit_exceeded",
                        "The requirements file exceeds 131072 bytes.");
    }
    return cli_fail(out, CP_REQ_OP_LOAD_FAILED, "unreadable_file",
                    "The requirements file could not be read.");
}

int cp_requirements_cli_run(int argc, char **argv, FILE *out)
{
    if (out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (argv == NULL || argc < 1 || argv[0] == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (argc < 2 || !cli_text_equal(argv[1], "check", 16U)) {
        return cli_fail(out, CP_REQ_OP_INVALID_ARGUMENT, "usage",
                        "Use 'copperline check requirements <file>'.");
    }
    if (argc < 3 || !cli_text_equal(argv[2], "requirements", 16U)) {
        return cli_fail(out, CP_REQ_OP_INVALID_ARGUMENT, "usage",
                        "Use 'copperline check requirements <file>'.");
    }
    if (argc == 4 && (cli_text_equal(argv[3], "--help", 16U)
                      || cli_text_equal(argv[3], "-h", 8U))) {
        return cli_write_help(out) ? (int)CP_STATUS_OK
                                   : (int)CP_STATUS_INTERNAL;
    }
    CpRequirementsCheckRequest request;
    cli_zero(&request, sizeof request);
    CliParseError error = {"usage", "Invalid arguments."};
    const char *path = NULL;
    if (!cli_parse_args(argc, argv, &path, &request, &error)) {
        return cli_fail(out, CP_REQ_OP_INVALID_ARGUMENT, error.reason,
                        error.message);
    }
    size_t text_len = 0U;
    CliReadStatus read = cli_read_file(path, cli_state.text,
                                       (size_t)CP_REQ_JSON_MAX_BYTES,
                                       &text_len);
    if (read != CLI_READ_OK) {
        return cli_read_failure(out, read);
    }
    request.text = cli_state.text;
    request.len = text_len;
    CpRequirementsOperationStatus status = cp_requirements_check_run(
        &request, &cli_state.result);
    if (!cli_write_state(out)) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (status == CP_REQ_OP_OK) {
        return (int)CP_STATUS_OK;
    }
    if (status == CP_REQ_OP_INVALID_ARGUMENT || status == CP_REQ_OP_LOAD_FAILED
        || status == CP_REQ_OP_VALIDATION_FAILED
        || status == CP_REQ_OP_RESOLUTION_FAILED) {
        return (int)CP_STATUS_INPUT;
    }
    return (int)CP_STATUS_INTERNAL;
}
