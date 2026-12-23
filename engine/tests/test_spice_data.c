#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/spice_model.h"
#include "../src/spice_raw.h"
#include "../src/text.h"

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSpiceLibrary library; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSpiceWave wave; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char buffer[CP_SPICE_MAX_FILE + 16]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Model files */

static bool add(const char *text)
{
    cp_error_clear(&error);
    cp_spice_library_reset(&library);
    return cp_spice_library_add(&library, 0U, text, strlen(text), &error);
}

static void test_accepted(void)
{
    static const char text[] =
        "* A title with \"any\" text; `x` $ @ [\r\n"
        ".SUBCKT Follower INP INN\tOUT  PARAMS: Gain = 1 ; comment\r\n"
        "E1 OUT 0 VALUE={V(INP,INN)*Gain} $ comment\r\n"
        "\r\n"
        "* between\r\n"
        "+  \r\n"
        "R1 OUT\r\n"
        "+ INN // comment\r\n"
        "+ 1K\r\n"
        ".model Dx D(Is=1n)\r\n"
        "D1 OUT INN Dx\r\n"
        ".ENDS FOLLOWER\r\n"
        ".model Q1 NPN ( bf=100\r\n"
        "+ is=1f )\r\n"
        ".MODEL q2 pnp\r\n"
        ".model 1N4148 D (Is=2.52n Rs=.568)\r\n"
        ".model mn nmos level=1\r\n"
        ".param g='2*3'\r\n"
        ".func f(x) {x*2}";
    static const char expected[] =
        ".subckt follower inp inn out params: gain = 1\n"
        "e1 out 0 value={v(inp,inn)*gain}\n"
        "r1 out inn 1k\n"
        ".model dx d(is=1n)\n"
        "d1 out inn dx\n"
        ".ends follower\n"
        ".model q1 npn ( bf=100 is=1f )\n"
        ".model q2 pnp\n"
        ".model 1n4148 d (is=2.52n rs=.568)\n"
        ".model mn nmos level=1\n"
        ".param g='2*3'\n"
        ".func f(x) {x*2}\n";
    check(add(text), "accepted", error.message);
    check((bool)(strcmp(library.text, expected) == 0
                 && library.length == sizeof expected - 1U), "accepted",
          library.text);
    const int index = cp_spice_library_find(&library, 0U, "FOLLOWER");
    check((bool)(index == 0 && library.definitions[0].terminal_count == 3U
                 && strcmp(library.terminals[0], "inp") == 0
                 && strcmp(library.terminals[1], "inn") == 0
                 && strcmp(library.terminals[2], "out") == 0), "accepted",
          "terminals keep their order");
    const int diode = cp_spice_library_find(&library, 0U, "1n4148");
    const int npn = cp_spice_library_find(&library, 0U, "q1");
    const int pnp = cp_spice_library_find(&library, 0U, "Q2");
    const int inner = cp_spice_library_find(&library, 0U, "MN");
    check((bool)(diode >= 0 && npn >= 0 && pnp >= 0 && inner >= 0
                 && library.definitions[diode].type == CP_SPICE_DIODE
                 && library.definitions[npn].type == CP_SPICE_NPN
                 && library.definitions[pnp].type == CP_SPICE_PNP
                 && library.definitions[inner].type == CP_SPICE_INNER),
          "accepted", "types");
    check((bool)(cp_spice_library_find(&library, 0U, "dx") == CP_SPICE_NONE
                 && cp_spice_library_find(&library, 1U, "q1")
                     == CP_SPICE_NONE), "accepted", "local model, other file");
}

#define SUB(line) ".subckt s a b\n" line "\n.ends\n"

typedef struct {
    const char *text;
    const char *reason;
} Refusal;

static void check_refused(const Refusal *cases, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        check((bool)(!add(cases[i].text)
                     && strcmp(error.reason, cases[i].reason) == 0
                     && error.status == CP_STATUS_INPUT), cases[i].text,
              error.reason);
    }
}

static void test_refused(void)
{
    static const Refusal cases[] = {
        {"*#shell echo x\n", "unapproved_command"},
        {SUB("  *#quit"), "unapproved_command"},
        {".control\nshell x\n.endc\n", "unapproved_command"},
        {SUB(".CONTROL"), "unapproved_command"},
        {".op\n", "unapproved_command"},
        {".end\n", "unapproved_command"},
        {".global x\n", "unapproved_command"},
        {".\n", "unapproved_command"},
        {". control\n", "unapproved_command"},
        {".sub\n+ckt s a b\n", "unapproved_command"},
        {".include other.lib\n", "external_include"},
        {".INC other.lib\n", "external_include"},
        {".lib other.lib tt\n", "external_include"},
        {SUB("V1 a b pwl file=x.txt"), "external_include"},
        {SUB("V1 a b pwl FILE\n+ = x.txt"), "external_include"},
        {SUB("V1 a b x(input_file = 1)"), "external_include"},
        {SUB("A1 a b m"), "unsupported_model"},
        {SUB("N1 a b m"), "unsupported_model"},
        {SUB("U1 a b m"), "unsupported_model"},
        {SUB("E1 a 0 poly(1) b 0 0 1"), "unsupported_model"},
        {SUB("E1 a 0 TABLE {v(b)} = (0,0) (1,1)"), "unsupported_model"},
        {SUB("V1 a b trnoise(1 1n 0 0)"), "unsupported_model"},
        {".param r={agauss(1,2,3)}\n", "unsupported_model"},
        {".model m d_source(x=1)\n", "unsupported_model"},
        {".model m\n", "unsupported_model"},
        {SUB(".subckt t a b\n.ends"), "unsupported_model"},
        {SUB("R1 a b \"1k\""), "malformed_model"},
        {SUB("R1 a b `1k`"), "malformed_model"},
        {SUB("R1 a b$c 1k"), "malformed_model"},
        {SUB("R1 a b 1k\\"), "malformed_model"},
        {SUB("R1 a b @r2[i]"), "malformed_model"},
        {SUB("R1 a b v1#branch"), "malformed_model"},
        {SUB("R1 a b 1\xce\xa9"), "malformed_model"},
        {SUB("R1 a b 1\x01"), "malformed_model"},
        {SUB("R1 a b {1k"), "malformed_model"},
        {SUB("R1 a b 1k)"), "malformed_model"},
        {SUB("R1 a b '1k"), "malformed_model"},
        {SUB("R1 a"), "malformed_model"},
        {SUB("1R a b 1k"), "malformed_model"},
        {"R1 a b 1k\n", "malformed_model"},
        {"+ 1k\n", "malformed_model"},
        {".subckt s a b\nR1 a b 1k\n", "malformed_model"},
        {".ends\n", "malformed_model"},
        {".subckt s a b\n.ends t\n", "malformed_model"},
        {".subckt s a b\n.ends s t\n", "malformed_model"},
        {".subckt\n", "malformed_model"},
        {".subckt s\n.ends\n", "malformed_model"},
        {".subckt s r=1\n.ends\n", "malformed_model"},
        {".subckt s a A\n.ends\n", "malformed_model"},
        {".subckt s a 0\n.ends\n", "malformed_model"},
        {".subckt s a GND\n.ends\n", "malformed_model"},
        {".subckt s(a b)\n.ends\n", "malformed_model"},
        {".param\n", "malformed_model"},
        {".model d1 d\n.model D1 npn\n", "repeated_model"},
        {SUB("R1 a b 1") ".model S d\n", "repeated_model"}};
    check_refused(cases, sizeof cases / sizeof cases[0]);
    check((bool)(!add("* one\n\n.model a d\n.include x\n")
                 && strncmp(error.message, "Line 4 ", 7U) == 0), "refused",
          error.message);
}

static void test_refused_names(void)
{
    static const Refusal cases[] = {
        /* ngspice silently uses the last definition. */
        {".param g=1\n.param G = 2\n", "repeated_model"},
        {".param g=1 h={g*2} g=3\n", "repeated_model"},
        {".func f(x) {x}\n.func F(y) {y*2}\n", "repeated_model"},
        {".param f(x)={x}\n.func f(x) {x*2}\n", "repeated_model"},
        {SUB(".model dd d(is=1n)\n.model DD d(is=1u)"), "repeated_model"},
        {SUB(".param g=1\n.param g=2"), "repeated_model"},
        {SUB(".func f(x) {x}\n.func f(x) {x*2}"), "repeated_model"},
        {".subckt s a b params: g=1\n.param g=2\n.ends\n", "repeated_model"},
        {".param g\n", "malformed_model"},
        {".param =1\n", "malformed_model"},
        {".param {a=1}\n+ =2\n", "malformed_model"},
        {".func f\n", "malformed_model"},
        {".func (x) {x}\n", "malformed_model"},
        /* ngspice ignores such an element. */
        {SUB("R1 a b"), "malformed_model"},
        {SUB("C1 a b"), "malformed_model"},
        {SUB("L1 a b"), "malformed_model"}};
    check_refused(cases, sizeof cases / sizeof cases[0]);
}

static void test_refused_levels(void)
{
    static const Refusal cases[] = {
        /* These levels write a file in the working directory, or ngspice does
         * not have them. */
        {".model m nmos level=8 version=3.3.0\n", "unsupported_model"},
        {".model m nmos(LEVEL 49)\n", "unsupported_model"},
        {".model m pmos (kp=1m level = 54)\n", "unsupported_model"},
        {".model m nmos level=10\n", "unsupported_model"},
        {".model m nmos level=08\n", "unsupported_model"},
        {".model m nmos level=1e1\n", "unsupported_model"},
        {".model m nmos level=1.0\n", "unsupported_model"},
        {".model m nmos level={8}\n", "unsupported_model"},
        {".param l=8\n.model m nmos level='l'\n", "unsupported_model"},
        {".model m nmos level=1 level=8\n", "unsupported_model"},
        {".model m nmos xlevel=8\n", "unsupported_model"},
        {".model m nmos levels=1\n", "unsupported_model"},
        {".model m nmos level\n", "unsupported_model"},
        {".model m d(level=99)\n", "unsupported_model"},
        {".model m npn(level=99)\n", "unsupported_model"},
        {".model m njf(level=3)\n", "unsupported_model"},
        {".model m pmf(level=2)\n", "unsupported_model"},
        {".model m vdmos(level=2)\n", "unsupported_model"},
        {SUB(".model m nmos level=57"), "unsupported_model"}};
    check_refused(cases, sizeof cases / sizeof cases[0]);
}

/* A name of a subcircuit hides a global name, as in ngspice. */
static void test_names(void)
{
    static const char *const texts[] = {
        ".param g=1 h = {g*2}\n.param k='g==1 ? 2 : 3'\n",
        ".param g=1\n" SUB(".param g=2") ".param h=3\n",
        SUB(".model dd d\n.param g=1") ".subckt t a b\n.model dd d\n.param g=1\n.ends\n",
        ".func f(x) {x}\n" SUB(".func f(x) {x*2}"),
        ".param level_shift=1\n.subckt level8 a b\nr1 a b 1k\n.ends\n",
        ".model a nmos level=1\n.model b pmos(level = 3)\n.model c nmos(LEVEL 9)\n",
        ".model a d(level=3)\n.model b npn(level=4)\n.model c njf(level=2 vto=-1)\n",
        SUB("V1 a b")};
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        check(add(texts[i]), texts[i], error.message);
    }
}

/* A model in another file must not get the name of an earlier one. */
static void test_files(void)
{
    static const char first[] = ".model a d\n";
    static const char second[] = ".model b d\n";
    check(add(first), "files", "first");
    check((bool)(cp_spice_library_add(&library, 1U, second, sizeof second - 1U,
                                      &error)
                 && cp_spice_library_find(&library, 1U, "b") == 1
                 && strcmp(library.text, ".model a d\n.model b d\n") == 0),
          "files", "second");
    check((bool)(!cp_spice_library_add(&library, 2U, first, sizeof first - 1U,
                                       &error)
                 && strcmp(error.reason, "repeated_model") == 0), "files",
          "repeated");
    /* The last value of a parameter changes the models of each file. */
    static const char one[] = ".param g0=1\n";
    static const char two[] = ".param g0=100000\n";
    check(add(one), "files", "parameter");
    check((bool)(!cp_spice_library_add(&library, 1U, two, sizeof two - 1U,
                                       &error)
                 && strcmp(error.reason, "repeated_model") == 0), "files",
          "repeated parameter");
}

static size_t fill(size_t at, char c, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        buffer[at + i] = c;
    }
    return at + count;
}

static bool add_buffer(size_t length)
{
    cp_error_clear(&error);
    cp_spice_library_reset(&library);
    return cp_spice_library_add(&library, 0U, buffer, length, &error);
}

static void test_limits(void)
{
    static const char start[] = ".param a=";
    const size_t head = sizeof start - 1U;
    for (size_t i = 0U; i < head; ++i) {
        buffer[i] = start[i];
    }
    /* The buffer of a statement has one more byte for its end. */
    const size_t most = (size_t)CP_SPICE_STATEMENT_CAP - 1U;
    size_t length = fill(head, '1', most - head);
    check(add_buffer(length), "limits", "longest statement");
    length = fill(head, '1', most - head + 1U);
    check((bool)(!add_buffer(length)
                 && strcmp(error.reason, "limit_exceeded") == 0), "limits",
          "statement");
    length = fill(0U, '\n', (size_t)CP_SPICE_MAX_FILE);
    check(add_buffer(length), "limits", "longest file");
    check((bool)(!add_buffer(length + 1U)
                 && strcmp(error.reason, "limit_exceeded") == 0), "limits",
          "file");
    CpText text;
    cp_text_init(&text, buffer, sizeof buffer);
    for (unsigned i = 0U; i <= (unsigned)CP_SPICE_MAX_DEFINITIONS; ++i) {
        cp_text_add(&text, ".model m");
        cp_text_uint(&text, i);
        cp_text_add(&text, " d\n");
    }
    check((bool)(!add_buffer(text.len)
                 && strcmp(error.reason, "limit_exceeded") == 0
                 && library.definition_count
                     == (size_t)CP_SPICE_MAX_DEFINITIONS), "limits",
          "definitions");
    cp_text_init(&text, buffer, sizeof buffer);
    for (unsigned i = 0U; i <= (unsigned)CP_SPICE_MAX_NAMES; ++i) {
        cp_text_add(&text, ".param p");
        cp_text_uint(&text, i);
        cp_text_add(&text, "=1\n");
    }
    check((bool)(!add_buffer(text.len)
                 && strcmp(error.reason, "limit_exceeded") == 0), "limits",
          "parameters");
    char name[CP_SPICE_NAME_CAP + 8];
    cp_text_init(&text, name, sizeof name);
    for (unsigned i = 0U; i < (unsigned)CP_SPICE_NAME_CAP; ++i) {
        cp_text_char(&text, 'a');
    }
    check((bool)(cp_spice_library_find(&library, 0U, name) == CP_SPICE_NONE),
          "limits", "name");
}

/* Mutated models */

static uint32_t seed = 20U; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static uint32_t next_random(uint32_t range)
{
    seed ^= seed << 13U;
    seed ^= seed >> 17U;
    seed ^= seed << 5U;
    return seed % range;
}

static bool starts_with(const char *line, const char *word)
{
    const size_t length = strlen(word);
    return (bool)(strncmp(line, word, length) == 0
                  && (line[length] == ' ' || line[length] == '\n'));
}

/* What ngspice must never see, stated apart from the filter. */
static bool line_is_safe(const char *line)
{
    static const char *const commands[] = {".subckt", ".ends", ".model",
                                           ".param", ".func"};
    if (line[0] != '.') {
        return (bool)(line[0] >= 'a' && line[0] <= 'z');
    }
    for (size_t i = 0U; i < sizeof commands / sizeof commands[0]; ++i) {
        if (starts_with(line, commands[i])) {
            return true;
        }
    }
    return false;
}

static bool output_is_safe(void)
{
    const char *text = library.text;
    if (strlen(text) != library.length || strpbrk(text, "#$;\"`\\@[]\r\t") != NULL
        || strstr(text, "//") != NULL || strstr(text, "file=") != NULL) {
        return false;
    }
    while (text[0] != '\0') {
        const char *end = strchr(text, '\n');
        if (end == NULL || !line_is_safe(text)) {
            return false;
        }
        text = &end[1];
    }
    return true;
}

static void test_mutations(void)
{
    static const char base[] =
        ".subckt s a b params: r=1k\nR1 a b {r}\n* note\n"
        "V1 a b pwl(0 0 1 1)\n+ dc 1 ; end\n.ends s\n.model d1 d(is=1n)\n";
    static const char *const parts[] = {
        "*#", "*#shell x\n", "\n", "\r", "\n.control\n", "\n.include x\n", "+",
        "\n+", "*", ".", "file", "=", " ", "$", ";", "//", "/", "\"", "'", "{",
        "}", "\t", ".ends\n", ".subckt t c d\n", "\n.model x d\n", "#", "\x80"};
    size_t accepted = 0U;
    for (unsigned round = 0U; round < 40000U; ++round) {
        size_t length = sizeof base - 1U;
        (void)cp_copy(buffer, sizeof buffer, base);
        const uint32_t count = 1U + next_random(4U);
        for (uint32_t i = 0U; i < count; ++i) {
            const char *part = parts[next_random(
                (uint32_t)(sizeof parts / sizeof parts[0]))];
            const size_t at = (size_t)next_random((uint32_t)length + 1U);
            const size_t size = strlen(part);
            for (size_t k = length + 1U; k > at; --k) {
                buffer[k - 1U + size] = buffer[k - 1U];
            }
            for (size_t k = 0U; k < size; ++k) {
                buffer[at + k] = part[k];
            }
            length += size;
        }
        accepted += add_buffer(length) ? 1U : 0U;
        if (!output_is_safe()) {
            check(false, "mutations", buffer);
            return;
        }
    }
    check((bool)(accepted > 1000U), "mutations", "some texts are accepted");
}

static void test_random_bytes(void)
{
    static const char list[] = ".*#+-abdefilmnorsuckt \n\r\t={}()'$;/1\"";
    for (unsigned round = 0U; round < 40000U; ++round) {
        const size_t length = (size_t)next_random(120U);
        for (size_t i = 0U; i < length; ++i) {
            buffer[i] = round % 2U == 0U ? (char)(unsigned char)next_random(256U)
                : list[next_random((uint32_t)sizeof list)];
        }
        (void)add_buffer(length);
        if (!output_is_safe()) {
            check(false, "random bytes", library.text);
            return;
        }
        const CpRawRequest request = {(CpBenchAnalysis)(round % 3U), "v(b)",
                                      NULL};
        check((bool)(cp_spice_raw_read(buffer, length, &request, &wave)
                         != CP_RAW_OK && wave.count == 0U), "random bytes",
              "raw");
    }
}

/* Result files */

#define HEAD(plot, flags, variables, points) \
    "Title: t\nDate: d\nPlotname: " plot "\nFlags: " flags "\nNo. Variables: " \
    variables "\nNo. Points: " points "      \nVariables:\n"

static const char tran_text[] = HEAD("Transient Analysis", "real", "3", "3")
    "\t0\ttime\ttime\n\t1\tv(n2)\tvoltage\n\t2\ti(v1)\tcurrent\nValues:\n"
    "0\t0.0e+00\n\t1.0e+00\n\t-5.0e-03\n1\t1.0e-03\n\t3.0e+00\n\t-4.0e-03\n"
    "2\t2.0e-03\n\t-2.5e+00\n\t-3.0e-03\n";
static const char ac_text[] = HEAD("AC Analysis", "complex", "3", "2")
    "\t0\tfrequency\tfrequency\tgrid=3\n\t1\tv(n1)\tvoltage\n"
    "\t2\tv(n2)\tvoltage\nValues:\n"
    "0\t\t1.0e+00,4.6e-310\n\t4.0e+00,5.0e+00\n\t1.0e+00,1.0e+00\n"
    "1\t\t1.0e+01,nan\n\t0.0e+00,1.0e+00\n\t0.0e+00,3.0e+00\n";

static CpRawStatus read_raw(const char *text, CpBenchAnalysis analysis, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *plus, const char *minus)
{
    const CpRawRequest request = {analysis, plus, minus};
    return cp_spice_raw_read(text, strlen(text), &request, &wave);
}

static void test_raw(void)
{
    static const char op[] = HEAD("Operating Point", "real", "2", "1")
        "\t0\tv(n2)\tvoltage\n\t1\ti(v1)\tcurrent\nValues:\n"
        "0\t\t5.0e+00\n\t-2.0e-03\n\n";
    check((bool)(read_raw(op, CP_BENCH_OPERATING_POINT, "i(v1)", NULL)
                     == CP_RAW_OK && wave.count == 1U && wave.x[0] == 0.0
                 && wave.y[0] == -2.0e-3), "raw", "operating point");
    check((bool)(read_raw(tran_text, CP_BENCH_TRANSIENT, "v(n2)", NULL)
                     == CP_RAW_OK && wave.count == 3U && wave.x[2] == 2.0e-3
                 && wave.y[1] == 3.0 && wave.y[2] == -2.5), "raw", "transient");
    check((bool)(read_raw(ac_text, CP_BENCH_AC, "v(n1)", "v(n2)") == CP_RAW_OK
                 && wave.count == 2U && fabs(wave.y[0] - 5.0) < 1e-15
                 && fabs(wave.y[1] - 2.0) < 1e-15), "raw",
          "the amplitude of the difference, not the difference of amplitudes");
}

static void test_raw_refused(void)
{
    static const char empty[] = HEAD("Transient Analysis", "real", "2", "0");
    static const char nothing[] = HEAD("Operating Point", "real", "1", "1")
        "\t0\tv(b)\tvoltage\nValues:\n";
    static const char many[] = HEAD("Transient Analysis", "real", "1", "262145");
    static const char huge[] = HEAD("Transient Analysis", "real", "1",
                                    "4294967296");
    static const char wide[] = HEAD("Transient Analysis", "real", "17", "1");
    static const char back[] = HEAD("Transient Analysis", "real", "2", "2")
        "\t0\ttime\ttime\n\t1\tv(b)\tvoltage\nValues:\n"
        "0\t1.0\n\t1.0\n1\t0.5\n\t1.0\n";
    static const char *const special[] = {"nan", "-nan", "inf", "-inf",
        "-nan(ind)", "1.0e+999", "-1.0e+999"};
    static const char *const wrong[] = {"1.0x", "0x10", "e", "--1", "1.0,2.0",
        "", "1.0 2.0"};
    check((bool)(read_raw(empty, CP_BENCH_TRANSIENT, "v(b)", NULL)
                 == CP_RAW_EMPTY), "raw refused", "empty");
    check((bool)(read_raw(nothing, CP_BENCH_OPERATING_POINT, "v(b)", NULL)
                 == CP_RAW_MALFORMED), "raw refused", "no value");
    check((bool)(read_raw(many, CP_BENCH_TRANSIENT, "v(b)", NULL)
                     == CP_RAW_LIMIT
                 && read_raw(wide, CP_BENCH_TRANSIENT, "v(b)", NULL)
                     == CP_RAW_LIMIT
                 && read_raw(huge, CP_BENCH_TRANSIENT, "v(b)", NULL)
                     == CP_RAW_MALFORMED), "raw refused", "limits");
    check((bool)(read_raw(back, CP_BENCH_TRANSIENT, "v(b)", NULL)
                 == CP_RAW_MALFORMED), "raw refused", "time goes back");
    check((bool)(read_raw(tran_text, CP_BENCH_TRANSIENT, "v(n9)", NULL)
                     == CP_RAW_MISSING_VARIABLE
                 && read_raw(ac_text, CP_BENCH_AC, "v(n1)", "v(n9)")
                     == CP_RAW_MISSING_VARIABLE), "raw refused", "variable");
    check((bool)(read_raw(tran_text, CP_BENCH_OPERATING_POINT, "v(n2)", NULL)
                     == CP_RAW_MALFORMED
                 && read_raw(tran_text, CP_BENCH_AC, "v(n2)", NULL)
                     == CP_RAW_MALFORMED), "raw refused", "other analysis");
    for (size_t i = 0U; i < sizeof special / sizeof special[0]; ++i) {
        CpText text;
        cp_text_init(&text, buffer, sizeof buffer);
        cp_text_add(&text, nothing);
        cp_text_add(&text, "0\t");
        cp_text_add(&text, special[i]);
        cp_text_add(&text, "\n");
        check((bool)(read_raw(buffer, CP_BENCH_OPERATING_POINT, "v(b)", NULL)
                         == CP_RAW_NOT_FINITE && wave.count == 0U),
              "not finite", special[i]);
    }
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        CpText text;
        cp_text_init(&text, buffer, sizeof buffer);
        cp_text_add(&text, nothing);
        cp_text_add(&text, "0\t");
        cp_text_add(&text, wrong[i]);
        cp_text_add(&text, "\n");
        check((bool)(read_raw(buffer, CP_BENCH_OPERATING_POINT, "v(b)", NULL)
                         == CP_RAW_MALFORMED), "malformed", wrong[i]);
    }
}

/* No start of a result file is a result, also if only the last line end or a
 * part of the last number is absent. */
static void test_raw_truncated(void)
{
    const CpRawRequest request = {CP_BENCH_TRANSIENT, "v(n2)", NULL};
    for (size_t i = 0U; i < sizeof tran_text - 1U; ++i) {
        check((bool)(cp_spice_raw_read(tran_text, i, &request, &wave)
                         != CP_RAW_OK && wave.count == 0U), "truncated",
              &tran_text[i]);
    }
}

/* Measurements */

static void set_wave(const double *x, const double *y, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        wave.x[i] = x[i];
        wave.y[i] = y[i];
    }
    wave.count = count;
}

static void expect(const CpSpiceMeasure *m, CpMeasureStatus status, // NOLINT(bugprone-easily-swappable-parameters)
                   double value, const char *label)
{
    double got = -1.0;
    const CpMeasureStatus result = cp_spice_measure(&wave, m, &got);
    check((bool)(result == status
                 && fabs(got - value) <= 1e-12 + 1e-12 * fabs(value)), label,
          "measurement");
    if (result != status || fabs(got - value) > 1e-12 + 1e-12 * fabs(value)) {
        (void)fprintf(stderr, "status %d value %.17g\n", (int)result, got);
    }
}

/* 0 V for 1 s, a ramp to 4 V at 3 s, a fall to 2 V at 4 s, then 2 V to 5 s. */
static void test_window(void)
{
    static const double x[] = {0.0, 1.0, 3.0, 4.0, 5.0};
    static const double y[] = {0.0, 0.0, 4.0, 2.0, 2.0};
    CpSpiceMeasure m = {CP_BENCH_FINAL, true, 0.0, 0.0, 0.0, 0.0, 5.0};
    set_wave(x, y, 5U);
    expect(&m, CP_MEASURE_OK, 2.0, "final");
    m.function = CP_BENCH_AVERAGE;
    expect(&m, CP_MEASURE_OK, 1.8, "average");
    m.function = CP_BENCH_MAX;
    expect(&m, CP_MEASURE_OK, 4.0, "max");
    m.function = CP_BENCH_PEAK_TO_PEAK;
    expect(&m, CP_MEASURE_OK, 4.0, "peak to peak");
    /* From 2 s to 3.5 s: 2 V to 4 V to 3 V. */
    m.start = 2.0;
    m.stop = 3.5;
    expect(&m, CP_MEASURE_OK, 2.0, "peak to peak in a part");
    m.function = CP_BENCH_MIN;
    expect(&m, CP_MEASURE_OK, 2.0, "min in a part");
    m.function = CP_BENCH_FINAL;
    expect(&m, CP_MEASURE_OK, 3.0, "final in a part");
    m.function = CP_BENCH_AVERAGE;
    expect(&m, CP_MEASURE_OK, 4.75 / 1.5, "average in a part");
    /* Between two points of the wave. */
    m.start = 1.5;
    m.stop = 2.5;
    expect(&m, CP_MEASURE_OK, 2.0, "average between points");
    m.stop = 1.5;
    expect(&m, CP_MEASURE_INVALID, 0.0, "average of nothing");
    m.stop = 1.0;
    expect(&m, CP_MEASURE_INVALID, 0.0, "window goes back");
    m.stop = 5.1;
    expect(&m, CP_MEASURE_SHORT, 0.0, "short wave");
    m.stop = 5.000001;
    expect(&m, CP_MEASURE_OK, 8.750002 / 3.500001, "rounding of the last time");
    m.start = (double)NAN;
    expect(&m, CP_MEASURE_INVALID, 0.0, "not a number");
}

static void test_events(void)
{
    static const double x[] = {0.0, 1.0, 3.0, 4.0, 5.0};
    static const double y[] = {0.0, 0.0, 4.0, 2.0, 2.0};
    CpSpiceMeasure m = {CP_BENCH_TIME_TO, true, 1.0, 3.0, 0.0, 0.0, 5.0};
    set_wave(x, y, 5U);
    expect(&m, CP_MEASURE_OK, 1.5, "time to");
    m.start = 1.25;
    expect(&m, CP_MEASURE_OK, 0.25, "time to from a start");
    m.start = 2.0;
    expect(&m, CP_MEASURE_NO_EVENT, 3.0, "already above the level");
    m.start = 0.0;
    m.level = 4.5;
    expect(&m, CP_MEASURE_NO_EVENT, 5.0, "never at the level");
    m.level = 3.0;
    m.rising = false;
    expect(&m, CP_MEASURE_OK, 3.5, "falling");
    m.level = 2.0;
    expect(&m, CP_MEASURE_OK, 4.0, "falling to the level itself");
    m.level = 0.0;
    m.rising = true;
    expect(&m, CP_MEASURE_OK, 1.0, "leaves the level");
    m.function = CP_BENCH_TIME_BETWEEN;
    m.level = 1.0;
    expect(&m, CP_MEASURE_OK, 1.0, "time between in one step");
    m.to_level = 4.5;
    expect(&m, CP_MEASURE_NO_EVENT, 3.5, "second level never");
    m.level = 4.5;
    expect(&m, CP_MEASURE_NO_EVENT, 0.0, "first level never");
    m.stop = 6.0;
    expect(&m, CP_MEASURE_SHORT, 0.0, "short wave of an event");
}

/* A jump has two points with one time. */
static void test_jump(void)
{
    static const double x[] = {0.0, 1.0, 1.0, 2.0};
    static const double y[] = {0.0, 0.0, 5.0, 5.0};
    CpSpiceMeasure m = {CP_BENCH_TIME_TO, true, 2.5, 0.0, 0.0, 0.0, 2.0};
    set_wave(x, y, 4U);
    expect(&m, CP_MEASURE_OK, 1.0, "jump");
    m.function = CP_BENCH_AVERAGE;
    expect(&m, CP_MEASURE_OK, 2.5, "average with a jump");
}

/* -20 dB for each decade from 10 Hz. */
static void test_frequency(void)
{
    static const double x[] = {1.0, 10.0, 1000.0};
    static const double y[] = {1.0, 1.0, 0.01};
    static const double zero[] = {1.0, 0.0, 2.0};
    CpSpiceMeasure m = {CP_BENCH_AMPLITUDE_AT, false, 0.0, 0.0, 100.0, 1.0,
                        1000.0};
    set_wave(x, y, 3U);
    expect(&m, CP_MEASURE_OK, 0.1, "amplitude");
    m.at = 1000.0;
    expect(&m, CP_MEASURE_OK, 0.01, "amplitude at the end");
    m.at = 1001.0;
    expect(&m, CP_MEASURE_INVALID, 0.0, "outside the analysis");
    m.at = 0.5;
    expect(&m, CP_MEASURE_INVALID, 0.0, "below the analysis");
    m.function = CP_BENCH_CROSSING_FREQUENCY;
    m.level = 0.5;
    expect(&m, CP_MEASURE_OK, 20.0, "crossing");
    m.rising = true;
    expect(&m, CP_MEASURE_NO_EVENT, 0.0, "no crossing");
    m.stop = 2000.0;
    expect(&m, CP_MEASURE_SHORT, 0.0, "short sweep");
    m.stop = 1000.0;
    m.level = 1.0;
    set_wave(x, zero, 3U);
    expect(&m, CP_MEASURE_OK, 505.0, "an amplitude of zero has no logarithm");
}

static void test_value(void)
{
    static const double x[] = {0.0, 1.0};
    static const double y[] = {3.3, 3.4};
    CpSpiceMeasure m = {CP_BENCH_VALUE, false, 0.0, 0.0, 0.0, 0.0, 0.0};
    set_wave(x, y, 1U);
    expect(&m, CP_MEASURE_OK, 3.3, "value");
    set_wave(x, y, 0U);
    expect(&m, CP_MEASURE_INVALID, 0.0, "no value");
    set_wave(x, y, 2U);
    double value = 0.0;
    check((bool)(cp_spice_measure(&wave, &m, &value) == CP_MEASURE_INVALID),
          "value", "more than one");
    m.function = CP_BENCH_FINAL;
    expect(&m, CP_MEASURE_INVALID, 0.0, "no end time");
}

int main(void)
{
    test_accepted();
    test_refused();
    test_refused_names();
    test_refused_levels();
    test_names();
    test_files();
    test_limits();
    test_mutations();
    test_random_bytes();
    test_raw();
    test_raw_refused();
    test_raw_truncated();
    test_window();
    test_events();
    test_jump();
    test_frequency();
    test_value();
    if (failures > 0) {
        return 1;
    }
    return puts("Simulation data tests passed") < 0 ? 1 : 0;
}
