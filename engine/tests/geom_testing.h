#ifndef COPPERLINE_GEOM_TESTING_H
#define COPPERLINE_GEOM_TESTING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../src/geom.h"

/* Shared parts of the copper geometry tests. */

enum {
    TEST_LAYERS = 4,
    TEST_LINKS = 32,
    TEST_STOPS = 512
};

/* The arrays of all tests. */
typedef struct {
    CpGeomMemory memory;
    CpGeomMesh layers[TEST_LAYERS];
    int64_t depth[TEST_LAYERS];
    CpGeomLink links[TEST_LINKS];
    CpGeomLinkState state[TEST_LINKS * TEST_LAYERS];
    CpGeomStop stops[TEST_STOPS];
    CpGeomNet net;
} TestBoard;

extern TestBoard board;

/* Count a failure and print the place. */
void test_check(bool ok, const char *file, int line, const char *label);
#define CHECK(ok, label) test_check((bool)(ok), __FILE__, __LINE__, (label))
int test_failures(void);

/* Start with an empty memory and no layer. */
void board_reset(void);
/* Add one finished mesh with these shapes. Return its status. */
CpGeomStatus board_layer(const CpGeomShape *shapes, uint32_t count);
void board_link(CpBoardPoint at, uint32_t layers, int32_t width);
CpGeomStatus board_net(void);

/* Compare the results with a second, simple calculation on random copper. */
void test_random_copper(void);
/* Compare necks with a circle on a grid. */
void test_moving_circle(void);
/* Wrong input, small arrays, and positions at corners. */
void test_limits(void);
/* The properties of corrected faults. */
void test_corrected_faults(void);
/* Copper that touches at only one point. */
void test_touching_areas(void);

#endif
