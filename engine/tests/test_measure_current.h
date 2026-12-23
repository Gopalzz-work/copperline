#ifndef COPPERLINE_TEST_MEASURE_CURRENT_H
#define COPPERLINE_TEST_MEASURE_CURRENT_H

#include "measure_testing.h"

/* Shared parts of the tests for the current and for the heat. All numbers are in millimetres
 * if the type is double. */

CpBoardPoint ct_at(double x, double y);
CpBoardBox ct_box(double left, double top, double right, double bottom);
/* A part with one rectangular pad on the top with the number 1. */
void ct_part(const char *name, CpBoardPoint at, CpBoardPoint size, const char *net);
/* The same with a round plated pad. Its hole is half as wide. */
void ct_plated(const char *name, CpBoardPoint at, double size, const char *net);

/* Tracks and vias with a name that a fix can change. ct_clear forgets them, ct_write adds
 * them to the text of the board, and ct_fix makes the edits of the fix of an obligation. It
 * returns the number of the edits, or 0 if it does not know one of them. */
void ct_clear(void);
void ct_track(const char *name, const char *layer, CpBoardPoint from, CpBoardPoint to,
              double width);
void ct_via(const char *name, CpBoardPoint at);
/* The net of the next tracks and vias. The first one is VIN. A fix can add vias of the last
 * net only. */
void ct_net(const char *net);
void ct_write(void);
size_t ct_fix(uint32_t number);

/* The tests in the other files. */
void test_current_random(void);
void test_current_fix(void);
void test_current_density(void);
void test_layer_changes(void);
void test_voltage_drop(void);
void test_heat_fix(void);
void test_heat_special(void);
void test_heat_pads(void);

#endif
