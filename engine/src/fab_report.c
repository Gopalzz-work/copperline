#include "fab_report.h"

static void write_mm(CpJsonWriter *w, const char *key, int32_t value)
{
    cp_json_write_micro(w, key, value);
}

static void write_finding(CpJsonWriter *w, const CpFabFinding *finding)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "check", cp_fab_check_name(finding->check));
    cp_json_write_text(w, "code", cp_fab_code_name(finding->code));
    cp_json_write_text(w, "object", finding->object);
    if (finding->other[0] != '\0') {
        cp_json_write_text(w, "other", finding->other);
    }
    if (finding->has_position) {
        write_mm(w, "x", finding->x);
        write_mm(w, "y", finding->y);
    }
    if (finding->has_values) {
        write_mm(w, "measured", finding->measured);
        write_mm(w, "limit", finding->limit);
    }
    cp_json_write_text(w, "message", cp_fab_code_message(finding->code));
    cp_json_write_text(w, "next", cp_fab_code_next(finding->code));
    cp_json_write_end(w);
}

static void write_failures(CpJsonWriter *w, const CpFabResults *results)
{
    size_t total = 0U;
    size_t listed = 0U;
    cp_json_write_array(w, "failures");
    for (size_t i = 0U; i < results->finding_count; ++i) {
        const CpFabFinding *finding = &results->findings[i];
        if (finding->code < CP_FAB_NOT_RUN) {
            write_finding(w, finding);
            listed++;
        }
    }
    cp_json_write_end(w);
    for (size_t i = 0U; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        total += results->checks[i].failed;
    }
    cp_json_write_uint(w, "failures_total", total);
    cp_json_write_uint(w, "failures_not_listed", total - listed);
}

static void write_open_items(CpJsonWriter *w, const CpFabResults *results, CpFabCheckId check)
{
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < results->finding_count; ++i) {
        const CpFabFinding *finding = &results->findings[i];
        if (finding->check == check && finding->code >= CP_FAB_NOT_RUN) {
            cp_json_write_object(w, NULL);
            cp_json_write_text(w, "object", finding->object);
            cp_json_write_optional(w, "other", finding->other);
            cp_json_write_text(w, "reason", cp_fab_code_name(finding->code));
            cp_json_write_text(w, "next", cp_fab_code_next(finding->code));
            cp_json_write_end(w);
        }
    }
    cp_json_write_end(w);
    cp_json_write_uint(w, "items_total", results->checks[check].skipped);
}

static void write_not_checked(CpJsonWriter *w, const CpFabResults *results)
{
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        CpFabCheckId check = (CpFabCheckId)i;
        CpFabState state = cp_fab_state(results, check);
        bool partly = (bool)(state == CP_FAB_FAIL
                             && results->checks[i].reason != CP_FAB_CODE_NONE);
        if (state != CP_FAB_NOT_CHECKED && !partly) {
            continue;
        }
        CpFabCode reason = cp_fab_reason(results, check);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "check", cp_fab_check_name(check));
        cp_json_write_text(w, "reason", cp_fab_code_name(reason));
        cp_json_write_optional(w, "object", results->checks[i].reason_object);
        cp_json_write_text(w, "message", cp_fab_code_message(reason));
        cp_json_write_text(w, "next", cp_fab_code_next(reason));
        if (results->checks[i].skipped > 0U) {
            write_open_items(w, results, check);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_limit(CpJsonWriter *w, const CpFabProfile *profile, const CpFabLimit *limit)
{
    const CpFabSource *source = &profile->sources[limit->source];
    if (limit->min.given) {
        write_mm(w, "min", limit->min.value);
    }
    if (limit->max.given) {
        write_mm(w, "max", limit->max.value);
    }
    if (limit->recommended.given) {
        write_mm(w, "recommended", limit->recommended.value);
    }
    if (limit->plus.given) {
        write_mm(w, "plus", limit->plus.value);
        write_mm(w, "minus", limit->minus.value);
    }
    if (limit->thinner_than.given) {
        write_mm(w, "thinner_than", limit->thinner_than.value);
    }
    cp_json_write_text(w, "source", source->document);
    cp_json_write_text(w, "read", source->read);
    cp_json_write_text(w, "evidence", limit->evidence);
}

static void write_checks(CpJsonWriter *w, const CpFabWork *work)
{
    cp_json_write_array(w, "checks");
    for (size_t i = 0U; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        CpFabCheckId check = (CpFabCheckId)i;
        const CpFabCheckResult *result = &work->results.checks[i];
        const CpFabLimit *limit = cp_fab_check_limit(&work->profile, check);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "check", cp_fab_check_name(check));
        cp_json_write_text(w, "state", cp_fab_state_name(cp_fab_state(&work->results, check)));
        cp_json_write_uint(w, "examined", result->examined);
        cp_json_write_uint(w, "failed", result->failed);
        if (result->advised > 0U) {
            cp_json_write_uint(w, "below_recommended", result->advised);
        }
        if (result->has_least) {
            write_mm(w, "least", result->least);
        }
        if (limit != NULL) {
            write_limit(w, &work->profile, limit);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_files(CpJsonWriter *w, const CpFabFiles *files)
{
    cp_json_write_array(w, "files");
    for (size_t i = 0U; i < files->count; ++i) {
        const CpFabFile *file = &files->files[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "path", file->name);
        cp_json_write_text(w, "role", cp_fab_role_name(file->role));
        if (file->layer > 0U) {
            cp_json_write_uint(w, "layer", file->layer);
        }
        cp_json_write_uint(w, "bytes", file->bytes);
        cp_json_write_text(w, "sha256", file->sha256);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_profile(CpJsonWriter *w, const CpFabProfile *profile)
{
    cp_json_write_object(w, "profile");
    cp_json_write_text(w, "process", profile->process);
    cp_json_write_text(w, "revision", profile->revision);
    cp_json_write_optional(w, "board", profile->selected < profile->board_count
        ? profile->boards[profile->selected].id : "");
    cp_json_write_end(w);
}

bool cp_fab_report(const CpFabWork *work, CpSink *sink)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.fab-check.v1");
    cp_json_write_bool(&w, "ok", cp_fab_ok(&work->results));
    cp_json_write_bool(&w, "complete", cp_fab_complete(&work->results));
    cp_json_write_text(&w, "unit", "mm");
    write_failures(&w, &work->results);
    write_not_checked(&w, &work->results);
    write_profile(&w, &work->profile);
    cp_json_write_object(&w, "netlist_origin");
    write_mm(&w, "x", work->netlist_origin.x);
    write_mm(&w, "y", -work->netlist_origin.y);
    cp_json_write_end(&w);
    if (work->origin_known) {
        cp_json_write_object(&w, "gerber_origin");
        write_mm(&w, "x", work->origin.x);
        write_mm(&w, "y", work->origin.y);
        cp_json_write_end(&w);
    }
    cp_json_write_uint(&w, "exceptions", work->exceptions);
    write_checks(&w, work);
    write_files(&w, &work->files);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

static void write_missing(CpJsonWriter *w, const CpFabProfile *profile)
{
    cp_json_write_array(w, "missing_limits");
    for (size_t i = (size_t)CP_FAB_BOARD_LENGTH; i < (size_t)CP_FAB_CHECK_COUNT; ++i) {
        if (cp_fab_check_limit(profile, (CpFabCheckId)i) == NULL) {
            cp_json_write_text(w, NULL, cp_fab_check_name((CpFabCheckId)i));
        }
    }
    if (cp_fab_profile_limit(profile, CP_FAB_HOLE_POSITION) == NULL) {
        cp_json_write_text(w, NULL, "hole_position_tolerance");
    }
    cp_json_write_end(w);
}

bool cp_fab_profile_report(CpFabWork *work, CpSink *sink)
{
    CpFabProfile *profile = &work->profile;
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.fab-profile-check.v1");
    cp_json_write_bool(&w, "ok", true);
    cp_json_write_text(&w, "process", profile->process);
    cp_json_write_text(&w, "revision", profile->revision);
    cp_json_write_array(&w, "boards");
    for (size_t i = 0U; i < profile->board_count; ++i) {
        profile->selected = i;
        cp_json_write_object(&w, NULL);
        cp_json_write_text(&w, "id", profile->boards[i].id);
        write_missing(&w, profile);
        cp_json_write_end(&w);
    }
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

bool cp_fab_same_ok(const CpFabSame *same)
{
    return (bool)(same->count == same->pictures && same->compared > 0U);
}

/* The files with a difference, or the pictures that are not compared. */
static void write_different(CpJsonWriter *w, const CpFabSame *same, const char *key, bool pictures)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < same->count; ++i) {
        const CpFabDifference *difference = &same->differences[i];
        if (difference->picture != pictures) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "file", difference->name);
        cp_json_write_text(w, "code", cp_fab_code_name(difference->code));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

bool cp_fab_same_report(const CpFabSame *same, CpSink *sink)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.fab-same.v1");
    cp_json_write_bool(&w, "ok", cp_fab_same_ok(same));
    cp_json_write_uint(&w, "compared", same->compared);
    write_different(&w, same, "differences", false);
    write_different(&w, same, "not_compared", true);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

bool cp_fab_rotations_reviewed(const CpFabWork *work)
{
    bool all = (bool)(work->rotation_count > 0U);
    for (size_t i = 0U; i < work->rotation_count; ++i) {
        all = (bool)(all && work->rotations[i].reviewed);
    }
    return all;
}

bool cp_fab_rotation_report(const CpFabWork *work, CpSink *sink)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.rotation-check.v1");
    cp_json_write_bool(&w, "ok", cp_fab_rotations_reviewed(work));
    cp_json_write_text(&w, "assembler", work->assembler);
    cp_json_write_array(&w, "records");
    for (size_t i = 0U; i < work->rotation_count; ++i) {
        const CpFabRotation *record = &work->rotations[i];
        cp_json_write_object(&w, NULL);
        cp_json_write_text(&w, "footprint", record->footprint);
        cp_json_write_optional(&w, "value", record->value);
        cp_json_write_text(&w, "side", record->top ? "top" : "bottom");
        cp_json_write_bool(&w, "reviewed", record->reviewed);
        cp_json_write_optional(&w, "reviewer", record->reviewer);
        /* A person who agrees with the record puts this digest in its review. */
        cp_json_write_text(&w, "digest", record->digest);
        cp_json_write_end(&w);
    }
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

static bool has_review(const CpFabWork *work, size_t index)
{
    const CpFabRotation *record = cp_fab_rotation_find(work, &work->placed[index]);
    return (bool)(record != NULL && record->reviewed);
}

bool cp_fab_placement_reviewed(const CpFabWork *work)
{
    bool all = (bool)(work->placed_count > 0U);
    for (size_t i = 0U; i < work->placed_count; ++i) {
        all = (bool)(all && has_review(work, i));
    }
    return all;
}

static void write_placed(CpJsonWriter *w, const CpFabWork *work, const char *key, bool reviewed)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < work->placed_count; ++i) {
        const CpFabPlaced *placed = &work->placed[i];
        if (has_review(work, i) != reviewed) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "reference", &work->store.names[placed->reference]);
        cp_json_write_text(w, "footprint", &work->store.names[placed->footprint]);
        if (reviewed) {
            cp_json_write_micro(w, "correction", cp_fab_correction(work, placed));
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

bool cp_fab_placement_report(const CpFabWork *work, const char *output, CpSink *sink)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.placement-export.v1");
    cp_json_write_bool(&w, "ok", true);
    cp_json_write_bool(&w, "complete", cp_fab_placement_reviewed(work));
    cp_json_write_text(&w, "output", output);
    write_placed(&w, work, "not_checked", false);
    write_placed(&w, work, "reviewed", true);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

bool cp_fab_error_report(const char *schema, const CpError *error, CpSink *sink)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", schema);
    cp_json_write_bool(&w, "ok", false);
    cp_json_write_object(&w, "error");
    cp_json_write_text(&w, "category", error->category);
    cp_json_write_text(&w, "reason", error->reason);
    cp_json_write_text(&w, "message", error->message);
    cp_json_write_text(&w, "recovery", error->recovery);
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
