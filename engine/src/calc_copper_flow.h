#ifndef COPPERLINE_CALC_COPPER_FLOW_H
#define COPPERLINE_CALC_COPPER_FLOW_H

#include "calc_copper_sheet.h"

/* What the two solutions of a sheet problem say about each square. */

typedef struct {
    double error; /* The range of the power that smaller squares can remove. */
    double fixed; /* The range that comes from the ranges of the input. */
    double extra; /* The upper limit of the power is this much higher than the
                     power in the network, because heat enters and leaves the
                     sheets everywhere and not only at the nodes. */
} CpFlowSum;

/* Write work->error, the peaks and the losses, from both solutions. The networks
 * must be from the present squares. mean is the mean power of the solutions. */
void cp_flow_evaluate(CpSheetWork *work, const CpSheetProblem *problem, double mean,
                      CpSheetResult *result, CpFlowSum *sum);
/* The same as CpFlowSum.extra, for the product of two worst solutions. Only the
 * first one can have the heat of the patches. */
double cp_flow_extra(CpSheetWork *work, const CpSheetProblem *problem, // NOLINT(bugprone-easily-swappable-parameters)
                     const double *solution, bool patches, const double *other);

#endif
