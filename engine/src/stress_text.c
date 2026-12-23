#include "stress.h"

/* The words and the sentences of the report. The tables use the enumerations as
 * indexes, so a missing row is an empty name, and a test finds it. */

typedef struct {
    const char *name;
    const char *message;
} Text;

static const Text codes[CP_STRESS_CODE_COUNT] = {
    [CP_STRESS_CODE_NONE] = {"", ""},
    [CP_STRESS_CODE_ABOVE_RATING] = {"above_rating",
        "The value is above the nominal rating of the part."},
    [CP_STRESS_CODE_ABOVE_DERATED] = {"above_derated_limit",
        "The value is below the nominal rating, but above the limit after the temperature curve and the project policy."},
    [CP_STRESS_CODE_TOO_HOT] = {"above_temperature_limit",
        "The highest calculated temperature is above the limit of the part and of the policy."},
    [CP_STRESS_CODE_TOO_COLD] = {"below_temperature_limit",
        "The lowest ambient temperature is below the limit of the part."},
    [CP_STRESS_CODE_OUTPUT_LOW] = {"output_below_range",
        "The network can give less than the permitted voltage."},
    [CP_STRESS_CODE_OUTPUT_HIGH] = {"output_above_range",
        "The network can give more than the permitted voltage."},
    [CP_STRESS_CODE_NOT_CONNECTED] = {"network_not_connected",
        "The circuit does not connect these resistors as the network states."},
    [CP_STRESS_CODE_AMBIENT] = {"ambient_range_too_small",
        "The ambient range of the model does not include that of the requirement."},
    [CP_STRESS_CODE_EXPOSED] = {"exposed",
        "The fault gives this pin a voltage that it does not survive."},
    [CP_STRESS_CODE_BACK_POWER] = {"back_power",
        "A powered driver feeds this pin while its part has no supply."},
    [CP_STRESS_CODE_OVERLOADED] = {"protection_overloaded",
        "The pulse is above the rating of the protection part."},
    [CP_STRESS_CODE_NOT_BLOCKED] = {"not_blocked",
        "The voltage is outside the range that the protection part blocks."},
    [CP_STRESS_CODE_SHORT_CURRENT] = {"short_circuit_current",
        "The current of the short is above the limit of its path."},
    [CP_STRESS_CODE_RAIL] = {"rail_check",
        "A value of the rail check is missing. The rail reason of the blocker says why."},
    [CP_STRESS_CODE_UNREVIEWED] = {"unreviewed",
        "The declaration has no review."},
    [CP_STRESS_CODE_STALE_REVIEW] = {"stale_review",
        "The declaration or its part record changed after the review."},
    [CP_STRESS_CODE_MISSING_EVIDENCE] = {"missing_evidence",
        "The statement has no evidence."},
    [CP_STRESS_CODE_MISSING_NUMBER] = {"missing_number",
        "The model does not state this number for the operating case."},
    [CP_STRESS_CODE_MISSING_BOUND] = {"missing_bound",
        "The number does not have the bound that the rule needs."},
    [CP_STRESS_CODE_MISSING_RATING] = {"missing_rating",
        "The part record does not have the named rating with these conditions."},
    [CP_STRESS_CODE_CONFLICTING] = {"conflicting_sources",
        "Two statements, or the model and the part record, give different numbers."},
    [CP_STRESS_CODE_ABSOLUTE_ONLY] = {"absolute_maximum_only",
        "The limit is an absolute maximum, and the policy does not reduce it. It is not an operating limit."},
    [CP_STRESS_CODE_INCOMPLETE_RECORD] = {"incomplete_record",
        "The part record is not complete."},
    [CP_STRESS_CODE_PART_NUMBER] = {"part_number_conflict",
        "The circuit names a different part number than the part record."},
    [CP_STRESS_CODE_MISSING_AMBIENT] = {"missing_ambient",
        "The model does not state the ambient temperature."},
    [CP_STRESS_CODE_MISSING_POLICY] = {"missing_policy",
        "The declaration does not name a derating policy for this value."},
    [CP_STRESS_CODE_MISSING_LIMIT] = {"missing_limit",
        "The declaration has no limit and no curve for this value."},
    [CP_STRESS_CODE_THERMAL_DATA] = {"insufficient_thermal_data",
        "Neither a curve nor a thermal resistance with a temperature limit says how much loss the part permits at this ambient temperature."},
    [CP_STRESS_CODE_OUTSIDE_CURVE] = {"outside_curve",
        "The curve does not have the full ambient range."},
    [CP_STRESS_CODE_NOT_STATED] = {"not_stated",
        "The declaration does not state this value and does not say why it is not relevant."},
    [CP_STRESS_CODE_MISSING_REASON] = {"missing_reason",
        "The exclusion has no reason."},
    [CP_STRESS_CODE_MISSING_RESISTANCE] = {"missing_resistance",
        "The declaration does not state the resistance and its tolerances."},
    [CP_STRESS_CODE_RESISTANCE_CONFLICT] = {"resistance_conflict",
        "The circuit states a different resistance than the model."},
    [CP_STRESS_CODE_NET_LEVEL] = {"unknown_net_voltage",
        "The rail model does not give the voltage of this net."},
    [CP_STRESS_CODE_NO_WITHSTAND] = {"no_withstand",
        "The fault reaches this pin, and the model does not say what the pin survives."},
    [CP_STRESS_CODE_STANDARD] = {"different_test_standard",
        "The rating is for another test than the fault, or a test is not named."},
    [CP_STRESS_CODE_NO_CURRENT_LIMIT] = {"no_current_limit",
        "No stated part limits the current of this short."},
    [CP_STRESS_CODE_NO_EFFECT_MODEL] = {"no_effect_model",
        "Copperline has no model for the effect of this fault. A person or a test must examine it."},
    [CP_STRESS_CODE_OPEN_PIN] = {"open_pin", "The pin has no net."},
    [CP_STRESS_CODE_OVERFLOW] = {"value_overflow",
        "The calculation is outside the range of the integer type."},
    [CP_STRESS_CODE_UNDECLARED_PART] = {"undeclared_part",
        "The model has no stress declaration for this fitted component."},
    [CP_STRESS_CODE_UNDECLARED_FAULT] = {"undeclared_fault",
        "The model has no such fault for this component and does not exclude it."},
    [CP_STRESS_CODE_UNDECLARED_NETWORK] = {"undeclared_network",
        "Two resistors set the output of this regulator, and the model has no feedback network with them."},
    [CP_STRESS_CODE_NETWORK_LOAD] = {"network_load",
        "Another part is on the tap of this network, and its current can change the output."},
    [CP_STRESS_CODE_CLAMP_LEVEL] = {"clamp_below_supply",
        "The clamp voltage is inside the normal voltage range of the net, so the clamp also conducts without a fault."},
    [CP_STRESS_CODE_SUPPLY_PIN] = {"missing_supply_pin",
        "The rail model does not say which supply this pin has, or what the pin takes without it, and the fault changes a supply of its part."},
    [CP_STRESS_CODE_NEGATIVE_LIMIT] = {"negative_limit",
        "The highest permitted value is negative. State the limit as a range with the sign of the applied value."},
    [CP_STRESS_CODE_OTHER_SOURCE] = {"other_source",
        "The part has a source of the rail model that this value does not include. State the value for all sources of the part."},
    [CP_STRESS_CODE_BARRIER_INPUT] = {"barrier_without_input",
        "This barrier blocks one direction, and the rail model does not say which pin is its input."},
    [CP_STRESS_CODE_BELOW_RATING] = {"below_rating",
        "The lowest value is below the rated range of the part."},
    [CP_STRESS_CODE_NO_REQUIREMENT] = {"no_ambient_requirement",
        "No requirement states the ambient temperature of this operating case, so the range of the model has no comparison."},
    [CP_STRESS_CODE_EXCLUDED_NET] = {"excluded_net",
        "The rail model excludes this net, so Copperline does not know what its pins can give or take during a fault. The model must exclude the net with a reason."},
    [CP_STRESS_CODE_NOT_RELEVANT] = {"not_relevant",
        "The declaration says why this value is not relevant."},
    [CP_STRESS_CODE_THERMAL_ONLY] = {"covered_by_temperature",
        "The part states no power rating. The temperature result has the loss and the thermal resistance."},
    [CP_STRESS_CODE_EXCLUDED] = {"excluded",
        "A reviewed exclusion says why the check does not apply."},
    [CP_STRESS_CODE_SUPPLY_LOST] = {"supply_lost",
        "The fault removes the supply of this pin, so its function stops."},
    [CP_STRESS_CODE_SIGNAL_LOST] = {"signal_lost",
        "The fault removes the signal of this pin, so its function stops."},
    [CP_STRESS_CODE_NOT_EXPOSED] = {"not_exposed",
        "The declaration says why the voltage does not stress this pin."},
    [CP_STRESS_CODE_RETURN] = {"return_net",
        "The fault is on a return. Copperline does not calculate the voltage rise of a return."}
};

static const Text assumptions[CP_STRESS_ASSUME_COUNT] = {
    {"conditions_not_compared",
     "The conditions in the evidence were not compared with the operating case."},
    {"short_peaks",
     "The value uses the continuous current. Short current peaks are not compared with the limit."},
    {"thermal_board",
     "The thermal resistance applies to this board, its copper and its airflow. Only a measurement can show this."},
    {"no_bias_current",
     "The input current of the pin on the tap and the leakage of the board do not change the voltage of the network."},
    {"static_levels",
     "The fault has a constant level. Rise time, inductance and the reaction time of a protection part are not in the calculation."},
    {"full_surge_current",
     "The full surge voltage is across the lowest stated source impedance, and one part takes the full current."},
    {"converter_fails_through",
     "A converter above its input rating can connect its input to its output."},
    {"loss_of_regulation",
     "A converter without its feedback or its return can give its input voltage."},
    {"self_heating",
     "The temperature drift of the resistance uses the ambient temperature, without the heat of the resistor."},
    {"converter_reverse_path",
     "A converter can conduct from its output to its input when the output has the higher voltage."}
};

const char *cp_stress_code_name(CpStressCode code)
{
    return (size_t)code < (size_t)CP_STRESS_CODE_COUNT ? codes[code].name : "";
}

const char *cp_stress_code_message(CpStressCode code)
{
    return (size_t)code < (size_t)CP_STRESS_CODE_COUNT ? codes[code].message
                                                       : "";
}

const char *cp_stress_assumption_name(unsigned index)
{
    return index < (unsigned)CP_STRESS_ASSUME_COUNT ? assumptions[index].name
                                                    : "";
}

const char *cp_stress_assumption_message(unsigned index)
{
    return index < (unsigned)CP_STRESS_ASSUME_COUNT
        ? assumptions[index].message : "";
}

const char *cp_stress_summary(const CpStressCheck *check)
{
    if (check->counts.fail > 0U) {
        return check->complete
            ? "A part or a fault is outside its stated limits."
            : "A part or a fault is outside its stated limits, and the check is incomplete.";
    }
    if (check->ok) {
        return "Each stated part and fault is inside its stated limits. This is a calculation. It is not a test, and it does not show EMC or safety compliance.";
    }
    if (check->complete) {
        return "The rail check of this model fails, so the stress check does not pass.";
    }
    return check->result_count == 0U
        ? "The model has nothing to check."
        : "The check is incomplete. A missing or unreviewed statement does not pass.";
}
