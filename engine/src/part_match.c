#include "part_match.h"
#include "status.h"
#include "text.h"

enum {
    PITCH_TOLERANCE = 10000,
    BODY_TOLERANCE = 150000,
    SAME_LINE = 10000,
    SIMILAR_MIN = 4
};

/* The states of a pad in the search for exchanged pins. */
enum {
    UNSEEN = 0,
    REACHED = 1,
    GROUPED = 2
};

_Static_assert((unsigned)CP_KLIB_MAX_PINS <= 65535U
               && (unsigned)CP_PART_MAX_PADS <= 65535U,
               "pin and pad indexes fit in unsigned short");

typedef struct {
    const CpPartRecord *record;
    const CpKlibSymbol *symbol;
    CpSymbolMatch *match;
    bool seen[CP_PART_MAX_PADS];
    unsigned short first[CP_PART_MAX_PADS];
    bool swapped[CP_PART_MAX_PADS];
    unsigned char mark[CP_PART_MAX_PADS];
    unsigned short next[CP_PART_MAX_PADS];
    unsigned short stack[CP_PART_MAX_PADS];
    unsigned short order[CP_PART_MAX_PADS];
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

/* A proved difference rules a symbol out. It must be one that no correct
 * symbol of the part can have. An open statement does not rule it out. An
 * electrical type or a unit is a choice of KiCad and of the record author, not
 * a statement of the data sheet. Alone it does not prove another part. */
typedef enum {
    PROVED = 0,
    OPEN = 1,
    TYPE_OR_UNIT = 2
} Weight;

static void add_finding(CpFindings *findings, const Difference *d,
                        Weight weight)
{
    if (weight == PROVED) {
        findings->mismatch = true;
    } else if (weight == OPEN) {
        findings->open = true;
    } else {
        findings->type_or_unit = true;
    }
    if (findings->style > 1U && known_finding(findings, d)) {
        return;
    }
    findings->count++;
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

static const CpPartPin *pad_pin(const Matcher *m, size_t pad)
{
    return &m->record->pins[m->record->pads[pad].pin];
}

static const char *pad_name(const Matcher *m, size_t pad)
{
    return m->symbol->pins[m->first[pad]].name;
}

/* True when the symbol gives pad a the name of the pin at pad b. */
static bool leads(const Matcher *m, size_t a, size_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpPartPin *owner = pad_pin(m, b);
    return (bool)(!cp_text_is(owner->function, pad_pin(m, a)->function)
                  && cp_part_pin_accepts(owner, pad_name(m, a)));
}

/* A signal or a supply. The other types do not say what the pin does: a passive
 * pin can also be a shield, a case, a tab or a substrate. */
static bool has_role(CpPinType type)
{
    return (bool)(type != CP_PIN_PASSIVE && type != CP_PIN_UNSPECIFIED
                  && type != CP_PIN_FREE && type != CP_PIN_NO_CONNECT
                  && type != CP_PIN_TYPE_NONE);
}

/* Start with each pad that has the name of another pin and does not have a name
 * of its own pin. A repeated name, for example a second ground pin, is not
 * here at the pad that states it correctly. */
static void start_swaps(Matcher *m)
{
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        m->swapped[i] = false;
        m->mark[i] = (unsigned char)UNSEEN;
        if (m->seen[i] && pad_name(m, i)[0] != '\0'
            && !cp_part_pin_accepts(pad_pin(m, i), pad_name(m, i))) {
            m->swapped[i] = true;
        }
    }
}

/* Return the next unseen pad to which the name at this pad leads. */
static size_t next_link(const Matcher *m, size_t pad)
{
    size_t k = m->next[pad];
    while (k < m->record->pad_count
           && (!m->swapped[k] || m->mark[k] != (unsigned char)UNSEEN
               || !leads(m, pad, k))) {
        k++;
    }
    return k;
}

static void reach(Matcher *m, size_t pad, size_t *depth)
{
    m->mark[pad] = (unsigned char)REACHED;
    m->next[pad] = 0U;
    m->stack[*depth] = (unsigned short)pad;
    *depth += 1U;
}

/* Follow the names from one pad. Add each pad to order after all pads that its
 * name reaches. Each pad enters the stack one time. */
static void follow_names(Matcher *m, size_t start, size_t *done)
{
    size_t depth = 0U;
    reach(m, start, &depth);
    while (depth > 0U) {
        size_t pad = m->stack[depth - 1U];
        size_t link = next_link(m, pad);
        if (link < m->record->pad_count) {
            m->next[pad] = (unsigned short)(link + 1U);
            reach(m, link, &depth);
        } else {
            depth--;
            m->order[*done] = (unsigned short)pad;
            *done += 1U;
        }
    }
}

/* Add each ungrouped pad whose name leads to this pad. */
static void add_sources(Matcher *m, size_t pad, size_t *count)
{
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        if (m->mark[i] == (unsigned char)REACHED && leads(m, i, pad)) {
            m->mark[i] = (unsigned char)GROUPED;
            m->stack[*count] = (unsigned short)i;
            *count += 1U;
        }
    }
}

/* Collect the pads that lead back to this pad. All of them are also reached
 * from it. A pad alone is not in a cycle. */
static void group_pads(Matcher *m, size_t start)
{
    size_t count = 1U;
    m->mark[start] = (unsigned char)GROUPED;
    m->stack[0] = (unsigned short)start;
    for (size_t at = 0U; at < count; ++at) {
        add_sources(m, m->stack[at], &count);
    }
    if (count == 1U) {
        m->swapped[start] = false;
    }
}

/* Functions changed places only when the names lead back to the first pad: A
 * has the name of B, B has the name of C and C has the name of A. A chain that
 * ends at an unknown or a repeated name is not a proof, because a symbol can
 * use other names than the data sheet. A pad on a path between two cycles is
 * in no cycle and is also not a proof. The groups are the strongly connected
 * components of the names (Kosaraju), so the work is bounded by the square of
 * the pad count. */
static void find_swaps(Matcher *m)
{
    start_swaps(m);
    if (cp_part_interchangeable(m->record)) {
        for (size_t i = 0U; i < m->record->pad_count; ++i) {
            m->swapped[i] = false;
        }
        return;
    }
    size_t done = 0U;
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        if (m->swapped[i] && m->mark[i] == (unsigned char)UNSEEN) {
            follow_names(m, i, &done);
        }
    }
    for (size_t i = done; i > 0U; --i) {
        if (m->mark[m->order[i - 1U]] == (unsigned char)REACHED) {
            group_pads(m, m->order[i - 1U]);
        }
    }
}

static bool digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool letter(char c)
{
    return (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'));
}

/* True when two names differ only in their digits or in one letter, for example
 * OUT1 and OUT2, or Zc and Zd. */
static bool index_differs(const char *a, const char *b) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    size_t k = 0U;
    size_t letters = 0U;
    while (a[i] != '\0' || b[k] != '\0') {
        if (digit(a[i])) {
            i++;
        } else if (digit(b[k])) {
            k++;
        } else if (a[i] == b[k]) {
            i++;
            k++;
        } else if (letter(a[i]) && letter(b[k]) && letters == 0U) {
            letters++;
            i++;
            k++;
        } else {
            return false;
        }
    }
    return true;
}

/* Two channels or two terminals of the same kind. Data sheets do not agree on
 * which of them is the first one. */
static bool same_kind(const CpPartPin *a, const CpPartPin *b)
{
    return (bool)(a->type == b->type && a->polarity == b->polarity
                  && index_differs(a->function, b->function));
}

/* An exchange is not a proof when the name belongs to a pin of the same kind,
 * or when the symbol pin has alternate functions. */
static bool other_label(const Matcher *m, size_t pad)
{
    if (m->symbol->pins[m->first[pad]].alternates) {
        return true;
    }
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        if (m->swapped[i] && leads(m, pad, i)
            && same_kind(pad_pin(m, pad), pad_pin(m, i))) {
            return true;
        }
    }
    return false;
}

static CpPolarity named_polarity(const char *name)
{
    static const char *const names[] = {"A", "K", "+", "-"};
    static const CpPolarity values[] = {CP_POLARITY_ANODE, CP_POLARITY_CATHODE,
        CP_POLARITY_POSITIVE, CP_POLARITY_NEGATIVE};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(name, names[i])) {
            return values[i];
        }
    }
    return CP_POLARITY_NONE;
}

static bool diode_side(CpPolarity polarity)
{
    return (bool)(polarity == CP_POLARITY_ANODE
                  || polarity == CP_POLARITY_CATHODE);
}

/* A and K are opposite, and + and - are opposite. A name such as A can also
 * have another meaning, so an opposite name stays open. */
static void compare_polarity(Matcher *m, const CpPartPin *pin,
                             const CpKlibPin *actual)
{
    CpPolarity named = named_polarity(actual->name);
    if (pin->polarity <= CP_POLARITY_NONE || named == CP_POLARITY_NONE
        || named == pin->polarity
        || diode_side(named) != diode_side(pin->polarity)) {
        return;
    }
    const Difference d = {"polarity_mismatch", actual->number,
                          cp_polarity_name(pin->polarity), actual->name};
    add_finding(&m->match->findings, &d, OPEN);
}

static void compare_name(Matcher *m, size_t pad)
{
    const CpPartPin *pin = pad_pin(m, pad);
    const CpKlibPin *actual = &m->symbol->pins[m->first[pad]];
    const char *name = actual->name;
    CpFindings *findings = &m->match->findings;
    Difference d = {"function_unconfirmed", actual->number, pin->function,
                    name};
    if (cp_part_pin_accepts(pin, name)) {
        compare_polarity(m, pin, actual);
        if (name[0] == '\0' && pin->polarity > CP_POLARITY_NONE) {
            d.code = "polarity_not_stated";
            d.expected = cp_polarity_name(pin->polarity);
            add_finding(findings, &d, OPEN);
        }
        return;
    }
    if (m->swapped[pad]) {
        d.code = "swapped_pin";
        add_finding(findings, &d, other_label(m, pad) ? OPEN : PROVED);
        return;
    }
    if (name[0] == '\0') {
        d.code = "function_not_stated";
    }
    add_finding(findings, &d, OPEN);
    compare_polarity(m, pin, actual);
}

static void compare_names(Matcher *m)
{
    find_swaps(m);
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        if (m->seen[i]) {
            compare_name(m, i);
        }
    }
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
    add_finding(&m->match->findings, &d, TYPE_OR_UNIT);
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
    const CpPartPin *pin = pad_pin(m, pad);
    const CpKlibPin *first = &m->symbol->pins[m->first[pad]];
    CpFindings *findings = &m->match->findings;
    Difference d = {"conflicting_symbol_pin", actual->number, first->name,
                    actual->name};
    if (!cp_text_is(first->name, actual->name)
        && !cp_part_pin_accepts(pin, actual->name)) {
        add_finding(findings, &d, OPEN);
    }
    if (first->type != actual->type) {
        d.expected = cp_pin_type_name(first->type);
        d.actual = cp_pin_type_name(actual->type);
        add_finding(findings, &d, TYPE_OR_UNIT);
    }
    if (first->unit != actual->unit && pin->unit != 0U) {
        char expected[16];
        char found[16];
        unit_text(expected, first->unit);
        unit_text(found, actual->unit);
        d.expected = expected;
        d.actual = found;
        add_finding(findings, &d, TYPE_OR_UNIT);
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

/* The same name or the same position as the pin at this pad. */
static bool same_terminal(const Matcher *m, size_t pad, const CpKlibPin *actual)
{
    const CpKlibPin *other = &m->symbol->pins[m->first[pad]];
    if (actual->name[0] != '\0' && cp_text_is(other->name, actual->name)) {
        return true;
    }
    return (bool)(other->unit == actual->unit && other->x == actual->x
                  && other->y == actual->y);
}

/* True when the record or the symbol has the terminal of this extra pin at
 * another number. A name or a position that the symbol repeats is one terminal,
 * for example a tab. Data sheets do not agree on the number of an exposed pad,
 * so an exposed pad that the symbol does not have can be this pin. The number
 * of a pin can differ from the number of its pad. */
static bool known_terminal(const Matcher *m, const CpKlibPin *actual)
{
    for (size_t i = 0U; i < m->record->pin_count; ++i) {
        const CpPartPin *pin = &m->record->pins[i];
        if (cp_text_is(pin->number, actual->number)
            || (pin->exposed_pad && cp_part_pin_accepts(pin, actual->name))) {
            return true;
        }
    }
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        if (m->seen[i] ? same_terminal(m, i, actual)
                       : pad_pin(m, i)->exposed_pad) {
            return true;
        }
    }
    return false;
}

/* An extra pin is a proof only when the symbol says that a signal or a supply
 * is at a terminal that the part does not have. */
static void compare_extra(Matcher *m, const CpKlibPin *actual)
{
    const Difference d = {"extra_pin", actual->number, "", actual->name};
    bool open = (bool)(actual->type == CP_PIN_NO_CONNECT
                       || actual->type == CP_PIN_FREE
                       || known_terminal(m, actual));
    if (!open) {
        m->match->numbers++;
    }
    open = (bool)(open || !has_role(actual->type)
                  || actual->number[0] == '\0');
    add_finding(&m->match->findings, &d, open ? OPEN : PROVED);
}

static void compare_pin(Matcher *m, size_t index)
{
    const CpKlibPin *actual = &m->symbol->pins[index];
    size_t pad = cp_part_find_pad(m->record, actual->number);
    if (pad >= (size_t)CP_PART_MAX_PADS) {
        compare_extra(m, actual);
        return;
    }
    if (m->first[pad] != index) {
        compare_repeat(m, pad, actual);
        return;
    }
    const CpPartPin *pin = pad_pin(m, pad);
    if (actual->type != pin->type && !stacked_passive(m, actual, pin->type)) {
        const Difference d = {"electrical_type_mismatch", actual->number,
                              cp_pin_type_name(pin->type),
                              cp_pin_type_name(actual->type)};
        add_finding(&m->match->findings, &d, TYPE_OR_UNIT);
    }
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

/* Find the first pin of this body style at each pad of the record. */
static void find_pads(Matcher *m)
{
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        m->seen[i] = false;
    }
    for (size_t i = 0U; i < m->symbol->pin_count; ++i) {
        const CpKlibPin *pin = &m->symbol->pins[i];
        size_t pad = in_style(m, pin)
            ? cp_part_find_pad(m->record, pin->number) : CP_PART_MAX_PADS;
        if (pad < (size_t)CP_PART_MAX_PADS && !m->seen[pad]) {
            m->seen[pad] = true;
            m->first[pad] = (unsigned short)i;
        }
    }
}

static bool connects_part(const Matcher *m)
{
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        if (m->seen[i] && !pad_pin(m, i)->no_connect) {
            return true;
        }
    }
    return false;
}

/* True when the symbol has another pad with the same function. */
static bool has_function(const Matcher *m, const CpPartPin *pin)
{
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        if (m->seen[i] && cp_text_is(pad_pin(m, i)->function, pin->function)) {
            return true;
        }
    }
    return false;
}

/* A symbol can leave out a pin without an internal connection, an exposed pad,
 * a shield, a case, a substrate or one of two pins with the same function. It
 * cannot leave out each pin of the part. */
static void find_missing(Matcher *m)
{
    bool connected = connects_part(m);
    for (size_t i = 0U; i < m->record->pad_count; ++i) {
        const CpPartPin *pin = pad_pin(m, i);
        if (m->seen[i]) {
            continue;
        }
        const Difference d = {"missing_pin", m->record->pads[i].number,
                              pin->function, ""};
        bool open = (bool)(pin->no_connect
                           || (connected && (pin->exposed_pad
                                             || has_function(m, pin))));
        if (!open) {
            m->match->numbers++;
        }
        open = (bool)(open || (connected && !has_role(pin->type)));
        add_finding(&m->match->findings, &d, open ? OPEN : PROVED);
    }
}

/* Only a proved difference rules a style out. */
static CpMatchStatus style_status(const Matcher *m)
{
    const CpFindings *findings = &m->match->findings;
    if (findings->mismatch) {
        return CP_MATCH_INCOMPATIBLE;
    }
    if (findings->type_or_unit) {
        m->match->type_or_unit = true;
        return CP_MATCH_UNCONFIRMED;
    }
    return findings->open ? CP_MATCH_UNCONFIRMED : CP_MATCH_COMPATIBLE;
}

static CpMatchStatus match_style(Matcher *m, bool detail)
{
    const CpKlibSymbol *symbol = m->symbol;
    CpFindings *findings = &m->match->findings;
    findings->mismatch = false;
    findings->open = false;
    findings->type_or_unit = false;
    find_pads(m);
    for (size_t i = 0U; i < symbol->pin_count; ++i) {
        if (!detail && findings->mismatch) {
            return CP_MATCH_INCOMPATIBLE;
        }
        if (in_style(m, &symbol->pins[i])) {
            compare_pin(m, i);
        }
    }
    find_missing(m);
    if (detail || !findings->mismatch) {
        compare_names(m);
    }
    return style_status(m);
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

/* Each search compares thousands of symbols, so items is not cleared: only the
 * first stored items are valid, and add_finding clears an item first. */
static void clear_match(CpSymbolMatch *match)
{
    match->status = CP_MATCH_INCOMPATIBLE;
    match->numbers = 0U;
    cp_zero_bytes(match->sym_unit, sizeof match->sym_unit);
    match->type_or_unit = false;
    match->alternate[0] = '\0';
    match->findings.stored = 0U;
    match->findings.count = 0U;
    match->findings.style = 0U;
    match->findings.mismatch = false;
    match->findings.open = false;
    match->findings.type_or_unit = false;
}

void cp_part_match_symbol(const CpPartRecord *record,
                          const CpKlibSymbol *symbol, bool detail,
                          CpSymbolMatch *match)
{
    if (record == NULL || symbol == NULL || match == NULL) {
        return;
    }
    clear_match(match);
    if (!detail && symbol->power) {
        return;
    }
    Matcher m = {0};
    m.record = record;
    m.symbol = symbol;
    m.match = match;
    CpMatchStatus status = match_styles(&m, detail);
    if (symbol->power) {
        const Difference d = {"power_symbol", "", "part", "power symbol"};
        add_finding(&match->findings, &d, PROVED);
        match->type_or_unit = false;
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
            add_finding(findings, &d, PROVED);
        }
    }
    for (size_t i = 0U; i < land->record->pad_count; ++i) {
        const char *number = land->record->pads[i].number;
        if (find_land(land->footprint, number) >= (size_t)CP_KLIB_MAX_PADS) {
            const Difference d = {"missing_pad", number, number, ""};
            add_finding(findings, &d, PROVED);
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
    add_finding(&land->match->findings, &d, PROVED);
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
    add_finding(&land->match->findings, &d, PROVED);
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
    add_finding(&land->match->findings, &d, PROVED);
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
    add_finding(&land->match->findings, d, PROVED);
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

/* True between low and high. A row has no extent across its direction. */
static bool inside(int64_t value, int64_t low, int64_t high) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(low == high || (value > low && value < high));
}

/* The record states no exposed pad, but a pad between the terminals is larger
 * than each terminal at the edge. The pad can have the number of a terminal. */
static bool large_inner_pad(const Land *land)
{
    const Bounds b = terminal_bounds(land);
    int64_t edge = 0;
    int64_t inner = 0;
    for (size_t i = 0U; i < land->footprint->pad_count; ++i) {
        const CpKlibPad *pad = &land->footprint->pads[i];
        int64_t *largest = inside(pad->x, b.left, b.right)
            && inside(pad->y, b.top, b.bottom) ? &inner : &edge;
        *largest = area(pad) > *largest ? area(pad) : *largest;
    }
    return (bool)(edge > 0 && inner > edge);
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
        || (largest_area(land, true) == 0 && large_inner_pad(land))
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
