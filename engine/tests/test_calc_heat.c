/* Tests for the heat in a board: exact answers, published examples (O9),
 * thermal vias that move out of their pad (O4), and NOT CHECKED. */
#include <string.h>
#include "test_calc_copper.h"
#include "../src/calc_heat.h"

enum { MAX_PATCHES = 4096 };

static CpHeatAnswer answer;
static CpHeatJoule joule;
static CpHeatSheet sheets[2];
static CpCopperRange sources[4];
static CpSheetPatch patches[MAX_PATCHES];

/* Two sheets of 35 um with 1.5 mm between them. 10 W/(m2 K) on each side. */
static CpHeatBoard make_board(uint32_t source_count)
{
    CpHeatBoard board = {0};
    for (size_t i = 0U; i < 2U; ++i) {
        sheets[i].thickness = exactly(35e-6);
        sheets[i].insulation = exactly(1.5e-3);
    }
    board.drawing.shapes = drawing.shapes;
    board.drawing.shape_count = drawing.shape_count;
    board.drawing.points = drawing.points;
    board.drawing.point_count = drawing.point_count;
    board.sheets = sheets;
    board.sheet_count = 2U;
    board.contacts = drawing.contacts;
    board.contact_count = drawing.contact_count;
    board.sources = sources;
    board.source_count = source_count;
    board.copper = exactly(400.0);
    board.along = exactly(0.8);
    board.through = exactly(0.3);
    board.top = exactly(10.0);
    board.bottom = exactly(10.0);
    board.ambient = exactly(25.0);
    board.edge = exactly(0.0);
    board.target = 0.04;
    return board;
}

/* A solder area on both layers. */
static void add_through_pad(CpCopperShape area, uint32_t source)
{
    add_pad(area, 0U, source);
    drawing.contacts[drawing.contact_count - 1U].bottom = 1U;
}

/* O9, Texas Instruments SNVA419: examples of thermal resistance. */
static void test_published_slabs(void)
{
    static const struct {
        double length;
        double area;
        double conductivity;
        double printed;
        double digit;
        const char *name;
    } rows[] = {
        {1e-2, 1e-2 * 35e-6, 400.0, 71.4, 0.05, "SNVA419: square of copper"},
        {1.65e-3, 0.0, 400.0, 261.0, 0.6, "SNVA419: via"},
        {0.32e-3, 1e-4, 0.23, 13.9, 0.05, "SNVA419: square of FR-4"}
    };
    CpCalcResult result;
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        /* The drill radius is 0.1524 mm, and the plating has 17.5 um. */
        const double area = rows[i].area > 0.0 ? rows[i].area
                                               : cp_copper_plating_area(0.3048e-3, 17.5e-6);
        CpHeatSlab slab = {exactly(rows[i].length), exactly(area),
                           exactly(rows[i].conductivity)};
        cp_heat_slab(&result, &slab);
        check((bool)(result.state == CP_CALC_CALCULATED
                     && fabs(result.value - rows[i].printed) < rows[i].digit), rows[i].name);
        /* One unit changed: W/(cm K) is read as W/(m K). */
        slab.conductivity = exactly(0.01 * rows[i].conductivity);
        cp_heat_slab(&result, &slab);
        check((bool)(result.state == CP_CALC_NOT_CHECKED
                     || fabs(result.value - rows[i].printed) > rows[i].digit),
              "another unit does not match");
    }
}

static void test_published_face(void)
{
    CpCalcResult result;
    CpHeatFace face = {exactly(1e-4), exactly(10.0)};
    cp_heat_face(&result, &face);
    check((bool)(result.state == CP_CALC_CALCULATED && fabs(result.value - 1000.0) < 1e-6),
          "SNVA419: 1 cm2 to the air");
    face.area = exactly(1e-2);
    cp_heat_face(&result, &face);
    check(fabs(result.value - 1000.0) > 100.0, "SNVA419: another unit does not match");
    face.area.given = false;
    cp_heat_face(&result, &face);
    check(refused(&result, CP_CALC_REASON_MISSING_INPUT), "face: missing area");
    cp_heat_face(&result, NULL);
    check(refused(&result, CP_CALC_REASON_NOTHING_EXAMINED), "face: none");
    cp_heat_slab(&result, NULL);
    check(refused(&result, CP_CALC_REASON_NOTHING_EXAMINED), "slab: none");
}

/* O9, Incropera and DeWitt, example 9.3: a duct of 0.75 m x 0.3 m at 45 degC in
 * air at 15 degC loses 246 W for each metre, without radiation. Its lower side
 * has 2.07 W/(m2 K). */
static void test_published_air(void)
{
    CpCalcResult side;
    CpCalcResult up;
    CpCalcResult down;
    double inches = 0.0;
    CpHeatAir air = {CP_HEAT_SIDE_VERTICAL, exactly(0.3), exactly(45.0), exactly(15.0),
                     exactly(0.0)};
    cp_heat_still_air(&side, &air);
    air.side = CP_HEAT_SIDE_UP;
    air.size = exactly(0.375);
    cp_heat_still_air(&up, &air);
    air.side = CP_HEAT_SIDE_DOWN;
    cp_heat_still_air(&down, &air);
    const double loss = 30.0 * (2.0 * 0.3 * side.value + 0.75 * (up.value + down.value));
    printf("duct: sides %.2f, up %.2f, down %.2f W/(m2 K), loss %.1f W/m\n", side.value,
           up.value, down.value, loss);
    check(fabs(loss - 246.0) < 2.0, "duct: 246 W for each metre");
    check((bool)(fabs(down.value - 2.07) < 0.02 && contains(&down, 2.07)),
          "duct: coefficient of the lower side");
    check(cp_calc_quantity(0.3, "in", CP_CALC_METRE, &inches), "0.3 in");
    air.side = CP_HEAT_SIDE_VERTICAL;
    air.size = exactly(inches);
    cp_heat_still_air(&side, &air);
    check(fabs(30.0 * (2.0 * 0.3 * side.value + 0.75 * (up.value + down.value)) - 246.0) > 20.0,
          "duct: another unit does not match");
}

static void test_air_inputs(void)
{
    CpCalcResult result;
    CpHeatAir air = {CP_HEAT_SIDE_VERTICAL, exactly(0.1), exactly(75.0), exactly(25.0),
                     exactly(0.9)};
    cp_heat_still_air(&result, &air);
    /* The radiation is 0.9 * 5.67e-8 * (348.15^4 - 298.15^4) / 50. */
    const double rays = 0.9 * 5.670374419e-8 * (pow(348.15, 4.0) - pow(298.15, 4.0)) / 50.0;
    air.emissivity = exactly(0.0);
    const double both = result.value;
    cp_heat_still_air(&result, &air);
    check(fabs(both - result.value - rays) < 1e-9, "air: radiation");
    /* Holman gives 1.31 * rise^(1/3) for a high surface: 5.64 W/(m2 K). */
    air.size = exactly(1.0);
    air.surface = exactly(105.0);
    cp_heat_still_air(&result, &air);
    check(contains(&result, 1.31 * cbrt(80.0)), "air: a high surface");
    air.surface = exactly(75.0);
    air.side = CP_HEAT_SIDE_DOWN;
    air.size = exactly(0.02);
    cp_heat_still_air(&result, &air);
    check((bool)(refused(&result, CP_CALC_REASON_OUTSIDE_MODEL_RANGE) && result.given < 1e5),
          "air: a small lower side is outside the correlation");
    air.side = CP_HEAT_SIDE_UP;
    air.surface = exactly(25.0);
    cp_heat_still_air(&result, &air);
    check(refused(&result, CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "air: no difference");
    air.surface = exactly(75.0);
    air.emissivity.given = false;
    cp_heat_still_air(&result, &air);
    check(refused(&result, CP_CALC_REASON_MISSING_INPUT), "air: missing emissivity");
    cp_heat_still_air(&result, NULL);
    check(refused(&result, CP_CALC_REASON_INVALID_INPUT), "air: none");
}

/* With one source, its temperature follows from the power without a loss of
 * accuracy: the two must have the same limits. */
static bool same_limits(double heat)
{
    const CpSheetResult *sheet = &answer.sheet;
    return (bool)(sheet->low[0] * heat <= sheet->power[CP_SHEET_BEST] * (1.0 + 1e-5)
                  && sheet->high[0] * heat >= sheet->power[CP_SHEET_WORST] * (1.0 - 1e-5));
}

/* A round board with full copper and a source in its middle on both layers. The
 * answer is from the Bessel functions of the ring around the source. */
static void test_disc(void)
{
    clear_drawing(0.0);
    add_shape(disc((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, 60.0));
    add_shape(disc(0U, 0.0, 0.0, 60.0));
    add_shape(disc(1U, 0.0, 0.0, 60.0));
    add_through_pad(disc(0U, 0.0, 0.0, 10.0), 0U);
    sources[0] = exactly(1.5);
    CpHeatBoard board = make_board(1U);
    cp_heat_solve(&work, &board, &answer);
    const double rise = 1.5 * 23.3454909801771;
    check((bool)(contains(&answer.source[0], 25.0 + rise)
                 && answer.source[0].high - answer.source[0].low < 0.06 * rise),
          "disc: temperature of the source");
    check((bool)(same_limits(1.5)
                 && answer.source[0].model->error_kind == CP_CALC_ERROR_BOUND),
          "disc: limits of the power");
    check((bool)(contains(&answer.peak, 25.0 + rise)
                 && fabs((double)answer.peak_at.x) < 5.1e6
                 && fabs((double)answer.peak_at.y) < 5.1e6), "disc: place of the peak");
    check(refused(&answer.source[1], CP_CALC_REASON_NOTHING_EXAMINED), "disc: one source");
    /* Tolerances: more heat, less cooling and a warmer room. */
    sources[0] = range(1.0, 2.0);
    board.ambient = range(20.0, 30.0);
    cp_heat_solve(&work, &board, &answer);
    check((bool)(contains(&answer.source[0], 20.0 + rise / 1.5)
                 && contains(&answer.source[0], 30.0 + rise / 1.5 * 2.0)), "disc: tolerances");
}

/* Parts at both ends of a board of 60 mm x 5 mm with full copper, and a place
 * without heat in the middle. Each part covers the full width, so the heat goes
 * in one direction, as in a fin: T'' = m^2 T between the parts. */
static void test_two_parts(void)
{
    clear_drawing(0.0);
    add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, 60.0, 5.0));
    add_shape(box(0U, 0.0, 0.0, 60.0, 5.0));
    add_shape(box(1U, 0.0, 0.0, 60.0, 5.0));
    add_through_pad(box(0U, 0.0, 0.0, 4.0, 5.0), 0U);
    add_through_pad(box(0U, 56.0, 0.0, 60.0, 5.0), 1U);
    add_through_pad(box(0U, 29.95, 0.0, 30.05, 5.0), 2U);
    sources[0] = exactly(0.4);
    sources[1] = exactly(0.1);
    sources[2] = exactly(0.0);
    const CpHeatBoard board = make_board(3U);
    cp_heat_solve(&work, &board, &answer);
    const double along = 5e-3 * (2.0 * 400.0 * 35e-6 + 0.8 * 1.5e-3); /* W m/K. */
    const double cooling = 2.0 * 10.0 * 5e-3;                         /* W/(m K). */
    const double m = sqrt(cooling / along);
    const double own = cooling * 4e-3 + along * m / tanh(m * 52e-3);
    const double other = along * m / sinh(m * 52e-3);
    const double first = (0.4 * own + 0.1 * other) / (own * own - other * other);
    const double second = (0.1 * own + 0.4 * other) / (own * own - other * other);
    const double middle = (first + second) * sinh(m * 26e-3) / sinh(m * 52e-3);
    printf("two parts: rise %.2f, %.2f and %.2f K, calculated %.2f to %.2f, %.2f to %.2f and "
           "%.2f to %.2f K\n", first, second, middle, answer.source[0].low - 25.0,
           answer.source[0].high - 25.0, answer.source[1].low - 25.0,
           answer.source[1].high - 25.0, answer.source[2].low - 25.0,
           answer.source[2].high - 25.0);
    check((bool)(contains(&answer.source[0], 25.0 + first)
                 && contains(&answer.source[1], 25.0 + second)
                 && contains(&answer.source[2], 25.0 + middle)), "two parts: temperatures");
    check((bool)(answer.source[0].high - answer.source[0].low < 0.1 * first
                 && answer.source[1].high - answer.source[1].low < 0.1 * second
                 && answer.source[2].high - answer.source[2].low < 0.1 * middle),
          "two parts: ranges");
}

/* O9, SNVA419: a board with full copper on both sides has 500 K cm2/W. */
static void test_published_board(void)
{
    const double side = 39.103; /* 15.29 cm2 */
    clear_drawing(0.2);
    add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, side, side));
    add_shape(box(0U, 0.0, 0.0, side, side));
    add_shape(box(1U, 0.0, 0.0, side, side));
    add_through_pad(box(0U, 0.0, 0.0, side, side), 0U);
    sources[0] = exactly(1.0);
    const CpHeatBoard board = make_board(1U);
    cp_heat_solve(&work, &board, &answer);
    check((bool)(contains(&answer.source[0], 25.0 + 500.0 / 15.29)
                 && answer.source[0].high - answer.source[0].low < 2.0),
          "SNVA419: 15.29 cm2 for 1 W");
    /* One unit changed: the coefficient of 0.001 W/(K cm2) is read for 1 in2. */
    CpHeatBoard wrong = board;
    wrong.top = exactly(1e-3 / (0.0254 * 0.0254));
    wrong.bottom = wrong.top;
    cp_heat_solve(&work, &wrong, &answer);
    check((bool)(answer.source[0].state == CP_CALC_CALCULATED
                 && answer.source[0].low > 25.0 + 1.5 * 500.0 / 15.29),
          "SNVA419: another unit does not match");
}

/* The places of the vias. */
typedef enum {
    IN_PAD = 0,
    BESIDE_PAD = 1, /* On its island. */
    BESIDE_ISLAND = 2
} Place;

/* O4: a pad of 5 mm x 5 mm on an island of copper, 9 vias of 0.3 mm to a full
 * plane on the bottom. The edge of the pad is at x = 32.5 mm, and the edge of the
 * island at 33.5 mm. */
static void draw_pad(Place at)
{
    clear_drawing(0.0);
    add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, 60.0, 40.0));
    add_shape(box(0U, 26.5, 16.5, 33.5, 23.5));
    add_shape(box(1U, 1.0, 1.0, 59.0, 39.0));
    add_pad(box(0U, 27.5, 17.5, 32.5, 22.5), 0U, 0U);
    for (int i = 0; i < 9; ++i) {
        if (at == IN_PAD) {
            add_hole(28.8 + 1.2 * (double)(i % 3), 18.8 + 1.2 * (double)(i / 3), 0.3, 1U,
                     range(18e-6, 25e-6));
        } else {
            add_hole(at == BESIDE_PAD ? 33.0 : 34.0, 17.0 + 0.75 * (double)i, 0.3, 1U,
                     range(18e-6, 25e-6));
        }
    }
    sources[0] = exactly(1.5);
}

static void test_moved_vias(void)
{
    const CpCalcBounds limit = {CP_CALC_DEGC, false, true, 0.0, 115.0};
    draw_pad(IN_PAD);
    const CpHeatBoard board = make_board(1U);
    cp_heat_solve(&work, &board, &answer);
    printf("vias in the pad: %.1f to %.1f degC\n", answer.source[0].low, answer.source[0].high);
    check(cp_calc_judge(&answer.source[0], &limit) == CP_CALC_VERDICT_PASS,
          "O4: vias in the pad pass");
    const double inside = answer.source[0].value;
    draw_pad(BESIDE_PAD);
    const CpHeatBoard beside = make_board(1U);
    cp_heat_solve(&work, &beside, &answer);
    printf("vias beside the pad, on its island: %.1f to %.1f degC\n", answer.source[0].low,
           answer.source[0].high);
    /* The island takes the heat to the vias: no check of a temperature finds this
     * fault. The check of the layout must find it. */
    check((bool)(cp_calc_judge(&answer.source[0], &limit) == CP_CALC_VERDICT_PASS
                 && fabs(answer.source[0].value - inside) < 5.0),
          "O4: vias beside the pad, on its island, still cool it");
    draw_pad(BESIDE_ISLAND);
    CpHeatBoard moved = make_board(1U);
    moved.target = 0.1;
    cp_heat_solve(&work, &moved, &answer);
    printf("vias beside the island: %.1f to %.1f degC\n", answer.source[0].low,
           answer.source[0].high);
    check(cp_calc_judge(&answer.source[0], &limit) == CP_CALC_VERDICT_FAIL,
          "O4: vias just outside of the island fail");
    check(same_limits(1.5), "O4: limits of the power");
    check((bool)(answer.peak_layer == 0U && answer.peak_at.x > 27000000
                 && answer.peak_at.x < 33000000 && answer.peak_at.y > 17000000
                 && answer.peak_at.y < 23000000), "O4: the failure is at the pad");
    /* Four times the heat gives more than 300 degC, where no input is valid. */
    draw_pad(IN_PAD);
    const CpHeatBoard hot = make_board(1U);
    sources[0] = exactly(6.0);
    cp_heat_solve(&work, &hot, &answer);
    check((bool)(refused(&answer.source[0], CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && refused(&answer.peak, CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && answer.peak.given > 300.0), "a board that is too hot for the model");
}

/* A strip that is the full board, so that all of it has one temperature. */
static CpCopperNet draw_heater(double current)
{
    clear_drawing(0.0);
    add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER, 0.0, 0.0, 60.0, 10.0));
    add_shape(box(0U, 0.0, 0.0, 60.0, 10.0));
    add_pad(box(0U, 0.0, 0.0, 0.5, 10.0), 0U, 0U);
    add_pad(box(0U, 59.5, 0.0, 60.0, 10.0), 0U, 1U);
    add_terminal(0.0);
    add_terminal(current);
    CpCopperNet net = make_net(1U, 0.04);
    drawing.sheets[0].thickness = exactly(35e-6);
    net.window_nm = 500000;
    net.losses = patches;
    net.loss_capacity = (uint32_t)MAX_PATCHES;
    return net;
}

/* No result can stay when the other half has none: the resistance of the copper
 * needs its temperature. */
static bool joule_refused(CpCalcReason reason)
{
    return (bool)(refused(&joule.copper.power, reason) && refused(&joule.copper.drop[1], reason)
                  && refused(&joule.copper.density, reason) && refused(&joule.heat.peak, reason));
}

static void test_joule(void)
{
    CpCopperNet net = draw_heater(10.0);
    CpHeatBoard board = make_board(0U);
    board.contact_count = 0U;
    cp_heat_joule(&work, &net, &board, &joule);
    /* rise * 2 * 10 * 6e-4 = 100 * r20 * (1 + 0.00393 * (5 + rise)) */
    const double r20 = CP_COPPER_RESISTIVITY * 59.0e-3 / (10e-3 * 35e-6);
    const double cooling = 2.0 * 10.0 * 6e-4;
    const double rise = 100.0 * r20 * (1.0 + 0.00393 * 5.0) / (cooling - 100.0 * r20 * 0.00393);
    printf("heater: rise %.2f K, calculated peak %.2f to %.2f degC in %u rounds\n", rise,
           joule.heat.peak.low, joule.heat.peak.high, (unsigned)joule.rounds);
    check((bool)(contains(&joule.heat.peak, 25.0 + rise)
                 && joule.heat.peak.high < 25.0 + 1.2 * rise), "joule: temperature");
    check(contains(&joule.copper.power, rise * cooling), "joule: power");
    check((bool)(joule.copper.drop[1].model->error_kind == CP_CALC_ERROR_ESTIMATE
                 && joule.copper.power.model->error_kind == CP_CALC_ERROR_ESTIMATE
                 && joule.heat.source[0].model->error_kind == CP_CALC_ERROR_ESTIMATE),
          "joule: the results are estimates");
    board.top.given = false;
    cp_heat_joule(&work, &net, &board, &joule);
    check((bool)(joule_refused(CP_CALC_REASON_MISSING_INPUT)
                 && joule.copper.power.subject == joule.heat.peak.subject),
          "joule: a missing input of the board");
    board.top = exactly(10.0);
    board.ambient.given = false;
    cp_heat_joule(&work, &net, &board, &joule);
    check((bool)(joule_refused(CP_CALC_REASON_MISSING_INPUT)
                 && strcmp(joule.copper.power.subject, "ambient temperature") == 0
                 && strcmp(joule.heat.peak.subject, "ambient temperature") == 0),
          "joule: the ambient temperature is missing");
    board.ambient = exactly(500.0);
    cp_heat_joule(&work, &net, &board, &joule);
    check((bool)(joule_refused(CP_CALC_REASON_OUTSIDE_MODEL_RANGE)
                 && joule.copper.power.given == 500.0
                 && strcmp(joule.copper.power.limit.input, "ambient temperature") == 0),
          "joule: the ambient temperature is outside of the model");
    board.ambient = exactly(25.0);
    net.loss_capacity = 5U;
    cp_heat_joule(&work, &net, &board, &joule);
    check(joule_refused(CP_CALC_REASON_INVALID_INPUT), "joule: few places for the losses");
    /* Here the copper has no constant temperature. */
    net = draw_heater(45.0);
    cp_heat_joule(&work, &net, &board, &joule);
    check(joule_refused(CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "joule: no constant temperature");
    net.edge.given = false;
    cp_heat_joule(&work, &net, &board, &joule);
    check((bool)(joule_refused(CP_CALC_REASON_MISSING_INPUT)
                 && joule.copper.power.subject == joule.heat.peak.subject),
          "joule: a missing input of the net");
    net.losses = NULL;
    cp_heat_joule(&work, &net, &board, &joule);
    check(joule_refused(CP_CALC_REASON_INVALID_INPUT), "joule: no room");
    cp_heat_joule(&work, NULL, &board, &joule);
    check(joule_refused(CP_CALC_REASON_NOTHING_EXAMINED), "joule: no net");
    cp_heat_joule(&work, &net, &board, NULL);
}

/* The heat of a current that the caller supplies. */
static void test_board_losses(void)
{
    static const CpSheetPatch loss = {{27500000, 17500000}, 5000000, 0U, 1.5};
    draw_pad(IN_PAD);
    CpHeatBoard board = make_board(0U);
    board.contacts = &drawing.contacts[1]; /* Only the holes. */
    board.contact_count = drawing.contact_count - 1U;
    board.losses = patches;
    board.loss_count = 1U;
    board.loss_scale = exactly(1.0);
    patches[0] = loss;
    cp_heat_solve(&work, &board, &answer);
    check((bool)(answer.peak.state == CP_CALC_CALCULATED && answer.peak.low > 80.0),
          "losses: heat");
    patches[0].flow = 0.0;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "losses: no heat");
    patches[0].flow = -1.5;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "losses: negative heat");
    patches[0].flow = (double)NAN;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "losses: not a number");
    patches[0].flow = 1.5;
    board.loss_scale = range(-1.0, 1.0);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "losses: negative scale");
    board.loss_scale.given = false;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_MISSING_INPUT), "losses: missing scale");
}

/* Holes and sources that are not usable. */
static void test_board_contacts(void)
{
    draw_pad(IN_PAD);
    const CpHeatBoard good = make_board(1U);
    CpHeatBoard board = good;
    board.contacts = NULL;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "board: no contacts");
    board = good;
    board.sources = NULL;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_INVALID_INPUT), "board: no sources");
    board = good;
    drawing.contacts[1].plating.given = false;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_MISSING_INPUT), "board: hole plating");
    drawing.contacts[1].plating = exactly(1e-3);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_OUTSIDE_MODEL_RANGE),
          "board: 1 mm of plating");
    drawing.contacts[1].plating = exactly(20e-6);
    drawing.contacts[1].area = box(0U, 28.0, 18.0, 28.3, 18.3);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_INVALID_INPUT), "board: square hole");
    cp_heat_solve(NULL, &good, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "board: no memory");
}

static void test_board_inputs(void)
{
    draw_pad(IN_PAD);
    const CpHeatBoard good = make_board(1U);
    CpHeatBoard board = good;
    board.top.given = false;
    cp_heat_solve(&work, &board, &answer);
    check((bool)(refused(&answer.source[0], CP_CALC_REASON_MISSING_INPUT)
                 && refused(&answer.peak, CP_CALC_REASON_MISSING_INPUT)),
          "board: missing coefficient");
    board = good;
    board.ambient.given = false;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_MISSING_INPUT), "board: missing ambient");
    board = good;
    board.sheet_count = 1U;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_OUTSIDE_MODEL_RANGE), "board: one sheet");
    board = good;
    board.drawing.shapes = &drawing.shapes[1];
    board.drawing.shape_count = 2U;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "board: no outline");
    board = good;
    board.source_count = 0U;
    board.contact_count = 0U;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "board: no heat");
    board = good;
    sources[0] = exactly(-1.0);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_INVALID_INPUT), "board: negative heat");
    sources[0].given = false;
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_MISSING_INPUT), "board: missing heat");
    sources[0] = exactly(1.5);
    drawing.contacts[0].area = box(0U, 70.0, 0.0, 72.0, 2.0);
    cp_heat_solve(&work, &board, &answer);
    check(refused(&answer.source[0], CP_CALC_REASON_INVALID_INPUT), "board: a part beside it");
    cp_heat_solve(&work, NULL, &answer);
    check(refused(&answer.peak, CP_CALC_REASON_NOTHING_EXAMINED), "no board");
    cp_heat_solve(&work, &good, NULL);
}

int main(void)
{
    test_published_slabs();
    test_published_face();
    test_published_air();
    test_air_inputs();
    test_disc();
    test_two_parts();
    test_published_board();
    test_moved_vias();
    test_joule();
    test_board_losses();
    test_board_inputs();
    test_board_contacts();
    if (failures > 0) {
        printf("%d calc_heat checks failed\n", failures);
        return 1;
    }
    printf("calc_heat tests passed\n");
    return 0;
}
