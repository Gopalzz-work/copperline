#include "part_match.h"
#include "status.h"
#include "text.h"

enum {
    PITCH_TOLERANCE = 10000,
    BODY_TOLERANCE = 150000,
    SAME_LINE = 10000,
    SIMILAR_MIN = 4
};

typedef struct {
    const CpPartRecord *record;
    const CpKlibSymbol *symbol;
    CpSymbolMatch *match;
    bool seen[CP_PART_MAX_PADS];
    size_t first[CP_PART_MAX_PADS];
    unsigned rec_unit[CP_PART_MAX_UNIT + 1];
    unsigned style;
} Matcher;

typedef struct {
    const char *code;
    const char *number;
    const char *expected;
    const char *actual;
} Difference;

const char *cp_match_status_name(CpMatchStatus status)
{
    if (status == CP_MATCH_COMPATIBLE) {
        return "compatible";
    }
    return status == CP_MATCH_UNCONFIRMED ? "unconfirmed" : "incompatible";
}

const char *cp_package_fit_name(CpPackageFit fit)
{
    if (fit == CP_FIT_ACCEPTED) {
        return "accepted";
    }
    return fit == CP_FIT_NOT_STATED ? "not_stated" : "excluded";
}

const char *cp_check_state_name(CpCheckState state)
{
    if (state == CP_CHECK_PASS) {
        return "pass";
    }
    return state == CP_CHECK_FAIL ? "fail" : "not_checked";
}

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

/* Two body styles often have the same difference. Report it one time. */
static bool known_finding(const CpFindings *findings, const Difference *d)
{
    for (size_t i = 0U; i < findings->stored; ++i) {
        const CpFinding *item = &findings->items[i];
        if (cp_text_is(item->code, d->code)
            && cp_text_is(item->number, d->number)
            && cp_text_is(item->expected, d->expected)
            && cp_text_is(item->actual, d->actual)) {
            return true;
        }
    }
    return false;
}

static void add_finding(CpFindings *findings, const Difference *d,
                        bool unconfirmed)
{
    if (unconfirmed) {
        findings->open = true;
    } else {
        findings->mismatch = true;
    }
    if (findings->style > 1U && known_finding(findings, d)) {
        return;
    }
    findings->count++;
    if (unconfirmed) {
        findings->unconfirmed++;
    }
    if (findings->stored >= (size_t)CP_MATCH_MAX_FINDINGS) {
        return;
    }
    CpFinding *item = &findings->items[findings->stored];
    cp_zero_bytes(item, sizeof *item);
    put(item->code, sizeof item->code, d->code);
    put(item->number, sizeof item->number, d->number);
    item->style = findings->style;
    put(item->expected, sizeof item->expected, d->expected);
    put(item->actual, sizeof item->actual, d->actual);
    findings->stored++;
}

static bool in_style(const Matcher *m, const CpKlibPin *pin)
{
    return (bool)(pin->style == 0U || pin->style == m->style);
}

/* A hidden passive pin at the position of a typed pin of the same name is the
 * KiCad form for a repeated supply pin. */
static bool stacked_passive(const Matcher *m, const CpKlibPin *pin,
                            CpPinType type)
{
    if (pin->type != CP_PIN_PASSIVE) {
        return false;
    }
    for (size_t i = 0U; i < m->symbol->pin_count; ++i) {
        const CpKlibPin *other = &m->symbol->pins[i];
        if (other != pin && in_style(m, other) && other->type == type
            && other->unit == pin->unit && other->x == pin->x
            && other->y == pin->y
            && cp_text_is(other->name, pin->name)) {
            return true;
        }
    }
    return false;
}

/* Return a pin with another function that accepts the symbol name. */
static const CpPartPin *name_owner(const CpPartRecord *record,
                                   const CpPartPin *pin, const char *name)
{
    for (size_t i = 0U; i < record->pin_count; ++i) {
        const CpPartPin *other = &record->pins[i];
        if (other != pin && !cp_text_is(other->function, pin->function)
            && cp_part_pin_accepts(other, name)) {
            return other;
        }
    }
    return NULL;
}

static void compare_name(Matcher *m, const CpPartPin *pin,
                         const CpKlibPin *actual)
{
    const char *name = actual->name;
    CpFindings *findings = &m->match->findings;
    Difference d = {"function_unconfirmed", actual->number, pin->function,
                    name};
    if (cp_part_pin_accepts(pin, name)) {
        if (name[0] == '\0' && pin->polarity > CP_POLARITY_NONE) {
            d.code = "polarity_not_stated";
            d.expected = cp_polarity_name(pin->polarity);
            add_finding(findings, &d, true);
        }
        return;
    }
    if (name[0] == '\0') {
        d.code = "function_not_stated";
        add_finding(findings, &d, true);
        return;
    }
    if (name_owner(m->record, pin, name) != NULL) {
        d.code = "swapped_pin";
        add_finding(findings, &d, false);
        return;
    }
    add_finding(findings, &d, true);
}

static void unit_text(char out[16], unsigned unit)
{
    CpText text;
    cp_text_init(&text, out, 16U);
    cp_text_uint(&text, (unsigned long long)unit);
}

static void unit_difference(Matcher *m, const CpPartPin *pin,
                            const CpKlibPin *actual)
{
    char expected[16];
    char found[16];
    unit_text(expected, pin->unit);
    unit_text(found, actual->unit);
    const Difference d = {"unit_mismatch", actual->number, expected, found};
    add_finding(&m->match->findings, &d, false);
}

/* The unit numbers can differ. The groups of pins must be the same. */
static void compare_unit(Matcher *m, const CpPartPin *pin,
                         const CpKlibPin *actual)
{
    unsigned unit = m->symbol->unit_count <= 1U ? 1U : actual->unit;
    if (pin->unit == 0U || unit == 0U) {
        if (pin->unit != 0U || unit != 0U) {
            unit_difference(m, pin, actual);
        }
        return;
    }
    if (unit > (unsigned)CP_PART_MAX_UNIT) {
        unit_difference(m, pin, actual);
        return;
    }
    unsigned *forward = &m->match->sym_unit[pin->unit];
    unsigned *back = &m->rec_unit[unit];
    if (*forward == 0U && *back == 0U) {
        *forward = unit;
        *back = pin->unit;
        return;
    }
    if (*forward != unit || *back != pin->unit) {
        unit_difference(m, pin, actual);
    }
}

/* The same number can appear again in the symbol, for example for a common
 * clock in two units. The statements must agree. */
static void compare_repeat(Matcher *m, size_t pad, const CpKlibPin *actual)
{
    const CpPartPin *pin = &m->record->pins[m->record->pads[pad].pin];
    const CpKlibPin *first = &m->symbol->pins[m->first[pad]];
    bool same = (bool)(cp_text_is(first->name, actual->name)
                       && first->type == actual->type
                       && (first->unit == actual->unit || pin->unit == 0U));
    if (!same) {
        const Difference d = {"conflicting_symbol_pin", actual->number,
                              first->name, actual->name};
        add_finding(&m->match->findings, &d, false);
    }
}

/* A record pin of unit 0 is common to all units. The symbol states that with
 * unit 0 or with the same pin in more than one unit. */
static bool common_pin(const Matcher *m, const CpKlibPin *actual)
{
    if (actual->unit == 0U) {
        return true;
    }
    for (size_t i = 0U; i < m->symbol->pin_count; ++i) {
        const CpKlibPin *other = &m->symbol->pins[i];
        if (other->unit != actual->unit && in_style(m, other)
            && cp_text_is(other->number, actual->number)) {
            return true;
        }
    }
    return false;
}

static void compare_pin(Matcher *m, size_t index)
{
    const CpKlibPin *actual = &m->symbol->pins[index];
    size_t pad = cp_part_find_pad(m->record, actual->number);
    if (pad >= (size_t)CP_PART_MAX_PADS) {
        const Difference d = {"extra_pin", actual->number, "", actual->name};
        add_finding(&m->match->findings, &d, false);
        return;
    }
    if (m->seen[pad]) {
        compare_repeat(m, pad, actual);
        return;
    }
    m->seen[pad] = true;
    m->first[pad] = index;
    const CpPartPin *pin = &m->record->pins[m->record->pads[pad].pin];
    if (actual->type != pin->type && !stacked_passive(m, actual, pin->type)) {
        const Difference d = {"electrical_type_mismatch", actual->number,
                              cp_pin_type_name(pin->type),
                              cp_pin_type_name(actual->type)};
        add_finding(&m->match->findings, &d, false);
    }
    compare_name(m, pin, actual);
    if (pin->unit != 0U || !common_pin(m, actual)) {
        compare_unit(m, pin, actual);
    }
}

static const CpPartAlternatePin *alternate_pin(const CpPartRecord *record,
                                               const CpPartAlternate *alternate,
                                               const char *number)
{
    for (size_t i = 0U; i < alternate->pin_count; ++i) {
        const CpPartAlternatePin *pin =
            &record->alternate_pins[alternate->pin_start + i];
        if (cp_text_is(pin->number, number)) {
            return pin;
        }
    }
    return NULL;
}

/* An alternate table gives functions. The aliases come from the main table. */
static bool alternate_accepts(const CpPartRecord *record, const char *function, // NOLINT(bugprone-easily-swappable-parameters)
                              const char *name)
{
    if (cp_text_is(function, name)) {
        return true;
    }
    for (size_t i = 0U; i < record->pin_count; ++i) {
        if (cp_text_is(record->pins[i].function, function)
            && cp_part_pin_accepts(&record->pins[i], name)) {
            return true;
        }
    }
    return false;
}

static bool alternate_matches(const Matcher *m, const CpPartAlternate *alternate)
{
    const CpKlibSymbol *symbol = m->symbol;
    size_t count = 0U;
    for (size_t i = 0U; i < symbol->pin_count; ++i) {
        if (!in_style(m, &symbol->pins[i])) {
            continue;
        }
        const CpPartAlternatePin *pin = alternate_pin(m->record, alternate,
                                                      symbol->pins[i].number);
        if (pin == NULL || !alternate_accepts(m->record, pin->function,
                                              symbol->pins[i].name)) {
            return false;
        }
        count++;
    }
    return (bool)(count > 0U && count == alternate->pin_count);
}

static void find_alternate(Matcher *m)
{
    for (size_t i = 0U; i < m->record->alternate_count; ++i) {
        const CpPartAlternate *alternate = &m->record->alternates[i];
        if (alternate_matches(m, alternate)) {
            put(m->match->alternate, sizeof m->match->alternate,
                alternate->name);
            return;
        }
    }
}

static void find_missing(Matcher *m)
{
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        if (!m->seen[i]) {
            const CpPartPad *pad = &m->record->pads[i];
            const Difference d = {"missing_pin", pad->number,
                                  m->record->pins[pad->pin].function, ""};
            add_finding(&m->match->findings, &d, false);
        }
    }
}

static CpMatchStatus match_style(Matcher *m, bool detail)
{
    const CpKlibSymbol *symbol = m->symbol;
    CpFindings *findings = &m->match->findings;
    findings->mismatch = false;
    findings->open = false;
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        m->seen[i] = false;
    }
    for (size_t i = 0U; i < symbol->pin_count; ++i) {
        if (!detail && findings->mismatch) {
            return CP_MATCH_INCOMPATIBLE;
        }
        if (in_style(m, &symbol->pins[i])) {
            compare_pin(m, i);
        }
    }
    find_missing(m);
    if (findings->mismatch) {
        return CP_MATCH_INCOMPATIBLE;
    }
    return findings->open ? CP_MATCH_UNCONFIRMED : CP_MATCH_COMPATIBLE;
}

/* The styles of one symbol use the same units. A style that does not agree
 * gives no unit numbers for the next style. */
static void clear_units(Matcher *m)
{
    for (size_t i = 0U; i <= (size_t)CP_PART_MAX_UNIT; ++i) {
        m->match->sym_unit[i] = 0U;
        m->rec_unit[i] = 0U;
    }
}

static CpMatchStatus match_styles(Matcher *m, bool detail)
{
    CpMatchStatus result = CP_MATCH_INCOMPATIBLE;
    unsigned count = m->symbol->style_count;
    for (unsigned style = 1U; style == 1U || style <= count; ++style) {
        m->style = style;
        m->match->findings.style = count > 1U ? style : 0U;
        CpMatchStatus status = match_style(m, detail);
        if (status == CP_MATCH_INCOMPATIBLE) {
            clear_units(m);
        }
        if (style == 1U) {
            result = status;
        } else if (status != result) {
            result = CP_MATCH_UNCONFIRMED;
        }
    }
    return result;
}

void cp_part_match_symbol(const CpPartRecord *record,
                          const CpKlibSymbol *symbol, bool detail,
                          CpSymbolMatch *match)
{
    if (record == NULL || symbol == NULL || match == NULL) {
        return;
    }
    cp_zero_bytes(match, sizeof *match);
    match->status = CP_MATCH_INCOMPATIBLE;
    if (!detail && (symbol->power || symbol->pin_count < record->pad_count)) {
        return;
    }
    Matcher m;
    cp_zero_bytes(&m, sizeof m);
    m.record = record;
    m.symbol = symbol;
    m.match = match;
    CpMatchStatus status = match_styles(&m, detail);
    if (symbol->power) {
        const Difference d = {"power_symbol", "", "part", "power symbol"};
        add_finding(&match->findings, &d, false);
        status = CP_MATCH_INCOMPATIBLE;
    }
    match->status = status;
    if (detail && status == CP_MATCH_INCOMPATIBLE) {
        m.style = 1U;
        find_alternate(&m);
    }
}

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

typedef struct {
    const char *text;
    size_t len;
} Slice;

/* Match with * and ?, without regard to case, as KiCad does. */
static bool wild_match(const Slice *pattern, const char *text)
{
    size_t p = 0U;
    size_t t = 0U;
    size_t star = 0U;
    size_t mark = 0U;
    bool have_star = false;
    while (text[t] != '\0') {
        if (p < pattern->len && pattern->text[p] == '*') {
            have_star = true;
            star = p;
            mark = t;
            p++;
        } else if (p < pattern->len
                   && (pattern->text[p] == '?'
                       || lower(pattern->text[p]) == lower(text[t]))) {
            p++;
            t++;
        } else if (have_star) {
            mark++;
            t = mark;
            p = star + 1U;
        } else {
            return false;
        }
    }
    while (p < pattern->len && pattern->text[p] == '*') {
        p++;
    }
    return (bool)(p == pattern->len);
}

static const char *after_colon(const char *id)
{
    for (size_t i = 0U; id[i] != '\0'; ++i) {
        if (id[i] == ':') {
            return &id[i + 1U];
        }
    }
    return id;
}

static bool filter_accepts(const Slice *filter, const char *id)
{
    for (size_t i = 0U; i < filter->len; ++i) {
        if (filter->text[i] == ':') {
            return wild_match(filter, id);
        }
    }
    return wild_match(filter, after_colon(id));
}

CpPackageFit cp_part_package_fit(const char *footprint_id, // NOLINT(bugprone-easily-swappable-parameters)
                                 const char *symbol_footprint,
                                 const char *filters)
{
    if (footprint_id == NULL || symbol_footprint == NULL || filters == NULL) {
        return CP_FIT_EXCLUDED;
    }
    if (cp_text_is(footprint_id, symbol_footprint)) {
        return CP_FIT_ACCEPTED;
    }
    bool stated = (bool)(symbol_footprint[0] != '\0');
    size_t at = 0U;
    while (filters[at] != '\0') {
        if (filters[at] == ' ') {
            at++;
            continue;
        }
        Slice filter = {&filters[at], 0U};
        while (filters[at] != '\0' && filters[at] != ' ') {
            filter.len++;
            at++;
        }
        stated = true;
        if (filter_accepts(&filter, footprint_id)) {
            return CP_FIT_ACCEPTED;
        }
    }
    return stated ? CP_FIT_EXCLUDED : CP_FIT_NOT_STATED;
}

bool cp_part_similar_name(const char *orderable_id, const char *symbol_name) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (orderable_id == NULL || symbol_name == NULL) {
        return false;
    }
    size_t i = 0U;
    while (symbol_name[i] != '\0' && orderable_id[i] != '\0'
           && (symbol_name[i] == orderable_id[i] || symbol_name[i] == 'x')) {
        i++;
    }
    return (bool)(symbol_name[i] == '\0' && i >= (size_t)SIMILAR_MIN);
}

/* Footprint */

typedef struct {
    const CpPartRecord *record;
    const CpKlibFootprint *footprint;
    CpFootprintMatch *match;
} Land;

static void length_text(char out[32], int64_t value)
{
    CpText text;
    cp_text_init(&text, out, 32U);
    uint64_t size = value < 0 ? (uint64_t)(-value) : (uint64_t)value;
    if (value < 0) {
        cp_text_char(&text, '-');
    }
    cp_text_uint(&text, size / 1000000ULL);
    cp_text_char(&text, '.');
    uint64_t rest = size % 1000000ULL;
    for (uint64_t scale = 100000ULL; scale > 0ULL; scale /= 10ULL) {
        cp_text_char(&text, (char)('0' + (int)((rest / scale) % 10ULL)));
    }
    cp_text_add(&text, " mm");
}

static bool exposed(const Land *land, const char *number)
{
    size_t pad = cp_part_find_pad(land->record, number);
    return (bool)(pad < (size_t)CP_PART_MAX_PADS
                  && land->record->pins[land->record->pads[pad].pin].exposed_pad);
}

static size_t find_land(const CpKlibFootprint *footprint, const char *number)
{
    for (size_t i = 0U; i < footprint->pad_count; ++i) {
        if (cp_text_is(footprint->pads[i].number, number)) {
            return i;
        }
    }
    return CP_KLIB_MAX_PADS;
}

static void check_pads(const Land *land)
{
    CpFindings *findings = &land->match->findings;
    size_t before = findings->count;
    for (size_t i = 0U; i < land->footprint->pad_count; ++i) {
        const char *number = land->footprint->pads[i].number;
        if (find_land(land->footprint, number) == i
            && cp_part_find_pad(land->record, number)
                >= (size_t)CP_PART_MAX_PADS) {
            const Difference d = {"unmapped_pad", number, "", number};
            add_finding(findings, &d, false);
        }
    }
    for (size_t i = 0U; i < land->record->pad_count; ++i) {
        const char *number = land->record->pads[i].number;
        if (find_land(land->footprint, number) >= (size_t)CP_KLIB_MAX_PADS) {
            const Difference d = {"missing_pad", number, number, ""};
            add_finding(findings, &d, false);
        }
    }
    land->match->pads = findings->count == before ? CP_CHECK_PASS
                                                  : CP_CHECK_FAIL;
}

static int64_t magnitude(int64_t value)
{
    return value < 0 ? -value : value;
}

/* The pitch is the smallest distance between two terminals in one row or one
 * column. Exposed pads are not terminals of a row. */
static void measure_pair(const Land *land, const CpKlibPad *left,
                         const CpKlibPad *right)
{
    int64_t dx = magnitude(left->x - right->x);
    int64_t dy = magnitude(left->y - right->y);
    int64_t step = dx > dy ? dx : dy;
    int64_t offset = dx > dy ? dy : dx;
    if (offset > SAME_LINE || cp_text_is(left->number, right->number)
        || (land->match->has_pitch && step >= land->match->pitch)
        || exposed(land, right->number)) {
        return;
    }
    land->match->has_pitch = true;
    land->match->pitch = step;
}

static void measure_pitch(const Land *land)
{
    const CpKlibFootprint *f = land->footprint;
    for (size_t i = 0U; i < f->pad_count; ++i) {
        bool terminal = !exposed(land, f->pads[i].number);
        for (size_t k = 0U; k < i && terminal; ++k) {
            measure_pair(land, &f->pads[i], &f->pads[k]);
        }
    }
}

static void check_pitch(const Land *land)
{
    measure_pitch(land);
    const CpPartPackage *package = &land->record->package;
    if (!package->has_pitch) {
        return;
    }
    if (land->match->has_pitch
        && magnitude(land->match->pitch - package->pitch) <= PITCH_TOLERANCE) {
        land->match->pitch_state = CP_CHECK_PASS;
        return;
    }
    land->match->pitch_state = CP_CHECK_FAIL;
    char expected[32];
    char actual[32] = {0};
    length_text(expected, package->pitch);
    if (land->match->has_pitch) {
        length_text(actual, land->match->pitch);
    }
    const Difference d = {"pitch_mismatch", "", expected, actual};
    add_finding(&land->match->findings, &d, false);
}

static bool near_length(int64_t left, int64_t right)
{
    return (bool)(magnitude(left - right) <= BODY_TOLERANCE);
}

static void body_text(char out[72], int64_t length, int64_t width) // NOLINT(bugprone-easily-swappable-parameters)
{
    char part[32];
    CpText text;
    cp_text_init(&text, out, 72U);
    length_text(part, length);
    cp_text_add(&text, part);
    cp_text_add(&text, " x ");
    length_text(part, width);
    cp_text_add(&text, part);
}

static void check_body(const Land *land)
{
    const CpPartPackage *package = &land->record->package;
    const CpKlibFootprint *f = land->footprint;
    if (!package->has_body) {
        return;
    }
    int64_t width = f->right - f->left;
    int64_t height = f->bottom - f->top;
    if (f->has_outline
        && ((near_length(width, package->body[0])
             && near_length(height, package->body[1]))
            || (near_length(width, package->body[1])
                && near_length(height, package->body[0])))) {
        land->match->body = CP_CHECK_PASS;
        return;
    }
    land->match->body = CP_CHECK_FAIL;
    char expected[72];
    char actual[72] = {0};
    body_text(expected, package->body[0], package->body[1]);
    if (f->has_outline) {
        body_text(actual, width, height);
    }
    const Difference d = {"body_mismatch", "", expected, actual};
    add_finding(&land->match->findings, &d, false);
}

typedef struct {
    int64_t x;
    int64_t y;
} Vector;

/* 0 for the half turn that starts at the top left, 1 for the other half. */
static int half(const Vector *v)
{
    return v->x < 0 || (v->x == 0 && v->y > 0) ? 0 : 1;
}

/* True when b follows a in the counterclockwise direction from the top. The y
 * axis of a footprint points down. */
static bool follows(const Vector *a, const Vector *b)
{
    if (half(a) != half(b)) {
        return (bool)(half(a) < half(b));
    }
    return (bool)(a->x * b->y - a->y * b->x < 0);
}

static unsigned long number_value(const char *number)
{
    unsigned long value = 0UL;
    for (size_t i = 0U; number[i] >= '0' && number[i] <= '9' && i < 9U; ++i) {
        value = value * 10UL + (unsigned long)(number[i] - '0');
    }
    return value;
}

/* Return the terminal with the smallest number above the previous number. */
static size_t next_terminal(const Land *land, unsigned long previous)
{
    size_t best = CP_PART_MAX_PADS;
    unsigned long least = 0UL;
    for (size_t i = 0U; i < land->record->pad_count; ++i) {
        const CpPartPad *pad = &land->record->pads[i];
        unsigned long value = number_value(pad->number);
        if (!land->record->pins[pad->pin].exposed_pad && value > previous
            && (best >= (size_t)CP_PART_MAX_PADS || value < least)) {
            best = i;
            least = value;
        }
    }
    return best;
}

typedef struct {
    int64_t left;
    int64_t right;
    int64_t top;
    int64_t bottom;
} Bounds;

/* The centres of the terminals, without the exposed pads. */
static Bounds terminal_bounds(const Land *land)
{
    const CpKlibFootprint *f = land->footprint;
    Bounds b = {INT64_MAX, INT64_MIN, INT64_MAX, INT64_MIN};
    for (size_t i = 0U; i < f->pad_count; ++i) {
        const CpKlibPad *pad = &f->pads[i];
        if (exposed(land, pad->number)) {
            continue;
        }
        b.left = pad->x < b.left ? pad->x : b.left;
        b.right = pad->x > b.right ? pad->x : b.right;
        b.top = pad->y < b.top ? pad->y : b.top;
        b.bottom = pad->y > b.bottom ? pad->y : b.bottom;
    }
    return b;
}

static Vector center_of(const Land *land)
{
    Bounds b = terminal_bounds(land);
    Vector center = {b.left / 2 + b.right / 2, b.top / 2 + b.bottom / 2};
    return center;
}

static Vector land_vector(const Land *land, size_t pad, const Vector *center)
{
    size_t at = find_land(land->footprint, land->record->pads[pad].number);
    const CpKlibPad *found = &land->footprint->pads[at];
    Vector v = {found->x - center->x, found->y - center->y};
    return v;
}

static void order_failure(const Land *land, size_t pad)
{
    const Difference d = {"pad_order_mismatch",
                          pad < (size_t)CP_PART_MAX_PADS
                              ? land->record->pads[pad].number : "",
                          cp_numbering_name(land->record->package.numbering),
                          "another order"};
    add_finding(&land->match->findings, &d, false);
    land->match->pad_order = CP_CHECK_FAIL;
}

/* In the counterclockwise order around the package, the direction from the
 * centre restarts exactly one time. Two swapped pads restart it more often. */
static void check_circle(const Land *land)
{
    Vector center = center_of(land);
    size_t first = next_terminal(land, 0UL);
    size_t current = first;
    size_t suspect = CP_PART_MAX_PADS;
    unsigned restarts = 0U;
    for (size_t step = 0U; step < land->record->pad_count
                           && current < (size_t)CP_PART_MAX_PADS; ++step) {
        unsigned long value = number_value(land->record->pads[current].number);
        size_t after = next_terminal(land, value);
        size_t target = after < (size_t)CP_PART_MAX_PADS ? after : first;
        Vector a = land_vector(land, current, &center);
        Vector b = land_vector(land, target, &center);
        if (!follows(&a, &b)) {
            restarts++;
            suspect = target;
        }
        current = after;
    }
    if (restarts != 1U) {
        order_failure(land, suspect);
        return;
    }
    land->match->pad_order = CP_CHECK_PASS;
}

/* The KiCad convention puts pad 1 of a two-terminal part on the left. */
static void check_two(const Land *land)
{
    size_t one = find_land(land->footprint, "1");
    size_t two = find_land(land->footprint, "2");
    if (one >= (size_t)CP_KLIB_MAX_PADS || two >= (size_t)CP_KLIB_MAX_PADS) {
        return;
    }
    if (land->footprint->pads[one].x >= land->footprint->pads[two].x) {
        order_failure(land, cp_part_find_pad(land->record, "1"));
        return;
    }
    land->match->pad_order = CP_CHECK_PASS;
}

static void check_order(const Land *land)
{
    if (land->match->pads != CP_CHECK_PASS) {
        return;
    }
    if (land->record->package.numbering == CP_NUMBERING_COUNTERCLOCKWISE) {
        check_circle(land);
    } else if (land->record->package.numbering == CP_NUMBERING_TWO_TERMINAL) {
        check_two(land);
    }
}

static int64_t area(const CpKlibPad *pad)
{
    /* Square micrometres, so that the product stays small. */
    return (magnitude(pad->width) / 1000) * (magnitude(pad->height) / 1000);
}

static int64_t largest_area(const Land *land, bool want_exposed)
{
    int64_t largest = 0;
    for (size_t i = 0U; i < land->footprint->pad_count; ++i) {
        const CpKlibPad *pad = &land->footprint->pads[i];
        if (exposed(land, pad->number) == want_exposed) {
            largest = area(pad) > largest ? area(pad) : largest;
        }
    }
    return largest;
}

static bool exposed_fail(const Land *land, const Difference *d)
{
    add_finding(&land->match->findings, d, false);
    return false;
}

/* A copper pad without a number has no pin. A heat sink pad, or a pad between
 * the terminals that is larger than each terminal, is an exposed pad. Other
 * pads, for example the mounting pads of a connector, are only counted. */
static bool unnumbered_ok(const Land *land)
{
    const Bounds b = terminal_bounds(land);
    int64_t largest = largest_area(land, false);
    for (size_t i = 0U; i < land->footprint->unnumbered_count; ++i) {
        const CpKlibPad *pad = &land->footprint->unnumbered[i];
        bool between = (bool)(pad->x >= b.left && pad->x <= b.right
                              && pad->y >= b.top && pad->y <= b.bottom);
        if (pad->heatsink
            || (!pad->through && between && area(pad) > largest)) {
            const Difference d = {"unnumbered_pad", "", "a pad number",
                pad->heatsink ? "heat sink pad" : "pad between the terminals"};
            return exposed_fail(land, &d);
        }
    }
    return true;
}

static bool marks_ok(const Land *land)
{
    for (size_t i = 0U; i < land->footprint->pad_count; ++i) {
        const CpKlibPad *pad = &land->footprint->pads[i];
        if (pad->heatsink && !exposed(land, pad->number)) {
            const Difference d = {"exposed_pad_mismatch", pad->number,
                                  "no exposed pad", "heat sink pad"};
            return exposed_fail(land, &d);
        }
    }
    return true;
}

static bool size_ok(const Land *land)
{
    bool stated = false;
    for (size_t i = 0U; i < land->record->pin_count; ++i) {
        stated = (bool)(stated || land->record->pins[i].exposed_pad);
    }
    if (stated && largest_area(land, true) <= largest_area(land, false)) {
        const Difference d = {"exposed_pad_mismatch", "", "exposed pad",
                              "no larger pad"};
        return exposed_fail(land, &d);
    }
    return true;
}

/* Compare the exposed pad statement with the heat sink mark of the footprint
 * and with the pad sizes. */
static void check_exposed(const Land *land)
{
    land->match->unnumbered = land->footprint->unnumbered_count;
    if (!marks_ok(land) || !size_ok(land) || !unnumbered_ok(land)) {
        land->match->exposed_pad = CP_CHECK_FAIL;
        return;
    }
    land->match->exposed_pad = land->match->unnumbered > 0U
        ? CP_CHECK_NOT_CHECKED : CP_CHECK_PASS;
}

void cp_part_match_footprint(const CpPartRecord *record,
                             const CpKlibFootprint *footprint,
                             CpFootprintMatch *match)
{
    if (record == NULL || footprint == NULL || match == NULL) {
        return;
    }
    cp_zero_bytes(match, sizeof *match);
    const Land land = {record, footprint, match};
    check_pads(&land);
    check_pitch(&land);
    check_body(&land);
    check_order(&land);
    check_exposed(&land);
}
