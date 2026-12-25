/* A property test for the highest current density. Each seed gives a drawing with narrow copper at
 * a place that large squares can hide. The upper limit must not be below the density of a fine
 * solution by more than the target, or the density must be NOT CHECKED.
 *
 * Without arguments, the test uses a table of seeds with their fine solutions. The arguments
 * "first count" make the fine solution of each seed too. Then the test prints each wrong range
 * with its seed, and one line for each table row. It needs some seconds for each seed. */
#include <math.h>
#include <stdio.h>
#include "test_calc_copper_drawing.h"

/* Lengths are in mm. */
typedef struct {
    uint32_t seed;
    double slit;
    double bridge; /* The width of the narrow copper over the slit. */
    double arm;    /* The width of the wide copper on each side of it. */
    double length;
    double place;  /* The middle of the bridge. */
    double lean;   /* The bridge goes aside by this many times its length. */
    double window;
    double edge;   /* The tolerance. */
    double turn;
    bool rounded;  /* The bridge is a track and not a polygon. */
    uint8_t layers;
} Plan;

typedef void (*Draw)(const Plan *plan);

static uint64_t state;
static CpCopperAnswer answer;

static double pick(double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    state ^= state << 13U;
    state ^= state >> 7U;
    state ^= state << 17U;
    return low + (high - low) * (double)(state % 1000003U) / 1000003.0;
}

static double pick_ratio(double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    return exp(pick(log(low), log(high)));
}

static bool chance(double part)
{
    return (bool)(pick(0.0, 1.0) < part);
}

static CpCopperShape track(uint8_t layer, const double from[2], const double to[2], // NOLINT(bugprone-easily-swappable-parameters)
                           double width)
{
    CpCopperShape shape = disc(layer, from[0], from[1], width);
    shape.form = CP_COPPER_TRACK;
    shape.end = place(to[0], to[1]);
    return shape;
}

/* Copper from low to high that also goes into the wide copper on both sides. */
static void add_bridge(const Plan *plan, uint8_t layer, double x, double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double deep = fmin(0.3, 0.45 * (high - low) + 0.05);
    const double aside = plan->lean * (0.5 * (high - low) + deep);
    const double from[2] = {x - aside, low - deep};
    const double to[2] = {x + aside, high + deep};
    const double half = 0.5 * plan->bridge;
    const double points[4][2] = {{from[0] - half, from[1]}, {from[0] + half, from[1]},
                                 {to[0] + half, to[1]}, {to[0] - half, to[1]}};
    add_shape(plan->rounded ? track(layer, from, to, plan->bridge) : polygon(layer, points, 4U));
}

/* Two arms with a slit between them and wide copper at one end. */
static void draw_arms(const Plan *plan, uint8_t layer)
{
    const double end = plan->length + plan->arm;
    const double top = 2.0 * plan->arm + plan->slit;
    add_shape(box(layer, 0.0, 0.0, end, plan->arm));
    add_shape(box(layer, 0.0, plan->arm + plan->slit, end, top));
    add_shape(box(layer, plan->length, 0.0, end, top));
    add_bridge(plan, layer, plan->place, plan->arm, plan->arm + plan->slit);
    add_pad(box(layer, 0.0, 0.0, 1.0, plan->arm), layer, 0U);
    add_pad(box(layer, 0.0, plan->arm + plan->slit, 1.0, top), layer, 1U);
}

static void draw_hairpin(const Plan *plan)
{
    draw_arms(plan, 0U);
}

static void draw_two(const Plan *plan)
{
    Plan other = *plan;
    draw_arms(plan, 0U);
    other.bridge *= pick(0.5, 1.5);
    other.lean = pick(-1.0, 1.0);
    add_bridge(&other, 0U, pick(1.2, plan->length - 0.3), plan->arm, plan->arm + plan->slit);
}

/* The bridge ends at a pad on the other side of the slit. */
static void draw_pad(const Plan *plan)
{
    const double half = pick(0.2, 0.6);
    const double low = plan->arm + plan->slit;
    draw_arms(plan, 0U);
    add_shape(box(0U, plan->place - half, low, plan->place + half, low + 2.0 * half));
    add_pad(box(0U, plan->place - half, low, plan->place + half, low + 2.0 * half), 0U, 2U);
    add_terminal(chance(0.5) ? 0.0 : pick(-0.5, 0.5));
}

/* The bridge is only on the second layer. The first one also joins the two ends. */
static void draw_layers(const Plan *plan)
{
    const double low = -pick(0.3, 1.0) - 0.2;
    const double end = plan->length + plan->arm;
    draw_arms(plan, 1U);
    add_shape(box(0U, 0.0, low, end, -0.2));
    add_shape(box(0U, 0.0, low, 1.0, plan->arm));
    add_shape(box(0U, end - 1.0, low, end, plan->arm));
    add_pad(box(0U, 0.0, 0.0, 1.0, plan->arm), 0U, 0U);
    add_pad(box(0U, end - 1.0, 0.1, end, plan->arm), 0U, 2U);
    add_pad(box(1U, end - 1.0, 0.1, end, plan->arm), 1U, 2U);
    add_terminal(0.0);
}

/* The slit is parallel to the current: it goes along one strip, and a second strip beside it is
 * joined at the far end. */
static void draw_parallel(const Plan *plan)
{
    const double strip = pick(0.6, 2.0);
    const double slit = pick(3.0, 12.0);
    const double lead = pick(5.0, 60.0);
    const double width = pick(0.3, plan->arm);
    const double end = slit + strip + pick(2.0, 20.0);
    const double other = plan->arm + plan->slit;
    add_shape(box(0U, -lead, 0.0, 0.3, width));
    add_shape(box(0U, 0.0, 0.0, end, plan->arm));
    add_shape(box(0U, 0.0, other, slit + strip, other + strip));
    add_shape(box(0U, slit, 0.0, slit + strip, other + strip));
    add_bridge(plan, 0U, pick(0.2, 0.7 * slit), plan->arm, other);
    add_pad(box(0U, -lead, 0.0, 0.3 - lead, width), 0U, 0U);
    add_pad(box(0U, end - 0.3, 0.0, end, plan->arm), 0U, 1U);
}

/* Tracks with round ends. The end of one of them nearly meets the other arm. */
static void draw_round(const Plan *plan)
{
    const double arm = plan->arm;
    const double other = arm + plan->slit;
    const double corner[4][2] = {{0.0, 0.0}, {plan->length, 0.0}, {plan->length, other},
                                 {0.0, other}};
    const double width = pick(0.3, 1.0);
    const double from[2] = {plan->place, other};
    const double to[2] = {plan->place, 0.5 * arm + plan->slit * pick(0.3, 1.0) + 0.5 * width};
    Plan rounded = *plan;
    rounded.rounded = true;
    for (size_t i = 0U; i < 3U; ++i) {
        add_shape(track(0U, corner[i], corner[i + 1U], arm));
    }
    add_shape(track(0U, from, to, width));
    add_bridge(&rounded, 0U, plan->place, 0.5 * arm, 0.5 * arm + plan->slit);
    add_pad(box(0U, -0.3, -0.4 * arm, 0.3, 0.4 * arm), 0U, 0U);
    add_pad(box(0U, -0.3, other - 0.4 * arm, 0.3, other + 0.4 * arm), 0U, 1U);
}

/* A wide way and a narrow one from a layer through holes to the other one. */
static void draw_holes(const Plan *plan)
{
    const double arm = plan->arm;
    const double end = plan->length;
    const double other = arm + plan->slit;
    const double x = 0.6 * plan->place + 0.5;
    const double drill = pick(0.2, 0.5);
    add_shape(box(0U, 0.0, 0.0, end, arm));
    add_shape(box(1U, 0.0, other, end, other + arm));
    add_shape(box(1U, end - 1.4, arm - 1.0, end, other + 0.2));
    add_shape(disc(1U, x, arm - 0.6, drill + 0.3));
    add_hole(end - 0.8, arm - 0.5, drill, 1U, exactly(25e-6));
    add_hole(x, arm - 0.6, drill, 1U, exactly(25e-6));
    add_bridge(plan, 1U, x, arm - 0.6 + 0.5 * drill, other);
    add_pad(box(0U, 0.0, 0.0, 1.0, arm), 0U, 0U);
    add_pad(box(1U, 0.0, other, 1.0, other + arm), 1U, 1U);
}

/* A plate with a T-shaped slit. The bridge goes over its stem. */
static void draw_t_slit(const Plan *plan)
{
    const double top = 2.0 * plan->arm + 2.0;
    const double middle = 0.5 * plan->length;
    const double left = middle - 0.5 * plan->slit;
    const double right = middle + 0.5 * plan->slit;
    const double low = top - top * pick(0.4, 0.85);
    const double wide = pick(0.5, plan->length / 3.0);
    const double at = top - pick(0.1, top - low - plan->slit - 0.05);
    const double deep = 0.3;
    const double aside = plan->lean * (0.5 * plan->slit + deep);
    const double half = 0.5 * plan->bridge;
    const double plate[12][2] = {
        {0.0, 0.0}, {plan->length, 0.0}, {plan->length, top}, {right, top},
        {right, low + plan->slit}, {middle + wide, low + plan->slit}, {middle + wide, low},
        {middle - wide, low}, {middle - wide, low + plan->slit}, {left, low + plan->slit},
        {left, top}, {0.0, top}
    };
    const double bridge[4][2] = {
        {left - deep, at - half - aside}, {right + deep, at - half + aside},
        {right + deep, at + half + aside}, {left - deep, at + half - aside}
    };
    add_shape(polygon(0U, plate, 12U));
    add_shape(polygon(0U, bridge, 4U));
    add_pad(box(0U, 0.0, 0.0, 0.5, top), 0U, 0U);
    add_pad(box(0U, plan->length - 0.5, 0.0, plan->length, top), 0U, 1U);
}

/* A pad with two to four spokes in a plane. */
static void draw_relief(const Plan *plan)
{
    const double pad = pick(0.4, 1.2);
    const double gap = pad + plan->slit;
    const double end = gap + plan->arm + 1.0;
    const double half = 0.5 * plan->bridge;
    const int spokes = 2 + (int)pick(0.0, 2.999);
    add_shape(box(0U, -end, -end, end, -gap));
    add_shape(box(0U, -end, gap, end, end));
    add_shape(box(0U, -end, -end, -gap, end));
    add_shape(box(0U, gap, -end, end, end));
    add_shape(box(0U, -pad, -pad, pad, pad));
    for (int i = 0; i < spokes; ++i) {
        const double at = pick(-0.6, 0.6) * pad;
        const double low = i < 2 ? pad - 0.1 : -gap - 0.2;
        const double high = i < 2 ? gap + 0.2 : 0.1 - pad;
        add_shape(i % 2 == 0 ? box(0U, low, at - half, high, at + half)
                             : box(0U, at - half, low, at + half, high));
    }
    add_pad(chance(0.5) ? box(0U, -0.7 * pad, -0.7 * pad, 0.7 * pad, 0.7 * pad)
                        : disc(0U, 0.0, 0.0, 1.4 * pad), 0U, 1U);
    add_pad(box(0U, -end, -end, 0.3 - end, end), 0U, 0U);
}

/* Three to five tracks meet in a disc. The first one is narrow. */
static void draw_star(const Plan *plan)
{
    static const double middle[2] = {0.0, 0.0};
    const uint32_t arms = 3U + (uint32_t)pick(0.0, 2.999);
    add_shape(disc(0U, 0.0, 0.0, plan->arm));
    for (uint32_t i = 0U; i < arms; ++i) {
        const double angle = 2.0 * test_pi * (double)i / (double)arms + pick(-0.2, 0.2);
        const double length = plan->arm + pick(1.0, 12.0);
        const double width = i == 0U ? plan->bridge + 0.02 : pick(0.2, 1.0);
        const double end[2] = {length * cos(angle), length * sin(angle)};
        add_shape(track(0U, middle, end, width));
        add_shape(disc(0U, end[0], end[1], width + 0.4));
        add_pad(disc(0U, end[0], end[1], width + 0.3), 0U, i < 3U ? i : 2U);
    }
    add_terminal(chance(0.5) ? 0.0 : pick(-0.5, 0.5));
}

/* Two pours with a row of holes on each side of a gap. The other layer has a slot. */
static void draw_pours(const Plan *plan)
{
    const double top = pick(3.0, 8.0);
    const double pitch = pick(0.6, 2.0);
    const double drill = pick(0.2, 0.4);
    const double left = 0.5 * (plan->length - plan->slit);
    const double right = left + plan->slit;
    const double slot = pick(2.0, plan->length - 2.0);
    add_shape(box(0U, 0.0, 0.0, left, top));
    add_shape(box(0U, right, 0.0, plan->length, top));
    add_shape(box(1U, 0.0, 0.0, slot, top));
    add_shape(box(1U, slot + plan->slit, 0.0, plan->length, top));
    add_shape(box(1U, slot - 0.1, pick(0.3, 0.9) * top, slot + plan->slit + 0.1, top));
    for (int i = 0; i < 14 && 0.5 + pitch * (double)i < top - 0.4; ++i) {
        const double y = 0.5 + pitch * (double)i;
        add_hole(left - pick(0.6, 1.1), y, drill, 1U, exactly(25e-6));
        add_hole(right + pick(0.6, 1.1), y, drill, 1U, exactly(25e-6));
    }
    if (chance(0.5)) {
        add_shape(box(0U, left - 0.1, 0.3 * top, right + 0.1, 0.3 * top + plan->bridge));
    }
    add_pad(box(0U, 0.0, 0.0, 0.6, top), 0U, 0U);
    add_pad(box(0U, plan->length - 0.6, 0.0, plan->length, top), 0U, 1U);
}

/* Two tracks beside each other, one with a short neck. The copper beside the neck also has a
 * high density. */
static void draw_neck(const Plan *plan)
{
    const double width = pick(0.2, 1.0);
    const double other = width + 1.0;
    const double top = other + pick(0.2, 2.0);
    const double neck = width * pick(0.2, 0.85);
    const double half = 0.5 * plan->window * pick(0.05, 1.5);
    const double at = pick(3.0, plan->length - 3.0);
    const double low = pick(0.0, width - neck);
    add_shape(box(0U, 0.0, 0.0, at - half, width));
    add_shape(box(0U, at + half, 0.0, plan->length, width));
    add_shape(box(0U, at - half - 0.2, low, at + half + 0.2, low + neck));
    add_shape(box(0U, 0.0, other, plan->length, top));
    add_shape(box(0U, 0.0, 0.0, 1.0, top));
    add_shape(box(0U, plan->length - 1.0, 0.0, plan->length, top));
    add_pad(box(0U, 0.0, 0.0, 0.3, top), 0U, 0U);
    add_pad(box(0U, plan->length - 0.3, 0.0, plan->length, top), 0U, 1U);
}

/* A straight track between two points. */
static void add_link(const Plan *plan, const double from[2], const double to[2], double width) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double length = hypot(to[0] - from[0], to[1] - from[1]);
    const double side[2] = {0.5 * width * (from[1] - to[1]) / length,
                            0.5 * width * (to[0] - from[0]) / length};
    const double points[4][2] = {{from[0] - side[0], from[1] - side[1]},
                                 {to[0] - side[0], to[1] - side[1]},
                                 {to[0] + side[0], to[1] + side[1]},
                                 {from[0] + side[0], from[1] + side[1]}};
    add_shape(plan->rounded ? track(0U, from, to, width) : polygon(0U, points, 4U));
}

/* Islands on both sides of the gaps of a chain. Each has a long strip to a plate at low. */
typedef struct {
    int count;
    double pitch;
    double size;
    double base;   /* The islands start here. */
    double plate;  /* The strips end here. */
    double strip;  /* The width of the strips. */
    double strong; /* The width of the first strip and of the last one. */
} Chain;

static void add_chain(const Plan *plan, const Chain *chain, int narrow)
{
    const double middle = chain->base + 0.5 * chain->size;
    const double wide = chain->pitch - plan->slit;
    for (int i = 0; i < chain->count; ++i) {
        const double left = chain->pitch * (double)i;
        const bool last = (bool)(i == chain->count - 1);
        const double strip = fmin(i == 0 || last ? chain->strong : chain->strip, wide);
        const double at = left + 0.5 * strip;
        const double y = middle + pick(-0.3, 0.3) * chain->size;
        const double foot[2] = {at, chain->plate};
        const double head[2] = {at, middle};
        const double from[2] = {left + wide - 0.2, y};
        const double to[2] = {left + chain->pitch + 0.2, y + 0.1 * plan->lean};
        add_shape(box(0U, left, chain->base, left + wide, chain->base + chain->size));
        add_link(plan, foot, head, strip);
        if (!last) {
            const double part = i == narrow ? pick_ratio(0.02, 0.3) : pick(0.5, 1.5);
            add_link(plan, from, to, plan->bridge * part);
        }
    }
}

static Chain make_chain(const Plan *plan, int most)
{
    Chain chain = {0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    chain.count = 3 + (int)pick(0.0, (double)most - 2.001);
    chain.pitch = pick(1.5, 6.0) + plan->slit;
    chain.size = pick(1.0, 5.0);
    chain.base = pick_ratio(4.0, 100.0);
    chain.plate = -0.2;
    chain.strip = pick_ratio(0.1, 1.3);
    chain.strong = chain.strip * pick_ratio(1.0, 8.0);
    return chain;
}

/* A track in series with a plate. Weak strips and bridges make a chain of islands beside it. */
static void draw_chain(const Plan *plan)
{
    const Chain chain = make_chain(plan, 14);
    const double lead = pick_ratio(3.0, 60.0);
    const double end = chain.pitch * (double)chain.count;
    const double low = -pick(1.0, 20.0);
    const double from[2] = {-lead, 0.5 * low};
    const double to[2] = {0.2, 0.5 * low};
    add_shape(box(0U, 0.0, low, end, 0.0));
    add_link(plan, from, to, fmin(pick(0.3, 3.0), -low));
    add_chain(plan, &chain, (int)pick(0.0, (double)chain.count - 1.001));
    add_pad(box(0U, 0.2 - lead, 0.5 * low - 0.1, 0.4 - lead, 0.5 * low + 0.1), 0U, 0U);
    add_pad(box(0U, end - 0.5, low, end, 0.0), 0U, 1U);
}

/* Two chains. Bridges at their ends and between them make rings. Strips join each chain to its
 * own plate, and the current goes from plate to plate. */
static void draw_ring(const Plan *plan)
{
    const Chain first = make_chain(plan, 7);
    Chain second = first;
    const double low = -pick(1.0, 6.0);
    const double end = first.pitch * (double)first.count;
    const double wide = first.pitch - plan->slit;
    const double top = first.base + first.size;
    const double far = 2.0 * first.base + 2.0 * first.size + plan->slit;
    second.base = top + plan->slit;
    second.plate = far + 0.2;
    add_shape(box(0U, 0.0, low, end, 0.0));
    add_shape(box(0U, 0.0, far, end, far - low));
    add_chain(plan, &first, (int)pick(0.0, (double)first.count - 1.001));
    add_chain(plan, &second, (int)pick(0.0, (double)first.count - 1.001));
    for (int i = 0; i < first.count; ++i) {
        const double x = first.pitch * (double)i + pick(0.3, 0.7) * wide;
        const double from[2] = {x, top - 0.2};
        const double to[2] = {x, second.base + 0.2};
        if (i == 0 || i == first.count - 1 || chance(0.4)) {
            add_link(plan, from, to, plan->bridge * pick_ratio(0.05, 1.5));
        }
    }
    add_pad(box(0U, 0.0, low, end, low + 0.5), 0U, 0U);
    add_pad(box(0U, 0.0, far - low - 0.5, end, far - low), 0U, 1U);
}

static const struct {
    const char *name;
    Draw draw;
    uint8_t layers;
} families[] = {
    {"hairpin", draw_hairpin, 1U}, {"parallel", draw_parallel, 1U}, {"pad", draw_pad, 1U},
    {"round end", draw_round, 1U}, {"holes", draw_holes, 2U}, {"layer", draw_layers, 2U},
    {"two bridges", draw_two, 1U}, {"T slit", draw_t_slit, 1U}, {"relief", draw_relief, 1U},
    {"star", draw_star, 1U}, {"pours", draw_pours, 2U}, {"neck", draw_neck, 1U},
    {"chain", draw_chain, 1U}, {"ring", draw_ring, 1U}
};
enum {
    FAMILIES = sizeof families / sizeof families[0],
    CHAINS = 2,            /* The last families are chains and rings of islands. */
    FIRST_CHAIN = 100000   /* These seeds and larger ones give them. */
};

static uint32_t family_of(uint32_t seed)
{
    const uint32_t others = (uint32_t)FAMILIES - (uint32_t)CHAINS;
    return seed < (uint32_t)FIRST_CHAIN ? seed % others : others + seed % (uint32_t)CHAINS;
}

/* Make the drawing of a seed. */
static Plan make_plan(uint32_t seed)
{
    Plan plan = {seed, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, false, 1U};
    state = (uint64_t)seed * UINT64_C(2654435761) + UINT64_C(88172645463325252);
    for (int i = 0; i < 9; ++i) {
        (void)pick(0.0, 1.0);
    }
    plan.slit = pick_ratio(0.08, 0.8);
    plan.bridge = plan.slit * pick_ratio(0.08, 0.7);
    plan.arm = pick(1.0, 4.0);
    plan.length = pick(8.0, 40.0);
    plan.place = pick(0.3, 0.9) * plan.length;
    plan.turn = chance(0.35) ? 0.0 : pick(0.0, 0.5 * test_pi);
    plan.lean = chance(0.5) ? 0.0 : pick(-1.2, 1.2);
    plan.window = plan.slit * (chance(0.75) ? pick(0.3, 0.8) : pick(0.8, 2.0));
    plan.edge = chance(0.5) ? 0.0 : plan.bridge * pick_ratio(0.02, 0.8);
    plan.rounded = chance(0.3);
    plan.layers = families[family_of(seed)].layers;
    clear_drawing(plan.turn);
    add_terminal(0.0);
    add_terminal(1.0);
    families[family_of(seed)].draw(&plan);
    return plan;
}

static void solve(const Plan *plan, double edge, double target, uint32_t max_cells) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpCopperNet net = make_net(plan->layers, target);
    for (uint32_t i = 0U; i < plan->layers; ++i) {
        drawing.sheets[i].thickness = exactly(35e-6);
    }
    net.window_nm = (int32_t)lround(1e6 * plan->window);
    net.edge = exactly(1e-3 * edge);
    net.max_cells = max_cells;
    cp_copper_solve(&work, &net, &answer);
}

/* True if the density is not known, or if it is right. */
static bool is_right(const Plan *plan, const CpCopperRange *density, double target, // NOLINT(bugprone-easily-swappable-parameters)
                     uint32_t max_cells)
{
    solve(plan, plan->edge, target, max_cells);
    if (answer.density.state != CP_CALC_CALCULATED) {
        return true;
    }
    const bool right = (bool)(answer.density.high >= density->low * (1.0 - target)
                              && answer.density.low <= density->high * (1.0 + target));
    if (!right) {
        printf("seed %u, %s, %u squares: %.1f to %.1f A/mm2, calculated %.1f to %.1f\n",
               (unsigned)plan->seed, families[family_of(plan->seed)].name,
               (unsigned)max_cells, 1e-6 * density->low, 1e-6 * density->high,
               1e-6 * answer.density.low, 1e-6 * answer.density.high);
    }
    return right;
}

/* A seed with the density in A/mm2 of its fine solution. */
typedef struct {
    uint32_t seed;
    double density;
    double target;
    uint32_t max_cells;
    bool known; /* The squares are sufficient. */
} Row;

static const Row rows[] = {
    {204U, 139.4, 0.3, 9000U, true},
    {193U, 72.0, 0.3, 5000U, true},
    {123U, 218.8, 0.3, 9000U, false},
    {195U, 173.0, 0.3, 4000U, false},
    {137U, 97.1, 0.3, 3000U, true},
    {102U, 102.7, 0.3, 4000U, true},
    {187U, 131.1, 0.3, 5000U, true},
    {188U, 1394.5, 0.3, 6000U, true},
    {2145U, 213.5, 0.3, 4000U, false},
    {118U, 11.7, 0.3, 3000U, true},
    {446U, 279.0, 0.1, 9000U, false},
    {554U, 800.0, 0.3, 10000U, true},
    {100012U, 44.5, 0.3, 8000U, true},
    {100071U, 393.0, 0.3, 4000U, false}
};

static void test_rows(void)
{
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        const Plan plan = make_plan(rows[i].seed);
        const CpCopperRange density = exactly(1e6 * rows[i].density);
        check(is_right(&plan, &density, rows[i].target, rows[i].max_cells),
              "narrow copper in a random drawing: density");
        check((bool)(!rows[i].known || answer.density.state == CP_CALC_CALCULATED),
              "narrow copper in a random drawing: enough squares");
    }
}

/* The middle of the density in the fine solution. If its range is wide, the middle has no
 * meaning, so this gives the full range. */
static CpCopperRange find_density(void)
{
    static const double wide = 1.5;
    const double low = answer.density.low;
    const double high = answer.density.high;
    return high > wide * low ? range(low, high) : exactly(0.5 * (low + high));
}

/* Make a fine solution of each seed and compare it with those of fewer squares. */
static void search(uint32_t first, uint32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const uint32_t cells[] = {4000U, 9000U, 20000U, 0U};
    uint32_t known[FAMILIES][sizeof cells / sizeof cells[0]] = {{0U}};
    uint32_t used[FAMILIES] = {0U};
    for (uint32_t seed = first; seed - first < count; ++seed) {
        const Plan plan = make_plan(seed);
        solve(&plan, 0.0, 0.05, 0U);
        if (answer.density.state != CP_CALC_CALCULATED) {
            printf("seed %u: no fine solution\n", (unsigned)seed);
            continue;
        }
        const CpCopperRange density = find_density();
        printf("{%uU, %.1f to %.1f,", (unsigned)seed, 1e-6 * density.low, 1e-6 * density.high);
        used[family_of(seed)]++;
        for (size_t i = 0U; i < sizeof cells / sizeof cells[0]; ++i) {
            check(is_right(&plan, &density, i % 2U == 0U ? 0.3 : 0.1, cells[i]), "random drawing");
            const bool calculated = (bool)(answer.density.state == CP_CALC_CALCULATED);
            known[family_of(seed)][i] += calculated ? 1U : 0U;
            printf(" %s", calculated ? "calculated" : "refused");
        }
        printf("}\n");
    }
    for (size_t i = 0U; i < (size_t)FAMILIES; ++i) {
        printf("SUM %s: %u drawings, calculated", families[i].name, (unsigned)used[i]);
        for (size_t k = 0U; k < sizeof cells / sizeof cells[0]; ++k) {
            printf(" %u", (unsigned)known[i][k]);
        }
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    if (argc == 3) {
        search(read_number(argv[1]), read_number(argv[2]));
    } else {
        test_rows();
    }
    if (failures > 0) {
        printf("%d calc_copper_random checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_random tests passed\n");
    return 0;
}
