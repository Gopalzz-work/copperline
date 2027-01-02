#include "layout_obligation.h"
#include "text.h"

/* The roles that a rule needs. */
enum {
    ROLE_SERVES = 1 << CP_OBL_ROLE_SERVES,
    ROLE_GROUND = 1 << CP_OBL_ROLE_REFERENCE,
    ROLE_SERVES_GROUND = ROLE_SERVES | ROLE_GROUND,
    ROLE_AWAY = 1 << CP_OBL_ROLE_AWAY_FROM
};

enum {
    NEEDS_CURRENT = 1 << CP_OBL_INPUT_CURRENT,
    NEEDS_AMBIENT = 1 << CP_OBL_INPUT_AMBIENT,
    NEEDS_HEAT = (1 << CP_OBL_INPUT_POWER) | (1 << CP_OBL_INPUT_AMBIENT),
    NEEDS_COPPER_HEAT = (1 << CP_OBL_INPUT_CURRENT)
        | (1 << CP_OBL_INPUT_AMBIENT),
    NEEDS_POSITION = (1 << CP_OBL_INPUT_POSITION_X)
        | (1 << CP_OBL_INPUT_POSITION_Y)
};

/* The order is that of CpOblRuleId. The last text of a row is the definition
 * that a checker follows. */
static const CpOblRule rules[CP_OBL_RULE_COUNT] = {
    {CP_OBL_DECOUPLING_PIN_DISTANCE, CP_OBL_FAMILY_DECOUPLING,
     "decoupling.pin_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Straight distance from the copper of the capacitor pad to the "
     "copper of the supply pin that it serves"},
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, CP_OBL_FAMILY_DECOUPLING,
     "decoupling.loop_inductance", CP_OBL_INDUCTANCE, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES_GROUND, 0U,
     "Inductance of the full loop from the supply pin through the "
     "capacitor to the ground pin"},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, CP_OBL_FAMILY_DECOUPLING,
     "decoupling.own_ground_via", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_GROUND, 0U,
     "Distance along the copper from the ground pad of the "
     "capacitor to a ground via that no other part uses. It is a "
     "failure if there is no such via"},
    {CP_OBL_DECOUPLING_THIN_CONNECTION, CP_OBL_FAMILY_DECOUPLING,
     "decoupling.thin_connection", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Capacitor pads with a trace or spoke to the via that is narrower "
     "than the smaller side of the pad"},
    {CP_OBL_DECOUPLING_VALUE_RATIO, CP_OBL_FAMILY_DECOUPLING,
     "decoupling.value_ratio", CP_OBL_RATIO, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, false, false, false, false,
     ROLE_SERVES, 0U,
     "Largest divided by smallest capacitance of the capacitors in "
     "parallel at one supply pin"},
    {CP_OBL_DECOUPLING_VALUE_ORDER, CP_OBL_FAMILY_DECOUPLING,
     "decoupling.value_order", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, false, false, false, false,
     ROLE_SERVES, 0U,
     "Capacitors that are nearer to the supply pin than another one with a "
     "smaller rank, or as near"},
    {CP_OBL_SWITCHING_LOOP_LENGTH, CP_OBL_FAMILY_SWITCHING,
     "switching.loop_length", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Length of the loop with the fast switched current, along the "
     "copper"},
    {CP_OBL_SWITCHING_LOOP_LAYERS, CP_OBL_FAMILY_SWITCHING,
     "switching.loop_layers", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Copper layers that the loop with the fast switched current "
     "uses"},
    {CP_OBL_SWITCHING_NODE_AREA, CP_OBL_FAMILY_SWITCHING,
     "switching.node_area", CP_OBL_AREA, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Copper area of the switch node on all layers"},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, CP_OBL_FAMILY_SWITCHING,
     "switching.feedback_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_SPAN, true, false, false, true,
     ROLE_AWAY, 0U,
     "Smallest distance from the feedback trace to the switch node "
     "and the inductor"},
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, CP_OBL_FAMILY_OSCILLATOR,
     "oscillator.chip_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Longest straight distance from the copper of an oscillator pad "
     "to the copper of its pin on the chip"},
    {CP_OBL_OSCILLATOR_OTHER_SIDE, CP_OBL_FAMILY_OSCILLATOR,
     "oscillator.other_side", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Oscillator parts that are not on the side of the chip"},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, CP_OBL_FAMILY_OSCILLATOR,
     "oscillator.board_edge_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_EDGE, true, false, false, false,
     0U, 0U,
     "Smallest distance from the oscillator copper to the board "
     "edge"},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, CP_OBL_FAMILY_OSCILLATOR,
     "oscillator.plane_edge_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_EDGE, true, false, false, false,
     ROLE_GROUND, 0U,
     "Smallest distance from the oscillator copper to the edge of "
     "its ground plane, or 0 if a part is not above the plane"},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, CP_OBL_FAMILY_OSCILLATOR,
     "oscillator.connector_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_SPAN, true, false, false, true,
     0U, 0U,
     "Smallest distance from the oscillator copper to the area of a "
     "connector"},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, CP_OBL_FAMILY_OSCILLATOR,
     "oscillator.ground_gaps", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_GROUND, 0U,
     "Gaps in the ground plane beneath the oscillator. No plane is one "
     "gap"},
    {CP_OBL_OSCILLATOR_SIGNALS_BENEATH, CP_OBL_FAMILY_OSCILLATOR,
     "oscillator.signals_beneath", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_GROUND, 0U,
     "Other signals beneath the oscillator, on each layer from the "
     "oscillator to its ground plane, with the layer of that plane"},
    {CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, CP_OBL_FAMILY_OSCILLATOR,
     "oscillator.signal_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_SPAN, true, false, false, true,
     ROLE_GROUND, 0U,
     "Smallest distance from the oscillator copper to another "
     "signal on a layer from the oscillator to its ground plane"},
    {CP_OBL_MATCHING_GROUP_SPREAD, CP_OBL_FAMILY_MATCHING,
     "matching.group_spread", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, true, false, false,
     0U, 0U,
     "Longest minus shortest routed length in the group, as KiCad "
     "measures it"},
    {CP_OBL_MATCHING_PAIR_SKEW, CP_OBL_FAMILY_MATCHING,
     "matching.pair_skew", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, true, false, false,
     0U, 0U,
     "Difference of the two routed lengths of the pair"},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, CP_OBL_FAMILY_MATCHING,
     "matching.via_difference", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, true, false, false,
     0U, 0U,
     "Largest minus smallest number of vias in the group"},
    {CP_OBL_MATCHING_LAYERS, CP_OBL_FAMILY_MATCHING,
     "matching.layers", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Copper layers that the traces of the group use, also at the pads"},
    {CP_OBL_PAIR_WIDTH, CP_OBL_FAMILY_PAIR,
     "pair.width", CP_OBL_LENGTH, CP_OBL_BOUND_RANGE,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Smallest and largest trace width of the pair"},
    {CP_OBL_PAIR_GAP, CP_OBL_FAMILY_PAIR,
     "pair.gap", CP_OBL_LENGTH, CP_OBL_BOUND_RANGE,
     CP_OBL_FIT_BY_NONE, true, true, false, false,
     0U, 0U,
     "Smallest and largest gap where the traces of the pair run parallel "
     "beside each other on one layer"},
    {CP_OBL_PAIR_UNCOUPLED_LENGTH, CP_OBL_FAMILY_PAIR,
     "pair.uncoupled_length", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, true, false, false,
     0U, 0U,
     "Length of the pair without a parallel trace of the other net beside "
     "it on the same layer, or with a gap that pair.gap does not count"},
    {CP_OBL_PAIR_UNPAIRED_VIAS, CP_OBL_FAMILY_PAIR,
     "pair.unpaired_vias", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Largest difference, for each two layers, between the number of "
     "vias of the two nets that connect them"},
    {CP_OBL_PAIR_SPACING, CP_OBL_FAMILY_PAIR,
     "pair.spacing", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_SPAN, true, false, false, true,
     0U, 0U,
     "Smallest distance from the pair to another signal on the same layer"},
    {CP_OBL_IMPEDANCE_SINGLE, CP_OBL_FAMILY_IMPEDANCE,
     "impedance.single", CP_OBL_RESISTANCE, CP_OBL_BOUND_RANGE,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Smallest and largest impedance of the trace to its reference "
     "plane"},
    {CP_OBL_IMPEDANCE_DIFFERENTIAL, CP_OBL_FAMILY_IMPEDANCE,
     "impedance.differential", CP_OBL_RESISTANCE, CP_OBL_BOUND_RANGE,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Smallest and largest differential impedance of the pair"},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, CP_OBL_FAMILY_IMPEDANCE,
     "impedance.trace_width", CP_OBL_LENGTH, CP_OBL_BOUND_RANGE,
     CP_OBL_FIT_BY_NONE, true, true, false, false,
     0U, 0U,
     "Smallest and largest width of the trace with a controlled "
     "impedance"},
    {CP_OBL_RETURN_PLANE_CROSSINGS, CP_OBL_FAMILY_RETURN,
     "return.plane_crossings", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Places where the trace leaves its reference plane: a split, a slot, "
     "a slot of clearance holes that overlap, or the outer edge"},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, CP_OBL_FAMILY_RETURN,
     "return.missing_ground_via", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_GROUND, 0U,
     "Layer changes of the trace to another reference plane, if no ground "
     "via on the board connects the two planes"},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, CP_OBL_FAMILY_RETURN,
     "return.ground_via_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, true,
     ROLE_GROUND, 0U,
     "Longest distance from a layer change of the trace to another "
     "reference plane to the nearest ground via that connects the two planes"},
    {CP_OBL_RETURN_UNCONNECTED_COPPER, CP_OBL_FAMILY_RETURN,
     "return.unconnected_copper", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, true, false,
     0U, 0U,
     "Zone areas, tracks, vias and copper shapes that connect to no pad"},
    {CP_OBL_RETURN_GROUND_SPLITS, CP_OBL_FAMILY_RETURN,
     "return.ground_splits", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, true, false,
     ROLE_GROUND, 0U,
     "Areas of the ground planes on one layer that do not connect to "
     "each other there, or by vias to one area of the same net on "
     "another layer, minus 1"},
    {CP_OBL_STACKUP_PLANE_DISTANCE, CP_OBL_FAMILY_STACKUP,
     "stackup.plane_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_PLANE, true, false, true, false,
     0U, 0U,
     "Largest distance from a layer with signals to the nearest plane layer"},
    {CP_OBL_STACKUP_ASYMMETRY, CP_OBL_FAMILY_STACKUP,
     "stackup.asymmetry", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, true, false,
     0U, 0U,
     "Layers without an equal layer at the same distance from the "
     "middle of the board"},
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, CP_OBL_FAMILY_CRITICAL,
     "critical.clock_edge_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_EDGE, true, false, false, false,
     0U, 0U,
     "Smallest distance from a clock or another fast trace to the "
     "board edge"},
    {CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, CP_OBL_FAMILY_CRITICAL,
     "critical.reset_edge_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_EDGE, true, false, false, false,
     0U, 0U,
     "Smallest distance from a reset or another sensitive trace to "
     "the board edge"},
    {CP_OBL_CRITICAL_LAYERS, CP_OBL_FAMILY_CRITICAL,
     "critical.layers", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, false, false, false, false,
     0U, 0U,
     "Copper layers that the trace uses"},
    {CP_OBL_CRITICAL_SPACING, CP_OBL_FAMILY_CRITICAL,
     "critical.spacing", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_SPAN, true, true, false, true,
     0U, 0U,
     "Smallest distance from the trace to another signal on the same layer"},
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, CP_OBL_FAMILY_CRITICAL,
     "critical.guard_ring_gaps", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_GROUND, 0U,
     "Gaps in the guard ring of a high-impedance input. No ring is one "
     "gap"},
    {CP_OBL_CURRENT_COPPER_WIDTH, CP_OBL_FAMILY_CURRENT,
     "current.copper_width", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_NONE, true, true, false, false,
     0U, 0U,
     "Narrowest copper in the path of the current"},
    {CP_OBL_CURRENT_VIA_COUNT, CP_OBL_FAMILY_CURRENT,
     "current.via_count", CP_OBL_COUNT, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_NONE, true, false, false, true,
     0U, 0U,
     "Vias in parallel at the layer change of the current with the "
     "fewest vias"},
    {CP_OBL_CURRENT_VOLTAGE_DROP, CP_OBL_FAMILY_CURRENT,
     "current.voltage_drop", CP_OBL_VOLTAGE, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, NEEDS_CURRENT | NEEDS_AMBIENT,
     "Voltage drop along the path of the current"},
    {CP_OBL_CURRENT_DENSITY, CP_OBL_FAMILY_CURRENT,
     "current.density", CP_OBL_DENSITY, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, NEEDS_CURRENT,
     "Highest current density in the path of the current"},
    {CP_OBL_CURRENT_TEMPERATURE, CP_OBL_FAMILY_CURRENT,
     "current.temperature", CP_OBL_TEMPERATURE, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, NEEDS_COPPER_HEAT,
     "Highest calculated temperature of the copper in the path of the "
     "current"},
    {CP_OBL_HEAT_PAD_VIAS, CP_OBL_FAMILY_HEAT,
     "heat.pad_vias", CP_OBL_COUNT, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Vias with their center inside the thermal pad that connect to the "
     "largest area of copper on another layer"},
    {CP_OBL_HEAT_PLANE_CONTACT, CP_OBL_FAMILY_HEAT,
     "heat.plane_contact", CP_OBL_AREA, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Largest connected area of copper on another layer that a via "
     "in the thermal pad reaches"},
    {CP_OBL_HEAT_COPPER_AREA, CP_OBL_FAMILY_HEAT,
     "heat.copper_area", CP_OBL_AREA, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_NONE, false, false, false, false,
     0U, 0U,
     "Filled copper that touches the hot pin or thermal pad on its own "
     "layer"},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, CP_OBL_FAMILY_HEAT,
     "heat.sensitive_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_SPAN, true, false, false, false,
     ROLE_AWAY, 0U,
     "Smallest distance from the hot part to the parts that it must stay "
     "away from"},
    {CP_OBL_HEAT_TEMPERATURE, CP_OBL_FAMILY_HEAT,
     "heat.temperature", CP_OBL_TEMPERATURE, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, NEEDS_HEAT,
     "Highest calculated temperature of the copper at the pads of the part"},
    {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, CP_OBL_FAMILY_PROTECTION,
     "protection.connector_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Distance along the copper from the pad of the connector pin to "
     "the pad of the protection part"},
    {CP_OBL_PROTECTION_PATH_ORDER, CP_OBL_FAMILY_PROTECTION,
     "protection.path_order", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Paths from the connector to the circuit that do not go "
     "through the pad of the protection part first"},
    {CP_OBL_PROTECTION_SIDE_BRANCH, CP_OBL_FAMILY_PROTECTION,
     "protection.side_branch", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Length of the branch from the signal path to the pad of the "
     "protection part"},
    {CP_OBL_PROTECTION_TRACE_WIDTH, CP_OBL_FAMILY_PROTECTION,
     "protection.trace_width", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Narrowest copper in the path from the connector through the "
     "protection part to ground"},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, CP_OBL_FAMILY_PROTECTION,
     "protection.ground_via_distance", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_GROUND, 0U,
     "Distance along the copper from the ground pad of the protection "
     "part to the nearest ground via"},
    {CP_OBL_PROTECTION_FILTER_COUPLING, CP_OBL_FAMILY_PROTECTION,
     "protection.filter_coupling", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Pieces of copper beneath, above or across a filter or a "
     "common-mode choke"},
    {CP_OBL_ISOLATION_CLEARANCE, CP_OBL_FAMILY_ISOLATION,
     "isolation.clearance", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_SPAN, true, true, false, false,
     ROLE_GROUND, 0U,
     "Smallest distance between copper of the two sides, on the same "
     "layer or on different layers"},
    {CP_OBL_ISOLATION_CREEPAGE, CP_OBL_FAMILY_ISOLATION,
     "isolation.creepage", CP_OBL_LENGTH, CP_OBL_BOUND_MIN,
     CP_OBL_FIT_BY_NONE, true, true, false, false,
     ROLE_GROUND, 0U,
     "Smallest distance along the surface between the two sides"},
    {CP_OBL_ISOLATION_BRIDGES, CP_OBL_FAMILY_ISOLATION,
     "isolation.bridges", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_GROUND, 0U,
     "Pieces of copper without a side in the space between the two sides"},
    {CP_OBL_SENSE_OFF_PAD_STARTS, CP_OBL_FAMILY_SENSE,
     "sense.off_pad_starts", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Sense lines that do not start on the pad of the sense "
     "resistor"},
    {CP_OBL_SENSE_UNPAIRED_LENGTH, CP_OBL_FAMILY_SENSE,
     "sense.unpaired_length", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Larger length of the two sense lines that does not run side by "
     "side"},
    {CP_OBL_SENSE_PARTS_BETWEEN, CP_OBL_FAMILY_SENSE,
     "sense.parts_between", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     ROLE_SERVES, 0U,
     "Pads, vias, traces and filled copper of other nets between the two "
     "sense lines"},
    {CP_OBL_MECHANICS_LOCK_OFFSET, CP_OBL_FAMILY_MECHANICS,
     "mechanics.lock_offset", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, NEEDS_POSITION,
     "Distance from the given position of a locked part or hole to "
     "its position on the board"},
    {CP_OBL_MECHANICS_HEIGHT, CP_OBL_FAMILY_MECHANICS,
     "mechanics.height", CP_OBL_LENGTH, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Height of the highest part in the area, or 0 without a part"},
    {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, CP_OBL_FAMILY_MECHANICS,
     "mechanics.courtyard_overlaps", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, true, true, false,
     0U, 0U,
     "Pairs of parts on the same side with courtyards that overlap"},
    {CP_OBL_MECHANICS_POLARITY, CP_OBL_FAMILY_MECHANICS,
     "mechanics.polarity", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, false, false,
     0U, 0U,
     "Subjects without a mark for their polarity on the board"},
    {CP_OBL_MECHANICS_TEST_ACCESS, CP_OBL_FAMILY_MECHANICS,
     "mechanics.test_access", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, true, false, true, false,
     0U, 0U,
     "Nodes that need a test point and that the test equipment "
     "cannot reach"},
    {CP_OBL_GENERAL_TRACE_LENGTH, CP_OBL_FAMILY_GENERAL,
     "general.trace_length", CP_OBL_LENGTH, CP_OBL_BOUND_RANGE,
     CP_OBL_FIT_BY_NONE, false, true, false, false,
     0U, 0U,
     "Smallest and largest routed length of the net"},
    {CP_OBL_GENERAL_VIA_COUNT, CP_OBL_FAMILY_GENERAL,
     "general.via_count", CP_OBL_COUNT, CP_OBL_BOUND_RANGE,
     CP_OBL_FIT_BY_NONE, false, true, false, false,
     0U, 0U,
     "Smallest and largest number of vias of the net"},
    {CP_OBL_GENERAL_DISTANCE, CP_OBL_FAMILY_GENERAL,
     "general.distance", CP_OBL_LENGTH, CP_OBL_BOUND_RANGE,
     CP_OBL_FIT_BY_SPAN, false, false, false, false,
     ROLE_AWAY, 0U,
     "Smallest and largest straight distance, from copper to copper, "
     "between the subject and the other objects"},
    {CP_OBL_GENERAL_PERSON_CHECK, CP_OBL_FAMILY_GENERAL,
     "general.person_check", CP_OBL_COUNT, CP_OBL_BOUND_MAX,
     CP_OBL_FIT_BY_NONE, false, false, true, false,
     0U, 0U,
     "Statements that no checker can measure"}
};

static const char *const families[CP_OBL_FAMILY_COUNT] = {
    "decoupling", "switching", "oscillator", "matching", "pair",
    "impedance", "return", "stackup", "critical", "current",
    "heat", "protection", "isolation", "sense", "mechanics", "general"
};

static const char *const units[CP_OBL_QUANTITY_COUNT] = {
    "count", "mm", "mm2", "ratio", "nH", "ohm", "V", "A/mm2", "degC",
    "A", "W"
};

const CpOblRule *cp_obl_rule(CpOblRuleId id)
{
    size_t index = (size_t)id;
    return index < (size_t)CP_OBL_RULE_COUNT ? &rules[index] : NULL;
}

const CpOblRule *cp_obl_rule_find(const char *name)
{
    for (size_t i = 0U; i < (size_t)CP_OBL_RULE_COUNT; ++i) {
        if (cp_text_is(name, rules[i].name)) {
            return &rules[i];
        }
    }
    return NULL;
}

const char *cp_obl_family_name(CpOblFamily family)
{
    size_t index = (size_t)family;
    return index < (size_t)CP_OBL_FAMILY_COUNT ? families[index] : "";
}

CpOblQuantity cp_obl_input_quantity(CpOblInputKind kind)
{
    switch (kind) {
    case CP_OBL_INPUT_CURRENT:
        return CP_OBL_CURRENT;
    case CP_OBL_INPUT_POWER:
        return CP_OBL_POWER;
    case CP_OBL_INPUT_AMBIENT:
        return CP_OBL_TEMPERATURE;
    case CP_OBL_INPUT_POSITION_X:
    case CP_OBL_INPUT_POSITION_Y:
    case CP_OBL_INPUT_COUNT:
    default:
        return CP_OBL_LENGTH;
    }
}

const char *cp_obl_unit(CpOblQuantity quantity)
{
    size_t index = (size_t)quantity;
    return index < (size_t)CP_OBL_QUANTITY_COUNT ? units[index] : "";
}

static const char *const states[] = {
    "not_checked", "pass", "fail", "not_applicable", "waived"
};

static const char *const reasons[CP_OBL_REASON_COUNT] = {
    "", "no_measurement", "no_limit", "no_input", "limit_conflict",
    "limit_outdated", "no_plane_height", "value_overflow", "other_board",
    "other_basis", "object_missing", "nothing_examined", "incomplete",
    "estimate_only", "outside_model", "undecided", "no_value", "absent",
    "above_max", "below_min",
    "kicad_violation", "not_applicable", "old_fills"
};

static const char *const blocks[CP_OBL_BLOCK_COUNT] = {
    "nothing_checked", "failed", "not_checked", "result_missing",
    "obligation_missing", "obligation_unconfirmed", "not_derived",
    "not_applicable",
    "profile_missing", "profile_other",
    "profile_unconfirmed", "profile_not_adopted", "limit_not_accepted",
    "kicad_proof_missing", "decision_unproven", "decision_missing",
    "object_unknown"
};

const char *cp_obl_state_name(CpOblState state)
{
    size_t index = (size_t)state;
    return index < sizeof states / sizeof states[0] ? states[index] : "";
}

const char *cp_obl_reason_name(CpOblReason reason)
{
    size_t index = (size_t)reason;
    return index < (size_t)CP_OBL_REASON_COUNT ? reasons[index] : "";
}

const char *cp_obl_block_name(CpOblBlock block)
{
    size_t index = (size_t)block;
    return index < (size_t)CP_OBL_BLOCK_COUNT ? blocks[index] : "";
}
