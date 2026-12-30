// The decision for one result, the same for both routers. A board is complete only if
// each condition below is true. A value that is missing or unknown is not true, so a
// check that did not run, or that has a new form, never gives a complete board.
//
// "complete" of the session check is the answer of cp_ses_complete in the engine: no
// connection is missing, no copper leaves the board, and no new hole or ring of copper
// is too near. KiCad must then find all nets for the router connected and no new error,
// and it must not have cut one of its lists: a list that was cut can hide an error.
const sum = (counts) => Object.values(counts).reduce((total, count) => total + count, 0);

// The reasons of a run without a session that can be checked.
export const noResult = ["router_no_result", "router_unfinished"];

export function judge(run, drc, routedNets) {
  const check = run.check ?? {};
  const failed = {};
  const open = (drc?.open ?? []).filter((net) => routedNets.has(net) || net === "?");
  if (check.ok !== true && !noResult.includes(check.reason)) failed[check.reason ?? "unknown"] = 1;
  if (check.outside > 0) failed.copper_outside = check.outside;
  for (const [type, count] of Object.entries(drc?.counts ?? {})) failed[`kicad_${type}`] = count;
  const conditions = {
    router_finished: run.finished === true,
    session_accepted: check.ok === true,
    session_complete: check.complete === true,
    no_missing_connection: check.unrouted === 0,
    no_copper_outside: check.outside === 0,
    no_near_hole: check.near_vias === 0,
    no_near_ring: check.near_rings === 0,
    // Only KiCad checks the custom rules of a project. An unknown value is a fault of the tool.
    custom_rules_known: ["none", "not_used"].includes(check.custom_rules),
    nets_to_examine: routedNets.size > 0,
    kicad_checked: drc?.checked === true,
    kicad_rules_on: drc?.unchecked?.length === 0,
    kicad_lists_whole: drc?.cut?.length === 0,
    kicad_nets_connected: Array.isArray(drc?.open) && open.length === 0,
    no_failed_obligation: sum(failed) === 0,
  };
  const not = Object.keys(conditions).filter((name) => conditions[name] !== true);
  return { ...run, kicad: drc, open_nets: open, failed, failed_count: sum(failed),
    not_complete: not, complete: not.length === 0 };
}

// The numbers for the comparison. A board without a job is not for one of the routers,
// and a board with an error of this program has no result: both are counted.
export function totals(results) {
  const compared = results.filter((item) => Array.isArray(item.runs));
  const of = (kind) => {
    const runs = compared.flatMap((item) => item.runs.filter((run) => kind(run.router)));
    return { runs: runs.length, results: runs.filter((run) => run.kicad?.checked === true).length,
      complete: compared.filter((item) =>
        item.runs.some((run) => kind(run.router) && run.complete === true)).length,
      failed: runs.reduce((total, run) => total + run.failed_count, 0) };
  };
  return { boards: results.length, compared: compared.length,
    no_job: results.filter((item) => item.job && item.job.ok !== true).length,
    errors: results.filter((item) => item.error !== undefined).length,
    freerouting: of((name) => name === "freerouting"),
    tscircuit_normal: of((name) => name === "tscircuit-normal"),
    tscircuit_wide: of((name) => name === "tscircuit-wide"),
    tscircuit: of((name) => name.startsWith("tscircuit-")) };
}

export function summary({ board, job, runs }) {
  const lines = runs.map((run) => `  ${run.router.padEnd(17)} ${run.complete ? "COMPLETE" : "not     "}`
    + ` ${String(run.ms).padStart(7)} ms  ${run.source === "saved" ? "saved " : ""}${run.state}`
    + `  missing ${run.check.ok ? run.check.unrouted : "?"}/${job.connections}`
    + `  custom rules ${run.check.custom_rules ?? "?"}`
    + `  kicad-open ${run.kicad ? run.open_nets.length : "?"}  failed ${JSON.stringify(run.failed)}`
    + `${run.kicad?.cut.length > 0 ? ` list cut: ${run.kicad.cut}` : ""}`
    + `${run.complete ? "" : `  because: ${run.not_complete}`} ${run.error ?? ""}`);
  return [`${board}  pads ${job.pads}, layers ${job.layers}, custom rules ${job.custom_rules}`, ...lines].join("\n");
}
