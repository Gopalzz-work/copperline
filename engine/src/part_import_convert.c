#include "part_import.h"
#include "requirements_internal.h"
#include "text.h"

/* Conversion of the kept supplier members. A value that is not usable stays
 * absent, and a finding names it. Nothing is guessed or completed. */

enum { MICRO = 1000000 };

typedef struct {
    const CpImportSource *source;
    CpImportFindings *findings;
    const char *section;
    const char *refused;
} Convert;

/* Return the place for a finding when all places are used: the last finding
 * that is not a conflict. Only a conflict takes such a place. */
static size_t replaced(const CpImportFindings *findings,
                       CpImportFindingKind kind)
{
    size_t at = findings->stored;
    while (kind == CP_IMPORT_FINDING_CONFLICT && at > 0U) {
        at--;
        if (findings->items[at].kind != CP_IMPORT_FINDING_CONFLICT) {
            return at;
        }
    }
    return findings->stored;
}

void cp_import_add(CpImportFindings *findings, const CpImportFinding *finding)
{
    findings->count++;
    findings->missing += finding->kind == CP_IMPORT_FINDING_MISSING ? 1U : 0U;
    findings->conflicts += finding->kind == CP_IMPORT_FINDING_CONFLICT ? 1U : 0U;
    if (findings->stored < (size_t)CP_IMPORT_MAX_FINDINGS) {
        findings->items[findings->stored] = *finding;
        findings->stored++;
        return;
    }
    size_t at = replaced(findings, finding->kind);
    if (at < findings->stored) {
        findings->items[at] = *finding;
    }
}

void cp_import_note(CpImportFindings *findings, CpImportFindingKind kind,
                     const char *code, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *message)
{
    CpImportFinding finding;
    cp_zero_bytes(&finding, sizeof finding);
    finding.kind = kind;
    finding.code = code;
    finding.message = message;
    CpText text;
    cp_text_init(&text, finding.subject, sizeof finding.subject);
    cp_text_add(&text, subject);
    cp_import_add(findings, &finding);
}

/* Note a finding about one row of the current section. */
static void note_row(const Convert *c, CpImportFindingKind kind, const char *code, // NOLINT(bugprone-easily-swappable-parameters)
                     size_t row, const char *message)
{
    char subject[CP_PART_NAME_CAP];
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, c->section);
    cp_text_char(&text, '[');
    cp_text_uint(&text, (unsigned long long)row);
    cp_text_char(&text, ']');
    cp_import_note(c->findings, kind, code, subject, message);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static const CpJsonNode *typed(const CpJsonTree *tree, int node,
                               CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(tree, node);
    return found != NULL && found->kind == kind ? found : NULL;
}

static int next_of(const CpJsonTree *tree, int node)
{
    const CpJsonNode *found = cp_json_tree_node(tree, node);
    return found == NULL ? CP_JSON_TREE_NONE : found->next;
}

static void note_member(const Convert *c, const char *key)
{
    cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "member_unusable",
        key, "The member of the response does not have the documented form, so it was not read or not fully read.");
}

/* Return the array member of object. rows tells that each item must be an
 * object. An absent or null member is not a wrong form. */
static const CpJsonNode *array_of(const Convert *c, int object,
                                  const char *key, bool rows)
{
    const CpJsonTree *tree = c->source->tree;
    int node = cp_json_tree_member(tree, object, key);
    const CpJsonNode *found = cp_json_tree_node(tree, node);
    if (found == NULL || found->kind == CP_JSON_TOKEN_NULL) {
        return NULL;
    }
    if (found->kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        note_member(c, key);
        return NULL;
    }
    int row = found->first;
    for (size_t i = 0U; rows && i < found->count; ++i) {
        if (typed(tree, row, CP_JSON_TOKEN_OBJECT_BEGIN) == NULL) {
            note_member(c, key);
            break;
        }
        row = next_of(tree, row);
    }
    return found;
}

/* Evidence */

static void place_text(const CpImportPlace *place, CpText *text)
{
    cp_text_add(text, "Page ");
    cp_text_uint(text, (unsigned long long)place->page);
    if (place->table[0] != '\0') {
        cp_text_add(text, ", table ");
        cp_text_add(text, place->table);
    }
    cp_text_add(text, ", ");
    cp_text_add(text, cp_text_is(place->kind, "para") ? "paragraph"
                                                      : place->kind);
    cp_text_char(text, ' ');
    cp_text_add(text, place->id);
}

/* Find one identifier such as e37f47 or figure:228642. */
static bool locate_node(const Convert *c, int node, CpImportPlace *place)
{
    char id[CP_PART_NAME_CAP];
    const CpImportSource *s = c->source;
    if (!cp_import_text(s->tree, node, id, sizeof id) || id[0] == '\0') {
        return false;
    }
    size_t start = 0U;
    for (size_t i = 0U; id[i] != '\0'; ++i) {
        if (id[i] == ':') {
            start = i + 1U;
        }
    }
    return cp_import_locate(s->markdown, s->markdown_length, s->index,
                            &id[start], place);
}

static bool locate_source(const Convert *c, int source, CpImportPlace *place)
{
    static const char *const keys[] = {"row_uuid", "element_id",
                                       "table_uuid"};
    for (size_t i = 0U; i < sizeof keys / sizeof keys[0]; ++i) {
        if (locate_node(c, cp_json_tree_member(c->source->tree, source, keys[i]),
                        place)) {
            return true;
        }
    }
    return false;
}

/* The first element of an array member of object. */
static int first_of(const Convert *c, int object, const char *key)
{
    const CpJsonNode *array = array_of(c, object, key, false);
    return array == NULL ? CP_JSON_TREE_NONE : array->first;
}

static bool has_more(const Convert *c, int object, const char *key)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *array = typed(tree, cp_json_tree_member(tree, object, key),
                                    CP_JSON_TOKEN_ARRAY_BEGIN);
    return (bool)(array != NULL && array->count > 1U);
}

/* The evidence has only the first source of a list. */
static void note_more_sources(const Convert *c, const char *subject)
{
    cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE,
        "evidence_more_sources", subject,
        "The response names more than one source. The evidence uses the first one. Make sure that it shows this part.");
}

/* Pins */

typedef struct {
    const char *section;
    const char *number;
    const char *name;
    const char *type;
} PinKeys;

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool is_letter(char c)
{
    return (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'));
}

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

typedef struct {
    const char *word;
    CpPinType type;
} TypeWord;

static bool same_text(const char *left, const char *right)
{
    size_t i = 0U;
    while (left[i] != '\0' && lower(left[i]) == lower(right[i])) {
        i++;
    }
    return (bool)(left[i] == '\0' && right[i] == '\0');
}

/* Return the type of a word that has only one meaning. The words of a part
 * record are also words of the service. */
static CpPinType type_of(const char *text)
{
    static const TypeWord words[] = {
        {"i", CP_PIN_INPUT}, {"o", CP_PIN_OUTPUT},
        {"i/o", CP_PIN_BIDIRECTIONAL}, {"input/output", CP_PIN_BIDIRECTIONAL},
        {"nc", CP_PIN_NO_CONNECT}, {"no connect", CP_PIN_NO_CONNECT},
        {"not connected", CP_PIN_NO_CONNECT}};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (same_text(text, words[i].word)) {
            return words[i].type;
        }
    }
    for (int i = (int)CP_PIN_INPUT; i < (int)CP_PIN_TYPE_COUNT; ++i) {
        if (i != (int)CP_PIN_UNSPECIFIED
            && same_text(text, cp_pin_type_name((CpPinType)i))) {
            return (CpPinType)i;
        }
    }
    return CP_PIN_TYPE_NONE;
}

/* A supply word does not tell if the pin takes or gives power. The output of a
 * regulator has the same word as its input. */
static bool supply_word(const char *text)
{
    static const char *const words[] = {"power", "s", "supply", "p", "ground"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (same_text(text, words[i])) {
            return true;
        }
    }
    return false;
}

static void read_type(const Convert *c, int node, CpImportPin *pin, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t index)
{
    char type[CP_PART_NAME_CAP];
    bool usable = cp_import_text(c->source->tree, node, type, sizeof type);
    pin->type = usable ? type_of(type) : CP_PIN_TYPE_NONE;
    pin->supply = (bool)(usable && supply_word(type));
    if (pin->supply) {
        note_row(c, CP_IMPORT_FINDING_MISSING, "power_direction_unknown", index,
                 "The row says only that this is a supply pin. State from the manufacturer document if it takes or gives power.");
    } else if (pin->type == CP_PIN_TYPE_NONE) {
        note_row(c, CP_IMPORT_FINDING_MISSING, "pin_type_unknown", index,
                 "The row has no known electrical type.");
    }
}

/* One number such as 12, A1 or EP: letters and at most one group of digits. A
 * list or a range such as 5-8 or 1to4 is not one pin. */
static bool pin_number_ok(const char *text)
{
    size_t groups = 0U;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (is_digit(text[i])) {
            groups += i == 0U || !is_digit(text[i - 1U]) ? 1U : 0U;
        } else if (!is_letter(text[i])) {
            return false;
        }
    }
    return (bool)(text[0] != '\0' && groups <= 1U);
}

/* A person changed the row at the service. */
static bool edited_row(const CpJsonTree *tree, int row)
{
    char origin[CP_PART_NAME_CAP];
    const CpJsonNode *mark = cp_json_tree_node(tree,
        cp_json_tree_member(tree, row, "_edited"));
    bool user = (bool)(cp_import_text(tree,
        cp_json_tree_member(tree, row, "_origin"), origin, sizeof origin)
        && same_text(origin, "user"));
    return (bool)(user || (mark != NULL && mark->kind != CP_JSON_TOKEN_NULL
                           && mark->kind != CP_JSON_TOKEN_FALSE));
}

static const char edited_message[] =
    "A person changed this row at the service. The page of its evidence can show another value. Compare the row with the manufacturer document.";

/* The service marks a row that its scheme does not declare, and a row that a
 * person changed. */
static void note_status(const Convert *c, int row, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t index)
{
    const CpJsonTree *tree = c->source->tree;
    int node = cp_json_tree_member(tree, row, "_status");
    char status[CP_PART_NAME_CAP];
    if (!cp_import_text(tree, node, status, sizeof status)
        || (status[0] != '\0' && !cp_text_is(status, "canonical"))) {
        note_row(c, CP_IMPORT_FINDING_NOTICE, "row_not_canonical", index,
                 "The service did not map this row to its own scheme. Compare the row with the manufacturer document.");
    }
    if (edited_row(tree, row)) {
        note_row(c, CP_IMPORT_FINDING_NOTICE, "row_edited_by_hand", index,
                 edited_message);
    }
}

static void read_pin(const Convert *c, const PinKeys *keys, int row,
                     CpImportPin *pin, size_t index)
{
    const CpJsonTree *tree = c->source->tree;
    int number = cp_json_tree_member(tree, row, keys->number);
    if (!cp_import_text(tree, number, pin->number, sizeof pin->number)
        || !pin_number_ok(pin->number)) {
        pin->number[0] = '\0';
        note_row(c, CP_IMPORT_FINDING_MISSING, "pin_number_unusable", index,
                 "The row has no usable single pin number.");
    }
    int name = cp_json_tree_member(tree, row, keys->name);
    if (!cp_import_text(tree, name, pin->function, sizeof pin->function)
        || pin->function[0] == '\0') {
        pin->function[0] = '\0';
        note_row(c, CP_IMPORT_FINDING_MISSING, "pin_name_unusable", index,
                 "The row has no usable pin name.");
    }
    read_type(c, cp_json_tree_member(tree, row, keys->type), pin, index);
    note_status(c, row, index);
}

static void read_pins(Convert *c, const PinKeys *keys, int object,
                      CpImportPins *pins)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *node = array_of(c, object, keys->section, false);
    pins->count = 0U;
    c->section = keys->section;
    int row = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count; ++i) {
        if (pins->count >= (size_t)CP_PART_MAX_PINS) {
            c->refused = "limit_pins";
            return;
        }
        CpImportPin *pin = &pins->items[pins->count];
        cp_zero_bytes(pin, sizeof *pin);
        pin->row = row;
        read_pin(c, keys, row, pin, i);
        pins->count++;
        row = next_of(tree, row);
    }
}

static const CpImportPin *find_pin(const CpImportPins *pins,
                                   const char *number)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        if (number[0] != '\0' && cp_text_is(pins->items[i].number, number)) {
            return &pins->items[i];
        }
    }
    return NULL;
}

static void pin_conflict(CpImportFindings *findings, const CpImportPin *pin,
                         const char *message)
{
    cp_import_note(findings, CP_IMPORT_FINDING_CONFLICT, "pin_table_conflict",
                    pin->number, message);
}

/* The record check finds a repeated number only in the pins of the draft. */
static void repeated_pins(CpImportFindings *findings, const CpImportPins *pins)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        if (find_pin(pins, pins->items[i].number) != &pins->items[i]
            && pins->items[i].number[0] != '\0') {
            pin_conflict(findings, &pins->items[i],
                         "The pinout has this pin more than one time.");
        }
    }
}

typedef enum {
    NAME_DIFFERS = 0,
    NAME_EXACT = 1,
    NAME_SPELLED = 2,
    NAME_NUMBERED = 3,
    NAME_FUNCTION = 4
} NameMatch;

/* Pins that agree in the same way. first is the number of the first one. */
typedef struct {
    size_t count;
    char first[CP_PART_NUMBER_CAP];
} PinGroup;

typedef struct {
    const Convert *c;
    const CpImportPins *table;
    const CpImportPins *pinout;
    PinGroup spelled;
    PinGroup functions;
} PinTables;

/* True when text has only digits after an optional separator. */
static bool only_number(const char *text)
{
    size_t start = text[0] == '_' || text[0] == '-' || text[0] == ' ' ? 1U : 0U;
    size_t i = start;
    while (is_digit(text[i])) {
        i++;
    }
    return (bool)(text[i] == '\0' && (i > start || start == 0U));
}

/* True for NC, NC2 and NC_2. */
static bool unconnected_name(const char *text)
{
    return (bool)(lower(text[0]) == 'n' && lower(text[1]) == 'c'
                  && only_number(&text[2]));
}

/* The names of two open pins say nothing about their function. */
static bool open_pins(const CpImportPin *pin, const CpImportPin *other)
{
    return (bool)(pin->type == CP_PIN_NO_CONNECT
                  && other->type == CP_PIN_NO_CONNECT
                  && unconnected_name(pin->function)
                  && unconnected_name(other->function));
}

/* Return the length of the longest function of the pinout at the start of
 * text, or 0. */
static size_t match_function(const Convert *c, const CpJsonNode *functions,
                             const char *text)
{
    const CpJsonTree *tree = c->source->tree;
    size_t best = 0U;
    int node = functions->first;
    for (size_t i = 0U; i < functions->count; ++i) {
        char name[CP_PART_NAME_CAP];
        size_t used = cp_import_text(tree, node, name, sizeof name)
            ? cp_import_match_name(text, name) : 0U;
        best = used > best ? used : best;
        node = next_of(tree, node);
    }
    return best;
}

/* True when the name is one function of the pinout or a list of them, such as
 * PA0-WKUP for the functions PA0 and WKUP. */
static bool names_functions(const Convert *c, const char *name, int row)
{
    const CpJsonNode *functions = array_of(c, row, "functions", false);
    size_t at = 0U;
    for (size_t i = 0U; functions != NULL && i < (size_t)CP_PART_NAME_CAP; ++i) {
        size_t used = match_function(c, functions, &name[at]);
        if (used == 0U) {
            return false;
        }
        at += used;
        if (name[at] == '\0') {
            return true;
        }
        at++;
    }
    return false;
}

/* True when one name is the other name with a number, such as VSS and VSS_1. */
static bool numbered(const char *left, const char *right)
{
    size_t used = cp_import_match_name(left, right);
    if (used > 0U) {
        return only_number(&left[used]);
    }
    used = cp_import_match_name(right, left);
    return (bool)(used > 0U && only_number(&right[used]));
}

/* The pinout gives names for a symbol. It changes separators, adds functions
 * and changes the number of a repeated supply or open pin. */
static NameMatch match_pin_name(const Convert *c, const CpImportPin *pin,
                                const CpImportPin *other)
{
    bool open = open_pins(pin, other);
    bool power = (bool)(other->type == CP_PIN_POWER_IN
                        || other->type == CP_PIN_POWER_OUT);
    bool number = numbered(pin->function, other->function);
    if (cp_text_is(pin->function, other->function)) {
        return NAME_EXACT;
    }
    if (cp_import_same_name(pin->function, other->function)) {
        return NAME_SPELLED;
    }
    if (open || (number && power && (pin->supply || pin->type == other->type))) {
        return NAME_NUMBERED;
    }
    if (names_functions(c, pin->function, other->row)) {
        return number ? NAME_NUMBERED : NAME_FUNCTION;
    }
    return NAME_DIFFERS;
}

/* True when another pin of the pin table has the name of the pinout pin. */
static bool table_has(const PinTables *tables, const CpImportPin *pin,
                      const CpImportPin *other)
{
    bool found = false;
    for (size_t i = 0U; i < tables->table->count && !found; ++i) {
        const CpImportPin *item = &tables->table->items[i];
        found = (bool)(!cp_text_is(item->number, pin->number)
                       && !cp_text_is(item->function, pin->function)
                       && cp_import_same_name(item->function,
                                              other->function));
    }
    return found;
}

/* True when another pin of the pinout has the name of the pin. The pin table
 * can give one name to both pins, such as GND. */
static bool pinout_has(const PinTables *tables, const CpImportPin *pin)
{
    bool found = false;
    for (size_t i = 0U; i < tables->pinout->count && !found; ++i) {
        const CpImportPin *item = &tables->pinout->items[i];
        if (!cp_text_is(item->number, pin->number)
            && cp_import_same_name(item->function, pin->function)) {
            const CpImportPin *own = find_pin(tables->table, item->number);
            found = (bool)(own == NULL
                           || !cp_text_is(own->function, pin->function));
        }
    }
    return found;
}

static void add_pin(PinGroup *group, const CpImportPin *pin)
{
    if (group->count == 0U) {
        (void)cp_copy(group->first, sizeof group->first, pin->number);
    }
    group->count++;
}

/* Write one notice for a group, such as "33 pins, first 2". */
static void note_group(const Convert *c, const PinGroup *group,
                       const char *code, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    char subject[CP_PART_NAME_CAP];
    CpText text;
    if (group->count == 0U) {
        return;
    }
    cp_text_init(&text, subject, sizeof subject);
    cp_text_uint(&text, (unsigned long long)group->count);
    cp_text_add(&text, group->count == 1U ? " pin, " : " pins, first ");
    cp_text_add(&text, group->first);
    cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE, code, subject,
                   message);
}

static void compare_names(PinTables *tables, const CpImportPin *pin,
                          const CpImportPin *other)
{
    CpImportFindings *findings = tables->c->findings;
    if (pin->function[0] == '\0' || other->function[0] == '\0') {
        return;
    }
    NameMatch match = match_pin_name(tables->c, pin, other);
    if (match == NAME_DIFFERS) {
        pin_conflict(findings, pin, "The pin table and the pinout give this pin different names.");
    } else if (match != NAME_EXACT && !open_pins(pin, other)
               && (table_has(tables, pin, other) || pinout_has(tables, pin))) {
        pin_conflict(findings, pin, "The name in one source is the name of another pin in the other source.");
    } else if (match == NAME_NUMBERED) {
        cp_import_note(findings, CP_IMPORT_FINDING_NOTICE,
            "pin_name_number_differs", pin->number,
            "The pin table and the pinout give the name of this pin another number at the end. The draft keeps the name of the pin table.");
    } else if (match == NAME_SPELLED) {
        add_pin(&tables->spelled, pin);
    } else if (match == NAME_FUNCTION) {
        add_pin(&tables->functions, pin);
    }
}

/* A supply word gives no direction, but the pin is not a signal. */
static void compare_supply(const Convert *c, const CpImportPin *pin, // NOLINT(bugprone-easily-swappable-parameters)
                           CpPinType type)
{
    if (type == CP_PIN_PASSIVE) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE,
            "supply_pin_passive", pin->number,
            "One source says that this is a supply pin, and the other source gives the type passive.");
    } else if (type != CP_PIN_TYPE_NONE && type != CP_PIN_POWER_IN
               && type != CP_PIN_POWER_OUT) {
        pin_conflict(c->findings, pin, "One source says that this is a supply pin, and the other source gives another type.");
    }
}

static void compare_types(const Convert *c, const CpImportPin *pin,
                          const CpImportPin *other)
{
    if (pin->supply || other->supply) {
        compare_supply(c, pin, pin->supply ? other->type : pin->type);
        return;
    }
    if (pin->type == CP_PIN_TYPE_NONE || other->type == CP_PIN_TYPE_NONE
        || pin->type == other->type) {
        return;
    }
    if (cp_import_type_covers(pin->type, other->type)
        || cp_import_type_covers(other->type, pin->type)) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE,
            "pin_type_less_exact", pin->number,
            "One source gives this pin a more exact type than the other source. The draft keeps the type of the pin table.");
        return;
    }
    pin_conflict(c->findings, pin, "The pin table and the pinout give this pin different types.");
}

/* Compare the pin table with the pinout of the same response. */
static void compare_tables(const Convert *c, const CpImportPins *table,
                           const CpImportPins *pinout)
{
    PinTables tables = {c, table, pinout, {0U, ""}, {0U, ""}};
    for (size_t i = 0U; i < table->count; ++i) {
        const CpImportPin *pin = &table->items[i];
        const CpImportPin *other = find_pin(pinout, pin->number);
        if (pin->number[0] == '\0') {
            continue;
        }
        if (other == NULL) {
            pin_conflict(c->findings, pin, "The pinout does not have this pin of the pin table.");
        } else {
            compare_names(&tables, pin, other);
            compare_types(c, pin, other);
        }
    }
    for (size_t i = 0U; i < pinout->count; ++i) {
        const CpImportPin *pin = &pinout->items[i];
        if (pin->number[0] != '\0' && find_pin(table, pin->number) == NULL) {
            pin_conflict(c->findings, pin, "The pin table does not have this pin of the pinout.");
        }
    }
    note_group(c, &tables.spelled, "pin_name_spelling",
        "The pin table and the pinout write these names with other separators or another case. The draft keeps the names of the pin table.");
    note_group(c, &tables.functions, "pin_name_from_functions",
        "The name in the pin table is only a part of the name in the pinout. The draft keeps the names of the pin table.");
}

typedef struct {
    CpImportPlace places[CP_IMPORT_MAX_TABLES];
    size_t count;
    bool complete;
} PinPlaces;

/* A row gives the evidence of its table. The text names each table once. */
static void keep_place(PinPlaces *all, const CpImportPlace *place)
{
    CpImportPlace item = *place;
    if (item.table[0] != '\0') {
        cp_zero_bytes(item.id, sizeof item.id);
        cp_zero_bytes(item.kind, sizeof item.kind);
        all->complete = (bool)(all->complete
            && cp_copy(item.id, sizeof item.id, place->table)
            && cp_copy(item.kind, sizeof item.kind, "table"));
        item.table[0] = '\0';
    }
    for (size_t i = 0U; i < all->count; ++i) {
        if (all->places[i].page == item.page
            && cp_text_is(all->places[i].id, item.id)) {
            return;
        }
    }
    if (all->count >= (size_t)CP_IMPORT_MAX_TABLES) {
        all->complete = false;
        return;
    }
    all->places[all->count] = item;
    all->count++;
}

/* The evidence covers the pin table only when each row has a place. */
static void pin_evidence(const Convert *c, int array, int common, // NOLINT(bugprone-easily-swappable-parameters)
                         CpImportPart *part)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *node = typed(tree, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    PinPlaces all;
    cp_zero_bytes(&all, sizeof all);
    all.complete = true;
    CpImportPlace shared;
    bool has_shared = locate_source(c, common, &shared);
    bool more = false;
    int row = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count; ++i) {
        CpImportPlace place;
        int source = cp_json_tree_member(tree, row, "_source");
        int sources = first_of(c, row, "sources");
        if (locate_source(c, source, &place)
            || locate_source(c, sources, &place)) {
            keep_place(&all, &place);
        } else if (has_shared) {
            keep_place(&all, &shared);
            more = (bool)(more || next_of(tree, common) >= 0);
        } else {
            all.complete = false;
        }
        more = (bool)(more || has_more(c, row, "sources"));
        row = next_of(tree, row);
    }
    if (more) {
        note_more_sources(c, c->section);
    }
    CpText text;
    cp_text_init(&text, part->pin_evidence, sizeof part->pin_evidence);
    for (size_t i = 0U; i < all.count; ++i) {
        cp_text_add(&text, i == 0U ? "" : "; ");
        place_text(&all.places[i], &text);
    }
    if (!all.complete || text.failed || all.count == 0U) {
        part->pin_evidence[0] = '\0';
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "evidence_unresolved",
            c->section,
            "The data sheet text does not give the page of each pin.");
    }
}

static void convert_pins(Convert *c, int params, CpImportPart *part)
{
    static const PinKeys table_keys = {"pin_table", "Pin Number", "Pin Name",
                                       "Pin Type"};
    static const PinKeys pinout_keys = {"pinout", "number", "name", "etype"};
    const CpJsonTree *tree = c->source->tree;
    int table = cp_json_tree_member(tree, params, "pin_table");
    int config = cp_json_tree_member(tree, 0, "cad_config");
    const CpJsonNode *kind = cp_json_tree_node(tree, config);
    int pinout = cp_json_tree_member(tree, config, "pinout");
    CpImportPins *other = c->source->other_pins;
    if (kind != NULL && kind->kind != CP_JSON_TOKEN_NULL
        && kind->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        note_member(c, "cad_config");
    }
    read_pins(c, &table_keys, params, &part->pins);
    if (part->pins.count > 0U && c->refused == NULL) {
        pin_evidence(c, table, first_of(c, params, "_pin_table_sources"), part);
        read_pins(c, &pinout_keys, config, other);
        if (other->count > 0U && c->refused == NULL) {
            repeated_pins(c->findings, other);
            compare_tables(c, &part->pins, other);
        }
        return;
    }
    if (c->refused == NULL) {
        read_pins(c, &pinout_keys, config, &part->pins);
    }
    if (part->pins.count > 0U && c->refused == NULL) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE, "pins_from_pinout",
            "pinout", "The response has no pin table. The names and types come from the pinout that the service made for a symbol. Compare each pin with the manufacturer document.");
        pin_evidence(c, pinout, CP_JSON_TREE_NONE, part);
    } else if (c->refused == NULL) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "pin_table_missing",
            "pin_table", "The response has no pin table and no pinout.");
    }
}

/* Ratings */

typedef struct {
    const char *from;
    const char *to;
} Spelling;

/* Add the first character of text in the spelling of a part record. Return
 * the number of bytes that it used. */
static size_t add_spelling(CpText *out, const char *text)
{
    static const Spelling spellings[] = {
        {"\xC2\xB0" "C", "degC"}, {"\xE2\x84\x83", "degC"},
        {"\xCE\xA9", "ohm"}, {"\xE2\x84\xA6", "ohm"}, {"Ohm", "ohm"},
        {"\xC2\xB5", "u"}, {"\xCE\xBC", "u"}};
    for (size_t k = 0U; k < sizeof spellings / sizeof spellings[0]; ++k) {
        const char *from = spellings[k].from;
        size_t used = 0U;
        while (from[used] != '\0' && text[used] == from[used]) {
            used++;
        }
        if (from[used] == '\0') {
            cp_text_add(out, spellings[k].to);
            return used;
        }
    }
    cp_text_char(out, text[0]);
    return 1U;
}

static bool parse_unit(const char *text, bool temperature, CpUnit *unit)
{
    char plain[CP_PART_NAME_CAP];
    CpText out;
    cp_text_init(&out, plain, sizeof plain);
    for (size_t i = 0U; text[i] != '\0';) {
        i += add_spelling(&out, &text[i]);
    }
    if (out.failed) {
        return false;
    }
    /* The service writes C for a temperature. C alone is also a charge. */
    return cp_unit_parse(temperature && cp_text_is(plain, "C") ? "degC" : plain,
                         unit);
}

static bool names_temperature(const char *text)
{
    const char word[] = "temperature";
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        size_t k = 0U;
        while (word[k] != '\0' && (text[i + k] == word[k]
                   || text[i + k] == (char)(word[k] - ('a' - 'A')))) {
            k++;
        }
        if (word[k] == '\0') {
            return true;
        }
    }
    return false;
}

typedef struct {
    bool stated;
    bool usable;
    int64_t micro;
} Number;

static Number read_number(const CpJsonTree *tree, int row, const char *key)
{
    Number number = {false, false, 0};
    char text[CP_PART_NAME_CAP];
    int node = cp_json_tree_member(tree, row, key);
    if (!cp_import_text(tree, node, text, sizeof text)) {
        number.stated = true;
        return number;
    }
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    number.stated = (bool)(length > 0U);
    number.usable = (bool)(length > 0U
        && cp_json_number_micro(text, length, &number.micro));
    return number;
}

static bool in_range(CpUnit unit, const Number *number)
{
    int64_t canonical = 0;
    const CpQuantity quantity = {number->micro, unit};
    return (bool)(!number->stated
                  || cp_quantity_canonical(&quantity, &canonical));
}

/* A partial limit would hide the other limit, so both stay absent. */
static void read_limits(const Convert *c, int row, CpImportRating *rating,
                        size_t index)
{
    const CpJsonTree *tree = c->source->tree;
    const Number min = read_number(tree, row, "min");
    const Number max = read_number(tree, row, "max");
    char unit[CP_PART_NAME_CAP];
    if (!cp_import_text(tree, cp_json_tree_member(tree, row, "unit"), unit,
                        sizeof unit)
        || !parse_unit(unit, names_temperature(rating->parameter),
                       &rating->unit)) {
        note_row(c, CP_IMPORT_FINDING_MISSING, "unit_unsupported", index,
                 "The unit is absent or is not a unit of a part record. The limits are left out.");
        return;
    }
    if (!min.stated && !max.stated) {
        note_row(c, CP_IMPORT_FINDING_MISSING, "typical_only", index,
                 "The row has only a typical value. It is not a limit.");
        return;
    }
    if ((min.stated && !min.usable) || (max.stated && !max.usable)
        || !in_range(rating->unit, &min) || !in_range(rating->unit, &max)) {
        note_row(c, CP_IMPORT_FINDING_MISSING, "number_not_plain", index,
                 "A limit is not one plain number. Both limits are left out.");
        return;
    }
    rating->has_min = min.stated;
    rating->min = min.micro;
    rating->has_max = max.stated;
    rating->max = max.micro;
}

/* Note the marks of the service about one row. */
static void note_marks(const Convert *c, int row, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t index)
{
    const CpJsonTree *tree = c->source->tree;
    char status[16];
    int check = cp_json_tree_member(tree, row, "_dk");
    if (cp_import_text(tree, cp_json_tree_member(tree, check, "status"),
                       status, sizeof status)
        && cp_text_is(status, "mismatch")) {
        note_row(c, CP_IMPORT_FINDING_NOTICE, "distributor_mismatch", index,
                 "A distributor gives another value. Compare the row with the manufacturer document.");
    }
    note_status(c, row, index);
}

static void read_rating(const Convert *c, int row, CpImportRating *rating,
                        size_t index)
{
    const CpJsonTree *tree = c->source->tree;
    if (!cp_import_text(tree, cp_json_tree_member(tree, row, "name"),
                        rating->parameter, sizeof rating->parameter)
        || rating->parameter[0] == '\0') {
        note_row(c, CP_IMPORT_FINDING_MISSING, "parameter_unusable", index,
                 "The row has no usable parameter name.");
    }
    if (!cp_import_text(tree, cp_json_tree_member(tree, row, "condition"),
                        rating->conditions, sizeof rating->conditions)) {
        note_row(c, CP_IMPORT_FINDING_MISSING, "condition_unusable", index,
                 "The condition of the row is not usable.");
    } else if (rating->conditions[0] == '\0') {
        note_row(c, CP_IMPORT_FINDING_MISSING, "condition_missing", index,
                 "The row does not state the condition of its limits.");
    }
    read_limits(c, row, rating, index);
    CpImportPlace place;
    CpText text;
    cp_text_init(&text, rating->evidence, sizeof rating->evidence);
    if (locate_source(c, cp_json_tree_member(tree, row, "_source"), &place)) {
        place_text(&place, &text);
    } else {
        note_row(c, CP_IMPORT_FINDING_MISSING, "evidence_unresolved", index,
                 "The data sheet text does not give the page of this row.");
    }
    note_marks(c, row, index);
}

/* The draft does not have a typical value. A row with only this value repeats
 * a row of the draft when parameter, condition and unit are the same. The
 * service has such a row for each variant of a part. */
static bool repeated_rating(const CpJsonTree *tree, int row, // NOLINT(bugprone-easily-swappable-parameters)
                            const CpImportRatings *ratings)
{
    char name[CP_PART_NAME_CAP];
    char condition[CP_PART_TEXT_CAP];
    char text[CP_PART_NAME_CAP];
    CpUnit unit = CP_UNIT_NONE;
    if (read_number(tree, row, "min").stated
        || read_number(tree, row, "max").stated
        || !cp_import_text(tree, cp_json_tree_member(tree, row, "name"), name,
                           sizeof name)
        || !cp_import_text(tree, cp_json_tree_member(tree, row, "condition"),
                           condition, sizeof condition)
        || !cp_import_text(tree, cp_json_tree_member(tree, row, "unit"), text,
                           sizeof text)
        || !parse_unit(text, names_temperature(name), &unit)) {
        return false;
    }
    for (size_t i = 0U; i < ratings->count && name[0] != '\0'; ++i) {
        const CpImportRating *kept = &ratings->items[i];
        if (!kept->has_min && !kept->has_max && kept->unit == unit
            && cp_text_is(kept->parameter, name)
            && cp_text_is(kept->conditions, condition)) {
            return true;
        }
    }
    return false;
}

static bool other_limit(bool has, bool known, const CpQuantity *left, // NOLINT(bugprone-easily-swappable-parameters)
                        const CpQuantity *right)
{
    int order = 0;
    return (bool)(has != known
                  || (has && (!cp_quantity_compare(left, right, &order)
                              || order != 0)));
}

/* Two rows with one parameter and no condition do not say why their limits
 * differ. The last row of ratings is compared with the rows before it. */
static void note_open_limits(const Convert *c, const CpImportRatings *ratings,
                             size_t index)
{
    const CpImportRating *row = &ratings->items[ratings->count - 1U];
    bool found = false;
    for (size_t i = 0U; i + 1U < ratings->count && !found; ++i) {
        const CpImportRating *item = &ratings->items[i];
        const CpQuantity low[2] = {{row->min, row->unit},
                                   {item->min, item->unit}};
        const CpQuantity high[2] = {{row->max, row->unit},
                                    {item->max, item->unit}};
        found = (bool)(row->parameter[0] != '\0'
            && row->conditions[0] == '\0' && item->conditions[0] == '\0'
            && (row->has_min || row->has_max)
            && (item->has_min || item->has_max)
            && same_text(row->parameter, item->parameter)
            && (other_limit(row->has_min, item->has_min, &low[0], &low[1])
                || other_limit(row->has_max, item->has_max, &high[0],
                               &high[1])));
    }
    if (found) {
        note_row(c, CP_IMPORT_FINDING_NOTICE, "limits_differ_without_condition",
                 index, "Another row has the same parameter with other limits, and neither row states a condition.");
    }
}

static void convert_ratings(Convert *c, int params, const char *key,
                            CpImportRatings *ratings)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *node = array_of(c, params, key, true);
    c->section = key;
    int row = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count
                        && c->refused == NULL; ++i) {
        if (!read_number(tree, row, "min").stated
            && !read_number(tree, row, "typ").stated
            && !read_number(tree, row, "max").stated) {
            ratings->empty_rows++;
        } else if (repeated_rating(tree, row, ratings)) {
            ratings->repeated_rows++;
            note_marks(c, row, i);
        } else if (ratings->count >= (size_t)CP_PART_MAX_RATINGS) {
            c->refused = "limit_ratings";
        } else {
            CpImportRating *rating = &ratings->items[ratings->count];
            cp_zero_bytes(rating, sizeof *rating);
            read_rating(c, row, rating, i);
            ratings->count++;
            note_open_limits(c, ratings, i);
        }
        row = next_of(tree, row);
    }
    if (ratings->repeated_rows > 0U) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE,
            "typical_rows_repeated", key,
            "More rows have only a typical value for the same parameter, condition and unit. The draft has the first of them.");
    }
    if (ratings->count == 0U && c->refused == NULL) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "ratings_missing", key,
                        "This section of the response gives no value. Another section can have one, but the import does not read it as a limit. See the notices section_not_read.");
    }
}

/* Package */

static bool same_member(const CpJsonTree *tree, int left, int right, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *key)
{
    char one[CP_PART_NAME_CAP];
    char two[CP_PART_NAME_CAP];
    bool usable = cp_import_text(tree, cp_json_tree_member(tree, left, key),
                                 one, sizeof one);
    bool other = cp_import_text(tree, cp_json_tree_member(tree, right, key),
                                two, sizeof two);
    return (bool)(usable == other && cp_text_is(one, two));
}

/* The service states if a person checked a dimension. */
static void note_review(const Convert *c, int row, const char *name)
{
    const CpJsonTree *tree = c->source->tree;
    char review[CP_PART_NAME_CAP];
    if (!cp_import_text(tree, cp_json_tree_member(tree, row, "review"), review,
                        sizeof review)
        || (!cp_text_is(review, "checked")
            && !cp_text_is(review, "confirmed"))) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE,
            "dimension_unchecked", name,
            "The service does not mark this dimension as checked. Compare it with the package drawing.");
    }
}

/* Two rows with one name must state the same value. */
static void compare_rows(const Convert *c, int first, int row, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *name)
{
    static const char *const keys[] = {"value", "nom", "unit"};
    const CpJsonTree *tree = c->source->tree;
    for (size_t i = 0U; i < sizeof keys / sizeof keys[0]; ++i) {
        if (!same_member(tree, first, row, keys[i])) {
            cp_import_note(c->findings, CP_IMPORT_FINDING_CONFLICT,
                "package_conflict", name,
                "The response gives this item of the package more than one time with different values.");
            return;
        }
    }
    if (!same_member(tree, first, row, "review")) {
        note_review(c, row, name);
    }
}

typedef struct {
    const CpJsonNode *rows;
    const char *key;
} Table;

static bool row_named(const CpJsonTree *tree, int row, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *name)
{
    char text[CP_PART_NAME_CAP];
    return (bool)(cp_import_text(tree, cp_json_tree_member(tree, row, key),
                                 text, sizeof text)
                  && cp_text_is(text, name));
}

/* Return the first row whose member key has the given name. */
static int find_row(const Convert *c, const Table *table, const char *name)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *node = table->rows;
    int first = CP_JSON_TREE_NONE;
    int row = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count; ++i) {
        bool named = row_named(tree, row, table->key, name);
        if (named && first >= 0) {
            compare_rows(c, first, row, name);
        } else if (named) {
            first = row;
        }
        row = next_of(tree, row);
    }
    return first;
}

/* A row can state a value and a nominal size. Both must be the same number. */
static void compare_nominal(const Convert *c, int row, const char *name)
{
    const Number value = read_number(c->source->tree, row, "value");
    const Number nominal = read_number(c->source->tree, row, "nom");
    if (value.stated && nominal.stated
        && (!value.usable || !nominal.usable
            || value.micro != nominal.micro)) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_CONFLICT,
            "package_conflict", name,
            "The value and the nominal size of this item differ.");
    }
}

/* Read a positive dimension in millimetres: the value or the nominal size. */
static bool read_size(const Convert *c, const Table *table, const char *name,
                      int64_t *out)
{
    const CpJsonTree *tree = c->source->tree;
    int row = find_row(c, table, name);
    char unit[8];
    if (row < 0) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING,
            "dimension_missing", name,
            "The response does not have this dimension of the package.");
        return false;
    }
    note_review(c, row, name);
    compare_nominal(c, row, name);
    Number number = read_number(tree, row, "value");
    if (!number.stated) {
        number = read_number(tree, row, "nom");
    }
    if (!cp_import_text(tree, cp_json_tree_member(tree, row, "unit"), unit,
                        sizeof unit)
        || !cp_text_is(unit, "mm") || !number.usable || number.micro <= 0) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "dimension_unusable",
            name, "The dimension has no nominal size in millimetres.");
        return false;
    }
    *out = number.micro;
    return true;
}

static void read_leads(const Convert *c, const Table *table,
                       CpImportPackage *package)
{
    static const char name[] = "package:leadCount";
    int row = find_row(c, table, name);
    const Number leads = read_number(c->source->tree, row, "value");
    if (row >= 0) {
        note_review(c, row, name);
        compare_nominal(c, row, name);
    }
    if (leads.usable && leads.micro > 0 && leads.micro % MICRO == 0
        && leads.micro / MICRO <= (int64_t)CP_PART_MAX_PINS) {
        package->has_leads = true;
        package->leads = (unsigned)(leads.micro / MICRO);
        return;
    }
    cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "lead_count_missing",
        name, "The response has no usable lead count of the package.");
}

/* The lead count of a package can leave out the exposed pad. */
static void check_leads(const Convert *c, const CpImportPart *part,
                        CpImportPackage *package)
{
    size_t pins = part->pins.count;
    size_t leads = (size_t)package->leads;
    if (!package->has_leads || pins == 0U || leads == pins) {
        package->has_terminals = package->has_leads;
        package->terminals = package->leads;
    } else if (leads + 1U == pins) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "lead_count_differs",
            "package:leadCount",
            "The pin table has one pin more than the package has leads. A reviewer must state if it is an exposed pad.");
    } else {
        cp_import_note(c->findings, CP_IMPORT_FINDING_CONFLICT, "lead_count_conflict",
            "package:leadCount",
            "The lead count of the package differs from the number of pins.");
    }
}

/* Give one notice with a text of the supplier as its subject. A text that is too
 * long is cut before a whole character. The same notice is given one time. */
static void note_name(const Convert *c, const char *code, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *message)
{
    static const char more[] = "...";
    char subject[CP_PART_NAME_CAP];
    size_t len = 0U;
    while (name[len] != '\0') {
        len++;
    }
    bool whole = (bool)(len < sizeof subject);
    len = whole ? len : sizeof subject - sizeof more;
    while (!whole && len > 0U && ((unsigned char)name[len] & 0xC0U) == 0x80U) {
        len--;
    }
    for (size_t i = 0U; i < len; ++i) {
        subject[i] = name[i];
    }
    subject[len] = '\0';
    for (size_t i = 0U; !whole && i < sizeof more; ++i) {
        subject[len + i] = more[i];
    }
    for (size_t i = 0U; i < c->findings->stored; ++i) {
        const CpImportFinding *item = &c->findings->items[i];
        if (cp_text_is(item->code, code) && cp_text_is(item->subject, subject)
            && cp_text_is(item->message, message)) {
            return;
        }
    }
    cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE, code, subject,
                   message);
}

typedef struct {
    const char *member;  /* The place of the name in the response. */
    const char *differs; /* The message for another name. */
    const char *alone;   /* The message when the draft has no name. */
    bool conflict;       /* Another name is a conflict and not a notice. */
} NameSource;

/* Compare one more package name of the response with the name in the draft. */
static void other_name(const Convert *c, int node, const NameSource *source,
                       const CpImportPackage *package)
{
    char other[CP_PART_TEXT_CAP];
    bool usable = cp_import_text(c->source->tree, node, other, sizeof other);
    if (!usable && (!source->conflict || package->name[0] == '\0')) {
        note_member(c, source->member);
        return;
    }
    if (usable && (other[0] == '\0' || cp_text_is(package->name, other))) {
        return;
    }
    CpPackageMatch match = usable
        ? cp_import_match_package(package->name, other) : CP_PACKAGE_DIFFERS;
    if (package->name[0] == '\0') {
        note_name(c, "package_name_other", other, source->alone);
    } else if (match == CP_PACKAGE_DIFFERS && !source->conflict) {
        note_name(c, "package_name_other", other, source->differs);
    } else if (match == CP_PACKAGE_DIFFERS) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_CONFLICT,
            "package_conflict", source->member, source->differs);
    } else if (match == CP_PACKAGE_PARTIAL) {
        note_name(c, "package_name_partial", other,
            "Only one of this name and the package name of the draft states a size or an item of its list. The draft keeps the name of the package data.");
    } else {
        note_name(c, "package_name_spelling", source->member,
            "The response writes the package name in two forms. The draft keeps the name of the package data.");
    }
}

static const char case_name[] = "Package / Case";
static const char supplier_name[] = "Supplier Device Package";

/* Note the marks of each row that gives a package name. */
static void package_marks(const Convert *c, const CpJsonNode *rows)
{
    const CpJsonTree *tree = c->source->tree;
    int row = rows == NULL ? CP_JSON_TREE_NONE : rows->first;
    for (size_t i = 0U; rows != NULL && i < rows->count; ++i) {
        if (row_named(tree, row, "name", case_name)
            || row_named(tree, row, "name", supplier_name)) {
            note_marks(c, row, i);
        }
        row = next_of(tree, row);
    }
}

/* The filter keeps only the ordering rows of the requested part number. */
static void ordering_names(const Convert *c, int params, // NOLINT(bugprone-easily-swappable-parameters)
                           const CpImportPackage *package)
{
    static const NameSource source = {"ordering_information",
        "The ordering information gives this other package name for the requested part number. Another name can mean another body or an exposed pad.",
        "Only the ordering information of the requested part number gives this package name. The package data gives none, so the draft has none.",
        false};
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *rows = array_of(c, params, source.member, true);
    int row = rows == NULL ? CP_JSON_TREE_NONE : rows->first;
    for (size_t i = 0U; rows != NULL && i < rows->count; ++i) {
        other_name(c, cp_json_tree_member(tree, row, case_name), &source,
                   package);
        if (edited_row(tree, row)) {
            note_name(c, "row_edited_by_hand", source.member, edited_message);
        }
        row = next_of(tree, row);
    }
}

/* Read the package name and compare it with each other name of the response. */
static void package_name(const Convert *c, int params, int metadata, // NOLINT(bugprone-easily-swappable-parameters)
                         CpImportPackage *package)
{
    static const NameSource part = {"metadata.package",
        "The response gives this part two different package names.",
        "Only the metadata of the part gives this package name. The package data gives none, so the draft has none.",
        true};
    static const NameSource supplier = {supplier_name,
        "The supplier device package has this other name. Another name can mean another body or an exposed pad.",
        "Only the supplier device package gives this package name. The row Package / Case gives none, so the draft has none.",
        false};
    const CpJsonTree *tree = c->source->tree;
    const Table table = {array_of(c, params, "package_information", true),
                         "name"};
    package_marks(c, table.rows);
    int row = find_row(c, &table, case_name);
    if (!cp_import_text(tree, cp_json_tree_member(tree, row, "value"),
                        package->name, sizeof package->name)
        || package->name[0] == '\0') {
        package->name[0] = '\0';
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "package_name_missing",
            "package_information", "The package data of the response gives no package name.");
    }
    other_name(c, cp_json_tree_member(tree, metadata, "package"), &part,
               package);
    row = find_row(c, &table, supplier_name);
    other_name(c, cp_json_tree_member(tree, row, "value"), &supplier, package);
    ordering_names(c, params, package);
}

static bool read_dimension(const CpJsonTree *tree, int row)
{
    static const char *const names[] = {"package:leadCount", "package:pitch",
        "package:bodyLength", "package:bodyWidth"};
    for (size_t k = 0U; k < sizeof names / sizeof names[0]; ++k) {
        if (row_named(tree, row, "k", names[k])) {
            return true;
        }
    }
    return false;
}

/* Note the marks of each dimension row that the import reads. */
static void dimension_marks(Convert *c, const CpJsonNode *rows)
{
    const CpJsonTree *tree = c->source->tree;
    int row = rows == NULL ? CP_JSON_TREE_NONE : rows->first;
    c->section = "package_dimensions";
    for (size_t i = 0U; rows != NULL && i < rows->count; ++i) {
        if (read_dimension(tree, row)) {
            note_status(c, row, i);
        }
        row = next_of(tree, row);
    }
}

static void convert_package(Convert *c, int params, int metadata, // NOLINT(bugprone-easily-swappable-parameters)
                            CpImportPart *part)
{
    CpImportPackage *package = &part->package;
    c->section = "package_information";
    package_name(c, params, metadata, package);
    CpImportPlace place;
    CpText text;
    cp_text_init(&text, package->evidence, sizeof package->evidence);
    if (has_more(c, params, "_package_information_figures")
        || has_more(c, params, "_package_information_sources")) {
        note_more_sources(c, "package_information");
    }
    int figure = first_of(c, params, "_package_information_figures");
    int source = first_of(c, params, "_package_information_sources");
    if (locate_node(c, figure, &place) || locate_source(c, source, &place)) {
        place_text(&place, &text);
    } else {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "evidence_unresolved",
            "package_information",
            "The data sheet text does not give the page of the package drawing.");
    }
    const Table table = {array_of(c, 0, "package_dimensions", true), "k"};
    dimension_marks(c, table.rows);
    package->has_pitch = read_size(c, &table, "package:pitch", &package->pitch);
    bool length = read_size(c, &table, "package:bodyLength", &package->body[0]);
    bool width = read_size(c, &table, "package:bodyWidth", &package->body[1]);
    package->has_body = (bool)(length && width);
    read_leads(c, &table, package);
}

/* The filter gives the names of the sections with content that the import does
 * not read. */
static void note_sections(const Convert *c, int params)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *names = typed(tree,
        cp_json_tree_member(tree, params, "_sections"),
        CP_JSON_TOKEN_ARRAY_BEGIN);
    int node = names == NULL ? CP_JSON_TREE_NONE : names->first;
    for (size_t i = 0U; names != NULL && i < names->count; ++i) {
        char name[CP_PART_TEXT_CAP];
        bool shown = (bool)(cp_import_text(tree, node, name, sizeof name)
                            && name[0] != '\0');
        note_name(c, "section_not_read", shown ? name : "other",
            "The response has content in this section, and the import does not read it. It can have limits. Compare it with the draft and the manufacturer document.");
        node = next_of(tree, node);
    }
}

/* Identity and warnings */

static void same_identity(const Convert *c, int object, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *expected)
{
    char text[CP_PART_ID_CAP];
    const CpJsonTree *tree = c->source->tree;
    if (!cp_import_text(tree, cp_json_tree_member(tree, object, key), text,
                        sizeof text)
        || !cp_text_is(text, expected)) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_CONFLICT, "identity_conflict",
            key, "The response describes another part than the request.");
    }
}

static void read_warnings(const Convert *c, int params)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *node = array_of(c, params, "_warnings", false);
    int row = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count; ++i) {
        char code[CP_PART_NAME_CAP];
        bool plain = cp_import_text(tree,
            cp_json_tree_member(tree, row, "code"), code, sizeof code);
        for (size_t k = 0U; plain && code[k] != '\0'; ++k) {
            plain = (bool)((code[k] >= 'a' && code[k] <= 'z') || code[k] == '_'
                           || (code[k] >= '0' && code[k] <= '9'));
        }
        cp_import_note(c->findings, CP_IMPORT_FINDING_NOTICE, "supplier_warning",
            plain && code[0] != '\0' ? code : "other",
            "datasheets.md gives a warning about its own extraction.");
        row = next_of(tree, row);
    }
}

/* Keep an identifier, a number or a time: letters, digits and . : + - only. */
static void copy_mark(const CpJsonTree *tree, const char *key, char *out,
                      size_t cap)
{
    if (!cp_import_text(tree, cp_json_tree_member(tree, 0, key), out, cap)) {
        out[0] = '\0';
    }
    for (size_t i = 0U; out[i] != '\0'; ++i) {
        char c = out[i];
        if (!is_letter(c) && !is_digit(c) && c != '-' && c != '.' && c != ':'
            && c != '+') {
            out[0] = '\0';
            return;
        }
    }
}

const char *cp_import_convert(const CpImportSource *source,
                              const CpImportStatement *statement,
                              CpImportPart *part, CpImportFindings *findings)
{
    if (source == NULL || source->tree == NULL || source->other_pins == NULL
        || statement == NULL || part == NULL || findings == NULL) {
        return "unsupported_response";
    }
    const CpJsonTree *tree = source->tree;
    Convert c = {source, findings, "", NULL};
    int metadata = cp_json_tree_member(tree, 0, "metadata");
    if (typed(tree, metadata, CP_JSON_TOKEN_ARRAY_BEGIN) != NULL) {
        const CpJsonNode *array = cp_json_tree_node(tree, metadata);
        metadata = array->count == 1U ? array->first : CP_JSON_TREE_NONE;
    }
    int params = cp_json_tree_member(tree, 0, "param_data");
    if (typed(tree, metadata, CP_JSON_TOKEN_OBJECT_BEGIN) == NULL
        || typed(tree, params, CP_JSON_TOKEN_OBJECT_BEGIN) == NULL) {
        return "unsupported_response";
    }
    same_identity(&c, metadata, "manufacturer", statement->manufacturer);
    same_identity(&c, metadata, "part_number", statement->part_number);
    copy_mark(tree, "uuid", part->uuid, sizeof part->uuid);
    copy_mark(tree, "revision", part->revision, sizeof part->revision);
    if (part->uuid[0] == '\0') {
        cp_import_note(findings, CP_IMPORT_FINDING_MISSING, "component_id_missing",
            "uuid", "The response has no usable component identifier.");
    }
    if (part->revision[0] == '\0') {
        cp_import_note(findings, CP_IMPORT_FINDING_MISSING,
            "component_revision_missing", "revision",
            "The response has no usable component revision.");
    }
    /* A full store keeps the first notices, so these come before the rows. */
    note_sections(&c, params);
    convert_package(&c, params, metadata, part);
    convert_pins(&c, params, part);
    convert_ratings(&c, params, "recommended_operating_conditions",
                    &part->recommended);
    convert_ratings(&c, params, "absolute_maximum_ratings",
                    &part->absolute_maximum);
    if (c.refused == NULL) {
        check_leads(&c, part, &part->package);
        read_warnings(&c, params);
    }
    return c.refused;
}
