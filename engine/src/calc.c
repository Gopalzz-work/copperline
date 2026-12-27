#include "calc.h"

#include <math.h>
#include "board_number.h"
#include "text.h"

typedef struct {
    const char *text;
    CpCalcUnit unit;
    double factor;
} UnitName;

/* The first name of each unit has the factor 1. Reports use that name. */
static const UnitName unit_names[] = {
    {"m", CP_CALC_METRE, 1.0},
    {"mm", CP_CALC_METRE, 1e-3},
    {"um", CP_CALC_METRE, 1e-6},
    {"nm", CP_CALC_METRE, 1e-9},
    {"in", CP_CALC_METRE, 0.0254},
    {"mil", CP_CALC_METRE, 2.54e-5},
    {"m2", CP_CALC_SQUARE_METRE, 1.0},
    {"mm2", CP_CALC_SQUARE_METRE, 1e-6},
    {"mil2", CP_CALC_SQUARE_METRE, 6.4516e-10},
    {"s", CP_CALC_SECOND, 1.0},
    {"ns", CP_CALC_SECOND, 1e-9},
    {"ps", CP_CALC_SECOND, 1e-12},
    {"Hz", CP_CALC_HERTZ, 1.0},
    {"kHz", CP_CALC_HERTZ, 1e3},
    {"MHz", CP_CALC_HERTZ, 1e6},
    {"GHz", CP_CALC_HERTZ, 1e9},
    {"V", CP_CALC_VOLT, 1.0},
    {"mV", CP_CALC_VOLT, 1e-3},
    {"uV", CP_CALC_VOLT, 1e-6},
    {"A", CP_CALC_AMPERE, 1.0},
    {"mA", CP_CALC_AMPERE, 1e-3},
    {"W", CP_CALC_WATT, 1.0},
    {"mW", CP_CALC_WATT, 1e-3},
    {"ohm", CP_CALC_OHM, 1.0},
    {"mohm", CP_CALC_OHM, 1e-3},
    {"uohm", CP_CALC_OHM, 1e-6},
    {"H", CP_CALC_HENRY, 1.0},
    {"uH", CP_CALC_HENRY, 1e-6},
    {"nH", CP_CALC_HENRY, 1e-9},
    {"pH", CP_CALC_HENRY, 1e-12},
    {"F", CP_CALC_FARAD, 1.0},
    {"nF", CP_CALC_FARAD, 1e-9},
    {"pF", CP_CALC_FARAD, 1e-12},
    {"degC", CP_CALC_DEGC, 1.0},
    {"K", CP_CALC_KELVIN, 1.0},
    {"1/K", CP_CALC_PER_KELVIN, 1.0},
    {"ohm m", CP_CALC_OHM_METRE, 1.0},
    {"nohm m", CP_CALC_OHM_METRE, 1e-9},
    {"ohm/m", CP_CALC_OHM_PER_METRE, 1.0},
    {"mohm/cm", CP_CALC_OHM_PER_METRE, 0.1},
    {"H/m", CP_CALC_HENRY_PER_METRE, 1.0},
    {"nH/mm", CP_CALC_HENRY_PER_METRE, 1e-6},
    {"F/m", CP_CALC_FARAD_PER_METRE, 1.0},
    {"pF/mm", CP_CALC_FARAD_PER_METRE, 1e-9},
    {"s/m", CP_CALC_SECOND_PER_METRE, 1.0},
    {"ps/mm", CP_CALC_SECOND_PER_METRE, 1e-9},
    {"A/m2", CP_CALC_AMPERE_PER_SQUARE_METRE, 1.0},
    {"A/mm2", CP_CALC_AMPERE_PER_SQUARE_METRE, 1e6},
    {"W/(m K)", CP_CALC_WATT_PER_METRE_KELVIN, 1.0},
    {"W/(m2 K)", CP_CALC_WATT_PER_SQUARE_METRE_KELVIN, 1.0},
    {"K/W", CP_CALC_KELVIN_PER_WATT, 1.0}
};

static const char *const reason_names[CP_CALC_REASON_COUNT] = {
    "unfinished", "none", "missing_input", "invalid_input",
    "outside_model_range", "nothing_examined", "not_converged",
    "not_proven"
};

static const size_t unit_name_count = sizeof unit_names / sizeof unit_names[0];

const char *cp_calc_unit_text(CpCalcUnit unit)
{
    for (size_t i = 0U; i < unit_name_count; ++i) {
        if (unit_names[i].unit == unit) {
            return unit_names[i].text;
        }
    }
    return "";
}

const char *cp_calc_reason_text(CpCalcReason reason)
{
    if (reason < CP_CALC_REASON_UNFINISHED || reason >= CP_CALC_REASON_COUNT) {
        return "unknown";
    }
    return reason_names[reason];
}

/* The factor of a unit of the needed kind, or 0. */
static double find_factor(const char *unit, CpCalcUnit needed)
{
    if (needed == CP_CALC_RATIO) {
        return cp_text_is(unit, "") ? 1.0 : 0.0;
    }
    for (size_t i = 0U; i < unit_name_count; ++i) {
        if (unit_names[i].unit == needed && cp_text_is(unit_names[i].text, unit)) {
            return unit_names[i].factor;
        }
    }
    return 0.0;
}

bool cp_calc_quantity(double number, const char *unit, CpCalcUnit needed,
                      double *out)
{
    const double factor = find_factor(unit, needed);
    const double value = number * factor;
    if (out == NULL || factor <= 0.0 || !isfinite(value)) {
        return false;
    }
    *out = value;
    return true;
}

bool cp_calc_express(double value, CpCalcUnit from, const char *unit,
                     double *out)
{
    const double factor = find_factor(unit, from);
    if (out == NULL || factor <= 0.0 || !isfinite(value / factor)) {
        return false;
    }
    *out = value / factor;
    return true;
}

bool cp_calc_length_nm(double number, const char *unit, int32_t *nm)
{
    double metres = 0.0;
    if (nm == NULL || !cp_calc_quantity(number, unit, CP_CALC_METRE, &metres)) {
        return false;
    }
    const double rounded = round(metres * 1e9);
    if (fabs(rounded) > (double)CP_BOARD_MAX_NM) {
        return false;
    }
    *nm = (int32_t)rounded;
    return true;
}

static bool has_text(const char *text)
{
    return (bool)(text != NULL && text[0] != '\0');
}

static bool is_usable(const CpCalcModel *model)
{
    return (bool)(model != NULL && has_text(model->id) && has_text(model->method)
                  && has_text(model->source) && has_text(model->error)
                  && model->limit_count <= (size_t)CP_CALC_LIMIT_CAP
                  && (model->limits != NULL || model->limit_count == 0U));
}

void cp_calc_start(CpCalcResult *result, const CpCalcModel *model,
                   CpCalcUnit unit)
{
    static const CpCalcResult empty = {0};
    if (result == NULL) {
        return;
    }
    *result = empty;
    if (!is_usable(model) || unit < CP_CALC_RATIO || unit >= CP_CALC_UNIT_COUNT) {
        return;
    }
    result->model = model;
    result->unit = unit;
    result->state = CP_CALC_OPEN;
}

static void drop_value(CpCalcResult *result)
{
    result->has_value = false;
    result->value = 0.0;
    result->low = 0.0;
    result->high = 0.0;
}

/* Give the result a reason, if the reason that it has is not stronger. */
static bool set_reason(CpCalcResult *result, CpCalcReason reason,
                       const char *subject)
{
    if (result->state == CP_CALC_NOT_CHECKED
        && (result->reason != CP_CALC_REASON_MISSING_INPUT
            || reason == CP_CALC_REASON_MISSING_INPUT)) {
        return false;
    }
    result->state = CP_CALC_NOT_CHECKED;
    result->reason = reason;
    result->subject = subject;
    if (reason != CP_CALC_REASON_MISSING_INPUT) {
        drop_value(result);
    }
    return true;
}

void cp_calc_refuse(CpCalcResult *result, CpCalcReason reason,
                    const char *subject)
{
    if (result == NULL) {
        return;
    }
    const bool usable = (bool)(reason > CP_CALC_REASON_NONE
                               && reason < CP_CALC_REASON_COUNT
                               && reason != CP_CALC_REASON_OUTSIDE_MODEL_RANGE);
    (void)set_reason(result, usable ? reason : CP_CALC_REASON_UNFINISHED, subject);
}

bool cp_calc_require_range(CpCalcResult *result, const CpCalcLimit *range,
                           double given)
{
    if (result == NULL) {
        return false;
    }
    if (range == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_UNFINISHED, NULL);
        return false;
    }
    if (isfinite(given) && given >= range->low && given <= range->high) {
        return true;
    }
    if (set_reason(result, CP_CALC_REASON_OUTSIDE_MODEL_RANGE, range->input)) {
        result->limit = *range;
        result->given = given;
    }
    return false;
}

bool cp_calc_require(CpCalcResult *result, size_t limit, double given)
{
    if (result == NULL) {
        return false;
    }
    if (result->model == NULL || limit >= result->model->limit_count) {
        cp_calc_refuse(result, CP_CALC_REASON_UNFINISHED, NULL);
        return false;
    }
    result->examined |= UINT32_C(1) << limit;
    return cp_calc_require_range(result, &result->model->limits[limit], given);
}

bool cp_calc_use(CpCalcResult *result, const CpCalcResult *part)
{
    if (result == NULL || part == NULL) {
        cp_calc_refuse(result, CP_CALC_REASON_UNFINISHED, NULL);
        return false;
    }
    if (part->state == CP_CALC_CALCULATED) {
        return true;
    }
    if (part->reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE) {
        (void)cp_calc_require_range(result, &part->limit, part->given);
        return false;
    }
    cp_calc_refuse(result, part->reason, part->subject);
    return false;
}

static bool all_examined(const CpCalcResult *result)
{
    for (size_t i = 0U; i < result->model->limit_count; ++i) {
        if ((result->examined & (UINT32_C(1) << i)) == 0U) {
            return false;
        }
    }
    return true;
}

bool cp_calc_finish(CpCalcResult *result, double value, double low, // NOLINT(bugprone-easily-swappable-parameters)
                    double high)
{
    if (result == NULL) {
        return false;
    }
    const bool guide = (bool)(result->state == CP_CALC_NOT_CHECKED
                              && result->reason == CP_CALC_REASON_MISSING_INPUT);
    const bool usable = (bool)(isfinite(value) && isfinite(low) && isfinite(high)
                               && low <= value && value <= high);
    if (result->state == CP_CALC_CALCULATED) {
        cp_calc_refuse(result, CP_CALC_REASON_UNFINISHED, NULL);
        return false;
    }
    if ((result->state != CP_CALC_OPEN && !guide) || (guide && !usable)) {
        return false;
    }
    if (!usable) {
        cp_calc_refuse(result, CP_CALC_REASON_NOT_CONVERGED, NULL);
        return false;
    }
    if (!guide && !all_examined(result)) {
        cp_calc_refuse(result, CP_CALC_REASON_UNFINISHED, NULL);
        return false;
    }
    result->has_value = true;
    result->value = value;
    result->low = low;
    result->high = high;
    if (guide) {
        return false;
    }
    result->state = CP_CALC_CALCULATED;
    result->reason = CP_CALC_REASON_NONE;
    return true;
}

CpCalcVerdict cp_calc_judge(const CpCalcResult *result,
                            const CpCalcBounds *bounds)
{
    if (result == NULL || bounds == NULL || !result->has_value
        || result->state != CP_CALC_CALCULATED || result->unit != bounds->unit
        || (!bounds->has_min && !bounds->has_max)) {
        return CP_CALC_VERDICT_NOT_CHECKED;
    }
    if ((bounds->has_min && !isfinite(bounds->min))
        || (bounds->has_max && !isfinite(bounds->max))
        || (bounds->has_min && bounds->has_max && bounds->min > bounds->max)) {
        return CP_CALC_VERDICT_NOT_CHECKED;
    }
    if ((bounds->has_min && result->high < bounds->min)
        || (bounds->has_max && result->low > bounds->max)) {
        return CP_CALC_VERDICT_FAIL;
    }
    if ((bounds->has_min && result->low < bounds->min)
        || (bounds->has_max && result->high > bounds->max)) {
        return CP_CALC_VERDICT_UNDECIDED;
    }
    return CP_CALC_VERDICT_PASS;
}
