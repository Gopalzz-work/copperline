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

/* ngspice 42 gives no message for the refused texts below. It uses another
 * value, or it drops a part of the text. */
#define ELEMENT(line) ".subckt s a b\n" line "\n.ends\n"
#define INNER(model) ".model m " model "\n"

/* A text with a reason is refused, and a text without one is permitted. */
static void check_texts(const Refusal *cases, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const bool accepted = add(cases[i].text);
        const char *reason = accepted ? NULL : error.reason;
        check((bool)(cases[i].reason == NULL
                         ? accepted : !accepted && strcmp(reason, cases[i].reason) == 0),
              cases[i].text, accepted ? "accepted" : error.message);
    }
}

static const char bad[] = "malformed_model";
static const char twice[] = "repeated_model";

static void test_name_forms(void)
{
    static const Refusal cases[] = {
        /* ngspice assigns each of these to g. */
        {".param g.x=1\n", bad},
        {".param +g=1\n", bad},
        {".param -g=1\n", bad},
        {".param .g=1\n", bad},
        {".param 1g=1\n", bad},
        {".param g:x=1\n", bad},
        {".param g~=1\n", bad},
        {".param g-1=1\n", bad},
        {".func f.x(x) {x}\n", bad},
        {".func +f(x) {x}\n", bad},
        {".subckt s a b params: g.x=1\n.ends\n", bad},
        {".subckt s a b g+=1\n.ends\n", bad},
        {".param _g1=1 G_2 = 2\n", NULL},
        /* Functions and constants of ngspice. */
        {".func max(a,b) {a/1.2}\n", bad},
        {".func ABS(x) {x*2}\n", bad},
        {".func v(x) {1}\n", bad},
        {".func i(x) {1}\n", bad},
        {".func u(x) {1}\n", bad},
        {".func ddt(x) {1}\n", bad},
        {".func pwl(x) {1}\n", bad},
        {".func pwr(x,y) {1}\n", bad},
        {".func ternary_fcn(x,y,z) {1}\n", bad},
        {".param sqrt(x)={x}\n", bad},
        {".param sqrt=1\n", bad},
        {".param time=1\n", bad},
        {".param temper=1\n", bad},
        {".param hertz=1\n", bad},
        {".param e=1\n", bad},
        {".param off=1\n", bad},
        {".param pulse=1\n", bad},
        {".subckt s a b params: temper=1\n.ends\n", bad},
        {".param pi=3\n", bad},
        {".param pi=3.14159\n", NULL},
        {".param pi={3.1416}\n", NULL},
        {".func if(a,b,c) {a ? b : c}\n", NULL},
        /* The form of a function. */
        {".func f(x,x) {x}\n", bad},
        {".func f(x,) {x}\n", bad},
        {".func f(1) {1}\n", bad},
        {".func f(x) {x*2} 5\n", bad},
        {".func f(n) {v(n)}\n", bad},
        {".func f(x) {x==3 ? 1 : 0}\n", bad},
        {".func f(x) {x<>3}\n", bad},
        {".func f(x) {x<=3 ? 1 : v(a)>x}\n", NULL},
        {".func f(x)\n", bad},
        {".func f() {1}\n.func g(x, y) = {x*y}\n.func h(x) x*2\n.func k(x) 'x*2'\n", NULL}};
    check_texts(cases, sizeof cases / sizeof cases[0]);
}

/* One name in two sets, or in two places. */
static void test_name_clashes(void)
{
    static const char model[] = ".model rm r(r=1k)\n";
    static const Refusal cases[] = {
        {".model rm r(rsh=100)\n.param rm=1k\n", twice},
        {".param rm=1k\n.model rm r(rsh=100)\n", twice},
        {".param s=1\n" SUB("R1 a b 1"), twice},
        {".param f=1\n" SUB(".func f(x) {x}"), twice},
        {".param rm=1\n" SUB(".model rm r(rsh=1)"), twice},
        {".model rm r(rsh=1)\n.subckt s a b params: rm=1\n.ends\n", twice},
        {SUB(".param rm=1\n.model rm r(rsh=1)"), twice},
        {".func f(x) {x}\n" SUB(".param f=1"), twice},
        {SUB(".param rm=1") ".subckt t a b\n.model rm r(rsh=1)\n.ends\n", NULL},
        {".subckt s a b params: s=1\nR1 a b {s}\n.ends\n", NULL},
        /* A name of a node or an element is not replaced. */
        {".param a=1 r1=2\n" SUB("R1 a b 1k"), NULL},
        /* A parameter of a caller hides a global parameter in the callee. */
        {".param k=1\n.subckt t a b\nR1 a b {k}\n.ends\n"
         ".subckt s a b\n.param k=2\nX1 a b t\n.ends\n", twice},
        {".param k=1\n.subckt s a b params: k=2\nX1 a b t\n.ends\n"
         ".subckt t a b\nR1 a b {k}\n.ends\n", twice},
        {".param k=1\n.func f(x) {x*k}\n" SUB(".param k=2\nR1 a b {f(1)}"),
         twice},
        {".param k=1\n.func f(k) {k*2}\n" SUB(".param k=2\nR1 a b {f(k)}"),
         NULL},
        {".param k=1\n" SUB(".param k=2\nR1 a b {k}"), NULL}};
    check_texts(cases, sizeof cases / sizeof cases[0]);
    static const char parameter[] = ".param rm=1k\n";
    check(add(model), "clashes", "model");
    check((bool)(!cp_spice_library_add(&library, 1U, parameter,
                                       sizeof parameter - 1U, &error)
                 && strcmp(error.reason, twice) == 0
                 && strncmp(error.message, "Line 1 ", 7U) == 0), "clashes",
          "a parameter of another file");
}

#define CALL(header, call) \
    ".subckt s a b params: q=3\nX1 a b " call "\n.ends\n" \
    ".subckt t a b " header "\nR1 a b 1k\n.ends\n"

static void test_calls(void)
{
    static const Refusal cases[] = {
        {CALL("params: k=1", "t params: kk=0.5"), bad},
        {CALL("params: k=1", "t kk=0.5"), bad},
        {CALL("", "t k=0.5"), bad},
        {CALL("k=1", "t k=2 m=2"), bad},
        {CALL("k=1", "t k=2 k=3"), bad},
        {CALL("k=1\n.param j=2", "t j=3"), bad},
        {CALL("k=1", "t params: k"), bad},
        {CALL("k=1", "t k=5 6"), bad},
        {CALL("k=1", "t k=1k5"), bad},
        {CALL("k=1", "0 t"), bad},
        {".subckt t a b c\nR1 a b 1k\nR2 b c 1k\n.ends\n" SUB("X1 a b t"), bad},
        {SUB("X1"), bad},
        {SUB("X1 a"), bad},
        /* The called subcircuit has its own q. */
        {CALL("k=1 q=9", "t k={q}"), bad},
        {CALL("k=1\n.param q=9", "t k={q*2}"), bad},
        {CALL("k=1 q=9", "t k={q+1} q={k}"), bad},
        {CALL("k=1 q=9", "t k={q+1} q={q}"), NULL},
        {CALL("k=1 q=9", "t q=q k='q'"), NULL},
        {CALL("k={j}\n.param j=5", "t"), twice},
        {CALL("j=1 k={j*2}", "t j=3"), NULL},
        {CALL("params: k=1", "t PARAMS: K = {2*q}"), NULL},
        {CALL("params: k=1 m=1", "t m=2, k=1.5"), NULL},
        {CALL("k=1", "t params:"), NULL},
        {CALL("k=1", "t k=2*q"), NULL},
        /* Another file can have this subcircuit, or ngspice reports it. */
        {SUB("X1 a b c other k=1"), NULL}};
    check_texts(cases, sizeof cases / sizeof cases[0]);
    static const char caller[] = "\n" SUB("X1 a b t kk=1");
    static const char callee[] = "\n\n.subckt t a b params: k=1\n.ends\n";
    check(add(caller), "calls", "no definition yet");
    check((bool)(!cp_spice_library_add(&library, 1U, callee, sizeof callee - 1U,
                                       &error)
                 && strcmp(error.reason, bad) == 0
                 && strncmp(error.message, "Line 3 ", 7U) == 0), "calls",
          error.message);
}

/* A number: digits, an exponent, and letters as its scale and unit. */
static void test_numbers(void)
{
    static const char *const right[] = {"1", "1.5", ".5", "5.", "1e3", "1e-3",
        "1.5E+3", "1k", "1kohm", "10uF", "1F", "1mil", "1meg", "1M", "4.7K",
        "+5", "-5", "1mv", "{1k}", "'1k*2'", "{ 2 * (-3) + 1 }", "1e3k"};
    static const char *const wrong[] = {"1k5", "0k5", "1,5k", "1k 5", "2k,5",
        "1_000", "1k+500", "1k-1", "1k*2", "1.5.3k", "5.0.0", "0x10", "0xc", "1k|2",
        "1k?2", "1k:2", "1k~2", "1k!", "1e 3", "1=2", "--5", "+-5", ".", "+",
        "1e+", "1e-a", "{1k}5", "{1k}{2}", "{1k}+500", "5{1k}", "(5)",
        "{}", "{1k 5}", "{1k5}", "'1k'5"};
    static const char *const frames[] = {".subckt s a b\nR1 a b ",
        ".subckt s a b\nR1 a b r=", ".subckt s a b\nC1 a b ",
        ".subckt s a b\nL1 a b 1u rser=", ".subckt s a b\nV1 a b ",
        ".subckt s a b\nV1 a b dc ", ".subckt s a b\nV1 a b 1 ac 0 ",
        ".subckt s a b\nI1 a b 0 pulse(0 ", ".subckt s a b\nE1 a 0 b 0 ",
        ".subckt s a b\nF1 a 0 v1 ", ".subckt s a b\nK1 l1 l2 ",
        ".subckt s a b\nQ1 a b b qq area=", ".subckt s a b\nD1 a b dd area=",
        ".subckt s a b\nM1 a b b b mm w=",
        ".subckt s a b\nJ1 a b b jj ", ".subckt s a b\nT1 a 0 b 0 z0=50 td=",
        ".subckt s a b\nB1 a b v=1 tc1=", ".subckt s a b\nX1 a b t k=",
        ".subckt s a b\n.param k=", ".subckt s a b\n.model m d(rs=",
        ".subckt s a b\n.model m d rs="};
    for (size_t f = 0U; f < sizeof frames / sizeof frames[0]; ++f) {
        const size_t count = sizeof right / sizeof right[0];
        for (size_t i = 0U; i < count + sizeof wrong / sizeof wrong[0]; ++i) {
            const char *value = i < count ? right[i] : wrong[i - count];
            const bool closed = (bool)(strchr(frames[f], '(') != NULL);
            /* A second number is right in the list of a source. A parameter can
             * have an expression without braces, where mil is not a unit. */
            const bool list = (bool)(strstr(frames[f], " ac ") != NULL
                                     || strstr(frames[f], "pulse") != NULL);
            const bool free = (bool)(strstr(frames[f], " k=") != NULL);
            if ((list && i >= count && value[0] != '{' && value[1] != 'e'
                 && strpbrk(value, " ,") != NULL)
                || (free && (strcmp(value, "1mil") == 0
                             || (i >= count && strpbrk(value, "+-*?:(") != NULL)))) {
                continue;
            }
            CpText text;
            cp_text_init(&text, buffer, sizeof buffer);
            cp_text_add(&text, frames[f]);
            cp_text_add(&text, value);
            cp_text_add(&text, closed ? ")\n.ends\n" : "\n.ends\n");
            const bool accepted = add(buffer);
            check((bool)(accepted == (i < count)
                         && (accepted || strcmp(error.reason, bad) == 0)),
                  buffer, accepted ? "accepted" : error.message);
        }
    }
}

static void test_expressions(void)
{
    static const char *const right[] = {"3--2", "2*(-a)", "-a*2", "2*-3",
        "a ? -1 : 5", "(a>0) ? b : c", "a>0 ? b : a<1 ? c : 5",
        "a ? (b ? 3 : 4) : 5", "-a**2",
        "!a", "a && !b", "a==1 || b!=2", "a<>b", "2^3", "max(a, b)",
        "f(a)", "f()", "ln(2)", "pow(a,2)", "a*(b+c)/2", "1e-3", "10u*a",
        "if(a>1,2,3)", "f((a==b))", "max(a==b,2)", "-(-a)", "max(-a,-b)",
        "(a==b)>c", "a==(b>c)", "a>b && c>1 ? 1 : a<b", "max(a>1,b>1)",
        "(2**3)**2", "2**(3**2)", "2**3*2**2", "max(2**3,2**2)", "2^3+2^2"};
    static const char *const wrong[] = {"2*-a", "2*-(a)", "2*-3**2", "2*-3^2",
        "a>0 ? -b : 5", "!a^2", "f(a==b)", "2+f(1,a!=b)", "!(a)**2", "a ? b ? 3 : 4 : 5",
        "2+-a", "2*+3", "- -a", "max(1,5,3)", "sqrt(4,9)",
        "max(5)", "sqrt 4", "exp+3", "max", "(2,3)", "1e-a", "0x10", "1mil",
        "a b", "a&b", "a|b", "~a", "a+", "*a", "a?b", "a:b", "(a", "a**",
        "()", "sqrt()", "a=b", "v(1", "{a}", "a.b", "a..b", "f(1,)", "0==0>1",
        "a>b==c", "3>2>1", "a!=b!=c", "2**3**2", "2^3^2", "a**b^c",
        "1+2**3**2"};
    for (size_t i = 0U; i < sizeof right / sizeof right[0]
         + sizeof wrong / sizeof wrong[0]; ++i) {
        const size_t count = sizeof right / sizeof right[0];
        CpText text;
        cp_text_init(&text, buffer, sizeof buffer);
        cp_text_add(&text, ".param r={");
        cp_text_add(&text, i < count ? right[i] : wrong[i - count]);
        cp_text_add(&text, "}\n");
        const bool accepted = add(buffer);
        check((bool)(accepted == (i < count)
                     && (accepted || strcmp(error.reason, bad) == 0)), buffer,
              accepted ? "accepted" : error.message);
    }
}

static void test_elements(void)
{
    static const Refusal cases[] = {
        /* No value: ngspice uses 0, or it removes the element. */
        {ELEMENT("C1 a b ic=0"), bad},
        {ELEMENT("L1 a b ic=0"), bad},
        {ELEMENT("R1 a b tc1=0.1"), bad},
        {ELEMENT("I1 a b"), bad},
        {ELEMENT("K1 l1 l2"), bad},
        {ELEMENT("V1 a b dc"), bad},
        {ELEMENT("E1 a 0 b 0"), bad},
        {ELEMENT("E1 a 0"), bad},
        {ELEMENT("F1 a 0 v1"), bad},
        {ELEMENT("B1 a b"), bad},
        {ELEMENT("B1 a b v="), bad},
        {ELEMENT("D1 a b"), bad},
        /* More than one value: ngspice uses one of them. */
        {ELEMENT("R1 a b 1k r=2k"), bad},
        {ELEMENT("C1 a b 1u q={v(a)}"), bad},
        {ELEMENT("R1 a b 1k resistance=2k"), bad},
        {ELEMENT("R1 a b 1k tc=0.1 tc1=0.2"), bad},
        {ELEMENT("K1 l1 l2 0.9 k=0.5"), bad},
        {ELEMENT("K1 l1 l2 l3 0.9"), bad},
        {ELEMENT("V1 a b 5 dc 6"), bad},
        {ELEMENT("V1 a b dc 5 dc 6"), bad},
        {ELEMENT("V1 a b pulse(0 1) sin(0 1)"), bad},
        {ELEMENT("V1 a b pulse(0 1) 5"), bad},
        {ELEMENT("V1 a b sin(0 1 1k 0 0 0 7)"), bad},
        {ELEMENT("V1 a b pulse(1)"), bad},
        {ELEMENT("V1 a b pwl(0 0 1)"), bad},
        {ELEMENT("V1 a b pwl(0 0 1m 1 5)"), bad},
        {ELEMENT("V1 a b 5 foo=1"), bad},
        {ELEMENT("Q1 a b b qq 2 area=3"), bad},
        {ELEMENT("M1 a b b b mm w=1u w=2u"), bad},
        {ELEMENT("Q1 a b b qq 2_"), bad},
        {ELEMENT("Q1 a b b qq 2:"), bad},
        {ELEMENT("D1 a b dd 2"), bad},
        {ELEMENT("D1 a b dd 2 off"), bad},
        {ELEMENT("R1 a b 1k tc=0.1 0.2 tc2=0.3"), bad},
        {ELEMENT("S1 a b a b sw on off"), bad},
        {ELEMENT("W1 a b v1 sw off off"), bad},
        {ELEMENT("Q1 a b b 2n2222 2"), NULL},
        {ELEMENT("Q1 a b b 0 2n2222"), NULL},
        {ELEMENT("Z1 a b b zz 5"), bad},
        /* ngspice ignores the bulk of this transistor. */
        {ELEMENT("M1 a b b 0 mm\n.model mm vdmos(vto=1)"), bad},
        {".model mm vdmos(vto=1)\n" ELEMENT("M1 a b b 0 mm"), bad},
        {ELEMENT("M1 a b b 0 mm") ".model mm vdmos(vto=1)\n", bad},
        {ELEMENT("M1 a b b b mm") ".model mm vdmos(vto=1)\n", NULL},
        {ELEMENT("M1 a b b mm") ".model mm vdmos(vto=1)\n", NULL},
        {ELEMENT("M1 a b b t1 t2 mm thermal") ".model mm vdmos(vto=1)\n", NULL},
        {ELEMENT("M1 a b b 0 mm") ".model mm nmos(vto=1)\n", NULL},
        /* ngspice ignores the parameter, and then the model. */
        {ELEMENT("R1 a b {1k*v(a)} temp=50"), bad},
        {ELEMENT("R1 a b {1k*v(a)} tc=0.1"), bad},
        {ELEMENT("R1 a b {1k*v(a)} foo"), bad},
        {ELEMENT("R1 a b rmod r={1k*v(a)}"), bad},
        {ELEMENT("C1 a b c={1u*v(a)} ic=1"), bad},
        {ELEMENT("C1 a b c={1u*v(a)} m=2 tc1=0.1"), NULL},
        {ELEMENT("S1 a b a b sw 5"), bad},
        {ELEMENT("D1 a b b dd"), bad},
        {ELEMENT("E1 a 0 b 0 2 value={v(b)}"), bad},
        {ELEMENT("E1 a 0 b 0 2 m=2"), bad},
        /* ngspice does not evaluate k==3 to 1 for k=3. */
        {ELEMENT("B1 a b v={k==3 ? 1 : 0}"), bad},
        {ELEMENT("B1 a b v=v(a)*(k<=3)"), bad},
        {ELEMENT("B1 a b v=k>3 && v(a)>1 ? 1 : 0"), bad},
        {ELEMENT("B1 a b v=v(a)+floor(k*2)"), bad},
        {ELEMENT("B1 a b v=sgn(k-3)"), bad},
        {ELEMENT("B1 a b v=v(a)+(f(k)>3)"), bad},
        {ELEMENT("B1 a b v=1<v(a)<3"), bad},
        {ELEMENT("B1 a b v=v(a)==1>0"), bad},
        {ELEMENT("B1 a b v=v(a)-k>=0 && v(b)<k ? sgn(v(a)-k) : 3==3"), NULL},
        {ELEMENT("B1 a b v=(temper>k) + (1<2) + (pi>3) + floor(2.5)"), NULL},
        {ELEMENT("R1 a b {k==3 ? floor(k) : 5}"), NULL},
        {ELEMENT("B1 a b v=v(a) 5"), bad},
        {ELEMENT("B1 a b v=v(a) i=1"), bad},
        {ELEMENT("B1 a b v=pwl(v(a),0,0,1)"), bad},
        /* The ends are flat, so only the odd number of values is wrong. */
        {ELEMENT("B1 a b v=pwl(v(a),0,5,1,5,2)"), bad},
        /* ngspice reads this as a charge. */
        {ELEMENT("C1 a b {1u*v(a)}"), bad},
        {ELEMENT("C1 a b c={1u*v(a)}"), NULL},
        {ELEMENT("C1 a b q={1u*v(a)}"), NULL},
        {ELEMENT("R1 a b {1k+v(a)}"), NULL},
        {ELEMENT("R1 a b r='1k+v(a)*-2'"), NULL},
        {ELEMENT("R1 a b rmod 1k"), NULL},
        {ELEMENT("R1 a b rmod l=1u w=2u"), NULL},
        {ELEMENT("R1 a b 1k tc=0.1 0.2 m=2"), NULL},
        {ELEMENT("R1 a b 1k tc1 = 0.1, tc2 = 0.2"), NULL},
        {ELEMENT("C1 a b 1uF"), NULL},
        {ELEMENT("L1 a b l=1u"), NULL},
        {ELEMENT("K1 l1 l2 k=0.9"), NULL},
        {ELEMENT("V1 a b"), NULL},
        {ELEMENT("V1 a b dc 5 ac 0 90"), NULL},
        {ELEMENT("V1 a b 5 pwl(0,0 1m,{2*2})"), NULL},
        {ELEMENT("V1 a b pwl((0 0) (1m 5)) td=1"), NULL},
        {ELEMENT("V1 a b sine(0 1 1k)"), NULL},
        {ELEMENT("V1 a b pulse 0 1 0 1n 1n 1u 2u"), NULL},
        {ELEMENT("I1 a b exp(0 1 0 1n 1n 1u) m=2"), NULL},
        {ELEMENT("D1 a b dd area=2 temp=50 off"), NULL},
        {ELEMENT("Q1 a b b qq"), NULL},
        {ELEMENT("Q1 a b b 0 qq 2"), NULL},
        {ELEMENT("Q1 a b b 0 qq area=2 off"), NULL},
        {ELEMENT("M1 a b b b mm l=1u w=10u ad=1p"), NULL},
        {ELEMENT("M1 a b b b mm m=2 thermal"), NULL},
        {ELEMENT("J1 a b b jj 2 off"), NULL},
        {ELEMENT("S1 a b a b sw on"), NULL},
        {ELEMENT("W1 a b v1 sw off"), NULL},
        {ELEMENT("T1 a 0 b 0 z0=50 td=1n"), NULL},
        {ELEMENT("E1 a 0 b 0 2"), NULL},
        {ELEMENT("E1 a 0 (b,0) 2"), NULL},
        {ELEMENT("E1 a 0 vcvs b 0 gain=2"), NULL},
        {ELEMENT("E1 a 0 value = {v(b)*-2}"), NULL},
        {ELEMENT("E1 a 0 vol='v(b)*2'"), NULL},
        {ELEMENT("G1 a 0 value {v(b)*2}"), NULL},
        {ELEMENT("G1 a 0 cur='v(b)*2'"), NULL},
        {ELEMENT("G1 a 0 b 0 2m m=2"), NULL},
        {ELEMENT("F1 a 0 v1 2 m=3"), NULL},
        {ELEMENT("H1 a 0 v1 {2*3}"), NULL},
        {ELEMENT("B1 a b v={v(a)>1 ? -v(b) : 0} tc1=0.1"), NULL},
        {ELEMENT("B1 a b i = v(a)*2 + i(v1)"), NULL},
        {ELEMENT("B1 a b v=pwl(v(a),0,0,1,0,2,{2*3},3,{2*3})"), NULL}};
    check_texts(cases, sizeof cases / sizeof cases[0]);
}

/* A text of a model file, and a part of the message that refuses it, or NULL. */
typedef struct {
    const char *text;
    const char *message;
} Message;

static void check_messages(const Message *cases, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const bool accepted = add(cases[i].text);
        const bool right = accepted ? cases[i].message == NULL
            : cases[i].message != NULL
                && strstr(error.message, cases[i].message) != NULL;
        check(right, cases[i].text, accepted ? "accepted" : error.message);
    }
}

/* Each run starts from the operating point, so an initial condition has no
 * effect. Models often have ic=0. */
static void test_initial_conditions(void)
{
    static const char point[] = "starts from the operating point";
    static const Message cases[] = {
        {ELEMENT("C1 a b 1u ic=5"), point},
        {ELEMENT("C1 a b 1u ic=-1m"), point},
        {ELEMENT("C1 a b ic=5 c=1u"), point},
        {ELEMENT("C1 a b 1u ic={5}"), point},
        {ELEMENT(".param k=0\nC1 a b 1u ic={k}"), point},
        {ELEMENT(".param k=0\nC1 a b 1u ic=k"), point},
        {ELEMENT("C1 a b c={1u*v(a)} ic=1"), point},
        {ELEMENT("C1 a b 1u ic=0,1"), point},
        {ELEMENT("L1 a b 1u ic=1"), point},
        {ELEMENT("D1 a b dd ic=0.5"), point},
        {ELEMENT("Q1 a b b qq ic=0.6,5"), point},
        {ELEMENT("Q1 a b b qq ic=0,5"), point},
        {ELEMENT("Q1 a b b qq icvbe=0.6"), point},
        {ELEMENT("Q1 a b b qq icvce=5"), point},
        {ELEMENT("M1 a b b b mm ic=0,0,3"), point},
        {ELEMENT("M1 a b b b mm icvds=1"), point},
        {ELEMENT("M1 a b b b mm icvgs=1"), point},
        {ELEMENT("M1 a b b b mm icvbs=1"), point},
        {ELEMENT("J1 a b b jj ic=1,2"), point},
        {ELEMENT("Z1 a b b zz icvds=1"), point},
        {ELEMENT("T1 a 0 b 0 z0=50 td=1n ic=0,0,0,1"), point},
        {ELEMENT("T1 a 0 b 0 z0=50 td=1n v1=1"), point},
        {ELEMENT("T1 a 0 b 0 z0=50 td=1n i2=1"), point},
        {ELEMENT("C1 a b 1u ic=0"), NULL},
        {ELEMENT("C1 a b 1u ic=0.00V"), NULL},
        {ELEMENT("C1 a b 1u ic = { 0 }"), NULL},
        {ELEMENT("C1 a b c={1u*v(a)} ic=0"), NULL},
        {ELEMENT("L1 a b 1u ic=-0"), NULL},
        {ELEMENT("Q1 a b b qq ic=0,0 off"), NULL},
        {ELEMENT("M1 a b b b mm ic=0,0,0"), NULL},
        {ELEMENT("T1 a 0 b 0 z0=50 td=1n v1=0 i1=0"), NULL}};
    check_messages(cases, sizeof cases / sizeof cases[0]);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check((bool)(add(cases[i].text) == false
                     || library.definitions[0].initial), cases[i].text,
              "no mark for the note");
    }
    check((bool)(add(ELEMENT("C1 a b 1u")) && !library.definitions[0].initial),
          "initial conditions", "a mark without a condition");
}

/* A part that no analysis of Copperline uses, or that ngspice uses only for
 * another kind of element. */
static void test_unused_parts(void)
{
    static const char points[] = "only for the function pwl";
    static const char amplitude[] = "amplitude for an AC analysis";
    static const Message cases[] = {
        {ELEMENT("V1 a b pulse(0 5 0 1n 1n 1u 2u) td=1u"), points},
        {ELEMENT("V1 a b sin(0 1 1k) td=1m"), points},
        {ELEMENT("V1 a b sine(0 1 1k) td=1m"), points},
        {ELEMENT("V1 a b exp(0 1 0 1n) td=1m"), points},
        {ELEMENT("V1 a b sffm(0 1 1k) td=1m"), points},
        {ELEMENT("V1 a b am(1 0 1k 10k) td=1m"), points},
        {ELEMENT("V1 a b pulse(0 5 0 1n 1n 1u 2u) r=0"), points},
        {ELEMENT("V1 a b sin(0 1 1k) r=0"), points},
        {ELEMENT("V1 a b exp(0 1 0 1n) r=0"), points},
        {ELEMENT("V1 a b sffm(0 1 1k) r=0"), points},
        {ELEMENT("V1 a b am(1 0 1k 10k) r=0"), points},
        {ELEMENT("V1 a b 5 td=1m"), points},
        {ELEMENT("I1 a b pwl(0 0 1m 1) td=1m"), points},
        {ELEMENT("I1 a b pwl(0 0 1m 1) r=0"), points},
        {ELEMENT("V1 a b pwl(0 0 1m 1) td=1m r=0"), NULL},
        {ELEMENT("V1 a b ac"), amplitude},
        {ELEMENT("V1 a b dc 5 ac 1 90"), amplitude},
        {ELEMENT("I1 a b ac=1m"), amplitude},
        {ELEMENT(".param k=0\nV1 a b ac {k}"), amplitude},
        {ELEMENT("V1 a b dc 5 ac 0"), NULL},
        {ELEMENT("V1 a b distof1 1"), "distof1"},
        {ELEMENT("I1 a b 1 distof2 0.1 0"), "distof2"},
        {ELEMENT("V1 a b 5 portnum=1"), "does not have this parameter"},
        {ELEMENT("T1 a 0 b 0 z0=50 td=1n f=1k"), "f= and nl="},
        {ELEMENT("T1 a 0 b 0 z0=50 nl=0.5 td=1n"), "f= and nl="},
        {ELEMENT("T1 a 0 b 0 z0=50 f=1k nl=0.5"), NULL},
        {ELEMENT("B1 a b v=v(a) m=2"), "does not have this parameter"},
        {ELEMENT("E1 a b value={v(a)} m=2"), "does not have this parameter"},
        {ELEMENT("B1 a b v=v(a) reciprocm=1"), "does not have this parameter"},
        {ELEMENT("B1 a b i=v(a) m=2 reciprocm=1"), NULL},
        {ELEMENT("G1 a b value={v(a)} m=2"), NULL}};
    check_messages(cases, sizeof cases / sizeof cases[0]);
}

/* pwl() in an expression continues past its ends, and a source pwl holds its
 * value. */
static void test_flat_ends(void)
{
    static const char line[] = "straight line";
#define POINTS(list) ELEMENT("B1 a b v={pwl(v(a)," list ")}")
    static const Message cases[] = {
        {POINTS("0,0,1,1"), line},
        {POINTS("0,0,1,1,2,1"), line},
        {POINTS("-1,0,0,0,1,1"), line},
        {POINTS("0,0,1,0,2,1,3,2"), line},
        {POINTS("0,-1,1,1"), line},
        {POINTS("0,1,1,1.000001"), line},
        {POINTS("0,1m,1,1"), line},
        {POINTS("0,{k},1,{j}"), line},
        {ELEMENT("B1 a b v=1+pwl(time, 0, 0, 1u, 1)"), line},
        {ELEMENT("R1 a b r={pwl(v(a),0,1k,1,2k)}"), line},
        {ELEMENT("E1 a b value={max(pwl(v(a),0,0,1,1),0)}"), line},
        {ELEMENT("B1 a b v={pwl(pwl(v(a),0,0,1,1),-1,0,0,0,1,1,2,1)}"), line},
        {".func f(x) {pwl(x,0,0,1,1)}\n", line},
        {".func f(x) {pwl(x,-1,0,0,0,1,1,2,1)}\n", NULL},
        {POINTS("-1,0,0,0,1,1,2,1"), NULL},
        {POINTS("0,1,1,1"), NULL},
        {POINTS("0,1m,1,0.001"), NULL},
        {POINTS("0,1meg,1,1000k"), NULL},
        {POINTS("0,25.4u,1,1mil"), NULL},
        {POINTS("0,-1,1,{-1}"), NULL},
        {POINTS("0,-5, 1, -5 , 2, +7, 3, 7.0"), NULL},
        {POINTS("0,1e-3,1,1m,2,2e3,3,2k"), NULL},
        {POINTS("0,{k},1,{k}"), NULL},
        {POINTS("0,0,1,0,2,5,3,5,4,5"), NULL},
        {ELEMENT("B1 a b v={pwl(v(a,b),0,0,1,0)}"), NULL}};
#undef POINTS
    check_messages(cases, sizeof cases / sizeof cases[0]);
}

/* The message says what to write. */
static void test_messages(void)
{
    static const Message cases[] = {
        {ELEMENT("D1 a b dd 2"), "area="},
        {ELEMENT("B1 a b v=limit(v(a),-1,1)"), "min(max(x,lo),hi)"},
        {ELEMENT("S1 a b a b sw on off"), "two initial states"},
        {".param rval=1k\n" ELEMENT("R1 a b rval"), "{rval}"},
        {ELEMENT("R1 a b rval") ".param rval=1k\n", "{rval}"},
        {ELEMENT(".param rval=1k\nR1 a b rval m=2"), "{rval}"},
        {ELEMENT(".param rval=1n\nC1 a b rval"), "{rval}"},
        {".subckt s a b params: rval=1n\nL1 a b rval\n.ends\n", "{rval}"},
        {ELEMENT(".param rval=1n\nR1 a b 1k rval"), "{rval}"},
        {ELEMENT(".param rval=1n\nR1 a b {rval}"), NULL},
        {ELEMENT(".param rval=1n\nR1 a b r=rval"), NULL},
        {ELEMENT(".param rval=1n\nR1 rval b 1k"), NULL},
        {ELEMENT("R1 a b rval") ".subckt t a b\n.param rval=1\n.ends\n", NULL},
        {ELEMENT("R1 a b rmod l=1u") ".model rmod r(rsh=100)\n", NULL}};
    check_messages(cases, sizeof cases / sizeof cases[0]);
    /* The line is that of the element, also if the parameter comes later. */
    check((bool)(!add(".subckt s a b\nR1 a b rval\n.param rval=1k\n.ends\n")
                 && strncmp(error.message, "Line 2 ", 7U) == 0), "line",
          error.message);
    static const char element[] = "\n\n.subckt s a b\nR1 a b rval\n.ends\n";
    static const char parameter[] = "* text\n.param rval=1k\n";
    check((bool)(add(element)
                 && !cp_spice_library_add(&library, 1U, parameter,
                                          sizeof parameter - 1U, &error)
                 && strncmp(error.message, "Line 2 ", 7U) == 0
                 && strstr(error.message, "earlier model file") != NULL),
          "line of another file", error.message);
}

/* Write levels subcircuits. Each one calls the one before it two times. */
static void write_tree(unsigned levels, const char *first)
{
    CpText text;
    cp_text_init(&text, buffer, sizeof buffer);
    cp_text_add(&text, ".subckt t0 a b\n");
    cp_text_add(&text, first);
    cp_text_add(&text, "\n.ends\n");
    for (unsigned i = 1U; i <= levels; ++i) {
        cp_text_add(&text, ".subckt t");
        cp_text_uint(&text, i);
        cp_text_add(&text, " a b\nX1 a b t");
        cp_text_uint(&text, i - 1U);
        cp_text_add(&text, "\nX2 a b t");
        cp_text_uint(&text, i - 1U);
        cp_text_add(&text, "\n.ends\n");
    }
}

/* Few lines can need all the memory of the computer. */
static void test_call_tree(void)
{
    static const char many[] = "too many elements";
    static const char loop[] = "calls itself";
    /* 3 * 2^12 - 2 elements, and two times this number. */
    write_tree(12U, "R1 a b 1k");
    check(add(buffer), "call tree", error.message);
    write_tree(13U, "R1 a b 1k");
    check((bool)(!add(buffer) && strcmp(error.reason, "limit_exceeded") == 0
                 && strstr(error.message, many) != NULL
                 && strncmp(error.message, "Line 52 ", 8U) == 0), "call tree",
          error.message);
    write_tree(200U, "R1 a b 1k");
    check((bool)(!add(buffer) && strstr(error.message, many) != NULL),
          "call tree", error.message);
    write_tree(3U, "X1 a b t3");
    check((bool)(!add(buffer) && (strstr(error.message, loop) != NULL
                                  || strstr(error.message, many) != NULL)),
          "call tree", error.message);
    check((bool)(!add(ELEMENT("X1 a b s"))
                 && strstr(error.message, loop) != NULL), "call tree",
          error.message);
    /* The callee can be in a later file. */
    static const char caller[] = ELEMENT("X1 a b t");
    static const char callee[] = ".subckt t a b\nX1 a b s\n.ends\n";
    check((bool)(add(caller)
                 && !cp_spice_library_add(&library, 1U, callee,
                                          sizeof callee - 1U, &error)
                 && strstr(error.message, loop) != NULL), "call tree",
          error.message);
}

/* The parameters with more than one name. Each row has the names of one type
 * and level that the command devhelp of ngspice 42 lists with one number, such
 * as "devhelp -type -flags vbic". Two names of one parameter are refused, and
 * all first names together are permitted. */
typedef struct {
    const char *start;
    const char *end;
    const char *groups;
} Aliases;

static const Aliases alias_rows[] = {
        {".model m d ", "\n",
         "is=js tnom=tref trs=trs1 cjo=cj0=cj vj=pb m=mj cjp=cjsw "
         "ikf=ik cta=ctc tpb=tvj ibv=ib"},
        {".model m d(level=3 ", ")\n",
         "is=js tnom=tref trs=trs1 cjo=cj0=cj vj=pb m=mj cjp=cjsw "
         "ikf=ik cta=ctc tpb=tvj ibv=ib"},
        {".model m npn ", "\n",
         "tnom=tref vaf=va ikf=ik ise=c2 var=vb isc=c4 vje=pe mje=me "
         "vjc=pc mjc=mc cjs=csub=ccs vjs=ps mjs=ms trb1=trb trc1=trc "
         "tre1=tre nkf=nk"},
        {".model m pnp ", "\n",
         "tnom=tref vaf=va ikf=ik ise=c2 var=vb isc=c4 vje=pe mje=me "
         "vjc=pc mjc=mc cjs=csub=ccs vjs=ps mjs=ms trb1=trb trc1=trc "
         "tre1=tre nkf=nk"},
        {".model m npn(level=4 ", ")\n",
         "tnom=tref vo=v0 cbeo=cbe0 cbco=cbc0 qco=qc0 xvo=xv0 "
         "xrcx=xrc xrbx=xrb vbe_max=bvbe vbc_max=bvbc vce_max=bvce "
         "vsub_max=bvsub"},
        {".model m pnp(level=9 ", ")\n",
         "tnom=tref vo=v0 cbeo=cbe0 cbco=cbc0 qco=qc0 xvo=xv0 "
         "xrcx=xrc xrbx=xrb vbe_max=bvbe vbc_max=bvbc vce_max=bvce "
         "vsub_max=bvsub"},
        {".model m nmos ", "\n",
         "vto=vt0 u0=uo"},
        {".model m pmos(level=2 ", ")\n",
         "vto=vt0 u0=uo"},
        {".model m nmos(level=3 ", ")\n",
         "vto=vt0 delvto=delvt0 u0=uo"},
        {".model m nmos(level=6 ", ")\n",
         "vto=vt0 u0=uo"},
        {".model m nmos(level=9 ", ")\n",
         "vto=vt0 delvto=delvt0 u0=uo"},
        {".model m vdmos ", "\n",
         "vto=vth0 tcvth=vtotc mu=bex"},
        {".model m njf ", "\n",
         "vt0=vto"},
        {".model m pjf(level=2 ", ")\n",
         "vbi=pb vt0=vto"},
        {".model m nmf ", "\n",
         "vt0=vto"},
        {".model m r ", "\n",
         "narrow=dw short=dlr tc1=tc1r tc2=tc2r defw=w r=res"},
        {".model m res ", "\n",
         "narrow=dw short=dlr tc1=tc1r tc2=tc2r defw=w r=res"},
        {".model m c ", "\n",
         "cj=cox cjsw=capsw defw=w defl=l"},
        {".model m cap ", "\n",
         "cj=cox cjsw=capsw defw=w defl=l"},
        {".subckt s a b\nr1 a b rm ", "\n.ends\n",
         "tc=tc1 noisy=noise"},
        {".subckt s a b\nz1 a b b zm ", "\n.ends\n",
         "area=m"},
        {".subckt s a b\nt1 a 0 b 0 ", "\n.ends\n",
         "z0=zo"}};

/* Copy the name at a position. The position is then after it. */
static bool take_alias(const char *text, size_t *at, char out[16])
{
    size_t count = 0U;
    while (text[*at] != '\0' && text[*at] != ' ' && text[*at] != '='
           && count < 15U) {
        out[count] = text[*at];
        count++;
        (*at)++;
    }
    out[count] = '\0';
    return count > 0U;
}

/* True if the filter permits two names, or the names in list. */
static bool add_names(const Aliases *row, const char *left, const char *right)
{
    CpText text;
    cp_text_init(&text, buffer, sizeof buffer);
    cp_text_add(&text, row->start);
    cp_text_add(&text, left);
    cp_text_add(&text, "=0 ");
    cp_text_add(&text, right);
    cp_text_add(&text, "=0");
    cp_text_add(&text, row->end);
    return add(buffer);
}

/* Check each two names of the group at a position. */
static void check_group(const Aliases *row, size_t *at)
{
    char names[4][16];
    size_t count = 0U;
    while (count < 4U && take_alias(row->groups, at, names[count])) {
        count++;
        if (row->groups[*at] != '=') {
            break;
        }
        (*at)++;
    }
    for (size_t i = 0U; i < count; ++i) {
        for (size_t k = i + 1U; k < count; ++k) {
            const bool accepted = add_names(row, names[i], names[k]);
            check((bool)(!accepted
                         && strstr(error.message, "two values") != NULL),
                  buffer, accepted ? "accepted" : error.message);
        }
    }
    check((bool)(count > 1U), "aliases", row->groups);
}

static void test_aliases(void)
{
    for (size_t i = 0U; i < sizeof alias_rows / sizeof alias_rows[0]; ++i) {
        const Aliases *row = &alias_rows[i];
        char all[512];
        CpText text;
        size_t at = 0U;
        cp_text_init(&text, all, sizeof all);
        while (row->groups[at] != '\0') {
            char name[16];
            size_t start = at;
            (void)take_alias(row->groups, &start, name);
            cp_text_add(&text, name);
            cp_text_add(&text, "=0 ");
            check_group(row, &at);
            at += row->groups[at] == ' ' ? 1U : 0U;
        }
        cp_text_init(&text, buffer, sizeof buffer);
        cp_text_add(&text, row->start);
        cp_text_add(&text, all);
        cp_text_add(&text, row->end);
        check(add(buffer), buffer, error.message);
    }
    /* Two parameters in one type, and one in another. */
    static const Aliases mos = {".model m nmos ", "\n", ""};
    check(add_names(&mos, "cj", "cox"), "aliases", error.message);
}

static void test_models(void)
{
    static const Refusal cases[] = {
        {INNER("d(rs=5,00)"), bad},
        {INNER("d(rs=5 00)"), bad},
        {INNER("d(rs)"), bad},
        {INNER("d(rs= is=1n)"), bad},
        {INNER("d(5 rs=1)"), bad},
        {INNER("d(rs=1 rs=2)"), bad},
        {INNER("d(is=1n js=2n)"), bad},
        {INNER("d(cjo=1p rs=1 cj0=2p)"), bad},
        {INNER("npn(vaf=10 va=20)"), bad},
        {INNER("nmos(vto=1 vt0=2)"), bad},
        {INNER("nmos(is=1f js=1u mj=0.5 mjsw=0.3)"), NULL},
        {INNER("d(rs==1)"), bad},
        {INNER("d(rs=1 1x=2)"), bad},
        {INNER("d(infx=2)"), bad},
        {INNER("d(nanx=2)"), bad},
        {INNER("d(off rs=1)"), bad},
        {INNER("npn(bf=100 m=2)"), bad},
        {INNER("vdmos(vto=3) kp=5"), bad},
        {INNER("vdmos(vto=3, kp=5)"), bad},
        {INNER("vdmos((vto=3) kp=5)"), bad},
        {INNER("vdmos(vto=3 rd=(1))"), bad},
        {INNER("vdmos(vto=3 mfg=pchan1)"), bad},
        {INNER("nmos(pchan)"), bad},
        {".model vdmos vdmos(vto=3)\n", bad},
        {".model a.vdmos vdmos(vto=3)\n", bad},
        {".model vdmos_1 vdmos(vto=3)\n", NULL},
        {INNER("d"), NULL},
        {INNER("d()"), NULL},
        {INNER("d is=1n rs=0.5"), NULL},
        {INNER("d(is 1n rs 0.5)"), NULL},
        {INNER("d(is=1n, rs=0.5) cjo=1p"), NULL},
        {INNER("d(m=0.5 is={1n*2} tt='1n')"), NULL},
        {INNER("vdmos(vto=3 kp=5 mfg=maker qg=5n)"), NULL},
        {INNER("vdmos nchan vto=3 kp=5"), NULL},
        {INNER("vdmos(pchan vto=-3 kp=5)"), NULL},
        {INNER("sw(vt=1 vh=0.1 ron=1 roff=1meg)"), NULL}};
    check_texts(cases, sizeof cases / sizeof cases[0]);
}

/* Forms of the models of manufacturers. */
static void test_makers(void)
{
    static const char *const texts[] = {
        "*SRC=1N4148W;DI_1N4148W;Diodes;Si; 75.0V 0.150A 4.00ns\n"
        ".MODEL DI_1N4148W D ( IS=5.84n RS=0.0600 BV=75.0 IBV=1.00u\n"
        "+ CJO=2.00p  M=0.333 N=1.86 TT=5.76n )\n",
        ".SUBCKT DI_BZX84C5V1 1 2\n*        Terminals    A   K\n"
        "D1 1 2 DF\nDZ 3 1 DR\nVZ 2 3 3.60\n"
        ".MODEL DF D ( IS=88.1p RS=0.620 N=1.10\n+ CJO=166p VJ=1.00 M=0.330 TT=50.1n )\n"
        ".MODEL DR D ( IS=17.6f RS=2.55 N=1.30 )\n.ENDS\n",
        ".MODEL DI_MMBT3904 NPN (IS=20.3f NF=1.00 BF=274 VAF=114\n"
        "+ IKF=90.0m ISE=6.32p NE=2.00 BR=4.00 NR=1.00 VAR=24.0 IKR=0.225\n"
        "+ RE=0.127 RB=0.507 RC=50.7m XTB=1.5 CJE=9.99p VJE=1.10 MJE=0.500\n"
        "+ CJC=3.79p VJC=0.300 MJC=0.300 TF=531p TR=80.0n EG=1.12 )\n",
        ".SUBCKT 2N7002 10 20 30 \n*     TERMINALS:  D  G  S\n"
        "M1 1 2 3 3 DMOS L=1U W=1U\nRD 10 1 1.159\nRS 30 3 40.0M\nRG 20 2 5\n"
        "CGS 2 3 23.5P\nEGD 12 0 2 1 1\nVFB 14 0 0\nFFB 2 1 VFB 1\n"
        "CGD 13 14 40P\nR1 13 0 1\nD1 12 13 DLIM\nDDG 15 14 DCGD\nR2 12 15 1\n"
        "D2 15 0 DLIM\nDSD 3 10 DSUB\nLS 30 3 7.5N\n"
        ".MODEL DMOS NMOS (LEVEL=3 VTO=2.1 KP=0.5 THETA=0.1 VMAX=1.5E5\n"
        "+ ETA=.005 TOX=100N RS=1M)\n.MODEL DCGD D (CJO=40P VJ=.6 M=.5)\n"
        ".MODEL DSUB D (IS=1N N=1.2 RS=.1 BV=60 CJO=30P VJ=.8 M=.4 TT=30N)\n"
        ".MODEL DLIM D (IS=100U)\n.ENDS\n",
        ".subckt opa 1 2 3 4 5 ; + - v+ v- out\n.param gbw = 1Meg, sr={0.5/1u} $ typical\n"
        "gin 0 6 1 2 {2*3.14159*gbw*1n} // stage\nrin 1 2 10MEG\nc6 6 0 1n ic=0\n"
        "bout 7 0 v=min(max(v(6), v(4)+0.1), v(3)-0.1)\nrout 7 5 75ohm\n.ends opa\n",
        ".model IRF540N VDMOS(Rg=3 Vto=4 Rd=20m Rs=5m Rb=5m Kp=40 lambda=0.01\n"
        "+ Cgdmax=1n Cgdmin=50p Cgs=1.5n Cjo=0.8n Is=10p mfg=International_Rectifier\n"
        "+ Vds=100 Ron=44m Qg=71n)\n",
        (".SUBCKT LED A K PARAMS: VF=2 IF={20m}\nD1 A K DL\n"
        ".MODEL DL D(IS={IF*EXP(-VF/0.05)} N=1.9 RS=2 EG=2.2)\n.ENDS LED\n")};
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        check(add(texts[i]), texts[i], error.message);
    }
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
    test_name_forms();
    test_name_clashes();
    test_calls();
    test_numbers();
    test_expressions();
    test_elements();
    test_models();
    test_initial_conditions();
    test_unused_parts();
    test_flat_ends();
    test_messages();
    test_call_tree();
    test_aliases();
    test_makers();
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
