#ifndef COPPERLINE_TEST_CALC_COPPER_DRAWING_H
#define COPPERLINE_TEST_CALC_COPPER_DRAWING_H

/* Drawings for the tests of board current and heat. Lengths are in mm. */
#include <stdbool.h>
#include <stdint.h>
#include "../src/calc_copper.h"

enum {
    MAX_SHAPES = 64,
    MAX_POINTS = 4096,
    MAX_CONTACTS = 64
};

typedef struct {
    CpCopperShape shapes[MAX_SHAPES];
    CpBoardPoint points[MAX_POINTS];
    CpCopperContact contacts[MAX_CONTACTS];
    CpCopperTerminal terminals[CP_SHEET_MAX_TERMINALS];
    CpCopperSheet sheets[4];
    uint32_t shape_count;
    uint32_t point_count;
    uint32_t contact_count;
    uint32_t terminal_count;
    double turn; /* All points turn around 0, in radians. */
} Drawing;

extern const double test_pi;
extern CpSheetWork work;
extern Drawing drawing;
extern int failures;

void check(bool ok, const char *label);
CpCopperRange range(double low, double high);
CpCopperRange exactly(double value);
bool contains(const CpCalcResult *result, double value);
bool refused(const CpCalcResult *result, CpCalcReason reason);
CpBoardPoint place(double x, double y);
void add_point(double x, double y);
CpCopperShape polygon(uint8_t layer, const double (*points)[2], uint32_t count);
CpCopperShape box(uint8_t layer, double left, double low, double right, double high);
CpCopperShape disc(uint8_t layer, double x, double y, double diameter);
void add_shape(CpCopperShape shape);
void add_pad(CpCopperShape area, uint8_t layer, uint32_t terminal);
void add_hole(double x, double y, double drill, uint8_t bottom, CpCopperRange plating);

/* The first terminal is the reference. */
void add_terminal(double current);

void clear_drawing(double turn);
/* Copper with a sheet resistance of 1 mohm: 20 degC and 17.241 um. */
CpCopperNet make_net(uint32_t layers, double target);
/* Solve the net and check that the two densities are NOT CHECKED. Each test uses this function, so
 * the check has all drawings and all wrong inputs. */
void solve_copper(const CpCopperNet *net, CpCopperAnswer *answer);
/* A density has no value, and no requirement can pass or fail with it. */
bool has_no_density(const CpCopperAnswer *answer);
/* True if the guide is not below 1/3 of the density and not above 3 times it. */
bool can_guide(const CpSheetGuide *guide, double density);
/* The distance of the guide from a place in the drawing, in mm. */
double distance_to(const CpSheetGuide *guide, double x, double y);

#endif
