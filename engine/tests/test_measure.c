#include <stdio.h>
#include <string.h>
#include "measure_testing.h"

/* The tests of the layout measurements. Usage: program group work-file
 * [fixtures]. fixtures is the directory fixtures/boards for the group valid, and fixtures/measure for the group fixtures. Each group is a
 * separate test, so that they can run at the same time. */

static bool run_second_half(const char *group)
{
    if (strcmp(group, "loop") == 0) {
        test_measure_loop();
    } else if (strcmp(group, "value") == 0) {
        test_measure_value();
    } else if (strcmp(group, "critical") == 0) {
        test_measure_critical();
        test_measure_ringless();
    } else if (strcmp(group, "current") == 0) {
        test_measure_current();
    } else if (strcmp(group, "heat") == 0) {
        test_measure_heat();
    } else if (strcmp(group, "protection") == 0) {
        test_measure_protection();
    } else if (strcmp(group, "isolation") == 0) {
        test_measure_isolation();
    } else if (strcmp(group, "sense") == 0) {
        test_measure_sense();
    } else if (strcmp(group, "mechanics") == 0) {
        test_measure_mechanics();
    } else if (strcmp(group, "general") == 0) {
        test_measure_general();
    } else {
        return false;
    }
    return true;
}

static bool run_family(const char *group)
{
    if (strcmp(group, "decoupling") == 0) {
        test_measure_decoupling();
    } else if (strcmp(group, "own") == 0) {
        test_measure_own();
    } else if (strcmp(group, "switching") == 0) {
        test_measure_switching();
    } else if (strcmp(group, "feedback") == 0) {
        test_measure_feedback();
    } else if (strcmp(group, "feedback_more") == 0) {
        test_measure_feedback_more();
    } else if (strcmp(group, "oscillator") == 0) {
        test_measure_oscillator();
    } else if (strcmp(group, "matching") == 0) {
        test_measure_matching();
    } else if (strcmp(group, "pair") == 0) {
        test_measure_pair();
    } else if (strcmp(group, "impedance") == 0) {
        test_measure_impedance();
    } else if (strcmp(group, "return") == 0) {
        test_measure_return();
    } else if (strcmp(group, "stackup") == 0) {
        test_measure_stackup();
    } else {
        return run_second_half(group);
    }
    return true;
}

static bool run_voltage(const char *group)
{
    if (strcmp(group, "voltage_drop") == 0) {
        test_measure_voltage_drop();
    } else if (strcmp(group, "voltage_branch") == 0) {
        test_measure_voltage_branch();
    } else if (strcmp(group, "voltage_pour") == 0) {
        test_measure_voltage_pour();
    } else if (strcmp(group, "voltage_nets") == 0) {
        test_measure_voltage_nets();
    } else if (strcmp(group, "voltage_none") == 0) {
        test_measure_voltage_none();
    } else {
        return run_family(group);
    }
    return true;
}

/* The groups that run over all rules, and the groups that need the most time. */
static bool run_long_group(const char *group)
{
    if (strcmp(group, "empty") == 0) {
        test_measure_empty();
    } else if (strcmp(group, "empty_kinds") == 0) {
        test_measure_empty_kinds();
    } else if (strcmp(group, "missing") == 0) {
        test_measure_missing();
    } else if (strcmp(group, "missing_two_layers") == 0) {
        test_measure_missing_two_layers();
    } else if (strcmp(group, "order") == 0) {
        test_measure_order();
    } else if (strcmp(group, "triangles") == 0) {
        test_measure_triangles();
    } else if (strcmp(group, "doubles") == 0) {
        test_measure_doubles();
    } else if (strcmp(group, "current_random") == 0) {
        test_measure_current_random();
    } else {
        return run_voltage(group);
    }
    return true;
}

/* Boards with a known answer. */
static bool run_boards(const char *group)
{
    if (strcmp(group, "known") == 0) {
        test_measure_known();
    } else if (strcmp(group, "doubts") == 0) {
        test_measure_doubts();
    } else if (strcmp(group, "holes") == 0) {
        test_measure_holes();
    } else if (strcmp(group, "left_out") == 0) {
        test_measure_left_out();
    } else if (strcmp(group, "planes_1") == 0) {
        test_measure_planes();
    } else if (strcmp(group, "planes_2") == 0) {
        test_measure_small_planes();
    } else if (strcmp(group, "exact") == 0) {
        test_measure_exact();
    } else if (strcmp(group, "series") == 0) {
        test_measure_series();
    } else if (strcmp(group, "zones") == 0) {
        test_measure_zones();
    } else if (strcmp(group, "usual") == 0) {
        test_measure_usual();
    } else if (strcmp(group, "ways") == 0) {
        test_measure_ways();
    } else if (strcmp(group, "necks") == 0) {
        test_measure_necks();
    } else if (strcmp(group, "touch") == 0) {
        test_measure_touch();
    } else if (strcmp(group, "sequence") == 0) {
        test_measure_sequence();
    } else if (strcmp(group, "dropped") == 0) {
        test_measure_dropped();
    } else if (strncmp(group, "hide_", 5U) == 0) {
        test_measure_hide((unsigned)(group[5] - '1'));
    } else if (strncmp(group, "fitted_", 7U) == 0) {
        test_measure_fitted((unsigned)(group[7] - '1'));
    } else if (strncmp(group, "filled_", 7U) == 0) {
        test_measure_filled((unsigned)(group[7] - '1'));
    } else if (strncmp(group, "far_", 4U) == 0) {
        test_measure_far((unsigned)(group[4] - '1'));
    } else if (strcmp(group, "boards") == 0) {
        test_measure_boards();
        test_measure_optional();
    } else if (strcmp(group, "kinds") == 0) {
        test_measure_kinds();
    } else if (strcmp(group, "library") == 0) {
        test_measure_library();
    } else if (strcmp(group, "search") == 0) {
        test_measure_search();
    } else if (strcmp(group, "shapes") == 0) {
        test_measure_shapes();
    } else {
        return run_long_group(group);
    }
    return true;
}

/* What must be true for each rule. */
static bool run_property(const char *group)
{
    if (strcmp(group, "account") == 0) {
        test_measure_account();
    } else if (strcmp(group, "worst") == 0) {
        test_measure_worst();
    } else if (strcmp(group, "samples") == 0) {
        test_measure_samples();
    } else if (strcmp(group, "samples_more") == 0) {
        test_measure_samples_more();
    } else if (strcmp(group, "less") == 0) {
        test_measure_less();
    } else if (strcmp(group, "same") == 0) {
        test_measure_same();
    } else if (strcmp(group, "unknown") == 0) {
        test_measure_unknown();
    } else {
        return run_boards(group);
    }
    return true;
}

/* All rules after edits. */
static bool run_edits(const char *group)
{
    if (strcmp(group, "edits") == 0) {
        test_measure_edits();
    } else if (strcmp(group, "edits_more") == 0) {
        test_measure_edits_more();
    } else if (strcmp(group, "edits_again") == 0) {
        test_measure_edits_again();
    } else if (strcmp(group, "edits_drop") == 0) {
        test_measure_edits_drop();
    } else if (strcmp(group, "edits_fix") == 0) {
        test_measure_edits_fix();
    } else if (strcmp(group, "edits_memory") == 0) {
        test_measure_edits_memory();
    } else if (strcmp(group, "edits_stores") == 0) {
        test_measure_edits_stores();
        test_measure_edits_layers();
        test_measure_fills();
    } else {
        return run_property(group);
    }
    return true;
}

static bool run_group(const char *group, const char *fixtures)
{
    if (strcmp(group, "base") == 0) {
        test_measure_base();
    } else if (strcmp(group, "fix") == 0) {
        test_measure_fix();
    } else if (strcmp(group, "speed") == 0) {
        test_measure_speed();
    } else if (strcmp(group, "speed_nets") == 0) {
        test_measure_speed_nets();
    } else if (strcmp(group, "valid") == 0) {
        test_measure_valid(fixtures);
    } else if (strcmp(group, "valid_more") == 0) {
        test_measure_valid_more();
    } else if (strcmp(group, "fixtures") == 0) {
        test_measure_fixtures(fixtures);
    } else if (strcmp(group, "valid_rest") == 0) {
        test_measure_valid_rest();
    } else if (strcmp(group, "valid_drop") == 0) {
        test_measure_valid_drop(fixtures);
    } else {
        return run_edits(group);
    }
    return true;
}

int main(int argc, char **argv)
{
    if (argc != 3 && argc != 4) {
        (void)fprintf(stderr, "Usage: %s group work-file [fixtures]\n", argv[0]);
        return 2;
    }
    mt_start(argv[2]);
    if (!run_group(argv[1], argc == 4 ? argv[3] : "fixtures/boards")) {
        (void)fprintf(stderr, "There is no group %s.\n", argv[1]);
        return 2;
    }
    if (mt_failures() != 0) {
        printf("%d checks failed.\n", mt_failures());
        return 1;
    }
    printf("PASS measure %s\n", argv[1]);
    return 0;
}
