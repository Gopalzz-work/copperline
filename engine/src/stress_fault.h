#ifndef COPPERLINE_STRESS_FAULT_H
#define COPPERLINE_STRESS_FAULT_H

#include "stress_eval.h"

/* One fault for one operating case. trace has what each result of the fault
 * depends on. */
typedef struct {
    const CpStressEval *eval;
    const CpStressDeclaration *fault;
    int index;
    int component;
    int point;
    CpStressNet *nets;
    CpStressTrace *trace;
} CpStressFault;

/* What arrives at a net. range applies to a stressed net. */
typedef struct {
    bool stressed;
    bool lost;
    bool shorted;
    CpStressRange range;
    int from;
    int via;
    int protection;
    CpStressTrace trace;
} CpStressWave;

/* Whether a protection part does its work for one fault. */
typedef enum {
    CP_STRESS_GUARD_UNKNOWN = 0,
    CP_STRESS_GUARD_HOLDS = 1,
    CP_STRESS_GUARD_FAILS = 2
} CpStressGuard;

void cp_stress_wave_init(CpStressWave *wave);
bool cp_stress_is_return(const CpStressEval *e, int net);
/* The larger distance of the two ends from zero. */
int64_t cp_stress_magnitude(const CpStressRange *range);
/* The level of a surge, or a discharge with both signs. */
bool cp_stress_fault_level(const CpStressFault *f, CpStressTrace *trace,
                           CpStressRange *out);
/* True when the part takes its supply from this pin. */
bool cp_stress_supplies(const CpRailFacts *r, size_t pin);
/* The same, without a signal pin that only has a reason why it takes no
 * current. A clamp on a signal pin has such a reason, and it is not a
 * supply. */
bool cp_stress_powers(const CpRailFacts *r, size_t pin);
bool cp_stress_opened(const CpStressFault *f, int component, const char *pin);

/* The protection declaration of a component for this fault. kind is a
 * CpStressProtectionKind. */
int cp_stress_protection_of(const CpStressFault *f, int component,
                            unsigned kind);
/* The value and the limit of a protection part against a range. */
typedef struct {
    int64_t pair[2];
    bool minimum;
    CpDimension dimension;
} CpStressLoad;

CpStressGuard cp_stress_clamp_state(const CpStressFault *f, int protection,
                                    const CpStressRange *range,
                                    CpStressTrace *trace, CpStressLoad *load);
CpStressGuard cp_stress_barrier_state(const CpStressFault *f, int protection,
                                      const CpStressRange *range,
                                      CpStressTrace *trace, CpStressLoad *load);
/* True when the component is between the net and a return. */
bool cp_stress_clamp_on(const CpStressFault *f, int component, int net);
/* Limit a wave with each clamp on its net, or with the barrier. */
void cp_stress_clamp_wave(const CpStressFault *f, int net, CpStressWave *wave);
void cp_stress_barrier_wave(const CpStressFault *f, int component,
                            CpStressWave *wave);

/* Add a wave to a net. True means that the net changed. */
bool cp_stress_admit(const CpStressFault *f, int net, CpStressWave *wave);
/* Start the fault. false means that the engine has no model of its effect. */
bool cp_stress_seed(const CpStressFault *f);
/* Follow the fault through all sources and parts until nothing changes. */
bool cp_stress_spread(const CpStressFault *f);

/* A result of the fault with its trace. NULL means that the table is full. */
CpStressResult *cp_stress_fault_result(const CpStressFault *f,
                                       const CpStressKey *key);
/* Store the path from the start of the fault to the net. */
void cp_stress_set_path(const CpStressFault *f, int net, CpStressResult *r);
void cp_stress_report_guards(const CpStressFault *f);
void cp_stress_report_short(const CpStressFault *f);

#endif
