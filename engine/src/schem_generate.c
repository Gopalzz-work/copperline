#include "schem_symbol.h"
#include "text.h"

/* The parts of a design: take the checked statements, generate a local symbol
 * and compare each symbol with its record. */

enum {
    PITCH = 2540000,
    TEXT_WIDTH = 1270000,
    MAX_SIDE = 1024
};

typedef enum {
    SIDE_LEFT = 0,
    SIDE_RIGHT = 1,
    SIDE_TOP = 2,
    SIDE_BOTTOM = 3,
    SIDE_COUNT = 4
} Side;

const char *cp_symbol_local_nickname(void)
{
    return "Copperline_Local";
}

const char *cp_symbol_generated_file(void)
{
    return "copperline-generated.kicad_sym";
}

const char *cp_symbol_local_file(void)
{
    return "Copperline_Local.kicad_sym";
}

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

/* Statements of the record */

_Static_assert((int)CP_CIRCUIT_PIN_TEXT_CAP == (int)CP_PART_NUMBER_CAP,
               "the circuit and the record have the same number texts");

static bool take_pin(CpSchematic *d, CpSchemPart *part, const CpPartPin *pin,
                     CpSchemError *error)
{
    if (d->record_pin_count >= (size_t)CP_SCHEM_MAX_RECORD_PINS) {
        return cp_schem_limit(error, part->id);
    }
    CpSchemRecordPin *out = &d->record_pins[d->record_pin_count];
    cp_zero_bytes(out, sizeof *out);
    put(out->number, sizeof out->number, pin->number);
    put(out->function, sizeof out->function, pin->function);
    out->type = pin->type;
    out->polarity = pin->polarity;
    out->unit = pin->unit;
    out->exposed_pad = pin->exposed_pad;
    out->no_connect = pin->no_connect;
    d->record_pin_count++;
    part->record_pin_count++;
    return true;
}

static bool take_pins(CpSchematic *d, CpSchemPart *part,
                      const CpPartRecord *r, CpSchemError *error)
{
    part->record_pin_start = d->record_pin_count;
    part->pad_start = d->pad_count;
    for (size_t i = 0U; i < r->pin_count; ++i) {
        if (!take_pin(d, part, &r->pins[i], error)) {
            return false;
        }
    }
    for (size_t i = 0U; i < r->pad_count; ++i) {
        if (d->pad_count >= (size_t)CP_SCHEM_MAX_PADS) {
            return cp_schem_limit(error, part->id);
        }
        CpSchemPad *pad = &d->pads[d->pad_count];
        put(pad->number, sizeof pad->number, r->pads[i].number);
        pad->record = part->record_pin_start + r->pads[i].pin;
        d->pad_count++;
        part->pad_count++;
    }
    return true;
}

static void take_record(CpSchemPart *p, const CpPartRecord *r)
{
    put(p->manufacturer, sizeof p->manufacturer, r->manufacturer);
    put(p->orderable_id, sizeof p->orderable_id, r->orderable_id);
    put(p->footprint, sizeof p->footprint, r->footprint);
    put(p->package, sizeof p->package, r->package.name);
    put(p->source_title, sizeof p->source_title, r->source_title);
    put(p->source_locator, sizeof p->source_locator, r->source_locator);
    put(p->source_revision, sizeof p->source_revision, r->source_revision);
    put(p->source_sha256, sizeof p->source_sha256, r->source_sha256);
    put(p->pin_evidence, sizeof p->pin_evidence, r->pin_evidence);
    put(p->record_hash, sizeof p->record_hash, r->hash);
    put(p->content_hash, sizeof p->content_hash, r->content_hash);
}

/* The reviewer is a claim of the record. Copperline does not verify it. */
static void take_result(CpSchemPart *p, const CpPartCheck *check)
{
    put(p->outcome, sizeof p->outcome, cp_part_outcome_name(check->outcome));
    put(p->reason, sizeof p->reason, check->reason);
    put(p->miss_basis, sizeof p->miss_basis, check->binding.miss_basis);
    put(p->binding_digest, sizeof p->binding_digest, check->binding.digest);
    if (cp_text_is(p->miss_basis, "reviewed_rejection")) {
        const CpPartRejection *rejection = &check->record.rejection;
        put(p->reviewer, sizeof p->reviewer, rejection->reviewer);
        put(p->review_date, sizeof p->review_date, rejection->date);
        put(p->review_reason, sizeof p->review_reason, rejection->reason);
    }
}

static bool texts_ok(const CpSchemPart *p, CpSchemError *error)
{
    const char *const texts[] = {p->manufacturer, p->orderable_id,
        p->footprint, p->package, p->source_title, p->source_locator,
        p->source_revision, p->pin_evidence, p->reviewer};
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        if (cp_schem_text_problem(texts[i]) != NULL) {
            return cp_schem_refuse(error, "unsupported_text", texts[i],
                "KiCad reads a part of this text of the part record as a variable or an escape token.");
        }
    }
    return true;
}

static bool pin_texts_ok(const CpSchematic *d, const CpSchemPart *p,
                         CpSchemError *error)
{
    for (size_t i = 0U; i < p->record_pin_count; ++i) {
        const char *name = d->record_pins[p->record_pin_start + i].function;
        if (cp_schem_text_problem(name) != NULL) {
            return cp_schem_refuse(error, "unsupported_text", name,
                "KiCad reads a part of this pin function as a variable or an escape token.");
        }
    }
    return true;
}

bool cp_symbol_take_part(CpSchematic *design, size_t index,
                         const CpPartCheck *check, CpSchemError *error)
{
    if (design == NULL || check == NULL || error == NULL
        || index >= (size_t)CP_PLAN_MAX_PARTS) {
        return false;
    }
    CpSchemPart *p = &design->parts[index];
    bool match = (bool)(check->outcome == CP_OUTCOME_VERIFIED_MATCH
                        && check->selected != NULL);
    bool miss = (bool)(check->outcome == CP_OUTCOME_CONFIRMED_MISS
                       && check->generation_permitted
                       && check->search.status == CP_SEARCH_COMPLETE);
    if (!check->has_binding || (!match && !miss)) {
        char subject[CP_SCHEM_SUBJECT_CAP];
        CpText text;
        cp_text_init(&text, subject, sizeof subject);
        cp_text_add(&text, p->id);
        cp_text_add(&text, ": ");
        cp_text_add(&text, check->reason);
        return cp_schem_refuse(error, "part_not_resolved", subject,
            "The part check does not give a verified match or a confirmed miss. Run check part for this record.");
    }
    take_record(p, &check->record);
    take_result(p, check);
    if (match) {
        p->origin = CP_ORIGIN_STOCK;
        put(p->library_id, sizeof p->library_id, check->selected->library_id);
        put(p->library_hash, sizeof p->library_hash,
            check->selected->library_hash);
        put(p->definition_hash, sizeof p->definition_hash,
            check->selected->definition_hash);
    }
    return (bool)(texts_ok(p, error)
                  && take_pins(design, p, &check->record, error)
                  && pin_texts_ok(design, p, error));
}

/* Generated symbol */

/* number and record belong to one pad. rank orders the groups of one side. */
typedef struct {
    size_t pad;
    unsigned rank;
    int64_t place;
} Slot;

typedef struct {
    Slot slots[SIDE_COUNT][MAX_SIDE];
    size_t count[SIDE_COUNT];
    int64_t span[SIDE_COUNT];
    int64_t half_width;
    int64_t half_height;
} Unit;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Unit unit_work;

typedef struct {
    Side side;
    unsigned rank;
} Group;

static Group supply_group(const CpSchemRecordPin *pin)
{
    static const char *const grounds[] = {"GND", "AGND", "DGND", "PGND",
                                          "VSS", "VEE", "EP"};
    Group group = {SIDE_TOP, 0U};
    if (pin->polarity == CP_POLARITY_NEGATIVE) {
        group.side = SIDE_BOTTOM;
    }
    for (size_t i = 0U; i < sizeof grounds / sizeof grounds[0]
                        && pin->polarity == CP_POLARITY_NONE; ++i) {
        group.side = cp_text_is(pin->function, grounds[i]) ? SIDE_BOTTOM
                                                           : group.side;
    }
    return group;
}

/* The group only decides the place. The type of the pin comes from the
 * record. */
static Group group_of(const CpSchemRecordPin *pin)
{
    const Group exposed = {SIDE_BOTTOM, 1U};
    const Group input = {SIDE_LEFT, 0U};
    const Group passive = {SIDE_LEFT, 1U};
    const Group output = {SIDE_RIGHT, 0U};
    const Group both = {SIDE_RIGHT, 1U};
    const Group supply = {SIDE_RIGHT, 2U};
    const Group open = {SIDE_RIGHT, 4U};
    const Group cathode = {SIDE_RIGHT, 3U};
    if (pin->exposed_pad) {
        return exposed;
    }
    switch (pin->type) {
    case CP_PIN_POWER_IN:
        return supply_group(pin);
    case CP_PIN_INPUT:
        return input;
    case CP_PIN_OUTPUT:
    case CP_PIN_OPEN_COLLECTOR:
    case CP_PIN_OPEN_EMITTER:
        return output;
    case CP_PIN_TRI_STATE:
    case CP_PIN_BIDIRECTIONAL:
        return both;
    case CP_PIN_POWER_OUT:
        return supply;
    case CP_PIN_FREE:
    case CP_PIN_NO_CONNECT:
        return open;
    default:
        return pin->polarity == CP_POLARITY_CATHODE ? cathode : passive;
    }
}

static int compare_slots(const CpSchematic *d, const Slot *a, const Slot *b)
{
    if (a->rank != b->rank) {
        return a->rank < b->rank ? -1 : 1;
    }
    return cp_natural_compare(d->pads[a->pad].number,
                                    d->pads[b->pad].number);
}

static bool add_slot(const CpSchematic *d, Unit *unit, size_t pad)
{
    const Group group = group_of(&d->record_pins[d->pads[pad].record]);
    size_t at = unit->count[group.side];
    if (at >= (size_t)MAX_SIDE) {
        return false;
    }
    Slot *slots = unit->slots[group.side];
    const Slot slot = {pad, group.rank, 0};
    while (at > 0U && compare_slots(d, &slots[at - 1U], &slot) > 0) {
        slots[at] = slots[at - 1U];
        at--;
    }
    slots[at] = slot;
    unit->count[group.side]++;
    return true;
}

/* Give each pin its place on the side. An empty place separates two groups. */
static void place_slots(Unit *unit, size_t side)
{
    int64_t at = 0;
    for (size_t i = 0U; i < unit->count[side]; ++i) {
        Slot *slot = &unit->slots[side][i];
        if (i > 0U && slot->rank != unit->slots[side][i - 1U].rank) {
            at += PITCH;
        }
        slot->place = at;
        at += PITCH;
    }
    unit->span[side] = at == 0 ? 0 : at - PITCH;
}

static int64_t longest_name(const CpSchematic *d, const Unit *unit, size_t side)
{
    size_t longest = 0U;
    for (size_t i = 0U; i < unit->count[side]; ++i) {
        const CpSchemPad *pad = &d->pads[unit->slots[side][i].pad];
        size_t columns = cp_schem_columns(d->record_pins[pad->record].function);
        longest = columns > longest ? columns : longest;
    }
    return (int64_t)longest * TEXT_WIDTH;
}

static int64_t larger(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

/* Half of the size, as a multiple of the pitch. Each pin is then on the
 * 1.27 mm grid. */
static int64_t half_size(int64_t size)
{
    return (size / (2 * (int64_t)PITCH) + 2) * PITCH;
}

static void size_unit(const CpSchematic *d, Unit *unit)
{
    for (size_t side = 0U; side < (size_t)SIDE_COUNT; ++side) {
        place_slots(unit, side);
    }
    int64_t across = larger(unit->span[SIDE_TOP], unit->span[SIDE_BOTTOM]);
    int64_t along = larger(unit->span[SIDE_LEFT], unit->span[SIDE_RIGHT]);
    int64_t names = longest_name(d, unit, SIDE_LEFT)
        + longest_name(d, unit, SIDE_RIGHT) + 2 * (int64_t)PITCH;
    int64_t ends = larger(longest_name(d, unit, SIDE_TOP),
                          longest_name(d, unit, SIDE_BOTTOM));
    unit->half_width = half_size(larger(across + PITCH, names));
    unit->half_height = half_size(along) + (ends == 0 ? 0 : half_size(2 * ends));
}

/* Pins with unit 0 are in each unit. KiCad draws them at one place, so all
 * units then have the size of the complete symbol. */
static bool fill_unit(const CpSchematic *d, const CpSchemPart *p, unsigned number,
                      Unit *unit)
{
    cp_zero_bytes(unit, sizeof *unit);
    for (size_t i = 0U; i < p->pad_count; ++i) {
        const CpSchemPad *pad = &d->pads[p->pad_start + i];
        if ((p->common || d->record_pins[pad->record].unit == number)
            && !add_slot(d, unit, p->pad_start + i)) {
            return false;
        }
    }
    size_unit(d, unit);
    return true;
}

static void put_effects(CpText *out)
{
    cp_text_add(out, "\n\t\t\t(effects\n\t\t\t\t(font\n\t\t\t\t\t(size 1.27 1.27)\n\t\t\t\t)\n\t\t\t)");
}

typedef struct {
    const char *name;
    const char *value;
    int64_t y;
    bool hidden;
} Property;

static void put_property(CpText *out, const Property *property)
{
    cp_text_add(out, "\n\t\t(property ");
    cp_symbol_put_string(out, property->name);
    cp_text_char(out, ' ');
    cp_symbol_put_string(out, property->value);
    cp_text_add(out, "\n\t\t\t(at 0 ");
    cp_symbol_put_length(out, property->y);
    cp_text_add(out, " 0)\n\t\t\t(show_name no)\n\t\t\t(do_not_autoplace no)");
    if (property->hidden) {
        cp_text_add(out, "\n\t\t\t(hide yes)");
    }
    put_effects(out);
    cp_text_add(out, "\n\t\t)");
}

static void put_pin(const CpSchematic *d, CpText *out, const Unit *unit,
                    size_t side, const Slot *slot)
{
    static const char *const angles[] = {" 0)", " 180)", " 270)", " 90)"};
    const CpSchemPad *pad = &d->pads[slot->pad];
    const CpSchemRecordPin *pin = &d->record_pins[pad->record];
    /* The first place is a multiple of 1.27 mm from the centre. */
    int64_t first = unit->span[side] / (2 * (int64_t)PITCH) * PITCH;
    int64_t x = slot->place - first;
    int64_t y = first - slot->place;
    if (side == (size_t)SIDE_LEFT || side == (size_t)SIDE_RIGHT) {
        x = side == (size_t)SIDE_LEFT ? -unit->half_width - PITCH
                                      : unit->half_width + PITCH;
    } else {
        y = side == (size_t)SIDE_TOP ? unit->half_height + PITCH
                                     : -unit->half_height - PITCH;
    }
    cp_text_add(out, "\n\t\t\t(pin ");
    cp_text_add(out, cp_pin_type_name(pin->type));
    cp_text_add(out, " line\n\t\t\t\t(at ");
    cp_symbol_put_length(out, x);
    cp_text_char(out, ' ');
    cp_symbol_put_length(out, y);
    cp_text_add(out, angles[side]);
    cp_text_add(out, "\n\t\t\t\t(length 2.54)");
    const char *const texts[] = {pin->function, pad->number};
    const char *const words[] = {"\n\t\t\t\t(name ", "\n\t\t\t\t(number "};
    for (size_t i = 0U; i < 2U; ++i) {
        cp_text_add(out, words[i]);
        cp_symbol_put_string(out, texts[i]);
        cp_text_add(out, "\n\t\t\t\t\t(effects\n\t\t\t\t\t\t(font\n\t\t\t\t\t\t\t(size 1.27 1.27)\n\t\t\t\t\t\t)\n\t\t\t\t\t)\n\t\t\t\t)");
    }
    cp_text_add(out, "\n\t\t\t)");
}

static void open_unit(CpText *out, const CpSchemPart *p, unsigned number)
{
    char name[CP_LIB_ID_CAP + 16];
    CpText text;
    cp_text_init(&text, name, sizeof name);
    cp_text_add(&text, p->symbol_name);
    cp_text_char(&text, '_');
    cp_text_uint(&text, (unsigned long long)number);
    cp_text_add(&text, "_1");
    cp_text_add(out, "\n\t\t(symbol ");
    cp_symbol_put_string(out, name);
}

static void put_body(CpText *out, const Unit *unit)
{
    cp_text_add(out, "\n\t\t\t(rectangle\n\t\t\t\t(start ");
    cp_symbol_put_length(out, -unit->half_width);
    cp_text_char(out, ' ');
    cp_symbol_put_length(out, unit->half_height);
    cp_text_add(out, ")\n\t\t\t\t(end ");
    cp_symbol_put_length(out, unit->half_width);
    cp_text_char(out, ' ');
    cp_symbol_put_length(out, -unit->half_height);
    cp_text_add(out, ")\n\t\t\t\t(stroke\n\t\t\t\t\t(width 0.254)\n\t\t\t\t\t(type default)\n\t\t\t\t)\n\t\t\t\t(fill\n\t\t\t\t\t(type background)\n\t\t\t\t)\n\t\t\t)");
}

typedef struct {
    size_t side;
    size_t slot;
} Place;

/* The next pin of the unit after the last number. KiCad writes the pins in this
 * order. */
static bool next_pin(const CpSchematic *d, const Unit *unit, unsigned number,
                     const char *last, Place *place)
{
    const char *best = NULL;
    for (size_t at = 0U; at < (size_t)SIDE_COUNT * MAX_SIDE; ++at) {
        size_t side = at / MAX_SIDE;
        size_t slot = at % MAX_SIDE;
        if (slot >= unit->count[side]) {
            continue;
        }
        const CpSchemPad *pad = &d->pads[unit->slots[side][slot].pad];
        if (d->record_pins[pad->record].unit == number
            && cp_natural_compare(pad->number, last) > 0
            && (best == NULL
                || cp_natural_compare(pad->number, best) < 0)) {
            best = pad->number;
            place->side = side;
            place->slot = slot;
        }
    }
    return (bool)(best != NULL);
}

static void put_pins(const CpSchematic *d, CpText *out, const Unit *unit,
                     unsigned number)
{
    const char *last = "";
    Place place = {0U, 0U};
    for (size_t i = 0U; i < (size_t)CP_PART_MAX_PADS
                        && next_pin(d, unit, number, last, &place); ++i) {
        const Slot *slot = &unit->slots[place.side][place.slot];
        put_pin(d, out, unit, place.side, slot);
        last = d->pads[slot->pad].number;
    }
}

static bool put_unit(const CpSchematic *d, const CpSchemPart *p, CpText *out,
                     unsigned number)
{
    Unit *unit = &unit_work;
    if (!fill_unit(d, p, number, unit)) {
        return false;
    }
    if (number == 0U && !p->common) {
        return true;
    }
    open_unit(out, p, number);
    if (number > 0U) {
        put_body(out, unit);
    }
    put_pins(d, out, unit, number);
    cp_text_add(out, "\n\t\t)");
    return true;
}

static void put_source(const CpSchemPart *p, CpText *text)
{
    cp_text_add(text, p->source_title);
    cp_text_add(text, ", revision ");
    cp_text_add(text, p->source_revision);
    cp_text_add(text, ", ");
    cp_text_add(text, p->pin_evidence);
}

static void put_basis(const CpSchemPart *p, CpText *text)
{
    if (!cp_text_is(p->miss_basis, "reviewed_rejection")) {
        cp_text_add(text, "Each installed symbol has a proved difference.");
        return;
    }
    cp_text_add(text, "Not verified: the record states that ");
    cp_text_add(text, p->reviewer);
    cp_text_add(text, " rejected the open installed symbols on ");
    cp_text_add(text, p->review_date);
    cp_text_char(text, '.');
}

/* The highest unit decides the place of the visible fields. */
static int64_t field_height(const CpSchematic *d, const CpSchemPart *p)
{
    int64_t height = 0;
    for (unsigned u = 1U; u <= p->unit_count; ++u) {
        if (fill_unit(d, p, u, &unit_work)) {
            height = larger(height, unit_work.half_height);
        }
    }
    return height + 2 * (int64_t)PITCH;
}

static void put_properties(const CpSchematic *d, const CpSchemPart *p,
                           CpText *out)
{
    char source[CP_PART_TEXT_CAP * 3];
    char basis[CP_PART_TEXT_CAP * 2];
    CpText text;
    cp_text_init(&text, source, sizeof source);
    put_source(p, &text);
    cp_text_init(&text, basis, sizeof basis);
    put_basis(p, &text);
    int64_t y = field_height(d, p);
    bool link = (bool)(p->source_locator[0] == 'h' && p->source_locator[1] == 't'
                       && p->source_locator[2] == 't'
                       && p->source_locator[3] == 'p');
    const Property items[] = {
        {"Reference", "U", y + PITCH, false},
        {"Value", p->orderable_id, y, false},
        {"Footprint", p->footprint, 0, true},
        {"Datasheet", link ? p->source_locator : "", 0, true},
        {"Description", "Symbol that Copperline generated from the part record", 0, true},
        {"Manufacturer", p->manufacturer, 0, true},
        {"MPN", p->orderable_id, 0, true},
        {"Copperline Source", source, 0, true},
        {"Copperline Basis", basis, 0, true}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        put_property(out, &items[i]);
    }
}

bool cp_symbol_local_name(const char *orderable_id, char out[CP_LIB_ID_CAP])
{
    CpText name;
    cp_text_init(&name, out, (size_t)CP_LIB_ID_CAP);
    for (size_t i = 0U; orderable_id[i] != '\0'; ++i) {
        char c = orderable_id[i];
        bool plain = (bool)((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')
                            || (c >= 'a' && c <= 'z') || c == '-' || c == '.'
                            || c == '+');
        cp_text_char(&name, (char)(plain ? c : '_'));
    }
    return (bool)(!name.failed && out[0] != '\0');
}

bool cp_symbol_name_local(CpSchemPart *part)
{
    if (!cp_symbol_local_name(part->orderable_id, part->symbol_name)) {
        return false;
    }
    CpText id;
    cp_text_init(&id, part->library_id, sizeof part->library_id);
    cp_text_add(&id, cp_symbol_local_nickname());
    cp_text_char(&id, ':');
    cp_text_add(&id, part->symbol_name);
    return (bool)!id.failed;
}

static void find_units(const CpSchematic *d, CpSchemPart *p)
{
    p->common = false;
    p->unit_count = 1U;
    for (size_t i = 0U; i < p->record_pin_count; ++i) {
        unsigned unit = d->record_pins[p->record_pin_start + i].unit;
        p->common = (bool)(p->common || unit == 0U);
        p->unit_count = unit > p->unit_count ? unit : p->unit_count;
    }
}

bool cp_symbol_generate(CpSchematic *design, size_t index, CpSchemError *error)
{
    if (design == NULL || error == NULL || index >= design->part_count) {
        return false;
    }
    CpSchemPart *p = &design->parts[index];
    if (!cp_text_is(p->outcome, "confirmed_miss")
        || !cp_symbol_name_local(p)) {
        return cp_schem_refuse(error, "generation_not_permitted", p->id,
            "Copperline generates a symbol only for a confirmed miss.");
    }
    find_units(design, p);
    CpText out;
    size_t used = design->definition_used;
    cp_text_init(&out, &design->definitions[used],
                 (size_t)CP_SCHEM_DEFINITION_CAP - used);
    cp_text_add(&out, "(symbol ");
    cp_symbol_put_string(&out, p->symbol_name);
    cp_text_add(&out, "\n\t\t(exclude_from_sim no)\n\t\t(in_bom yes)\n\t\t(on_board yes)\n\t\t(in_pos_files yes)\n\t\t(duplicate_pin_numbers_are_jumpers no)");
    put_properties(design, p, &out);
    bool complete = true;
    for (unsigned u = 0U; u <= p->unit_count && complete; ++u) {
        complete = put_unit(design, p, &out, u);
    }
    cp_text_add(&out, "\n\t\t(embedded_fonts no)\n\t)");
    if (!complete || out.failed) {
        return cp_schem_limit(error, p->id);
    }
    p->origin = CP_ORIGIN_GENERATED;
    p->local.start = used;
    p->local.length = out.len;
    p->generated = p->local;
    design->definition_used += out.len + 1U;
    return cp_symbol_token_hash(out.data, out.len, p->generated_hash);
}

static void put_symbol(const CpSchematic *design, const CpSchemSpan *span,
                       CpText *out)
{
    if (span->length > 0U) {
        cp_text_add(out, "\n\t");
        cp_text_add(out, &design->definitions[span->start]);
    }
}

static bool write_symbols(const CpSchematic *design, bool generated,
                          CpPartWork *work, size_t *length)
{
    if (design == NULL || work == NULL || length == NULL) {
        return false;
    }
    CpText out;
    cp_text_init(&out, work->text, sizeof work->text);
    cp_text_add(&out, "(kicad_symbol_lib\n\t(version ");
    cp_text_uint(&out, (unsigned long long)cp_adapter_symbol_format());
    cp_text_add(&out, ")\n\t(generator \"copperline\")\n\t(generator_version \"10.0\")");
    for (size_t i = 0U; i < design->part_count; ++i) {
        const CpSchemPart *p = &design->parts[i];
        put_symbol(design, generated ? &p->generated : &p->local, &out);
    }
    for (size_t i = 0U; i < design->kept_count; ++i) {
        const CpSchemKeptSymbol *k = &design->kept[i];
        put_symbol(design, generated ? &k->generated : &k->local, &out);
    }
    cp_text_add(&out, "\n)\n");
    *length = out.len;
    return (bool)!out.failed;
}

bool cp_symbol_write_library(const CpSchematic *design, CpPartWork *work,
                             size_t *length)
{
    return write_symbols(design, false, work, length);
}

bool cp_symbol_write_generated(const CpSchematic *design, CpPartWork *work,
                               size_t *length)
{
    return write_symbols(design, true, work, length);
}

/* Comparison with the record */

static bool refuse_pin(const CpSchemPart *p, const char *number, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *reason, const char *message,
                       CpSchemError *error)
{
    char subject[CP_SCHEM_SUBJECT_CAP];
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, p->library_id);
    cp_text_add(&text, " pin ");
    cp_text_add(&text, number);
    return cp_schem_refuse(error, reason, subject, message);
}

static size_t find_pad(const CpSchematic *d, const CpSchemPart *p,
                       const char *number)
{
    size_t i = 0U;
    while (i < p->pad_count
           && !cp_text_is(d->pads[p->pad_start + i].number, number)) {
        i++;
    }
    return i;
}

static bool join_pins(CpSchematic *d, const CpSchemPart *p, CpSchemError *error)
{
    bool seen[CP_PART_MAX_PADS] = {false};
    for (size_t i = 0U; i < p->symbol_pin_count; ++i) {
        CpSchemSymbolPin *pin = &d->symbol_pins[p->symbol_pin_start + i];
        size_t pad = find_pad(d, p, pin->number);
        if (pad >= p->pad_count || pad >= (size_t)CP_PART_MAX_PADS) {
            return refuse_pin(p, pin->number, "unknown_symbol_pin",
                "The part record does not have this pin of the symbol.", error);
        }
        if (pin->hidden && pin->type == CP_PIN_POWER_IN) {
            return refuse_pin(p, pin->number, "hidden_power_pin",
                "KiCad connects a hidden power input to a global net with the name of the pin. State another symbol.",
                error);
        }
        pin->record = d->pads[p->pad_start + pad].record;
        seen[pad] = true;
    }
    for (size_t i = 0U; i < p->pad_count && i < (size_t)CP_PART_MAX_PADS; ++i) {
        if (!seen[i]) {
            return refuse_pin(p, d->pads[p->pad_start + i].number,
                "missing_symbol_pin",
                "The symbol does not have this pad of the part record.", error);
        }
    }
    return true;
}

bool cp_symbol_verify(CpSchematic *design, size_t index,
                      const CpPartCheck *check, CpPartWork *work,
                      CpSchemError *error)
{
    if (design == NULL || check == NULL || work == NULL || error == NULL
        || index >= design->part_count) {
        return false;
    }
    const CpSchemPart *p = &design->parts[index];
    cp_part_match_symbol(&check->record, &work->symbol, true, &work->match);
    if (work->match.status != CP_MATCH_COMPATIBLE) {
        const CpFindings *findings = &work->match.findings;
        return refuse_pin(p,
            findings->stored > 0U ? findings->items[0].number : "",
            "symbol_not_compatible",
            "The symbol does not agree with the pin table of the part record.",
            error);
    }
    return join_pins(design, p, error);
}
