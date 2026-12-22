/* Installed library reader, symbol match, footprint match, search and
 * selection tests. The working directory is the repository root. */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "../src/kicad_library.h"
#include "../src/part_match.h"
#include "../src/part_record.h"
#include "../src/part_resolve.h"
#include "../src/status.h"
#include "../src/text.h"

enum { TEXT_CAP = 262144 };

static char g_text[TEXT_CAP];
static CpJsonTree g_tree;
static CpPartRecord g_record;
static CpPartIssues g_issues;
static CpPartLoadError g_error;
static CpKlibTable g_table;
static CpKlibReader g_reader;
static CpKlibSymbol g_symbol;
static CpKlibFootprint g_footprint;
static CpSymbolMatch g_match;
static CpFootprintMatch g_land;
static CpPartSearch g_search;
static CpPartNotes g_notes;
static CpPartFootprint g_result;
static CpPartWork g_work;
static CpPartCheck g_check;
static CpPartBinding g_reviewed;
static CpPartBinding g_first;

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

static bool read_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t len = fread(g_text, 1U, TEXT_CAP - 1U, file);
    bool ok = (bool)(ferror(file) == 0);
    g_text[len] = '\0';
    return (bool)(fclose(file) == 0 && ok && len > 0U);
}

static bool load_record(const char *name)
{
    char path[128];
    int written = snprintf(path, sizeof path,
        "fixtures/part-evidence/records/%s.json", name);
    return (bool)(written > 0 && read_file(path)
        && cp_part_record_load(g_text, strlen(g_text), &g_tree, &g_record,
                               &g_issues, &g_error) == CP_PART_LOAD_OK
        && g_issues.count == 0U);
}

/* Table */

#define ROW(name, type, uri, tail) \
    "(lib (name \"" name "\") (type \"" type "\") (uri \"" uri \
    "\") (options \"\") (descr \"\")" tail ")"

static CpKlibStatus table(const char *text, bool symbols)
{
    return cp_klib_table_parse(text, strlen(text), symbols, &g_table);
}

static void test_table(TestState *state)
{
    check_cond(state, table("(sym_lib_table (version 7)"
        ROW("A", "KiCad", "${KICAD10_SYMBOL_DIR}/A.kicad_sym", "")
        ROW("B", "Legacy", "${KICAD10_SYMBOL_DIR}/B.kicad_sym", "")
        ROW("C", "KiCad", "/opt/C.kicad_sym", "")
        ROW("D", "KiCad", "${KICAD10_SYMBOL_DIR}/../D.kicad_sym", "")
        ROW("E", "KiCad", "${KICAD10_SYMBOL_DIR}/E.kicad_sym", "(disabled)")
        ROW("F", "KiCad", "${KICAD10_SYMBOL_DIR}/F.lib", "")
        ROW("G", "KiCad", "${KICAD10_SYMBOL_DIR}/.kicad_sym", "") ")", true)
        == CP_KLIB_OK && g_table.count == 7U, "table rows");
    for (size_t i = 0U; i < g_table.count; ++i) {
        check_cond(state, g_table.rows[i].supported == (i == 0U),
                   g_table.rows[i].name);
    }
    check_cond(state, strcmp(g_table.rows[0].file, "A.kicad_sym") == 0
               && cp_klib_table_find(&g_table, "B") == 1U
               && cp_klib_table_find(&g_table, "Z") == CP_KLIB_MAX_ROWS,
               "table names");
    check_cond(state, table("(fp_lib_table (version 7)"
        ROW("A", "KiCad", "${KICAD10_FOOTPRINT_DIR}/A.pretty", "") ")", false)
        == CP_KLIB_OK && g_table.rows[0].supported, "footprint table");
    static const char *const bad[] = {
        "", "(sym_lib_table (version 7)",         "(sym_lib_table (version 7)) x",
        "(sym_lib_table (version 7) (lib (type \"KiCad\")))",
        "(sym_lib_table (version 7)"
            ROW("A", "KiCad", "${KICAD10_SYMBOL_DIR}/A.kicad_sym", "")
            ROW("A", "KiCad", "${KICAD10_SYMBOL_DIR}/B.kicad_sym", "") ")"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, table(bad[i], true) == CP_KLIB_MALFORMED
                   && g_table.count == 0U, bad[i]);
    }
    check_cond(state, table("(sym_lib_table (version 8))", true)
               == CP_KLIB_FORMAT, "table version");
    check_cond(state, table("(sym_lib_table (hidden) (version 7))", true)
               == CP_KLIB_FORMAT, "unknown table entry");
    check_cond(state, table("(fp_lib_table (version 7))", true)
               != CP_KLIB_OK, "a table of the other kind");
}

/* Symbols */

#define LIB(body) "(kicad_symbol_lib (version 20251024) " body ")"
#define PIN(type, number, name) \
    "(pin " type " line (at 0 0 0) (length 2.54) (name \"" name \
    "\" (effects)) (number \"" number "\" (effects)))"

static CpKlibStatus first_symbol(const char *text)
{
    CpKlibStatus status = cp_klib_reader_init(&g_reader, text, strlen(text));
    return status == CP_KLIB_OK ? cp_klib_reader_next(&g_reader, &g_symbol)
                                : status;
}

/* Read each symbol. Return the status that stops the reader. */
static CpKlibStatus last_symbol(const char *text)
{
    CpKlibStatus status = first_symbol(text);
    for (size_t i = 0U; i < 8U && status == CP_KLIB_OK; ++i) {
        status = cp_klib_reader_next(&g_reader, &g_symbol);
    }
    return status;
}

static void test_symbols(TestState *state)
{
    check_cond(state, first_symbol(LIB("(symbol \"S\" (power global)"
        "(property \"Footprint\" \"L:F\" (at 0 0 0))"
        "(property private \"KLC\" \"text\" (at 0 0 0))"
        "(property \"ki_fp_filters\" \"A* B*\" (at 0 0 0))"
        "(symbol \"S_1_1\"" PIN("input", "1", "~") PIN("passive", "[2,4-6]", "G")
        ")(symbol \"S_0_1\"" PIN("power_in", "A1", "V") ")"
        "(symbol \"S_1_2\"" PIN("input", "99", "X") "))")) == CP_KLIB_OK,
        "symbol with a private property");
    check_cond(state, g_symbol.pin_count == 7U && g_symbol.power
               && g_symbol.style_count == 2U && g_symbol.pins[0].style == 1U
               && g_symbol.pins[6].style == 2U
               && g_symbol.unit_count == 1U
               && strcmp(g_symbol.footprint, "L:F") == 0
               && strcmp(g_symbol.filters, "A* B*") == 0
               && g_symbol.pins[0].name[0] == '\0'
               && strcmp(g_symbol.pins[1].number, "2") == 0
               && strcmp(g_symbol.pins[4].number, "6") == 0
               && g_symbol.pins[5].unit == 0U, "symbol content");
    check_cond(state, cp_klib_reader_next(&g_reader, &g_symbol) == CP_KLIB_END,
               "end of library");
    static const char *const bad[] = {
        "", "(kicad_symbol_lib", LIB("(symbol)"), LIB("(symbol \"S\"") ,
        LIB("(symbol \"S\" (symbol \"S\"))"),
        LIB("(symbol \"S\" (symbol \"S_1_1\"" PIN("inputs", "1", "A") "))"),
        LIB("(symbol \"S\" (symbol \"S_1_1\"" PIN("input", "[1,", "A") "))"),
        LIB("(symbol \"S\" (symbol \"S_1_1\"" PIN("input", "[]", "A") "))"),
        LIB("(symbol \"S\" (symbol \"S_1_1\"" PIN("input", "[5-2]", "A") "))"),
        LIB("(symbol \"S\" (symbol \"S_1_1\"" PIN("input", "[A1-B2]", "A")
            "))")};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, last_symbol(bad[i]) == CP_KLIB_MALFORMED, bad[i]);
    }
    check_cond(state, first_symbol(
        "(kicad_symbol_lib (version 20231120) (symbol \"S\"))")
        == CP_KLIB_FORMAT, "symbol format");
    check_cond(state, first_symbol(LIB("(symbol \"S\" (symbol \"S_1_1\""
        PIN("input", "[1-999]", "A") "))")) != CP_KLIB_OK, "stack limit");
    check_cond(state, first_symbol(LIB("(symbol \"S\" (symbol \"S_1_1\""
        PIN("input", "12345678901234567", "A") "))")) == CP_KLIB_LIMIT,
        "number limit");
}

static bool find_symbol(const char *library, const char *name)
{
    char path[160];
    int written = snprintf(path, sizeof path,
        "fixtures/part-evidence/share/kicad/symbols/%s.kicad_sym", library);
    if (written <= 0 || !read_file(path)) {
        return false;
    }
    CpKlibStatus status = cp_klib_reader_init(&g_reader, g_text,
                                              strlen(g_text));
    while (status == CP_KLIB_OK) {
        status = cp_klib_reader_next(&g_reader, &g_symbol);
        if (status == CP_KLIB_OK && strcmp(g_symbol.name, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool found(const CpFindings *findings, const char *code,
                  const char *number)
{
    for (size_t i = 0U; i < findings->stored; ++i) {
        if (strcmp(findings->items[i].code, code) == 0
            && strcmp(findings->items[i].number, number) == 0) {
            return true;
        }
    }
    return false;
}

static void match(bool detail)
{
    cp_part_match_symbol(&g_record, &g_symbol, detail, &g_match);
}

static CpKlibPin *pin_of(const char *number)
{
    for (size_t i = 0U; i < g_symbol.pin_count; ++i) {
        if (strcmp(g_symbol.pins[i].number, number) == 0) {
            return &g_symbol.pins[i];
        }
    }
    return NULL;
}

static void test_match_symbols(TestState *state)
{
    check_cond(state, load_record("dual-amplifier")
               && find_symbol("Copperline_Analog", "CPA200"), "amplifier");
    match(true);
    check_cond(state, g_match.status == CP_MATCH_COMPATIBLE
               && g_match.sym_unit[3] == 3U, "amplifier is compatible");
    CpKlibSymbol *s = &g_symbol;
    (void)strcpy(pin_of("8")->name, "V-");
    (void)strcpy(pin_of("4")->name, "V+");
    match(true);
    check_cond(state, g_match.status == CP_MATCH_INCOMPATIBLE
               && found(&g_match.findings, "swapped_pin", "8")
               && found(&g_match.findings, "swapped_pin", "4"),
               "swapped supply pins");
    match(false);
    check_cond(state, g_match.status == CP_MATCH_INCOMPATIBLE,
               "the fast match agrees");
    check_cond(state, find_symbol("Copperline_Analog", "CPA200"), "reload");
    (void)strcpy(pin_of("8")->name, "VDD");
    match(true);
    check_cond(state, g_match.status == CP_MATCH_UNCONFIRMED
               && found(&g_match.findings, "function_unconfirmed", "8"),
               "an unknown name is not a mismatch and not a match");
    pin_of("8")->name[0] = '\0';
    match(true);
    check_cond(state, g_match.status == CP_MATCH_UNCONFIRMED
               && found(&g_match.findings, "function_not_stated", "8"),
               "an omitted name stays open");
    check_cond(state, find_symbol("Copperline_Analog", "CPA200"), "reload");
    pin_of("2")->unit = 2U;
    match(true);
    check_cond(state, found(&g_match.findings, "unit_mismatch", "2"),
               "unit mismatch");
    check_cond(state, find_symbol("Copperline_Analog", "CPA200"), "reload");
    pin_of("1")->type = CP_PIN_INPUT;
    match(true);
    check_cond(state, found(&g_match.findings, "electrical_type_mismatch",
                            "1"), "electrical type");
    check_cond(state, find_symbol("Copperline_Analog", "CPA200"), "reload");
    s->pin_count--;
    match(true);
    check_cond(state, found(&g_match.findings, "missing_pin", "4"),
               "missing pin");
    match(false);
    check_cond(state, g_match.status == CP_MATCH_INCOMPATIBLE,
               "the fast match sees a missing pin");
    check_cond(state, find_symbol("Copperline_Analog", "CPA200"), "reload");
    s->pins[s->pin_count] = s->pins[0];
    (void)strcpy(s->pins[s->pin_count].number, "9");
    s->pin_count++;
    match(true);
    check_cond(state, found(&g_match.findings, "extra_pin", "9"), "extra pin");
    check_cond(state, find_symbol("Copperline_Analog", "CPA200"), "reload");
    s->pins[s->pin_count] = s->pins[0];
    s->pins[s->pin_count].type = CP_PIN_INPUT;
    s->pin_count++;
    match(true);
    check_cond(state, found(&g_match.findings, "conflicting_symbol_pin", "1"),
               "a repeated number with another type");
    check_cond(state, find_symbol("Copperline_Analog", "CPA200"), "reload");
    s->power = true;
    match(true);
    check_cond(state, found(&g_match.findings, "power_symbol", ""),
               "power symbol");
    check_cond(state, find_symbol("Copperline_Analog", "CPA201C"),
               "alternate package symbol");
    match(true);
    check_cond(state, g_match.status == CP_MATCH_INCOMPATIBLE
               && strcmp(g_match.alternate, "CSP8") == 0,
               "the pins of an alternate package are named");
}

/* Each body style must agree with the record. The pin in only one style must
 * not count for the other style. */
static void test_body_styles(TestState *state)
{
#define P1 PIN("passive", "1", "K")
#define P2 PIN("passive", "2", "A")
#define STYLES(common, first, second) LIB("(symbol \"S\" (symbol \"S_1_0\"" \
    common ") (symbol \"S_1_1\"" first ") (symbol \"S_1_2\"" second "))")
    typedef struct {
        const char *text;
        CpMatchStatus status;
        const char *code;
        unsigned style;
    } StyleCase;
    static const StyleCase cases[] = {
        {STYLES("", P1 P2, P1 P2), CP_MATCH_COMPATIBLE, "", 0U},
        {STYLES(P1 P2, "", ""), CP_MATCH_COMPATIBLE, "", 0U},
        {STYLES(P1, P2, P2), CP_MATCH_COMPATIBLE, "", 0U},
        {STYLES("", P1, P1 P2), CP_MATCH_UNCONFIRMED, "missing_pin", 1U},
        {STYLES("", P1 P2, P1), CP_MATCH_UNCONFIRMED, "missing_pin", 2U},
        {STYLES("", P1, P2), CP_MATCH_INCOMPATIBLE, "missing_pin", 1U},
        {STYLES("", P1, P1), CP_MATCH_INCOMPATIBLE, "missing_pin", 1U},
        {STYLES("", P1 P2, PIN("passive", "1", "A") PIN("passive", "2", "K")),
         CP_MATCH_UNCONFIRMED, "swapped_pin", 2U},
        {STYLES("", P1 P2, P1 PIN("input", "2", "A")), CP_MATCH_UNCONFIRMED,
         "electrical_type_mismatch", 2U},
        {STYLES("", P1 PIN("passive", "2", "X"), P1 PIN("passive", "2", "X")),
         CP_MATCH_UNCONFIRMED, "function_unconfirmed", 1U}};
    check_cond(state, load_record("diode"), "diode record");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const StyleCase *c = &cases[i];
        check_cond(state, first_symbol(c->text) == CP_KLIB_OK, c->text);
        match(true);
        check_cond(state, g_match.status == c->status, c->text);
        check_cond(state, c->code[0] == '\0'
                   ? g_match.findings.count == 0U
                   : strcmp(g_match.findings.items[0].code, c->code) == 0
                     && g_match.findings.items[0].style == c->style, c->text);
        match(false);
        check_cond(state, g_match.status == c->status, c->text);
    }
    check_cond(state, g_match.findings.count == 1U,
               "the same difference in two styles is reported one time");
    check_cond(state, first_symbol(LIB("(symbol \"S\" (symbol \"S_1_17\"))"))
               == CP_KLIB_LIMIT, "style limit");
    check_cond(state, first_symbol(LIB("(symbol \"S\" (symbol \"S_1_1\""
        "(pin input line (hide yes) (name \"A\") (number \"1\"))"
        "(pin input line (hide no) (name \"B\") (number \"2\"))))"))
        == CP_KLIB_OK && g_symbol.pins[0].hidden && !g_symbol.pins[1].hidden,
        "hidden pins");
}

static void rename_pin(const char *number, const char *name)
{
    (void)strcpy(pin_of(number)->name, name);
}

/* Both forms of the comparison must agree. */
static bool status_is(CpMatchStatus status)
{
    match(false);
    bool fast = (bool)(g_match.status == status);
    match(true);
    return (bool)(fast && g_match.status == status);
}

static bool unnamed_pad(void)
{
    bool ok = (bool)(load_record("regulator")
                     && find_symbol("Copperline_Power", "CPR330"));
    g_record.pins[8].alias_count = 0U;
    return ok;
}

/* A repeated name is not a swap. Only names that lead back to the first pin
 * prove that functions changed places. */
static void test_repeated_names(TestState *state)
{
    const CpFindings *f = &g_match.findings;
    check_cond(state, unnamed_pad() && status_is(CP_MATCH_UNCONFIRMED)
               && f->count == 1U && found(f, "function_unconfirmed", "9"),
               "an exposed pad with the name of the ground pin");
    rename_pin("2", "GND");
    rename_pin("4", "IN");
    check_cond(state, status_is(CP_MATCH_INCOMPATIBLE)
               && found(f, "swapped_pin", "2") && found(f, "swapped_pin", "4")
               && found(f, "function_unconfirmed", "9"),
               "an exchange with a repeated ground name");
    check_cond(state, load_record("regulator")
               && status_is(CP_MATCH_INCOMPATIBLE) && f->count == 2U,
               "the same exchange with the stated name");
    rename_pin("9", "TAB");
    check_cond(state, status_is(CP_MATCH_INCOMPATIBLE) && f->count == 3U
               && found(f, "function_unconfirmed", "9"),
               "an unknown name beside an exchange is not a part of it");
    check_cond(state, unnamed_pad(), "regulator");
    rename_pin("4", "FB");
    rename_pin("9", "FB");
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED)
               && found(f, "function_unconfirmed", "4"),
               "a repeated name at a pin with another function");
    check_cond(state, unnamed_pad(), "regulator");
    rename_pin("1", "IN");
    rename_pin("2", "VBUS");
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && f->count == 3U,
               "a chain that ends at an unknown name");
    rename_pin("2", "FB");
    rename_pin("5", "EN");
    check_cond(state, status_is(CP_MATCH_INCOMPATIBLE)
               && found(f, "swapped_pin", "1") && found(f, "swapped_pin", "2")
               && found(f, "swapped_pin", "5"), "a cycle of three pins");
    check_cond(state, unnamed_pad(), "regulator");
    (void)strcpy(g_record.pins[3].function, "AGND");
    (void)strcpy(g_record.pins[8].function, "GND");
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED)
               && found(f, "function_unconfirmed", "4"),
               "AGND and GND against a repeated GND");
    rename_pin("9", "PGND");
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && f->count == 2U,
               "AGND and GND against GND and PGND");
    check_cond(state, load_record("dual-amplifier")
               && find_symbol("Copperline_Analog", "CPA200"), "amplifier");
    g_record.pins[4].alias_count = 0U;
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && f->count == 1U
               && found(f, "function_unconfirmed", "5"),
               "a name that the record states for one unit only");
    g_record.pins[4].alias_count = 1U;
    rename_pin("5", "IN1+");
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && f->count == 1U,
               "the other pin has one of its own names");
    g_record.pins[4].alias_count = 0U;
    rename_pin("5", "+");
    rename_pin("3", "-");
    rename_pin("6", "+");
    check_cond(state, status_is(CP_MATCH_INCOMPATIBLE)
               && found(f, "swapped_pin", "3") && found(f, "swapped_pin", "6"),
               "an exchange across units");
    check_cond(state, load_record("resistor") && find_symbol("Device", "D"),
               "resistor");
    rename_pin("1", "2");
    rename_pin("2", "1");
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED),
               "two passive terminals without polarity can change places");
}

/* Follow the names from one pin. The oracle does not use the engine method. */
static bool returns(const unsigned *names, unsigned start, unsigned hidden)
{
    unsigned at = start;
    for (unsigned step = 0U; step < 4U; ++step) {
        if (at == hidden || names[at] == at) {
            return false;
        }
        at = names[at];
        if (at == start) {
            return true;
        }
    }
    return false;
}

static void one_permutation(TestState *state, const unsigned *names,
                            unsigned hidden)
{
    static const char *const words[] = {"P", "Q", "R", "S"};
    bool any = false;
    bool same = true;
    for (unsigned i = 0U; i < 4U; ++i) {
        (void)strcpy(g_symbol.pins[i].name,
                     i == hidden ? "OTHER" : words[names[i]]);
        any = (bool)(any || returns(names, i, hidden));
        same = (bool)(same && i != hidden && names[i] == i);
    }
    CpMatchStatus open = same ? CP_MATCH_COMPATIBLE : CP_MATCH_UNCONFIRMED;
    check_cond(state, status_is(any ? CP_MATCH_INCOMPATIBLE : open),
               "permutation status");
    for (unsigned i = 0U; i < 4U; ++i) {
        check_cond(state, found(&g_match.findings, "swapped_pin",
                                g_symbol.pins[i].number)
                   == returns(names, i, hidden), "permutation pin");
    }
}

/* Each order of four names, with no unknown name or one at each pin. */
static void test_permutations(TestState *state)
{
    check_cond(state, load_record("dual-amplifier")
               && find_symbol("Copperline_Analog", "CPA200"), "amplifier");
    static const char *const words[] = {"P", "Q", "R", "S"};
    g_record.pin_count = 4U;
    g_record.pad_count = 4U;
    g_symbol.pin_count = 4U;
    for (size_t i = 0U; i < 4U; ++i) {
        (void)strcpy(g_record.pins[i].function, words[i]);
        g_record.pins[i].alias_count = 0U;
        g_symbol.pins[i].type = g_record.pins[i].type;
        g_symbol.pins[i].unit = g_record.pins[i].unit;
        (void)strcpy(g_symbol.pins[i].number, g_record.pads[i].number);
    }
    unsigned count = 0U;
    for (unsigned code = 0U; code < 256U; ++code) {
        const unsigned names[4] = {code & 3U, (code >> 2U) & 3U,
                                   (code >> 4U) & 3U, (code >> 6U) & 3U};
        unsigned used = (1U << names[0]) | (1U << names[1])
            | (1U << names[2]) | (1U << names[3]);
        if (used == 15U) {
            count++;
            for (unsigned hidden = 0U; hidden <= 4U; ++hidden) {
                one_permutation(state, names, hidden);
            }
        }
    }
    check_cond(state, count == 24U, "all orders of four names");
}

/* Pads that share a symbol name make branches. The oracle computes the
 * transitive closure of the names. A pad is in an exchange only if its name
 * leads back to it. */
static void test_shared_name_graphs(TestState *state)
{
    enum { PADS = 6, WORDS = 9 };
    static const char *const words[WORDS] = {"F0", "F1", "F2", "F3", "F4",
                                             "F5", "+", "-", "OTHER"};
    check_cond(state, load_record("dual-amplifier")
               && find_symbol("Copperline_Analog", "CPA200"), "amplifier");
    g_record.pin_count = PADS;
    g_record.pad_count = PADS;
    g_symbol.pin_count = PADS;
    for (size_t i = 0U; i < PADS; ++i) {
        (void)strcpy(g_record.pins[i].function, words[i]);
        (void)strcpy(g_record.pins[i].aliases[0], words[6U + i % 2U]);
        g_record.pins[i].alias_count = i < 4U ? 1U : 0U;
        g_symbol.pins[i].type = g_record.pins[i].type;
        g_symbol.pins[i].unit = g_record.pins[i].unit;
        (void)strcpy(g_symbol.pins[i].number, g_record.pads[i].number);
    }
    unsigned seed = 1U;
    unsigned between = 0U;
    for (unsigned round = 0U; round < 4000U; ++round) {
        bool path[PADS][PADS];
        bool own[PADS];
        for (size_t i = 0U; i < PADS; ++i) {
            seed = (seed * 1103515245U + 12345U) & 0x7FFFFFFFU;
            const char *name = words[(seed >> 16U) % WORDS];
            (void)strcpy(g_symbol.pins[i].name, name);
            own[i] = cp_part_pin_accepts(&g_record.pins[i], name);
        }
        for (size_t i = 0U; i < PADS; ++i) {
            for (size_t k = 0U; k < PADS; ++k) {
                path[i][k] = (bool)(!own[i] && !own[k]
                    && cp_part_pin_accepts(&g_record.pins[k],
                                           g_symbol.pins[i].name));
            }
        }
        for (size_t via = 0U; via < PADS; ++via) {
            for (size_t i = 0U; i < PADS; ++i) {
                for (size_t k = 0U; k < PADS; ++k) {
                    path[i][k] = (bool)(path[i][k]
                                        || (path[i][via] && path[via][k]));
                }
            }
        }
        match(true);
        bool same = true;
        bool any = false;
        for (size_t i = 0U; i < PADS; ++i) {
            bool in = false;
            bool out = false;
            for (size_t k = 0U; k < PADS; ++k) {
                in = (bool)(in || (path[k][k] && path[k][i]));
                out = (bool)(out || (path[k][k] && path[i][k]));
            }
            between += in && out && !path[i][i] ? 1U : 0U;
            any = (bool)(any || path[i][i]);
            same = (bool)(same && found(&g_match.findings, "swapped_pin",
                g_symbol.pins[i].number) == path[i][i]);
        }
        check_cond(state, same
                   && (g_match.status == CP_MATCH_INCOMPATIBLE) == any,
                   "an exchange has only the pads of a cycle");
    }
    check_cond(state, between > 0U, "a pad on a path between two cycles");
}

static bool amplifier(void)
{
    return (bool)(load_record("dual-amplifier")
                  && find_symbol("Copperline_Analog", "CPA200"));
}

/* A data sheet does not state KiCad types or units. */
static void test_types_and_units(TestState *state)
{
    const CpFindings *f = &g_match.findings;
    check_cond(state, amplifier(), "amplifier");
    pin_of("1")->type = CP_PIN_OPEN_COLLECTOR;
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && g_match.type_or_unit
               && f->count == 1U, "only a type differs");
    check_cond(state, amplifier(), "amplifier");
    g_record.pins[3].unit = 0U;
    g_record.pins[7].unit = 0U;
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && g_match.type_or_unit
               && found(f, "unit_mismatch", "8"), "only a supply unit differs");
    static const char *const numbers[] = {"1", "2", "3", "4", "5"};
    check_cond(state, amplifier(), "amplifier");
    pin_of("8")->type = CP_PIN_PASSIVE;
    for (size_t i = 0U; i < 5U; ++i) {
        rename_pin(numbers[i], "X");
        check_cond(state, status_is(CP_MATCH_UNCONFIRMED)
                   && g_match.type_or_unit, "few names and another type");
    }
    pin_of("8")->type = CP_PIN_POWER_IN;
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED)
               && !g_match.type_or_unit, "names alone do not rule out");
    pin_of("8")->type = CP_PIN_PASSIVE;
    rename_pin("6", "V+");
    rename_pin("8", "-");
    check_cond(state, status_is(CP_MATCH_INCOMPATIBLE)
               && !g_match.type_or_unit, "a proved difference has no mark");
    check_cond(state, amplifier(), "amplifier");
    g_symbol.pins[8] = *pin_of("8");
    g_symbol.pin_count = 9U;
    check_cond(state, status_is(CP_MATCH_COMPATIBLE), "the same pin again");
    (void)strcpy(g_symbol.pins[8].name, "VDD");
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED)
               && found(f, "conflicting_symbol_pin", "8"),
               "a repeated number with another name");
    g_symbol.pins[8] = *pin_of("8");
    g_symbol.pins[8].unit = 1U;
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && g_match.type_or_unit
               && found(f, "conflicting_symbol_pin", "8"),
               "a repeated number in another unit");
    check_cond(state, load_record("regulator")
               && find_symbol("Copperline_Power", "CPR330"), "regulator");
    g_symbol.pin_count--;
    (void)strcpy(pin_of("3")->number, g_symbol.pins[8].number);
    g_symbol.pins[2] = g_symbol.pins[8];
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && f->count == 1U
               && found(f, "missing_pin", "3"),
               "a symbol without a pin that has no connection");
}

/* A stated polarity and a symbol name with the opposite meaning. */
static void test_stated_polarity(TestState *state)
{
    const CpFindings *f = &g_match.findings;
    check_cond(state, load_record("diode") && find_symbol("Device", "D"),
               "diode");
    g_record.pins[0].polarity = CP_POLARITY_ANODE;
    g_record.pins[1].polarity = CP_POLARITY_CATHODE;
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && f->count == 2U
               && found(f, "polarity_mismatch", "1")
               && found(f, "polarity_mismatch", "2"), "K at the anode");
    check_cond(state, amplifier(), "amplifier");
    g_record.pins[2].polarity = CP_POLARITY_NEGATIVE;
    check_cond(state, status_is(CP_MATCH_UNCONFIRMED) && f->count == 1U
               && found(f, "polarity_mismatch", "3"), "+ at a negative pin");
    g_record.pins[2].polarity = CP_POLARITY_POSITIVE;
    check_cond(state, status_is(CP_MATCH_COMPATIBLE), "+ at a positive pin");
    g_record.pins[2].polarity = CP_POLARITY_ANODE;
    check_cond(state, status_is(CP_MATCH_COMPATIBLE), "+ at an anode");
}

static void test_match_polarity(TestState *state)
{
    check_cond(state, load_record("diode") && find_symbol("Device", "D"),
               "diode");
    match(true);
    check_cond(state, g_match.status == CP_MATCH_COMPATIBLE,
               "diode is compatible");
    check_cond(state, find_symbol("Device", "D_Reversed"), "reversed diode");
    match(true);
    check_cond(state, g_match.status == CP_MATCH_INCOMPATIBLE
               && found(&g_match.findings, "swapped_pin", "1"),
               "reversed diode");
    check_cond(state, find_symbol("Device", "R"), "resistor symbol");
    match(true);
    check_cond(state, g_match.status == CP_MATCH_UNCONFIRMED,
               "a symbol without names does not prove polarity");
    (void)strcpy(g_record.pins[0].aliases[0], "");
    (void)strcpy(g_record.pins[1].aliases[0], "");
    g_record.pins[0].alias_count = 1U;
    g_record.pins[1].alias_count = 1U;
    match(true);
    check_cond(state, g_match.status == CP_MATCH_UNCONFIRMED
               && found(&g_match.findings, "polarity_not_stated", "1"),
               "an accepted empty name does not prove polarity");
    check_cond(state, load_record("regulator")
               && find_symbol("Copperline_Power", "CPR330"), "regulator");
    match(true);
    check_cond(state, g_match.status == CP_MATCH_COMPATIBLE,
               "stacked supply pins, exposed pad and no-connect");
    pin_of("3")->type = CP_PIN_INPUT;
    match(true);
    check_cond(state, found(&g_match.findings, "electrical_type_mismatch",
                            "3"), "a connected no-connect pin");
}

static void test_fit_and_names(TestState *state)
{
    const char *id = "Lib:SOIC-8_3.9x4.9mm";
    check_cond(state, cp_part_package_fit(id, id, "") == CP_FIT_ACCEPTED
        && cp_part_package_fit(id, "", "") == CP_FIT_NOT_STATED
        && cp_part_package_fit(id, "", "DIP* soic*8*3.9?4.9*")
            == CP_FIT_ACCEPTED
        && cp_part_package_fit(id, "", "Lib:SOIC*") == CP_FIT_ACCEPTED
        && cp_part_package_fit(id, "", "Other:SOIC*") == CP_FIT_EXCLUDED
        && cp_part_package_fit(id, "Lib:DIP-8", "") == CP_FIT_EXCLUDED
        && cp_part_package_fit(id, "", "SOIC-8") == CP_FIT_EXCLUDED,
        "package fit");
    check_cond(state, cp_part_similar_name("LM358DR", "LM358")
        && cp_part_similar_name("CPB500D", "CPB5xx")
        && !cp_part_similar_name("LM358DR", "LM3")
        && !cp_part_similar_name("LM358DR", "LM2904")
        && !cp_part_similar_name("LM358", "LM358DR")
        && !cp_part_similar_name(NULL, "LM358"), "similar names");
    check_cond(state, strcmp(cp_match_status_name(CP_MATCH_UNCONFIRMED),
                             "unconfirmed") == 0
        && strcmp(cp_package_fit_name(CP_FIT_NOT_STATED), "not_stated") == 0
        && strcmp(cp_check_state_name(CP_CHECK_FAIL), "fail") == 0,
        "state names");
}

/* Footprints */

static bool load_footprint(const char *path)
{
    char full[200];
    int written = snprintf(full, sizeof full,
        "fixtures/part-evidence/share/kicad/footprints/%s.kicad_mod", path);
    return (bool)(written > 0 && read_file(full)
        && cp_klib_footprint_parse(g_text, strlen(g_text), &g_footprint)
            == CP_KLIB_OK);
}

static void test_footprints(TestState *state)
{
    check_cond(state, load_record("dual-amplifier")
               && load_footprint("Copperline_Packages.pretty/SOIC8"), "SOIC8");
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.findings.count == 0U
               && g_land.pads == CP_CHECK_PASS
               && g_land.pitch_state == CP_CHECK_PASS
               && g_land.body == CP_CHECK_PASS
               && g_land.pad_order == CP_CHECK_PASS
               && g_land.exposed_pad == CP_CHECK_PASS
               && g_land.pitch == 1270000, "SOIC8 agrees");
    check_cond(state, load_footprint("Copperline_Packages.pretty/SOIC8_Swapped"),
               "swapped footprint");
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.pad_order == CP_CHECK_FAIL
               && g_land.pads == CP_CHECK_PASS
               && g_land.findings.count == 1U, "swapped pads");
    check_cond(state,
        load_footprint("Copperline_Packages.pretty/SOIC8_Seven_Pads"),
        "seven pads");
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.pads == CP_CHECK_FAIL
               && found(&g_land.findings, "missing_pad", "8")
               && g_land.pad_order == CP_CHECK_NOT_CHECKED, "missing pad");
    check_cond(state, load_footprint("Copperline_Packages.pretty/MSOP8"),
               "MSOP8");
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, found(&g_land.findings, "pitch_mismatch", "")
               && found(&g_land.findings, "body_mismatch", ""),
               "wrong pitch and body");
    check_cond(state, load_footprint("Copperline_Packages.pretty/QFN8_EP"),
               "QFN8 for a part without an exposed pad");
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, found(&g_land.findings, "unmapped_pad", "9")
               && g_land.exposed_pad == CP_CHECK_FAIL, "unexpected pad");
    check_cond(state, load_record("regulator")
               && load_footprint("Copperline_Packages.pretty/QFN8_EP"),
               "QFN8");
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.findings.count == 0U, "QFN8 agrees");
    g_footprint.pads[8].width = 100000;
    g_footprint.pads[8].height = 100000;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_FAIL,
               "an exposed pad that is not the larger pad");
    check_cond(state, load_record("diode")
               && load_footprint("Copperline_Packages.pretty/D_0603"), "D_0603");
    g_footprint.pads[0].x = 825000;
    g_footprint.pads[1].x = -825000;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.pad_order == CP_CHECK_FAIL,
               "reversed two-terminal pads");
}

static void add_open_pad(int64_t x, int64_t y, int64_t size)
{
    CpKlibPad *pad = &g_footprint.unnumbered[g_footprint.unnumbered_count];
    cp_zero_bytes(pad, sizeof *pad);
    pad->x = x;
    pad->y = y;
    pad->width = size;
    pad->height = size;
    g_footprint.unnumbered_count++;
}

/* A numbered pad between the terminals can be an exposed pad that the record
 * does not state. */
static void test_inner_pad(TestState *state)
{
    check_cond(state, load_record("dual-amplifier")
               && load_footprint("Copperline_Packages.pretty/SOIC8"), "SOIC8");
    CpKlibPad *pad = &g_footprint.pads[g_footprint.pad_count];
    *pad = g_footprint.pads[3];
    g_footprint.pad_count++;
    pad->x = 0;
    pad->y = 0;
    pad->width = 2400000;
    pad->height = 3300000;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_NOT_CHECKED
               && g_land.pads == CP_CHECK_PASS
               && !found(&g_land.findings, "exposed_pad_mismatch", "4"),
               "a large pad with the number of a terminal");
    pad->width = 300000;
    pad->height = 300000;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_PASS, "a small pad");
    pad->x = 6000000;
    pad->width = 2400000;
    pad->height = 3300000;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_PASS,
               "a large terminal at the edge, for example a tab");
    check_cond(state, load_record("regulator")
               && load_footprint("Copperline_Packages.pretty/QFN8_EP"), "QFN8");
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_PASS,
               "a stated exposed pad");
    g_record.pins[8].exposed_pad = false;
    g_footprint.pads[8].heatsink = false;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_NOT_CHECKED,
               "a large pad that the record does not state as exposed");
}

/* A copper pad without a number fails as an exposed pad or is counted. The
 * exposed pad check does not pass in either case. */
static void test_unnumbered_pads(TestState *state)
{
    check_cond(state, load_record("dual-amplifier")
               && load_footprint("Copperline_Packages.pretty/SOIC8")
               && g_footprint.unnumbered_count == 0U, "SOIC8");
    add_open_pad(0, 0, 2500000);
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_FAIL
               && found(&g_land.findings, "unnumbered_pad", ""),
               "a larger pad between the terminals");
    g_footprint.unnumbered[0].through = true;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_NOT_CHECKED
               && g_land.findings.count == 0U && g_land.unnumbered == 1U,
               "a plated hole is counted");
    g_footprint.unnumbered[0].through = false;
    g_footprint.unnumbered[0].width = 300000;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_NOT_CHECKED
               && g_land.findings.count == 0U, "a small pad is counted");
    g_footprint.unnumbered[0].heatsink = true;
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_FAIL
               && found(&g_land.findings, "unnumbered_pad", ""),
               "a small pad with the heat sink mark");
    g_footprint.unnumbered_count = 0U;
    add_open_pad(6000000, 0, 2500000);
    cp_part_match_footprint(&g_record, &g_footprint, &g_land);
    check_cond(state, g_land.exposed_pad == CP_CHECK_NOT_CHECKED
               && g_land.findings.count == 0U,
               "a mounting pad outside the terminals is counted");
}

#define FP(body) "(footprint \"F\" (version 20260206) (layer \"F.Cu\")" body ")"
#define FP_PAD(number, layers) \
    "(pad \"" number "\" smd rect (at 1.5 -2 90) (size 1 2) (layers " layers "))"

static void test_footprint_parser(TestState *state)
{
    const char *text = FP(
        "(fp_line (start -1 -2) (end 1 2) (layer \"F.Fab\"))"
        "(fp_circle (center 0 0) (end 3 0) (layer \"F.Fab\"))"
        "(fp_poly (pts (xy -4 0) (xy 0 5)) (layer \"F.Fab\"))"
        "(fp_line (start -9 -9) (end 9 9) (layer \"F.CrtYd\"))"
        FP_PAD("1", "\"F.Cu\" \"F.Mask\"") FP_PAD("2", "\"*.Cu\"")
        FP_PAD("3", "\"F.Paste\"") FP_PAD("", "\"F.Cu\"")
        FP_PAD("", "\"F.Paste\"") FP_PAD("", "\"F.Mask\" \"F.Paste\"")
        "(pad \"\" np_thru_hole circle (at 0 0) (size 1 1) (drill 1)"
        " (layers \"*.Cu\" \"*.Mask\"))"
        "(pad \"\" thru_hole circle (at 0 0) (size 1 1) (drill 1)"
        " (layers \"*.Cu\" \"*.Mask\"))"
        "(model \"x.step\" (offset (xyz 0 0 0)))");
    check_cond(state, cp_klib_footprint_parse(text, strlen(text), &g_footprint)
               == CP_KLIB_OK, "footprint");
    check_cond(state, g_footprint.unnumbered_count == 2U
               && !g_footprint.unnumbered[0].through
               && g_footprint.unnumbered[1].through,
               "only copper pads without a number are kept apart");
    check_cond(state, g_footprint.pad_count == 2U
               && g_footprint.pads[0].x == 1500000
               && g_footprint.pads[0].y == -2000000
               && g_footprint.has_outline && g_footprint.left == -4000000
               && g_footprint.right == 3000000
               && g_footprint.bottom == 5000000, "footprint content");
    static const char *const bad[] = {
        "", "(footprint \"F\" (version 20260206)", "(module \"F\")",
        FP("(pad)"), FP("(pad \"1\" smd rect (at x 0) (size 1 1))"),
        FP("(fp_line (start 0) (end 1 1) (layer \"F.Fab\"))"),
        FP("") " (x)"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        CpKlibStatus status = cp_klib_footprint_parse(bad[i], strlen(bad[i]),
                                                      &g_footprint);
        check_cond(state, status != CP_KLIB_OK, bad[i]);
    }
    const char *old = "(footprint \"F\" (version 20240108))";
    check_cond(state, cp_klib_footprint_parse(old, strlen(old), &g_footprint)
               == CP_KLIB_FORMAT, "footprint format");
}

/* Search and selection */

static const char *const share = "fixtures/part-evidence/share/kicad";

static void search(const char *reviewed)
{
    cp_zero_bytes(&g_search, sizeof g_search);
    cp_zero_bytes(&g_notes, sizeof g_notes);
    cp_part_search_run(&g_record, share, reviewed, &g_work, &g_search);
}

static bool noted(const char *code)
{
    for (size_t i = 0U; i < g_notes.stored; ++i) {
        if (strcmp(g_notes.items[i].code, code) == 0) {
            return true;
        }
    }
    return false;
}

static void test_search(TestState *state)
{
    check_cond(state, load_record("dual-amplifier"), "amplifier record");
    search("Copperline_Analog:CPA200");
    check_cond(state, g_search.status == CP_SEARCH_COMPLETE
               && g_search.libraries == 4U && g_search.libraries_read == 4U
               && g_search.aliases == 2U && g_search.reviewed_found
               && g_search.reviewed_library_found, "complete search");
    int index = cp_part_select(&g_record, &g_search, &g_notes);
    check_cond(state, index >= 0 && g_notes.count == 0U
               && strcmp(g_search.candidates[index].library_id,
                         "Copperline_Analog:CPA201") == 0
               && strcmp(g_search.candidates[index].base, "CPA200") == 0
               && strcmp(g_search.candidates[index].definition_hash,
                         g_search.reviewed.definition_hash) != 0,
               "the alias uses the base pins and has its own hash");
    /* The same name in two libraries. */
    CpPartCandidate *copy = &g_search.candidates[g_search.candidate_count];
    *copy = g_search.candidates[index];
    (void)strcpy(copy->library_id, "Other:CPA201");
    g_search.candidate_count++;
    check_cond(state, cp_part_select(&g_record, &g_search, &g_notes) == -1
               && noted("ambiguous_symbol"), "ambiguous symbol");
    (void)strcpy(g_record.generic[0], "Other:CPA201");
    g_record.generic_count = 1U;
    cp_zero_bytes(&g_notes, sizeof g_notes);
    check_cond(state, cp_part_select(&g_record, &g_search, &g_notes)
               == index + 1 && g_notes.count == 0U,
               "the full identifier selects one library");
    g_search.candidate_count = 1U;
    g_search.candidates[0].fit = CP_FIT_EXCLUDED;
    check_cond(state, cp_part_select(&g_record, &g_search, &g_notes) == -1
               && noted("package_filter_conflict")
               && noted("unlisted_compatible_symbol"), "excluded package");
    g_search.candidates[0].match.status = CP_MATCH_UNCONFIRMED;
    check_cond(state, cp_part_select(&g_record, &g_search, &g_notes) == -1
               && noted("unconfirmed_functions"), "unconfirmed functions");
    cp_zero_bytes(&g_search, sizeof g_search);
    cp_zero_bytes(&g_notes, sizeof g_notes);
    cp_part_search_run(&g_record, "fixtures/missing", "", &g_work, &g_search);
    check_cond(state, g_search.status == CP_SEARCH_INCOMPLETE
               && g_search.problems.count == 1U
               && strcmp(g_search.problems.items[0].code, "library_missing")
                   == 0, "a missing table is not a complete search");
}

/* Remove each statement of the record that names a symbol or a pin name. */
static void forget_names(void)
{
    (void)strcpy(g_record.orderable_id, "ZQ77-1");
    g_record.symbol_name_count = 0U;
    g_record.generic_count = 0U;
    for (size_t i = 0U; i < g_record.pin_count; ++i) {
        g_record.pins[i].alias_count = 0U;
    }
}

/* Only a symbol with a proved difference can be left out of the result. */
static void test_open_symbols(TestState *state)
{
    check_cond(state, load_record("dual-amplifier"), "amplifier record");
    forget_names();
    search("");
    check_cond(state, g_search.candidate_count == 0U
               && g_search.unlisted.count == 0U
               && g_search.unconfirmed.count == 2U
               && strcmp(g_search.unconfirmed.ids[0],
                         "Copperline_Analog:CPA200") == 0,
               "symbols with other pin names stay open");
    check_cond(state, cp_part_select(&g_record, &g_search, &g_notes) == -1
               && noted("unconfirmed_functions")
               && g_search.type_or_unit.count == 1U && g_notes.count == 3U,
               "an unconfirmed symbol blocks a miss");
    check_cond(state, load_record("dual-amplifier"), "amplifier record");
    (void)strcpy(g_record.orderable_id, "ZQ77-1");
    (void)strcpy(g_record.footprint, "Copperline_Packages:MSOP8");
    g_record.symbol_name_count = 0U;
    search("");
    check_cond(state, g_search.excluded.count == 2U
               && g_search.unlisted.count == 0U
               && cp_part_select(&g_record, &g_search, &g_notes) == -1
               && noted("package_filter_conflict"),
               "a symbol with another package filter blocks a miss");
    /* Reports stay bounded. */
    g_search.unlisted.count = 500U;
    g_search.excluded.count = 500U;
    g_search.unconfirmed.count = 500U;
    cp_zero_bytes(&g_notes, sizeof g_notes);
    check_cond(state, cp_part_select(&g_record, &g_search, &g_notes) == -1
               && g_notes.count == 12U, "bounded notes");
    g_search.candidate_count = 0U;
    g_search.unlisted.count = 0U;
    g_search.excluded.count = 0U;
    g_search.unconfirmed.count = 0U;
    cp_zero_bytes(&g_notes, sizeof g_notes);
    check_cond(state, cp_part_select(&g_record, &g_search, &g_notes) == -1
               && g_notes.count == 0U, "no open symbol gives a miss");
}

/* The data sheet names of a usual dual amplifier. No stock symbol has them. */
static void sheet_names(unsigned supply)
{
    static const char *const names[] = {"VOUTA", "VINA-", "VINA+", "VSS",
                                        "VINB+", "VINB-", "VOUTB", "VDD"};
    forget_names();
    for (size_t i = 0U; i < g_record.pin_count; ++i) {
        (void)strcpy(g_record.pins[i].function, names[i]);
    }
    g_record.pins[3].unit = supply;
    g_record.pins[7].unit = supply;
}

/* A type or a unit is not a proof, whatever the names are. Each symbol blocks
 * a miss, also when its footprint filter excludes the footprint. */
static void test_type_lists(TestState *state)
{
    static const unsigned units[] = {0U, 1U, 3U, 3U, 1U};
    for (size_t i = 0U; i < 10U; ++i) {
        size_t row = i % 5U;
        check_cond(state, load_record("dual-amplifier"), "amplifier record");
        sheet_names(units[row]);
        if (row >= 3U) {
            g_record.pins[0].type = CP_PIN_OPEN_COLLECTOR;
        }
        if (i >= 5U) {
            (void)strcpy(g_record.footprint, "Copperline_Packages:MSOP8");
        }
        search("");
        const char *code = row == 2U ? "unconfirmed_functions"
                                     : "type_or_unit_conflict";
        size_t names = row == 2U ? 4U : 0U;
        check_cond(state, g_search.open.count == 5U
                   && g_search.unconfirmed.count == names
                   && g_search.type_or_unit.count == 5U - names
                   && strcmp(g_search.open.items[0].reason, code) == 0
                   && g_search.open.items[0].fit
                       == (i >= 5U ? CP_FIT_EXCLUDED : CP_FIT_ACCEPTED)
                   && cp_part_select(&g_record, &g_search, &g_notes) == -1
                   && g_notes.count == (row == 2U ? 5U : 4U) && noted(code),
                   "data sheet names, a supply unit and a type");
    }
    check_cond(state, load_record("dual-amplifier"), "amplifier record");
    forget_names();
    g_record.pins[0].type = CP_PIN_OPEN_COLLECTOR;
    (void)strcpy(g_record.orderable_id, "CPA201DR");
    search("");
    const CpPartOpenList *open = &g_search.open;
    check_cond(state, open->count == 3U && g_search.candidate_count == 1U
               && g_search.candidates[0].match.status == CP_MATCH_UNCONFIRMED
               && strcmp(open->items[open->order[0]].library_id,
                         "Copperline_Analog:CPA201") == 0
               && open->items[open->order[0]].named
               && cp_part_select(&g_record, &g_search, &g_notes) == -1
               && g_notes.count == 3U && noted("type_or_unit_conflict"),
               "the symbol with the name of the part is first");
}

/* Run the steps before the decision with a synthetic toolchain result. */
static void prepare(const CpPartBinding *reviewed)
{
    cp_zero_bytes(&g_check, sizeof g_check);
    g_check.record = g_record;
    g_check.toolchain.candidate_count = 1U;
    (void)strcpy(g_check.toolchain.candidates[0].version, "10.0.8");
    (void)strcpy(g_check.toolchain.candidates[0].exact_build, "10.0.8+test");
    g_check.review.substitution = -1;
    if (reviewed != NULL) {
        g_check.review.binding = *reviewed;
        g_check.review.status = CP_REVIEW_NOT_COMPARED;
    }
    cp_part_footprint_run(&g_check.record, share, &g_work, &g_check.footprint,
                          &g_check.blockers);
    cp_part_search_run(&g_check.record, share,
                       g_check.review.binding.symbol, &g_work,
                       &g_check.search);
}

static void decide(const CpPartBinding *reviewed)
{
    prepare(reviewed);
    cp_part_decide(&g_check, &g_work);
}

static bool review_change(const char *item)
{
    const CpBindingChanges *changes = &g_check.review.changes;
    for (size_t i = 0U; i < changes->stored; ++i) {
        if (strcmp(changes->items[i].item, item) == 0
            && changes->items[i].stale) {
            return true;
        }
    }
    return false;
}

static bool refused(const char *item)
{
    return (bool)(g_check.outcome == CP_OUTCOME_UNRESOLVED
                  && !g_check.generation_permitted && !g_check.has_binding
                  && g_check.selected == NULL
                  && g_check.review.status == CP_REVIEW_STALE
                  && review_change(item));
}

/* Each hash of the reviewed binding is current. The stated result still must
 * be the result of this search. */
static void test_review_result(TestState *state)
{
    check_cond(state, load_record("dual-amplifier"), "amplifier record");
    decide(NULL);
    check_cond(state, g_check.outcome == CP_OUTCOME_VERIFIED_MATCH
               && g_check.has_binding, "first review");
    g_first = g_check.binding;
    decide(&g_first);
    check_cond(state, g_check.outcome == CP_OUTCOME_VERIFIED_MATCH
               && g_check.review.status == CP_REVIEW_CURRENT
               && g_check.review.changes.count == 0U, "current review");
    g_reviewed = g_first;
    (void)strcpy(g_reviewed.outcome, "confirmed_miss");
    g_reviewed.symbol[0] = '\0';
    g_reviewed.library_hash[0] = '\0';
    g_reviewed.definition_hash[0] = '\0';
    g_reviewed.pin_count = 0U;
    decide(&g_reviewed);
    check_cond(state, refused("outcome"),
               "a reviewed miss does not hide a compatible symbol");
    g_reviewed = g_first;
    (void)strcpy(g_reviewed.symbol, "Copperline_Analog:CPA200");
    decide(&g_reviewed);
    (void)strcpy(g_reviewed.definition_hash,
                 g_check.search.reviewed.definition_hash);
    decide(&g_reviewed);
    check_cond(state, refused("symbol_selection")
               && g_check.review.changes.count == 1U,
               "a reviewed symbol that the record does not select");
    g_reviewed = g_first;
    g_reviewed.pins[0].unit = 2U;
    decide(&g_reviewed);
    check_cond(state, refused("symbol_pin_unit"), "a changed pin map");
    static const char *const versions[] = {"", "copperline.part-checker.1",
                                          "copperline.part-checker.2",
                                          "copperline.part-checker.3"};
    for (size_t i = 0U; i < sizeof versions / sizeof versions[0]; ++i) {
        g_reviewed = g_first;
        (void)strcpy(g_reviewed.checker, versions[i]);
        decide(&g_reviewed);
        check_cond(state, refused("checker")
                   && g_check.review.changes.count == 1U,
                   "another checker version makes the review stale");
    }
    /* A real miss stays current. A reviewed match does not replace it. */
    check_cond(state, load_record("no-stock-symbol"), "record without symbol");
    decide(NULL);
    check_cond(state, g_check.outcome == CP_OUTCOME_CONFIRMED_MISS
               && g_check.generation_permitted, "confirmed miss");
    g_reviewed = g_check.binding;
    decide(&g_reviewed);
    check_cond(state, g_check.outcome == CP_OUTCOME_CONFIRMED_MISS
               && g_check.generation_permitted
               && g_check.review.status == CP_REVIEW_CURRENT, "current miss");
    (void)strcpy(g_reviewed.outcome, "verified_match");
    (void)strcpy(g_reviewed.symbol, "Copperline_Other:CPB500");
    decide(&g_reviewed);
    check_cond(state, refused("outcome"),
               "a reviewed match with an incompatible symbol");
}

static bool blocked(const char *code)
{
    for (size_t i = 0U; i < g_check.blockers.stored; ++i) {
        if (strcmp(g_check.blockers.items[i].code, code) == 0) {
            return true;
        }
    }
    return false;
}

/* Take the statement from the list of the last check. */
static void state_rejection(void)
{
    CpPartRejection *rejection = &g_record.rejection;
    cp_zero_bytes(rejection, sizeof *rejection);
    rejection->stated = true;
    (void)strcpy(rejection->reviewer, "R. Example");
    (void)strcpy(rejection->digest, g_check.search.open.digest);
    rejection->count = (unsigned)g_check.search.open.count;
}

static bool refuses(CpRejectionStatus status, const char *reason)
{
    return (bool)(g_check.outcome == CP_OUTCOME_UNRESOLVED
                  && !g_check.generation_permitted && !g_check.has_binding
                  && g_check.selected == NULL
                  && g_check.search.rejection == status
                  && strcmp(g_check.reason, reason) == 0);
}

static bool permits(void)
{
    return (bool)(g_check.outcome == CP_OUTCOME_CONFIRMED_MISS
                  && g_check.generation_permitted && g_check.has_binding
                  && g_check.blockers.count == 0U
                  && g_check.search.rejection == CP_REJECTION_ACCEPTED
                  && strcmp(g_check.reason, "reviewed_rejection") == 0);
}

/* A reviewer can reject open symbols. The statement is bound to the record,
 * the libraries and the list, and it never hides a compatible symbol. */
static void test_rejection(TestState *state)
{
    CpPartRejection *rejection = &g_record.rejection;
    check_cond(state, load_record("dual-amplifier"), "amplifier record");
    sheet_names(1U);
    decide(NULL);
    check_cond(state, refuses(CP_REJECTION_NONE, "type_or_unit_conflict")
               && g_check.search.open.count == 5U
               && g_check.search.open.digest[0] != '\0', "no statement");
    state_rejection();
    decide(NULL);
    check_cond(state, permits(), "a current statement");
    g_reviewed = g_check.binding;
    decide(&g_reviewed);
    check_cond(state, permits() && g_check.review.status == CP_REVIEW_CURRENT,
               "a reviewed miss that rests on a statement");
    rejection->digest[8] = rejection->digest[8] == '0' ? '1' : '0';
    decide(NULL);
    check_cond(state, refuses(CP_REJECTION_STALE, "stale_rejection")
               && blocked("type_or_unit_conflict"), "a changed digest");
    decide(&g_reviewed);
    check_cond(state, refuses(CP_REJECTION_STALE, "stale_review")
               && blocked("stale_rejection"), "a stale statement and a review");
    decide(NULL);
    state_rejection();
    g_record.content_hash[8] = g_record.content_hash[8] == '0' ? '1' : '0';
    decide(NULL);
    check_cond(state, refuses(CP_REJECTION_STALE, "stale_rejection"),
               "a changed record");
    state_rejection();
    for (unsigned count = 4U; count <= 6U; count += 2U) {
        rejection->count = count;
        decide(NULL);
        check_cond(state, refuses(CP_REJECTION_CONTRADICTORY,
                                  "contradictory_rejection"), "another count");
    }
    state_rejection();
    (void)strcpy(rejection->named[0], "Device:R");
    rejection->named_count = 1U;
    decide(NULL);
    check_cond(state, refuses(CP_REJECTION_CONTRADICTORY,
                              "contradictory_rejection"),
               "a named symbol that is not open");
    (void)strcpy(rejection->named[0], "Copperline_Analog:CPA200");
    decide(NULL);
    check_cond(state, permits(), "a named symbol without need");
    /* Each installation item is part of the digest. */
    for (unsigned item = 0U; item < 7U; ++item) {
        prepare(NULL);
        CpPartOpen *first = &g_check.search.open.items[0];
        char *const fields[] = {
            g_check.toolchain.candidates[0].exact_build,
            g_check.search.symbol_table_hash, g_check.search.symbols_hash,
            g_check.footprint.table_hash, g_check.footprint.definition_hash,
            first->library_id, first->definition_hash};
        fields[item][0] = 'X';
        cp_part_decide(&g_check, &g_work);
        check_cond(state, refuses(CP_REJECTION_STALE, "stale_rejection"),
                   "a changed installation");
    }
    prepare(NULL);
    g_check.search.status = CP_SEARCH_INCOMPLETE;
    cp_part_decide(&g_check, &g_work);
    check_cond(state, refuses(CP_REJECTION_NOT_COMPARED, "incomplete_search")
               && g_check.search.open.digest[0] == '\0'
               && blocked("type_or_unit_conflict"), "an incomplete search");
    prepare(NULL);
    g_check.search.open.count = (size_t)CP_PART_MAX_OPEN + 1U;
    cp_part_decide(&g_check, &g_work);
    check_cond(state, refuses(CP_REJECTION_LIMIT, "rejection_limit")
               && g_check.search.open.digest[0] == '\0',
               "a list above the limit");
}

/* A symbol that is compatible, or that the name points to. */
static void test_named_rejection(TestState *state)
{
    CpPartRejection *rejection = &g_record.rejection;
    check_cond(state, load_record("dual-amplifier"), "amplifier record");
    decide(NULL);
    state_rejection();
    decide(NULL);
    check_cond(state, refuses(CP_REJECTION_CONTRADICTORY,
                              "contradictory_rejection"),
               "a statement against the selected symbol");
    (void)strcpy(g_record.orderable_id, "ZQ77-1");
    g_record.symbol_name_count = 0U;
    decide(NULL);
    state_rejection();
    (void)strcpy(rejection->named[0], "Copperline_Analog:CPA200");
    (void)strcpy(rejection->named[1], "Copperline_Analog:CPA201");
    rejection->named_count = 2U;
    decide(NULL);
    check_cond(state, refuses(CP_REJECTION_CONTRADICTORY,
                              "contradictory_rejection")
               && blocked("unlisted_compatible_symbol"),
               "a statement against compatible symbols without a name");
    /* The same pins with an excluding footprint filter. */
    (void)strcpy(g_record.footprint, "Copperline_Packages:MSOP8");
    g_record.package.has_pitch = false;
    g_record.package.has_body = false;
    decide(NULL);
    state_rejection();
    decide(NULL);
    check_cond(state, refuses(CP_REJECTION_PARTIAL, "partial_rejection")
               && blocked("package_filter_conflict"),
               "compatible pins need their own entry");
    (void)strcpy(rejection->named[0], "Copperline_Analog:CPA200");
    rejection->named_count = 1U;
    decide(NULL);
    check_cond(state, refuses(CP_REJECTION_PARTIAL, "partial_rejection"),
               "only one of two entries");
    (void)strcpy(rejection->named[1], "Copperline_Analog:CPA201");
    rejection->named_count = 2U;
    decide(NULL);
    check_cond(state, permits(), "both entries");
    /* A similar name and a stated name. */
    for (unsigned i = 0U; i < 2U; ++i) {
        check_cond(state, load_record("dual-amplifier"), "amplifier record");
        sheet_names(1U);
        if (i == 0U) {
            (void)strcpy(g_record.orderable_id, "CPA201DR");
        } else {
            (void)strcpy(g_record.symbol_names[0], "CPA201");
            g_record.symbol_name_count = 1U;
        }
        decide(NULL);
        state_rejection();
        decide(NULL);
        check_cond(state, refuses(CP_REJECTION_PARTIAL, "partial_rejection"),
                   "the name of the part needs its own entry");
        (void)strcpy(rejection->named[0], "Copperline_Analog:CPA201");
        rejection->named_count = 1U;
        decide(NULL);
        check_cond(state, permits(), "the named symbol is rejected");
    }
    check_cond(state, strcmp(cp_rejection_status_name(
                          CP_REJECTION_CONTRADICTORY), "contradictory") == 0
               && cp_rejection_status_name((CpRejectionStatus)99)[0] == '\0',
               "statement states");
}

/* The names of one symbol make it the best open symbol. For equal differences,
 * the symbol for the reviewed footprint is first. */
static void test_open_order(TestState *state)
{
    static const char *const lands[] = {"X:D_0603", "X:R_0603"};
    const CpPartOpenList *open = &g_search.open;
    for (size_t land = 0U; land < 2U; ++land) {
        check_cond(state, load_record("resistor"), "resistor record");
        forget_names();
        (void)strcpy(g_record.pins[0].function, "K");
        (void)strcpy(g_record.pins[1].function, "X");
        (void)strcpy(g_record.footprint, lands[land]);
        search("");
        check_cond(state, open->count == 3U
                   && strcmp(open->items[open->order[0]].library_id,
                             "Device:D") == 0
                   && strcmp(open->items[open->order[1]].library_id,
                             land == 0U ? "Device:D_Reversed" : "Device:R")
                       == 0, "the best agreement is first");
    }
}

static bool footprint_blocker(const char *id, const char *code)
{
    cp_zero_bytes(&g_result, sizeof g_result);
    cp_zero_bytes(&g_notes, sizeof g_notes);
    if (!cp_copy(g_record.footprint, sizeof g_record.footprint, id)) {
        return false;
    }
    cp_part_footprint_run(&g_record, share, &g_work, &g_result, &g_notes);
    return code == NULL ? (bool)(g_notes.count == 0U && g_result.found)
                        : (bool)(g_notes.count == 1U && noted(code));
}

static void test_footprint_run(TestState *state)
{
    check_cond(state, load_record("dual-amplifier"), "amplifier record");
    check_cond(state, footprint_blocker("Copperline_Packages:SOIC8", NULL),
               "installed footprint");
    check_cond(state, footprint_blocker("Copperline_Packages:MSOP8",
                                        "footprint_mismatch"), "mismatch");
    check_cond(state, footprint_blocker("Copperline_Packages:Absent",
                                        "missing_footprint"), "missing");
    check_cond(state, footprint_blocker("Absent:SOIC8",
                                        "missing_footprint_library"),
               "missing library");
    cp_zero_bytes(&g_notes, sizeof g_notes);
    cp_part_footprint_run(&g_record, "fixtures/missing", &g_work, &g_result,
                          &g_notes);
    check_cond(state, noted("footprint_table_unreadable"), "missing table");
    cp_zero_bytes(&g_notes, sizeof g_notes);
    for (int i = 0; i < CP_PART_MAX_NOTES + 3; ++i) {
        cp_part_note(&g_notes, "code", "subject", "message");
    }
    check_cond(state, g_notes.stored == (size_t)CP_PART_MAX_NOTES
               && g_notes.count == (size_t)CP_PART_MAX_NOTES + 3U,
               "the count includes the notes that the list does not hold");
    check_cond(state, strcmp(cp_part_outcome_name(CP_OUTCOME_UNAVAILABLE),
                             "unavailable_installation") == 0
               && strcmp(cp_search_status_name(CP_SEARCH_NOT_RUN), "not_run")
                   == 0
               && strcmp(cp_review_status_name(CP_REVIEW_STALE), "stale") == 0,
               "outcome names");
}

int main(void)
{
    TestState state = {0, 0};
    test_table(&state);
    test_symbols(&state);
    test_match_symbols(&state);
    test_body_styles(&state);
    test_repeated_names(&state);
    test_permutations(&state);
    test_shared_name_graphs(&state);
    test_types_and_units(&state);
    test_stated_polarity(&state);
    test_match_polarity(&state);
    test_fit_and_names(&state);
    test_footprints(&state);
    test_unnumbered_pads(&state);
    test_inner_pad(&state);
    test_footprint_parser(&state);
    test_search(&state);
    test_open_symbols(&state);
    test_type_lists(&state);
    test_review_result(&state);
    test_rejection(&state);
    test_named_rejection(&state);
    test_open_order(&state);
    test_footprint_run(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS part library (%d checks)\n", state.checks);
    return 0;
}
