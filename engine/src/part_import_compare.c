#include "part_import.h"
#include "text.h"

/* Comparison of the converted part with a completed record. The record is
 * never changed. Each difference is a conflict for a reviewer. The record agrees
 * only when nothing in it stays without a comparison. */

static void differs(CpImportFindings *findings, const char *code,
                    const char *subject, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_import_note(findings, CP_IMPORT_FINDING_CONFLICT, code, subject, message);
}

/* Names of pins */

static bool plain(char c)
{
    return (bool)((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')
                  || (c >= 'A' && c <= 'Z'));
}

static bool digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static char small(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

/* True for a separator between two letters or digits. A sign at the end of a
 * name, such as IN1-, is not a separator. */
static bool joint(const char *text, size_t at)
{
    char c = text[at];
    return (bool)(at > 0U && (c == '_' || c == '-' || c == '/' || c == ' ')
                  && plain(text[at - 1U]) && plain(text[at + 1U]));
}

/* Between two digits a separator is a part of the name: P1_1 is not P11. */
static bool needed(const char *text, size_t at)
{
    return (bool)(joint(text, at) && digit(text[at - 1U])
                  && digit(text[at + 1U]));
}

size_t cp_import_match_name(const char *text, const char *word)
{
    size_t i = 0U;
    size_t k = 0U;
    if (text == NULL || word == NULL) {
        return 0U;
    }
    while (word[k] != '\0') {
        bool left = joint(text, i);
        bool right = joint(word, k);
        if (left != right && (needed(text, i) || needed(word, k))) {
            return 0U;
        }
        if (!left && !right && small(text[i]) != small(word[k])) {
            return 0U;
        }
        i += left || !right ? 1U : 0U;
        k += right || !left ? 1U : 0U;
    }
    return text[i] == '\0' || joint(text, i) ? i : 0U;
}

bool cp_import_same_name(const char *left, const char *right)
{
    size_t used = cp_import_match_name(left, right);
    return (bool)(used > 0U && left[used] == '\0');
}

bool cp_import_type_covers(CpPinType stated, CpPinType exact)
{
    if (stated == CP_PIN_INPUT) {
        return (bool)(exact == CP_PIN_POWER_IN);
    }
    return (bool)(stated == CP_PIN_OUTPUT
                  && (exact == CP_PIN_POWER_OUT || exact == CP_PIN_TRI_STATE
                      || exact == CP_PIN_OPEN_COLLECTOR
                      || exact == CP_PIN_OPEN_EMITTER));
}

/* Names of packages */

enum {
    PACKAGE_WORDS = 64,
    PACKAGE_SIZES = 32,
    SIZE_DIGITS = 6,
    MICRO_ONE = 1000000,
    /* Half of a thousandth of an inch in millionths of a millimetre. */
    INCH_TOLERANCE = 12700
};

typedef struct {
    const char *text;
    size_t len;
    size_t item;
} Word;

/* A size in millionths of a millimetre. */
typedef struct {
    int64_t micro;
    bool pitch;
    bool inch;
    char side; /* w, l or h for a stated width, length or height, or 0 */
} Size;

/* The items of a list are the names of one package. Its sizes belong to all
 * items. full tells that the text has more parts than the storage. */
typedef struct {
    Word words[PACKAGE_WORDS];
    Size sizes[PACKAGE_SIZES];
    size_t word_count;
    size_t size_count;
    size_t items;
    bool full;
} Package;

/* A byte of a character that is not ASCII is a part of a word. */
static bool letter(char c)
{
    return (bool)((plain(c) && !digit(c)) || (unsigned char)c >= 0x80U);
}

static size_t blanks(const char *text, size_t at)
{
    while (text[at] == ' ' || text[at] == '\t') {
        at++;
    }
    return at;
}

/* Return the length of the word at text without regard to case, or 0. The word
 * must end there. */
static size_t word_is(const char *text, const char *word)
{
    size_t i = 0U;
    while (word[i] != '\0' && small(text[i]) == word[i]) {
        i++;
    }
    return word[i] == '\0' && !letter(text[i]) ? i : 0U;
}

/* Return the length of a times sign before the next number, or 0. */
static size_t times(const char *text)
{
    size_t at = blanks(text, 0U);
    if (small(text[at]) == 'x') {
        at++;
    } else if (text[at] == '\xC3' && text[at + 1U] == '\x97') {
        at += 2U;
    } else {
        return 0U;
    }
    at = blanks(text, at);
    return digit(text[at]) ? at : 0U;
}

/* Read digits with an optional fraction. Return the length. More digits than
 * the storage permits give the value -1. */
static size_t read_decimal(const char *text, int64_t *micro, bool *fraction)
{
    int64_t scale = (int64_t)MICRO_ONE;
    size_t at = 0U;
    size_t digits = 0U;
    *micro = 0;
    while (digit(text[at])) {
        digits++;
        *micro = digits <= (size_t)SIZE_DIGITS
            ? *micro * 10 + (int64_t)(text[at] - '0') : 0;
        at++;
    }
    bool exact = (bool)(digits <= (size_t)SIZE_DIGITS);
    *micro *= (int64_t)MICRO_ONE;
    *fraction = (bool)(text[at] == '.' && digit(text[at + 1U]));
    at += *fraction ? 1U : 0U;
    while (*fraction && digit(text[at])) {
        scale /= 10;
        exact = (bool)(exact && (scale > 0 || text[at] == '0'));
        *micro += scale * (int64_t)(text[at] - '0');
        at++;
    }
    *micro = exact ? *micro : -1;
    return at;
}

/* Return the length of a unit of length after blanks, or 0. */
static size_t read_length_unit(const char *text, bool *inch)
{
    static const char *const names[] = {"mm", "inch", "in"};
    size_t at = blanks(text, 0U);
    *inch = false;
    if (text[at] == '"') {
        *inch = true;
        return at + 1U;
    }
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        size_t used = word_is(&text[at], names[i]);
        if (used == 0U && i == 0U && small(text[at]) == 'm'
            && small(text[at + 1U]) == 'm' && times(&text[at + 2U]) > 0U) {
            used = 2U; /* 3mmx3mm */
        }
        if (used > 0U) {
            *inch = (bool)(i > 0U);
            return at + used;
        }
    }
    return 0U;
}

static void add_size(Package *name, const Size *size)
{
    if (name->size_count >= (size_t)PACKAGE_SIZES) {
        name->full = true;
        return;
    }
    name->sizes[name->size_count] = *size;
    name->size_count++;
}

/* Return the length of a word that only says what a size is, or 0. */
static size_t size_word(const char *text)
{
    static const char *const names[] = {"pitch", "width", "length", "height",
                                        "body"};
    size_t used = 0U;
    for (size_t i = 0U; i < sizeof names / sizeof names[0] && used == 0U; ++i) {
        used = word_is(text, names[i]);
    }
    return used;
}

/* Skip these words after a size and keep what they say. Return the new
 * position. */
static size_t skip_size_words(const char *text, size_t at, bool *pitch,
                              char *side)
{
    size_t start = blanks(text, at);
    size_t used = size_word(&text[start]);
    while (used > 0U) {
        char first = small(text[start]);
        *pitch = (bool)(*pitch || first == 'p');
        if (first != 'p' && first != 'b') {
            *side = first;
        }
        at = start + used;
        start = blanks(text, at);
        used = size_word(&text[start]);
    }
    return at;
}

/* Give the sizes of one group its unit and words. A width or a length belongs
 * only to a single size. */
static void finish_sizes(Package *name, size_t first, const Size *group)
{
    bool single = (bool)(first + 1U == name->size_count);
    for (size_t i = first; i < name->size_count; ++i) {
        Size *size = &name->sizes[i];
        size->pitch = group->pitch;
        if (single) {
            size->side = group->side;
        }
        size->inch = group->inch;
        if (size->inch && size->micro >= 0) {
            size->micro = size->micro * 254 / 10;
        }
    }
}

/* Read a size such as 3.90mm, 0.154" or 3 x 3 mm. A number without a fraction,
 * a unit and a times sign is a part of the name. Return the length, or 0. */
static size_t read_sizes(const char *text, bool pitch, Package *name)
{
    size_t at = 0U;
    size_t first = name->size_count;
    size_t next = 0U;
    Size group = {0, pitch, false, '\0'};
    for (size_t i = 0U; i <= (size_t)PACKAGE_SIZES && (i == 0U || next > 0U);
         ++i) {
        Size size = {0, pitch, false, '\0'};
        bool inch = false;
        bool fraction = false;
        at += next;
        size_t end = at + read_decimal(&text[at], &size.micro, &fraction);
        size_t unit = read_length_unit(&text[end], &inch);
        end += unit;
        group.inch = (bool)(group.inch || inch);
        size_t more = times(&text[end]);
        if (i == 0U && !fraction && unit == 0U && more == 0U) {
            return 0U;
        }
        add_size(name, &size);
        name->full = (bool)(name->full || size.micro < 0);
        at = end;
        next = more;
    }
    at = skip_size_words(text, at, &group.pitch, &group.side);
    finish_sizes(name, first, &group);
    name->full = (bool)(name->full || next > 0U);
    return at;
}

/* Read a group of letters or of digits. */
static size_t read_word(const char *text, Package *name)
{
    size_t len = 0U;
    while (digit(text[0]) ? digit(text[len]) : letter(text[len])) {
        len++;
    }
    if (len > 0U && name->word_count >= (size_t)PACKAGE_WORDS) {
        name->full = true;
    } else if (len > 0U) {
        const Word word = {text, len, name->items};
        name->words[name->word_count] = word;
        name->word_count++;
    }
    return len > 0U ? len : 1U;
}

static bool size_equal(const Size *left, const Size *right)
{
    int64_t limit = left->inch != right->inch ? (int64_t)INCH_TOLERANCE : 0;
    int64_t gap = left->micro - right->micro;
    return (bool)(left->pitch == right->pitch && left->micro >= 0
                  && right->micro >= 0 && gap <= limit && gap >= -limit);
}

/* True when two equal sizes can belong to the same side of the package. */
static bool same_side(const Size *left, const Size *right)
{
    return (bool)(left->side == '\0' || right->side == '\0'
                  || left->side == right->side);
}

/* True when the name states a size in inches again in millimetres. The words
 * of the first statement then belong to the second one. */
static bool restated(Package *name, const Size *size)
{
    size_t k = 0U;
    while (k < name->size_count
           && (name->sizes[k].inch || !size_equal(size, &name->sizes[k])
               || !same_side(size, &name->sizes[k]))) {
        k++;
    }
    if (!size->inch || k == name->size_count) {
        return false;
    }
    if (name->sizes[k].side == '\0') {
        name->sizes[k].side = size->side;
    }
    return true;
}

static void drop_inches(Package *name)
{
    size_t kept = 0U;
    for (size_t i = 0U; i < name->size_count; ++i) {
        const Size size = name->sizes[i];
        if (!restated(name, &size)) {
            name->sizes[kept] = size;
            kept++;
        }
    }
    name->size_count = kept;
}

static void read_package(const char *text, Package *name)
{
    cp_zero_bytes(name, sizeof *name);
    size_t at = 0U;
    while (text[at] != '\0') {
        size_t used = 0U;
        bool after = (bool)(at > 0U && (plain(text[at - 1U])
                                        || letter(text[at - 1U])));
        if (text[at] == ',') {
            name->items++;
            used = 1U;
        } else if (digit(text[at])) {
            used = read_sizes(&text[at], false, name);
        } else if (small(text[at]) == 'p' && !after && digit(text[at + 1U])) {
            /* P0.65 is a pitch. */
            used = read_sizes(&text[at + 1U], true, name);
            used += used > 0U ? 1U : 0U;
        }
        at += used > 0U ? used : read_word(&text[at], name);
    }
    name->items++;
    drop_inches(name);
}

static bool word_equal(const Word *left, const Word *right)
{
    size_t i = 0U;
    while (i < left->len && left->len == right->len
           && small(left->text[i]) == small(right->text[i])) {
        i++;
    }
    return (bool)(i == left->len && left->len == right->len);
}

/* Count the words of one item, or only the words that are equal to word. */
static size_t count_words(const Package *name, size_t item, const Word *word)
{
    size_t count = 0U;
    for (size_t i = 0U; i < name->word_count; ++i) {
        const Word *own = &name->words[i];
        count += own->item == item && (word == NULL || word_equal(own, word))
            ? 1U : 0U;
    }
    return count;
}

typedef struct {
    const Package *left;
    const Package *right;
} Pair;

/* True when both items have the same words the same number of times. */
static bool same_item(const Pair *pair, size_t one, size_t two) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool same = (bool)(count_words(pair->left, one, NULL)
                       == count_words(pair->right, two, NULL));
    for (size_t i = 0U; i < pair->left->word_count && same; ++i) {
        const Word *word = &pair->left->words[i];
        same = (bool)(word->item != one
                      || count_words(pair->left, one, word)
                          == count_words(pair->right, two, word));
    }
    return same;
}

/* Count the items of the left name that the right name has or does not have. */
static void count_items(const Pair *pair, size_t *shared, size_t *extra) // NOLINT(bugprone-easily-swappable-parameters)
{
    *shared = 0U;
    *extra = 0U;
    for (size_t i = 0U; i < pair->left->items; ++i) {
        bool found = false;
        if (count_words(pair->left, i, NULL) == 0U) {
            continue;
        }
        for (size_t k = 0U; k < pair->right->items && !found; ++k) {
            found = same_item(pair, i, k);
        }
        *shared += found ? 1U : 0U;
        *extra += found ? 0U : 1U;
    }
}

static size_t count_sizes(const Package *name, bool pitch, const Size *size)
{
    size_t count = 0U;
    for (size_t i = 0U; i < name->size_count; ++i) {
        const Size *own = &name->sizes[i];
        count += own->pitch == pitch && (size == NULL || size_equal(own, size))
            ? 1U : 0U;
    }
    return count;
}

/* True when each size of the left name has an equal size for the same side in
 * the right name. */
static bool same_sides(const Pair *pair, bool pitch)
{
    bool same = true;
    for (size_t i = 0U; i < pair->left->size_count && same; ++i) {
        bool found = (bool)(pair->left->sizes[i].pitch != pitch);
        for (size_t k = 0U; k < pair->right->size_count && !found; ++k) {
            found = (bool)(size_equal(&pair->left->sizes[i],
                                      &pair->right->sizes[k])
                           && same_side(&pair->left->sizes[i],
                                        &pair->right->sizes[k]));
        }
        same = found;
    }
    return same;
}

/* Compare the body sizes or the pitch of both names. */
static CpPackageMatch match_sizes(const Pair *pair, bool pitch)
{
    size_t one = count_sizes(pair->left, pitch, NULL);
    size_t two = count_sizes(pair->right, pitch, NULL);
    if (one == 0U || two == 0U) {
        return one == two ? CP_PACKAGE_SAME : CP_PACKAGE_PARTIAL;
    }
    bool same = (bool)(one == two);
    for (size_t i = 0U; i < pair->left->size_count && same; ++i) {
        const Size *size = &pair->left->sizes[i];
        same = (bool)(size->pitch != pitch
                      || count_sizes(pair->left, pitch, size)
                          == count_sizes(pair->right, pitch, size));
    }
    const Pair turned = {pair->right, pair->left};
    same = (bool)(same && same_sides(pair, pitch)
                  && same_sides(&turned, pitch));
    return same ? CP_PACKAGE_SAME : CP_PACKAGE_DIFFERS;
}

CpPackageMatch cp_import_match_package(const char *left, const char *right)
{
    Package one;
    Package two;
    if (left == NULL || right == NULL) {
        return CP_PACKAGE_DIFFERS;
    }
    if (cp_text_is(left, right)) {
        return CP_PACKAGE_SAME;
    }
    read_package(left, &one);
    read_package(right, &two);
    const Pair pair = {&one, &two};
    const Pair turned = {&two, &one};
    size_t shared = 0U;
    size_t extra = 0U;
    size_t other = 0U;
    count_items(&turned, &shared, &other);
    count_items(&pair, &shared, &extra);
    CpPackageMatch body = match_sizes(&pair, false);
    CpPackageMatch pitch = match_sizes(&pair, true);
    if (one.full || two.full || shared == 0U || (extra > 0U && other > 0U)
        || body == CP_PACKAGE_DIFFERS || pitch == CP_PACKAGE_DIFFERS) {
        return CP_PACKAGE_DIFFERS;
    }
    return extra + other == 0U && body == CP_PACKAGE_SAME
            && pitch == CP_PACKAGE_SAME
        ? CP_PACKAGE_SAME : CP_PACKAGE_PARTIAL;
}

/* Comparison with a completed record */

static const CpPartPin *record_pin(const CpPartRecord *record,
                                   const char *number)
{
    for (size_t i = 0U; i < record->pin_count; ++i) {
        if (cp_text_is(record->pins[i].number, number)) {
            return &record->pins[i];
        }
    }
    return NULL;
}

static bool part_has_pin(const CpImportPins *pins, const char *number) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        if (cp_text_is(pins->items[i].number, number)) {
            return true;
        }
    }
    return false;
}

static bool power_type(CpPinType type)
{
    return (bool)(type == CP_PIN_POWER_IN || type == CP_PIN_POWER_OUT);
}

/* A supply word agrees with no signal type, but it does not confirm a power
 * type. A passive pin of the record can be a supply pin. */
static bool other_type(const CpImportPin *pin, const CpPartPin *known)
{
    if (pin->supply) {
        return (bool)(!power_type(known->type)
                      && known->type != CP_PIN_PASSIVE
                      && known->type != CP_PIN_TYPE_NONE);
    }
    return (bool)(pin->type != CP_PIN_TYPE_NONE && pin->type != known->type);
}

/* Return true when the row of the response is usable. Each usable member is
 * compared, also when another member is not usable. */
static bool compare_pin(const CpImportPin *pin, const CpPartRecord *record,
                        CpImportComparison *out, CpImportFindings *findings)
{
    const CpPartPin *known = record_pin(record, pin->number);
    bool usable = (bool)(pin->number[0] != '\0' && pin->function[0] != '\0'
                         && pin->type != CP_PIN_TYPE_NONE);
    if (pin->number[0] == '\0') {
        return false;
    }
    if (known == NULL) {
        differs(findings, "reviewed_pin_differs", pin->number,
                "The reviewed record does not have this pin.");
    } else if (pin->function[0] != '\0'
               && !cp_part_pin_accepts(known, pin->function)) {
        differs(findings, "reviewed_pin_differs", pin->number,
                "The reviewed record gives this pin another function.");
    } else if (other_type(pin, known)) {
        differs(findings, "reviewed_pin_differs", pin->number,
                "The reviewed record gives this pin another electrical type.");
    } else {
        out->pins += usable ? 1U : 0U;
    }
    return usable;
}

static void compare_pins(const CpImportPins *pins, const CpPartRecord *record,
                         CpImportComparison *out, CpImportFindings *findings)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        out->not_compared += compare_pin(&pins->items[i], record, out, findings)
            ? 0U : 1U;
    }
    if (pins->count == 0U) {
        out->not_compared += record->pin_count;
        return;
    }
    for (size_t i = 0U; i < record->pin_count; ++i) {
        const char *number = record->pins[i].number;
        if (!part_has_pin(pins, number)) {
            differs(findings, "reviewed_pin_differs", number,
                    "Only the reviewed record has this pin.");
        }
    }
}

/* Compare as the record check does: without the case of ASCII letters. */
static bool same_words(const char *left, const char *right)
{
    size_t i = 0U;
    while (left[i] != '\0' && small(left[i]) == small(right[i])) {
        i++;
    }
    return (bool)(left[i] == '\0' && right[i] == '\0');
}

static bool same_limit(bool has, int64_t value, CpUnit unit, bool known, // NOLINT(bugprone-easily-swappable-parameters)
                       const CpQuantity *limit)
{
    const CpQuantity stated = {value, unit};
    int order = 1;
    if (has != known) {
        return false;
    }
    return (bool)(!has || (cp_quantity_compare(&stated, limit, &order)
                           && order == 0));
}

static bool same_rating(const CpImportRating *stated, const CpPartRating *known)
{
    return (bool)(same_limit(stated->has_min, stated->min, stated->unit,
                             known->has_min, &known->min)
                  && same_limit(stated->has_max, stated->max, stated->unit,
                                known->has_max, &known->max));
}

typedef enum {
    MATCH_NONE = 0,
    MATCH_PARAMETER = 1,
    MATCH_CONDITION = 2
} RatingMatch;

static RatingMatch rating_match(const CpImportRating *stated,
                                const CpPartRating *known)
{
    if (stated->parameter[0] == '\0'
        || !same_words(stated->parameter, known->parameter)) {
        return MATCH_NONE;
    }
    return stated->conditions[0] != '\0'
            && same_words(stated->conditions, known->conditions)
        ? MATCH_CONDITION : MATCH_PARAMETER;
}

static bool has_limit(const CpImportRating *stated)
{
    return (bool)(stated->has_min || stated->has_max);
}

/* True when a usable row has the parameter and the condition of the record. */
static bool rating_compared(const CpImportRatings *stated,
                            const CpPartRating *known)
{
    for (size_t i = 0U; i < stated->count; ++i) {
        const CpImportRating *row = &stated->items[i];
        if (has_limit(row) && rating_match(row, known) == MATCH_CONDITION) {
            return true;
        }
    }
    return false;
}

typedef struct {
    bool named; /* The record has the parameter and the condition. */
    bool equal; /* One of these statements has the same limits. */
    bool open;  /* One of these statements has no other usable row. */
} RatingResult;

/* A row without a condition can belong to each statement of its parameter. */
static RatingResult find_rating(const CpImportRatings *rows,
                                const CpImportRating *row,
                                const CpPartRatings *known)
{
    RatingResult result = {false, false, false};
    bool any = (bool)(row->conditions[0] == '\0');
    for (size_t i = 0U; i < known->count; ++i) {
        const CpPartRating *item = &known->items[i];
        RatingMatch match = rating_match(row, item);
        if (match == MATCH_CONDITION || (any && match != MATCH_NONE)) {
            result.named = true;
            result.equal = (bool)(result.equal || same_rating(row, item));
            result.open = (bool)(result.open || !rating_compared(rows, item));
        }
    }
    return result;
}

/* A row without a condition cannot confirm a limit, because the limit can
 * belong to another condition. It can only show that no limit agrees. */
static void compare_rating(const CpImportRatings *rows,
                           const CpImportRating *row,
                           const CpPartRatings *known, CpImportComparison *out,
                           CpImportFindings *findings)
{
    const RatingResult result = find_rating(rows, row, known);
    bool usable = (bool)(row->parameter[0] != '\0' && has_limit(row));
    if (usable && !result.equal) {
        differs(findings, "reviewed_rating_differs", row->parameter,
                result.named
                    ? "The reviewed record gives other limits for this parameter."
                    : "The reviewed record does not have this parameter and condition.");
    } else if (usable && row->conditions[0] != '\0') {
        out->ratings++;
    } else {
        /* An open statement of the record is counted there. */
        out->not_compared += result.open ? 0U : 1U;
    }
}

static void compare_ratings(const CpImportRatings *stated,
                            const CpPartRatings *known, CpImportComparison *out,
                            CpImportFindings *findings)
{
    for (size_t i = 0U; i < stated->count; ++i) {
        compare_rating(stated, &stated->items[i], known, out, findings);
    }
    for (size_t i = 0U; i < known->count; ++i) {
        out->not_compared += rating_compared(stated, &known->items[i]) ? 0U : 1U;
    }
}

static void notice(CpImportFindings *findings, const char *code,
                   const char *subject, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_import_note(findings, CP_IMPORT_FINDING_NOTICE, code, subject, message);
}

/* The record does not say which side of the body is the length. */
static bool same_body(const int64_t left[2], const int64_t right[2],
                      CpImportFindings *findings)
{
    if (left[0] == right[0] && left[1] == right[1]) {
        return true;
    }
    if (left[0] != right[1] || left[1] != right[0]) {
        return false;
    }
    notice(findings, "reviewed_body_turned", "body_mm",
           "The reviewed record has the same two sides of the body in the other order.");
    return true;
}

/* A package can count its leads without the exposed pads. */
static bool same_leads(unsigned leads, const CpPartRecord *record,
                       CpImportFindings *findings)
{
    unsigned pads = 0U;
    for (size_t i = 0U; i < record->pin_count; ++i) {
        pads += record->pins[i].exposed_pad ? 1U : 0U;
    }
    if (leads == record->package.terminals) {
        return true;
    }
    if (leads + pads != record->package.terminals) {
        return false;
    }
    notice(findings, "reviewed_leads_without_pads", "terminal_count",
           "The lead count agrees with the reviewed record only without its exposed pads.");
    return true;
}

typedef struct {
    const char *name;
    const char *message;
    bool known;
    bool stated;
    bool same;
} PackageItem;

static void compare_package(const CpImportPackage *stated,
                            const CpPartRecord *record,
                            CpImportComparison *out, CpImportFindings *findings)
{
    const CpPartPackage *known = &record->package;
    CpPackageMatch match = cp_import_match_package(stated->name, known->name);
    const PackageItem items[] = {
        {"name", "The reviewed record gives another package name.", true,
         (bool)(stated->name[0] != '\0'), (bool)(match != CP_PACKAGE_DIFFERS)},
        {"terminal_count", "The reviewed record gives another terminal count.",
         true, stated->has_leads,
         (bool)(!stated->has_leads
                || same_leads(stated->leads, record, findings))},
        {"pitch_mm", "The reviewed record gives another pitch.",
         known->has_pitch, stated->has_pitch,
         (bool)(stated->pitch == known->pitch)},
        {"body_mm", "The reviewed record gives another body size.",
         known->has_body, stated->has_body,
         (bool)(!stated->has_body || !known->has_body
                || same_body(stated->body, known->body, findings))}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        if (!items[i].known) {
            continue;
        }
        if (!items[i].stated) {
            out->not_compared++;
        } else if (!items[i].same) {
            differs(findings, "reviewed_package_differs", items[i].name,
                    items[i].message);
        }
    }
    if (match == CP_PACKAGE_PARTIAL) {
        out->not_compared++;
        notice(findings, "reviewed_package_partial", "name",
               "Only one of the two package names states a size or an item of its list.");
    }
}

static void compare_document(const CpImportStatement *statement,
                             const CpPartRecord *record,
                             CpImportComparison *out, CpImportFindings *findings)
{
    bool revision = (bool)(statement->revision[0] != '\0');
    bool hash = (bool)(statement->sha256[0] != '\0');
    out->document = (bool)(revision && hash);
    out->not_compared += (revision ? 0U : 1U) + (hash ? 0U : 1U);
    if (revision && !cp_text_is(statement->revision, record->source_revision)) {
        differs(findings, "reviewed_document_differs", "revision",
                "The reviewed record uses another revision of the document.");
    }
    if (hash && !cp_text_is(statement->sha256, record->source_sha256)) {
        differs(findings, "reviewed_document_differs", "sha256",
                "The reviewed record uses another file of the document.");
    }
}

void cp_import_compare(const CpImportStatement *statement,
                       const CpImportPart *part, const CpPartRecord *record,
                       CpImportComparison *comparison, CpImportFindings *findings)
{
    if (statement == NULL || part == NULL || record == NULL
        || comparison == NULL || findings == NULL) {
        return;
    }
    size_t before = findings->conflicts;
    cp_zero_bytes(comparison, sizeof *comparison);
    if (!cp_copy(comparison->content_hash, sizeof comparison->content_hash,
                 record->content_hash)
        || !cp_text_is(statement->manufacturer, record->manufacturer)
        || !cp_text_is(statement->part_number, record->orderable_id)) {
        differs(findings, "reviewed_identity_differs", "part_number",
                "The reviewed record describes another part.");
    }
    compare_document(statement, record, comparison, findings);
    compare_pins(&part->pins, record, comparison, findings);
    compare_ratings(&part->recommended, &record->recommended, comparison,
                    findings);
    compare_ratings(&part->absolute_maximum, &record->absolute_maximum,
                    comparison, findings);
    compare_package(&part->package, record, comparison, findings);
    bool content = (bool)(comparison->pins > 0U
                          && comparison->not_compared == 0U);
    if (findings->conflicts > before) {
        comparison->status = CP_COMPARE_DIFFERS;
    } else {
        comparison->status = content ? CP_COMPARE_AGREES : CP_COMPARE_PARTIAL;
    }
}
