// The decision for one result, the same for both routers. A board is complete only
// if Copperline accepts the session, no connection is missing, no copper leaves the
// board, KiCad finds all nets for the router connected, KiCad finds no new error, and
// KiCad cut none of its lists: a list that was cut can hide an error.
const sum = (counts) => Object.values(counts).reduce((total, count) => total + count, 0);

export function judge(run, drc, routedNets) {
  const failed = {};
  const open = (drc?.open ?? []).filter((net) => routedNets.has(net) || net === "?");
  if (!run.check.ok && run.check.reason !== "router_no_result") failed[run.check.reason] = 1;
  if (run.locked_changed > 0) failed.locked_changed = run.locked_changed;
  if (run.check.outside > 0) failed.copper_outside = run.check.outside;
  for (const [type, count] of Object.entries(drc?.counts ?? {})) failed[`kicad_${type}`] = count;
  return { ...run, kicad: drc, open_nets: open, failed, failed_count: sum(failed),
    complete: Boolean(drc !== null && run.check.ok && run.check.unrouted === 0
      && drc.cut.length === 0 && open.length === 0 && sum(failed) === 0) };
}

export function summary({ board, job, runs }) {
  const lines = runs.map((run) => `  ${run.router.padEnd(17)} ${run.complete ? "COMPLETE" : "not     "}`
    + ` ${String(run.ms).padStart(7)} ms  ${run.state}`
    + `  missing ${run.check.ok ? run.check.unrouted : "?"}/${job.connections}`
    + `  kicad-open ${run.kicad ? run.open_nets.length : "?"}  failed ${JSON.stringify(run.failed)}`
    + `${run.kicad?.cut.length > 0 ? ` list cut: ${run.kicad.cut}` : ""}`
    + ` ${run.error ?? ""}`);
  return [`${board}  pads ${job.pads}, layers ${job.layers}`, ...lines].join("\n");
}
