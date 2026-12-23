#include <string.h>
#include "board_drc.h"
#include "board_rules.h"
#include "index_sort.h"

/* Order of limits */

/* Two limits of one group replace each other. */
static bool same_group(const CpRuleConstraint *left, const CpRuleConstraint *right)
{
    return (bool)(left->type == right->type);
}

/* One pair of limits. Set weaker if the later one is weaker than the earlier
 * one, and return false if Copperline cannot compare them. */
static bool compare_ends(const CpRuleValue *first, const CpRuleValue *later,
                         bool minimum, bool *weaker)
{
    if (first->text.len == 0U || later->text.len == 0U) {
        return true;
    }
    if (!first->known || !later->known || first->time != later->time) {
        return false;
    }
    if (minimum ? later->value < first->value : later->value > first->value) {
        *weaker = true;
    }
    return true;
}

/* The strictest limit can have the lower severity. Then its rule hides that
 * the violation of a weaker limit is an error. */
static bool same_severity(const CpRules *rules, const CpRuleConstraint *left,
                          const CpRuleConstraint *right)
{
    return (bool)(!cp_rules_type_is(left->type, CP_RULE_OPTIONAL)
                  || rules->rules[left->rule].severity
                         == rules->rules[right->rule].severity);
}

static void compare_later(const CpRules *rules, size_t at, CpRulesFacts *facts)
{
    const CpRuleConstraint *later = &rules->constraints[at];
    for (size_t i = 0U; i < at; ++i) {
        const CpRuleConstraint *first = &rules->constraints[i];
        if (!same_group(first, later)) {
            continue;
        }
        bool weaker = false;
        const bool known = (bool)(
            !cp_rules_type_is(later->type, CP_RULE_GROUPED)
            && same_severity(rules, first, later)
            && first->within_pairs == later->within_pairs
            && compare_ends(&first->min, &later->min, true, &weaker)
            && compare_ends(&first->max, &later->max, false, &weaker));
        facts->weaker = (bool)(facts->weaker || weaker);
        facts->weaker_of[later->type] = (bool)(facts->weaker_of[later->type] || weaker);
        if (!known) {
            facts->unordered[later->type] = true;
        }
    }
}

/* True if KiCad possibly does not use the rule for each layer that the rule
 * names. The gap of a pair is the same for all its layers. */
static bool wrong_layer(const CpRule *rule, size_t type)
{
    const bool list = (bool)(cp_rules_type_is(type, CP_RULE_NO_LIST)
        || cp_rules_type_scope(type) == CP_RULE_SCOPE_PAIR
        || (cp_rules_type_is(type, CP_RULE_FRONT) && !rule->front));
    return (bool)((rule->by_layer && cp_rules_type_is(type, CP_RULE_NO_LAYER))
                  || (rule->layer.len > 0U && list));
}

/* True if KiCad does not use an end of the limit, or the limit has only a
 * preferred value for a check that has no use for it. */
static bool wrong_end(const CpRuleConstraint *c)
{
    const bool minimum = (bool)(c->min.text.len > 0U);
    const bool maximum = (bool)(c->max.text.len > 0U);
    return (bool)((cp_rules_type_is(c->type, CP_RULE_MIN_ONLY) && (maximum || !minimum))
                  || (cp_rules_type_is(c->type, CP_RULE_MAX_ONLY)
                      && (minimum || !maximum)));
}

/* True if the value is not one number with a unit of length. KiCad calculates
 * "1/2 mm" as 0. It compares a time with the delay of the net, and this delay is
 * 0 without a tuning profile. */
static bool unsafe_value(const CpRuleValue *value)
{
    return (bool)((!value->known && value->text.len > 0U) || value->time);
}

/* True if KiCad possibly uses the limit of another object, or does not use the
 * rule. */
static bool wrong_condition(const CpRules *rules, const CpRuleConstraint *c)
{
    const CpRule *rule = &rules->rules[c->rule];
    return (bool)(rule->scope < cp_rules_type_scope(c->type)
                  || (rule->second && cp_rules_type_is(c->type, CP_RULE_ONE_OBJECT))
                  || cp_rules_type_is(c->type, CP_RULE_NEVER)
                  || rule->unsafe || c->unsafe_test
                  || wrong_layer(rule, c->type) || wrong_end(c)
                  || unsafe_value(&c->min) || unsafe_value(&c->max));
}

static bool hides(const CpRule *rule)
{
    return (bool)(rule->severity == CP_RULE_SEVERITY_IGNORE
                  || rule->severity == CP_RULE_SEVERITY_EXCLUDE);
}

/* What the condition of the constraint, or its assertion, says for its type. */
static void add_condition(const CpRules *rules, const CpRuleConstraint *c,
                          CpRulesFacts *facts)
{
    const CpRule *rule = &rules->rules[c->rule];
    const size_t type = c->type;
    facts->unordered[type] = (bool)(facts->unordered[type] || wrong_condition(rules, c));
    facts->weaker_of[type] = (bool)(facts->weaker_of[type] || hides(rule));
    facts->of_zones[type] = (bool)(facts->of_zones[type] || rule->of_zones);
    facts->of_override[type] = (bool)(facts->of_override[type] || rule->of_override
                                      || c->test_override);
    facts->of_identity[type] = (bool)(facts->of_identity[type] || rule->of_identity
                                      || c->test_identity);
}

void cp_rules_facts(const CpRules *rules, CpRulesFacts *facts)
{
    static const CpRulesFacts none = {0};
    *facts = none;
    for (size_t i = 0U; i < rules->rule_count; ++i) {
        if (hides(&rules->rules[i])) {
            facts->suppressing++;
            facts->weaker = true;
        }
    }
    for (size_t i = 0U; i < rules->constraint_count; ++i) {
        const CpRuleConstraint *c = &rules->constraints[i];
        /* A switch has no values, so this compares only its severity. */
        if (c->kind != CP_RULE_OTHER) {
            facts->limits = true;
            compare_later(rules, i, facts);
        }
        add_condition(rules, c, facts);
    }
}

/* Files */

typedef struct {
    const char *text;
    const CpRules *rules;
    CpSink *sink;
} Writer;

static void put_span(const Writer *w, CpRuleSpan span)
{
    if (span.len > 0U) {
        cp_sink_bytes(w->sink, w->text + span.start, span.len);
        cp_sink_char(w->sink, '\n');
    }
}

/* Write the name, the condition and the layer. hidden keeps a severity that
 * hides the violations. */
static void begin_rule(const Writer *w, const CpRule *rule, bool hidden)
{
    cp_sink_text(w->sink, "(rule ");
    put_span(w, rule->name);
    put_span(w, rule->condition);
    put_span(w, rule->layer);
    if (hidden || rule->severity == CP_RULE_SEVERITY_ERROR
        || rule->severity == CP_RULE_SEVERITY_WARNING) {
        put_span(w, rule->severity_text);
    }
}

/* The strictest file has these parts of a rule without a change. KiCad uses only
 * the limits of one rule for a group, so its two ends must stay together. */
static bool keeps_form(const CpRuleConstraint *c)
{
    return (bool)(c->kind != CP_RULE_LIMIT
                  || cp_rules_type_is(c->type, CP_RULE_GROUPED));
}

/* Write a rule without its other limits. The file with the board limits has no
 * limits and no switches, and it keeps a severity that hides. */
static void put_others(const Writer *w, const CpRule *rule, bool strictest)
{
    bool open = false;
    for (size_t i = 0U; i < rule->count; ++i) {
        const CpRuleConstraint *c = &w->rules->constraints[rule->first + i];
        if (strictest ? !keeps_form(c) : c->kind != CP_RULE_OTHER) {
            continue;
        }
        if (!open) {
            begin_rule(w, rule, (bool)!strictest);
            open = true;
        }
        put_span(w, c->body);
    }
    if (open) {
        cp_sink_text(w->sink, ")\n");
    }
}

/* Write one end of a limit as its own rule, because the strictest minimum and
 * the strictest maximum can come from two rules. */
static void put_end(const Writer *w, const CpRuleConstraint *c, bool minimum)
{
    const CpRuleSpan value = minimum ? c->min.text : c->max.text;
    if (value.len == 0U) {
        return;
    }
    begin_rule(w, &w->rules->rules[c->rule], false);
    cp_sink_text(w->sink, "(constraint ");
    cp_sink_text(w->sink, cp_rules_type_name(c->type));
    if (strcmp(cp_rules_type_name(c->type), "min_resolved_spokes") == 0) {
        cp_sink_char(w->sink, ' ');
        cp_sink_bytes(w->sink, w->text + value.start, value.len);
    } else {
        cp_sink_text(w->sink, minimum ? " (min " : " (max ");
        cp_sink_bytes(w->sink, w->text + value.start, value.len);
        cp_sink_text(w->sink, "\n)");
        cp_sink_text(w->sink, c->within_pairs ? " (within_diff_pairs)" : "");
    }
    cp_sink_text(w->sink, "))\n");
}

static int compare_index(size_t left, size_t right)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

static int compare_values(int64_t left, int64_t right)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

/* The strictest value is last. A value that Copperline cannot calculate is
 * before all others; the caller already reported the type. */
static int order_minimum(const void *context, size_t left, size_t right)
{
    const CpRules *rules = (const CpRules *)context;
    const CpRuleValue *a = &rules->constraints[left].min;
    const CpRuleValue *b = &rules->constraints[right].min;
    const int order = compare_values(a->known ? a->value : INT64_MIN,
                                     b->known ? b->value : INT64_MIN);
    return order != 0 ? order : compare_index(left, right);
}

static int order_maximum(const void *context, size_t left, size_t right)
{
    const CpRules *rules = (const CpRules *)context;
    const CpRuleValue *a = &rules->constraints[left].max;
    const CpRuleValue *b = &rules->constraints[right].max;
    const int order = compare_values(b->known ? b->value : INT64_MAX,
                                     a->known ? a->value : INT64_MAX);
    return order != 0 ? order : compare_index(left, right);
}

static void put_sorted(const Writer *w, CpRulesWork *work, bool minimum)
{
    cp_index_order(work->order, w->rules->constraint_count,
                   minimum ? order_minimum : order_maximum, w->rules);
    for (size_t i = 0U; i < w->rules->constraint_count; ++i) {
        const CpRuleConstraint *c = &w->rules->constraints[work->order[i]];
        if (!keeps_form(c)) {
            put_end(w, c, minimum);
        }
    }
}

/* Each assertion as a condition that has no effect. */
static void put_tests(const Writer *w)
{
    for (size_t i = 0U; i < w->rules->constraint_count; ++i) {
        const CpRuleSpan test = w->rules->constraints[i].test;
        if (test.len > 0U) {
            cp_sink_text(w->sink, "\n(rule \"" CP_DRC_CANARY_NAME "_syntax\"\n\t(condition ");
            cp_sink_bytes(w->sink, w->text + test.start, test.len);
            cp_sink_text(w->sink, ")\n\t(constraint assertion \"A.Type == A.Type\")\n)\n");
        }
    }
}

/* KiCad does not use an assertion that it cannot read. The last text has
 * characters of three scripts, so the canary also proves that KiCad reads UTF-8. */
static void put_canary(CpSink *sink)
{
    cp_sink_text(sink,
        "\n(rule \"" CP_DRC_CANARY_NAME "\"\n"
        "\t(condition \"A.Type == 'Footprint' && A.Reference == '"
        CP_DRC_CANARY_NAME "'\")\n"
        "\t(constraint assertion \"A.Reference != '"
        CP_DRC_CANARY_NAME "' && A.Reference != '"
        "\xC2\xB5\xD0\x96\xE6\xBC\xA2" "'\")\n)\n");
}

void cp_rules_write(const char *text, size_t len, const CpRules *rules,
                    CpRulesFile file, const CpRulesClasses *classes,
                    CpRulesWork *work, CpSink *sink)
{
    const Writer w = {text, rules, sink};
    if (file != CP_RULES_AS_SAVED || !rules->started) {
        cp_sink_text(sink, "(version 1)\n");
    }
    if (file == CP_RULES_AS_SAVED) {
        cp_sink_bytes(sink, text, len);
        put_tests(&w);
        put_canary(sink);
        return;
    }
    for (size_t i = 0U; i < rules->rule_count; ++i) {
        put_others(&w, &rules->rules[i], (bool)(file == CP_RULES_STRICTEST));
    }
    if (file == CP_RULES_STRICTEST) {
        put_sorted(&w, work, true);
        put_sorted(&w, work, false);
    } else if (classes != NULL) {
        cp_rules_write_classes(classes, sink);
    }
    put_canary(sink);
}
