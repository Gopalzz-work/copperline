/* Tests for the current density in a thin track beside a wide way of the same net. The
 * wide way can carry the full current of the solution that has only full squares of copper,
 * so the power has an upper limit before the track has small squares. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_calc_copper_drawing.h"

/* Lengths are in mm. The wide way goes up from a pad, to the right, and down to the other
 * pad. The track goes straight from pad to pad. */
typedef struct {
    double width; /* Of the track. */
    double length;
    double wide; /* The width of the pads and of the wide way. */
    double height;
    double window;
    double edge;
    double target;
    double turn;
    uint32_t max_cells;
    uint8_t layer; /* Of the track. */
    bool known;    /* The squares can be small enough for the track. */
} Track;

static CpCopperAnswer answer;
static CpCopperAnswer other;

static CpCopperNet draw_track(const Track *track)
{
    const double left = track->wide + track->length;
    const double right = left + track->wide;
    const double top = track->height;
    clear_drawing(track->turn);
    add_shape(box(0U, 0.0, 0.0, track->wide, top));
    add_shape(box(0U, 0.0, top - track->wide, right, top));
    add_shape(box(0U, left, 0.0, right, top));
    add_shape(box(track->layer, 0.5 * track->wide, 0.5 - 0.5 * track->width,
                  right - 0.5 * track->wide, 0.5 + 0.5 * track->width));
    if (track->layer > 0U) {
        add_shape(box(track->layer, 0.0, 0.0, track->wide, 1.0));
        add_shape(box(track->layer, left, 0.0, right, 1.0));
    }
    for (uint8_t i = 0U; i <= track->layer; ++i) {
        add_pad(box(i, 0.0, 0.0, track->wide, 1.0), i, 0U);
        add_pad(box(i, left, 0.0, right, 1.0), i, 1U);
    }
    add_terminal(0.0);
    add_terminal(1.0);
    CpCopperNet net = make_net(1U + (uint32_t)track->layer, track->target);
    net.window_nm = (int32_t)lround(track->window * 1e6);
    net.edge = exactly(track->edge);
    net.max_cells = track->max_cells;
    return net;
}

/* The density in the track if the real edges are a distance beside the drawn ones. The two
 * ways have the same voltage. A corner of the wide way has 0.5589 squares, and the pads have
 * one potential. */
static double exact_density(const Track *track, double beside)
{
    const double width = track->width + 2.0 * beside;
    const double wide = track->wide + 2.0 * beside;
    const double way = 2.0 * (track->height - 0.5 * track->wide - 1.0 - 0.5 * wide)
        + track->length + track->wide - wide;
    const double squares = way / wide + 2.0 * 0.5589;
    const double ohm = 1e-3 / (1.0 / squares + width / track->length); /* 1 mohm each. */
    return ohm / (CP_COPPER_RESISTIVITY * track->length * 1e-3);
}

/* The range must contain the density for each place of the real edges. With squares that
 * are too large for the track, only the reason of the missing result is right. */
static void test_tracks(void)
{
    static const Track tracks[10] = {
        {0.237, 1.85, 0.63, 6.5, 0.32, 10e-6, 0.02, 0.0, 3161U, 1U, true},
        {0.096, 1.01, 0.96, 9.7, 0.32, 5e-6, 0.10, 0.0, 4685U, 1U, true},
        {0.153, 1.88, 0.73, 3.2, 0.48, 5e-6, 0.30, 1.5, 7436U, 0U, true},
        {0.087, 2.30, 0.49, 3.4, 0.48, 0.0, 0.10, 0.0, 7901U, 0U, true},
        {0.104, 0.99, 0.85, 4.5, 0.15, 25e-6, 0.30, 0.0, 14000U, 0U, true},
        {0.107, 0.74, 0.79, 7.9, 0.17, 0.0, 0.02, 0.68, 16762U, 0U, true},
        {0.054, 1.05, 0.99, 5.7, 0.50, 5e-6, 0.02, 0.0, 2001U, 0U, false},
        {0.030, 1.50, 0.52, 3.9, 0.34, 10e-6, 0.10, 0.59, 3169U, 0U, false},
        {0.023, 1.91, 0.51, 3.2, 0.28, 25e-6, 0.30, 0.0, 5691U, 1U, false},
        {0.095, 2.44, 0.71, 8.2, 0.18, 25e-6, 0.30, 0.4, 9301U, 1U, false}
    };
    for (size_t i = 0U; i < 10U; ++i) {
        const Track *track = &tracks[i];
        const CpCopperNet net = draw_track(track);
        cp_copper_solve(&work, &net, &answer);
        const CpCalcResult *density = &answer.density;
        printf("track of %.3f mm: %.0f to %.0f A/mm2, calculated %.0f to %.0f with %u squares\n",
               track->width, 1e-6 * exact_density(track, 1e3 * track->edge),
               1e-6 * exact_density(track, -1e3 * track->edge), 1e-6 * density->low,
               1e-6 * density->high, (unsigned)answer.sheet.cells);
        if (track->known) {
            check((bool)(contains(density, exact_density(track, 1e3 * track->edge))
                         && contains(density, exact_density(track, 0.0))
                         && contains(density, exact_density(track, -1e3 * track->edge))
                         && answer.density_layer == track->layer), "density in a thin track");
        } else {
            check((bool)(refused(density, CP_CALC_REASON_NOT_CONVERGED)
                         && strcmp(density->subject, "squares for narrow copper") == 0),
                  "a track that is thinner than its squares");
        }
        check(answer.power.state == CP_CALC_CALCULATED, "power beside a thin track");
    }
}

/* A narrow track at 45 degrees has a path of small full squares, also where it meets its
 * pads. There the first solution has no flow that shows an error. */
static void test_turned_track(void)
{
    static const double length[3] = {5.0, 10.0, 10.0};
    static const uint32_t most[3] = {8000U, 16000U, 24000U};
    for (size_t i = 0U; i < 3U; ++i) {
        clear_drawing(0.25 * test_pi);
        add_shape(box(0U, 0.0, 0.0, length[i], 0.129));
        add_pad(box(0U, 0.0, 0.0, 0.5, 0.129), 0U, 0U);
        add_pad(box(0U, length[i] - 0.5, 0.0, length[i], 0.129), 0U, 1U);
        add_terminal(0.0);
        add_terminal(1.0);
        CpCopperNet net = make_net(1U, 0.3);
        net.edge = exactly(5e-6);
        net.max_cells = most[i];
        cp_copper_solve(&work, &net, &answer);
        check((bool)(contains(&answer.drop[1], 1e-3 * (length[i] - 1.0) / 0.129)
                     && contains(&answer.density, 1.0 / (0.129e-3 * 17.241e-6))),
              "a narrow track at 45 degrees");
    }
}

static bool is_same(const CpCalcResult *a, const CpCalcResult *b)
{
    return (bool)(a->state == b->state && a->low == b->low && a->value == b->value
                  && a->high == b->high);
}

/* The memory of the solver can have any content before it starts. */
static void test_memory(void)
{
    static const Track tracks[2] = {
        {0.096, 1.01, 0.96, 9.7, 0.32, 5e-6, 0.10, 0.0, 4685U, 1U, true},
        {0.153, 1.88, 0.73, 3.2, 0.48, 5e-6, 0.30, 1.5, 7436U, 0U, true}
    };
    static const int patterns[2] = {0x5A, 0x3F};
    for (size_t i = 0U; i < 4U; ++i) {
        const CpCopperNet net = draw_track(&tracks[i / 2U]);
        (void)memset(&work, 0, sizeof work);
        cp_copper_solve(&work, &net, &answer);
        (void)memset(&work, patterns[i % 2U], sizeof work);
        cp_copper_solve(&work, &net, &other);
        check((bool)(is_same(&answer.density, &other.density)
                     && is_same(&answer.power, &other.power)
                     && is_same(&answer.drop[1], &other.drop[1])
                     && answer.density_at.x == other.density_at.x
                     && answer.density_at.y == other.density_at.y
                     && answer.sheet.cells == other.sheet.cells
                     && answer.sheet.rounds == other.sheet.rounds), "old data in the memory");
    }
}

int main(void)
{
    test_tracks();
    test_turned_track();
    test_memory();
    if (failures > 0) {
        printf("%d calc_copper_thin checks failed\n", failures);
        return 1;
    }
    printf("calc_copper_thin tests passed\n");
    return 0;
}
