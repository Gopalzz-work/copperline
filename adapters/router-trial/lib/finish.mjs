// Did a router finish? Only then is its session used. These are the conditions of
// cp_freerouting_route in the engine: the exact version, a good exit, a written result
// and the time limit. All that is missing or unknown is "no".
export const versions = { freerouting: "2.6.0", tscircuit: "0.0.1190" };

export const inTime = (ms, seconds) => Number.isFinite(ms) && ms <= seconds * 1000;

// result is the result file of Freerouting, or null. TIMED_OUT is its own limit, which
// is three quarters of the time: it has then saved what it has.
export function freeroutingState(result, { exit, ms, seconds }) {
  const state = result?.final_state ?? "failed";
  return { version: result?.app_version ?? null, state,
    finished: exit === 0 && inTime(ms, seconds) && result?.app_version === versions.freerouting
      && result.output_written === true && ["COMPLETED", "TIMED_OUT"].includes(state) };
}

// report is the line of route.mjs, or null.
export function tscircuitState(report, { exit, ms, seconds }) {
  return { ...(report ?? { state: "failed" }),
    finished: exit === 0 && inTime(ms, seconds) && report?.version === versions.tscircuit
      && report.state === "solved" };
}
