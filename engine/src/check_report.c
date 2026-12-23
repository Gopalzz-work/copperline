#include "check.h"
#include "json_write.h"
#include "text.h"

enum { MAX_LISTED_FINDINGS = 256 };

static const CpCheckLimit limits[] = {
    {"review", "The digest finds a change of the expectation. It does not prove who reviewed it."},
    {"circuit_function", "Equal connections and a clean rules check do not prove that the circuit works."},
    {"other_statements", "Simulation models and design variants are not compared. An expectation does not have the statements exclude_from_sim and in_pos_files. An upgrade compares them."},
    {"units", "An expectation has the fields of a part as KiCad reads them. If the units of a part have different values for one field, KiCad uses one of them. An upgrade compares each unit."},
    {"power_flags", "A power flag says that a net has a supply. The check does not know if this is true."},
    {"user_libraries", "Library tables of the user are not read. A finding of KiCad names each library that is not in the project or in the installation."}};

size_t cp_check_limit_count(void)
{
    return sizeof limits / sizeof limits[0];
}

const CpCheckLimit *cp_check_limit_at(size_t index)
{
    return index < cp_check_limit_count() ? &limits[index] : NULL;
}

static const char *verdict_name(const CpCheck *c)
{
    static const char *const design[] = {"incomplete", "pass", "fail",
                                         "review_required", "inspection_only"};
    static const char *const upgrade[] = {"incomplete", "no_design_change",
        "design_changed", "review_required", "inspection_only"};
    return c->mode == CP_CHECK_UPGRADE ? upgrade[c->verdict]
                                       : design[c->verdict];
}

static void write_error(CpJsonWriter *w, const CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_uint(w, "code", (unsigned long long)error->status);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

static void write_tool(CpJsonWriter *w, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *version, const char *commit,
                       const char *symbols, const char *footprints)
{
    if (version[0] == '\0') {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_object(w, key);
    cp_json_write_text(w, "version", version);
    cp_json_write_text(w, "commit", commit);
    cp_json_write_text(w, "symbols", symbols);
    cp_json_write_text(w, "footprints", footprints);
    cp_json_write_end(w);
}

/* The hashes are those of the files before KiCad opened the copy. */
static void write_side(CpJsonWriter *w, const char *key,
                       const CpCheckSide *side)
{
    cp_json_write_object(w, key);
    cp_json_write_text(w, "project", side->project);
    cp_json_write_optional(w, "digest", side->digest);
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; i < side->files.count; ++i) {
        char hash[32];
        if (cp_side_is_local_state(side->files.names[i])
            || !cp_hash_format(hash, side->files.hashes[i])) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "file", side->files.names[i]);
        cp_json_write_text(w, "hash", hash);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_expectation(CpJsonWriter *w, const CpCheck *c)
{
    const CpExpectation *e = &c->expectation;
    if (!c->has_expectation) {
        cp_json_write_null(w, "expectation");
        return;
    }
    cp_json_write_object(w, "expectation");
    cp_json_write_text(w, "digest", e->digest);
    cp_json_write_text(w, "origin", e->kind);
    cp_json_write_text(w, "project", e->project);
    cp_json_write_text(w, "review", "not_verified");
    write_tool(w, "toolchain", e->version, e->commit, e->symbols,
               e->footprints);
    cp_json_write_end(w);
}

static void write_part(CpJsonWriter *w, const CpCheck *c, CpComparePart part)
{
    const CpComparison *from = &c->comparison;
    size_t compared = 0U;
    size_t differences = 0U;
    if (c->mode == CP_CHECK_DESIGN
        && (part == CP_PART_IDENTIFIERS || part == CP_PART_PLACEMENT
            || part == CP_PART_RESAVE)) {
        from = &c->resave;
    }
    compared = from->compared[part];
    differences = from->part_differences[part];
    if (part == CP_PART_RESAVE) {
        /* The saved target of an upgrade is the side that was compared. */
        compared = from->compared[CP_PART_CONNECTIVITY];
        differences = c->resave.count + (c->mode == CP_CHECK_DESIGN ? 0U
            : from->part_differences[CP_PART_CONNECTIVITY]);
    }
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "id", cp_compare_part_name(part));
    cp_json_write_text(w, "result", cp_check_result_name(c->parts[part]));
    cp_json_write_uint(w, "compared", compared);
    cp_json_write_uint(w, "differences", differences);
    cp_json_write_end(w);
}

static void write_parts(CpJsonWriter *w, const CpCheck *c)
{
    cp_json_write_array(w, "checks");
    for (size_t i = 0U; i < (size_t)CP_PART_COUNT; ++i) {
        if (c->mode == CP_CHECK_UPGRADE || i != (size_t)CP_PART_FILES) {
            write_part(w, c, (CpComparePart)i);
        }
    }
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "id", "board_parity");
    cp_json_write_text(w, "result", cp_check_has_board(c)
        ? "not_checked" : "not_applicable");
    cp_json_write_uint(w, "compared", 0ULL);
    cp_json_write_uint(w, "differences", 0ULL);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static const char *level_name(CpDiffLevel level)
{
    if (level == CP_LEVEL_BLOCKING) {
        return "blocking";
    }
    return level == CP_LEVEL_REVIEW ? "review" : "note";
}

/* One pin for each line of the text. */
static void write_pins(CpJsonWriter *w, const CpDifference *item)
{
    char name[CP_COMPARE_TEXT_CAP];
    size_t used = 0U;
    cp_json_write_array(w, "pins");
    for (size_t i = 0U; i < sizeof item->pins; ++i) {
        const char next = item->pins[i];
        if (next != '\n' && next != '\0') {
            name[used] = next;
            used++;
            continue;
        }
        name[used] = '\0';
        used = 0U;
        cp_json_write_text(w, NULL, name);
        if (next == '\0') {
            break;
        }
    }
    cp_json_write_end(w);
    cp_json_write_uint(w, "pin_count", item->pin_count);
}

static void write_difference(CpJsonWriter *w, const CpDifference *item)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "kind", cp_diff_name(item->kind));
    cp_json_write_text(w, "check",
                       cp_compare_part_name(cp_diff_part(item->kind)));
    cp_json_write_text(w, "level", level_name(item->level));
    cp_json_write_text(w, "subject", item->subject);
    cp_json_write_optional(w, "path", item->path);
    cp_json_write_text(w, "before", item->expected);
    cp_json_write_text(w, "after", item->actual);
    if (item->pin_count > 0U) {
        write_pins(w, item);
    }
    cp_json_write_end(w);
}

static void write_level(CpJsonWriter *w, const CpComparison *c,
                        CpDiffLevel level)
{
    for (size_t i = 0U; i < c->stored; ++i) {
        if (c->items[i].level == level) {
            write_difference(w, &c->items[i]);
        }
    }
}

/* The blocking differences first, then those to review and then the notes. */
static void write_differences(CpJsonWriter *w, const char *key,
                              const CpComparison *c)
{
    cp_json_write_object(w, key);
    cp_json_write_uint(w, "count", c->count);
    cp_json_write_uint(w, "blocking", c->blocking);
    cp_json_write_uint(w, "review", c->review);
    cp_json_write_uint(w, "omitted", c->count - c->stored);
    cp_json_write_array(w, "items");
    write_level(w, c, CP_LEVEL_BLOCKING);
    write_level(w, c, CP_LEVEL_REVIEW);
    write_level(w, c, CP_LEVEL_NOTE);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_finding(CpJsonWriter *w, const CpSnapshot *s,
                          const CpSnapFinding *finding, CpFindingClass class_of)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "class", cp_finding_class_name(class_of));
    cp_json_write_text(w, "rule", cp_snap_text(s, finding->rule));
    cp_json_write_text(w, "severity", cp_snap_text(s, finding->severity));
    cp_json_write_text(w, "sheet", cp_snap_text(s, finding->sheet));
    cp_json_write_text(w, "text", cp_snap_text(s, finding->text));
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < finding->items.count && i < 8U; ++i) {
        cp_json_write_text(w, NULL,
            cp_snap_text(s, s->items[finding->items.start + i].text));
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_findings(CpJsonWriter *w, const CpCheck *c)
{
    const CpSnapshot *s =
        &c->sides[c->mode == CP_CHECK_UPGRADE ? 1 : 0].snapshot;
    const size_t *classes = c->comparison.classes;
    if (!c->done[CP_PART_FINDINGS]) {
        cp_json_write_null(w, "findings");
        return;
    }
    const size_t listed = s->finding_count < (size_t)MAX_LISTED_FINDINGS
        ? s->finding_count : (size_t)MAX_LISTED_FINDINGS;
    cp_json_write_object(w, "findings");
    cp_json_write_uint(w, "new", classes[CP_FINDING_NEW]);
    cp_json_write_uint(w, "fixed", classes[CP_FINDING_FIXED]);
    cp_json_write_uint(w, "unchanged", classes[CP_FINDING_UNCHANGED]
                                           + classes[CP_FINDING_MOVED]);
    cp_json_write_uint(w, "excluded", classes[CP_FINDING_EXCLUDED]);
    cp_json_write_uint(w, "omitted", s->finding_count - listed);
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < listed; ++i) {
        write_finding(w, s, &s->findings[i], c->compare_work.right_class[i]);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* The short answer for the confirmation of an upgrade. */
static void write_adoption(CpJsonWriter *w, const CpCheck *c)
{
    static const char *const states[] = {"blocked", "ready_for_confirmation",
        "blocked", "needs_review", "blocked"};
    static const char *const bases[] = {"none", "recorded_toolchain", "stored_evidence"};
    cp_json_write_object(w, "adoption");
    cp_json_write_text(w, "state", states[c->verdict]);
    cp_json_write_text(w, "source_basis", bases[c->basis]);
    cp_json_write_optional(w, "evidence_problem", c->has_expectation
        || c->basis == CP_SOURCE_NONE ? c->evidence_problem : "");
    const char *step = cp_check_next_step(c);
    cp_json_write_optional(w, "next_step", step == NULL ? "" : step);
    cp_json_write_bool(w, "format_conversion", c->sides[0].older);
    cp_json_write_end(w);
}

static void write_limit(CpJsonWriter *w, const CpCheckLimit *limit)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "code", limit->code);
    cp_json_write_text(w, "message", limit->message);
    cp_json_write_end(w);
}

static void write_limits(CpJsonWriter *w, const CpCheck *c)
{
    static const CpCheckLimit board = {"board_parity",
        "The project has a board. It was not compared with the schematic."};
    cp_json_write_array(w, "not_checked");
    if (cp_check_has_board(c)) {
        write_limit(w, &board);
    }
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        write_limit(w, &limits[i]);
    }
    cp_json_write_end(w);
}

static void write_body(CpJsonWriter *w, const CpCheck *c)
{
    const CpCandidate *tool = &c->kicad.tool;
    const bool upgrade = (bool)(c->mode == CP_CHECK_UPGRADE);
    if (upgrade) {
        write_adoption(w, c);
    }
    write_tool(w, "toolchain", tool->version, tool->commit,
               tool->symbols.fingerprint, tool->footprints.fingerprint);
    write_expectation(w, c);
    write_side(w, upgrade ? "source" : "project", &c->sides[0]);
    if (upgrade) {
        write_side(w, "target", &c->sides[1]);
    }
    write_parts(w, c);
    write_differences(w, "differences", &c->comparison);
    write_differences(w, "resave_differences", &c->resave);
    write_findings(w, c);
    write_limits(w, c);
}

bool cp_check_report_write(const CpCheck *c, CpSink *sink)
{
    CpJsonWriter w;
    if (c == NULL || sink == NULL) {
        return false;
    }
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", c->mode == CP_CHECK_UPGRADE
        ? "copperline.upgrade-check.v1" : "copperline.schematic-check.v1");
    cp_json_write_text(&w, "operation", c->mode == CP_CHECK_UPGRADE
        ? "check_upgrade" : "check_schematic");
    cp_json_write_bool(&w, "ok", (bool)(c->verdict == CP_VERDICT_PASS
                                        && c->error.status == CP_STATUS_OK));
    cp_json_write_bool(&w, "complete", c->complete);
    cp_json_write_text(&w, "verdict", verdict_name(c));
    cp_json_write_text(&w, "summary", c->summary);
    cp_json_write_text(&w, "authority", "draft");
    /* A refused command has only the reason. */
    if (c->kicad.tool.version[0] != '\0') {
        write_body(&w, c);
    }
    write_error(&w, &c->error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
