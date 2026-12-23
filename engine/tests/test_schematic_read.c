/* Sheet reader, net and comparison tests. With --nets DIRECTORY NAME the
 * program prints each net of a project as the reader finds it, so that a case
 * can compare it with KiCad. The working directory is the repository root. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "schem_harness.h"
#include "../src/text.h"

typedef struct {
    int failures;
    int checks;
} TestState;

static char saved_store[HARNESS_STORE_CAP];
static HarnessFile saved_files[HARNESS_MAX_FILES];
static size_t saved_used;

static void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s\n", label);
    }
}

static void check_text(TestState *state, const char *actual,
                       const char *expected, const char *label)
{
    state->checks++;
    if (strcmp(actual, expected) != 0) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s: %s, expected %s (%s %s)\n", label,
                      actual, expected, harness.error.subject,
                      harness.error.error.message);
    }
}

/* Generate the files once. Each test starts from this copy. */
static bool save_files(const char *plan, const char *circuit)
{
    if (!harness_fixture(plan, circuit) || harness_run()[0] != '\0') {
        return false;
    }
    saved_used = harness.store_used;
    (void)memcpy(saved_store, harness.store, saved_used);
    (void)memcpy(saved_files, harness.files, sizeof saved_files);
    return true;
}

static void restore_files(void)
{
    harness.store_used = saved_used;
    (void)memcpy(harness.store, saved_store, saved_used);
    (void)memcpy(harness.files, saved_files, sizeof saved_files);
    (void)memset(&harness.error, 0, sizeof harness.error);
}

static const char *read_again(void)
{
    (void)memset(&harness.error, 0, sizeof harness.error);
    return harness_read() && harness_verify() ? ""
        : harness.error.error.reason;
}

typedef struct {
    const char *file;
    const char *from;
    const char *to;
    const char *reason;
} Change;

/* One more field before the file of the first child sheet. */
#define SECOND_FIELD(name, value) \
    {root, "(property \"Sheetfile\" \"channel.kicad_sch\"", \
     "(property \"" name "\" \"" value "\" (at 0 0 0)) " \
     "(property \"Sheetfile\" \"channel.kicad_sch\"", "sheet_malformed"}

static void test_changes(TestState *state)
{
    static const char root[] = "dual-switch.kicad_sch";
    static const char channel[] = "channel.kicad_sch";
    static const Change changes[] = {
        {root, "(paper \"A4\")", "(paper \"A3\")", ""},
        {root, "(version 20260306)", "(version 20250114)", "sheet_unsupported"},
        {root, "(version 20260306)", "(version x)", "sheet_malformed"},
        {root, "(kicad_sch", "(kicad_pcb", "sheet_malformed"},
        {root, "(dnp yes)", "(dnp no)", "readback_mismatch"},
        {channel, "(dnp no)", "(dnp yes)", "readback_mismatch"},
        {channel, "\"10k\"", "\"11k\"", "readback_mismatch"},
        {root, "Copperline_Packages:SOIC10", "Copperline_Packages:SOIC8",
         "readback_mismatch"},
        {root, "(property \"MPN\" \"CPS220D/TR\"",
         "(property \"MPN\" \"CPS220D\"", "readback_mismatch"},
        {root, "(property \"Manufacturer\" \"Copperline Test Parts\"",
         "(property \"Manufacturer\" \"Other\"", "readback_mismatch"},
        {root, "(reference \"U1\")", "(reference \"U2\")", "readback_mismatch"},
        {channel, "(reference \"R401\")", "(reference \"R201\")",
         "readback_mismatch"},
        {root, "(name \"~{EN1}\"", "(name \"EN1\"", "readback_mismatch"},
        {root, "(pin input line", "(pin passive line", "readback_mismatch"},
        {root, "\"VDD\"", "\"VDE\"", "readback_mismatch"},
        {root, "(label \"OUT{slash}A\"", "(label \"OUT_A\"",
         "readback_mismatch"},
        {root, "(label \"OUT{slash}A\"", "(global_label \"OUT{slash}A\"",
         "readback_mismatch"},
        {root, "(symbol\n\t\t(lib_id \"Copperline_Local:CPS220D_TR\")\n\t\t(at ",
         "(symbol\n\t\t(lib_id \"Copperline_Local:CPS220D_TR\")\n\t\t(mirror x)\n\t\t(at ",
         "sheet_unsupported"},
        {root, "(body_style 1)", "(body_style 2)", "sheet_unsupported"},
        {root, "(lib_id \"Copperline_Local:CPS220D_TR\")",
         "(lib_id \"Copperline_Local:X\")", "sheet_unsupported"},
        {root, "\n\t(junction", "\n\t(bus (pts (xy 0 0) (xy 0 1)))\n\t(junction",
         "sheet_unsupported"},
        {root, "\"channel.kicad_sch\"", "\"../channel.kicad_sch\"",
         "sheet_unsupported"},
        {root, "\"channel.kicad_sch\"", "\"missing.kicad_sch\"",
         "sheet_missing"},
        {root, "\"channel.kicad_sch\"", "\"filter.kicad_sch\"",
         "sheet_pin_without_port"},
        SECOND_FIELD("Sheetfile", "filter.kicad_sch"),
        SECOND_FIELD("Sheetfile", ""),
        SECOND_FIELD("Sheet file", "filter.kicad_sch"),
        SECOND_FIELD("sheetfile", "filter.kicad_sch"),
        SECOND_FIELD("Sheetname", "OTHER"),
        SECOND_FIELD("SHEETNAME", "OTHER"),
        {root, "\"CH_B\"", "\"CH_C\"", "readback_mismatch"},
        {root, "\n\t(junction", "\n\t(no_connect (at 1.27 1.27) (uuid \"n\"))\n\t(junction",
         "readback_mismatch"},
        {root, "\n\t(junction", "\n\t(label \"EXTRA\" (at 1.27 1.27 0) (uuid \"n\"))\n\t(junction",
         "readback_mismatch"},
        {root, "\n\t(junction", "\n\t(global_label \"VDD\" (at 1.27 1.27 0) (uuid \"n\"))\n\t(junction",
         "readback_mismatch"},
        {root, "\n\t(junction", "\n\t(wire (pts (xy 1.27 1.27) (xy 2.54 1.27)) (uuid \"n\"))\n\t(junction",
         "readback_mismatch"},
        {channel, "\n\t(hierarchical_label \"OUT\"", "\n\t(hierarchical_label \"EXTRA\" (at 1.27 1.27 0) (uuid \"n\"))\n\t(hierarchical_label \"OUT\"",
         "readback_mismatch"},
        {root, "(label \"VDD\"", "(hierarchical_label \"VDD\"",
         "readback_mismatch"},
        {root, "(body_style 1)\n\t\t(exclude_from_sim no)\n\t\t(in_bom yes)",
         "(body_style 1)\n\t\t(exclude_from_sim no)\n\t\t(in_bom no)",
         "readback_mismatch"},
        {root, "(in_pos_files yes)\n\t\t(dnp", "(in_pos_files no)\n\t\t(dnp",
         "readback_mismatch"},
        {root, "(project \"dual-switch\"", "(project \"other\"",
         "sheet_unsupported"},
        {channel, "(hierarchical_label \"OUT\"", "(label \"OUT\"",
         "sheet_pin_without_port"},
        {channel, "\n\t(embedded_fonts no)", "", "none"}};
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        const Change *c = &changes[i];
        restore_files();
        bool changed = harness_change(c->file, c->from, c->to);
        if (strcmp(c->reason, "none") == 0) {
            check_cond(state, (bool)!changed, c->from);
            continue;
        }
        check_cond(state, changed, c->from);
        check_text(state, read_again(), c->reason, c->to);
    }
}

/* The text of the root sheet from the first place with this text. */
static char *root_text(const char *from)
{
    const HarnessFile *file = harness_file("dual-switch.kicad_sch");
    return file == NULL ? NULL : strstr(&harness.store[file->start], from);
}

/* Put one more label with the name at the first element of this kind. */
static bool add_label(const char *name, const char *element)
{
    const char *at = root_text(element);
    char place[64];
    char text[256];
    at = at == NULL ? NULL : strstr(at, "(at ");
    size_t length = at == NULL ? sizeof place : strcspn(at, ")");
    if (length >= sizeof place) {
        return false;
    }
    (void)memcpy(place, at, length);
    place[length] = '\0';
    /* The mark has no angle. */
    const char *angle = strchr(element, '"') == NULL ? " 0" : "";
    (void)snprintf(text, sizeof text,
        "\n\t(label \"%.32s\" %s%s) (uuid \"00000000-0000-4000-8000-000000000001\"))"
        "\n\t(sheet_instances", name, place, angle);
    return harness_change("dual-switch.kicad_sch", "\n\t(sheet_instances", text);
}

/* Each of these errors leaves all other checks satisfied. */
static void test_one_difference(TestState *state)
{
    restore_files();
    check_cond(state, add_label("VDD", "(label \"GND\""), "join: edit");
    check_text(state, read_again(), "readback_mismatch", "join");
    check_text(state, harness.error.error.message, "The files join two nets.",
               "join: message");
    restore_files();
    check_cond(state, add_label("VDD", "(no_connect"), "open pin: edit");
    check_text(state, read_again(), "readback_mismatch", "open pin");
    check_text(state, harness.error.error.message,
               "The files connect an open pin.", "open pin: message");
    restore_files();
    char *part = root_text("\n\t(symbol\n");
    part = part == NULL ? NULL : strstr(part, "(property \"MPN\" \"");
    check_cond(state, part != NULL, "part number: edit");
    if (part != NULL) {
        part[sizeof "(property \"MPN\" \"" - 1U] = '_';
        check_text(state, read_again(), "readback_mismatch", "part number");
        check_cond(state, strncmp(harness.error.error.message, "A unit, its",
                                  11U) == 0, "part number: message");
    }
    restore_files();
    check_cond(state, harness_change("dual-switch.kicad_sch",
        "(pin power_in line", "(pin power_in line (hide yes)"), "hidden: edit");
    check_text(state, read_again(), "hidden_power_pin", "hidden");
}

/* Find a point of one kind in the project that was read. */
static CpReadPoint *point_of(CpPointKind kind)
{
    for (size_t i = 0U; i < harness.project.point_count; ++i) {
        if (harness.project.points[i].kind == kind) {
            return &harness.project.points[i];
        }
    }
    return NULL;
}

static CpReadSymbol *flag_symbol(void)
{
    for (size_t i = 0U; i < harness.project.symbol_count; ++i) {
        if (strcmp(harness.project.symbols[i].id, "power:PWR_FLAG") == 0) {
            return &harness.project.symbols[i];
        }
    }
    return NULL;
}

enum { DAMAGE_COUNT = 19 };

/* Change one item of the project that was read, after its nets were found. */
static bool damage(size_t number)
{
    CpReadProject *p = &harness.project;
    CpReadPoint *port = point_of(CP_POINT_PORT);
    CpReadPoint *pin = point_of(CP_POINT_SHEET_PIN);
    CpReadPoint *label = point_of(CP_POINT_LABEL);
    CpReadSymbol *flag = flag_symbol();
    CpReadDefinition *used = &p->definitions[p->symbols[0].definition];
    if (port == NULL || pin == NULL || label == NULL || flag == NULL) {
        return false;
    }
    switch (number) {
    case 0U: p->instance_count--; break;
    case 1U: p->file_count++; break;
    case 2U: p->instances[1].path[1] = 'x'; break;
    case 3U: p->files[1].name[0] = 'x'; break;
    case 4U: p->children[0].name[0] = 'x'; break;
    case 5U: used->hash[10] = 'x'; break;
    case 6U: used->id[0] = 'x'; break;
    case 7U: used->use.in_bom = (bool)!used->use.in_bom; break;
    case 8U: used->use.on_board = (bool)!used->use.on_board; break;
    case 9U: used->use.in_pos_files = (bool)!used->use.in_pos_files; break;
    case 10U:
        used->use.exclude_from_sim = (bool)!used->use.exclude_from_sim;
        break;
    case 11U: p->pins[used->pins.start].number[0] = 'x'; break;
    case 12U: p->pins[used->pins.start].unit = 9U; break;
    case 13U: pin->name[0] = 'x'; break;
    case 14U: label->name[0] = 'x'; break;
    case 15U: port->kind = CP_POINT_GLOBAL; break;
    case 16U: p->definitions[flag->definition].hash[10] = 'x'; break;
    case 17U: p->use_count++; break;
    default: p->files[0].definitions.count++; break;
    }
    return true;
}

/* Each check of the comparison finds a difference that no earlier check of the
 * reader sees. */
static void test_damage(TestState *state)
{
    for (size_t i = 0U; i < (size_t)DAMAGE_COUNT; ++i) {
        char name[32];
        (void)snprintf(name, sizeof name, "damage %u", (unsigned)i);
        restore_files();
        check_cond(state, harness_read() && damage(i), name);
        check_cond(state, !harness_verify(), name);
        check_text(state, harness.error.error.reason, "readback_mismatch",
                   name);
    }
    CpSchemProof proof;
    CpSchemError error;
    check_cond(state, !cp_schem_verify(NULL, &harness.project, &proof, &error)
               && !cp_schem_verify(&harness.design, NULL, &proof, &error)
               && !cp_schem_verify(&harness.design, &harness.project, NULL,
                                   &error)
               && !cp_schem_verify(&harness.design, &harness.project, &proof,
                                   NULL), "compare without an argument");
}

/* Each element of a sheet that carries a connection or an object. */
static const char *const elements[] = {"\n\t(wire\n", "\n\t(label ",
    "\n\t(hierarchical_label ", "\n\t(junction\n", "\n\t(no_connect\n",
    "\n\t(symbol\n", "\n\t(sheet\n"};

/* Move the first position of an element to a place without other elements. */
static bool move_element(char *text)
{
    char *at = strstr(text, "(at ");
    char *xy = strstr(text, "(xy ");
    char *place = xy != NULL && (at == NULL || xy < at) ? xy : at;
    if (place == NULL) {
        return false;
    }
    size_t room = strcspn(&place[4], " ");
    if (room < 2U) {
        return false;
    }
    (void)memset(&place[4], ' ', room);
    (void)memcpy(&place[4], ".3", 2U);
    return true;
}

typedef struct {
    size_t removed;
    size_t moved;
    size_t ports;
    size_t same[sizeof elements / sizeof elements[0]];
} Mutations;

/* Change the next element of this kind. Return false after the last one. */
static bool change_element(TestState *state, size_t f, size_t e, size_t *from, // NOLINT(bugprone-easily-swappable-parameters)
                           Mutations *count)
{
    restore_files();
    char *text = &harness.store[harness.files[f].start];
    char *start = strstr(&text[*from], elements[e]);
    char *end = start == NULL ? NULL : strstr(start, "\n\t)");
    if (end == NULL) {
        return false;
    }
    *from = (size_t)(end - text);
    (void)memset(start, ' ', (size_t)(end - start) + 3U);
    count->same[e] += read_again()[0] == '\0' ? 1U : 0U;
    count->removed++;
    count->ports += e == 2U ? 1U : 0U;
    restore_files();
    if (e < 5U && move_element(start)) {
        check_cond(state, (bool)(read_again()[0] != '\0' || e < 2U),
                   "a moved element is found");
        count->moved++;
    }
    return true;
}

/* Remove or move each element of each file. The comparison finds each change,
 * with one exception: at a port, the wire and the label repeat the connection
 * that the name of the port already makes. */
static void test_each_element(TestState *state)
{
    size_t removed = 0U;
    size_t moved = 0U;
    for (size_t f = 0U; f < harness.file_count; ++f) {
        Mutations count;
        (void)memset(&count, 0, sizeof count);
        for (size_t e = 0U; e < sizeof elements / sizeof elements[0]; ++e) {
            size_t from = 0U;
            for (int step = 0; step < 400
                 && change_element(state, f, e, &from, &count); ++step) {
            }
        }
        check_cond(state, (bool)(count.same[0] == count.ports
                                 && count.same[1] == count.ports),
                   "only a wire and a label of each port repeat a connection");
        for (size_t e = 2U; e < sizeof elements / sizeof elements[0]; ++e) {
            check_cond(state, (bool)(count.same[e] == 0U), elements[e]);
        }
        removed += count.removed;
        moved += count.moved;
    }
    check_cond(state, (bool)(removed > 80U && moved > 60U),
               "the number of changed elements");
    (void)printf("%zu removed and %zu moved elements\n", removed, moved);
}

/* The files stop at each of these places. */
static void test_truncated(TestState *state)
{
    for (size_t f = 0U; f < harness.file_count; ++f) {
        for (size_t part = 1U; part < 60U; ++part) {
            restore_files();
            HarnessFile *file = &harness.files[f];
            file->length = file->length * part / 60U;
            harness.store[file->start + file->length] = '\0';
            check_text(state, read_again(), "sheet_malformed", "truncated file");
        }
    }
}

/* A file can repeat an identifier only by an error. */
static void test_identifiers(TestState *state)
{
    restore_files();
    char *text = &harness.store[harness.files[0].start];
    char *first = strstr(text, "\n\t(wire\n");
    char *one = first == NULL ? NULL : strstr(first, "(uuid \"");
    char *two = one == NULL ? NULL : strstr(&one[8], "(uuid \"");
    check_cond(state, (bool)(two != NULL), "two identifiers");
    if (two != NULL) {
        (void)memcpy(two, one, 44U);
        check_text(state, read_again(), "readback_mismatch",
                   "repeated identifier");
    }
}

/* Contacts on a sheet with labels only. */

#define SHEET_HEAD "(kicad_sch (version 20260306) (generator \"t\") " \
    "(uuid \"00000000-0000-4000-8000-000000000001\") (paper \"A4\") "
#define WIRE(x1, y1, x2, y2) "(wire (pts (xy " x1 " " y1 ") (xy " x2 " " y2 \
    ")) (uuid \"00000000-0000-4000-8000-000000000002\"))"
#define LABEL(name, x, y) "(label \"" name "\" (at " x " " y " 0) " \
    "(uuid \"00000000-0000-4000-8000-000000000003\"))"
#define PORT(name, x, y) "(hierarchical_label \"" name "\" (shape input) " \
    "(at " x " " y " 0) (uuid \"00000000-0000-4000-8000-000000000003\"))"
#define JOIN(x, y) "(junction (at " x " " y ") (diameter 0))"

typedef struct {
    const char *text;
    const char *groups;
} Contact;

static bool read_text(void *context, const char *name, char *text, size_t cap,
                      size_t *length)
{
    (void)name;
    int written = snprintf(text, cap, "%s", (const char *)context);
    *length = written < 0 ? 0U : (size_t)written;
    return (bool)(written > 0 && (size_t)written < cap);
}

/* groups has one letter for each label. Equal letters are one net. */
static void test_contacts(TestState *state)
{
    static const Contact cases[] = {
        {WIRE("0", "0", "10", "0") LABEL("A", "0", "0") LABEL("B", "10", "0"),
         "aa"},
        {WIRE("0", "0", "10", "0") LABEL("A", "0", "0") LABEL("B", "5", "0"),
         "aa"},
        {WIRE("0", "5", "10", "5") WIRE("5", "0", "5", "10")
         LABEL("A", "0", "5") LABEL("B", "5", "0"), "ab"},
        {WIRE("0", "5", "10", "5") WIRE("5", "0", "5", "10") JOIN("5", "5")
         LABEL("A", "0", "5") LABEL("B", "5", "0"), "aa"},
        {WIRE("0", "5", "10", "5") WIRE("5", "0", "5", "5") JOIN("5", "5")
         LABEL("A", "0", "5") LABEL("B", "5", "0"), "aa"},
        {WIRE("0", "5", "10", "5") WIRE("5", "0", "5", "5")
         LABEL("A", "0", "5") LABEL("B", "5", "0"), "unclear_contact"},
        {WIRE("0", "0", "5", "0") WIRE("5", "0", "5", "9")
         LABEL("A", "0", "0") LABEL("B", "5", "9"), "aa"},
        {WIRE("0", "0", "6", "0") WIRE("4", "0", "9", "0")
         LABEL("A", "0", "0") LABEL("B", "9", "0"), "unclear_contact"},
        {WIRE("0", "0", "5", "0") WIRE("5.01", "0", "9", "0")
         LABEL("A", "0", "0") LABEL("B", "9", "0"), "ab"},
        {LABEL("A", "0", "0") LABEL("A", "9", "0"), "aa"},
        {LABEL("A", "0", "0") LABEL("a", "9", "0"), "ab"},
        {LABEL("A", "0", "0") PORT("A", "9", "0"), "aa"},
        {LABEL("A", "0", "0") LABEL("B", "0", "0"), "aa"},
        {LABEL("A{slash}B", "0", "0") LABEL("A/B", "9", "0"), "aa"},
        {"(global_label \"G\" (shape input) (at 0 0 0))"
         "(global_label \"G\" (shape input) (at 9 0 0))", "aa"},
        {"(global_label \"G\" (shape input) (at 0 0 0))" LABEL("G", "9", "0"),
         "aa"},
        {WIRE("0", "0", "5", "5"), "sheet_unsupported"},
        {WIRE("0", "0", "0", "0"), "sheet_unsupported"},
        {"(wire (pts (xy 0 0)))", "sheet_malformed"},
        {"(label \"A\" (shape input))", "sheet_malformed"},
        {"(label A)", "sheet_malformed"},
        {"(junction (at 1))", "sheet_malformed"},
        {"(junction (at x y))", "sheet_malformed"},
        {"(bus_entry (at 0 0) (size 1 1))", "sheet_unsupported"},
        {"(group \"g\")", "sheet_unsupported"},
        {"(symbol (lib_id \"X:Y\") (at 0 0 0))", "sheet_unsupported"},
        {"(symbol (instances (path \"/\")))", "sheet_malformed"},
        {"(text \"note\" (at 0 0 0))" LABEL("A", "0", "0"), "a"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        static char text[8192];
        (void)snprintf(text, sizeof text, "%s%s)", SHEET_HEAD, cases[i].text);
        CpReadProject *p = &harness.project;
        const CpReadSource source = {read_text, text};
        (void)memset(&harness.error, 0, sizeof harness.error);
        if (!cp_read_project(p, "contacts", &source, &harness.error)
            || !cp_read_connect(p, &harness.error)) {
            check_text(state, harness.error.error.reason, cases[i].groups,
                       cases[i].text);
            continue;
        }
        unsigned nets[8] = {0U};
        size_t labels = 0U;
        for (size_t k = 0U; k < p->point_count && labels < 8U; ++k) {
            if (p->points[k].kind <= CP_POINT_GLOBAL) {
                nets[labels++] = cp_read_point_net(p, 0U, k);
            }
        }
        check_cond(state, (bool)(strlen(cases[i].groups) == labels),
                   cases[i].text);
        for (size_t k = 1U; k < labels; ++k) {
            bool same = (bool)(cases[i].groups[k] == cases[i].groups[0]);
            check_cond(state, (bool)((nets[k] == nets[0]) == same),
                       cases[i].text);
        }
    }
}

/* Nets of a project directory */

typedef struct {
    unsigned net;
    char pin[160];
} NetPin;

static NetPin net_pins[16384];
static char net_lines[4096][2048];

static bool read_disk(void *context, const char *name, char *text, size_t cap,
                      size_t *length)
{
    char path[1024];
    (void)snprintf(path, sizeof path, "%s/%s", (const char *)context, name);
    bool good = harness_load(path, text, cap);
    *length = good ? strlen(text) : 0U;
    return good;
}

static int compare_pins(const void *left, const void *right)
{
    const NetPin *a = left;
    const NetPin *b = right;
    if (a->net != b->net) {
        return a->net < b->net ? -1 : 1;
    }
    return strcmp(a->pin, b->pin);
}

static int compare_lines(const void *left, const void *right)
{
    return strcmp(left, right);
}

static size_t collect_pins(void)
{
    CpReadProject *p = &harness.project;
    size_t count = 0U;
    for (size_t i = 0U; i < p->instance_count; ++i) {
        const CpReadSheet *file = &p->files[p->instances[i].file];
        for (size_t k = 0U; k < file->symbols.count; ++k) {
            size_t symbol = file->symbols.start + k;
            const CpReadSymbol *s = &p->symbols[symbol];
            const CpReadRange pins = p->definitions[s->definition].pins;
            for (size_t u = 0U; u < s->uses.count; ++u) {
                const CpReadUse *use = &p->uses[s->uses.start + u];
                if (strcmp(use->path, p->instances[i].path) != 0
                    || use->reference[0] == '#') {
                    continue;
                }
                for (size_t n = 0U; n < pins.count; ++n) {
                    const CpReadPin *pin = &p->pins[pins.start + n];
                    if (cp_read_pin_used(pin, s->unit) && count < 16384U) {
                        net_pins[count].net = cp_read_pin_net(p, i, symbol, n);
                        (void)snprintf(net_pins[count].pin,
                            sizeof net_pins[count].pin, "%s.%s", use->reference,
                            pin->number);
                        count++;
                    }
                }
            }
        }
    }
    return count;
}

/* One line for each net with its pins in byte order. Return the number of
 * lines, or -1 after an error. */
static int list_nets(char *directory, const char *name)
{
    const CpReadSource source = {read_disk, directory};
    if (!cp_read_project(&harness.project, name, &source, &harness.error)
        || !cp_read_connect(&harness.project, &harness.error)) {
        (void)fprintf(stderr, "%s: %s\n", harness.error.error.reason,
                      harness.error.subject);
        return -1;
    }
    size_t count = collect_pins();
    int lines = 0;
    qsort(net_pins, count, sizeof net_pins[0], compare_pins);
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U && net_pins[i].net == net_pins[i - 1U].net) {
            /* A pin of all units is in the list more than one time. */
            if (strcmp(net_pins[i].pin, net_pins[i - 1U].pin) != 0) {
                size_t used = strlen(net_lines[lines - 1]);
                (void)snprintf(&net_lines[lines - 1][used],
                               sizeof net_lines[0] - used, " %s",
                               net_pins[i].pin);
            }
            continue;
        }
        if (lines >= 4096) {
            return -1;
        }
        (void)snprintf(net_lines[lines], sizeof net_lines[0], "%s",
                       net_pins[i].pin);
        lines++;
    }
    qsort(net_lines, (size_t)lines, sizeof net_lines[0], compare_lines);
    return lines;
}

/* KiCad 10.0.8 saved the project and gave the expected nets. The registered
 * KiCad case compares the same file with the installed tool. */
static void test_kicad_nets(TestState *state)
{
    static char directory[] = "fixtures/schematic/contacts";
    static char expected[8192];
    static char actual[8192];
    check_cond(state, harness_load("fixtures/schematic/contacts/nets.txt",
                                   expected, sizeof expected), "nets of KiCad");
    (void)memset(&harness.error, 0, sizeof harness.error);
    int lines = list_nets(directory, "contacts");
    for (int i = 0; i < lines; ++i) {
        size_t used = strlen(actual);
        size_t length = strlen(net_lines[i]);
        if (used + length + 2U <= sizeof actual) {
            (void)memcpy(&actual[used], net_lines[i], length);
            (void)memcpy(&actual[used + length], "\n", 2U);
        }
    }
    check_text(state, actual, expected, "nets of KiCad");
}

static int print_nets(char *directory, const char *name)
{
    int lines = list_nets(directory, name);
    for (int i = 0; i < lines; ++i) {
        (void)printf("%s\n", net_lines[i]);
    }
    return lines < 0 ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--nets") == 0) {
        return print_nets(argv[2], argv[3]);
    }
    TestState state = {0, 0};
    check_cond(&state, save_files("dual-switch.plan.json", "dual-switch.json"),
               "generated files");
    test_changes(&state);
    test_one_difference(&state);
    test_damage(&state);
    test_each_element(&state);
    test_truncated(&state);
    test_identifiers(&state);
    test_contacts(&state);
    test_kicad_nets(&state);
    if (state.failures == 0) {
        (void)printf("PASS %d checks\n", state.checks);
        return 0;
    }
    (void)fprintf(stderr, "FAIL %d of %d checks\n", state.failures,
                  state.checks);
    return 1;
}
