#include "measure_work.h"
#include <string.h>
#include "text.h"

/* The search of an edit that helps, and its text. */

/* ---- The text ---------------------------------------------------------------- */

static void add_int(CpText *text, int64_t value)
{
    if (value < 0) {
        cp_text_char(text, '-');
    }
    cp_text_uint(text, value < 0 ? (uint64_t)-value : (uint64_t)value);
}

static void add_number(CpText *text, const char *name, int64_t value)
{
    cp_text_add(text, ",\"");
    cp_text_add(text, name);
    cp_text_add(text, "\":");
    add_int(text, value);
}

/* A text of the board can have letters that JSON must not have. */
static void add_quoted(CpText *text, const char *value)
{
    const size_t len = strlen(value);
    size_t at = 0U;
    cp_text_char(text, '"');
    while (at < len) {
        char letter[CP_JSON_CHAR_CAP];
        const size_t used = cp_json_char(value + at, len - at, letter);
        cp_text_add(text, letter);
        at += used > 0U ? used : len;
    }
    cp_text_char(text, '"');
}

/* The object of an edit: a net for a new one, or else its UUID. */
static void add_object(CpText *text, const CpMeasureEdit *edit)
{
    const bool is_new = (bool)(edit->kind == CP_MEASURE_EDIT_VIA
                               || edit->kind == CP_MEASURE_EDIT_TRACK);
    cp_text_add(text, is_new ? ",\"net\":" : ",\"uuid\":");
    add_quoted(text, is_new ? edit->net : edit->uuid);
    if (edit->kind == CP_MEASURE_EDIT_TRACK) {
        cp_text_add(text, ",\"layer\":");
        add_quoted(text, edit->layer);
    }
}

static void add_edit(CpText *text, const CpMeasureEdit *edit)
{
    static const char *const starts[] = {
        "", "{\"edit\":\"move\"", "{\"edit\":\"create\",\"type\":\"via\"",
        "{\"edit\":\"create\",\"type\":\"track\"", "{\"edit\":\"set_width\"",
        "{\"edit\":\"delete\""
    };
    cp_text_add(text, starts[edit->kind]);
    add_object(text, edit);
    if (edit->kind != CP_MEASURE_EDIT_WIDTH && edit->kind != CP_MEASURE_EDIT_DELETE) {
        add_number(text, "x_nm", edit->at.x);
        add_number(text, "y_nm", edit->at.y);
    }
    if (edit->kind == CP_MEASURE_EDIT_TRACK) {
        add_number(text, "end_x_nm", edit->end.x);
        add_number(text, "end_y_nm", edit->end.y);
    }
    if (edit->kind == CP_MEASURE_EDIT_VIA) {
        add_number(text, "size_nm", edit->width);
        add_number(text, "drill_nm", edit->drill);
    } else if (edit->kind != CP_MEASURE_EDIT_MOVE && edit->kind != CP_MEASURE_EDIT_DELETE) {
        add_number(text, "width_nm", edit->width);
    }
    cp_text_char(text, '}');
}

/* {"edits":[...]}. Return false if a name is not valid or the text does not fit. */
static bool write_fix(const CpMeasureFix *fix, char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "{\"edits\":[");
    for (uint32_t i = 0U; i < fix->count; ++i) {
        const CpMeasureEdit *edit = &fix->edits[i];
        if (!cp_utf8_valid(edit->net, strlen(edit->net))
            || !cp_utf8_valid(edit->uuid, strlen(edit->uuid))
            || !cp_utf8_valid(edit->layer, strlen(edit->layer))) {
            return false;
        }
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        add_edit(&text, edit);
    }
    cp_text_add(&text, "]}");
    return (bool)!text.failed;
}

/* ---- The search ----------------------------------------------------------------------- */

static bool same_limit(const CpOblLimit *one, const CpOblLimit *two)
{
    return (bool)(one->has_min == two->has_min && one->has_max == two->has_max
                  && one->min == two->min && one->max == two->max);
}

static void fix_family(CpMeasure *measure, const CpOblRule *rule, const CpOblLimit *limit)
{
    switch (rule->family) {
    case CP_OBL_FAMILY_DECOUPLING:
        cp_measure_fix_decoupling(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_SWITCHING:
        cp_measure_fix_switching(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_OSCILLATOR:
        cp_measure_fix_oscillator(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_MATCHING:
        cp_measure_fix_matching(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_PAIR:
        cp_measure_fix_pair(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_IMPEDANCE:
        cp_measure_fix_impedance(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_RETURN:
        cp_measure_fix_return(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_STACKUP:
        cp_measure_fix_stackup(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_CRITICAL:
        cp_measure_fix_critical(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_CURRENT:
        cp_measure_fix_current(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_HEAT:
        cp_measure_fix_heat(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_PROTECTION:
        cp_measure_fix_protection(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_ISOLATION:
        cp_measure_fix_isolation(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_SENSE:
        cp_measure_fix_sense(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_MECHANICS:
        cp_measure_fix_mechanics(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_GENERAL:
        cp_measure_fix_general(measure, rule->id, limit);
        break;
    case CP_OBL_FAMILY_COUNT:
    default:
        break;
    }
}

/* Return false if the memory was too small. */
static bool search_once(CpMeasure *m, const CpOblRule *rule, const CpOblLimit *limit)
{
    cp_measure_answer_start(m);
    cp_measure_load_objects(m);
    if (!cp_measure_leave_unfitted(m)) {
        return true;
    }
    fix_family(m, rule, limit);
    if (m->fix.count > 0U && !cp_measure_fix_fits(m)) {
        m->fix.count = 0U;
    }
    return !m->full;
}

/* The measurement goes into the trial, so the answer does not change. As for the answer, the
 * memory can be full of the copper of other nets, so try a second time with all of it. */
static void search(CpMeasure *m, const CpObligation *item, CpMeasureAnswer *answer,
                   const CpOblLimit *limit)
{
    const CpOblRule *rule = cp_obl_rule(item->rule);
    m->item = item;
    m->answer = &m->trial;
    m->fix.count = 0U;
    for (int attempt = 0; rule != NULL && attempt < 2 && !search_once(m, rule, limit); ++attempt) {
        cp_measure_copper_reset(m);
    }
    answer->fix_searched = true;
    answer->fix_limit = *limit;
    answer->fix_needs = m->trial.needs;
    answer->fix_predicted = m->fix.predicted;
    answer->fix_found = (bool)(m->fix.count > 0U && !m->full
                               && write_fix(&m->fix, answer->fix_text, sizeof answer->fix_text));
}

void cp_measure_judge(CpMeasure *measure, const CpOblSet *set, const CpObligation *item,
                      const struct CpLayoutProfile *profile, CpOblResult *result)
{
    (void)cp_measure_obligation(measure, set, item);
    const size_t place = (size_t)(item - set->items);
    CpMeasureAnswer *answer = place < (size_t)CP_MEASURE_ANSWERS && measure->index != NULL
        ? &measure->answers[place] : NULL;
    if (answer == NULL) {
        cp_obl_judge(set, item, profile, NULL, NULL, measure->revision.hash, result);
        return;
    }
    cp_obl_judge(set, item, profile, &answer->facts, &answer->value, measure->revision.hash,
                 result);
    if (result->state != CP_OBL_FAIL || result->choice.state != CP_OBL_LIMIT_FOUND) {
        return;
    }
    if (!answer->fix_searched || !same_limit(&answer->fix_limit, &result->choice.limit)
        || !cp_measure_needs_same(&answer->fix_needs, &measure->history)) {
        measure->set = set;
        search(measure, item, answer, &result->choice.limit);
    }
    if (answer->fix_found) {
        result->measured.fix = answer->fix_text;
        result->measured.has_predicted = true;
        result->measured.predicted = answer->fix_predicted;
    }
}
