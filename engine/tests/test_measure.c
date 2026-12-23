#include <stdio.h>
#include <string.h>
#include "measure_testing.h"

/* The tests of the layout measurements. Usage: program group work-file. Each group is a
 * separate test, so that they can run at the same time. */

static bool run_second_half(const char *group)
{
    if (strcmp(group, "loop") == 0) {
        test_measure_loop();
    } else if (strcmp(group, "value") == 0) {
        test_measure_value();
    } else if (strcmp(group, "critical") == 0) {
        test_measure_critical();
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

static bool run_group(const char *group)
{
    if (strcmp(group, "base") == 0) {
        test_measure_base();
    } else if (strcmp(group, "fix") == 0) {
        test_measure_fix();
    } else if (strcmp(group, "speed") == 0) {
        test_measure_speed();
    } else {
        return run_family(group);
    }
    return true;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        (void)fprintf(stderr, "Usage: %s group work-file\n", argv[0]);
        return 2;
    }
    mt_start(argv[2]);
    if (!run_group(argv[1])) {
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
