// Logical modules, not vendor parts. Net order is physical pin order.
export const panel = [
  ["J1", "Supply", ["V24", "GND"]],
  ["U1", "24 V to 5 V", ["V24", "GND", "V5"]],
  ["TP1", "5 V", ["V5"]],
  ["TP2", "Return", ["GND"]],
  ["J2", "Limits", ["LIMIT_A", "GND", "LIMIT_B"]],
  ["R1", "10k", ["V5", "LIMIT_A"]],
  ["R2", "10k", ["V5", "LIMIT_B"]],
  ["TP3", "Input A", ["LIMIT_A"]],
  ["TP4", "Input B", ["LIMIT_B"]],
  ["U2", "Controller", ["V5", "GND", "LIMIT_A", "LIMIT_B", "STEP", "DIR"]],
  ["U3", "Stepper driver", ["V24", "GND", "STEP", "DIR", "A1", "A2", "B1", "B2"]],
  ["J3", "Motor", ["A1", "A2", "B1", "B2"]],
];

// Explicit fallback: generate only the source subset the native trial consumes.
// This is NOT the output of a tscircuit run.
export function synthetic() {
  const nets = new Set(panel.flatMap(([, , pins]) => pins));
  const records = Array.from(nets, name => ({
    type: "source_net", source_net_id: `n_${name}`, name, member_source_group_ids: [],
  }));
  for (const [name, , pins] of panel) {
    const id = `c_${name}`;
    records.push({ type: "source_component", ftype: "simple_chip", source_component_id: id, name });
    pins.forEach((net, i) => {
      const port = `p_${name}_${i + 1}`;
      records.push({ type: "source_port", source_port_id: port, source_component_id: id,
        name: `pin${i + 1}`, pin_number: i + 1 });
      records.push({ type: "source_trace", source_trace_id: `t_${port}`,
        connected_source_port_ids: [port], connected_source_net_ids: [`n_${net}`] });
    });
  }
  return records;
}
