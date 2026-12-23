#include "vary.h"
#include "text.h"

/* samples.csv has one form for each study, so a reader needs no choice:
 *
 *   # copperline.variation-samples.v1 study=S bench=S requirements=S models=S
 *     design=S kicad=S solver=S generator=S engine=S requested=N executed=N
 *     parameters=N                                          (all on one line)
 *   sample,state,reason,measured,measured_unit,margin,margin_unit,NAME[UNIT]...
 *   1,pass,none,2.500000,V,0.050000,V,10.012345,9.987654
 *
 * The first line has one space between two members. There is one column
 * NAME[UNIT] for each parameter, and one line for each requested sample. A
 * number has a point and six decimals, no plus sign and no unnecessary zero
 * in front. A missing value is empty. Each line ends with one line feed. In S
 * and NAME, each byte that is not an ASCII letter or digit, '.', ':', '_' or
 * '-' is '%' and two capital hexadecimal digits. Thus no name can end a field
 * or a line. */
enum {
    IDENTITY_COUNT = 9,
    MICRO_DIGITS = 6,
    LINE_HEAD = 2, /* The lines before the first sample. */
    UNIT_CAP = 8
};
static const uint64_t HASH_START = 14695981039346656037ULL;
static const char title[] = "# copperline.variation-samples.v1";
static const char columns[] =
    "sample,state,reason,measured,measured_unit,margin,margin_unit";

typedef struct {
    const char *name;
    size_t offset;
    size_t cap;
} Member;

static const Member members[IDENTITY_COUNT] = {
    {"study", offsetof(CpVaryIdentity, study), CP_SIM_HASH_CAP},
    {"bench", offsetof(CpVaryIdentity, bench), CP_SIM_HASH_CAP},
    {"requirements", offsetof(CpVaryIdentity, requirements), CP_SIM_HASH_CAP},
    {"models", offsetof(CpVaryIdentity, models), CP_SIM_HASH_CAP},
    {"design", offsetof(CpVaryIdentity, design), CP_SIM_HASH_CAP},
    {"kicad", offsetof(CpVaryIdentity, kicad), CP_NAME_CAP},
    {"solver", offsetof(CpVaryIdentity, solver), CP_NAME_CAP},
    {"generator", offsetof(CpVaryIdentity, generator), CP_SIM_ID_CAP},
    {"engine", offsetof(CpVaryIdentity, engine), CP_SIM_ID_CAP}};

static const char *member_text(const CpVaryIdentity *identity, size_t index)
{
    return (const char *)identity + members[index].offset;
}

/* Rules that the writer and the reader share */

static bool is_plain(char c)
{
    return (bool)((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')
                  || (c >= 'a' && c <= 'z') || c == '.' || c == ':'
                  || c == '_' || c == '-');
}

/* A margin is 0 or more inside the limits, and negative for a violation. An
 * event that did not occur is a violation without a value, and a limit inside
 * the uncertainty of the value can have each margin. */
static bool margin_ok(const CpVaryResult *r)
{
    if (r->has_margin && !r->has_measured) {
        return false;
    }
    if (r->state == CP_EVIDENCE_PASS) {
        return (bool)(r->has_margin && r->margin.value_micro >= 0);
    }
    return (bool)(r->state != CP_EVIDENCE_FAIL || !r->has_margin
                  || r->margin.value_micro < 0);
}

/* A sample that did not run has no result. Each other sample has a reason if
 * it did not pass, and a value and a margin if it did. */
static bool result_ok(const CpVaryResult *r, bool executed)
{
    const bool quiet = (bool)(r->reason == CP_SIM_REASON_NONE);
    if (!executed) {
        return (bool)(r->state == CP_EVIDENCE_NOT_CHECKED
                      && r->reason == CP_SIM_REASON_NOT_RUN
                      && !r->has_measured && !r->has_margin);
    }
    if (!margin_ok(r)) {
        return false;
    }
    if (r->state == CP_EVIDENCE_PASS) {
        return (bool)(quiet && r->has_measured);
    }
    return (bool)((r->state == CP_EVIDENCE_FAIL
                   || r->state == CP_EVIDENCE_NOT_CHECKED)
                  && !quiet && r->reason != CP_SIM_REASON_NOT_RUN
                  && (int)r->reason > 0 && r->reason < CP_SIM_REASON_COUNT);
}

static bool counts_ok(size_t requested, size_t executed, size_t parameters) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(requested > 0U && requested <= (size_t)CP_VARY_MAX_RUNS
                  && executed <= requested && parameters > 0U
                  && parameters <= (size_t)CP_VARY_MAX_PARAMETERS);
}

/* Writer */

static bool terminated(const char *text, size_t cap)
{
    for (size_t i = 0U; i < cap; ++i) {
        if (text[i] == '\0') {
            return true;
        }
    }
    return false;
}

static bool known_unit(CpUnit unit)
{
    CpDimension dimension = CP_DIM_NONE;
    return cp_unit_dimension(unit, &dimension);
}

static bool component_before(const CpVaryStudy *study, size_t index)
{
    for (size_t i = 0U; i < index; ++i) {
        if (cp_text_is(study->parameters[i].component,
                       study->parameters[index].component)) {
            return true;
        }
    }
    return false;
}

static bool columns_ok(const CpVaryStudy *study)
{
    for (size_t i = 0U; i < study->parameter_count; ++i) {
        const CpVaryParameter *p = &study->parameters[i];
        if (!terminated(p->component, sizeof p->component)
            || p->component[0] == '\0' || !known_unit(p->nominal.unit)
            || component_before(study, i)) {
            return false;
        }
    }
    return true;
}

/* The values of a sample that did not run can be unknown: then none of them
 * has a unit. */
static bool values_known(const CpVaryResult *r)
{
    return (bool)(r->values[0].unit != CP_UNIT_NONE);
}

static bool sample_ok(const CpVaryRun *run, size_t index)
{
    const CpVaryResult *r = &run->samples[index];
    const bool executed = (bool)(index < run->executed);
    const bool known = values_known(r);
    if (!result_ok(r, executed) || (executed && !known)
        || (r->has_measured && !known_unit(r->measured.unit))
        || (r->has_margin && !known_unit(r->margin.unit))) {
        return false;
    }
    for (size_t i = 0U; i < run->study.parameter_count; ++i) {
        const CpUnit unit = known ? run->study.parameters[i].nominal.unit
                                  : CP_UNIT_NONE;
        if (r->values[i].unit != unit) {
            return false;
        }
    }
    return true;
}

static bool run_ok(const CpVaryRun *run)
{
    if (!counts_ok(run->study.runs, run->executed, run->study.parameter_count)
        || !columns_ok(&run->study)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)IDENTITY_COUNT; ++i) {
        if (!terminated(member_text(&run->identity, i), members[i].cap)) {
            return false;
        }
    }
    for (size_t i = 0U; i < run->study.runs; ++i) {
        if (!sample_ok(run, i)) {
            return false;
        }
    }
    return true;
}

static void put_name(CpSink *sink, const char *name)
{
    static const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        const unsigned byte = (unsigned char)name[i];
        if (is_plain(name[i])) {
            cp_sink_char(sink, name[i]);
        } else {
            cp_sink_char(sink, '%');
            cp_sink_char(sink, hex[byte / 16U]);
            cp_sink_char(sink, hex[byte % 16U]);
        }
    }
}

static void put_count(CpSink *sink, uint64_t value)
{
    char digits[24] = {0};
    CpText text = {NULL, 0U, 0U, false};
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    cp_sink_text(sink, digits);
}

static void put_micro(CpSink *sink, int64_t value)
{
    const uint64_t scale = (uint64_t)CP_QUANTITY_SCALE;
    const uint64_t size = value < 0 ? (uint64_t)(-(value + 1)) + 1U
                                    : (uint64_t)value;
    uint64_t digit = scale / 10U;
    if (value < 0) {
        cp_sink_char(sink, '-');
    }
    put_count(sink, size / scale);
    cp_sink_char(sink, '.');
    for (size_t i = 0U; i < (size_t)MICRO_DIGITS; ++i) {
        cp_sink_char(sink, (char)('0' + (int)(size / digit % 10U)));
        digit = digit > 1U ? digit / 10U : 1U;
    }
}

/* A value and its unit, each after a comma. */
static void put_quantity(CpSink *sink, bool known, const CpQuantity *value)
{
    cp_sink_char(sink, ',');
    if (known) {
        put_micro(sink, value->value_micro);
    }
    cp_sink_char(sink, ',');
    if (known) {
        cp_sink_text(sink, cp_unit_name(value->unit));
    }
}

static void put_head(CpSink *sink, const CpVaryRun *run)
{
    cp_sink_text(sink, title);
    for (size_t i = 0U; i < (size_t)IDENTITY_COUNT; ++i) {
        cp_sink_char(sink, ' ');
        cp_sink_text(sink, members[i].name);
        cp_sink_char(sink, '=');
        put_name(sink, member_text(&run->identity, i));
    }
    cp_sink_text(sink, " requested=");
    put_count(sink, run->study.runs);
    cp_sink_text(sink, " executed=");
    put_count(sink, run->executed);
    cp_sink_text(sink, " parameters=");
    put_count(sink, run->study.parameter_count);
    cp_sink_char(sink, '\n');
    cp_sink_text(sink, columns);
    for (size_t i = 0U; i < run->study.parameter_count; ++i) {
        const CpVaryParameter *p = &run->study.parameters[i];
        cp_sink_char(sink, ',');
        put_name(sink, p->component);
        cp_sink_char(sink, '[');
        cp_sink_text(sink, cp_unit_name(p->nominal.unit));
        cp_sink_char(sink, ']');
    }
    cp_sink_char(sink, '\n');
}

static void put_sample(CpSink *sink, const CpVaryRun *run, size_t index)
{
    const CpVaryResult *r = &run->samples[index];
    put_count(sink, index + 1U);
    cp_sink_char(sink, ',');
    cp_sink_text(sink, cp_evidence_state_name(r->state));
    cp_sink_char(sink, ',');
    cp_sink_text(sink, cp_sim_reason_name(r->reason));
    put_quantity(sink, r->has_measured, &r->measured);
    put_quantity(sink, r->has_margin, &r->margin);
    for (size_t i = 0U; i < run->study.parameter_count; ++i) {
        cp_sink_char(sink, ',');
        if (values_known(r)) {
            put_micro(sink, r->values[i].value_micro);
        }
    }
    cp_sink_char(sink, '\n');
}

bool cp_vary_samples_write(const CpVaryRun *run, CpSink *sink)
{
    if (run == NULL || sink == NULL || !run_ok(run)) {
        return false;
    }
    put_head(sink, run);
    for (size_t i = 0U; i < run->study.runs && !sink->failed; ++i) {
        put_sample(sink, run, i);
    }
    return (bool)(!sink->failed && !cp_sink_overflowed(sink));
}

/* Reader. Each function takes one part at the start of the rest. After the
 * first part that is wrong, failed stays true and the functions do nothing. */

typedef struct {
    const char *text;
    size_t length;
    size_t at;
    bool failed;
} Cursor;

/* The next character, or 0 at the end. */
static char next(const Cursor *c)
{
    return (char)(!c->failed && c->at < c->length ? c->text[c->at] : '\0');
}

/* Take this character if it is the next one. */
static bool accept(Cursor *c, char wanted)
{
    const bool found = (bool)(!c->failed && c->at < c->length
                              && c->text[c->at] == wanted);
    if (found) {
        c->at++;
    }
    return found;
}

static void expect_char(Cursor *c, char wanted)
{
    if (!accept(c, wanted)) {
        c->failed = true;
    }
}

static void expect(Cursor *c, const char *wanted)
{
    for (size_t i = 0U; wanted[i] != '\0' && !c->failed; ++i) {
        expect_char(c, wanted[i]);
    }
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* A whole number up to most, without an unnecessary zero in front. */
static uint64_t take_count(Cursor *c, uint64_t most)
{
    uint64_t value = 0U;
    if (!is_digit(next(c)) || (accept(c, '0') && is_digit(next(c)))) {
        c->failed = true;
    }
    while (is_digit(next(c))) {
        const uint64_t digit = (uint64_t)(next(c) - '0');
        if (value > most / 10U || digit > most - value * 10U) {
            c->failed = true;
            return 0U;
        }
        value = value * 10U + digit;
        c->at++;
    }
    return value;
}

static int64_t take_micro(Cursor *c)
{
    const uint64_t scale = (uint64_t)CP_QUANTITY_SCALE;
    const bool negative = accept(c, '-');
    const uint64_t most = (uint64_t)INT64_MAX + (negative ? 1U : 0U);
    const uint64_t whole = take_count(c, most / scale);
    uint64_t part = 0U;
    expect_char(c, '.');
    for (size_t i = 0U; i < (size_t)MICRO_DIGITS; ++i) {
        const char digit = next(c);
        if (!is_digit(digit)) {
            c->failed = true;
            return 0;
        }
        part = part * 10U + (uint64_t)(digit - '0');
        c->at++;
    }
    const uint64_t size = whole * scale + part;
    if (size > most || (negative && size == 0U)) {
        c->failed = true;
        return 0;
    }
    return negative ? -(int64_t)(size - 1U) - 1 : (int64_t)size;
}

/* The value of a capital hexadecimal digit, or 16. */
static unsigned hex_value(char c)
{
    if (is_digit(c)) {
        return (unsigned)(c - '0');
    }
    return c >= 'A' && c <= 'F' ? (unsigned)(c - 'A') + 10U : 16U;
}

/* The byte after '%'. A byte that needs no escape is wrong here. */
static char take_escape(Cursor *c)
{
    const unsigned high = hex_value(next(c));
    c->at++;
    const unsigned low = hex_value(next(c));
    c->at++;
    const char value = (char)(unsigned char)((high * 16U + low) & 255U);
    if (high > 15U || low > 15U || value == '\0' || is_plain(value)) {
        c->failed = true;
    }
    return value;
}

static void take_name(Cursor *c, char *out, size_t cap)
{
    size_t used = 0U;
    while (used < cap && (is_plain(next(c)) || next(c) == '%')) {
        if (accept(c, '%')) {
            out[used] = take_escape(c);
        } else {
            out[used] = next(c);
            c->at++;
        }
        used++;
    }
    if (used >= cap) {
        c->failed = true;
        used = 0U;
    }
    out[used] = '\0';
}

static CpUnit take_unit(Cursor *c)
{
    char name[UNIT_CAP] = {0};
    CpUnit unit = CP_UNIT_NONE;
    take_name(c, name, sizeof name);
    if (!cp_unit_parse(name, &unit)) {
        c->failed = true;
    }
    return unit;
}

/* A value and its unit, each after a comma. Return false if both are empty. */
static bool take_quantity(Cursor *c, CpQuantity *out)
{
    out->value_micro = 0;
    out->unit = CP_UNIT_NONE;
    expect_char(c, ',');
    if (accept(c, ',')) {
        return false;
    }
    out->value_micro = take_micro(c);
    expect_char(c, ',');
    out->unit = take_unit(c);
    return true;
}

static CpEvidenceState take_state(Cursor *c)
{
    static const CpEvidenceState states[] = {
        CP_EVIDENCE_NOT_CHECKED, CP_EVIDENCE_PASS, CP_EVIDENCE_FAIL};
    char name[CP_SIM_ID_CAP] = {0};
    take_name(c, name, sizeof name);
    for (size_t i = 0U; i < sizeof states / sizeof states[0]; ++i) {
        if (cp_text_is(name, cp_evidence_state_name(states[i]))) {
            return states[i];
        }
    }
    c->failed = true;
    return CP_EVIDENCE_NOT_CHECKED;
}

static CpSimReason take_reason(Cursor *c)
{
    char name[CP_SIM_ID_CAP] = {0};
    take_name(c, name, sizeof name);
    for (int i = 0; i < (int)CP_SIM_REASON_COUNT; ++i) {
        if (cp_text_is(name, cp_sim_reason_name((CpSimReason)i))) {
            return (CpSimReason)i;
        }
    }
    c->failed = true;
    return CP_SIM_REASON_NONE;
}

static void take_identity(Cursor *c, CpVaryEarlier *earlier)
{
    expect(c, title);
    for (size_t i = 0U; i < (size_t)IDENTITY_COUNT; ++i) {
        expect_char(c, ' ');
        expect(c, members[i].name);
        expect_char(c, '=');
        take_name(c, (char *)&earlier->identity + members[i].offset,
                  members[i].cap);
    }
    expect(c, " requested=");
    earlier->requested = (size_t)take_count(c, (uint64_t)CP_VARY_MAX_RUNS);
    expect(c, " executed=");
    earlier->executed = (size_t)take_count(c, (uint64_t)CP_VARY_MAX_RUNS);
    expect(c, " parameters=");
    earlier->parameter_count =
        (size_t)take_count(c, (uint64_t)CP_VARY_MAX_PARAMETERS);
    expect_char(c, '\n');
    if (!counts_ok(earlier->requested, earlier->executed,
                   earlier->parameter_count)) {
        c->failed = true;
    }
}

static bool name_before(char names[][CP_SIM_ID_CAP], size_t index)
{
    for (size_t i = 0U; i < index; ++i) {
        if (cp_text_is(names[i], names[index])) {
            return true;
        }
    }
    return false;
}

/* The null byte ends each text, so two lists never give the same bytes. */
static void hash_column(uint64_t *hash, const char *name, CpUnit unit)
{
    static const unsigned char end[1] = {0U};
    cp_hash_fnv1a_text(hash, name);
    cp_hash_fnv1a_update(hash, end, sizeof end);
    cp_hash_fnv1a_text(hash, cp_unit_name(unit));
    cp_hash_fnv1a_update(hash, end, sizeof end);
}

bool cp_vary_columns(const CpVaryStudy *study, char out[CP_SIM_HASH_CAP])
{
    uint64_t hash = HASH_START;
    for (size_t i = 0U; i < study->parameter_count; ++i) {
        hash_column(&hash, study->parameters[i].component,
                    study->parameters[i].nominal.unit);
    }
    return cp_hash_format(out, hash);
}

static void take_columns(Cursor *c, size_t count,
                         CpUnit units[CP_VARY_MAX_PARAMETERS],
                         char columns_hash[CP_SIM_HASH_CAP])
{
    char names[CP_VARY_MAX_PARAMETERS][CP_SIM_ID_CAP] = {{0}};
    uint64_t hash = HASH_START;
    expect(c, columns);
    for (size_t i = 0U; i < count && !c->failed; ++i) {
        expect_char(c, ',');
        take_name(c, names[i], sizeof names[i]);
        expect_char(c, '[');
        units[i] = take_unit(c);
        expect_char(c, ']');
        if (names[i][0] == '\0' || name_before(names, i)) {
            c->failed = true;
        } else {
            hash_column(&hash, names[i], units[i]);
        }
    }
    expect_char(c, '\n');
    if (!cp_hash_format(columns_hash, hash)) {
        c->failed = true;
    }
}

/* The parameters of a sample: all of them, or none if it did not run. */
static void take_values(Cursor *c, const CpUnit *units, size_t count,
                        bool executed, CpVaryResult *out)
{
    bool known = true;
    for (size_t i = 0U; i < count && !c->failed; ++i) {
        expect_char(c, ',');
        if (i == 0U) {
            known = (bool)(executed || is_digit(next(c)) || next(c) == '-');
        }
        if (known) {
            out->values[i].value_micro = take_micro(c);
            out->values[i].unit = units[i];
        }
    }
    expect_char(c, '\n');
}

static void take_sample(Cursor *c, const CpUnit *units, size_t index,
                        CpVaryEarlier *earlier)
{
    CpVaryResult *out = &earlier->samples[index];
    const bool executed = (bool)(index < earlier->executed);
    cp_zero_bytes(out, sizeof *out);
    if (take_count(c, (uint64_t)CP_VARY_MAX_RUNS) != (uint64_t)index + 1U) {
        c->failed = true;
    }
    expect_char(c, ',');
    out->state = take_state(c);
    expect_char(c, ',');
    out->reason = take_reason(c);
    out->has_measured = take_quantity(c, &out->measured);
    out->has_margin = take_quantity(c, &out->margin);
    if (!result_ok(out, executed)) {
        c->failed = true;
    }
    take_values(c, units, earlier->parameter_count, executed, out);
}

static bool refuse(CpVaryEarlier *earlier, CpError *error, size_t line)
{
    char message[CP_ERROR_CAP] = {0};
    CpText text = {NULL, 0U, 0U, false};
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "The samples.csv of the earlier study is not valid. Its line ");
    cp_text_uint(&text, line);
    cp_text_add(&text, " is not a line that Copperline wrote for this study.");
    if (earlier != NULL) {
        cp_zero_bytes(&earlier->identity, sizeof earlier->identity);
        earlier->requested = 0U;
        earlier->executed = 0U;
        earlier->parameter_count = 0U;
        earlier->columns[0] = '\0';
    }
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_replay",
        message, "Use the unchanged output directory of an earlier study.");
    return false;
}

/* After a refusal, earlier has no samples. Only the samples below requested
 * are set. */
bool cp_vary_samples_read(const char *text, size_t length,
                          CpVaryEarlier *earlier, CpError *error)
{
    CpUnit units[CP_VARY_MAX_PARAMETERS] = {CP_UNIT_NONE};
    Cursor c = {text, length, 0U, false};
    if (text == NULL || earlier == NULL || length > (size_t)CP_VARY_CSV_CAP) {
        return refuse(earlier, error, 1U);
    }
    take_identity(&c, earlier);
    if (c.failed) {
        return refuse(earlier, error, 1U);
    }
    take_columns(&c, earlier->parameter_count, units, earlier->columns);
    if (c.failed) {
        return refuse(earlier, error, 2U);
    }
    const size_t requested = earlier->requested;
    for (size_t i = 0U; i < requested; ++i) {
        take_sample(&c, units, i, earlier);
        if (c.failed) {
            return refuse(earlier, error, i + (size_t)LINE_HEAD + 1U);
        }
    }
    return c.at == length
        || refuse(earlier, error, requested + (size_t)LINE_HEAD + 1U);
}

/* Comparison */

const char *cp_vary_identity_differs(const CpVaryIdentity *left,
                                     const CpVaryIdentity *right)
{
    for (size_t i = 0U; i < (size_t)IDENTITY_COUNT; ++i) {
        if (left == NULL || right == NULL
            || !cp_text_is(member_text(left, i), member_text(right, i))) {
            return members[i].name;
        }
    }
    return NULL;
}

/* The size of left - right. */
static uint64_t distance(int64_t left, int64_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return left > right ? (uint64_t)left - (uint64_t)right
                        : (uint64_t)right - (uint64_t)left;
}

/* The difference in the finer one of the two units, so that it is exact.
 * False for two dimensions, or for a number that is too large. */
static bool find_difference(const CpQuantity *left, const CpQuantity *right,
                            CpQuantity *out)
{
    const CpQuantity units[2] = {{INT64_C(1), left->unit},
                                 {INT64_C(1), right->unit}};
    int64_t scales[2] = {0, 0};
    int order = 0;
    if (!cp_quantity_compare(&units[0], &units[1], &order)
        || !cp_quantity_canonical(&units[0], &scales[0])
        || !cp_quantity_canonical(&units[1], &scales[1])) {
        return false;
    }
    const CpQuantity *fine = order <= 0 ? left : right;
    const CpQuantity *coarse = order <= 0 ? right : left;
    const int64_t ratio = order <= 0 ? scales[1] / scales[0]
                                     : scales[0] / scales[1];
    if (coarse->value_micro > INT64_MAX / ratio
        || coarse->value_micro < INT64_MIN / ratio) {
        return false;
    }
    const uint64_t size = distance(fine->value_micro,
                                   coarse->value_micro * ratio);
    if (size > (uint64_t)INT64_MAX) {
        return false;
    }
    out->value_micro = (int64_t)size;
    out->unit = fine->unit;
    return true;
}

/* A comparison that is not possible counts as above. */
static bool is_above(const CpQuantity *value, const CpQuantity *limit)
{
    int order = 0;
    if (value->unit == limit->unit) {
        return (bool)(value->value_micro > limit->value_micro);
    }
    return (bool)(!cp_quantity_compare(value, limit, &order) || order > 0);
}

/* True if the two measured values agree. The largest difference is also kept
 * for samples that are different for another reason. */
static bool measured_agrees(const CpVaryResult *first, const CpVaryResult *later,
                            const CpQuantity *tolerance, CpVaryReplay *replay)
{
    CpQuantity difference = {0, CP_UNIT_NONE};
    if (!first->has_measured || !later->has_measured) {
        return (bool)(first->has_measured == later->has_measured);
    }
    if (!find_difference(&first->measured, &later->measured, &difference)) {
        return false;
    }
    if (!replay->has_largest || is_above(&difference, &replay->largest)) {
        replay->has_largest = true;
        replay->largest = difference;
    }
    return (bool)(!is_above(&difference, tolerance));
}

/* The identity has the limits, so the margins agree if the measured values do.
 * Each of the two margins has its own rounding. */
static bool margin_agrees(const CpVaryResult *first, const CpVaryResult *later,
                          const CpVaryRun *run)
{
    CpQuantity difference = {0, CP_UNIT_NONE};
    if (!first->has_margin || !later->has_margin) {
        return (bool)(first->has_margin == later->has_margin);
    }
    if (!find_difference(&first->margin, &later->margin, &difference)) {
        return false;
    }
    difference.value_micro -= difference.value_micro > 0 ? 1 : 0;
    return (bool)(!is_above(&difference, &run->study.replay_tolerance));
}

static bool values_agree(const CpVaryResult *first, const CpVaryResult *later,
                         size_t count)
{
    static const uint64_t most = 2U; /* Millionths of the unit. */
    for (size_t i = 0U; i < count; ++i) {
        if (first->values[i].unit != later->values[i].unit
            || distance(first->values[i].value_micro,
                        later->values[i].value_micro) > most) {
            return false;
        }
    }
    return true;
}

void cp_vary_compare(const CpVaryEarlier *earlier, CpVaryRun *run)
{
    if (run == NULL) {
        return;
    }
    CpVaryReplay *replay = &run->replay;
    cp_zero_bytes(replay, sizeof *replay);
    if (earlier == NULL) {
        return;
    }
    const size_t count = run->study.parameter_count;
    replay->state = CP_VARY_REPLAY_DIFFERENT;
    if (!counts_ok(run->study.runs, run->executed, count)
        || !counts_ok(earlier->requested, earlier->executed, count)
        || earlier->parameter_count != count) {
        return;
    }
    replay->compared = earlier->executed < run->executed ? earlier->executed
                                                         : run->executed;
    for (size_t i = 0U; i < replay->compared; ++i) {
        const CpVaryResult *first = &earlier->samples[i];
        const CpVaryResult *later = &run->samples[i];
        const bool measured = measured_agrees(
            first, later, &run->study.replay_tolerance, replay);
        if (!measured || !margin_agrees(first, later, run)
            || first->state != later->state || first->reason != later->reason
            || !values_agree(first, later, count)) {
            replay->different++;
            replay->first_different = replay->first_different == 0U
                ? i + 1U : replay->first_different;
        }
    }
    if (replay->different > 0U || earlier->requested != run->study.runs) {
        return;
    }
    replay->state = earlier->executed < earlier->requested
            || run->executed < run->study.runs
        ? CP_VARY_REPLAY_INCOMPLETE : CP_VARY_REPLAY_EQUAL;
}
