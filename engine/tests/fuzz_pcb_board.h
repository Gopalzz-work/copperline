/* The fixed files of the fuzz mode constraint-model. The input replaces the
 * constraint model or the process profile. The circuit is that of
 * fuzz_rail_board.h. */
#ifndef COPPERLINE_FUZZ_PCB_BOARD_H
#define COPPERLINE_FUZZ_PCB_BOARD_H

/* A rail model without a failure. */
static const char pcb_rails[] =
    "{\"schema\":\"copperline.rail-model.v1\",\"plan\":\"p\",\"requirements\":\"r\",\"cases\":[\"nominal\"],\"rails\":[{\"net\":\"V5\","
    "\"return\":\"GND\",\"peak_rule\":\"all_coincide\",\"evidence\":\"e\"},{\"net\":\"V3\",\"return\":\"GND\",\"peak_rule\":\"one_at_a_"
    "time\",\"requirements\":[\"PWR-1\"],\"ready_after\":\"V5\",\"ready\":{\"cases\":[\"nominal\"],\"min\":0.5,\"max\":2,\"unit\":\"ms"
    "\",\"evidence\":\"e\"},\"evidence\":\"e\"}],\"returns\":[{\"net\":\"GND\",\"continuous\":{\"cases\":[\"nominal\"],\"min\":2,\"unit"
    "\":\"A\",\"evidence\":\"e\"},\"startup\":{\"cases\":[\"nominal\"],\"min\":2,\"unit\":\"A\",\"evidence\":\"e\"},\"peak\":{\"cases\""
    ":[\"nominal\"],\"min\":2,\"unit\":\"A\",\"evidence\":\"e\"}}],\"sources\":[{\"id\":\"host\",\"component\":\"c_j1\",\"kind\":\"exte"
    "rnal\",\"pins\":[\"1\"],\"voltage\":{\"cases\":[\"nominal\"],\"min\":4.75,\"max\":5.25,\"unit\":\"V\",\"evidence\":\"e\"},\"eviden"
    "ce\":\"e\",\"continuous\":{\"cases\":[\"nominal\"],\"min\":0.5,\"unit\":\"A\",\"evidence\":\"e\"},\"startup\":{\"cases\":[\"nomina"
    "l\"],\"min\":0.8,\"unit\":\"A\",\"evidence\":\"e\"},\"peak\":{\"cases\":[\"nominal\"],\"min\":0.9,\"unit\":\"A\",\"evidence\":\"e"
    "\"}},{\"id\":\"ldo\",\"component\":\"c_u1\",\"kind\":\"linear\",\"pins\":[\"3\"],\"input_pins\":[\"1\"],\"supply\":{\"cases\":[\"n"
    "ominal\"],\"min\":4.5,\"max\":5.5,\"unit\":\"V\",\"evidence\":\"e\"},\"voltage\":{\"cases\":[\"nominal\"],\"min\":3.2,\"max\":3.4,"
    "\"unit\":\"V\",\"evidence\":\"e\"},\"dropout\":{\"cases\":[\"nominal\"],\"max\":0.3,\"unit\":\"V\",\"evidence\":\"e\"},\"quiescent"
    "\":{\"cases\":[\"nominal\"],\"max\":0.005,\"unit\":\"A\",\"evidence\":\"e\"},\"evidence\":\"e\",\"continuous\":{\"cases\":[\"nomin"
    "al\"],\"min\":0.3,\"unit\":\"A\",\"evidence\":\"e\"},\"startup\":{\"cases\":[\"nominal\"],\"min\":0.35,\"unit\":\"A\",\"evidence\""
    ":\"e\"},\"peak\":{\"cases\":[\"nominal\"],\"min\":0.35,\"unit\":\"A\",\"evidence\":\"e\"}}],\"loads\":[{\"id\":\"mcu\",\"component"
    "s\":[\"c_u2\"],\"pins\":[\"1\"],\"supply\":{\"cases\":[\"nominal\"],\"min\":3,\"max\":3.6,\"unit\":\"V\",\"evidence\":\"e\"},\"con"
    "tinuous\":{\"cases\":[\"nominal\"],\"max\":0.1,\"unit\":\"A\",\"evidence\":\"e\"},\"startup\":{\"cases\":[\"nominal\"],\"max\":0.1"
    "2,\"unit\":\"A\",\"evidence\":\"e\"},\"peak\":{\"cases\":[\"nominal\"],\"max\":0.14,\"unit\":\"A\",\"evidence\":\"e\"}},{\"id\":\""
    "pull\",\"components\":[\"c_r1\"],\"pins\":[\"1\"],\"no_load\":\"pull-up\"}],\"interfaces\":[{\"net\":\"TX\",\"evidence\":\"e\"},{"
    "\"net\":\"SDA\",\"evidence\":\"e\"}],\"ports\":[{\"id\":\"tx\",\"components\":[\"c_u2\"],\"pins\":[\"3\"],\"role\":\"output\",\"su"
    "pply_pin\":\"1\",\"voh\":{\"cases\":[\"nominal\"],\"of_supply\":0.8,\"min\":0,\"unit\":\"V\",\"evidence\":\"e\"},\"vol\":{\"cases"
    "\":[\"nominal\"],\"max\":0.4,\"unit\":\"V\",\"evidence\":\"e\"},\"evidence\":\"e\"},{\"id\":\"rx\",\"components\":[\"c_j1\"],\"pin"
    "s\":[\"3\"],\"role\":\"input\",\"supply_pin\":\"1\",\"vih\":{\"cases\":[\"nominal\"],\"min\":2,\"unit\":\"V\",\"evidence\":\"e\"},"
    "\"vil\":{\"cases\":[\"nominal\"],\"max\":0.8,\"unit\":\"V\",\"evidence\":\"e\"},\"input_max\":{\"cases\":[\"nominal\"],\"max\":5.5"
    ",\"unit\":\"V\",\"evidence\":\"e\"},\"unpowered_max\":{\"cases\":[\"nominal\"],\"max\":3.6,\"unit\":\"V\",\"evidence\":\"e\"},\"ev"
    "idence\":\"e\"},{\"id\":\"sda\",\"components\":[\"c_u2\",\"c_j1\"],\"pins\":[\"4\"],\"role\":\"open_drain_io\",\"supply_pin\":\"1"
    "\",\"vol\":{\"cases\":[\"nominal\"],\"max\":0.4,\"unit\":\"V\",\"evidence\":\"e\"},\"vih\":{\"cases\":[\"nominal\"],\"of_supply\":"
    "0.7,\"min\":0,\"unit\":\"V\",\"evidence\":\"e\"},\"vil\":{\"cases\":[\"nominal\"],\"of_supply\":0.3,\"max\":0,\"unit\":\"V\",\"evi"
    "dence\":\"e\"},\"input_max\":{\"cases\":[\"nominal\"],\"max\":5.5,\"unit\":\"V\",\"evidence\":\"e\"},\"unpowered_max\":{\"cases\":"
    "[\"nominal\"],\"max\":3.6,\"unit\":\"V\",\"evidence\":\"e\"},\"evidence\":\"e\"},{\"id\":\"pu\",\"components\":[\"c_r1\"],\"pins\""
    ":[\"2\"],\"role\":\"pull_up\",\"supply_pin\":\"1\",\"drop\":{\"cases\":[\"nominal\"],\"max\":0.02,\"unit\":\"V\",\"evidence\":\"e"
    "\"},\"evidence\":\"e\"}],\"connectors\":[{\"component\":\"c_j1\",\"mating_part\":\"M-1\",\"contacts\":[{\"pin\":\"1\",\"net\":\"V5"
    "\",\"role\":\"power_in\",\"mate_pin\":\"1\",\"mate_role\":\"power_out\"},{\"pin\":\"2\",\"net\":\"GND\",\"role\":\"return\",\"mate"
    "_pin\":\"2\",\"mate_role\":\"return\"},{\"pin\":\"3\",\"net\":\"TX\",\"role\":\"signal_out\",\"mate_pin\":\"3\",\"mate_role\":\"si"
    "gnal_in\"},{\"pin\":\"4\",\"net\":\"SDA\",\"role\":\"bidirectional\",\"mate_pin\":\"4\",\"mate_role\":\"bidirectional\"}],\"eviden"
    "ce\":\"e\"}],\"sequences\":[{\"id\":\"s\",\"first\":\"V5\",\"then\":\"V3\",\"delay\":{\"cases\":[\"nominal\"],\"min\":0,\"max\":2,"
    "\"unit\":\"ms\",\"evidence\":\"e\"},\"evidence\":\"e\"}],\"out_of_scope\":[]}";

/* A constraint model with each kind of obligation. */
static const char pcb_model[] =
    "{\"schema\":\"copperline.constraint-model.v1\",\"rails\":\"r\",\"profile\":\"p\",\"environment\":{\"condition\":\"dry\",\"creepage"
    "\":{\"table\":\"cr\"},\"clearance_table\":\"cl\",\"ambient\":{\"max\":50,\"unit\":\"degC\",\"evidence\":\"e\"},\"evidence\":\"e\"}"
    ",\"classes\":[{\"id\":\"POWER\",\"role\":\"r\",\"nets\":[\"V5\",\"V3\"],\"layers\":[\"outer\"],\"temperature_rise\":{\"max\":10,\""
    "unit\":\"K\",\"evidence\":\"e\"},\"length\":{\"max\":40,\"unit\":\"mm\",\"evidence\":\"e\"},\"voltage_drop\":{\"max\":100,\"unit\""
    ":\"mV\",\"evidence\":\"e\"},\"width\":{\"preferred\":0.5,\"max\":3,\"unit\":\"mm\"},\"evidence\":\"e\"},{\"id\":\"RETURN\",\"role"
    "\":\"r\",\"nets\":[\"GND\"],\"layers\":[\"outer\",\"inner\"],\"temperature_rise\":{\"max\":10,\"unit\":\"K\",\"evidence\":\"e\"},"
    "\"length\":{\"max\":40,\"unit\":\"mm\",\"evidence\":\"e\"},\"voltage_drop\":{\"max\":100,\"unit\":\"mV\",\"evidence\":\"e\"},\"evi"
    "dence\":\"e\"},{\"id\":\"SIG\",\"role\":\"r\",\"nets\":[\"TX\",\"SDA\"],\"layers\":[\"outer\",\"inner\"],\"temperature_rise\":{\"m"
    "ax\":10,\"unit\":\"K\",\"evidence\":\"e\"},\"voltage_reference\":\"GND\",\"current\":{\"max\":5,\"unit\":\"mA\",\"evidence\":\"e\""
    "},\"voltage\":{\"min\":0,\"max\":5.5,\"unit\":\"V\",\"evidence\":\"e\"},\"voltage_drop\":{\"not_applicable\":\"signal\"},\"clearan"
    "ce\":{\"preferred\":0.2,\"max\":0.5,\"unit\":\"mm\"},\"evidence\":\"e\"}],\"width_methods\":[{\"id\":\"o\",\"layer\":\"outer\",\"f"
    "actor\":0.048,\"rise_exponent\":0.44,\"area_exponent\":0.725,\"area_unit\":\"mil2\",\"valid\":{\"current_max\":{\"value\":10,\"uni"
    "t\":\"A\"},\"rise_min\":{\"value\":5,\"unit\":\"K\"},\"rise_max\":{\"value\":50,\"unit\":\"K\"},\"width_max\":{\"value\":10,\"unit"
    "\":\"mm\"}},\"evidence\":\"e\"},{\"id\":\"i\",\"layer\":\"inner\",\"factor\":0.024,\"rise_exponent\":0.44,\"area_exponent\":0.725,"
    "\"area_unit\":\"mil2\",\"valid\":{\"current_max\":{\"value\":10,\"unit\":\"A\"},\"rise_min\":{\"value\":5,\"unit\":\"K\"},\"rise_m"
    "ax\":{\"value\":50,\"unit\":\"K\"},\"width_max\":{\"value\":10,\"unit\":\"mm\"}},\"evidence\":\"e\"}],\"spacing_tables\":[{\"id\":"
    "\"cl\",\"kind\":\"clearance\",\"condition\":\"dry\",\"rows\":[{\"up_to\":{\"value\":15,\"unit\":\"V\"},\"distance\":{\"value\":0.1"
    ",\"unit\":\"mm\"}},{\"up_to\":{\"value\":30,\"unit\":\"V\"},\"distance\":{\"value\":0.2,\"unit\":\"mm\"}}],\"evidence\":\"e\"},{\""
    "id\":\"cr\",\"kind\":\"creepage\",\"condition\":\"dry\",\"rows\":[{\"up_to\":{\"value\":15,\"unit\":\"V\"},\"distance\":{\"value\""
    ":0.2,\"unit\":\"mm\"}},{\"up_to\":{\"value\":30,\"unit\":\"V\"},\"distance\":{\"value\":0.6,\"unit\":\"mm\"}}],\"evidence\":\"e\"}"
    "],\"obligations\":[{\"id\":\"near\",\"kind\":\"placement\",\"statement\":\"s\",\"verification\":\"human_review\",\"verifier\":\"v"
    "\",\"pins\":[{\"component\":\"c_u1\",\"pin\":\"3\"},{\"component\":\"c_u2\",\"pin\":\"1\"}],\"limits\":{\"distance\":{\"max\":5,\""
    "unit\":\"mm\",\"evidence\":\"e\"}},\"evidence\":\"e\"},{\"id\":\"fb\",\"kind\":\"feedback\",\"statement\":\"s\",\"verification\":"
    "\"checker\",\"verifier\":\"v\",\"pins\":[{\"component\":\"c_r1\",\"pin\":\"1\"}],\"away_from\":[\"V5\"],\"requirement\":\"PWR-1\","
    "\"cases\":[\"nominal\"],\"evidence\":\"e\"},{\"id\":\"ret\",\"kind\":\"return_path\",\"statement\":\"s\",\"verification\":\"checke"
    "r\",\"verifier\":\"v\",\"nets\":[\"TX\"],\"reference\":\"GND\",\"limits\":{\"track_length\":{\"max\":20,\"unit\":\"mm\",\"evidence"
    "\":\"e\"}},\"evidence\":\"e\"},{\"id\":\"pair\",\"kind\":\"pair\",\"statement\":\"s\",\"verification\":\"checker\",\"verifier\":\""
    "v\",\"nets\":[\"TX\",\"SDA\"],\"limits\":{\"skew\":{\"max\":1,\"unit\":\"mm\",\"evidence\":\"e\"},\"track_length\":{\"max\":30,\"u"
    "nit\":\"mm\",\"evidence\":\"e\"}},\"evidence\":\"e\"},{\"id\":\"vias\",\"kind\":\"via\",\"statement\":\"s\",\"verification\":\"che"
    "cker\",\"verifier\":\"v\",\"nets\":[\"TX\"],\"limits\":{\"via_count\":{\"max\":2,\"evidence\":\"e\"}},\"evidence\":\"e\"},{\"id\":"
    "\"probe\",\"kind\":\"test_access\",\"statement\":\"s\",\"verification\":\"bench_test\",\"verifier\":\"v\",\"pins\":[{\"component\""
    ":\"c_j1\",\"pin\":\"3\"}],\"evidence\":\"e\"}]}";

/* A process with each limit. */
static const char pcb_profile[] =
    "{\"schema\":\"copperline.process-profile.v1\",\"process\":\"p\",\"revision\":\"A\",\"copper\":{\"resistivity_nohm_m\":17.2,\"coeff"
    "icient_per_k\":0.0039,\"reference_degc\":20,\"evidence\":\"e\"},\"layers\":[{\"id\":\"outer\",\"thickness_min\":35,\"unit\":\"um\""
    ",\"evidence\":\"e\"},{\"id\":\"inner\",\"thickness_min\":0.017,\"unit\":\"mm\",\"evidence\":\"e\"}],\"limits\":[{\"id\":\"track_wi"
    "dth\",\"min\":0.1,\"unit\":\"mm\",\"max\":10,\"evidence\":\"e\"},{\"id\":\"clearance\",\"min\":0.1,\"unit\":\"mm\",\"evidence\":\""
    "e\"},{\"id\":\"hole_size\",\"min\":0.2,\"unit\":\"mm\",\"max\":6,\"evidence\":\"e\"},{\"id\":\"via_diameter\",\"min\":0.45,\"unit"
    "\":\"mm\",\"evidence\":\"e\"},{\"id\":\"annular_width\",\"min\":0.1,\"unit\":\"mm\",\"evidence\":\"e\"},{\"id\":\"hole_to_hole\","
    "\"min\":0.25,\"unit\":\"mm\",\"evidence\":\"e\"},{\"id\":\"hole_clearance\",\"min\":0.2,\"unit\":\"mm\",\"evidence\":\"e\"},{\"id"
    "\":\"edge_clearance\",\"min\":0.3,\"unit\":\"mm\",\"evidence\":\"e\"}],\"price_preferences\":[{\"id\":\"track_width\",\"value\":0."
    "15,\"unit\":\"mm\",\"evidence\":\"e\"},{\"id\":\"clearance\",\"value\":0.15,\"unit\":\"mm\",\"evidence\":\"e\"},{\"id\":\"hole_siz"
    "e\",\"value\":0.3,\"unit\":\"mm\",\"evidence\":\"e\"},{\"id\":\"via_diameter\",\"value\":0.6,\"unit\":\"mm\",\"evidence\":\"e\"}]}";

#endif
