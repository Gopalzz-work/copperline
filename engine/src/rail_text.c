#include "rail.h"

/* The words and the sentences of the report. The tables use the enumerations as
 * indexes, so a missing row is an empty name, and a test finds it. */

typedef struct {
    const char *name;
    const char *message;
} Text;

static const Text codes[CP_RAIL_CODE_COUNT] = {
    [CP_RAIL_CODE_NONE] = {"", ""},
    [CP_RAIL_CODE_OVER_CAPACITY] = {"over_capacity",
        "The stated loads take more current than the stated capacity."},
    [CP_RAIL_CODE_SUPPLY_LOW] = {"supply_below_minimum",
        "The lowest rail voltage is below the recommended operating range."},
    [CP_RAIL_CODE_SUPPLY_HIGH] = {"supply_above_maximum",
        "The highest rail voltage is above the recommended operating range."},
    [CP_RAIL_CODE_DROPOUT] = {"below_dropout",
        "The lowest voltage across the regulator is less than its dropout voltage."},
    [CP_RAIL_CODE_OUTSIDE_REQUIREMENT] = {"outside_requirement",
        "The value is outside the limits of the requirement."},
    [CP_RAIL_CODE_CAPACITY_BELOW_REQUIREMENT] = {"capacity_below_requirement",
        "The source cannot supply the current of the requirement."},
    [CP_RAIL_CODE_OUTPUT_CONTENTION] = {"output_contention",
        "An output can drive against another output on this net."},
    [CP_RAIL_CODE_MISSING_PULL_UP] = {"missing_pull_up",
        "An open-drain output has no pull-up on this net."},
    [CP_RAIL_CODE_OUTPUT_ON_RAIL] = {"output_on_rail",
        "An output or a pull-up is on a rail, or on a return."},
    [CP_RAIL_CODE_HIGH_BELOW_THRESHOLD] = {"high_below_threshold",
        "The lowest high level is below the input threshold for a high level."},
    [CP_RAIL_CODE_LOW_ABOVE_THRESHOLD] = {"low_above_threshold",
        "The highest low level is above the input threshold for a low level."},
    [CP_RAIL_CODE_INPUT_ABOVE_LIMIT] = {"input_above_limit",
        "The highest signal level is above the recommended input limit."},
    [CP_RAIL_CODE_PULL_UP_DOMAIN] = {"pull_up_domain",
        "The pull-up goes to a rail that is too high for this input."},
    [CP_RAIL_CODE_BACK_POWER] = {"back_power",
        "The signal is above the limit of this pin while the part has no supply, so it can power the part."},
    [CP_RAIL_CODE_SEQUENCE_ORDER] = {"sequence_order",
        "The second rail can be ready too early."},
    [CP_RAIL_CODE_SEQUENCE_LATE] = {"sequence_late",
        "The second rail can be ready too late."},
    [CP_RAIL_CODE_WRONG_NET] = {"wrong_net",
        "The circuit connects this contact to another net."},
    [CP_RAIL_CODE_WRONG_CONTACT_ROLE] = {"wrong_contact_role",
        "The role of the contact does not agree with the declarations of its net."},
    [CP_RAIL_CODE_SOURCE_AGAINST_SOURCE] = {"source_against_source",
        "Both sides of the connector supply this contact."},
    [CP_RAIL_CODE_MATE_ROLE] = {"mate_role_mismatch",
        "The mating contact does not have the opposite role."},
    [CP_RAIL_CODE_DUPLICATE_MATE_PIN] = {"duplicate_mate_pin",
        "Two contacts name the same mating contact."},
    [CP_RAIL_CODE_UNREVIEWED] = {"unreviewed",
        "The declaration has no complete review. Examine it, and then add the reviewer, the date and the digest of this report."},
    [CP_RAIL_CODE_STALE_REVIEW] = {"stale_review",
        "The declaration or a rating that it uses changed after the review. Examine it again."},
    [CP_RAIL_CODE_MISSING_EVIDENCE] = {"missing_evidence",
        "The statement has no evidence or no reason."},
    [CP_RAIL_CODE_MISSING_NUMBER] = {"missing_number",
        "The model does not state this number for the operating case."},
    [CP_RAIL_CODE_MISSING_BOUND] = {"missing_bound",
        "The statement does not have the bound that the worst case needs."},
    [CP_RAIL_CODE_MISSING_RATING] = {"missing_rating",
        "The part record has no recommended rating with this parameter and these conditions."},
    [CP_RAIL_CODE_ABSOLUTE_ONLY] = {"absolute_maximum_only",
        "No recommended operating limit supports this number. The part record has an absolute maximum that the number reaches or that is its only source. An absolute maximum is not an operating limit, and Copperline does not use it as one."},
    [CP_RAIL_CODE_CONFLICTING_SOURCES] = {"conflicting_sources",
        "Two sources state different values. Copperline does not select one of them."},
    [CP_RAIL_CODE_INCOMPLETE_RECORD] = {"incomplete_part_record",
        "The part record has missing or contradictory statements. Use the command copperline check part."},
    [CP_RAIL_CODE_PART_NUMBER] = {"part_number_conflict",
        "The circuit states another part number than the part record, and the plan has no override."},
    [CP_RAIL_CODE_PIN_ROLE] = {"pin_role_conflict",
        "The role of a pin does not agree with its electrical type in the part record."},
    [CP_RAIL_CODE_OPEN_PIN] = {"open_pin",
        "A pin of the declaration has no net."},
    [CP_RAIL_CODE_SPLIT_LOAD] = {"split_pins",
        "The pins of the declaration are on different nets. Use one declaration for each net."},
    [CP_RAIL_CODE_NOT_ON_RAIL] = {"not_on_rail",
        "The pin is not on a declared rail."},
    [CP_RAIL_CODE_UNDECLARED_LOAD] = {"undeclared_load",
        "A fitted part is on the rail, and no declaration states its current."},
    [CP_RAIL_CODE_NO_LOAD] = {"no_declared_load",
        "No fitted load of the rail states a current, so there is nothing to compare."},
    [CP_RAIL_CODE_NO_SOURCE] = {"no_source",
        "No fitted source supplies the rail."},
    [CP_RAIL_CODE_MULTIPLE_SOURCES] = {"multiple_sources",
        "More than one source supplies the rail. This check does not divide the current."},
    [CP_RAIL_CODE_SOURCE_CYCLE] = {"source_cycle",
        "The rail supplies itself through its sources."},
    [CP_RAIL_CODE_UNDECLARED_RETURN] = {"undeclared_return",
        "The model does not declare the return of the rail."},
    [CP_RAIL_CODE_NO_RETURN_CURRENT] = {"no_return_current",
        "No rail with an external source uses this return."},
    [CP_RAIL_CODE_POLARITY] = {"unsupported_polarity",
        "This calculation does not support a negative voltage."},
    [CP_RAIL_CODE_OVERFLOW] = {"value_overflow",
        "The exact result is outside the supported range."},
    [CP_RAIL_CODE_PEAK_BELOW_CONTINUOUS] = {"peak_below_continuous",
        "The stated peak current is less than the continuous current."},
    [CP_RAIL_CODE_CASE_NOT_STATED] = {"case_not_stated",
        "A requirement or a number has an operating case that the model does not check."},
    [CP_RAIL_CODE_NO_RAIL_FOR_REQUIREMENT] = {"no_rail_for_requirement",
        "No rail and no sequence names this voltage, current or time requirement."},
    [CP_RAIL_CODE_MEASUREMENT] = {"measurement_not_compared",
        "This check does not compare a measurement of this type."},
    [CP_RAIL_CODE_AMBIGUOUS_LOAD] = {"ambiguous_load_mode",
        "The requirement does not say if its current is continuous or a peak."},
    [CP_RAIL_CODE_LOAD_ABOVE_REQUIREMENT] = {"load_above_requirement",
        "The stated loads take more current than the load of the requirement."},
    [CP_RAIL_CODE_NO_DRIVER] = {"no_driver",
        "No declared pin gives this level to the net."},
    [CP_RAIL_CODE_NO_RECEIVER] = {"no_receiver",
        "No declared pin receives this net."},
    [CP_RAIL_CODE_EXCLUSIVE_DRIVE] = {"exclusive_drive_not_stated",
        "More than one pin can drive the net. State why only one of them drives at a time."},
    [CP_RAIL_CODE_MISSING_SUPPLY_PIN] = {"missing_supply_pin",
        "The port needs a supply pin for this level."},
    [CP_RAIL_CODE_NO_COMMON_START] = {"no_common_start",
        "The two rails have no common start event in ready_after."},
    [CP_RAIL_CODE_SEQUENCE_NOT_STATED] = {"sequence_not_stated",
        "No sequence connects this rail to the first rail. State one, or state why no order is necessary."},
    [CP_RAIL_CODE_UNDECLARED_RAIL] = {"undeclared_rail",
        "The net has a power pin, and the model does not declare it."},
    [CP_RAIL_CODE_UNDECLARED_PORT] = {"undeclared_port",
        "A pin of the net has no declared port, so its effect on the net is not known."},
    [CP_RAIL_CODE_UNDECLARED_INTERFACE] = {"undeclared_interface",
        "The net connects fitted parts, and the model does not declare it."},
    [CP_RAIL_CODE_UNDECLARED_CONNECTOR] = {"undeclared_connector",
        "The external source has no connector declaration."},
    [CP_RAIL_CODE_UNDECLARED_CONTACT] = {"undeclared_contact",
        "The connector declaration does not have this connected pin."},
    [CP_RAIL_CODE_UNUSED_NUMBER] = {"unused_number",
        "No rule compares this number for the kind or the role of its declaration. Remove it, or correct the kind or the role."},
    [CP_RAIL_CODE_UNUSED_DECLARATION] = {"unused_declaration",
        "No result uses this declaration, so nothing that it states was compared."},
    [CP_RAIL_CODE_OUT_OF_SCOPE] = {"out_of_scope",
        "A reviewed statement excludes this item from the check."},
    [CP_RAIL_CODE_SAME_DOMAIN] = {"same_domain",
        "The receiver has power each time that the driver has power."}
};

static const Text assumptions[CP_RAIL_ASSUME_COUNT] = {
    {"peaks_coincide", "All peak currents occur at the same time."},
    {"one_peak_at_a_time",
     "Only one load has its peak at a time, and the others take their continuous current. The rail states this rule."},
    {"startup_coincides", "All startup currents occur at the same time."},
    {"steady_voltage",
     "A converter gives its steady output voltage and its stated efficiency in each load mode."},
    {"return_path",
     "The full current of these rails goes through the return, and its pins share the current."},
    {"zero_minimum_drop",
     "No minimum drop is stated, so the highest output voltage is the input voltage."},
    {"conditions_not_compared",
     "The conditions in the evidence were not compared with the operating case."},
    {"exclusive_drive", "Only one driver is active at a time, as stated."},
    {"dropout_not_stated",
     "The converter states no dropout, so only its supply range was compared."},
    {"driven_to_supply",
     "Without a stated maximum, the high level of the driver reaches its supply."},
    {"net_can_float",
     "The net has no level while no driver is active."},
    {"mating_part",
     "The contacts of the mating part are as stated. Copperline did not examine that part."},
    {"inrush_not_compared",
     "The current that charges capacitors is only in this sum if a load states it. Its waveform was not compared."},
    {"pin_role_stated",
     "The electrical type of a pin in the part record permits more than one role, so the role is as stated."},
    {"no_load_on_signal",
     "A part on the net has a reason for no load, so its effect on the level was not compared."}
};

const char *cp_rail_code_name(CpRailCode code)
{
    return (size_t)code < (size_t)CP_RAIL_CODE_COUNT ? codes[code].name : "";
}

const char *cp_rail_code_message(CpRailCode code)
{
    return (size_t)code < (size_t)CP_RAIL_CODE_COUNT ? codes[code].message
                                                     : "";
}

const char *cp_rail_assumption_name(unsigned index)
{
    return index < (unsigned)CP_RAIL_ASSUME_COUNT ? assumptions[index].name
                                                  : "";
}

const char *cp_rail_assumption_message(unsigned index)
{
    return index < (unsigned)CP_RAIL_ASSUME_COUNT ? assumptions[index].message
                                                  : "";
}

const char *cp_rail_summary(const CpRailCheck *check)
{
    if (check->counts.fail > 0U) {
        return check->complete
            ? "A rail or an interface is outside its stated limits."
            : "A rail or an interface is outside its stated limits, and the check is incomplete.";
    }
    if (check->complete) {
        return "Each stated rail and interface is inside its stated limits. This is not a verified design.";
    }
    return check->result_count == 0U
        ? "The model has nothing to check."
        : "The check is incomplete. A missing or unreviewed statement does not pass.";
}
