/* Reference circuit tests: interval arithmetic, the circuit file, the design
 * file and the binding. The working directory is the repository root. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/reference_binding.h"
#include "../src/reference_check.h"
#include "../src/reference_design.h"
#include "../src/reference_math.h"
#include "../src/reference_pattern.h"
#include "../src/requirements.h"

enum { TEXT_CAP = CP_JSON_TREE_MAX_BYTES + 2, SAMPLES = 20000 };

#define EXAMPLE "reference-circuits/adjustable-linear-regulator/"

static char g_circuit[TEXT_CAP];
static char g_design[TEXT_CAP];
static char g_requirements[TEXT_CAP];
static char g_text[TEXT_CAP];
static CpJsonTree g_tree;
static CpRefPattern g_pattern;
static CpRefPattern g_changed;
static CpRefDesign g_loaded;
static CpRefRequirements g_needs;
static CpRefBinding g_binding;
static CpRefError g_error;

typedef struct {
    int failures;
    int checks;
} TestState;

static void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s\n", label);
    }
}

static bool read_file(const char *path, char *out)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t len = fread(out, 1U, TEXT_CAP - 1U, file);
    bool ok = (bool)(ferror(file) == 0);
    out[len] = '\0';
    return (bool)(fclose(file) == 0 && ok && len > 0U);
}

/* Copy base with the first occurrence of find after the text from replaced. */
static bool replace_after(const char *base, const char *from, const char *find,
                          const char *with)
{
    const char *start = strstr(base, from);
    const char *at = start == NULL ? NULL : strstr(start, find);
    if (at == NULL) {
        return false;
    }
    int written = snprintf(g_text, sizeof g_text, "%.*s%s%s",
                           (int)(at - base), base, with, at + strlen(find));
    return (bool)(written > 0 && (size_t)written < sizeof g_text);
}

/* Arithmetic */

static CpRefRange range_of(int64_t low, int64_t high, const char *unit,
                           size_t index)
{
    const int64_t bounds[2] = {low, high};
    CpRefRange range;
    (void)cp_ref_range_make(bounds, cp_ref_unit_find(unit), index, &range);
    return range;
}

static void expect_range(TestState *t, CpRefOp op, const CpRefRange operands[2],
                         const char *const expected[3])
{
    CpRefRange out;
    char text[CP_REF_NUMBER_CAP];
    const CpRefUnit *unit = cp_ref_unit_find(expected[2]);
    check_cond(t, cp_ref_range_apply(op, &operands[0], &operands[1], &out)
                      == CP_REF_MATH_OK, expected[0]);
    check_cond(t, cp_ref_dims_equal(&out.dims, &unit->dims), expected[2]);
    check_cond(t, (bool)(cp_ref_number_format(&out.lo, unit, false, text)
                         && strcmp(text, expected[0]) == 0), expected[0]);
    check_cond(t, (bool)(cp_ref_number_format(&out.hi, unit, true, text)
                         && strcmp(text, expected[1]) == 0), expected[1]);
}

static void test_operations(TestState *t)
{
    const CpRefRange volt[2] = {range_of(1000000, 2000000, "V", 1U),
                                range_of(-3000000, 4000000, "V", 2U)};
    const CpRefRange load[2] = {range_of(1000000, 2000000, "V", 1U),
                                range_of(3000000, 3000000, "ohm", 2U)};
    const CpRefRange fall[2] = {range_of(-2000000, -1000000, "V", 1U),
                                range_of(4000000, 8000000, "ohm", 2U)};
    const char *const sum[3] = {"-2", "6", "V"};
    const char *const less[3] = {"-3", "5", "V"};
    const char *const current[3] = {"333.333333", "666.666667", "mA"};
    const char *const negative[3] = {"-500", "-125", "mA"};
    expect_range(t, CP_REF_OP_ADD, volt, sum);
    expect_range(t, CP_REF_OP_SUBTRACT, volt, less);
    expect_range(t, CP_REF_OP_DIVIDE, load, current);
    expect_range(t, CP_REF_OP_DIVIDE, fall, negative);
    CpRefRange out;
    const CpRefRange square = {.lo = {-3, 0}, .hi = {4, 0}};
    check_cond(t, (bool)(cp_ref_range_apply(CP_REF_OP_MULTIPLY, &square,
                                            &square, &out) == CP_REF_MATH_OK
                         && out.lo.mant == -12 && out.hi.mant == 16),
               "corners of a mixed product");
}

static void test_refusals(TestState *t)
{
    const CpRefRange volt = range_of(1000000, 2000000, "V", 1U);
    const CpRefRange ampere = range_of(1000000, 2000000, "A", 2U);
    const CpRefRange around = range_of(-1, 1, "A", 2U);
    const CpRefRange zero = range_of(0, 1, "A", 2U);
    CpRefRange out;
    CpRefRange value = range_of(1000000, 1000000, "V", 3U);
    const int64_t digits[2] = {1000000000000000000, 1000000000000000000};
    const int64_t turned[2] = {2, 1};
    check_cond(t, cp_ref_range_apply(CP_REF_OP_ADD, &volt, &ampere, &out)
                      == CP_REF_MATH_UNIT, "a sum of two dimensions");
    check_cond(t, cp_ref_range_apply(CP_REF_OP_DIVIDE, &volt, &around, &out)
                      == CP_REF_MATH_ZERO, "zero in the divisor");
    check_cond(t, cp_ref_range_apply(CP_REF_OP_DIVIDE, &volt, &zero, &out)
                      == CP_REF_MATH_ZERO, "zero at the edge of the divisor");
    check_cond(t, !cp_ref_range_make(digits, cp_ref_unit_find("V"), 1U, &out),
               "19 digits");
    check_cond(t, !cp_ref_range_make(turned, cp_ref_unit_find("V"), 1U, &out),
               "turned bounds");
    check_cond(t, !cp_ref_range_tolerance(&value, 100000000, 3U),
               "a tolerance of 100 percent");
    check_cond(t, !cp_ref_range_tolerance(&value, -1, 3U),
               "a negative tolerance");
    bool grew = true;
    CpRefRange large = range_of(999999999999999999, 999999999999999999, "V",
                                1U);
    for (int i = 0; i < 8 && grew; ++i) {
        grew = (bool)(cp_ref_range_apply(CP_REF_OP_MULTIPLY, &large, &large,
                                         &out) == CP_REF_MATH_OK);
        large = out;
    }
    check_cond(t, !grew, "the exponent has a limit");
}

static uint64_t next_random(uint64_t *state)
{
    *state ^= *state << 13U;
    *state ^= *state >> 7U;
    *state ^= *state << 17U;
    return *state;
}

/* A whole number with a random size, so all digit counts occur. */
static int64_t draw(uint64_t *state, uint64_t limit)
{
    uint64_t size = 1U;
    for (uint64_t i = next_random(state) % 19U; i > 0U && size < limit; --i) {
        size *= 10U;
    }
    size = size < limit ? size : limit;
    int64_t value = (int64_t)(next_random(state) % size);
    return (next_random(state) & 1U) != 0U ? -value : value;
}

/* Exact whole numbers are the oracle: results below 2^63 must be exact. */
static void test_whole_numbers(TestState *t)
{
    uint64_t state = 88172645463325252ULL;
    size_t bad = 0U;
    for (int i = 0; i < SAMPLES; ++i) {
        const int64_t a = draw(&state, 900000000U);
        const int64_t b = draw(&state, 900000000U);
        const int64_t c = draw(&state, 900000000000000000U);
        const CpRefRange x = {.lo = {a, 0}, .hi = {a, 0}};
        const CpRefRange y = {.lo = {b, 0}, .hi = {b, 0}};
        const CpRefRange z = {.lo = {c, 0}, .hi = {c, 0}};
        const CpRefNumber product = {a * b, 0};
        const CpRefNumber difference = {(a * b) - c, 0};
        CpRefRange out;
        CpRefRange last;
        bool ok = (bool)(cp_ref_range_apply(CP_REF_OP_MULTIPLY, &x, &y, &out)
                             == CP_REF_MATH_OK
                         && cp_ref_number_compare(&out.lo, &product) == 0
                         && cp_ref_number_compare(&out.hi, &product) == 0
                         && cp_ref_range_apply(CP_REF_OP_SUBTRACT, &out, &z,
                                               &last) == CP_REF_MATH_OK
                         && cp_ref_number_compare(&last.lo, &difference) <= 0
                         && cp_ref_number_compare(&last.hi, &difference) >= 0);
        bad += ok ? 0U : 1U;
    }
    check_cond(t, bad == 0U, "whole numbers");
}

/* The quotient times the divisor must contain the dividend again, and the two
 * bounds must agree in 17 digits. */
static void test_division(TestState *t)
{
    uint64_t state = 362436069ULL;
    size_t bad = 0U;
    for (int i = 0; i < SAMPLES; ++i) {
        const int64_t a = draw(&state, 900000000000000000U);
        int64_t b = draw(&state, 900000000000000000U);
        b = b == 0 ? 7 : b;
        const CpRefRange x = {.lo = {a, 0}, .hi = {a, 0}};
        const CpRefRange y = {.lo = {b, 0}, .hi = {b, 0}};
        CpRefRange ratio;
        CpRefRange back;
        bool ok = (bool)(cp_ref_range_apply(CP_REF_OP_DIVIDE, &x, &y, &ratio)
                             == CP_REF_MATH_OK
                         && cp_ref_range_apply(CP_REF_OP_MULTIPLY, &ratio, &y,
                                               &back) == CP_REF_MATH_OK
                         && cp_ref_number_compare(&back.lo, &x.lo) <= 0
                         && cp_ref_number_compare(&back.hi, &x.lo) >= 0
                         && cp_ref_number_compare(&ratio.lo, &ratio.hi) <= 0);
        /* The width of the result is at most one unit of the 17th digit. */
        const CpRefRange step = {.lo = {1, -16}, .hi = {1, -16}};
        CpRefRange width = {.lo = {0, 0}, .hi = {0, 0}};
        CpRefRange most = {.lo = {0, 0}, .hi = {0, 0}};
        const CpRefRange size = {.lo = ratio.hi, .hi = ratio.hi};
        ok = (bool)(ok && cp_ref_range_apply(CP_REF_OP_SUBTRACT, &ratio, &ratio,
                                             &width) == CP_REF_MATH_OK
                    && cp_ref_range_apply(CP_REF_OP_MULTIPLY, &size, &step,
                                          &most) == CP_REF_MATH_OK);
        most.hi.mant = most.hi.mant < 0 ? -most.hi.mant : most.hi.mant;
        ok = (bool)(ok && cp_ref_number_compare(&width.hi, &most.hi) <= 0);
        bad += ok ? 0U : 1U;
    }
    check_cond(t, bad == 0U, "division contains the exact quotient");
}

/* A sum of numbers with very different sizes keeps the small one as a bound. */
static void test_rounding(TestState *t)
{
    const CpRefRange large = {.lo = {1, 30}, .hi = {1, 30}};
    const CpRefRange small = {.lo = {1, -30}, .hi = {1, -30}};
    CpRefRange out;
    check_cond(t, (bool)(cp_ref_range_apply(CP_REF_OP_ADD, &large, &small, &out)
                             == CP_REF_MATH_OK
                         && cp_ref_number_compare(&out.lo, &large.lo) == 0
                         && cp_ref_number_compare(&out.hi, &large.lo) > 0),
               "a small part of a sum");
    check_cond(t, (bool)(cp_ref_range_apply(CP_REF_OP_SUBTRACT, &large, &small,
                                            &out) == CP_REF_MATH_OK
                         && cp_ref_number_compare(&out.lo, &large.lo) < 0
                         && cp_ref_number_compare(&out.hi, &large.lo) == 0),
               "a small part of a difference");
    char text[CP_REF_NUMBER_CAP];
    const CpRefUnit *unit = cp_ref_unit_find("V");
    const CpRefNumber numbers[] = {{123456789012, -6}, {-15, -3}, {5, 2},
                                   {1, -30}, {-1, 25}, {0, 0}};
    const char *const down[] = {"123456.789", "-0.015", "500", "1e-30",
                                "-1e25", "0"};
    const char *const up[] = {"123456.79", "-0.015", "500", "1e-30", "-1e25",
                              "0"};
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        check_cond(t, (bool)(cp_ref_number_format(&numbers[i], unit, false,
                                                  text)
                             && strcmp(text, down[i]) == 0), down[i]);
        check_cond(t, (bool)(cp_ref_number_format(&numbers[i], unit, true, text)
                             && strcmp(text, up[i]) == 0), up[i]);
    }
}

/* x - x is wider than its only value 0. x + x is not. */
static void test_direction(TestState *t)
{
    const CpRefRange x = range_of(1000000, 2000000, "V", 5U);
    const CpRefRange fixed = range_of(1000000, 1000000, "V", 6U);
    CpRefRange out;
    CpRefRange next;
    (void)cp_ref_range_apply(CP_REF_OP_SUBTRACT, &x, &x, &out);
    check_cond(t, cp_ref_range_wide(&out), "x - x");
    (void)cp_ref_range_apply(CP_REF_OP_ADD, &x, &x, &out);
    check_cond(t, !cp_ref_range_wide(&out), "x + x");
    (void)cp_ref_range_apply(CP_REF_OP_DIVIDE, &x, &x, &out);
    check_cond(t, cp_ref_range_wide(&out), "x / x");
    (void)cp_ref_range_apply(CP_REF_OP_SUBTRACT, &fixed, &fixed, &out);
    check_cond(t, !cp_ref_range_wide(&out), "a single value");
    (void)cp_ref_range_apply(CP_REF_OP_SUBTRACT, &fixed, &x, &out);
    (void)cp_ref_range_apply(CP_REF_OP_SUBTRACT, &fixed, &out, &next);
    (void)cp_ref_range_apply(CP_REF_OP_ADD, &next, &x, &out);
    check_cond(t, !cp_ref_range_wide(&out), "1 - (1 - x) + x");
    /* From 1 to 2 the product only falls. From 0 to 2 it rises and falls. */
    (void)cp_ref_range_apply(CP_REF_OP_SUBTRACT, &fixed, &x, &next);
    (void)cp_ref_range_apply(CP_REF_OP_MULTIPLY, &next, &x, &out);
    check_cond(t, !cp_ref_range_wide(&out), "(1 - x) * x from 1 to 2");
    const CpRefRange y = range_of(0, 2000000, "V", 5U);
    (void)cp_ref_range_apply(CP_REF_OP_SUBTRACT, &fixed, &y, &next);
    (void)cp_ref_range_apply(CP_REF_OP_MULTIPLY, &next, &y, &out);
    check_cond(t, cp_ref_range_wide(&out), "(1 - x) * x from 0 to 2");
}

/* Each unit of the requirements has the same size and dimension here. */
static void test_units(TestState *t)
{
    for (int i = 1; i < (int)CP_UNIT_COUNT; ++i) {
        const char *name = cp_unit_name((CpUnit)i);
        const CpRefUnit *unit = cp_ref_unit_find(name);
        check_cond(t, unit != NULL, name);
        for (int k = 1; k < (int)CP_UNIT_COUNT && unit != NULL; ++k) {
            const CpRefUnit *other =
                cp_ref_unit_find(cp_unit_name((CpUnit)k));
            const CpQuantity left = {3000000, (CpUnit)i};
            const CpQuantity right = {3000000, (CpUnit)k};
            int order = 0;
            bool same = cp_quantity_compare(&left, &right, &order);
            CpRefNumber a;
            CpRefNumber b;
            check_cond(t, (bool)(other != NULL
                && cp_ref_dims_equal(&unit->dims, &other->dims) == same
                && cp_ref_number_make(3000000, unit, &a)
                && cp_ref_number_make(3000000, other, &b)
                && (!same || cp_ref_number_compare(&a, &b) == order)), name);
        }
    }
    check_cond(t, cp_ref_unit_find("volt") == NULL, "an unknown unit");
}

/* Files */

typedef struct {
    const char *from;
    const char *find;
    const char *with;
    const char *reason;
    const char *path;
} Edit;

static bool load_circuit(const char *text, CpRefPattern *pattern)
{
    const CpRefReader reader = {&g_tree, "", &g_error};
    memset(&g_error, 0, sizeof g_error);
    memset(pattern, 0, sizeof *pattern);
    return (bool)(cp_ref_parse(&reader, &g_tree, text, strlen(text))
                  && cp_ref_pattern_read(&reader, pattern));
}

static bool load_design(const char *text)
{
    const CpRefReader reader = {&g_tree, "", &g_error};
    const CpRefContext context = {&g_pattern, &g_needs};
    memset(&g_error, 0, sizeof g_error);
    memset(&g_loaded, 0, sizeof g_loaded);
    if (!cp_ref_parse(&reader, &g_tree, text, strlen(text))
        || !cp_ref_design_head(&reader, &g_loaded)) {
        return false;
    }
    for (size_t i = 0U; i < g_loaded.instance_count; ++i) {
        char file[CP_REF_FILE_CAP];
        if (!cp_ref_design_circuit(&reader, i, file)
            || !cp_ref_instance_read(&reader, i, &context,
                                     &g_loaded.instances[i])) {
            return false;
        }
    }
    return true;
}

static bool load_requirements(void)
{
    const CpRefReader reader = {&g_tree, "", &g_error};
    memset(&g_error, 0, sizeof g_error);
    size_t length = strlen(g_requirements);
    return (bool)(cp_ref_parse(&reader, &g_tree, g_requirements, length)
                  && cp_ref_requirements_read(&reader, g_requirements, length,
                                              &g_needs));
}

static void expect_errors(TestState *t, const char *base, const Edit *edits,
                          size_t count, bool circuit)
{
    for (size_t i = 0U; i < count; ++i) {
        const Edit *edit = &edits[i];
        check_cond(t, replace_after(base, edit->from, edit->find, edit->with),
                   edit->with);
        bool loaded = circuit ? load_circuit(g_text, &g_changed)
                              : load_design(g_text);
        bool same = (bool)(!loaded && strcmp(g_error.reason, edit->reason) == 0
                           && strcmp(g_error.path, edit->path) == 0);
        check_cond(t, same, edit->with);
        if (!same) {
            (void)fprintf(stderr, "  got %s at %s\n", g_error.reason,
                          g_error.path);
        }
    }
}

static void test_circuit_errors(TestState *t)
{
    static const Edit edits[] = {
        {"{", "reference-circuit.v1", "reference-circuit.v2",
         "unsupported_schema", "schema"},
        {"{", "\"title\"", "\"titel\"", "unsupported_field", "titel"},
        {"{", "\"revision\": \"1\",", "", "missing_field", "document"},
        {"{", "\"revision\": \"1\"", "\"revision\": \"\"", "invalid_value",
         "revision"},
        {"{", "\"revision\": \"1\"", "\"revision\": 1", "malformed_field",
         "revision"},
        {"{", "\"id\": \"adj", "\"id\": \"a dj", "invalid_value", "id"},
        {"\"sources\"", "\"id\": \"ds\"", "\"id\": \"dt\"", "unknown_source",
         "parts[0].source"},
        {"\"sources\"", "\"sha256\": \"1646", "\"sha256\": \"x646",
         "invalid_value", "sources[0].sha256"},
        {"\"ports\"", "\"id\": \"OUT\"", "\"id\": \"IN\"", "duplicate_item",
         "ports[1].id"},
        {"\"nets\"", "\"id\": \"ADJ\"", "\"id\": \"ADK\"", "unknown_net",
         "parts[0].pins[0].net"},
        {"\"parts\"", "\"net\": \"ADJ\"", "\"net\": \"R1\"", "unknown_net",
         "parts[0].pins[0].net"},
        {"\"parts\"", "\"net\": \"IN\"", "\"other\": \"IN\"",
         "unsupported_field", "parts[0].pins[2].other"},
        {"\"parts\"", "\"number\": \"2\"", "\"number\": \"1\"",
         "duplicate_item", "parts[0].pins[1].number"},
        {"\"parts\"", "\"mandatory\": true,", "", "missing_field", "parts[0]"},
        {"\"id\": \"R1\"", "\"mandatory\": true", "\"mandatory\": false",
         "unknown_operand", "calculations[0].b"},
        {"\"parameters\"", "\"min\": 4.25", "\"min\": 41",
         "contradictory_range", "parameters[0]"},
        {"\"parameters\"", "\"min\": 4.25,", "", "missing_field",
         "parameters[0]"},
        {"\"parameters\"", "\"unit\": \"V\"", "\"unit\": \"volt\"",
         "unknown_unit", "parameters[0].unit"},
        {"\"constants\"", "\"part\": \"U1\"", "\"part\": \"OUT\"",
         "unknown_part", "constants[0].part"},
        {"\"constants\"", "\"min\": 1.2", "\"value\": 1.2",
         "contradictory_range", "constants[0].value"},
        {"\"calculations\"", "\"op\": \"divide\"", "\"op\": \"power\"",
         "invalid_value", "calculations[0].op"},
        {"\"calculations\"", "\"a\": \"R2\"", "\"a\": \"vout\"",
         "unknown_operand", "calculations[0].a"},
        {"\"calculations\"", "\"a\": \"R2\"", "\"a\": \"C1\"", "unit_mismatch",
         "calculations[0].unit"},
        {"\"id\": \"vout\"", "\"a\": \"vref\"", "\"a\": \"R1\"",
         "unit_mismatch", "calculations[4].unit"},
        {"\"limits\"", "\"value\": \"vout\"", "\"value\": \"iload\"",
         "unit_mismatch", "limits[0].unit"},
        {"\"id\": \"c1_min\"", "\"min\": 0.1,", "", "missing_field",
         "limits[4]"},
        {"\"placement\"", "\"C1\"", "\"vout\"", "unknown_item",
         "placement[0].parts[0]"},
        {"\"placement\"", "\"C1\"", "\"U1\"", "duplicate_item",
         "placement[0].parts[1]"},
        {"\"verification\"", "\"D1\"", "\"D9\"", "unknown_item",
         "verification[0].covers[1]"},
        {"\"verification\"", "\"inspection\"", "\"guess\"", "invalid_value",
         "verification[0].method"},
        {"\"verification\"", "\"schematic\"", "\"later\"", "invalid_value",
         "verification[0].required_at"},
        {"{", "\"id\": \"adj", "\"id\": [], \"x\": \"", "unsupported_field",
         "x"},
        {"{", "\"title\": \"", "\"title\": \"\\n", "invalid_value", "title"},
        {"\"sources\"", "[", "7, \"ports\": [", "duplicate_field", "ports"},
        {"\"placement\"", "[", "[7, ", "malformed_field", "placement[0]"},
        {"\"placement\"", "\"parts\": [", "\"parts\": [7, ", "unknown_item",
         "placement[0].parts[0]"},
        {"\"id\": \"U1\"", "\"LM317DCYR\"", "\"\"", "invalid_value",
         "parts[0].orderable_ids[1]"},
        {"\"parts\"", "\"manufacturer\": \"Texas Instruments\",", "",
         "missing_field", "parts[0]"},
        {"\"parts\"", "\"orderable_ids\": [", "\"symbols\": [",
         "missing_field", "parts[0]"},
        {"\"id\": \"R1\"", "\"symbols\": [\n        \"Device:R\"\n      ],", "",
         "missing_field", "parts[1]"},
        {"\"id\": \"R1\"", "\"Device:R\"", "", "missing_item",
         "parts[1].symbols"},
        {"\"id\": \"R1\"", "\"Device:R\"", "7", "invalid_value",
         "parts[1].symbols[0]"},
        {"\"parameters\"", "\"part\": \"U1\"", "\"part\": \"vin\"",
         "unknown_part", "parameters[0].part"},
        {"\"id\": \"R1\"", "\"mandatory\": true", "\"mandatory\": 1",
         "malformed_field", "parts[1].mandatory"},
        {"\"parameters\"", "\"min\": 4.25", "\"min\": \"4.25\"",
         "malformed_field", "parameters[0].min"},
        {"\"parameters\"", "\"min\": 4.25", "\"min\": 4.1234567",
         "invalid_value", "parameters[0].min"},
        {"{", "\"id\": \"GND\"", "\"id\": \"GND\", \"id\": \"GND\"",
         "duplicate_field", "ports[2].id"},
        {"{", "\"nets\": [", "\"nets\": [{\"id\": \"X\", \"meaning\": \"x\"},",
         "unused_net", "nets"},
        {"{", "\"sources\": [", "\"sources\": [{\"id\": \"x\", "
         "\"title\": \"x\", \"revision\": \"1\", \"locator\": \"x\", "
         "\"sha256\": null},", "unused_source", "sources"},
        {"{", "\"schema\"", "schema", "invalid_json", "document"}};
    expect_errors(t, g_circuit, edits, sizeof edits / sizeof edits[0], true);
}

static void test_design_errors(TestState *t)
{
    static const Edit edits[] = {
        {"{", "reference-design.v1", "reference-design.v9",
         "unsupported_schema", "schema"},
        {"{", "\"id\": \"REG2\"", "\"id\": \"REG1\"", "duplicate_item",
         "instances[1].id"},
        {"{", "\"id\": \"REG2\"", "\"id\": \"REG/2\"", "invalid_value",
         "instances[1].id"},
        {"{", "\"circuit\": \"circuit.json\"", "\"circuit\": \"../c.json\"",
         "path_escape", "instances[0].circuit"},
        {"{", "\"circuit\": \"circuit.json\"", "\"circuit\": \"/c.json\"",
         "path_escape", "instances[0].circuit"},
        {"{", "requirements.json", "C:requirements.json", "path_escape",
         "requirements"},
        {"{", "\"name\": \"vin\"", "\"name\": \"vim\"", "unknown_item",
         "instances[0].parameters[0].name"},
        {"{", "\"name\": \"iload\"", "\"name\": \"vin\"", "duplicate_item",
         "instances[0].parameters[1].name"},
        {"{", "\"min\": 11.4", "\"min\": 12.7", "contradictory_range",
         "instances[0].parameters[0]"},
        {"{", "\"min\": 11.4", "\"min\": 11.4, \"value\": 12",
         "contradictory_range", "instances[0].parameters[0].value"},
        {"{", "\"min\": 11.4", "\"min\": 11.4000001", "invalid_value",
         "instances[0].parameters[0].min"},
        {"{", "\"unit\": \"V\"", "\"unit\": \"A\"", "unit_mismatch",
         "instances[0].parameters[0].condition"},
        {"{", "\"condition\": \"input\"", "\"condition\": \"inputs\"",
         "unknown_condition", "instances[0].parameters[0].condition"},
        {"{", "\"requirement\": \"RAIL-5V\",", "", "missing_origin",
         "instances[0].parameters[0]"},
        {"{", "\"requirement\": \"RAIL-5V\"",
         "\"source\": \"x\", \"requirement\": \"RAIL-5V\"",
         "contradictory_origin", "instances[0].parameters[0]"},
        {"{", "\"requirement\": \"RAIL-5V\"", "\"source\": \"Label\"",
         "missing_origin", "instances[0].parameters[0].condition"},
        {"{", "\"requirement\": \"RAIL-5V\"", "\"requirement\": \"RAIL-6V\"",
         "unknown_requirement", "instances[0].parameters[0].requirement"},
        {"\"parts\"", "\"part\": \"R1\"", "\"part\": \"R9\"", "unknown_item",
         "instances[0].parts[1].part"},
        {"\"parts\"", "\"part\": \"R2\"", "\"part\": \"R1\"", "duplicate_item",
         "instances[0].parts[2].part"},
        {"\"parts\"", "\"unit\": \"ohm\"", "\"unit\": \"uF\"", "unit_mismatch",
         "instances[0].parts[1].unit"},
        {"\"parts\"", "\"value\": 240", "\"value\": 0", "invalid_value",
         "instances[0].parts[1].value"},
        {"\"parts\"", "\"value\": 240,", "", "missing_field",
         "instances[0].parts[1]"},
        {"\"parts\"", "\"tolerance_percent\": 1", "\"tolerance_percent\": 100",
         "invalid_value", "instances[0].parts[1].tolerance_percent"},
        {"\"parts\"", "\"part\": \"U1\"", "\"part\": \"U1\", \"value\": 1",
         "unexpected_value", "instances[0].parts[0].value"},
        {"REG2", "\"fitted\": false", "\"fitted\": true", "unsupported_field",
         "instances[1].parts[4].reason"},
        {"REG2", "\"fitted\": false", "\"fitted\": 0", "malformed_field",
         "instances[1].parts[4].fitted"},
        {"REG2", "\"reason\": \"There", "\"value\": 1, \"reason\": \"There",
         "unsupported_field", "instances[1].parts[5].value"},
        {"\"connections\"", "\"port\": \"IN\"", "\"port\": \"ADJ\"",
         "unknown_item", "instances[0].connections[0].port"},
        {"\"connections\"", "\"port\": \"OUT\"", "\"port\": \"IN\"",
         "duplicate_item", "instances[0].connections[1].port"},
        {"\"connections\"", "\"net\": \"+5V\"", "\"net\": \"REG2/ADJ\"",
         "invalid_value", "instances[0].connections[1].net"},
        {"\"connections\"", "\"calculation\": \"vout\"",
         "\"calculation\": \"iout\"", "unit_mismatch",
         "instances[0].requirements[0].calculation"},
        {"\"connections\"", "\"calculation\": \"vout\"",
         "\"calculation\": \"vref\"", "unknown_item",
         "instances[0].requirements[0].calculation"},
        {"\"connections\"", "\"bench_vout\"", "\"vout\"", "unknown_item",
         "instances[0].requirements[0].verification[0]"}};
    expect_errors(t, g_design, edits, sizeof edits / sizeof edits[0], false);
}

/* A constant can be one number. A review needs a date and a digest. */
static void test_circuit_forms(TestState *t)
{
    static const char *const cases[][3] = {
        {"2026-13-01", "fnv1a64:0000000000000000", "review.date"},
        {"2026-02-30", "fnv1a64:0000000000000000", "review.date"},
        {"2026-2-3", "fnv1a64:0000000000000000", "review.date"},
        {"2026-02-28", "fnv1a64:00", "review.digest"}};
    check_cond(t, (bool)(replace_after(g_circuit, "\"id\": \"vref\"",
                                       "\"min\": 1.2,\n      \"max\": 1.3",
                                       "\"value\": 1.25")
                         && load_circuit(g_text, &g_changed)), "one number");
    int vref = cp_ref_find(&g_changed, "vref");
    check_cond(t, (bool)(vref >= 0
                         && g_changed.elements[vref].bounds[0] == 1250000
                         && g_changed.elements[vref].bounds[1] == 1250000),
               "the value of one number");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char text[512];
        (void)snprintf(text, sizeof text,
            "{\"review\": {\"reviewer\": \"T. Example\", \"date\": \"%s\", "
            "\"statement\": \"Synthetic\", \"digest\": \"%s\"},",
            cases[i][0], cases[i][1]);
        check_cond(t, (bool)(replace_after(g_circuit, "{", "{", text)
                             && !load_circuit(g_text, &g_changed)
                             && strcmp(g_error.reason, "invalid_value") == 0
                             && strcmp(g_error.path, cases[i][2]) == 0),
                   cases[i][2]);
    }
}

/* Each member of a circuit has a part in the digest, except the review. */
static void test_digest(TestState *t)
{
    char digest[32];
    static const Edit edits[] = {
        {"{", "\"revision\": \"1\"", "\"revision\": \"2\"", "", ""},
        {"\"sources\"", "April 2025", "April 2026", "", ""},
        {"\"id\": \"vref\"", "\"max\": 1.3", "\"max\": 1.31", "", ""},
        {"\"id\": \"place_c1\"", "possible", "practical", "", ""},
        {"\"id\": \"bench_vout\"", "\"vout_range\"", "\"tj_range\"", "", ""}};
    check_cond(t, load_circuit(g_circuit, &g_pattern), "the shipped circuit");
    check_cond(t, strcmp(cp_ref_review_status(&g_pattern), "unreviewed") == 0,
               "the shipped circuit has no review");
    memcpy(digest, g_pattern.digest, sizeof digest);
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        check_cond(t, (bool)(replace_after(g_circuit, edits[i].from,
                                           edits[i].find, edits[i].with)
                             && load_circuit(g_text, &g_changed)
                             && strcmp(g_changed.digest, digest) != 0),
                   edits[i].with);
    }
    char review[512];
    int written = snprintf(review, sizeof review,
        "{\"review\": {\"reviewer\": \"T. Example\", \"date\": \"2026-12-23\", "
        "\"statement\": \"Synthetic\", \"digest\": \"%s\"},", digest);
    check_cond(t, (bool)(written > 0
                         && replace_after(g_circuit, "{", "{", review)
                         && load_circuit(g_text, &g_changed)
                         && strcmp(g_changed.digest, digest) == 0
                         && strcmp(cp_ref_review_status(&g_changed), "current")
                                == 0), "a review does not change the digest");
}

static void test_binding(TestState *t)
{
    static const char *const text =
        "{\"schema\": \"copperline.reference-binding.v1\", \"checker\": \"c\","
        " \"design\": \"d\", \"instances\": [{\"id\": \"A\", \"circuit\": \"x\","
        " \"revision\": \"1\", \"items\": [{\"item\": \"limit:a\","
        " \"reference\": \"fnv1a64:00000000000000af\"}]}],"
        " \"digest\": \"fnv1a64:0000000000000000\"}";
    const CpRefReader reader = {&g_tree, "", &g_error};
    memset(&g_error, 0, sizeof g_error);
    memset(&g_binding, 0, sizeof g_binding);
    check_cond(t, (bool)(cp_ref_parse(&reader, &g_tree, text, strlen(text))
                         && !cp_ref_binding_read(&reader, &g_binding)
                         && strcmp(g_error.reason, "digest_mismatch") == 0),
               "a binding with another digest");
    check_cond(t, (bool)(g_binding.instance_count == 1U
                         && g_binding.instances[0].items[0].reference == 0xAFU
                         && g_binding.instances[0].items[0].instance == 0U),
               "the digests of a binding");
    char digest[32];
    check_cond(t, cp_ref_binding_digest(&g_binding, digest), "digest");
    g_binding.instances[0].items[0].reference = 0xAEU;
    char other[32];
    check_cond(t, (bool)(cp_ref_binding_digest(&g_binding, other)
                         && strcmp(digest, other) != 0),
               "each item has a part in the digest");
}

int main(void)
{
    TestState state = {0, 0};
    test_units(&state);
    test_operations(&state);
    test_refusals(&state);
    test_whole_numbers(&state);
    test_division(&state);
    test_rounding(&state);
    test_direction(&state);
    if (!read_file(EXAMPLE "circuit.json", g_circuit)
        || !read_file(EXAMPLE "example.json", g_design)
        || !read_file(EXAMPLE "requirements.json", g_requirements)) {
        (void)fprintf(stderr, "FAIL the example files are not readable\n");
        return 1;
    }
    test_digest(&state);
    test_circuit_errors(&state);
    test_circuit_forms(&state);
    check_cond(&state, load_requirements(), "the example requirements");
    check_cond(&state, load_design(g_design), "the example design");
    test_design_errors(&state);
    test_binding(&state);
    (void)printf("%d checks, %d failures\n", state.checks, state.failures);
    return state.failures == 0 && state.checks > 0 ? 0 : 1;
}
