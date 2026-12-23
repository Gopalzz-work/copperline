/* The fixed sources of the fuzz mode rail-model. The input is the rail model. */
#ifndef COPPERLINE_FUZZ_RAIL_BOARD_H
#define COPPERLINE_FUZZ_RAIL_BOARD_H

/* A connector, a regulator, a controller and a pull-up. */
static const char rail_circuit[] =
    "[{\"type\":\"source_component\",\"source_component_id\":\"c_j1\",\"name\":\"J1\"},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_j1_1\",\"source_component_id\":\"c_j1\",\"name\":\"pin1\",\"pin_number\":1},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_j1_2\",\"source_component_id\":\"c_j1\",\"name\":\"pin2\",\"pin_number\":2},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_j1_3\",\"source_component_id\":\"c_j1\",\"name\":\"pin3\",\"pin_number\":3},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_j1_4\",\"source_component_id\":\"c_j1\",\"name\":\"pin4\",\"pin_number\":4},"
    "{\"type\":\"source_component\",\"source_component_id\":\"c_u1\",\"name\":\"U1\"},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_u1_1\",\"source_component_id\":\"c_u1\",\"name\":\"pin1\",\"pin_number\":1},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_u1_2\",\"source_component_id\":\"c_u1\",\"name\":\"pin2\",\"pin_number\":2},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_u1_3\",\"source_component_id\":\"c_u1\",\"name\":\"pin3\",\"pin_number\":3},"
    "{\"type\":\"source_component\",\"source_component_id\":\"c_u2\",\"name\":\"U2\"},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_u2_1\",\"source_component_id\":\"c_u2\",\"name\":\"pin1\",\"pin_number\":1},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_u2_2\",\"source_component_id\":\"c_u2\",\"name\":\"pin2\",\"pin_number\":2},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_u2_3\",\"source_component_id\":\"c_u2\",\"name\":\"pin3\",\"pin_number\":3},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_u2_4\",\"source_component_id\":\"c_u2\",\"name\":\"pin4\",\"pin_number\":4},"
    "{\"type\":\"source_component\",\"source_component_id\":\"c_r1\",\"name\":\"R1\"},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_r1_1\",\"source_component_id\":\"c_r1\",\"name\":\"pin1\",\"pin_number\":1},"
    "{\"type\":\"source_port\",\"source_port_id\":\"c_r1_2\",\"source_component_id\":\"c_r1\",\"name\":\"pin2\",\"pin_number\":2},"
    "{\"type\":\"source_net\",\"source_net_id\":\"n_V5\",\"name\":\"V5\"},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_j1_1\",\"connected_source_port_ids\":[\"c_j1_1\"],\"connected_source_net_ids\":[\"n_V5\"]},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_u1_1\",\"connected_source_port_ids\":[\"c_u1_1\"],\"connected_source_net_ids\":[\"n_V5\"]},"
    "{\"type\":\"source_net\",\"source_net_id\":\"n_GND\",\"name\":\"GND\"},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_j1_2\",\"connected_source_port_ids\":[\"c_j1_2\"],\"connected_source_net_ids\":[\"n_GND\"]},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_u1_2\",\"connected_source_port_ids\":[\"c_u1_2\"],\"connected_source_net_ids\":[\"n_GND\"]},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_u2_2\",\"connected_source_port_ids\":[\"c_u2_2\"],\"connected_source_net_ids\":[\"n_GND\"]},"
    "{\"type\":\"source_net\",\"source_net_id\":\"n_V3\",\"name\":\"V3\"},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_u1_3\",\"connected_source_port_ids\":[\"c_u1_3\"],\"connected_source_net_ids\":[\"n_V3\"]},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_u2_1\",\"connected_source_port_ids\":[\"c_u2_1\"],\"connected_source_net_ids\":[\"n_V3\"]},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_r1_1\",\"connected_source_port_ids\":[\"c_r1_1\"],\"connected_source_net_ids\":[\"n_V3\"]},"
    "{\"type\":\"source_net\",\"source_net_id\":\"n_TX\",\"name\":\"TX\"},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_j1_3\",\"connected_source_port_ids\":[\"c_j1_3\"],\"connected_source_net_ids\":[\"n_TX\"]},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_u2_3\",\"connected_source_port_ids\":[\"c_u2_3\"],\"connected_source_net_ids\":[\"n_TX\"]},"
    "{\"type\":\"source_net\",\"source_net_id\":\"n_SDA\",\"name\":\"SDA\"},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_j1_4\",\"connected_source_port_ids\":[\"c_j1_4\"],\"connected_source_net_ids\":[\"n_SDA\"]},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_u2_4\",\"connected_source_port_ids\":[\"c_u2_4\"],\"connected_source_net_ids\":[\"n_SDA\"]},"
    "{\"type\":\"source_trace\",\"source_trace_id\":\"t_c_r1_2\",\"connected_source_port_ids\":[\"c_r1_2\"],\"connected_source_net_ids\":[\"n_SDA\"]}]";

/* All parts are fitted. */
static const char rail_plan[] =
    "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"fuzz\",\"circuit\":\"c.json\",\"parts\":[{\"id\":\"p\",\"record\":\"p.json\"}],\"components\":[{\"component\":\"c_j1\","
    "\"part\":\"p\",\"fitted\":true},{\"component\":\"c_u1\",\"part\":\"p\",\"fitted\":true},{\"component\":\"c_u2\",\"part\":\"p\",\"fitted\":true},"
    "{\"component\":\"c_r1\",\"part\":\"p\",\"fitted\":true}]}";

/* One requirement for the rail V3. */
static const char rail_requirements[] =
    "{\"schema\":\"copperline.requirements/1\",\"brief\":\"fuzz\",\"requirements\":[{\"id\":\"PWR-1\",\"sources\":[{\"reference\":\"brief#1\",\"excerpt\":\"3.3 V rail.\"}],"
    "\"subject\":\"V3\",\"measurement\":\"steady_state_voltage\",\"limits\":{\"min\":{\"value\":3.1,\"unit\":\"V\"},\"max\":{\"value\":3.5,\"unit\":\"V\"}},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{\"name\":\"load\",\"min\":0,\"max\":200,\"unit\":\"mA\"},"
    "{\"name\":\"load_mode\",\"kind\":\"load_mode\",\"mode\":\"continuous\"}]}],\"verification\":[{\"name\":\"copperline:check-rails\",\"kind\":\"calculation\","
    "\"required_at\":[\"schematic\"]}],\"mandatory\":true}]}";

#endif
