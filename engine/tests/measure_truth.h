#ifndef COPPERLINE_MEASURE_TRUTH_H
#define COPPERLINE_MEASURE_TRUTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "measure_all.h"

/* A comparison of two boards for all rules, without a limit.
 *
 * A result fails for some limits and passes for others. bad is the worst value that is certain: the result
 * fails for each limit that is better. good is the value from which the result passes. A larger number is
 * always worse. There is one pair for a maximum and one for a minimum. Two boards that can be the same
 * board must not give a FAIL and a PASS for one limit. */
typedef struct {
    int64_t bad[2];
    int64_t good[2];
    CpOblReason reason; /* For the limit of the example. */
    CpOblState state;
    char note[200];
} TrAnswer;

typedef struct {
    TrAnswer rules[CP_OBL_RULE_COUNT];
} TrAnswers;

/* How often a change had a certain effect on the value of each rule. */
typedef struct {
    unsigned effects[CP_OBL_RULE_COUNT];
    unsigned results[CP_OBL_RULE_COUNT]; /* Results that pass or fail for a limit. */
} TrCounts;

/* Add one obligation for each rule. Call it one time after mt_board. */
void tr_start(void);
/* Open the board of the text, and read the answer of each rule. Two rules need much time, so only some
 * numbers of a case have their answer. Without it, the answer has no limit that passes or fails. */
bool tr_open(TrAnswers *answers, uint32_t number);
/* The answer of another obligation of this rule on the open board. */
TrAnswer tr_answer(CpOblRuleId rule, uint32_t number);
/* The number of the obligation of a rule. */
uint32_t tr_item(CpOblRuleId rule);
/* A limit exists for which the one answer passes and the other one fails. */
bool tr_differs(const TrAnswer *one, const TrAnswer *two);
/* The first answer passes for some limit, and the other one passes for none. */
bool tr_passes_alone(const TrAnswer *one, const TrAnswer *other);
/* The two answers pass and fail for the same limits. */
bool tr_is_equal(const TrAnswer *one, const TrAnswer *two);
/* The answer passes or fails for some limit. */
/* A limit exists for which the answer is a certain pass, or a certain fail. */
bool tr_can_pass(const TrAnswer *answer);
bool tr_can_fail(const TrAnswer *answer);
bool tr_decides(const TrAnswer *answer);
void tr_print(const char *label, const TrAnswer *answer);
/* The rule has an object with this name, such as "U2" or "=GND". A pin "U2.9" is an object of U2. */
bool tr_names(CpOblRuleId rule, const char *name);

/* On the board of ma_board, the rule follows the ground copper over the complete board. A counterbore can cut this copper at
 * each place, so the rule has no pass with one. See "Proven values" in docs/layout-measurements.md. */
bool tr_follows_ground(CpOblRuleId rule);

/* Random numbers that are the same on each computer. */
uint32_t tr_below(uint32_t *seed, uint32_t count);
/* A number from low to high, in steps of 1 um. The numbers are in micrometres. */
int32_t tr_from(uint32_t *seed, int32_t low, int32_t high);

/* A board of ma_board with a random part at another place, a slot, features and a missing track. */
void tr_board(uint32_t *seed, MaBoard *board);
/* The name of a net of this rule on the open board, or of another net. */
const char *tr_net(uint32_t *seed, CpOblRuleId rule);
/* A place on the copper of this net: at a pad, a via, or a track of it. */
CpBoardPoint tr_on_net(uint32_t *seed, const char *net);
/* A place of the last answer of this rule, or a pad of the board. */
CpBoardPoint tr_place(uint32_t *seed, CpOblRuleId rule);
/* This rectangle has at least 0.2 mm to copper of other nets on this layer. The board is that of the last
 * tr_open. */
bool tr_is_free(const char *net, CpBoardLayer layer, CpBoardBox box);
/* Find such a rectangle in the box. */
bool tr_free(uint32_t *seed, const char *net, CpBoardLayer layer, CpBoardBox box, CpBoardBox *out);

#endif
