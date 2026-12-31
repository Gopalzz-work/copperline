// The decision for each record type of the pinned packages. A test compares
// the table with the packages. A type that is not here is refused.
import { readFileSync } from 'node:fs';

const groups = JSON.parse(readFileSync(
  new URL('./records.json', import.meta.url), 'utf8'));

/** Type to { decision, reason, raise, condition, tried }. */
export const RECORDS = new Map(groups.flatMap(({ types, ...group }) =>
  types.map(type => [type, group])));

/**
 * Each warning type: the reason for a warning of the adapter, or null if it
 * stays only in builder.warnings of the report. A warning type that is not
 * here becomes a warning too.
 */
export const BUILDER_WARNINGS = Object.fromEntries([...RECORDS]
  .filter(([, { decision }]) => decision === 'warning')
  .map(([type, { raise }]) => [type, raise]));

/** 'exported', 'dropped' or 'refused'. */
export function decide(type) {
  const decision = RECORDS.get(type)?.decision;
  if (decision === 'exported') return decision;
  // The report has each warning, also one of an unknown type.
  return decision === 'layout' || type.endsWith('_warning') ? 'dropped'
    : 'refused';
}
