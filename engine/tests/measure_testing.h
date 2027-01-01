#ifndef COPPERLINE_MEASURE_TESTING_H
#define COPPERLINE_MEASURE_TESTING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../src/measure.h"

/* A sanitizer makes the program slower by a factor of 10, so some tests use fewer boards then.
 * GCC and MSVC define a name for a sanitizer. Clang has __has_feature. */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define MT_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) \
    || __has_feature(memory_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define MT_SANITIZER 1
#endif
#endif

/* A loop over many examples uses each one, or each third one with a sanitizer. */
enum {
#if defined(MT_SANITIZER)
    MT_EACH = 3
#else
    MT_EACH = 1
#endif
};

/* Shared parts of the tests of the measurements. A test writes a small board as text,
 * names the objects of an obligation in one line, and compares the result:
 *
 *     mt_board();
 *     mt_two_pads("C1", "100n", (CpBoardPoint){10 * MM, 10 * MM}, 0, "VDD", "GND");
 *     mt_add("(segment ...)\n");
 *     mt_open();
 *     uint32_t item = mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE,
 *                                   "S:C1.1 V:U1.1", 0, 2 * MM);
 *     mt_expect(item, CP_OBL_FAIL, 5 * MM, 0);
 *
 * An object has a short name in place of its UUID, such as (uuid C1), with at most 16
 * letters. The UUID of each part is its reference. Each other mt_open is the next
 * revision of the same board, so the measurement is then incremental. Each result is
 * also compared with that of a new, complete measurement. */

enum {
    MM = 1000000,
    UM = 1000
};

void mt_check(bool ok, const char *file, int line, const char *label);
#define CHECK(ok, label) mt_check((bool)(ok), __FILE__, __LINE__, (label))
int mt_failures(void);

/* The UUID that a name stands for. */
void mt_uuid(const char *name, size_t len, char out[CP_OBL_UUID_CAP]);

/* The board file goes to this path. */
void mt_start(const char *path);
/* The next boards go into the file with this name, beside the file of mt_start. */
void mt_work_file(const char *name);
/* Start a new board, without a memory of the last one and its obligations. It has four
 * copper layers with a stackup and an edge from 0 to 100 mm and 0 to 80 mm. */
void mt_board(void);
/* After mt_board: another command used the memory of the engine before. */
void mt_used_memory(void);
/* Before mt_open: start the engine again without the boards before. The obligations stay. */
void mt_new_memory(void);
/* Before mt_open: start the engine again with a memory for this number of vertices of copper. The
 * obligations stay. The next comparison with a new measurement takes the complete memory. */
void mt_small_memory(uint32_t vertices);
/* The same, but only the memory for the meshes of the filled zones is small. */
void mt_small_fills(uint32_t vertices);
/* Start the text of the same board again, with another content. */
void mt_again(void);
/* The same without the edge, for a board with another shape. */
void mt_again_without_edge(void);
/* The same with an empty text, for a board with other layers. Start it with "(kicad_pcb". */
void mt_again_empty(void);

/* Let the compiler compare each format with its arguments. */
#if defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
void mt_add(const char *format, ...);
/* A part with two pads of 0.8 mm x 0.9 mm, 1.6 mm from middle to middle, and a
 * courtyard. The angle is in degrees. Pad 1 is on the left side for 0 degrees. */
void mt_two_pads(const char *name, const char *value, CpBoardPoint at, int angle,
                 const char *net_one, const char *net_two);
/* A zone with its fill: a rectangle without the holes. Each hole is a rectangle too. */
void mt_plane(const char *net, const char *layer, CpBoardBox box, const CpBoardBox *holes,
              size_t hole_count);
/* The priority of the next mt_zone only. The others have 0. */
void mt_priority(unsigned priority);
/* Only the plated pads have a thermal relief in the next mt_zone. */
void mt_relief_at_holes(void);
/* The same with a fill that is another rectangle, or without a fill for NULL. The holes are in the fill. */
void mt_zone(const char *net, const char *layer, CpBoardBox box, const CpBoardBox *fill, const CpBoardBox *holes,
             size_t hole_count);
/* A via from the top to the bottom, 0.6 mm wide with a hole of 0.3 mm. */
void mt_via(const char *name, CpBoardPoint at, const char *net);
/* Counterbores in the corner at (92, 73.5), beside the copper of so many nets that the measurement cannot keep all
 * objects without a known shape. The counterbores have this net. */
void mt_many_counterbores(const char *net);
void mt_track(const char *layer, CpBoardPoint from, CpBoardPoint to, int32_t width,
              const char *net);
/* Before mt_open: write the parts, tracks, vias, zones and shapes of the board in another order.
 * Each seed gives one order. */
void mt_shuffle(uint32_t seed);

/* The text of the board up to here. A function in measure_changes.h writes it again with a change. */
const char *mt_text(void);

/* Before mt_open: also write each board into its file. Else a board can be only in the memory. */
void mt_keep_file(void);
/* Write and open the board, and give it to the measurements. */
bool mt_open(void);
/* The same with a complete board file, which does not change. */
bool mt_open_file(const char *path);
/* Give the open board to a new measurement, without a memory of the last one. */
bool mt_measure_again(void);
/* The index of the open board. */
const CpBoardIndex *mt_index(void);
/* What the caller of the engine says about the fills, from the next mt_open. A new board has MT_FILLED_ALL. */
typedef enum {
    MT_FILLED_ALL = 0, /* KiCad filled this board, if each zone of it has a fill. Else nobody filled it. */
    MT_FILLED_NOT,     /* Nobody says that the fills are those of this board. */
    MT_FILLED_BEFORE,  /* KiCad filled the last board, and this one comes from an edit. */
    MT_FILLED_EMPTY    /* KiCad filled this board, and a zone without a fill has no copper. */
} MtFilled;
void mt_filled(MtFilled filled);
/* The smallest groove width of the project, from the next mt_open. */
void mt_groove(int32_t width);
/* The project setting for the height of the vias. A new board has CP_MEASURE_HEIGHTS_COUNT. */
void mt_heights(CpMeasureHeights heights);

/* Add an obligation with one limit. A bound that is less than 0 is no bound. The objects
 * are in one text with spaces between them. Each has a letter for its role, S for the
 * subject, V for what it serves, R for the reference and A for away from. After it
 * can come a rank. Then the object: a pin U1.7, a part U1, a net =GND, a track -name, a
 * via @name or a zone #name. Example: "S2:C1.1 V:U1.7 R:=GND". */
uint32_t mt_obligation(CpOblRuleId rule, const char *objects, int64_t min, int64_t max);
void mt_input(uint32_t number, CpOblInputKind kind, int64_t value);
/* The rule of an obligation. */
CpOblRuleId mt_rule(uint32_t number);
/* The objects of such a text, with at most CP_OBL_OBJECTS_EACH. The names in them are valid
 * until the next call of this function or of mt_obligation. */
size_t mt_read_objects(const char *list, CpOblObject *objects);
/* Add an obligation with these objects. Return 0 if the set refuses it. An obligation with the
 * same rule and objects gets the new limit. */
uint32_t mt_obligation_of(CpOblRuleId rule, const CpOblObject *objects, size_t count,
                          const CpOblLimit *limit);

/* Do not compare each result with a new measurement, until the next mt_board. This is for a test
 * with many obligations and without an edit. */
void mt_measure_once(void);
/* Compare again from the next result on. */
void mt_compare_with_new(void);
/* After mt_open and before the first mt_judge: the answer from before the edit is still valid. */
bool mt_is_kept(uint32_t number);
/* The complete reply as JSON. It is valid until the next call. */
const char *mt_reply(uint32_t number);
/* A number that changes with each part of the result, and with its note. */
uint64_t mt_verdict(uint32_t number);
/* The harness keeps the calculated impedances of the cross-sections from one board to the next.
 * With true, each new measurement calculates them again. */
void mt_forget_lines(bool forget);

/* All fields of a value with a number or a yes and no. */
bool mt_same_value(const CpOblMeasurement *one, const CpOblMeasurement *two);

/* Measure and judge. The pointer is valid until the next call. */
const CpOblResult *mt_judge(uint32_t number);
/* The same without the comparison with a new measurement, for many boards with long
 * calculations. A test needs mt_judge for some of them. */
const CpOblResult *mt_judge_only(uint32_t number);
/* Judge each obligation of the set. Return the processor time in seconds, with the time that
 * cp_measure_board needed in the last mt_open. */
double mt_time_all(void);
const CpMeasureAnswer *mt_answer(uint32_t number);
/* The state, and the value within the tolerance. */
void mt_expect_at(uint32_t number, CpOblState state, int64_t value, int64_t tolerance,
                  int line);
#define mt_expect(number, state, value, tolerance) \
    mt_expect_at((number), (state), (value), (tolerance), __LINE__)
/* The state without a value, with this reason. */
void mt_expect_reason_at(uint32_t number, CpOblState state, CpOblReason reason, int line);
#define mt_expect_reason(number, state, reason) \
    mt_expect_reason_at((number), (state), (reason), __LINE__)
/* The first place of the result is within the tolerance of this point. */
bool mt_place_near(uint32_t number, CpBoardPoint at, int32_t tolerance);
/* The note has this text. */
bool mt_note_has(uint32_t number, const char *text);

/* The text of the fix, or an empty text. */
const char *mt_fix(uint32_t number);
/* The new position from a fix that moves the part or via with this name. */
bool mt_fix_move(uint32_t number, const char *name, CpBoardPoint *to);
/* The value that the rule has after the fix. */
int64_t mt_predicted(uint32_t number);
/* Do the edits of the fix on the text of the last board, and open it. The filled copper stays
 * the same. */
bool mt_open_fixed(uint32_t number);

/* For a test of a function in measure_work.h: the state of the measurement of this
 * obligation, before its rule starts. */
CpMeasure *mt_work(uint32_t number);
/* The net in the index of the open board. */
uint32_t mt_net(const char *name);

/* The tests of each family. */
void test_measure_base(void);
void test_measure_fix(void);
void test_measure_speed(void);
void test_measure_speed_nets(void);
void test_measure_trial(void);
void test_measure_empty(void);
void test_measure_empty_kinds(void);
void test_measure_edits(void);
void test_measure_edits_more(void);
void test_measure_edits_again(void);
void test_measure_edits_drop(void);
void test_measure_edits_fix(void);
void test_measure_edits_memory(void);
void test_measure_edits_stores(void);
void test_measure_fills(void);
void test_measure_edits_layers(void);
void test_measure_valid(const char *fixtures);
void test_measure_fixtures(const char *fixtures);
void test_measure_valid_more(void);
void test_measure_valid_rest(void);
void test_measure_valid_drop(const char *fixtures);
void test_measure_missing(void);
void test_measure_order(void);
void test_measure_triangles(void);
void test_measure_account(void);
void test_measure_worst(void);
void test_measure_samples(void);
void test_measure_samples_more(void);
void test_measure_less(void);
void test_measure_same(void);
void test_measure_unknown(void);
void test_measure_known(void);
void test_measure_dropped(void);
void test_measure_hide(unsigned part);
void test_measure_fitted(unsigned part);
void test_measure_doubts(void);
void test_measure_holes(void);
void test_measure_left_out(void);
void test_measure_planes(void);
void test_measure_small_planes(void);
void test_measure_sequence(void);
void test_measure_zones(void);
void test_measure_usual(void);
void test_measure_ways(void);
void test_measure_necks(void);
void test_measure_touch(void);
void test_measure_filled(unsigned part);
void test_measure_series(void);
void test_measure_exact(void);
void test_measure_far(unsigned part);
void test_measure_boards(void);
void test_measure_optional(void);
void test_measure_kinds(void);
void test_measure_library(void);
void test_measure_search(void);
void test_measure_shapes(void);
void test_measure_doubles(void);
void test_measure_missing_two_layers(void);
void test_measure_room(void);
void test_measure_decoupling(void);
void test_measure_own(void);
void test_measure_loop(void);
void test_measure_value(void);
void test_measure_switching(void);
void test_measure_feedback(void);
void test_measure_feedback_more(void);
void test_measure_oscillator(void);
void test_measure_matching(void);
void test_measure_pair(void);
void test_measure_impedance(void);
void test_measure_return(void);
void test_measure_stackup(void);
void test_measure_critical(void);
void test_measure_ringless(void);
void test_measure_current(void);
void test_measure_current_random(void);
void test_measure_voltage_drop(void);
void test_measure_voltage_branch(void);
void test_measure_voltage_pour(void);
void test_measure_voltage_nets(void);
void test_measure_voltage_none(void);
void test_measure_heat(void);
void test_measure_protection(void);
void test_measure_isolation(void);
void test_measure_sense(void);
void test_measure_mechanics(void);
void test_measure_general(void);

#endif
