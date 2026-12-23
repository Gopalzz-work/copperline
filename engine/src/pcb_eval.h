#ifndef COPPERLINE_PCB_EVAL_H
#define COPPERLINE_PCB_EVAL_H

#include "pcb.h"

/* Shared steps of the constraint evaluation. A rule reads each item through
 * these functions, so that the trace of the result has all of them. */
typedef struct {
    const CpPcbModel *model;
    const CpRailRun *rail;
    CpPcbCheck *check;
} CpPcbEval;

void cp_pcb_block(CpPcbTrace *trace, CpPcbCode code, const char *subject);
/* Block with the identifier of an item and the name of a member. */
void cp_pcb_block_item(const CpPcbEval *e, CpPcbTrace *trace, CpPcbCode code,
                       size_t item, const char *member);
void cp_pcb_merge(CpPcbTrace *trace, const CpPcbTrace *other);
/* Depend on an item. An item without a current review or without evidence
 * blocks the result. */
void cp_pcb_use(const CpPcbEval *e, CpPcbTrace *trace, size_t item);
/* A stated number of an item with its evidence and its largest value. */
bool cp_pcb_need(const CpPcbEval *e, CpPcbTrace *trace, size_t item,
                 const CpPcbNumber *number, const char *member,
                 CpPcbCode missing);
/* Depend on a limit of the process, and give its least value. */
bool cp_pcb_process_limit(const CpPcbEval *e, CpPcbTrace *trace,
                          CpPcbLimitKind kind, int64_t *min);

/* Start a result with the identifier kind:first/second. second can be empty.
 * NULL means that the table is full. */
CpPcbResult *cp_pcb_begin(const CpPcbEval *e, CpPcbResultKind kind,
                          const char *prefix, const char *first,
                          const char *second);
/* Set the state from the blockers and from the reason. */
void cp_pcb_finish(const CpPcbEval *e, CpPcbResult *result, CpPcbCode reason);
/* Compare the minimum, the maximum and the preferred value. */
CpPcbCode cp_pcb_compare(const CpPcbResult *result);

/* The return of a rail, or CP_PCB_NONE. */
int cp_pcb_return_of(const CpRailFacts *facts, int rail);
/* The position of a return in the rail model, or CP_PCB_NONE. */
int cp_pcb_return_position(const CpRailFacts *facts, int item);
bool cp_pcb_one_return(const CpRailFacts *facts);
/* The voltage of each net of a class. */
void cp_pcb_find_voltages(const CpPcbEval *e);
void cp_pcb_check_widths(const CpPcbEval *e);
void cp_pcb_check_spacing(const CpPcbEval *e);

#endif
