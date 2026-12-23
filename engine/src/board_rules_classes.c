#include <string.h>
#include "board_drc.h"
#include "board_rules.h"

/* KiCad uses the smaller value of a net with the two classes. A lower number is
 * a higher priority, and the name decides between two equal numbers. */
static bool is_before(const CpRulesClass *left, const CpRulesClass *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!left->has_priority || !right->has_priority) {
        return true;
    }
    return left->priority == right->priority
        ? (bool)(strcmp(left->name, right->name) < 0)
        : (bool)(left->priority < right->priority);
}

/* A class without a value takes the value of the other one. */
static bool is_smaller(int64_t left, int64_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(left >= 0 && left < right);
}

static bool is_standard(const CpRulesClass *item)
{
    return (bool)(strcmp(item->name, "Default") == 0);
}

/* KiCad uses only one tuning profile for a net. */
static bool is_other_profile(const CpRulesClass *left, const CpRulesClass *right)
{
    return (bool)(left->profile[0] != '\0' && right->profile[0] != '\0'
                  && strcmp(left->profile, right->profile) != 0);
}

/* True if the first class hides a limit of the second one. The class "Default"
 * gives only the values that the classes of a net do not have, so its larger
 * value is not hidden. */
static bool hides(const CpRulesClass *first, const CpRulesClass *second) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(!is_standard(second) && is_before(first, second)
                  && (is_smaller(first->clearance, second->clearance)
                      || is_smaller(first->microvia, second->microvia)
                      || is_other_profile(first, second)));
}

/* The values that a class without its own values gets. These are the values of
 * KiCad for a project without the class "Default". A missing value of this class
 * is 0. */
typedef struct {
    int64_t clearance;
    int64_t gap;
} Standard;

static Standard get_standard(const CpRulesClasses *classes)
{
    Standard standard = {200000, 250000};
    for (size_t i = 0U; i < classes->count; ++i) {
        const CpRulesClass *item = &classes->items[i];
        if (is_standard(item)) {
            standard.clearance = item->clearance < 0 ? 0 : item->clearance;
            standard.gap = item->gap < 0 ? 0 : item->gap;
        }
    }
    return standard;
}

/* KiCad takes two nets such as V+ and V- as a differential pair, and a smaller
 * gap then replaces the clearance between them. A gap that a person gave to the
 * class is a decision. The gap of the class "Default" is not: it has a value in
 * each new project, and a class can have a copy of it. */
static bool pair_hides(const CpRulesClasses *classes, const CpRulesClass *first, // NOLINT(bugprone-easily-swappable-parameters)
                       const CpRulesClass *second)
{
    const Standard standard = get_standard(classes);
    const int64_t clearance = second->clearance < 0 ? standard.clearance : second->clearance;
    if (first != second && is_standard(first)) {
        return (bool)(is_before(first, second)
                      && (is_smaller(standard.gap, clearance)
                          || is_smaller(standard.gap, standard.clearance)));
    }
    if (first != second) {
        return (bool)(!is_standard(second) && is_smaller(first->gap, second->clearance));
    }
    if (!is_standard(second) && second->gap >= 0 && second->gap != standard.gap) {
        return false;
    }
    return is_smaller(standard.gap, clearance);
}

/* A name with a character that has a meaning in a rule. */
static bool is_plain(const char *name)
{
    return (bool)(name[0] != '\0' && strpbrk(name, "'\"\\${}@*?\n\r\t") == NULL);
}

typedef struct {
    const CpRulesClass *first;
    const CpRulesClass *second;
    /* The first class hides a limit of the second one, or its gap does. */
    bool order;
    bool gap;
} Pair;

/* Two classes for each index below count * count, also a class and itself. */
static Pair get_pair(const CpRulesClasses *classes, size_t index)
{
    const CpRulesClass *first = &classes->items[index / classes->count];
    const CpRulesClass *second = &classes->items[index % classes->count];
    const Pair pair = {first, second, (bool)(first != second && hides(first, second)),
                       pair_hides(classes, first, second)};
    return pair;
}

/* The gap of the class "Default" is below its clearance. */
static bool is_standard_alone(const Pair *pair)
{
    return (bool)(pair->first == pair->second && is_standard(pair->first));
}

static bool all_plain(const CpRulesClasses *classes)
{
    bool plain = true;
    for (size_t i = 0U; i < classes->count; ++i) {
        plain = (bool)(plain && is_plain(classes->items[i].name));
    }
    return plain;
}

CpRulesClassUse cp_rules_classes_use(const CpRulesClasses *classes)
{
    bool found = false;
    bool plain = (bool)!classes->too_many;
    for (size_t i = 0U; i < classes->count * classes->count; ++i) {
        const Pair pair = get_pair(classes, i);
        if (pair.order || pair.gap) {
            found = true;
            plain = (bool)(plain && is_plain(pair.first->name)
                           && is_plain(pair.second->name)
                           && (!is_standard_alone(&pair) || all_plain(classes)));
        }
    }
    if (!plain) {
        return CP_RULES_CLASSES_UNKNOWN;
    }
    return found ? CP_RULES_CLASSES_TEST : CP_RULES_CLASSES_SAFE;
}

static void put_test(CpSink *sink, const char *before, const CpRulesClass *item)
{
    cp_sink_text(sink, before);
    cp_sink_text(sink, "Netclass('");
    cp_sink_text(sink, item->name);
    cp_sink_text(sink, "')");
}

/* KiCad gives a net the class "Default" too when its class has a missing value.
 * The class can also have no values at all: a schematic can name a class that the
 * project does not have. The other classes of the project have their own rules. */
static void put_standard(const CpRulesClasses *classes, const CpRulesClass *item, CpSink *sink)
{
    put_test(sink, "A.has", item);
    for (size_t i = 0U; i < classes->count; ++i) {
        if (!is_standard(&classes->items[i])) {
            put_test(sink, " && !A.has", &classes->items[i]);
        }
    }
}

static void put_rule(const CpRulesClasses *classes, const Pair *pair, bool gap, CpSink *sink)
{
    cp_sink_text(sink, gap ? "(rule \"" CP_DRC_PAIRS_NAME "\"\n\t(condition \""
                           : "(rule \"" CP_DRC_CLASSES_NAME "\"\n\t(condition \"");
    cp_sink_text(sink, gap ? "A.inDiffPair('*') && " : "");
    if (is_standard_alone(pair)) {
        put_standard(classes, pair->first, sink);
    } else {
        put_test(sink, "A.has", pair->first);
        put_test(sink, " && A.has", pair->second);
    }
    put_test(sink, "\")\n\t(constraint assertion \"!A.has", pair->second);
    cp_sink_text(sink, "\"))\n");
}

void cp_rules_write_classes(const CpRulesClasses *classes, CpSink *sink)
{
    if (cp_rules_classes_use(classes) != CP_RULES_CLASSES_TEST) {
        return;
    }
    for (size_t i = 0U; i < classes->count * classes->count; ++i) {
        const Pair pair = get_pair(classes, i);
        if (pair.order) {
            put_rule(classes, &pair, false, sink);
        }
        if (pair.gap) {
            put_rule(classes, &pair, true, sink);
        }
    }
}
