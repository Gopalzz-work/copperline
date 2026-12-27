#include "rule_inputs.h"
#include "text.h"

/* KiCad examines one object of a net at random for net_not_bus_member,
 * bus_to_bus_conflict and no_connect_connected, so it can be silent about the
 * others. The simulation of a part reads model files at each place, also outside
 * the project. */
static const CpRuleInputs rows[] = {
    {"bus_to_net_conflict", CP_INPUT_NETS, 0U, true, false},
    {"bus_to_bus_conflict", CP_INPUT_NETS, 0U, true, false},
    {"net_not_bus_member", CP_INPUT_NETS, 0U, true, false},
    {"no_connect_connected", CP_INPUT_NETS, 0U, true, false},
    {"no_connect_dangling", CP_INPUT_NETS, 0U, false, false},
    {"label_dangling", CP_INPUT_NETS, 0U, true, false},
    {"wire_dangling", CP_INPUT_NETS, 0U, true, false},
    {"pin_not_connected", CP_INPUT_NETS, 0U, true, false},
    {"pin_to_pin", CP_INPUT_NETS, 0U, false, false},
    {"pin_not_driven", CP_INPUT_NETS, 0U, false, false},
    {"power_pin_not_driven", CP_INPUT_NETS, 0U, false, false},
    {"multiple_net_names", CP_INPUT_NETS, 0U, false, false},
    {"isolated_pin_label", CP_INPUT_NETS, 0U, true, false},
    {"unconnected_wire_endpoint", CP_INPUT_NETS, 0U, true, false},
    {"hier_label_mismatch", CP_INPUT_NETS, 0U, true, false},
    {"label_multiple_wires", CP_INPUT_NETS, 0U, true, false},
    {"four_way_junction", CP_INPUT_NETS, 0U, true, false},
    {"same_local_global_label", CP_INPUT_NETS, 0U, false, false},
    {"same_local_global_power", CP_INPUT_NETS, 0U, false, false},
    {"different_unit_net",
     CP_INPUT_PART | CP_INPUT_UNITS | CP_INPUT_PINS, 0U, false, false},
    {"duplicate_pins",
     CP_INPUT_PART | CP_INPUT_UNITS | CP_INPUT_PINS, 0U, false, false},
    {"ground_pin_not_ground",
     CP_INPUT_PART | CP_INPUT_UNITS | CP_INPUT_PINS, 0U, false, false},
    {"missing_unit", CP_INPUT_UNITS | CP_INPUT_PINS, 0U, false, false},
    {"missing_input_pin", CP_INPUT_UNITS | CP_INPUT_PINS, 0U, false, false},
    {"missing_bidi_pin", CP_INPUT_UNITS | CP_INPUT_PINS, 0U, false, false},
    {"missing_power_pin", CP_INPUT_UNITS | CP_INPUT_PINS, 0U, false, false},
    {"stacked_pin_name", CP_INPUT_UNITS | CP_INPUT_PINS, 0U, false, false},
    {"endpoint_off_grid", CP_INPUT_ENDS, 0U, true, false},
    {"duplicate_sheet_names", CP_INPUT_NAME, 2U, true, false},
    {"similar_labels", CP_INPUT_NAME, 2U, false, false},
    {"similar_power", CP_INPUT_NAME, 2U, false, false},
    {"similar_label_and_power", CP_INPUT_NAME, 2U, false, false},
    {"single_global_label", CP_INPUT_NAME, 1U, false, false},
    {"field_name_whitespace", CP_INPUT_FIELD_NAMES, 1U, false, false},
    {"different_unit_footprint", CP_INPUT_FOOTPRINT, 2U, true, false},
    {"undefined_netclass", CP_INPUT_CLASS | CP_INPUT_CLASSES, 1U, true, false},
    {"footprint_filter",
     CP_INPUT_FOOTPRINT | CP_INPUT_FILTERS, 1U, true, false},
    {"footprint_link_issues",
     CP_INPUT_FOOTPRINT | CP_INPUT_LIBRARIES, 1U, true, false},
    {"lib_symbol_issues",
     CP_INPUT_LIBRARY_ID | CP_INPUT_LIBRARIES, 1U, true, false},
    {"lib_symbol_mismatch",
     CP_INPUT_LIBRARY_ID | CP_INPUT_DEFINITION | CP_INPUT_LIBRARIES, 1U, true, false},
    {"unresolved_variable",
     CP_INPUT_TEXTS | CP_INPUT_SYMBOL_TEXTS, 1U, true, false},
    {"generic-warning",
     CP_INPUT_TEXTS | CP_INPUT_SYMBOL_TEXTS | CP_INPUT_WORDS, 1U, true, false},
    {"generic-error",
     CP_INPUT_TEXTS | CP_INPUT_SYMBOL_TEXTS | CP_INPUT_WORDS, 1U, true, false},
    {"simulation_model_issue", CP_INPUT_PROJECT, 0U, true, false},
    {"bus_definition_conflict", CP_INPUT_PROJECT, 0U, true, true},
    {"bus_entry_needed", CP_INPUT_PROJECT, 0U, true, true},
    {"duplicate_reference", CP_INPUT_PROJECT, 0U, true, true},
    {"extra_units", CP_INPUT_PROJECT, 0U, true, true},
    {"unannotated", CP_INPUT_PROJECT, 0U, true, true},
    {"unit_value_mismatch", CP_INPUT_PROJECT, 0U, true, true}
};

static const CpRuleInputs unknown = {"", CP_INPUT_PROJECT, 0U, true, false};

/* One for each bit of CpInput. */
static const char *const names[CP_INPUT_COUNT] = {
    "nets of the objects", "nets of all pins of the part", "placed units",
    "units and pins of the definition", "ends off the grid", "names",
    "field names", "footprint", "net class field", "library identifier",
    "texts of the object", "complete definition", "footprint filters",
    "texts of the definition", "net classes", "libraries",
    "text of the finding", "all files"
};

const CpRuleInputs *cp_rule_inputs(const char *rule)
{
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0] && rule != NULL; ++i) {
        if (cp_text_is(rule, rows[i].rule)) {
            return &rows[i];
        }
    }
    return &unknown;
}

size_t cp_rule_inputs_count(void)
{
    return sizeof rows / sizeof rows[0];
}

const CpRuleInputs *cp_rule_inputs_at(size_t index)
{
    return index < sizeof rows / sizeof rows[0] ? &rows[index] : NULL;
}

const char *cp_rule_input_name(size_t bit)
{
    return bit < (size_t)CP_INPUT_COUNT ? names[bit] : "";
}
