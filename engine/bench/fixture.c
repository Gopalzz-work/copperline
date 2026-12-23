/* Write the synthetic projects of the benchmark. The output depends only on the
 * name of the size, so fixtures/benchmark can state the hash of each file. This
 * program shares no code with the engine: the engine reads what another writer
 * wrote. It is a test program and is not installed. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    PATH_CAP = 1024,
    NAME_CAP = 64,
    /* All lengths are in steps of 0.01 mm, on the grid of 1.27 mm. */
    GRID = 127,
    PIN_REACH = 381,
    PORTS = 10,
    CHAIN = 25,
    DEVICES = 12,
    DEVICE_PINS = 12,
    PASSIVES = 33,
    LOCAL_NETS = 36
};

/* Sheets of one size. The last two child sheets use one file, so the project
 * has two repeated blocks. Each child sheet has 71 parts, 268 connected pins
 * and 60 nets of its own. */
typedef struct {
    const char *name;
    int children;
    int spare_nets;
    int connectors;
    int small_connectors;
    int small_pins;
    int large_pins;
    const char *root_paper;
} Size;

static const Size sizes[] = {
    /* 500 parts, 2,000 connected pins and 500 nets on 8 sheets. */
    {"panel", 7, 6, 3, 2, 40, 44, "A2"},
    /* 1,924 parts, 7,516 pins and 1,900 nets on 28 sheets: near the limit of
     * 2,048 placed units. */
    {"stress", 27, 6, 7, 7, 40, 40, "A0"},
    /* 5,000 parts, 20,000 pins and 5,000 nets on 71 sheets: above the limits.
     * The engine must refuse it. */
    {"tenfold", 70, 96, 30, 26, 40, 50, "A0"}
};

typedef struct {
    FILE *out;
    const Size *size;
    unsigned file;
    unsigned next;
    bool failed;
} Writer;

static void put(Writer *w, const char *text)
{
    if (fputs(text, w->out) == EOF) {
        w->failed = true;
    }
}

static void put_int(Writer *w, int value)
{
    if (fprintf(w->out, "%d", value) < 0) {
        w->failed = true;
    }
}

/* A length in millimetres without zeros at its end. */
static void put_length(Writer *w, int value)
{
    const int size = value < 0 ? -value : value;
    const int rest = size % 100;
    put(w, value < 0 ? "-" : "");
    put_int(w, size / 100);
    if (rest != 0) {
        put(w, ".");
        put_int(w, rest / 10);
        if (rest % 10 != 0) {
            put_int(w, rest % 10);
        }
    }
}

static void put_at(Writer *w, const char *word, int x, int y)
{
    put(w, "(");
    put(w, word);
    put(w, " ");
    put_length(w, x);
    put(w, " ");
    put_length(w, y);
}

static void put_uuid(Writer *w, unsigned file, unsigned number)
{
    if (fprintf(w->out, "%08x-0000-4000-8000-%012x", file, number) < 0) {
        w->failed = true;
    }
}

static void put_new_uuid(Writer *w, const char *indent)
{
    put(w, indent);
    put(w, "(uuid \"");
    put_uuid(w, w->file, w->next);
    put(w, "\")\n");
    w->next++;
}

static void put_font(Writer *w, const char *indent, const char *justify)
{
    put(w, indent);
    put(w, "(effects\n");
    put(w, indent);
    put(w, "\t(font\n");
    put(w, indent);
    put(w, "\t\t(size 1.27 1.27)\n");
    put(w, indent);
    put(w, "\t)\n");
    if (justify != NULL) {
        put(w, indent);
        put(w, "\t(justify ");
        put(w, justify);
        put(w, ")\n");
    }
    put(w, indent);
    put(w, ")\n");
}

typedef struct {
    const char *name;
    const char *value;
    int x;
    int y;
    bool visible;
} Field;

static void put_field(Writer *w, const char *indent, const Field *f)
{
    char deeper[8] = {0};
    (void)snprintf(deeper, sizeof deeper, "%s\t", indent);
    put(w, indent);
    put(w, "(property \"");
    put(w, f->name);
    put(w, "\" \"");
    put(w, f->value);
    put(w, "\"\n");
    put(w, deeper);
    put_at(w, "at", f->x, f->y);
    put(w, " 0)\n");
    if (!f->visible) {
        put(w, deeper);
        put(w, "(hide yes)\n");
    }
    put(w, deeper);
    put(w, "(show_name no)\n");
    put(w, deeper);
    put(w, "(do_not_autoplace no)\n");
    put_font(w, deeper, f->visible ? "left" : NULL);
    put(w, indent);
    put(w, ")\n");
}

/* Definitions of the symbols */

typedef struct {
    int number;
    int x;
    int y;
    int angle;
} Pin;

static void put_pin(Writer *w, const Pin *pin)
{
    put(w, "\t\t\t\t(pin passive line\n\t\t\t\t\t");
    put_at(w, "at", pin->x, pin->y);
    put(w, " ");
    put_int(w, pin->angle);
    put(w, ")\n\t\t\t\t\t(length 1.27)\n\t\t\t\t\t(name \"P");
    put_int(w, pin->number);
    put(w, "\"\n");
    put_font(w, "\t\t\t\t\t\t", NULL);
    put(w, "\t\t\t\t\t)\n\t\t\t\t\t(number \"");
    put_int(w, pin->number);
    put(w, "\"\n");
    put_font(w, "\t\t\t\t\t\t", NULL);
    put(w, "\t\t\t\t\t)\n\t\t\t\t)\n");
}

static void put_definition_start(Writer *w, const char *name,
                                 const char *prefix)
{
    const Field fields[] = {
        {"Reference", prefix, 0, 0, false}, {"Value", name, 0, 0, false},
        {"Footprint", "", 0, 0, false}, {"Datasheet", "", 0, 0, false},
        {"Description", "Synthetic benchmark part", 0, 0, false}};
    put(w, "\t\t(symbol \"Bench:");
    put(w, name);
    put(w, "\"\n\t\t\t(pin_numbers\n\t\t\t\t(hide yes)\n\t\t\t)\n"
           "\t\t\t(pin_names\n\t\t\t\t(offset 0)\n\t\t\t\t(hide yes)\n\t\t\t)\n"
           "\t\t\t(exclude_from_sim no)\n\t\t\t(in_bom yes)\n"
           "\t\t\t(on_board yes)\n\t\t\t(in_pos_files yes)\n"
           "\t\t\t(duplicate_pin_numbers_are_jumpers no)\n");
    for (size_t i = 0U; i < sizeof fields / sizeof fields[0]; ++i) {
        put_field(w, "\t\t\t", &fields[i]);
    }
}

static void put_unit_start(Writer *w, const char *name, int unit)
{
    put(w, "\t\t\t(symbol \"");
    put(w, name);
    put(w, "_");
    put_int(w, unit);
    put(w, "_1\"\n");
}

static void put_body(Writer *w, int x, int y)
{
    put(w, "\t\t\t\t(rectangle\n\t\t\t\t\t");
    put_at(w, "start", -x, y);
    put(w, ")\n\t\t\t\t\t");
    put_at(w, "end", x, -y);
    put(w, ")\n\t\t\t\t\t(stroke\n\t\t\t\t\t\t(width 0.254)\n"
           "\t\t\t\t\t\t(type default)\n\t\t\t\t\t)\n"
           "\t\t\t\t\t(fill\n\t\t\t\t\t\t(type none)\n\t\t\t\t\t)\n"
           "\t\t\t\t)\n");
}

static void put_definition_end(Writer *w)
{
    put(w, "\t\t\t(embedded_fonts no)\n\t\t)\n");
}

/* A part with two vertical pins. */
static void put_passive(Writer *w, const char *name)
{
    const Pin pins[] = {{1, 0, PIN_REACH, 270}, {2, 0, -PIN_REACH, 90}};
    put_definition_start(w, name, name);
    put_unit_start(w, name, 1);
    put_body(w, 102, 254);
    put_pin(w, &pins[0]);
    put_pin(w, &pins[1]);
    put(w, "\t\t\t)\n");
    put_definition_end(w);
}

/* Pin i of a part with equal columns at both sides. */
static Pin side_pin(int count, int i)
{
    const int half = count / 2;
    const int row = i < half ? i : i - half;
    const Pin pin = {i + 1, i < half ? -8 * GRID : 8 * GRID,
                     (half / 2 - row) * 2 * GRID, i < half ? 0 : 180};
    return pin;
}

static void put_block(Writer *w, const char *name, const char *prefix,
                      int count)
{
    put_definition_start(w, name, prefix);
    put_unit_start(w, name, 1);
    put_body(w, 7 * GRID, (count / 4 + 1) * 2 * GRID);
    for (int i = 0; i < count; ++i) {
        const Pin pin = side_pin(count, i);
        put_pin(w, &pin);
    }
    put(w, "\t\t\t)\n");
    put_definition_end(w);
}

/* The three units of the amplifier: two channels and the supply. Number 0 is no
 * pin. */
static const Pin amplifier[3][3] = {
    {{3, -8 * GRID, 2 * GRID, 0}, {2, -8 * GRID, -2 * GRID, 0},
     {1, 8 * GRID, 0, 180}},
    {{5, -8 * GRID, 2 * GRID, 0}, {6, -8 * GRID, -2 * GRID, 0},
     {7, 8 * GRID, 0, 180}},
    {{8, -8 * GRID, 2 * GRID, 0}, {4, -8 * GRID, -2 * GRID, 0},
     {0, 0, 0, 0}}};

static void put_amplifier(Writer *w)
{
    put_definition_start(w, "DUAL", "U");
    for (int unit = 0; unit < 3; ++unit) {
        put_unit_start(w, "DUAL", unit + 1);
        put_body(w, 7 * GRID, 4 * GRID);
        for (int i = 0; i < 3; ++i) {
            if (amplifier[unit][i].number != 0) {
                put_pin(w, &amplifier[unit][i]);
            }
        }
        put(w, "\t\t\t)\n");
    }
    put_definition_end(w);
}

/* Elements of a sheet */

static void put_wire(Writer *w, int x1, int y1, int x2, int y2)
{
    put(w, "\t(wire\n\t\t(pts\n\t\t\t");
    put_at(w, "xy", x1, y1);
    put(w, ") ");
    put_at(w, "xy", x2, y2);
    put(w, ")\n\t\t)\n\t\t(stroke\n\t\t\t(width 0)\n\t\t\t(type default)\n"
           "\t\t)\n");
    put_new_uuid(w, "\t\t");
    put(w, "\t)\n");
}

typedef struct {
    const char *kind;
    const char *name;
    int x;
    int y;
    int angle;
} Label;

static void put_label(Writer *w, const Label *l)
{
    const bool plain = strcmp(l->kind, "label") == 0;
    const bool back = l->angle >= 180;
    put(w, "\t(");
    put(w, l->kind);
    put(w, " \"");
    put(w, l->name);
    put(w, "\"\n");
    if (!plain) {
        put(w, "\t\t(shape passive)\n");
    }
    put(w, "\t\t");
    put_at(w, "at", l->x, l->y);
    put(w, " ");
    put_int(w, l->angle);
    put(w, ")\n");
    if (plain) {
        put_font(w, "\t\t", back ? "right bottom" : "left bottom");
    } else {
        put_font(w, "\t\t", back ? "right" : "left");
    }
    put_new_uuid(w, "\t\t");
    put(w, "\t)\n");
}

/* A wire of two grid steps from a pin, with a label at its end. A name that
 * starts with + or G is a supply on all sheets. */
static void put_stub(Writer *w, const char *name, int x, int y, int angle)
{
    static const int dx[] = {1, 0, -1, 0};
    static const int dy[] = {0, -1, 0, 1};
    const int turn = angle / 90;
    const int x2 = x + dx[turn] * 2 * GRID;
    const int y2 = y + dy[turn] * 2 * GRID;
    const Label label = {name[0] == '+' || name[0] == 'G' ? "global_label"
                                                          : "label",
                         name, x2, y2, angle};
    put_wire(w, x, y, x2, y2);
    put_label(w, &label);
}

typedef struct {
    const char *symbol;
    const char *prefix;
    const char *value;
    int number;
    int unit;
    int x;
    int y;
    int text_x;
    int text_y;
} Part;

/* The root sheet has file number 0. The first identifier of a file is that of
 * the sheet, and the identifiers 1 to children of the root are the child
 * sheets. */
static void put_use(Writer *w, const Part *p, int child)
{
    put(w, "\t\t\t\t(path \"/");
    put_uuid(w, 0U, 0U);
    if (child > 0) {
        put(w, "/");
        put_uuid(w, 0U, (unsigned)child);
    }
    put(w, "\"\n\t\t\t\t\t(reference \"");
    put(w, p->prefix);
    put_int(w, child * 100 + p->number);
    put(w, "\")\n\t\t\t\t\t(unit ");
    put_int(w, p->unit);
    put(w, ")\n\t\t\t\t)\n");
}

/* True if the file of this child sheet also has the next child sheet. */
static bool repeated(const Size *size, int child)
{
    return child == size->children - 1;
}

static void put_part(Writer *w, const Part *p, int child)
{
    char reference[NAME_CAP] = {0};
    (void)snprintf(reference, sizeof reference, "%s%d", p->prefix,
                   child * 100 + p->number);
    const Field fields[] = {
        {"Reference", reference, p->x + p->text_x, p->y + p->text_y, true},
        {"Value", p->value, p->x + p->text_x, p->y + p->text_y + 2 * GRID,
         true},
        {"Footprint", "", p->x, p->y, false},
        {"Datasheet", "", p->x, p->y, false},
        {"Description", "", p->x, p->y, false},
        {"Manufacturer", "Copperline Test Parts", p->x, p->y, false},
        {"MPN", p->symbol, p->x, p->y, false}};
    put(w, "\t(symbol\n\t\t(lib_id \"Bench:");
    put(w, p->symbol);
    put(w, "\")\n\t\t");
    put_at(w, "at", p->x, p->y);
    put(w, " 0)\n\t\t(unit ");
    put_int(w, p->unit);
    put(w, ")\n\t\t(body_style 1)\n\t\t(exclude_from_sim no)\n"
           "\t\t(in_bom yes)\n\t\t(on_board yes)\n\t\t(in_pos_files yes)\n"
           "\t\t(dnp no)\n");
    put_new_uuid(w, "\t\t");
    for (size_t i = 0U; i < sizeof fields / sizeof fields[0]; ++i) {
        put_field(w, "\t\t", &fields[i]);
    }
    put(w, "\t\t(instances\n\t\t\t(project \"");
    put(w, w->size->name);
    put(w, "\"\n");
    put_use(w, p, child);
    if (child > 0 && repeated(w->size, child)) {
        put_use(w, p, child + 1);
    }
    put(w, "\t\t\t)\n\t\t)\n\t)\n");
}

static void put_text(Writer *w, const char *text, int x, int y)
{
    put(w, "\t(text \"");
    put(w, text);
    put(w, "\"\n\t\t(exclude_from_sim no)\n\t\t");
    put_at(w, "at", x, y);
    put(w, " 0)\n");
    put_font(w, "\t\t", "left bottom");
    put_new_uuid(w, "\t\t");
    put(w, "\t)\n");
}

/* Child sheets */

static const char *const rails[] = {"GND", "+5V", "+3V3", "+12V"};
static const char *const values[] = {"1k", "2.2k", "4.7k", "10k", "22k"};
static const char *const farads[] = {"100n", "220n", "470n", "1u", "10u"};

/* The next of the 36 local nets and 10 ports of the sheet. */
static void next_net(int *turn, char out[NAME_CAP])
{
    const int i = *turn % (LOCAL_NETS + PORTS);
    (void)snprintf(out, NAME_CAP, i < LOCAL_NETS ? "N%d" : "P%d",
                   i < LOCAL_NETS ? i + 1 : i - LOCAL_NETS + 1);
    (*turn)++;
}

static void put_ports(Writer *w)
{
    for (int i = 0; i < PORTS; ++i) {
        char name[NAME_CAP] = {0};
        const int x = (40 + 40 * i) * GRID;
        (void)snprintf(name, sizeof name, "P%d", i + 1);
        const Label port = {"hierarchical_label", name, x, 24 * GRID, 180};
        const Label label = {"label", name, x + 4 * GRID, 24 * GRID, 0};
        put_label(w, &port);
        put_wire(w, x, 24 * GRID, x + 4 * GRID, 24 * GRID);
        put_label(w, &label);
    }
}

/* The wires and the label between part i of the chain and the next one. */
static void put_link(Writer *w, int i, int x, int pin)
{
    const int line = i % 2 == 0 ? pin + 2 * GRID : pin - 2 * GRID;
    const int next = x + 12 * GRID;
    char name[NAME_CAP] = {0};
    (void)snprintf(name, sizeof name, "F%d", i + 1);
    const Label label = {"label", name, x + 2 * GRID, line, 0};
    put_wire(w, x, pin, x, line);
    put_wire(w, x, line, next, line);
    put_wire(w, next, line, next, pin);
    put_label(w, &label);
}

/* 25 parts in series, all joined by wires. This is the block of the placement
 * case. It is far below the other parts, so the placement has work. */
static void put_chain(Writer *w, int child)
{
    const int y = 260 * GRID;
    put_text(w, "Filter chain", 48 * GRID, y - 12 * GRID);
    for (int i = 0; i < CHAIN; ++i) {
        const bool below = i % 2 == 0;
        const int x = (50 + 12 * i) * GRID;
        const int pin = below ? y + PIN_REACH : y - PIN_REACH;
        const Part part = {below ? "R" : "C", below ? "R" : "C",
            below ? values[i / 2 % 5] : farads[i / 2 % 5], i + 1, 1, x, y,
            2 * GRID, -GRID};
        put_part(w, &part, child);
        if (i == 0) {
            put_stub(w, "P1", x, y - PIN_REACH, 90);
        }
        if (i == CHAIN - 1) {
            put_stub(w, "P2", x, pin, 270);
        } else {
            put_link(w, i, x, pin);
        }
    }
}

static void put_side_stub(Writer *w, const Part *p, const Pin *pin,
                          const char *net)
{
    put_stub(w, net, p->x + pin->x, p->y - pin->y, pin->x < 0 ? 180 : 0);
}

static void put_devices(Writer *w, int child, int *turn)
{
    for (int i = 0; i < DEVICES; ++i) {
        const Part part = {"DEVICE", "U", "BENCH-12", CHAIN + 2 + i, 1,
            (50 + 70 * (i % 6)) * GRID, (50 + 30 * (i / 6)) * GRID,
            -6 * GRID, -12 * GRID};
        put_part(w, &part, child);
        for (int k = 0; k < DEVICE_PINS; ++k) {
            const Pin pin = side_pin(DEVICE_PINS, k);
            char name[NAME_CAP] = {0};
            if (k == 5 || k == 11) {
                (void)snprintf(name, sizeof name, "%s", rails[k == 5 ? 0 : 2]);
            } else {
                next_net(turn, name);
            }
            put_side_stub(w, &part, &pin, name);
        }
    }
}

static void put_amplifiers(Writer *w, int child, int *turn)
{
    for (int unit = 0; unit < 3; ++unit) {
        const Part part = {"DUAL", "U", "BENCH-DUAL", CHAIN + 1, unit + 1,
            (50 + 70 * unit) * GRID, 110 * GRID, -6 * GRID, -8 * GRID};
        put_part(w, &part, child);
        for (int i = 0; i < 3; ++i) {
            const Pin *pin = &amplifier[unit][i];
            char name[NAME_CAP] = {0};
            if (pin->number == 0) {
                continue;
            }
            if (unit == 2) {
                (void)snprintf(name, sizeof name, "%s", rails[i == 0 ? 3 : 0]);
            } else {
                next_net(turn, name);
            }
            put_side_stub(w, &part, pin, name);
        }
    }
}

static void put_passives(Writer *w, int child, int *turn)
{
    for (int i = 0; i < PASSIVES; ++i) {
        const bool r = i % 2 == 0;
        char name[NAME_CAP] = {0};
        const Part part = {r ? "R" : "C", r ? "R" : "C",
            r ? values[i / 2 % 5] : farads[i / 2 % 5],
            CHAIN + 2 + DEVICES + i, 1, (40 + 24 * (i % 17)) * GRID,
            (140 + 30 * (i / 17)) * GRID, 2 * GRID, -GRID};
        put_part(w, &part, child);
        next_net(turn, name);
        put_stub(w, name, part.x, part.y - PIN_REACH, 90);
        put_stub(w, rails[i % 4], part.x, part.y + PIN_REACH, 270);
    }
}

static void put_sheet_start(Writer *w, const char *paper, const char *title)
{
    put(w, "(kicad_sch\n\t(version 20260306)\n"
           "\t(generator \"copperline_bench\")\n"
           "\t(generator_version \"10.0\")\n");
    put_new_uuid(w, "\t");
    put(w, "\t(paper \"");
    put(w, paper);
    put(w, "\")\n\t(title_block\n\t\t(title \"");
    put(w, title);
    put(w, "\")\n\t)\n\t(lib_symbols\n");
}

static void put_child_sheet(Writer *w, int child, const char *title)
{
    int turn = 0;
    put_sheet_start(w, "A2", title);
    put_passive(w, "R");
    put_passive(w, "C");
    put_block(w, "DEVICE", "U", DEVICE_PINS);
    put_amplifier(w);
    put(w, "\t)\n");
    put_ports(w);
    put_devices(w, child, &turn);
    put_amplifiers(w, child, &turn);
    put_passives(w, child, &turn);
    put_chain(w, child);
    put(w, "\t(embedded_fonts no)\n)\n");
}

/* Root sheet */

static void child_name(const Size *size, int child, char out[NAME_CAP])
{
    static const char *const names[] = {"inputs", "outputs", "power", "logic",
                                        "sensors"};
    if (child >= size->children - 1) {
        (void)snprintf(out, NAME_CAP, "channel");
    } else if (child <= 5) {
        (void)snprintf(out, NAME_CAP, "%s", names[child - 1]);
    } else {
        (void)snprintf(out, NAME_CAP, "bank%d", child);
    }
}

/* The identifiers of the pins have a file number that no sheet has. */
static void put_child_pin(Writer *w, int child, int index, int x, int y)
{
    char name[NAME_CAP] = {0};
    (void)snprintf(name, sizeof name, "P%d", index + 1);
    put(w, "\t\t(pin \"");
    put(w, name);
    put(w, "\" passive\n\t\t\t");
    put_at(w, "at", x, y + (2 + 2 * index) * GRID);
    put(w, " 180)\n\t\t\t(uuid \"");
    put_uuid(w, 1000U, (unsigned)(child * PORTS + index));
    put(w, "\")\n");
    put_font(w, "\t\t\t", "left");
    put(w, "\t\t)\n");
}

static void put_child_symbol(Writer *w, int child, int x, int y)
{
    char file[NAME_CAP] = {0};
    char name[NAME_CAP] = {0};
    char path[NAME_CAP + 16] = {0};
    child_name(w->size, child, file);
    (void)snprintf(name, sizeof name, "sheet%d", child);
    (void)snprintf(path, sizeof path, "%s.kicad_sch", file);
    const Field fields[] = {{"Sheetname", name, x, y - GRID, true},
                            {"Sheetfile", path, x, y + 24 * GRID, true}};
    put(w, "\t(sheet\n\t\t");
    put_at(w, "at", x, y);
    put(w, ")\n\t\t(size 25.4 27.94)\n\t\t(exclude_from_sim no)\n"
           "\t\t(in_bom yes)\n\t\t(on_board yes)\n\t\t(dnp no)\n"
           "\t\t(stroke\n\t\t\t(width 0.1524)\n\t\t\t(type solid)\n\t\t)\n"
           "\t\t(fill\n\t\t\t(color 0 0 0 0)\n\t\t)\n\t\t(uuid \"");
    put_uuid(w, 0U, (unsigned)child);
    put(w, "\")\n");
    put_field(w, "\t\t", &fields[0]);
    put_field(w, "\t\t", &fields[1]);
    for (int i = 0; i < PORTS; ++i) {
        put_child_pin(w, child, i, x, y);
    }
    put(w, "\t\t(instances\n\t\t\t(project \"");
    put(w, w->size->name);
    put(w, "\"\n\t\t\t\t(path \"/");
    put_uuid(w, 0U, 0U);
    put(w, "\"\n\t\t\t\t\t(page \"");
    put_int(w, child + 1);
    put(w, "\")\n\t\t\t\t)\n\t\t\t)\n\t\t)\n\t)\n");
}

/* The nets of the root sheet: the spare ones, the supplies and the ports of
 * each child sheet. */
static void root_net(const Size *size, int index, char out[NAME_CAP])
{
    const int i = index % (size->spare_nets + 4 + size->children * PORTS);
    const int port = i - size->spare_nets - 4;
    if (i < size->spare_nets) {
        (void)snprintf(out, NAME_CAP, "X%d", i + 1);
    } else if (port < 0) {
        (void)snprintf(out, NAME_CAP, "%s", rails[i - size->spare_nets]);
    } else {
        (void)snprintf(out, NAME_CAP, "S%d_P%d", port / PORTS + 1,
                       port % PORTS + 1);
    }
}

static void put_children(Writer *w)
{
    for (int i = 0; i < w->size->children; ++i) {
        const int x = (40 + 50 * (i % 16)) * GRID;
        const int y = (24 + 40 * (i / 16)) * GRID;
        put_child_symbol(w, i + 1, x, y);
        for (int k = 0; k < PORTS; ++k) {
            char name[NAME_CAP] = {0};
            (void)snprintf(name, sizeof name, "S%d_P%d", i + 1, k + 1);
            put_stub(w, name, x, y + (2 + 2 * k) * GRID, 180);
        }
    }
}

static void put_connectors(Writer *w)
{
    const Size *size = w->size;
    const int first = size->children < 16 ? 160 : 260;
    int net = 0;
    for (int i = 0; i < size->connectors; ++i) {
        const bool small = i < size->small_connectors;
        const int count = small ? size->small_pins : size->large_pins;
        const Part part = {small ? "SMALL" : "LARGE", "J", "BENCH-HEADER",
            i + 1, 1, (50 + 80 * (i % 11)) * GRID,
            (first + 80 * (i / 11)) * GRID, -6 * GRID, -36 * GRID};
        put_part(w, &part, 0);
        for (int k = 0; k < count; ++k) {
            const Pin pin = side_pin(count, k);
            char name[NAME_CAP] = {0};
            root_net(size, net, name);
            net++;
            put_side_stub(w, &part, &pin, name);
        }
    }
}

static void put_root_sheet(Writer *w, int child, const char *title)
{
    (void)child;
    (void)title;
    put_sheet_start(w, w->size->root_paper, "Synthetic benchmark panel");
    put_block(w, "SMALL", "J", w->size->small_pins);
    put_block(w, "LARGE", "J", w->size->large_pins);
    put(w, "\t)\n");
    w->next = (unsigned)w->size->children + 1U;
    put_children(w);
    put_connectors(w);
    put(w, "\t(sheet_instances\n\t\t(path \"/\"\n\t\t\t(page \"1\")\n\t\t)\n"
           "\t)\n\t(embedded_fonts no)\n)\n");
}

/* Files */

typedef void (*Body)(Writer *w, int child, const char *title);

static void put_project(Writer *w, int child, const char *title)
{
    (void)child;
    put(w, "{\n  \"board\": {},\n  \"boards\": [],\n  \"meta\": {\n"
           "    \"filename\": \"");
    put(w, title);
    put(w, ".kicad_pro\",\n    \"version\": 3\n  },\n  \"schematic\": {},\n"
           "  \"sheets\": [],\n  \"text_variables\": {}\n}\n");
}

typedef struct {
    const char *directory;
    const Size *size;
} Target;

static bool write_file(const Target *target, const char *name, Body body,
                       int child)
{
    char path[PATH_CAP] = {0};
    char title[NAME_CAP] = {0};
    const int length = snprintf(path, sizeof path, "%s/%s", target->directory,
                                name);
    if (length < 0 || (size_t)length >= sizeof path) {
        return false;
    }
    Writer w = {fopen(path, "wb"), target->size, (unsigned)child, 0U, false};
    if (w.out == NULL) {
        return false;
    }
    (void)snprintf(title, sizeof title, "%s", target->size->name);
    if (child > 0) {
        child_name(target->size, child, title);
    }
    body(&w, child, title);
    return fclose(w.out) == 0 && !w.failed;
}

static bool write_named(const Target *target, const char *stem,
                        const char *extension, Body body, int child)
{
    char name[NAME_CAP + 16] = {0};
    (void)snprintf(name, sizeof name, "%s%s", stem, extension);
    return write_file(target, name, body, child);
}

static bool write_design(const Target *target)
{
    const char *stem = target->size->name;
    if (!write_named(target, stem, ".kicad_pro", put_project, 0)
        || !write_named(target, stem, ".kicad_sch", put_root_sheet, 0)) {
        return false;
    }
    /* The last child sheet has no file of its own. */
    for (int child = 1; child < target->size->children; ++child) {
        char name[NAME_CAP] = {0};
        child_name(target->size, child, name);
        if (!write_named(target, name, ".kicad_sch", put_child_sheet, child)) {
            return false;
        }
    }
    return true;
}

int main(int argc, char **argv)
{
    for (size_t i = 0U; argc == 3 && i < sizeof sizes / sizeof sizes[0]; ++i) {
        if (strcmp(argv[2], sizes[i].name) == 0) {
            const Target target = {argv[1], &sizes[i]};
            if (write_design(&target)) {
                return 0;
            }
            (void)fputs("copperline-bench-fixture: a file cannot be written.\n",
                        stderr);
            return 1;
        }
    }
    (void)fputs("Usage: copperline-bench-fixture <empty-directory> panel|stress|tenfold\n",
                stderr);
    return 2;
}
