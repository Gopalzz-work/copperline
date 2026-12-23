#include "part_record.h"
#include "status.h"
#include "text.h"

/* Consistency checks between the statements of one part record. An omitted
 * statement is reported by the loader. It never causes a conflict here. */

typedef struct {
    const char *code;
    const char *path;
    const char *pin;
} Subject;

static void conflict(CpPartIssues *issues, const Subject *subject,
                     const char *message)
{
    CpPartIssue issue;
    cp_zero_bytes(&issue, sizeof issue);
    issue.kind = CP_PART_ISSUE_CONFLICT;
    CpText text;
    cp_text_init(&text, issue.code, sizeof issue.code);
    cp_text_add(&text, subject->code);
    cp_text_init(&text, issue.path, sizeof issue.path);
    cp_text_add(&text, subject->path);
    cp_text_init(&text, issue.pin, sizeof issue.pin);
    cp_text_add(&text, subject->pin);
    cp_text_init(&text, issue.message, sizeof issue.message);
    cp_text_add(&text, message);
    cp_part_issue_add(issues, &issue);
}

static void pin_conflict(CpPartIssues *issues, const CpPartPin *pin,
                         const char *code, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Subject subject = {code, "pins", pin->number};
    conflict(issues, &subject, message);
}

bool cp_part_pin_accepts(const CpPartPin *pin, const char *name)
{
    if (pin == NULL || name == NULL) {
        return false;
    }
    if (name[0] != '\0' && cp_text_is(pin->function, name)) {
        return true;
    }
    for (size_t i = 0U; i < pin->alias_count; ++i) {
        if (cp_text_is(pin->aliases[i], name)) {
            return true;
        }
    }
    return false;
}

size_t cp_part_find_pad(const CpPartRecord *record, const char *number)
{
    if (record == NULL || number == NULL) {
        return CP_PART_MAX_PADS;
    }
    for (size_t i = 0U; i < record->pad_count; ++i) {
        if (cp_text_is(record->pads[i].number, number)) {
            return i;
        }
    }
    return CP_PART_MAX_PADS;
}

static bool earlier_pin(const CpPartRecord *r, size_t index)
{
    const char *number = r->pins[index].number;
    for (size_t k = 0U; k < index && number[0] != '\0'; ++k) {
        if (cp_text_is(r->pins[k].number, number)) {
            return true;
        }
    }
    return false;
}

static void check_numbers(const CpPartRecord *r, CpPartIssues *issues)
{
    for (size_t i = 0U; i < r->pin_count; ++i) {
        if (earlier_pin(r, i)) {
            pin_conflict(issues, &r->pins[i], "duplicate_pin",
                         "The pin table states this pin more than once.");
        }
    }
    for (size_t i = 0U; i < r->pad_count; ++i) {
        size_t first = cp_part_find_pad(r, r->pads[i].number);
        if (first < i) {
            pin_conflict(issues, &r->pins[r->pads[i].pin], "duplicate_pad",
                         "Another pad entry already maps this footprint pad.");
        }
    }
    const CpPartPackage *package = &r->package;
    if (package->has_terminals && r->pin_count > 0U
        && (size_t)package->terminals != r->pin_count) {
        const Subject subject = {"terminal_count_conflict",
                                 "package.terminal_count", ""};
        conflict(issues, &subject,
                 "The terminal count differs from the number of pins.");
    }
}

static void check_no_connect(const CpPartPin *pin, CpPartIssues *issues)
{
    bool open_type = (bool)(pin->type == CP_PIN_NO_CONNECT
                            || pin->type == CP_PIN_FREE);
    if (!pin->has_no_connect) {
        return;
    }
    if (pin->type == CP_PIN_TYPE_NONE || open_type == pin->no_connect) {
        if (pin->no_connect && pin->polarity > CP_POLARITY_NONE) {
            pin_conflict(issues, pin, "no_connect_conflict",
                         "An intentional no-connect pin cannot have a polarity.");
        }
        return;
    }
    pin_conflict(issues, pin, "no_connect_conflict",
                 "The no_connect statement differs from the electrical type.");
}

static size_t count_polarity(const CpPartRecord *r, CpPolarity polarity)
{
    size_t count = 0U;
    for (size_t i = 0U; i < r->pin_count; ++i) {
        if (r->pins[i].polarity == polarity) {
            count++;
        }
    }
    return count;
}

/* The omission of any polarity gives missing information, not a conflict. */
static void check_polarity(const CpPartRecord *r, CpPartIssues *issues)
{
    if (count_polarity(r, CP_POLARITY_UNSET) > 0U) {
        return;
    }
    bool anode = (bool)(count_polarity(r, CP_POLARITY_ANODE) > 0U);
    bool cathode = (bool)(count_polarity(r, CP_POLARITY_CATHODE) > 0U);
    bool positive = (bool)(count_polarity(r, CP_POLARITY_POSITIVE) > 0U);
    bool negative = (bool)(count_polarity(r, CP_POLARITY_NEGATIVE) > 0U);
    if (anode != cathode || positive != negative) {
        const Subject subject = {"polarity_conflict", "pins", ""};
        conflict(issues, &subject,
                 "A polarity has no opposite terminal in the pin table.");
    }
}

static bool unit_used(const CpPartRecord *r, unsigned unit)
{
    for (size_t i = 0U; i < r->pin_count; ++i) {
        if (r->pins[i].has_unit && r->pins[i].unit == unit) {
            return true;
        }
    }
    return false;
}

static void check_units(const CpPartRecord *r, CpPartIssues *issues)
{
    unsigned last = 0U;
    for (size_t i = 0U; i < r->pin_count; ++i) {
        if (!r->pins[i].has_unit) {
            return;
        }
        last = r->pins[i].unit > last ? r->pins[i].unit : last;
    }
    if (r->pin_count == 0U) {
        return;
    }
    bool gap = (bool)(last == 0U);
    for (unsigned unit = 1U; unit <= last && !gap; ++unit) {
        gap = !unit_used(r, unit);
    }
    if (gap) {
        const Subject subject = {"unit_conflict", "pins", ""};
        conflict(issues, &subject,
                 "The units must cover 1 through the last unit without a gap.");
    }
}

static bool pins_share_name(const CpPartPin *left, const CpPartPin *right)
{
    if (cp_part_pin_accepts(right, left->function)) {
        return true;
    }
    for (size_t i = 0U; i < left->alias_count; ++i) {
        if (cp_part_pin_accepts(right, left->aliases[i])) {
            return true;
        }
    }
    return false;
}

/* The two passive terminals of a two-terminal part without polarity can change
 * places. For any other pair, for example the wiper and an end of a
 * potentiometer, a shared symbol name would hide a swap. */
bool cp_part_interchangeable(const CpPartRecord *record)
{
    if (record == NULL || record->pin_count != 2U) {
        return false;
    }
    const CpPartPin *left = &record->pins[0];
    const CpPartPin *right = &record->pins[1];
    return (bool)(left->type == CP_PIN_PASSIVE
                  && right->type == CP_PIN_PASSIVE
                  && left->polarity == CP_POLARITY_NONE
                  && right->polarity == CP_POLARITY_NONE);
}

/* A manufacturer can connect the exposed pad to a named pin. The symbol then
 * uses one name for both. The pad check separates the two. */
static bool exposed_copy(const CpPartPin *left, const CpPartPin *right)
{
    return (bool)(left->exposed_pad != right->exposed_pad
                  && left->type == right->type
                  && left->polarity == right->polarity);
}

static bool stated_pair(const CpPartPin *left, const CpPartPin *right)
{
    return (bool)(left->has_unit && right->has_unit
                  && left->has_exposed_pad && right->has_exposed_pad
                  && left->type != CP_PIN_TYPE_NONE
                  && right->type != CP_PIN_TYPE_NONE
                  && left->polarity != CP_POLARITY_UNSET
                  && right->polarity != CP_POLARITY_UNSET
                  && left->function[0] != '\0' && right->function[0] != '\0');
}

static bool hides_swap(const CpPartRecord *r, const CpPartPin *pin,
                       const CpPartPin *other)
{
    return (bool)(stated_pair(pin, other) && pin->unit == other->unit
                  && !cp_text_is(pin->function, other->function)
                  && !cp_part_interchangeable(r)
                  && !exposed_copy(pin, other)
                  && pins_share_name(pin, other));
}

static void check_names(const CpPartRecord *r, CpPartIssues *issues)
{
    for (size_t i = 0U; i < r->pin_count; ++i) {
        const CpPartPin *pin = &r->pins[i];
        bool found = false;
        for (size_t k = 0U; k < i && !found; ++k) {
            found = hides_swap(r, pin, &r->pins[k]);
        }
        if (found) {
            pin_conflict(issues, pin, "ambiguous_symbol_name",
                         "Another pin of this unit with a different function accepts the same symbol name.");
        }
    }
}

/* Read a pad number that has decimal digits only. */
static bool is_numeric(const char *number)
{
    size_t i = 0U;
    while (number[i] >= '0' && number[i] <= '9') {
        i++;
    }
    return (bool)(i > 0U && number[i] == '\0');
}

/* A pin without a stated pad list or pad role gives missing information. The
 * number of terminals is then not known. */
static bool pads_stated(const CpPartRecord *r)
{
    for (size_t i = 0U; i < r->pin_count; ++i) {
        if (r->pins[i].pad_count == 0U || !r->pins[i].has_exposed_pad) {
            return false;
        }
    }
    return (bool)(r->pin_count > 0U);
}

static void check_numbering(const CpPartRecord *r, CpPartIssues *issues)
{
    const Subject subject = {"numbering_conflict", "package.numbering", ""};
    if (!pads_stated(r)) {
        return;
    }
    if (r->package.numbering == CP_NUMBERING_TWO_TERMINAL
        && (r->pin_count != 2U || r->pad_count != 2U)) {
        conflict(issues, &subject,
                 "The two_terminal numbering needs two pins with one pad each.");
        return;
    }
    if (r->package.numbering != CP_NUMBERING_COUNTERCLOCKWISE) {
        return;
    }
    size_t terminals = 0U;
    for (size_t i = 0U; i < r->pad_count; ++i) {
        const CpPartPin *pin = &r->pins[r->pads[i].pin];
        if (pin->exposed_pad) {
            continue;
        }
        terminals++;
        if (!is_numeric(r->pads[i].number)) {
            conflict(issues, &subject,
                     "The counterclockwise numbering needs decimal pad numbers.");
            return;
        }
    }
    if (terminals < 3U) {
        conflict(issues, &subject,
                 "The counterclockwise numbering needs three or more terminals.");
    }
}

static void check_alternate_pins(const CpPartRecord *r,
                                 const CpPartAlternate *a, CpPartIssues *issues)
{
    const CpPartAlternatePin *pins = &r->alternate_pins[a->pin_start];
    for (size_t k = 0U; k < a->pin_count; ++k) {
        bool twice = false;
        for (size_t j = 0U; j < k && pins[k].number[0] != '\0'; ++j) {
            twice = (bool)(twice || cp_text_is(pins[j].number, pins[k].number));
        }
        if (twice) {
            const Subject pin = {"alternate_package_conflict",
                                 "alternate_packages", pins[k].number};
            conflict(issues, &pin,
                     "An alternate pin table states this pin more than once.");
        }
    }
}

static void check_alternates(const CpPartRecord *r, CpPartIssues *issues)
{
    const Subject subject = {"alternate_package_conflict",
                             "alternate_packages", ""};
    for (size_t i = 0U; i < r->alternate_count; ++i) {
        const CpPartAlternate *a = &r->alternates[i];
        bool twice = (bool)(a->name[0] != '\0'
                            && cp_text_is(a->name, r->package.name));
        for (size_t k = 0U; k < i && a->name[0] != '\0'; ++k) {
            twice = (bool)(twice || cp_text_is(a->name, r->alternates[k].name));
        }
        if (twice) {
            conflict(issues, &subject,
                     "Two pin tables state the same package name.");
        }
        check_alternate_pins(r, a, issues);
    }
}

typedef struct {
    const char *path;
    CpPartIssues *issues;
} RatingScope;

static void rating_conflict(const RatingScope *scope, const CpPartRating *rating,
                            const char *text)
{
    char message[CP_PART_MESSAGE_CAP] = {0};
    CpText writer;
    cp_text_init(&writer, message, sizeof message);
    cp_text_add(&writer, rating->parameter);
    cp_text_add(&writer, text);
    const Subject subject = {"rating_conflict", scope->path, ""};
    conflict(scope->issues, &subject, message);
}

static bool same_dimension(const CpPartRating *left, const CpPartRating *right)
{
    CpDimension a = CP_DIM_NONE;
    CpDimension b = CP_DIM_NONE;
    const CpQuantity *l = left->has_min ? &left->min : &left->max;
    const CpQuantity *r = right->has_min ? &right->min : &right->max;
    return (bool)(cp_unit_dimension(l->unit, &a)
                  && cp_unit_dimension(r->unit, &b) && a == b);
}

/* Return true when left is greater than right. Unset units do not compare. */
static bool greater(const CpQuantity *left, const CpQuantity *right)
{
    int order = 0;
    return (bool)(cp_quantity_compare(left, right, &order) && order > 0);
}

/* Two entries can state one limit each. Only a limit that both state can
 * have two values. */
static bool two_values(bool both, const CpQuantity *left,
                       const CpQuantity *right)
{
    int order = 0;
    return (bool)(both && (!cp_quantity_compare(left, right, &order)
                           || order != 0));
}

static bool crossed(const CpPartRating *low, const CpPartRating *high)
{
    return (bool)(low->has_min && high->has_max
                  && greater(&low->min, &high->max));
}

static bool has_unit(const CpPartRating *rating)
{
    const CpQuantity *bound = rating->has_min ? &rating->min : &rating->max;
    return (bool)((rating->has_min || rating->has_max)
                  && bound->unit != CP_UNIT_NONE
                  && rating->parameter[0] != '\0');
}

static char folded(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

/* Length without the spaces at the end. */
static size_t trimmed_length(const char *text)
{
    size_t length = 0U;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        length = text[i] == ' ' ? length : i + 1U;
    }
    return length;
}

/* Two entries can write one parameter as "Input voltage" and "input voltage ".
 * Letter case and spaces around the text do not make another parameter. */
static bool same_words(const char *left, const char *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t length = trimmed_length(left);
    size_t other = trimmed_length(right);
    size_t i = 0U;
    size_t k = 0U;
    while (i < length && left[i] == ' ') {
        i++;
    }
    while (k < other && right[k] == ' ') {
        k++;
    }
    while (i < length && k < other && folded(left[i]) == folded(right[k])) {
        i++;
        k++;
    }
    return (bool)(i == length && k == other);
}

static void check_rating_again(const CpPartRating *item,
                               const CpPartRating *other,
                               const RatingScope *scope)
{
    if (!has_unit(other) || !same_words(item->parameter, other->parameter)) {
        return;
    }
    if (!same_dimension(item, other)) {
        rating_conflict(scope, item, " has units that do not agree.");
        return;
    }
    if (item->conditions[0] == '\0'
        || !same_words(item->conditions, other->conditions)) {
        return;
    }
    if (two_values((bool)(item->has_min && other->has_min), &item->min,
                   &other->min)
        || two_values((bool)(item->has_max && other->has_max), &item->max,
                      &other->max)) {
        rating_conflict(scope, item,
                        " has two values for the same conditions.");
    } else if (crossed(item, other) || crossed(other, item)) {
        rating_conflict(scope, item, " has a minimum above its maximum.");
    }
}

static void check_rating_list(const CpPartRatings *list,
                              const RatingScope *scope)
{
    for (size_t i = 0U; i < list->count; ++i) {
        const CpPartRating *item = &list->items[i];
        if (!has_unit(item)) {
            continue;
        }
        if (item->has_min && item->has_max && greater(&item->min, &item->max)) {
            rating_conflict(scope, item, " has a minimum above its maximum.");
        }
        for (size_t k = 0U; k < i; ++k) {
            check_rating_again(item, &list->items[k], scope);
        }
    }
}

/* A recommended limit outside an absolute maximum limit is a contradiction,
 * whatever the conditions are. */
static void check_rating_pair(const CpPartRating *use, const CpPartRating *abs,
                              const RatingScope *scope)
{
    if (!has_unit(use) || !has_unit(abs)
        || !same_words(use->parameter, abs->parameter)) {
        return;
    }
    if (!same_dimension(use, abs)) {
        rating_conflict(scope, use,
            " has units that do not agree with its absolute maximum rating.");
        return;
    }
    const CpQuantity *high = use->has_max ? &use->max : &use->min;
    const CpQuantity *low = use->has_min ? &use->min : &use->max;
    if ((abs->has_max && greater(high, &abs->max))
        || (abs->has_min && greater(&abs->min, low))) {
        rating_conflict(scope, use,
            " has a recommended limit outside its absolute maximum rating.");
    }
}

static void check_ratings(const CpPartRecord *r, CpPartIssues *issues)
{
    const RatingScope recommended = {"ratings.recommended", issues};
    const RatingScope absolute = {"ratings.absolute_maximum", issues};
    check_rating_list(&r->recommended, &recommended);
    check_rating_list(&r->absolute_maximum, &absolute);
    for (size_t i = 0U; i < r->recommended.count; ++i) {
        const CpPartRating *use = &r->recommended.items[i];
        for (size_t k = 0U; k < r->absolute_maximum.count; ++k) {
            check_rating_pair(use, &r->absolute_maximum.items[k],
                              &recommended);
        }
    }
}

void cp_part_record_check(const CpPartRecord *record, CpPartIssues *issues)
{
    if (record == NULL || issues == NULL) {
        return;
    }
    check_numbers(record, issues);
    for (size_t i = 0U; i < record->pin_count; ++i) {
        check_no_connect(&record->pins[i], issues);
    }
    check_polarity(record, issues);
    check_units(record, issues);
    check_names(record, issues);
    check_numbering(record, issues);
    check_alternates(record, issues);
    check_ratings(record, issues);
}
