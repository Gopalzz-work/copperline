#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/finding_state.h"
#include "../src/net_members.h"
#include "../src/snapshot_compare.h"
#include "../src/text.h"

/* A property of the findings, with random small projects. Each project has faults,
 * and one random change makes the next project. This file finds the faulty objects
 * itself, from the numbers of the model and not from the sheet files. KiCad names
 * only one of the faulty objects of a net, so the test takes one at random. If
 * the faulty objects of a rule are not the same after the change, the comparison
 * must give a new or a fixed finding of this rule.
 *
 *   copperline-net-property-tests [FIRST [COUNT]]       run these seeds
 *   copperline-net-property-tests --write DIR SEED      write both projects
 *
 * A failure prints its seed. The case installed_property_real_kicad runs some of
 * the seeds with KiCad. */
enum { MAX_OBJECTS = 40, MAX_FAULTS = 160, PAGES = 3, TEXT_CAP = 65536,
       DEFAULT_COUNT = 400, NO_NET = -1, OPERATIONS = 5 };

typedef enum { PART = 0, WIRE, LABEL, GLOBAL, MARK, KINDS } Kind;

/* The types of a pin. */
enum { INPUT = 0, OUTPUT = 1, PASSIVE = 2, TYPES = 3 };

/* name is a type for a part. The last names have a text variable: V is N0, and W
 * is G0. */
enum { NAMES = 3, VARIABLE = 3 };

typedef struct {
    Kind kind;
    unsigned id;
    unsigned name;
    int x;
    int y;
    int x2;
    int y2;
} Object;

/* The first page is the root sheet. The third one is a copy of the file of the
 * second one with the same UUIDs. */
typedef struct {
    Object objects[MAX_OBJECTS];
    size_t count;
    bool used;
} Page;

typedef struct {
    Page pages[PAGES];
} Model;

typedef enum { LABEL_OPEN = 0, NOT_DRIVEN, CONFLICT, MARK_OPEN, MARK_USED,
               END_OPEN, PIN_OPEN, RULES } Fault;

/* net is the net on all sheets, and home the part of it on the page. */
typedef struct {
    Fault rule;
    size_t page;
    size_t object;
    int end;
    int net;
    int home;
} Faulty;

typedef struct {
    Faulty items[MAX_FAULTS];
    size_t count;
    int nets[PAGES][MAX_OBJECTS];
    int homes[PAGES][MAX_OBJECTS];
} Faults;

static uint64_t state; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRvMap map; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetMembers members; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetPlaces places; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpFindingStates states; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot left; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot right; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCompareWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpComparison result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char sheet[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* The same numbers on each computer. */
static unsigned pick(unsigned count)
{
    state ^= state << 13U;
    state ^= state >> 7U;
    state ^= state << 17U;
    return (unsigned)((state >> 11U) % count);
}

static void start_seed(uint64_t seed)
{
    state = (seed + 1U) * 0x9E3779B97F4A7C15ULL;
    for (unsigned i = 0U; i < 8U; ++i) {
        (void)pick(2U);
    }
}

/* The model */

static Object *add_object(Page *page, Kind kind, int x, int y) // NOLINT(bugprone-easily-swappable-parameters)
{
    static Object spare;
    unsigned id = 1U;
    if (page->count >= (size_t)MAX_OBJECTS) {
        return &spare;
    }
    for (size_t i = 0U; i < page->count; ++i) {
        id = page->objects[i].id >= id ? page->objects[i].id + 1U : id;
    }
    Object *own = &page->objects[page->count];
    page->count++;
    own->kind = kind;
    own->id = id;
    own->name = pick((unsigned)NAMES);
    own->x = x;
    own->y = y;
    own->x2 = x + (kind == WIRE ? 4 : 0);
    own->y2 = y;
    return own;
}

/* One line of wires with random objects at the ends of the wires. */
static void add_row(Page *page, int y)
{
    const unsigned wires = pick(4U);
    for (unsigned i = 0U; i <= wires; ++i) {
        const int x = 10 + (4 * (int)i);
        if (i < wires) {
            (void)add_object(page, WIRE, x, y);
        }
        if (pick(3U) != 0U) {
            (void)add_object(page, PART, x, y);
        }
        if (pick(2U) == 0U) {
            const int shift = i < wires && pick(2U) == 0U ? 2 : 0;
            (void)add_object(page, pick(3U) == 0U ? GLOBAL : LABEL, x + shift,
                             y);
        }
        if (pick(8U) == 0U) {
            (void)add_object(page, MARK, x, y);
        }
    }
}

static void make_model(Model *m)
{
    memset(m, 0, sizeof *m);
    m->pages[0].used = true;
    m->pages[1].used = (bool)(pick(2U) == 0U);
    for (size_t p = 0U; p < 2U; ++p) {
        const unsigned rows = m->pages[p].used ? 1U + pick(3U) : 0U;
        for (unsigned i = 0U; i < rows; ++i) {
            add_row(&m->pages[p], 10 + (6 * (int)i));
        }
        /* The labels of a net that has a fault already. */
        for (unsigned i = 0U; i < rows && pick(3U) != 0U; ++i) {
            (void)add_object(&m->pages[p], pick(3U) == 0U ? GLOBAL : LABEL, 50,
                             10 + (6 * (int)i));
        }
    }
    if (m->pages[1].used && pick(4U) == 0U) {
        m->pages[2] = m->pages[1];
    }
}

static void move(Object *own, int x, int y) // NOLINT(bugprone-easily-swappable-parameters)
{
    own->x += x;
    own->x2 += x;
    own->y += y;
    own->y2 += y;
}

/* One change of the connections. */
static const char *change(Model *m)
{
    static const char *const words[OPERATIONS] = {"add", "remove", "move",
                                                  "rename", "copy a sheet"};
    size_t number = pick(3U);
    while (!m->pages[number].used) {
        number = pick(3U);
    }
    Page *page = &m->pages[number];
    unsigned operation = pick((unsigned)OPERATIONS);
    operation = page->count == 0U ? 0U : operation;
    Object *own = &page->objects[pick(page->count == 0U ? 1U
                                          : (unsigned)page->count)];
    if (operation == 4U && m->pages[1].used && !m->pages[2].used) {
        m->pages[2] = m->pages[1];
    } else if (operation == 0U || operation == 4U) {
        const bool near = (bool)(page->count > 0U && pick(4U) != 0U);
        const int x = near ? own->x : 40;
        const int y = near ? own->y : 10 + (2 * (int)pick(10U));
        (void)add_object(page, (Kind)pick((unsigned)KINDS), x, y);
        operation = 0U;
    } else if (operation == 1U) {
        page->count--;
        *own = page->objects[page->count];
    } else if (operation == 2U) {
        move(own, 4 * (int)pick(3U), pick(2U) == 0U ? 2 : 6);
    } else {
        own->name = own->kind == LABEL || own->kind == GLOBAL
            ? pick((unsigned)NAMES + 1U) : (own->name + 1U) % (unsigned)TYPES;
    }
    return words[operation];
}

/* One change, and two or three for some seeds: a second change can repair the fault
 * that KiCad names. The word is that of the last change. */
static const char *change_some(Model *m)
{
    const unsigned count = pick(3U) == 0U ? 2U + pick(2U) : 1U;
    const char *word = "";
    for (unsigned i = 0U; i < count; ++i) {
        word = change(m);
    }
    return word;
}

static bool has_doubt(const Model *m)
{
    bool found = m->pages[2].used;
    for (size_t p = 0U; p < (size_t)PAGES; ++p) {
        for (size_t i = 0U; i < m->pages[p].count; ++i) {
            const Object *own = &m->pages[p].objects[i];
            found = (bool)(found || (own->kind != PART
                                     && own->name == (unsigned)VARIABLE));
        }
    }
    return found;
}

/* The faulty objects, by the rules of KiCad */

static bool is_end(const Object *own, int x, int y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)((own->x == x && own->y == y)
                  || (own->x2 == x && own->y2 == y));
}

/* A label connects to each place of a wire, and the others only to its ends. */
static bool touches(const Object *a, const Object *b)
{
    const Object *wire = a->kind == WIRE ? a : b;
    const Object *other = a->kind == WIRE ? b : a;
    if (is_end(a, b->x, b->y) || is_end(a, b->x2, b->y2)) {
        return true;
    }
    return (bool)(wire->kind == WIRE
                  && (other->kind == LABEL || other->kind == GLOBAL)
                  && other->y == wire->y && other->x > wire->x
                  && other->x < wire->x2);
}

static unsigned resolved(const Object *own)
{
    return own->name == (unsigned)VARIABLE ? 0U : own->name;
}

static bool connected(const Model *m, const size_t a[2], const size_t b[2])
{
    const Object *one = &m->pages[a[0]].objects[a[1]];
    const Object *two = &m->pages[b[0]].objects[b[1]];
    if (a[0] == b[0] && touches(one, two)) {
        return true;
    }
    return (bool)(one->kind == two->kind && resolved(one) == resolved(two)
                  && (one->kind == GLOBAL
                      || (one->kind == LABEL && a[0] == b[0])));
}

/* Give each object the smallest number of its net, until nothing changes. home
 * follows only the objects of one page. */
static void find_nets(const Model *m, int nets[PAGES][MAX_OBJECTS], bool home)
{
    bool again = true;
    for (size_t p = 0U; p < (size_t)PAGES; ++p) {
        for (size_t i = 0U; i < (size_t)MAX_OBJECTS; ++i) {
            nets[p][i] = (int)((p * (size_t)MAX_OBJECTS) + i);
        }
    }
    while (again) {
        again = false;
        for (size_t n = 0U; n < (size_t)(PAGES * MAX_OBJECTS * PAGES
                                         * MAX_OBJECTS); ++n) {
            const size_t left_node = n / (size_t)(PAGES * MAX_OBJECTS);
            const size_t right_node = n % (size_t)(PAGES * MAX_OBJECTS);
            const size_t a[2] = {left_node / (size_t)MAX_OBJECTS,
                                 left_node % (size_t)MAX_OBJECTS};
            const size_t b[2] = {right_node / (size_t)MAX_OBJECTS,
                                 right_node % (size_t)MAX_OBJECTS};
            if (a[1] < m->pages[a[0]].count && b[1] < m->pages[b[0]].count
                && nets[a[0]][a[1]] < nets[b[0]][b[1]]
                && (!home || a[0] == b[0])
                && connected(m, a, b)) {
                nets[b[0]][b[1]] = nets[a[0]][a[1]];
                again = true;
            }
        }
    }
}

static void add_fault(Faults *f, Fault rule, size_t page, size_t object, // NOLINT(bugprone-easily-swappable-parameters)
                      int end)
{
    if (f->count < (size_t)MAX_FAULTS) {
        const Faulty own = {rule, page, object, end, f->nets[page][object],
                            f->homes[page][object]};
        f->items[f->count] = own;
        f->count++;
    }
}

/* The number of parts with this type on the net, or of all parts. */
static unsigned count_parts(const Model *m, const Faults *f, int net,
                            unsigned type)
{
    unsigned count = 0U;
    for (size_t p = 0U; p < (size_t)PAGES; ++p) {
        for (size_t i = 0U; i < m->pages[p].count; ++i) {
            const Object *own = &m->pages[p].objects[i];
            count += f->nets[p][i] == net && own->kind == PART
                && (type == (unsigned)TYPES || own->name == type) ? 1U : 0U;
        }
    }
    return count;
}

/* The objects of these kinds at one end of the object. */
static unsigned count_at(const Page *page, size_t object, bool second, // NOLINT(bugprone-easily-swappable-parameters)
                         unsigned kinds)
{
    const Object *own = &page->objects[object];
    Object place = *own;
    unsigned count = 0U;
    place.x = second ? own->x2 : own->x;
    place.y = second ? own->y2 : own->y;
    place.x2 = place.x;
    place.y2 = place.y;
    place.kind = own->kind == WIRE ? MARK : own->kind;
    for (size_t i = 0U; i < page->count; ++i) {
        count += i != object && ((1U << (unsigned)page->objects[i].kind) & kinds)
                     != 0U && touches(&place, &page->objects[i]) ? 1U : 0U;
    }
    return count;
}

static void find_part_faults(const Model *m, Faults *f, size_t p, size_t i) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Object *own = &m->pages[p].objects[i];
    const int net = f->nets[p][i];
    const unsigned others = (1U << (unsigned)KINDS) - 1U;
    const unsigned outputs = count_parts(m, f, net, (unsigned)OUTPUT);
    if (count_at(&m->pages[p], i, false, others) == 0U) {
        add_fault(f, PIN_OPEN, p, i, 0);
    } else if (own->name == (unsigned)INPUT && outputs == 0U
               && count_parts(m, f, net, (unsigned)PASSIVE) == 0U) {
        add_fault(f, NOT_DRIVEN, p, i, 0);
    }
    if (own->name == (unsigned)OUTPUT && outputs > 1U) {
        add_fault(f, CONFLICT, p, i, 0);
    }
}

static void find_faults(const Model *m, Faults *f)
{
    const unsigned live = (1U << (unsigned)WIRE) | (1U << (unsigned)PART);
    const unsigned part = 1U << (unsigned)PART;
    const unsigned others = (1U << (unsigned)KINDS) - 1U;
    f->count = 0U;
    find_nets(m, f->nets, false);
    find_nets(m, f->homes, true);
    for (size_t n = 0U; n < (size_t)(PAGES * MAX_OBJECTS); ++n) {
        const size_t p = n / (size_t)MAX_OBJECTS;
        const size_t i = n % (size_t)MAX_OBJECTS;
        const Page *page = &m->pages[p];
        if (i >= page->count) {
            continue;
        }
        const Kind kind = page->objects[i].kind;
        const unsigned pins = count_at(page, i, false, part);
        if (kind == PART) {
            find_part_faults(m, f, p, i);
        } else if (kind == MARK && pins == 0U) {
            add_fault(f, MARK_OPEN, p, i, 0);
        } else if (kind == MARK
                   && count_parts(m, f, f->nets[p][i], (unsigned)TYPES) > 1U) {
            add_fault(f, MARK_USED, p, i, 0);
        } else if (kind == WIRE) {
            for (int end = 0; end < 2; ++end) {
                if (count_at(page, i, (bool)(end == 1), others) == 0U) {
                    add_fault(f, END_OPEN, p, i, end);
                }
            }
        } else if (kind != MARK && count_at(page, i, false, live) == 0U) {
            add_fault(f, LABEL_OPEN, p, i, 0);
        }
    }
}

static bool has_fault(const Model *m, const Faults *f, const Model *other,
                      const Faulty *fault)
{
    const unsigned id = other->pages[fault->page].objects[fault->object].id;
    for (size_t i = 0U; i < f->count; ++i) {
        const Faulty *own = &f->items[i];
        if (own->rule == fault->rule && own->page == fault->page
            && own->end == fault->end
            && m->pages[own->page].objects[own->object].id == id) {
            return true;
        }
    }
    return false;
}

/* True for a rule with a faulty object that only one of the projects has. */
static void find_changed(const Model *a, const Faults *fa, const Model *b, // NOLINT(bugprone-easily-swappable-parameters)
                         const Faults *fb, bool changed[RULES])
{
    for (size_t i = 0U; i < (size_t)RULES; ++i) {
        changed[i] = false;
    }
    for (size_t i = 0U; i < fa->count; ++i) {
        const Faulty *own = &fa->items[i];
        changed[own->rule] = (bool)(changed[own->rule]
                                    || !has_fault(b, fb, a, own));
    }
    for (size_t i = 0U; i < fb->count; ++i) {
        const Faulty *own = &fb->items[i];
        changed[own->rule] = (bool)(changed[own->rule]
                                    || !has_fault(a, fa, b, own));
    }
}

/* The sheet files */

#define ROOT "a0000000-0000-4000-8000-000000000001"
#define FONT "(effects (font (size 1.27 1.27)))"
#define PIN(name, type) "(symbol \"" name "\" (in_bom yes) (on_board yes)" \
    " (property \"Reference\" \"U\" (at 0 0 0) " FONT ")" \
    " (property \"Value\" \"" name "\" (at 0 0 0) " FONT ")" \
    " (symbol \"" name "_1_1\" (pin " type " line (at 0 0 0) (length 0)" \
    " (name \"A\" " FONT ") (number \"1\" " FONT "))))\n"

static const char *const files[PAGES] = {"p.kicad_sch", "one.kicad_sch",
                                         "two.kicad_sch"};
static const char *const paths[PAGES] = {"/" ROOT,
    "/" ROOT "/b0000000-0000-4000-8000-000000000001",
    "/" ROOT "/b0000000-0000-4000-8000-000000000002"};

static void put(size_t *used, const char *text)
{
    const size_t length = strlen(text);
    if (*used + length + 1U > sizeof sheet) {
        (void)fputs("The sheet is too large.\n", stderr);
        abort();
    }
    memcpy(&sheet[*used], text, length + 1U);
    *used += length;
}

/* A length in millimetres. One step of the model is 100 mils. */
static void place(char out[32], int x, int y) // NOLINT(bugprone-easily-swappable-parameters)
{
    (void)snprintf(out, 32U, "%d.%02d %d.%02d", x * 254 / 100, x * 254 % 100,
                   y * 254 / 100, y * 254 % 100);
}

/* The copy of a sheet has the UUIDs of its file. */
static void write_uuid(char out[48], const Object *own, size_t page)
{
    (void)snprintf(out, 48U, "%c%07u-0000-4000-8000-%012u",
                   "cdeea"[own->kind], own->id, page == 0U ? 1U : 2U);
}

static void write_name(char out[16], const Object *own)
{
    const bool global = (bool)(own->kind == GLOBAL);
    if (own->name == (unsigned)VARIABLE) {
        (void)snprintf(out, 16U, "%s", global ? "${W}" : "${V}");
    } else {
        (void)snprintf(out, 16U, "%c%u", global ? 'G' : 'N', own->name);
    }
}

static void write_part(const Object *own, size_t page, const char *at, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *uuid, char line[1024])
{
    static const char *const names[TYPES] = {"IN", "OUT", "PAS"};
    const char *name = names[own->name % (unsigned)TYPES];
    (void)snprintf(line, 1024U, "(symbol (lib_name \"%s\") (lib_id \"X:%s\")"
        " (at %s 0) (unit 1) (uuid \"%s\") (property \"Reference\" \"U%u\""
        " (at %s 0) " FONT ") (property \"Value\" \"%s\" (at %s 0) " FONT ")"
        " (pin \"1\" (uuid \"f%s\")) (instances (project \"p\" (path \"%s\""
        " (reference \"U%u\") (unit 1)))))\n", name, name, at, uuid,
        (unsigned)((page * 100U) + own->id), at, name, at, &uuid[1],
        paths[page], (unsigned)((page * 100U) + own->id));
}

static void write_object(const Object *own, size_t page, size_t *used)
{
    char line[1024];
    char at[32];
    char to[32];
    char uuid[48];
    char name[16];
    place(at, own->x, own->y);
    place(to, own->x2, own->y2);
    write_uuid(uuid, own, page);
    write_name(name, own);
    if (own->kind == PART) {
        write_part(own, page, at, uuid, line);
    } else if (own->kind == WIRE) {
        (void)snprintf(line, sizeof line, "(wire (pts (xy %s) (xy %s)) (stroke"
            " (width 0) (type default)) (uuid \"%s\"))\n", at, to, uuid);
    } else if (own->kind == MARK) {
        (void)snprintf(line, sizeof line, "(no_connect (at %s) (uuid \"%s\"))\n",
                       at, uuid);
    } else {
        (void)snprintf(line, sizeof line, "(%s \"%s\"%s (at %s 0) " FONT
            " (uuid \"%s\"))\n", own->kind == LABEL ? "label" : "global_label",
            name, own->kind == LABEL ? "" : " (shape input)", at, uuid);
    }
    put(used, line);
}

static void write_child(size_t page, size_t *used)
{
    char line[1024];
    (void)snprintf(line, sizeof line, "(sheet (at %zu 200) (size 25.4 25.4)"
        " (uuid \"%s\") (property \"Sheetname\" \"S%zu\" (at 0 0 0) " FONT ")"
        " (property \"Sheetfile\" \"%s\" (at 0 0 0) " FONT ") (instances"
        " (project \"p\" (path \"/" ROOT "\" (page \"%zu\")))))\n", page * 50U,
        &strrchr(paths[page], '/')[1], page, files[page], page + 1U);
    put(used, line);
}

static void write_page(const Model *m, size_t page)
{
    char line[256];
    size_t used = 0U;
    (void)snprintf(line, sizeof line, "(kicad_sch (version 20260306)"
        " (generator \"eeschema\") (generator_version \"10.0\") (uuid"
        " \"a0000000-0000-4000-8000-00000000000%c\") (paper \"A3\")\n"
        "(lib_symbols ", page == 0U ? '1' : '2');
    put(&used, line);
    put(&used, PIN("IN", "input") PIN("OUT", "output") PIN("PAS", "passive")
        ")\n");
    for (size_t i = 0U; i < m->pages[page].count; ++i) {
        write_object(&m->pages[page].objects[i], page, &used);
    }
    for (size_t i = 1U; i < (size_t)PAGES && page == 0U; ++i) {
        if (m->pages[i].used) {
            write_child(i, &used);
        }
    }
    put(&used, page == 0U ? "(sheet_instances (path \"/\" (page \"1\"))))\n"
                          : ")\n");
}

/* The answer of KiCad */

static const char *const rules[RULES] = {"label_dangling", "pin_not_driven",
    "pin_to_pin", "no_connect_dangling", "no_connect_connected",
    "unconnected_wire_endpoint", "pin_not_connected"};

static void add_finding(CpSnapshot *s, const Model *m, const Faulty *fault)
{
    const Object *own = &m->pages[fault->page].objects[fault->object];
    CpSnapFinding *finding = cp_snap_add_finding(s);
    CpSnapItem *item = cp_snap_add_item(s);
    char text[64];
    char uuid[48];
    if (finding == NULL || item == NULL) {
        return;
    }
    const bool root = (bool)(fault->rule == LABEL_OPEN
                             || fault->rule == END_OPEN);
    (void)snprintf(text, sizeof text, "Symbol U%u Pin 1 [A, Input, Line]",
                   (unsigned)((fault->page * 100U) + own->id));
    write_uuid(uuid, own, fault->page);
    finding->rule = cp_snap_store(s, rules[fault->rule]);
    finding->severity = cp_snap_store(s, "error");
    finding->sheet = cp_snap_store(s, paths[root ? 0U : fault->page]);
    finding->text = cp_snap_store(s, "KiCad");
    item->uuid = own->kind == PART ? 0U : cp_snap_store(s, uuid);
    item->text = cp_snap_store(s, own->kind == PART ? text : "Object");
    item->x = (int64_t)own->x * 2540000;
    item->y = (int64_t)own->y * 2540000;
}

/* KiCad gives one finding for a rule and a net, but one for each open pin and
 * each open end of a wire. The rules of the labels are for one sheet. */
static bool is_group(const Faulty *a, const Faulty *b)
{
    if (a->rule == END_OPEN || a->rule == PIN_OPEN) {
        return (bool)(a == b);
    }
    const bool wide = (bool)(a->rule == NOT_DRIVEN || a->rule == CONFLICT
                             || a->rule == MARK_USED);
    return (bool)(a->rule == b->rule
                  && (wide ? a->net == b->net : a->home == b->home));
}

/* KiCad sorts the pins of a net by their sheets, so the finding is always on the
 * first sheet with a faulty object. */
static void add_findings(CpSnapshot *s, const Model *m, const Faults *f)
{
    for (size_t i = 0U; i < f->count; ++i) {
        size_t choices[MAX_FAULTS];
        size_t count = 0U;
        bool first = true;
        for (size_t k = 0U; k < f->count; ++k) {
            if (is_group(&f->items[i], &f->items[k])) {
                first = (bool)(first && k >= i);
                choices[count] = k;
                count += f->items[k].page == f->items[i].page ? 1U : 0U;
            }
        }
        if (first && count > 0U) {
            add_finding(s, m, &f->items[choices[pick((unsigned)count)]]);
        }
    }
}

/* The netlist of KiCad has each part with its net. */
static void add_netlist(CpSnapshot *s, const Model *m, const Faults *f)
{
    int last = NO_NET;
    for (int net = 0; net < PAGES * MAX_OBJECTS; ++net) {
        for (size_t n = 0U; n < (size_t)(PAGES * MAX_OBJECTS); ++n) {
            const size_t p = n / (size_t)MAX_OBJECTS;
            const size_t i = n % (size_t)MAX_OBJECTS;
            char text[32];
            if (i >= m->pages[p].count || f->nets[p][i] != net
                || m->pages[p].objects[i].kind != PART) {
                continue;
            }
            if (last != net) {
                (void)snprintf(text, sizeof text, "Net-(%d)", net);
                cp_snap_add_net(s)->name = cp_snap_store(s, text);
                last = net;
            }
            (void)snprintf(text, sizeof text, "U%u",
                (unsigned)((p * 100U) + m->pages[p].objects[i].id));
            cp_snap_add_component(s)->reference = cp_snap_store(s, text);
            CpSnapPin *pin = cp_snap_add_pin(s);
            pin->component = s->component_count - 1U;
            pin->net = s->net_count - 1U;
            pin->number = cp_snap_store(s, "1");
        }
    }
}

static void read_pages(CpSnapshot *s, const Model *m, bool second)
{
    for (size_t p = 0U; p < (size_t)PAGES; ++p) {
        const CpNetSheet own = {s, &map, NULL, &places, 0U};
        if (!m->pages[p].used) {
            continue;
        }
        write_page(m, p);
        if (!second) {
            cp_findings_text(&states, files[p], sheet, strlen(sheet));
        }
        if (cp_rv_names_read(&map, sheet, strlen(sheet)) != CP_KLIB_OK) {
            (void)fputs("The sheet cannot be read.\n", stderr);
            abort();
        }
        cp_net_read_places(&own);
        if (cp_members_need(&members, s, files[p], second)) {
            cp_members_sheet(&members, &own, files[p], second);
        }
        cp_findings_read(&states, &own, files[p], second);
    }
}

/* What the command makes from the answer of KiCad. */
static void settle(CpSnapshot *s, const Model *m, const Faults *f, bool netlist)
{
    cp_snap_reset(s);
    s->has_findings = true;
    for (size_t p = 0U; p < (size_t)PAGES; ++p) {
        if (m->pages[p].used) {
            CpSnapSheet *own = cp_snap_add_sheet(s);
            own->path = cp_snap_store(s, paths[p]);
            own->name = own->path;
            own->file = cp_snap_store(s, files[p]);
        }
    }
    add_findings(s, m, f);
    if (netlist) {
        add_netlist(s, m, f);
    }
    cp_members_start(&members, s);
    cp_findings_start(&states, s);
    read_pages(s, m, false);
    cp_members_join(&members, s);
    cp_findings_join(&states, s);
    read_pages(s, m, true);
    cp_findings_finish(&states, s);
    cp_members_finish(&members, s);
    cp_findings_explain(s, sheet, sizeof sheet);
    cp_order_findings(s, &work);
}

/* The number of new and fixed findings. The rule can be NULL for all rules. */
static size_t compare(const char *rule)
{
    size_t count = 0U;
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    cp_compare_findings(&left, &right, &work, &result);
    for (size_t i = 0U; i < result.stored; ++i) {
        count += rule == NULL || cp_text_is(result.items[i].subject, rule)
            ? 1U : 0U;
    }
    return count;
}

static bool report(uint64_t seed, const char *word, const char *problem) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(fprintf(stderr, "FAIL seed %llu, %s: %s\n",
                          (unsigned long long)seed, word, problem) < 0);
}

/* The net of each fault moves as a whole. */
static void move_all(Model *m)
{
    for (size_t p = 0U; p < (size_t)PAGES; ++p) {
        for (size_t i = 0U; i < m->pages[p].count; ++i) {
            move(&m->pages[p].objects[i], 6, 8);
        }
    }
}

static bool run_seed(uint64_t seed, size_t *changed)
{
    static Model before;
    static Model after;
    static Faults old_faults;
    static Faults new_faults;
    bool rule_changed[RULES];
    start_seed(seed);
    make_model(&before);
    after = before;
    const char *word = change_some(&after);
    const bool netlist = (bool)(pick(2U) == 0U);
    find_faults(&before, &old_faults);
    find_faults(&after, &new_faults);
    settle(&left, &before, &old_faults, netlist);
    settle(&right, &after, &new_faults, netlist);
    find_changed(&before, &old_faults, &after, &new_faults, rule_changed);
    for (size_t i = 0U; i < (size_t)RULES; ++i) {
        *changed += rule_changed[i] ? 1U : 0U;
        if (rule_changed[i] && compare(rules[i]) == 0U) {
            return report(seed, word, rules[i]);
        }
    }
    /* KiCad can name another object of the same files. */
    settle(&right, &before, &old_faults, netlist);
    if (!has_doubt(&before) && compare(NULL) != 0U) {
        return report(seed, "the same project", result.items[0].subject);
    }
    after = before;
    move_all(&after);
    find_faults(&after, &new_faults);
    settle(&right, &after, &new_faults, netlist);
    if (!has_doubt(&before) && compare(NULL) != 0U) {
        return report(seed, "the project moves", result.items[0].subject);
    }
    return true;
}

/* Projects for KiCad */

static bool write_text(const char *directory, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *text)
{
    char path[1024];
    const int length = snprintf(path, sizeof path, "%s-%s", directory, name);
    FILE *out = length > 0 && (size_t)length < sizeof path
        ? fopen(path, "wb") : NULL;
    if (out == NULL) {
        return false;
    }
    const bool good = (bool)(fputs(text, out) >= 0);
    return (bool)(fclose(out) == 0 && good);
}

/* The files are DIR/before-p.kicad_sch and so on, because this program makes no
 * directory. */
static bool write_model(const char *directory, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                        const Model *m)
{
    char prefix[1024];
    bool good = (bool)(snprintf(prefix, sizeof prefix, "%s/%s", directory,
                                name) > 0);
    for (size_t p = 0U; p < (size_t)PAGES && good; ++p) {
        if (m->pages[p].used) {
            write_page(m, p);
            good = write_text(prefix, files[p], sheet);
        }
    }
    return good;
}

static int write_seed(const char *directory, uint64_t seed)
{
    static Model before;
    static Model after;
    static Faults old_faults;
    static Faults new_faults;
    bool changed[RULES];
    bool any = false;
    start_seed(seed);
    make_model(&before);
    after = before;
    (void)change_some(&after);
    find_faults(&before, &old_faults);
    find_faults(&after, &new_faults);
    find_changed(&before, &old_faults, &after, &new_faults, changed);
    for (size_t i = 0U; i < (size_t)RULES; ++i) {
        any = (bool)(any || changed[i]);
    }
    if (!write_model(directory, "before", &before)
        || !write_model(directory, "after", &after)) {
        return 1;
    }
    return puts(any ? "changed" : "same") < 0 ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--write") == 0) {
        return write_seed(argv[2], strtoull(argv[3], NULL, 10));
    }
    const uint64_t first = argc > 1 ? strtoull(argv[1], NULL, 10) : 1U;
    const uint64_t count = argc > 2 ? strtoull(argv[2], NULL, 10)
                                    : (uint64_t)DEFAULT_COUNT;
    size_t failures = 0U;
    size_t changed = 0U;
    for (uint64_t i = 0U; i < count; ++i) {
        failures += run_seed(first + i, &changed) ? 0U : 1U;
    }
    /* A test without a change of the faults says nothing. */
    if (failures != 0U || changed == 0U) {
        return 1;
    }
    return printf("PASS net property: %zu of %llu changes of the faults\n",
                  changed, (unsigned long long)count) < 0 ? 1 : 0;
}
