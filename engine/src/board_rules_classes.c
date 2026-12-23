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

/* Two nets of a pair with different classes */

/* KiCad uses the gap of one net for the two. A class with its own gap does not
 * decide the clearance of the class of the other net, so a clearance rule tests
 * such a pair. */

static int64_t smaller(int64_t left, int64_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return is_smaller(left, right) ? left : right;
}

/* The gap of a net with the class Default is always possible. */
static int64_t smallest_gap(const CpRulesClasses *classes)
{
    int64_t gap = get_standard(classes).gap;
    for (size_t i = 0U; i < classes->count; ++i) {
        gap = smaller(classes->items[i].gap, gap);
    }
    return gap;
}

/* The index after the last class is for each net with the clearance of the class
 * Default. Return the clearance that a gap can hide, or -1. */
static int64_t mixed_clearance(const CpRulesClasses *classes, size_t index)
{
    const int64_t gap = smallest_gap(classes);
    const bool last = (bool)(index == classes->count);
    const int64_t clearance = last ? get_standard(classes).clearance
                                   : classes->items[index].clearance;
    if (!last && is_standard(&classes->items[index])) {
        return -1;
    }
    return is_smaller(gap, clearance) ? clearance : -1;
}

/* Return true if a rule for this index needs only plain names. */
static bool mixed_plain(const CpRulesClasses *classes, size_t index)
{
    return index == classes->count ? all_plain(classes)
                                   : is_plain(classes->items[index].name);
}

CpRulesClassUse cp_rules_classes_use(const CpRulesClasses *classes)
{
    bool found = false;
    bool plain = (bool)!classes->too_many;
    for (size_t i = 0U; i <= classes->count; ++i) {
        if (classes->count > 0U && mixed_clearance(classes, i) >= 0) {
            found = true;
            plain = (bool)(plain && mixed_plain(classes, i));
        }
    }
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

/* KiCad does not accept a larger clearance. */
enum { MAXIMUM_CLEARANCE = 500000000, MILLIMETRE = 1000000 };

/* Nanometres as millimetres, for example 0.250000mm. */
static void put_length(CpSink *sink, int64_t value)
{
    const int64_t part = value > MAXIMUM_CLEARANCE ? MAXIMUM_CLEARANCE : value;
    int64_t unit = (int64_t)MAXIMUM_CLEARANCE / 5;
    while (unit > MILLIMETRE && part < unit) {
        unit /= 10;
    }
    while (unit > 0) {
        cp_sink_char(sink, (char)('0' + (int)((part / unit) % 10)));
        cp_sink_text(sink, unit == MILLIMETRE ? "." : "");
        unit /= 10;
    }
    cp_sink_text(sink, "mm");
}

/* The clearance of the class Default is for a net without another class that has
 * its own clearance. */
static void put_mixed_standard(const CpRulesClasses *classes, const CpRulesClass *other,
                               CpSink *sink)
{
    put_test(sink, " && A.has", other);
    put_test(sink, " && !B.has", other);
    cp_sink_text(sink, " && B.hasNetclass('Default')");
    for (size_t i = 0U; i < classes->count; ++i) {
        const CpRulesClass *item = &classes->items[i];
        if (item != other && !is_standard(item) && item->clearance >= 0) {
            put_test(sink, " && !B.has", item);
        }
    }
}

/* other is NULL for a class with its own clearance. */
static void put_mixed(const CpRulesClasses *classes, size_t index,
                      const CpRulesClass *other, CpSink *sink)
{
    const int64_t clearance = mixed_clearance(classes, index);
    cp_sink_text(sink, "(rule \"net class clearance\"\n"
                       "\t(condition \"AB.isCoupledDiffPair()");
    if (other != NULL) {
        put_mixed_standard(classes, other, sink);
    } else {
        put_test(sink, " && !A.has", &classes->items[index]);
        put_test(sink, " && B.has", &classes->items[index]);
    }
    cp_sink_text(sink, "\")\n\t(constraint clearance (min ");
    put_length(sink, clearance < classes->minimum ? classes->minimum : clearance);
    cp_sink_text(sink, ")))\n");
}

/* Write the rules for one clearance. */
static void put_mixed_rules(const CpRulesClasses *classes, int64_t clearance, CpSink *sink)
{
    for (size_t i = 0U; i < classes->count; ++i) {
        const CpRulesClass *item = &classes->items[i];
        if (mixed_clearance(classes, i) == clearance) {
            put_mixed(classes, i, NULL, sink);
        }
        if (!is_standard(item) && mixed_clearance(classes, classes->count) == clearance) {
            put_mixed(classes, classes->count, item, sink);
        }
    }
}

/* The smallest clearance of a rule above this one, or -1. */
static int64_t next_clearance(const CpRulesClasses *classes, int64_t written)
{
    int64_t next = -1;
    for (size_t i = 0U; i <= classes->count; ++i) {
        const int64_t value = mixed_clearance(classes, i);
        if (value > written && (next < 0 || value < next)) {
            next = value;
        }
    }
    return next;
}

/* KiCad uses the last rule that matches, so the largest clearance is last. */
static void put_mixed_all(const CpRulesClasses *classes, CpSink *sink)
{
    int64_t clearance = next_clearance(classes, -1);
    for (size_t i = 0U; i <= classes->count && clearance >= 0; ++i) {
        put_mixed_rules(classes, clearance, sink);
        clearance = next_clearance(classes, clearance);
    }
}

void cp_rules_write_classes(const CpRulesClasses *classes, CpSink *sink)
{
    if (cp_rules_classes_use(classes) != CP_RULES_CLASSES_TEST) {
        return;
    }
    put_mixed_all(classes, sink);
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
