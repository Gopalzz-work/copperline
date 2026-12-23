#include "pcb.h"

/* The words of the report. docs/pcb-constraints.md has the same tables. */

typedef struct {
    const char *name;
    const char *message;
} Word;

static const Word codes[CP_PCB_CODE_COUNT] = {
    {"", ""},
    {"conflicting_bounds",
     "The required minimum is above the upper bound. Change the design or the bound."},
    {"preferred_below_minimum",
     "The preferred value of the class is below the required minimum."},
    {"preferred_above_maximum",
     "The preferred value of the class is above the upper bound."},
    {"preference_outside_process",
     "The price preference is outside the limits of the process."},
    {"via_conflict",
     "The preferred via diameter is less than the hole and two annular rings."},
    {"unreviewed",
     "The declaration has no complete review. Examine it, and then add the reviewer, the date and the digest of this report."},
    {"stale_review",
     "The declaration or the process revision changed after the review. Examine it again."},
    {"missing_evidence", "The declaration or the number has no evidence."},
    {"unclassified_net", "No net class has this net."},
    {"rail_not_verified",
     "The rail check does not give a verified value for this net. Correct the rail model first."},
    {"missing_current",
     "The net is not a rail, and its class does not state the largest current."},
    {"missing_voltage",
     "The class does not state both ends of the voltage. A class of signals needs it, and with more than one return also each class of a return."},
    {"missing_reference",
     "The board has more than one return, and the class does not name the return that its voltage is relative to."},
    {"connected_returns",
     "Two returns have 0 V between them. Returns that are connected must be one return of the rail model, with the member joined. Otherwise the current through the connection is not known."},
    {"missing_temperature_rise",
     "The class does not state the permitted temperature rise."},
    {"missing_length", "The class does not state the longest path."},
    {"missing_voltage_drop",
     "The class states no voltage drop budget and no reason why none applies."},
    {"missing_ambient",
     "The environment does not state the highest ambient temperature."},
    {"missing_method", "No width method applies to this layer."},
    {"outside_method_range",
     "The current, the temperature rise or the width is outside the valid range of the method."},
    {"missing_thickness",
     "The process profile does not state the copper thickness of this layer."},
    {"missing_table", "The model does not have this table of distances."},
    {"other_condition",
     "The table is for another condition than that of the environment."},
    {"outside_table",
     "The voltage difference is above the last row of the table."},
    {"missing_process_limit",
     "The process profile does not state this limit."},
    {"value_overflow", "The exact result is outside the supported range."}};

static const Word assumptions[CP_PCB_ASSUME_COUNT] = {
    {"one_track", "One track takes the full current of the net."},
    {"largest_current",
     "The largest of the continuous, startup and peak currents flows all the time. The pulses of a switching converter are not in it."},
    {"stated_length",
     "The path is not longer than the stated length. The routed length was not measured."},
    {"own_drop_budget",
     "The voltage drop budget is for this conductor only. The return has its own budget."},
    {"return_at_zero", "All nets of one return have the same voltage."},
    {"independent_voltages",
     "Each net can be at 0 V or at an end of its range, independently of the other nets."},
    {"stated_condition",
     "The board stays in the stated condition: coating, pollution and altitude."},
    {"creepage_not_applicable",
     "No creepage distance applies, as stated for the environment."},
    {"voltage_drop_not_applicable",
     "No voltage drop budget applies, as stated for the class."},
    {"converter_current",
     "The output current of each switching converter flows in its return, in addition to the current that comes in from the supply."},
    {"isolated_returns",
     "No conductor or part connects the returns to each other. Connected returns are one return of the rail model."}};

const char *cp_pcb_code_name(CpPcbCode code)
{
    return (size_t)code < (size_t)CP_PCB_CODE_COUNT ? codes[code].name : "";
}

const char *cp_pcb_code_message(CpPcbCode code)
{
    return (size_t)code < (size_t)CP_PCB_CODE_COUNT ? codes[code].message : "";
}

const char *cp_pcb_assumption_name(unsigned index)
{
    return index < (unsigned)CP_PCB_ASSUME_COUNT ? assumptions[index].name : "";
}

const char *cp_pcb_assumption_message(unsigned index)
{
    return index < (unsigned)CP_PCB_ASSUME_COUNT ? assumptions[index].message
                                                 : "";
}

const char *cp_pcb_basis_name(CpPcbBasis basis)
{
    static const char *const names[] = {"", "temperature_rise", "voltage_drop",
                                        "voltage_difference", "process"};
    return (size_t)basis < sizeof names / sizeof names[0] ? names[basis] : "";
}

const char *cp_pcb_method_name(const CpPcbResult *result)
{
    switch (result->kind) {
    case CP_PCB_RESULT_WIDTH:
        return "The largest of three values: current = factor * rise^rise_exponent * area^area_exponent, width = current * resistivity * length / (thickness * drop), and the process limit.";
    case CP_PCB_RESULT_CLEARANCE:
        return "The larger of two values: the first row of the table that covers the voltage difference, and the process limit.";
    case CP_PCB_RESULT_CREEPAGE:
        return "The first row of the table that covers the voltage difference.";
    case CP_PCB_RESULT_LIMIT: return "The limit of the process profile.";
    case CP_PCB_RESULT_VIA:
        return "The largest of the preference, the process limit, and the hole with two annular rings.";
    case CP_PCB_RESULT_PREFERENCE:
    case CP_PCB_RESULT_LAYER:
    case CP_PCB_RESULT_NET:
    case CP_PCB_RESULT_OBLIGATION:
    default: return "";
    }
}
