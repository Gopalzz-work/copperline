#include "layout_obligation_file.h"
#include "layout_obligation_json.h"
#include "text.h"

enum {
    MESSAGE_CAP = 1024
};

static const char *const kicad_verdicts[] = {
    "not_run", "clean", "violated", "incomplete"
};

/* Add a value in millionths as a decimal number, for example 0.25. */
static void add_micro(CpText *text, int64_t value)
{
    uint64_t size = value < 0 ? (uint64_t)0U - (uint64_t)value
                              : (uint64_t)value;
    uint64_t part = size % (uint64_t)CP_OBL_SCALE;
    if (value < 0) {
        cp_text_char(text, '-');
    }
    cp_text_uint(text, (unsigned long long)(size / (uint64_t)CP_OBL_SCALE));
    if (part > 0U) {
        cp_text_char(text, '.');
    }
    for (uint64_t unit = (uint64_t)CP_OBL_SCALE / 10U; part > 0U; unit /= 10U) {
        cp_text_char(text, (char)('0' + (int)(part / unit)));
        part %= unit;
    }
}

static void add_mm(CpText *text, int64_t value)
{
    add_micro(text, value);
    cp_text_add(text, " mm");
}

/* ---- Limit and sources ------------------------------------------------- */

static void write_sources(CpJsonWriter *w, const CpOblRule *rule,
                          const CpOblChoice *choice)
{
    cp_json_write_array(w, "sources");
    for (size_t i = 0U; i < choice->view_count; ++i) {
        const CpOblView *view = &choice->views[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "source", cp_obl_source_name(view->source));
        if (view->has_limit) {
            cp_obl_limit_write(w, rule, &view->limit);
        }
        cp_json_write_text(w, "evidence", view->evidence);
        if (view->statement[0] != '\0') {
            cp_json_write_text(w, "statement", view->statement);
        }
        cp_json_write_bool(w, "used", view->used);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_bool(w, "sources_disagree", choice->disagree);
    if (choice->reason[0] != '\0') {
        cp_json_write_text(w, "choice_reason", choice->reason);
    }
}

static void write_choice(CpJsonWriter *w, const CpOblRule *rule,
                         const CpOblChoice *choice)
{
    if (choice->state == CP_OBL_LIMIT_FOUND) {
        cp_json_write_object(w, "limit");
        cp_obl_limit_write(w, rule, &choice->limit);
        if (choice->limit.has_min) {
            cp_json_write_text(w, "min_source",
                               cp_obl_source_name(choice->min_source));
        }
        if (choice->limit.has_max) {
            cp_json_write_text(w, "max_source",
                               cp_obl_source_name(choice->max_source));
        }
        cp_json_write_end(w);
    } else {
        cp_json_write_null(w, "limit");
    }
    write_sources(w, rule, choice);
}

/* ---- Fit --------------------------------------------------------------- */

static void suggest(const CpOblRule *rule, const CpOblFit *fit, CpText *text)
{
    if (fit->plane_height_max > 0) {
        cp_text_add(text, "Put the reference plane at most ");
        add_mm(text, fit->plane_height_max);
        cp_text_add(text, " from the trace");
        cp_text_add(text, fit->more_layers
            ? ", for example with four copper layers. " : ". ");
    }
    if (fit->profile_height > 0) {
        cp_text_add(text, "With the plane distance of the profile, ");
        add_mm(text, fit->profile_height);
        cp_text_add(text, ", the rule needs ");
        add_mm(text, fit->profile_needed);
        cp_text_add(text, rule->fit_by == CP_OBL_FIT_BY_EDGE
            ? " from each edge. " : ". ");
    }
    if (fit->side_min > 0) {
        cp_text_add(text, "A board of at least ");
        add_mm(text, fit->side_min);
        cp_text_add(text, " in both directions does not exclude the rule. ");
    }
    cp_text_add(text, "If the limit is wrong for this board, give one from a data sheet or a calculation.");
}

static void write_fit(CpJsonWriter *w, const CpOblRule *rule,
                      const CpOblFit *fit)
{
    char message[MESSAGE_CAP];
    CpText text;
    if (fit->state == CP_OBL_FIT_UNKNOWN) {
        return;
    }
    bool possible = (bool)(fit->state == CP_OBL_FIT_POSSIBLE);
    cp_json_write_object(w, "fit");
    cp_json_write_bool(w, "possible", possible);
    cp_obl_value_write(w, "needed", CP_OBL_LENGTH, fit->needed);
    cp_obl_value_write(w, "available", CP_OBL_LENGTH, fit->available);
    if (!possible) {
        cp_text_init(&text, message, sizeof message);
        suggest(rule, fit, &text);
        cp_json_write_text(w, "suggestion", message);
    }
    cp_json_write_end(w);
}

/* ---- Question ---------------------------------------------------------- */

static void ask_limit(const CpOblRule *rule, CpText *text)
{
    static const char *const bounds[] = {"a maximum", "a minimum", "a range"};
    const char *bound = bounds[2];
    if (rule->bound == CP_OBL_BOUND_MAX) {
        bound = bounds[0];
    } else if (rule->bound == CP_OBL_BOUND_MIN) {
        bound = bounds[1];
    }
    cp_text_add(text, "No source gives a limit. Give ");
    cp_text_add(text, bound);
    cp_text_add(text, " in ");
    cp_text_add(text, cp_obl_unit(rule->quantity));
    cp_text_add(text, " for this value, with the document and the page: ");
    cp_text_add(text, rule->measures);
    cp_text_add(text, ".");
}

static void ask_input(const CpOblSet *set, const CpObligation *item,
                      const CpOblRule *rule, CpText *text)
{
    static const char *const names[CP_OBL_INPUT_COUNT] = {
        "the current in A", "the power in W", "the ambient temperature in degC",
        "the x position in mm", "the y position in mm"
    };
    const char *before = "The check needs ";
    for (unsigned kind = 0U; kind < (unsigned)CP_OBL_INPUT_COUNT; ++kind) {
        if ((rule->inputs & (1U << kind)) != 0U
            && cp_obl_input(set, item, (CpOblInputKind)kind) == NULL) {
            cp_text_add(text, before);
            cp_text_add(text, names[kind]);
            before = " and ";
        }
    }
    cp_text_add(text, ". Give the value with its operating case and its source.");
}

static void write_question(CpJsonWriter *w, const CpOblSet *set,
                           const CpObligation *item, const CpOblRule *rule,
                           const CpOblResult *result)
{
    char message[MESSAGE_CAP];
    CpText text;
    CpOblReason reason = result->reason;
    cp_text_init(&text, message, sizeof message);
    if (rule->id == CP_OBL_GENERAL_PERSON_CHECK) {
        if (result->state != CP_OBL_NOT_CHECKED) {
            return;
        }
        cp_text_add(&text, "No checker can check this statement. An engineer must check it and then waive the missing check for this board.");
    } else if (reason == CP_OBL_REASON_NO_LIMIT) {
        ask_limit(rule, &text);
    } else if (reason == CP_OBL_REASON_NO_INPUT) {
        ask_input(set, item, rule, &text);
    } else if (reason == CP_OBL_REASON_LIMIT_CONFLICT) {
        cp_text_add(&text, "The minimum of one source is above the maximum of another one. Which one is correct? Take back the other one.");
    } else if (reason == CP_OBL_REASON_LIMIT_OUTDATED) {
        cp_text_add(&text, "The limit was calculated for another stackup. Calculate it again for this board.");
    } else if (reason == CP_OBL_REASON_NO_PLANE_HEIGHT) {
        cp_text_add(&text, "The limit depends on the distance to the reference plane, which is not known. Give the stackup of the board.");
    } else {
        return;
    }
    cp_json_write_text(w, "question", message);
}

/* ---- Measurement ------------------------------------------------------- */

static void write_places(CpJsonWriter *w, const CpOblMeasurement *m)
{
    if (m->places == NULL || m->place_count == 0U) {
        return;
    }
    cp_json_write_array(w, "places");
    for (size_t i = 0U; i < m->place_count; ++i) {
        const CpOblPlace *place = &m->places[i];
        cp_json_write_object(w, NULL);
        if (place->has_point) {
            cp_obl_value_write(w, "x", CP_OBL_LENGTH, (int64_t)place->x);
            cp_obl_value_write(w, "y", CP_OBL_LENGTH, (int64_t)place->y);
        }
        if (place->layer != NULL) {
            cp_json_write_text(w, "layer", place->layer);
        }
        if (place->uuid != NULL) {
            cp_json_write_text(w, "uuid", place->uuid);
        }
        if (place->other != NULL) {
            cp_json_write_text(w, "other", place->other);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_bool(w, "places_cut", m->places_cut);
}

/* One value, or a range. */
static void write_range(CpJsonWriter *w, const char *name, const CpOblRule *rule,
                        const CpOblEstimate *value)
{
    if (value->low == value->high) {
        cp_obl_value_write(w, name, rule->quantity, value->low);
    } else {
        const CpOblLimit range = {
            .scale = CP_OBL_ABSOLUTE, .has_min = true, .has_max = true,
            .min = value->low, .max = value->high
        };
        cp_json_write_object(w, name);
        cp_obl_limit_write(w, rule, &range);
        cp_json_write_end(w);
    }
}

static void write_value(CpJsonWriter *w, const CpOblRule *rule,
                        const CpOblResult *result)
{
    const CpOblEstimate value = {true, result->measured.low, result->measured.high};
    if (result->has_value) {
        write_range(w, "measured", rule, &value);
    } else {
        cp_json_write_null(w, "measured");
    }
}

static void write_measurement(CpJsonWriter *w, const CpOblRule *rule,
                              const CpOblResult *result, uint64_t basis)
{
    const CpOblMeasurement *m = &result->measured;
    size_t verdict = (size_t)result->kicad;
    /* The note and the edit of an old check do not apply to this board. */
    bool old = (bool)(m->ran && (m->board_hash != result->board_hash
                                 || m->basis != basis));
    write_value(w, rule, result);
    if (m->ran && !old && !m->needs_fill) {
        cp_json_write_uint(w, "examined", (unsigned long long)m->examined);
        cp_json_write_uint(w, "skipped", (unsigned long long)m->skipped);
    }
    if (result->has_value && m->error > 0) {
        cp_obl_value_write(w, "error", rule->quantity, m->error);
    }
    if (rule->kicad || result->kicad != CP_OBL_KICAD_NOT_RUN) {
        cp_json_write_text(w, "kicad",
            verdict < sizeof kicad_verdicts / sizeof kicad_verdicts[0]
                ? kicad_verdicts[verdict] : "");
    }
    if (old) {
        return;
    }
    if (m->old_fills.found && !result->has_value) {
        write_range(w, "estimate", rule, &m->old_fills);
    }
    if (m->none_found) {
        cp_json_write_bool(w, "none_found", true);
    }
    write_places(w, m);
    if (m->note != NULL && m->note[0] != '\0') {
        cp_json_write_text(w, "note", m->note);
    }
    if (m->fix != NULL && m->fix[0] != '\0') {
        size_t len = 0U;
        while (m->fix[len] != '\0') {
            len++;
        }
        cp_json_write_checked(w, "fix", m->fix, len);
    }
    if (m->has_predicted) {
        cp_obl_value_write(w, "predicted", rule->quantity, m->predicted);
    }
}

/* ---- Finding ----------------------------------------------------------- */

/* The reasons why an engineer must look at the obligation again. */
static void write_marks(CpJsonWriter *w, const CpOblSet *set,
                        const CpObligation *item)
{
    if (item->unconfirmed) {
        cp_json_write_bool(w, "unconfirmed", true);
    }
    if (!cp_obl_objects_known(set, item)) {
        cp_json_write_bool(w, "object_unknown", true);
    }
    if (!item->withdrawn) {
        return;
    }
    const CpOblRule *rule = cp_obl_rule(item->rule);
    cp_json_write_bool(w, "withdrawn", true);
    cp_json_write_array(w, "withdrawn_limits");
    for (size_t i = 0U; i < item->limit_count; ++i) {
        const CpOblStated *stated = &set->limits[item->limits[i]];
        if (stated->withdrawn) {
            cp_json_write_object(w, NULL);
            cp_json_write_text(w, "source", cp_obl_source_name(stated->source));
            cp_obl_limit_write(w, rule, &stated->limit);
            cp_json_write_text(w, "evidence", stated->evidence);
            cp_json_write_end(w);
        }
    }
    cp_json_write_end(w);
}

static void write_waiver(CpJsonWriter *w, const CpOblDecision *waiver)
{
    if (waiver == NULL) {
        return;
    }
    cp_json_write_object(w, "waiver");
    cp_json_write_text(w, "by", waiver->by);
    cp_json_write_text(w, "reason", waiver->reason);
    cp_json_write_text(w, "risk", waiver->risk);
    if (waiver->expires[0] != '\0') {
        cp_json_write_text(w, "expires", waiver->expires);
    }
    cp_json_write_end(w);
}

void cp_obl_result_write(CpJsonWriter *w, const char *key, const CpOblSet *set,
                         const CpOblResult *result)
{
    char id[CP_OBL_ID_CAP];
    size_t index = cp_obl_find(set, result->number);
    if (index >= set->count) {
        cp_json_write_null(w, key);
        return;
    }
    const CpObligation *item = &set->items[index];
    const CpOblRule *rule = cp_obl_rule(item->rule);
    (void)cp_obl_id(item->number, id, sizeof id);
    cp_json_write_object(w, key);
    cp_json_write_text(w, "obligation", id);
    cp_json_write_text(w, "rule", rule->name);
    cp_json_write_text(w, "state", cp_obl_state_name(result->state));
    if (result->state == CP_OBL_WAIVED) {
        cp_json_write_text(w, "without_waiver",
                           cp_obl_state_name(result->original));
    }
    if (result->reason != CP_OBL_REASON_NONE) {
        cp_json_write_text(w, "reason", cp_obl_reason_name(result->reason));
    }
    cp_json_write_bool(w, "mandatory", item->mandatory);
    cp_json_write_bool(w, "advisory", result->advisory);
    write_marks(w, set, item);
    if (result->state == CP_OBL_WAIVED) {
        write_waiver(w, cp_obl_decision(set, item, CP_OBL_DECISION_WAIVE));
    }
    cp_json_write_text(w, "statement", item->statement);
    cp_json_write_text(w, "match", item->match);
    write_measurement(w, rule, result, cp_obl_basis(set, item));
    write_choice(w, rule, &result->choice);
    write_fit(w, rule, &result->fit);
    write_question(w, set, item, rule, result);
    cp_obl_objects_write(w, set, item, false);
    cp_obl_inputs_write(w, set, item, true);
    if (item->dispute[0] != '\0') {
        cp_json_write_object(w, "dispute");
        cp_json_write_text(w, "by", item->dispute_by);
        cp_json_write_text(w, "reason", item->dispute);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* ---- Release ----------------------------------------------------------- */

static void write_count(CpJsonWriter *w, const char *key, size_t count)
{
    cp_json_write_uint(w, key, (unsigned long long)count);
}

static void write_blocks(CpJsonWriter *w, const CpOblRelease *release)
{
    char id[CP_OBL_ID_CAP];
    cp_json_write_array(w, "blocked_by");
    for (size_t i = 0U; i < (size_t)CP_OBL_BLOCK_COUNT; ++i) {
        if (release->blocks[i] == 0U) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "reason", cp_obl_block_name((CpOblBlock)i));
        write_count(w, "count", release->blocks[i]);
        if (release->first[i] > 0U
            && cp_obl_id(release->first[i], id, sizeof id)) {
            cp_json_write_text(w, "first", id);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

void cp_obl_release_write(CpJsonWriter *w, const char *key,
                          const CpOblRelease *release)
{
    cp_json_write_object(w, key);
    cp_json_write_bool(w, "advisory", release->advisory);
    cp_json_write_bool(w, "approvable", release->approvable);
    write_count(w, "passed", release->passed);
    write_count(w, "failed", release->failed);
    write_count(w, "not_checked", release->not_checked);
    write_count(w, "not_applicable", release->not_applicable);
    write_count(w, "waived", release->waived);
    write_count(w, "removed", release->removed);
    write_count(w, "disputed", release->disputed);
    write_blocks(w, release);
    cp_json_write_end(w);
}
