#include "measure_work.h"
#include <math.h>

/* The inductance of the loop of a decoupling capacitor: CP_OBL_DECOUPLING_LOOP_INDUCTANCE.
 *
 * The loop goes from the supply pin along the copper to the capacitor, straight through it, and
 * along the copper back to the nearest ground pin of the same part. The part closes the loop
 * with a straight line between its two pins on the surface of the board. The loop goes through
 * the middle of each pad. Only the copper of the two nets counts, because each other copper can
 * only make the inductance smaller.
 *
 * measure_loop_bounds.c finds the ways of the current, and measure_loop_way.c makes straight
 * pieces of them. measure_loop_most.c and measure_loop_least.c calculate the bounds, and
 * measure_loop_field.c has the formulas. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SERVES = 1 << CP_OBL_ROLE_SERVES
};


/* ---- The pads of a loop --------------------------------------------------------------------- */

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* Find the pad of the capacitor and the pad of the pin that are the nearest to each other. */
static bool find_supply(CpMeasure *m, const CpMeasureObject *pin, uint32_t part,
                        CpMeasureLoopPads *pads)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    CpMeasureGap gap = {.found = false};
    bool good = true;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t own = record->first_pad + i;
        uint32_t other = 0U;
        while (m->index->pads[own].net == pin->net && cp_measure_pad_next(m, pin, &other)) {
            good = (bool)(cp_measure_gap(m, pad_ref(own), pad_ref(other), &gap) && good);
            other++;
        }
    }
    pads->capacitor[CP_LOOP_SUPPLY] = gap.one.index;
    pads->chip[CP_LOOP_SUPPLY] = gap.two.index;
    return (bool)(good && gap.found);
}

/* The distances of a ground pin: to the capacitor, and to its ground pad. */
typedef struct {
    int64_t part;
    int64_t pad;
} Distances;

static bool read_distances(CpMeasure *m, CpBoardRef ground, CpBoardRef pin,
                           Distances *distances)
{
    const CpBoardFootprint *part = &m->index->footprints[m->index->pads[ground.index].footprint];
    CpMeasureGap all = {.found = false};
    CpMeasureGap own = {.found = false};
    bool good = cp_measure_gap(m, ground, pin, &own);
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        good = (bool)(cp_measure_gap(m, pad_ref(part->first_pad + i), pin, &all) && good);
    }
    distances->part = all.distance;
    distances->pad = own.distance;
    return (bool)(good && all.found && own.found);
}

/* Find the ground pad of the capacitor: the nearest one to its supply pad. */
static bool find_ground_pad(CpMeasure *m, CpMeasureLoopPads *pads)
{
    const uint32_t ground = cp_measure_ground(m);
    const CpBoardRef supply = pad_ref(pads->capacitor[CP_LOOP_SUPPLY]);
    const CpBoardFootprint *part = &m->index->footprints[m->index->pads[supply.index].footprint];
    CpMeasureGap gap = {.found = false};
    bool good = true;
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        const uint32_t pad = part->first_pad + i;
        good = (bool)((m->index->pads[pad].net != ground
                       || cp_measure_gap(m, supply, pad_ref(pad), &gap)) && good);
    }
    pads->capacitor[CP_LOOP_GROUND] = gap.two.index;
    return (bool)(good && gap.found);
}

/* Find the ground pin of the chip that is the nearest to the capacitor. If two are equally
 * near, it is the one nearer to the ground pad. */
static void find_ground_pin(CpMeasure *m, uint32_t chip, CpMeasureLoopPads *pads)
{
    const uint32_t ground = cp_measure_ground(m);
    const CpBoardFootprint *record = &m->index->footprints[chip];
    Distances best = {INT64_MAX, INT64_MAX};
    pads->chip[CP_LOOP_GROUND] = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pin = record->first_pad + i;
        Distances next;
        if (m->index->pads[pin].net == ground
            && read_distances(m, pad_ref(pads->capacitor[CP_LOOP_GROUND]), pad_ref(pin), &next)
            && (next.part < best.part || (next.part == best.part && next.pad < best.pad))) {
            best = next;
            pads->chip[CP_LOOP_GROUND] = pin;
        }
    }
}

/* Say why a capacitor has no loop. */
static bool not_compared(CpMeasure *m, uint32_t part, const char *reason)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    cp_measure_skipped(m, 1U);
    cp_measure_say_object(m, ref);
    cp_measure_say(m, reason);
    return false;
}

static bool find_pads(CpMeasure *m, const CpMeasureObject *pin, uint32_t part,
                      CpMeasureLoopPads *pads)
{
    const uint32_t ground = cp_measure_ground(m);
    if (pin->object->kind != CP_OBL_OBJECT_PIN || ground == CP_BOARD_NONE) {
        cp_measure_incomplete(m, "The loop needs the supply pin and the name of the ground "
                                 "net.");
        return false;
    }
    if (pin->net == CP_BOARD_NONE || pin->net == ground || part == pin->part
        || !find_supply(m, pin, part, pads) || !find_ground_pad(m, pads)) {
        return not_compared(m, part, " is not between the net of the pin and the ground net.");
    }
    find_ground_pin(m, pin->part, pads);
    if (pads->chip[CP_LOOP_GROUND] == CP_BOARD_NONE) {
        return not_compared(m, pin->part, " has no ground pin.");
    }
    return true;
}

/* ---- A board without a stackup ------------------------------------------------------------- */

/* Without a stackup in the board file, only the thickness of the board is known. Make the build
 * with the thinnest or the thickest insulation at each place. In a board with two layers, the
 * thickness of the copper and of the mask changes the height by not more than MORE. */
static void use_heights(CpMeasureStack *stack, bool thick)
{
    enum { THIN = 50000, MORE = 100000, LEAST = 10000, COPPER_LOW = 17500, COPPER_HIGH = 70000 };
    const int64_t sheets = stack->copper_count > 1U ? (int64_t)stack->copper_count - 1 : 1;
    const int32_t copper = thick ? COPPER_LOW : COPPER_HIGH;
    int64_t sum = 0;
    for (uint32_t i = 1U; i < stack->copper_count; ++i) {
        sum += cp_measure_stack_between(stack, i - 1U, i);
    }
    const int64_t even = sum / sheets + (int64_t)MORE;
    const int64_t most = sum + (int64_t)MORE - (sheets - 1) * (int64_t)THIN;
    const int64_t least = sheets > 1 ? (int64_t)THIN : sum - (int64_t)MORE;
    const int64_t high = most > even ? most : even;
    const int64_t low = least > (int64_t)LEAST ? least : (int64_t)LEAST;
    for (uint32_t i = 0U; i < stack->copper_count; ++i) {
        stack->copper[i] = copper;
        stack->top[i] = (int64_t)i * ((thick ? high : low) + copper);
    }
}

/* Calculate both bounds. If the heights are not known, the lower one is for the smallest and the
 * upper one for the largest heights. */
static bool read_bounds(CpMeasure *m, const CpMeasureLoopPads *pads, CpMeasureLoopSum *sum)
{
    if (m->stack.stated) {
        return cp_measure_loop_bounds(m, pads, sum);
    }
    const CpMeasureStack stack = m->stack;
    CpMeasureLoopSum low;
    use_heights(&m->stack, false);
    bool good = cp_measure_loop_bounds(m, pads, &low);
    m->stack = stack;
    use_heights(&m->stack, true);
    good = (bool)(good && cp_measure_loop_bounds(m, pads, sum));
    m->stack = stack;
    sum->least = good ? low.least : 0.0;
    return good;
}

/* The copper near the pads is enough for most loops. */
static bool find_bounds(CpMeasure *m, const CpMeasureLoopPads *pads, CpMeasureLoopSum *sum)
{
    bool good = false;
    for (uint32_t i = 0U; !good && i < (uint32_t)CP_LOOP_TRIES; ++i) {
        good = (bool)(cp_measure_loop_read(m, pads, i) && read_bounds(m, pads, sum)
                      && !m->loop.outside);
    }
    cp_measure_trial_end(m);
    return good;
}

/* ---- The rule ---------------------------------------------------------------------------- */

/* The worst loop, and the largest bounds of all loops. */
typedef struct {
    CpMeasureLoopPads pads;
    CpMeasureLoopSum sum;
    double most;
    double least;
} Worst;

static bool measure_one(CpMeasure *m, const CpMeasureObject *pin, uint32_t part, Worst *worst)
{
    CpMeasureLoopPads pads = {{0U, 0U}, {0U, 0U}};
    CpMeasureLoopSum sum;
    if (!find_pads(m, pin, part, &pads)) {
        return false;
    }
    if (!find_bounds(m, &pads, &sum)) {
        if (m->answer->value.incomplete) {
            return false; /* The note has the reason. The loop itself can be complete. */
        }
        cp_measure_say_object(m, pad_ref(pads.capacitor[0]));
        cp_measure_say(m, " and ");
        cp_measure_say_object(m, pad_ref(pads.chip[0]));
        cp_measure_incomplete(m, m->loop.full
            ? " are too far away along the copper to calculate the loop."
            : " have no complete loop of copper.");
        return false;
    }
    /* The bounds come from separate calculations, so this finds an error in one of them. */
    if (sum.least > sum.most) {
        cp_measure_incomplete(m, "The bounds of the inductance do not agree.");
        return false;
    }
    cp_measure_examined(m, 1U);
    if (sum.most > worst->most) {
        worst->pads = pads;
        worst->sum = sum;
        worst->most = sum.most;
    }
    worst->least = fmax(worst->least, sum.least);
    cp_measure_compared(m, pin);
    cp_measure_compared_part(m, (unsigned)SUBJECT, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, part});
    return true;
}

bool cp_measure_loop_worst(CpMeasure *m, CpMeasureLoopPads *pads, double shares[3],
                           CpMeasureRange *range)
{
    Worst worst = {.most = 0.0, .least = 0.0};
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        const bool first = cp_measure_first_of_part(m, (unsigned)SUBJECT, i);
        for (uint32_t k = 0U; first && part != CP_BOARD_NONE
                 && cp_measure_object_next(m, (unsigned)SERVES, &k); ++k) {
            const bool good = measure_one(m, &m->objects[k], part, &worst);
            cp_measure_step(m, CP_MEASURE_STEP_LOOP, good);
        }
    }
    if (worst.most <= 0.0) {
        return false;
    }
    *pads = worst.pads;
    for (int i = 0; i < 3; ++i) {
        shares[i] = worst.sum.shares[i];
    }
    const int64_t most = (int64_t)ceil(worst.most * 1e6);
    const int64_t least = (int64_t)floor(worst.least * 1e6);
    const int64_t half = (most - least + 1) / 2;
    const CpMeasureRange result = {most - half, most - half, half};
    *range = result;
    return true;
}

/* Say an inductance in nH with two digits after the point. */
static void say_henry(CpMeasure *m, double value)
{
    cp_measure_say_value(m, (int64_t)floor(value * 100.0 + 0.5) * 10000, " nH");
}

/* Say which part of the loop has the largest share of the upper bound. */
static void say_largest(CpMeasure *m, const CpMeasureLoopPads *pads, const double shares[3],
                        int side)
{
    cp_measure_say(m, " The largest part of the upper value is ");
    if (shares[2] > shares[side]) {
        say_henry(m, shares[2]);
        cp_measure_say(m, " in the two parts.");
        return;
    }
    say_henry(m, shares[side]);
    cp_measure_say(m, " from ");
    cp_measure_say_object(m, pad_ref(pads->capacitor[side]));
    cp_measure_say(m, " to ");
    cp_measure_say_object(m, pad_ref(pads->chip[side]));
    cp_measure_say(m, ".");
}

void cp_measure_loop(CpMeasure *m)
{
    CpMeasureLoopPads pads;
    CpMeasureRange range;
    double shares[3];
    if (!cp_measure_loop_worst(m, &pads, shares, &range)) {
        return;
    }
    const int large = shares[1] > shares[0] ? 1 : 0;
    cp_measure_value(m, range);
    cp_measure_say(m, "The inductance of the loop is between ");
    say_henry(m, fmax(0.0, floor((double)(range.low - range.error) / 1e4) / 100.0));
    cp_measure_say(m, " and ");
    say_henry(m, ceil((double)(range.low + range.error) / 1e4) / 100.0);
    cp_measure_say(m, ".");
    if (!m->stack.stated) {
        cp_measure_say(m, " The board file has no stackup, so these are the bounds for all "
                          "possible heights of the copper layers.");
    }
    say_largest(m, &pads, shares, large);
    for (int i = 0; i < 2; ++i) {
        const int side = i == 0 ? large : 1 - large;
        const uint32_t pad = pads.capacitor[side];
        const CpMeasurePlace place = {m->index->pads[pad].position,
                                      (CpBoardLayer)cp_measure_loop_layer(m, pad), pad_ref(pad),
                                      pad_ref(pads.chip[side])};
        cp_measure_place(m, &place);
    }
}
