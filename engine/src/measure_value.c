#include "measure_work.h"
#include <string.h>
#include "schem_values.h"

/* The capacitance of the decoupling capacitors at one pin, and their order.
 *
 * The subjects are the capacitors or their pads. Several subjects of one part are one
 * capacitor. The capacitance comes from the value of the part, such as "4u7" or
 * "100n/50V". */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SERVES = 1 << CP_OBL_ROLE_SERVES,
    CAPACITORS = CP_MEASURE_OBJECTS,
    VALUE_CAP = 128,
    DIGITS_MAX = 9,
    LARGEST_POWER = -1, /* A decoupling capacitor is smaller than ten to this power, in F. */
    POWER_MAX = 30,
    SCALE_POWER = 6, /* CP_OBL_SCALE is ten to this power. */
    TURNS = 64
};

/* One capacitor. Its capacitance is digits times ten to the power of exponent. distance is
 * that from its pad to the pin, and from is the place of the pad. slot is the part that has
 * the place that the capacitor gets from a fix. */
typedef struct {
    uint32_t part;
    uint32_t slot;
    uint32_t digits;
    int exponent;
    int64_t distance;
    int64_t error;
    CpBoardPoint from;
    CpBoardRef pad;
    CpBoardLayer layer;
    uint16_t rank;
} Capacitor;

typedef struct {
    Capacitor list[CAPACITORS];
    uint32_t count;
} Capacitors;

/* ---- Find the capacitors -------------------------------------------------------- */

static CpBoardRef part_ref(uint32_t part)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    return ref;
}

/* A capacitor that cannot be compared. The answer is then never a pass. */
static void skip(CpMeasure *m, uint32_t part, const char *reason)
{
    cp_measure_skipped(m, 1U);
    cp_measure_say_object(m, part_ref(part));
    cp_measure_say(m, reason);
}

/* The supply pin or its net. The rule is for one pin. Return NULL without one. */
static const CpMeasureObject *find_pin(CpMeasure *m)
{
    const CpMeasureObject *pin = NULL;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SERVES, &i); ++i) {
        if (pin != NULL) {
            cp_measure_incomplete(m, "The obligation names more than one supply pin.");
            return NULL;
        }
        pin = &m->objects[i];
    }
    return pin;
}

/* The nets of the two ends of a capacitor. one is the net of the pin. Return false if the
 * part is not between this net and exactly one other net. */
typedef struct {
    uint32_t one;
    uint32_t two;
} Ends;

static bool read_ends(const CpMeasure *m, const CpBoardFootprint *part, Ends *ends)
{
    bool found = false;
    bool good = (bool)(ends->one != CP_BOARD_NONE);
    ends->two = CP_BOARD_NONE;
    for (uint32_t i = 0U; good && i < part->pad_count; ++i) {
        const uint32_t net = m->index->pads[part->first_pad + i].net;
        if (net == ends->one) {
            found = true;
        } else if (net != CP_BOARD_NONE) {
            good = (bool)(ends->two == CP_BOARD_NONE || ends->two == net);
            ends->two = net;
        }
    }
    return (bool)(good && found && ends->two != CP_BOARD_NONE);
}

/* The capacitors must have the same two nets. The other net is the ground net of the
 * obligation, or else that of the first capacitor. */
static bool is_parallel(CpMeasure *m, uint32_t part, Ends *nets)
{
    Ends ends = *nets;
    if (!read_ends(m, &m->index->footprints[part], &ends)) {
        skip(m, part, " is not between the net of the pin and one other net.");
        return false;
    }
    nets->two = nets->two == CP_BOARD_NONE ? ends.two : nets->two;
    if (ends.two != nets->two) {
        skip(m, part, " is not in parallel with the other capacitors.");
        return false;
    }
    return true;
}

/* Read all capacitors that the obligation names. */
static void read_capacitors(CpMeasure *m, uint32_t net, Capacitors *all)
{
    Ends nets = {net, cp_measure_ground(m)};
    all->count = 0U;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (object->part == CP_BOARD_NONE) {
            cp_measure_skipped(m, 1U);
            cp_measure_say(m, "A subject is not a capacitor.");
            continue;
        }
        if (cp_measure_first_of_part(m, (unsigned)SUBJECT, i)
            && is_parallel(m, object->part, &nets)) {
            const Capacitor next = {.part = object->part, .slot = object->part,
                                    .rank = object->object->rank};
            all->list[all->count] = next;
            all->count++;
        }
    }
}

/* ---- The capacitance ---------------------------------------------------------------- */

/* The number has a letter such as "n" or "u". Without one and without the unit, "0.1" can be
 * a number of uF, and "104" can be a code. */
static bool has_letter(const char *text, size_t length)
{
    return (bool)(strcspn(text, "pnuUm\xC2\xCE") < length);
}

static bool is_one_of(const char *text, size_t length, const char *const *words, size_t count)
{
    bool found = false;
    for (size_t i = 0U; !found && i < count; ++i) {
        size_t k = 0U;
        while (k < length && words[i][k] != '\0'
               && (text[k] >= 'a' && text[k] <= 'z' ? text[k] - 'a' + 'A' : text[k]) == words[i][k]) {
            k++;
        }
        found = (bool)(k == length && words[i][k] == '\0');
    }
    return found;
}

/* A number with a unit for the voltage or the tolerance, such as "50V", "6V3", "2kV" or "10%". */
static bool is_rating(const char *text, size_t length)
{
    const size_t whole = strspn(text, "0123456789.");
    const char *unit = &text[whole];
    const size_t rest = whole < length ? length - whole : 0U;
    static const char *const units[] = {"V", "KV", "VDC", "VAC", "%"};
    const bool inside = (bool)(rest > 1U && (unit[0] == 'V' || unit[0] == 'v')
                               && strspn(&unit[1], "0123456789") == rest - 1U);
    return (bool)(whole > 0U && rest > 0U
                  && (inside || is_one_of(unit, rest, units, sizeof units / sizeof units[0])));
}

/* The text behind the capacitance has only its voltage, tolerance, dielectric and size. Another text can
 * change the capacitance, such as a second value in parallel or a number of parts. */
static bool is_only_rating(const char *text)
{
    static const char marks[] = " /_,;()+-~\xC2\xB1";
    static const char *const known[] = {
        "C0G", "COG", "NP0", "NPO", "X5R", "X5S", "X6S", "X6T", "X7R", "X7S", "X7T", "X8R", "X8L",
        "Y5V", "Z5U", "U2J", "CERAMIC", "MLCC", "TANT", "TANTALUM", "POLYMER", "ELECTROLYTIC", "FILM",
        "B", "C", "D", "F", "G", "J", "K", "M", "Z", "01005", "0201", "0402", "0603", "0805", "1206",
        "1210", "1808", "1812", "1825", "2010", "2220", "2225", "2512",
        /* The same sizes in the metric system. */
        "1005", "1608", "2012", "2520", "3216", "3225", "4516", "4520", "4532", "4564",
        "5025", "5750", "5764", "6332"};
    bool good = true;
    for (const char *at = text; good && *at != '\0';) {
        const size_t gap = strspn(at, marks);
        const size_t len = strcspn(&at[gap], marks);
        good = (bool)(len == 0U || is_rating(&at[gap], len)
                      || is_one_of(&at[gap], len, known, sizeof known / sizeof known[0]));
        at += gap + len;
    }
    /* Two parts in parallel. */
    return (bool)(good && strstr(text, "//") == NULL && strstr(text, "||") == NULL);
}

/* Read the value text of the part. Return false if it is not clearly a capacitance. */
static bool read_value(const CpMeasure *m, Capacitor *capacitor)
{
    char text[VALUE_CAP];
    CpAmount amount;
    size_t rest = 0U;
    const bool copied = cp_board_text_copy(
        m->index, m->index->footprints[capacitor->part].value, text, sizeof text);
    for (size_t i = 0U; copied && text[i] != '\0'; ++i) {
        if (text[i] == '_') {
            text[i] = ' '; /* As in "100n_0402". */
        }
    }
    if (!copied || !cp_amount_from_text(text, &amount, &rest)
        || (amount.unit != CP_AMOUNT_FARAD
            && (amount.unit != CP_AMOUNT_ANY || !has_letter(text, rest)))
        || amount.count == 0U || amount.count > (size_t)DIGITS_MAX
        || amount.exponent + (int)amount.count > (int)LARGEST_POWER
        || amount.exponent < -(int)POWER_MAX || !is_only_rating(&text[rest])) {
        return false;
    }
    capacitor->digits = 0U;
    capacitor->exponent = amount.exponent;
    for (size_t i = 0U; i < amount.count; ++i) {
        capacitor->digits = capacitor->digits * 10U + (uint32_t)(amount.digits[i] - '0');
    }
    return true;
}

/* Multiply a number by ten, count times. Return false if it gets too large. */
static bool raise(uint64_t *number, int count)
{
    bool fits = true;
    for (int i = 0; fits && i < count; ++i) {
        fits = (bool)(*number <= (uint64_t)INT64_MAX / 10U);
        *number = fits ? *number * 10U : *number;
    }
    return fits;
}

/* The first capacitance divided by the second one is top / bottom, multiplied by ten to the
 * power of power. Return false if the numbers are too large. */
static bool divide(const Capacitor *first, const Capacitor *second, int power, uint64_t *top,
                   uint64_t *bottom)
{
    const int steps = first->exponent - second->exponent + power;
    *top = first->digits;
    *bottom = second->digits;
    return steps > 0 ? raise(top, steps) : raise(bottom, -steps);
}

static bool is_larger(const Capacitor *first, const Capacitor *second)
{
    uint64_t top = 0U;
    uint64_t bottom = 1U;
    if (divide(first, second, 0, &top, &bottom)) {
        return (bool)(top > bottom);
    }
    return (bool)(first->exponent > second->exponent);
}

static void say_values(CpMeasure *m, const Capacitor *large, const Capacitor *small)
{
    const Capacitor *const both[2] = {large, small};
    const char *const joints[2] = {", and ", ". "};
    for (int i = 0; i < 2; ++i) {
        cp_measure_say_object(m, part_ref(both[i]->part));
        cp_measure_say(m, " has ");
        cp_measure_say_text(m, m->index->footprints[both[i]->part].value);
        cp_measure_say(m, joints[i]);
    }
}

static void place_part(CpMeasure *m, uint32_t part, uint32_t other)
{
    const CpMeasurePlace place = {
        m->index->footprints[part].position, (CpBoardLayer)CP_BOARD_NO_LAYER, part_ref(part),
        part_ref(other)};
    cp_measure_place(m, &place);
}

void cp_measure_value_ratio(CpMeasure *m)
{
    Capacitors all;
    const CpMeasureObject *pin = find_pin(m);
    const Capacitor *large = NULL;
    const Capacitor *small = NULL;
    uint64_t top = 0U;
    uint64_t bottom = 1U;
    if (pin == NULL) {
        return;
    }
    read_capacitors(m, pin->net, &all);
    for (uint32_t i = 0U; i < all.count; ++i) {
        Capacitor *next = &all.list[i];
        if (!read_value(m, next)) {
            skip(m, next->part, " has no value that is clearly a capacitance.");
            continue;
        }
        cp_measure_examined(m, 1U);
        cp_measure_compared(m, pin);
        cp_measure_compared_part(m, (unsigned)SUBJECT, part_ref(next->part));
        large = large == NULL || is_larger(next, large) ? next : large;
        small = small == NULL || is_larger(small, next) ? next : small;
    }
    if (large == NULL || small == NULL) {
        return;
    }
    if (!divide(large, small, (int)SCALE_POWER, &top, &bottom)) {
        cp_measure_incomplete(m, "The capacitances are too different to compare.");
        return;
    }
    const int64_t value = (int64_t)((top + bottom / 2U) / bottom);
    const CpMeasureRange range = {value, value, top % bottom == 0U ? 0 : 1};
    cp_measure_value(m, range);
    place_part(m, large->part, small->part);
    say_values(m, large, small);
    cp_measure_say_value(m, value, " is the ratio.");
}

/* ---- The order --------------------------------------------------------------------------- */

/* Each subject of a part must give it the same rank. */
static bool one_rank(CpMeasure *m, const Capacitor *capacitor)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        if (m->objects[i].part == capacitor->part
            && m->objects[i].object->rank != capacitor->rank) {
            skip(m, capacitor->part, " has more than one rank.");
            return false;
        }
    }
    return true;
}

/* The smallest distance from a pad of the capacitor on the net of the pin to the pin. */
static bool read_gap(CpMeasure *m, const CpMeasureObject *pin, Capacitor *capacitor)
{
    const CpBoardFootprint *part = &m->index->footprints[capacitor->part];
    CpMeasureGap gap = {.found = false};
    bool good = true;
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        const CpBoardRef from = {CP_BOARD_KIND_PAD, part->first_pad + i};
        uint32_t other = 0U;
        while (m->index->pads[from.index].net == pin->net
               && cp_measure_pad_next(m, pin, &other)) {
            const CpBoardRef to = {CP_BOARD_KIND_PAD, other};
            good = (bool)(cp_measure_gap(m, from, to, &gap) && good);
            other++;
        }
    }
    capacitor->distance = gap.distance;
    capacitor->error = cp_measure_gap_error(m, &gap);
    capacitor->from = gap.from;
    capacitor->pad = gap.one;
    capacitor->layer = gap.layer;
    return (bool)(good && gap.found);
}

/* Read the distances, and keep only the capacitors that have one. */
static bool read_order(CpMeasure *m, Capacitors *all)
{
    const CpMeasureObject *pin = find_pin(m);
    uint32_t kept = 0U;
    if (pin == NULL || pin->object->kind != CP_OBL_OBJECT_PIN) {
        cp_measure_incomplete(m, "The order needs the pin that the capacitors serve.");
        return false;
    }
    read_capacitors(m, pin->net, all);
    for (uint32_t i = 0U; i < all->count; ++i) {
        Capacitor next = all->list[i];
        if (!one_rank(m, &next)) {
            continue;
        }
        if (!read_gap(m, pin, &next)) {
            skip(m, next.part, " has no pad with copper on the net of the pin.");
            continue;
        }
        cp_measure_examined(m, 1U);
        cp_measure_compared(m, pin);
        cp_measure_compared_part(m, (unsigned)SUBJECT, part_ref(next.part));
        all->list[kept] = next;
        kept++;
    }
    all->count = kept;
    return (bool)(kept > 0U);
}

/* The capacitor is nearer than one with a smaller rank, or as near. A difference that is not
 * larger than the error is no difference. Return this other one, or NULL. */
static const Capacitor *nearer_than(const Capacitors *all, const Capacitor *own)
{
    const Capacitor *worst = NULL;
    for (uint32_t i = 0U; i < all->count; ++i) {
        const Capacitor *other = &all->list[i];
        if (other->rank < own->rank
            && own->distance <= other->distance + own->error + other->error
            && (worst == NULL || other->distance > worst->distance)) {
            worst = other;
        }
    }
    return worst;
}

static size_t count_wrong(const Capacitors *all)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < all->count; ++i) {
        count += nearer_than(all, &all->list[i]) != NULL ? 1U : 0U;
    }
    return count;
}

/* Two capacitors with an equal rank have no order, so only pairs with different ranks count. */
static bool has_order(const Capacitors *all)
{
    bool found = false;
    for (uint32_t i = 1U; i < all->count; ++i) {
        found = (bool)(found || all->list[i].rank != all->list[0].rank);
    }
    return found;
}

static void say_wrong(CpMeasure *m, const Capacitor *own, const Capacitor *other)
{
    const CpMeasurePlace place = {own->from, own->layer, own->pad, other->pad};
    cp_measure_place(m, &place);
    cp_measure_say_object(m, part_ref(own->part));
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, own->distance);
    cp_measure_say(m, " from the pin, but ");
    cp_measure_say_object(m, part_ref(other->part));
    cp_measure_say(m, " with a smaller rank is ");
    cp_measure_say_mm(m, other->distance);
    cp_measure_say(m, " from it.");
}

void cp_measure_value_order(CpMeasure *m)
{
    Capacitors all;
    if (!read_order(m, &all)) {
        return;
    }
    if (!has_order(&all) && m->answer->value.skipped == 0U) {
        cp_measure_incomplete(m, all.count < 2U ? "The order needs at least two capacitors."
                              : "All capacitors have the same rank, so they have no order.");
        return;
    }
    cp_measure_count(m, count_wrong(&all));
    for (uint32_t i = 0U; i < all.count; ++i) {
        const Capacitor *other = nearer_than(&all, &all.list[i]);
        if (other != NULL) {
            say_wrong(m, &all.list[i], other);
        }
    }
}

/* ---- Exchange capacitors -------------------------------------------------------------- */

/* The pads have the same place in their parts, the same size, the same number and the same
 * net. The parts have the same angle. */
static bool same_pad(const CpMeasure *m, const CpBoardPad *pad, const CpBoardPad *other)
{
    const CpBoardFootprint *parts = m->index->footprints;
    const CpBoardPoint one = cp_measure_apart(parts[pad->footprint].position, pad->position);
    const CpBoardPoint two = cp_measure_apart(parts[other->footprint].position,
                                              other->position);
    const CpBoardPoint size = cp_measure_apart(pad->box.min, pad->box.max);
    const CpBoardPoint need = cp_measure_apart(other->box.min, other->box.max);
    return (bool)(one.x == two.x && one.y == two.y && size.x == need.x && size.y == need.y
                  && pad->net == other->net
                  && cp_board_text_equal(m->index, pad->number, other->number));
}

/* The two parts can change places without another change: they have the same footprint, side
 * and angle, and the same pads. */
static bool can_exchange(const CpMeasure *m, const CpBoardFootprint *first,
                         const CpBoardFootprint *second)
{
    bool same = (bool)(!first->locked && !second->locked && first->bottom == second->bottom
                       && first->angle <= second->angle && first->angle >= second->angle
                       && first->pad_count == second->pad_count
                       && cp_board_text_equal(m->index, first->library_id, second->library_id));
    for (uint32_t i = 0U; same && i < first->pad_count; ++i) {
        same = same_pad(m, &m->index->pads[first->first_pad + i],
                        &m->index->pads[second->first_pad + i]);
    }
    return same;
}

/* A capacitor with a larger rank that is nearer and can change places with this one. */
static Capacitor *find_partner(const CpMeasure *m, Capacitors *all, const Capacitor *own)
{
    const CpBoardFootprint *parts = m->index->footprints;
    for (uint32_t i = 0U; i < all->count; ++i) {
        Capacitor *other = &all->list[i];
        if (other->rank > own->rank && other->distance < own->distance
            && can_exchange(m, &parts[other->part], &parts[own->part])) {
            return other;
        }
    }
    return NULL;
}

/* Exchange the places of one wrong pair. Return false if there is none that can. */
static bool exchange_one(const CpMeasure *m, Capacitors *all)
{
    for (uint32_t i = 0U; i < all->count; ++i) {
        Capacitor *own = &all->list[i];
        Capacitor *other = find_partner(m, all, own);
        if (other != NULL) {
            const Capacitor old = *own;
            own->slot = other->slot;
            own->distance = other->distance;
            own->error = other->error;
            other->slot = old.slot;
            other->distance = old.distance;
            other->error = old.error;
            return true;
        }
    }
    return false;
}

static void add_move(CpMeasure *m, const Capacitor *capacitor)
{
    CpMeasureEdit *edit = &m->fix.edits[m->fix.count];
    cp_measure_zero(edit, sizeof *edit);
    edit->kind = CP_MEASURE_EDIT_MOVE;
    edit->at = m->index->footprints[capacitor->slot].position;
    (void)cp_board_text_copy(m->index, m->index->footprints[capacitor->part].source.uuid,
                             edit->uuid, sizeof edit->uuid);
    m->fix.count++;
}

/* The pads of equal parts are at the same places after an exchange, so the traces also stay
 * connected, and the distances change places too. Each exchange puts one more pair in order,
 * so the loop ends. */
void cp_measure_fix_order(CpMeasure *m, const CpOblLimit *limit)
{
    Capacitors all;
    if (!limit->has_max || !read_order(m, &all)) {
        return;
    }
    const size_t before = count_wrong(&all);
    for (int i = 0; i < (int)TURNS && exchange_one(m, &all); ++i) {
    }
    const size_t after = count_wrong(&all);
    for (uint32_t i = 0U; after < before && i < all.count; ++i) {
        if (all.list[i].slot == all.list[i].part) {
            continue;
        }
        if (m->fix.count >= (uint32_t)CP_MEASURE_EDITS) {
            m->fix.count = 0U;
            return;
        }
        add_move(m, &all.list[i]);
    }
    m->fix.predicted = (int64_t)after * (int64_t)CP_OBL_SCALE;
}
