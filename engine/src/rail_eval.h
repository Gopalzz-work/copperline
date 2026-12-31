#ifndef COPPERLINE_RAIL_EVAL_H
#define COPPERLINE_RAIL_EVAL_H

#include "rail.h"
#include "rail_math.h"

/* Shared steps of the rail evaluation. A rule reads each fact through these
 * functions, so that the trace of the result has all inputs. */
typedef struct {
    const CpRailFacts *facts;
    const CpRailCheck *previous; /* NULL for a full evaluation. */
    CpRailCheck *check;
} CpRailEval;

typedef enum {
    CP_RAIL_NEED_LOW = 1,
    CP_RAIL_NEED_HIGH = 2,
    CP_RAIL_NEED_BOTH = 3
} CpRailNeed;

typedef struct {
    int64_t low;
    int64_t high;
    bool has_low;
    bool has_high;
    bool scaled;
    int64_t of_supply;
} CpRailValue;

/* The parts of a result identifier: kind:subject/item/case/mode. An empty item,
 * and a point or mode of CP_RAIL_NONE, are not written. */
typedef struct {
    const char *kind;
    const char *subject;
    const char *item;
    int point;
    int mode;
} CpRailKey;

/* Build the table of inputs with one digest for each. */
void cp_rail_inputs_build(const CpRailFacts *facts, CpRailCheck *check);

void cp_rail_mark(const CpRailEval *e, CpRailTrace *trace,
                  CpRailInputKind kind, size_t index);
void cp_rail_block(CpRailTrace *trace, CpRailCode code, const char *subject);
/* Block with the identifier of an input. */
void cp_rail_block_input(const CpRailEval *e, CpRailTrace *trace,
                         CpRailCode code, CpRailInputKind kind, size_t index);
/* Block with the component and the number of a pin. */
void cp_rail_block_pin(const CpRailFacts *facts, CpRailTrace *trace,
                       CpRailCode code, int pin);
void cp_rail_merge(CpRailTrace *trace, const CpRailTrace *other);
/* Depend on a declaration. A declaration without a current review or without
 * evidence, or with a number that nothing uses, blocks the result. */
const CpRailDeclaration *cp_rail_read(const CpRailEval *e, CpRailTrace *trace,
                                      int index);
const CpRailNet *cp_rail_read_net(const CpRailEval *e, CpRailTrace *trace,
                                  int net);
/* True when the declaration states the number for the case. */
bool cp_rail_states(const CpRailEval *e, int index, CpRailSlot slot, int point);
/* True when the declaration states the number for a case. A number for one case
 * is then necessary for each case. */
bool cp_rail_states_any(const CpRailEval *e, int index, CpRailSlot slot);
/* Read one number for one case. A missing or doubtful number blocks the
 * result and gives false. */
bool cp_rail_number(const CpRailEval *e, CpRailTrace *trace, int index,
                    CpRailSlot slot, int point, CpRailNeed need,
                    CpRailValue *out);

/* Start a result. NULL means that the previous result still applies, or that
 * the table is full. */
CpRailResult *cp_rail_begin(const CpRailEval *e, const CpRailKey *key);
/* Set the state from the blockers and from the reason. */
void cp_rail_finish(CpRailResult *result, CpRailCode reason);
void cp_rail_not_applicable(CpRailResult *result, CpRailCode reason);
/* Set the values, and finish with reason if the margin is negative. With
 * minimum the value must be at least the limit. */
void cp_rail_compare(CpRailResult *result, const int64_t pair[2], bool minimum,
                     CpDimension dimension, CpRailCode reason);
void cp_rail_place_pin(const CpRailFacts *facts, int pin, CpRailPlace *place);
void cp_rail_place_net(const char *net, CpRailPlace *place);

/* One bit for each case that a number or a requirement in scope has. */
unsigned cp_rail_stated_cases(const CpRailFacts *facts);
/* True for a pin that has a logic level, so that it needs a port. */
bool cp_rail_signal_type(CpPinType type);

/* Use the previous figure if none of its inputs changed. */
bool cp_rail_reuse_figure(const CpRailEval *e, const CpRailFigure *old,
                          CpRailFigure *figure);

/* The position of a rail in the figures, or CP_RAIL_NONE. */
int cp_rail_position(const CpRailEval *e, int declaration);
/* The source that has its output on the net. CP_RAIL_NONE blocks the trace. */
int cp_rail_source_of(const CpRailEval *e, CpRailTrace *trace, int net);

/* The first pin that a declaration has in a component, or CP_RAIL_NONE. */
int cp_rail_first_pin(const CpRailFacts *facts, int declaration,
                      const CpRailSpan *pins, size_t component);
bool cp_rail_case_used(const CpRailEval *e, int point);
/* The time from the ready event of the first rail of a sequence to that of the
 * second rail, as {shortest, longest}. */
bool cp_rail_separation(const CpRailEval *e, CpRailTrace *trace, int sequence,
                        int point, int64_t out[2]);

void cp_rail_figures_build(const CpRailEval *e);
void cp_rail_check_budgets(const CpRailEval *e);
void cp_rail_check_requirements(const CpRailEval *e);
void cp_rail_check_signals(const CpRailEval *e);
void cp_rail_check_order(const CpRailEval *e);
void cp_rail_check_scope(const CpRailEval *e);

#endif
