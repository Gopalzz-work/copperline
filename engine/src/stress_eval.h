#ifndef COPPERLINE_STRESS_EVAL_H
#define COPPERLINE_STRESS_EVAL_H

#include "rail_eval.h"
#include "stress.h"

/* Shared steps of the stress evaluation. A rule reads each fact through these
 * functions, so that the trace of the result has all inputs. */
typedef struct {
    CpRailEval rails;
    const CpStressFacts *facts;
    CpStressCheck *check;
} CpStressEval;

/* A range of values, for example a voltage. */
typedef struct {
    int64_t low;
    int64_t high;
} CpStressRange;

/* The parts of a result identifier: kind:subject/item/case. An empty item and
 * a point of CP_STRESS_NONE are not written. pin goes after the item. */
typedef struct {
    const char *kind;
    const char *subject;
    const char *item;
    const char *pin;
    int point;
} CpStressKey;

/* Which number of a declaration to read. */
typedef struct {
    int declaration;
    CpStressSlot slot;
    int point;
    CpRailNeed need;
} CpStressAsk;

/* A part declaration, one of its components and one operating case. */
typedef struct {
    const CpStressEval *eval;
    int declaration;
    int component; /* An index of the graph. */
    int point;
} CpStressItem;

void cp_stress_block(CpStressTrace *trace, CpStressCode code,
                     const char *subject);
void cp_stress_merge(CpStressTrace *trace, const CpStressTrace *other);
/* Add what a value of the rail check depends on. */
void cp_stress_merge_rail(CpStressTrace *trace, const CpRailTrace *other);
/* Depend on a declaration. One without a current review or without evidence
 * blocks the result. */
const CpStressDeclaration *cp_stress_read(const CpStressEval *e,
                                          CpStressTrace *trace, int index);
bool cp_stress_states(const CpStressEval *e, int index, CpStressSlot slot,
                      int point);
/* Read one number for one case. A missing or doubtful number blocks the result
 * and gives false. at is the index of the number, or CP_STRESS_NONE. */
bool cp_stress_number(const CpStressEval *e, CpStressTrace *trace,
                      const CpStressAsk *ask, CpStressRange *out, int *at);
bool cp_stress_case_used(const CpStressEval *e, int point);
/* The ambient temperature. */
bool cp_stress_ambient(const CpStressEval *e, CpStressTrace *trace, int point,
                       CpStressRange *out);

/* NULL means that the table is full. */
CpStressResult *cp_stress_begin(const CpStressEval *e, const CpStressKey *key);
void cp_stress_finish(CpStressResult *r, CpStressCode reason);
void cp_stress_not_applicable(CpStressResult *r, CpStressCode reason);
/* Set the values, and finish with reason if the margin is negative. With
 * minimum the value must be at least the limit. */
void cp_stress_compare(CpStressResult *r, const int64_t pair[2], bool minimum,
                       CpDimension dimension, CpStressCode reason);
/* Compare a range with a permitted range. Keep the side with the smaller
 * margin. reasons has the code for a low and for a high value. */
void cp_stress_compare_range(CpStressResult *r, const CpStressRange *value,
                             const CpStressRange *limit, CpDimension dimension,
                             const CpStressCode reasons[2]);

const char *cp_stress_component_id(const CpStressEval *e, int component);
const char *cp_stress_net_name(const CpStressEval *e, int net);
/* The net of a pin of a component, or CP_STRESS_NONE. */
int cp_stress_net_of(const CpStressEval *e, int component, const char *pin);
bool cp_stress_fitted(const CpStressEval *e, int component);
/* The first graph component of a declaration. */
int cp_stress_component(const CpStressEval *e, const CpStressDeclaration *d,
                        size_t index);
/* The voltages of a net without a fault. false means that the engine has no
 * value, and it blocks the trace. */
bool cp_stress_net_range(const CpStressEval *e, CpStressTrace *trace, int net,
                         int point, CpStressRange *out);
/* The highest level that the ports give to a signal net. With nets, a supply
 * has its voltage of the fault. A driver in the component except does not
 * count. driver is its pin, or CP_STRESS_NONE when no pin drives the net. */
typedef struct {
    int net;
    int point;
    int except;
    const CpStressNet *nets;
} CpStressSignal;

/* True when the port can pull its net to a high level. */
bool cp_stress_drives_high(const CpRailDeclaration *port);
bool cp_stress_signal_high(const CpStressEval *e, CpStressTrace *trace,
                           const CpStressSignal *signal, int64_t *high,
                           int *driver);
/* The current of the output rail of a source in one load mode. */
bool cp_stress_demand(const CpStressEval *e, CpStressTrace *trace, int source,
                      int point, CpRailSlot mode, int64_t *out);
/* The voltages of the input or of the output of a source. */
bool cp_stress_source_range(const CpStressEval *e, CpStressTrace *trace,
                            int source, bool input, int point,
                            CpStressRange *out);
/* The range of the resistance of a component with its tolerances. */
bool cp_stress_resistance(const CpStressEval *e, CpStressTrace *trace,
                          int component, int point, CpStressRange *out);

/* The nets of a component with two pins on two nets. */
bool cp_stress_two_nets(const CpStressEval *e, int component, int nets[2]);
/* The source that a feedback network with this component or with this tap net
 * controls, or CP_STRESS_NONE. */
int cp_stress_feedback_of(const CpStressEval *e, int component, int tap);
/* The exclusion with this choice for the component, or CP_STRESS_NONE. pin is
 * NULL for a choice without a pin. */
int cp_stress_exclusion_of(const CpStressEval *e, int component,
                           unsigned choice, const char *pin);
/* True when the net is the tap of a declared feedback network, and only its
 * regulator, its resistors and capacitors are on it. */
bool cp_stress_feedback_tap(const CpStressEval *e, int net);

/* V * V / R, I * I * R and V * I, rounded up. */
bool cp_stress_power_v2r(int64_t voltage, int64_t resistance, int64_t *out);
bool cp_stress_power_i2r(int64_t current, int64_t resistance, int64_t *out);
bool cp_stress_power_vi(int64_t voltage, int64_t current, int64_t *out);
/* The smallest limit of a curve between two temperatures, rounded down. false
 * means that the curve does not have the whole range. */
bool cp_stress_curve_limit(const CpStressPoint *points, size_t count,
                           const CpStressRange *temperature, int64_t *out);

/* The highest current of a part in a short, without the policy. */
bool cp_stress_part_current(const CpStressItem *item, CpStressResult *r,
                            int64_t *out);

void cp_stress_check_parts(const CpStressEval *e);
void cp_stress_check_networks(const CpStressEval *e);
void cp_stress_check_ambient(const CpStressEval *e);
void cp_stress_check_faults(const CpStressEval *e);
void cp_stress_check_scope(const CpStressEval *e);

#endif
