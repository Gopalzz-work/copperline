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

void cp_import_add(CpImportFindings *findings, const CpImportFinding *finding)
{
    findings->count++;
    findings->missing += finding->kind == CP_IMPORT_FINDING_MISSING ? 1U : 0U;
    findings->conflicts += finding->kind == CP_IMPORT_FINDING_CONFLICT ? 1U : 0U;
    if (findings->stored < (size_t)CP_IMPORT_MAX_FINDINGS) {
        findings->items[findings->stored] = *finding;
        findings->stored++;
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
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *array = typed(tree,
        cp_json_tree_member(tree, object, key), CP_JSON_TOKEN_ARRAY_BEGIN);
    return array == NULL ? CP_JSON_TREE_NONE : array->first;
}

/* Pins */

typedef struct {
    const char *section;
    const char *number;
    const char *name;
    const char *type;
} PinKeys;

static bool pin_number_ok(const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c <= 32U || c > 126U || text[i] == '"' || text[i] == '['
            || text[i] == ']' || text[i] == ',') {
            return false;
        }
    }
    return (bool)(text[0] != '\0');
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
    char type[CP_PART_NAME_CAP];
    size_t length = 0U;
    if (cp_import_text(tree, cp_json_tree_member(tree, row, keys->type), type,
                       sizeof type)) {
        while (type[length] != '\0') {
            length++;
        }
    }
    pin->type = cp_pin_type_parse(type, length);
    if (pin->type == CP_PIN_TYPE_NONE || pin->type == CP_PIN_UNSPECIFIED) {
        pin->type = CP_PIN_TYPE_NONE;
        note_row(c, CP_IMPORT_FINDING_MISSING, "pin_type_unknown", index,
                 "The row has no known electrical type.");
    }
}

static void read_pins(Convert *c, const PinKeys *keys, int array,
                      CpImportPins *pins)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *node = typed(tree, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    pins->count = 0U;
    c->section = keys->section;
    int row = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count; ++i) {
        if (pins->count >= (size_t)CP_PART_MAX_PINS) {
            c->refused = "limit_exceeded";
            return;
        }
        CpImportPin *pin = &pins->items[pins->count];
        cp_zero_bytes(pin, sizeof *pin);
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

/* Compare the pin table with the pinout of the same response. */
static void compare_tables(CpImportFindings *findings, const CpImportPins *table,
                           const CpImportPins *pinout)
{
    for (size_t i = 0U; i < table->count; ++i) {
        const CpImportPin *pin = &table->items[i];
        const CpImportPin *other = find_pin(pinout, pin->number);
        if (pin->number[0] == '\0') {
            continue;
        }
        if (other == NULL) {
            pin_conflict(findings, pin, "The pinout does not have this pin of the pin table.");
        } else if (pin->function[0] != '\0' && other->function[0] != '\0'
                   && !cp_text_is(pin->function, other->function)) {
            pin_conflict(findings, pin, "The pin table and the pinout give this pin different names.");
        } else if (pin->type != CP_PIN_TYPE_NONE
                   && other->type != CP_PIN_TYPE_NONE
                   && pin->type != other->type) {
            pin_conflict(findings, pin, "The pin table and the pinout give this pin different types.");
        }
    }
    for (size_t i = 0U; i < pinout->count; ++i) {
        const CpImportPin *pin = &pinout->items[i];
        if (pin->number[0] != '\0' && find_pin(table, pin->number) == NULL) {
            pin_conflict(findings, pin, "The pin table does not have this pin of the pinout.");
        }
    }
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
        } else {
            all.complete = false;
        }
        row = next_of(tree, row);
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
    int pinout = cp_json_tree_member(tree,
        cp_json_tree_member(tree, 0, "cad_config"), "pinout");
    CpImportPins *other = c->source->other_pins;
    read_pins(c, &table_keys, table, &part->pins);
    if (part->pins.count > 0U && c->refused == NULL) {
        pin_evidence(c, table, first_of(c, params, "_pin_table_sources"), part);
        read_pins(c, &pinout_keys, pinout, other);
        if (other->count > 0U && c->refused == NULL) {
            compare_tables(c->findings, &part->pins, other);
        }
        return;
    }
    if (c->refused == NULL) {
        read_pins(c, &pinout_keys, pinout, &part->pins);
    }
    if (part->pins.count > 0U && c->refused == NULL) {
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
    char status[16];
    int check = cp_json_tree_member(tree, row, "_dk");
    if (cp_import_text(tree, cp_json_tree_member(tree, check, "status"),
                       status, sizeof status)
        && cp_text_is(status, "mismatch")) {
        note_row(c, CP_IMPORT_FINDING_NOTICE, "distributor_mismatch", index,
                 "A distributor gives another value. Compare the row with the manufacturer document.");
    }
}

static void convert_ratings(Convert *c, int params, const char *key,
                            CpImportRatings *ratings)
{
    const CpJsonTree *tree = c->source->tree;
    const CpJsonNode *node = typed(tree, cp_json_tree_member(tree, params, key),
                                   CP_JSON_TOKEN_ARRAY_BEGIN);
    c->section = key;
    int row = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count
                        && c->refused == NULL; ++i) {
        if (!read_number(tree, row, "min").stated
            && !read_number(tree, row, "typ").stated
            && !read_number(tree, row, "max").stated) {
            ratings->empty_rows++;
        } else if (ratings->count >= (size_t)CP_PART_MAX_RATINGS) {
            c->refused = "limit_exceeded";
        } else {
            CpImportRating *rating = &ratings->items[ratings->count];
            cp_zero_bytes(rating, sizeof *rating);
            read_rating(c, row, rating, i);
            ratings->count++;
        }
        row = next_of(tree, row);
    }
    if (ratings->count == 0U && c->refused == NULL) {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "ratings_missing", key,
                        "The response gives no value for this group of limits.");
    }
}

/* Package */

/* Return the row whose member key has the given text. */
static int find_row(const CpJsonTree *tree, int array, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *value)
{
    const CpJsonNode *node = typed(tree, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    int row = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count; ++i) {
        char text[CP_PART_NAME_CAP];
        if (cp_import_text(tree, cp_json_tree_member(tree, row, key), text,
                           sizeof text)
            && cp_text_is(text, value)) {
            return row;
        }
        row = next_of(tree, row);
    }
    return CP_JSON_TREE_NONE;
}

/* Read a positive dimension in millimetres: the value or the nominal size. */
static bool read_size(const Convert *c, const char *name, int64_t *out)
{
    const CpJsonTree *tree = c->source->tree;
    int row = find_row(tree, cp_json_tree_member(tree, 0, "package_dimensions"),
                       "k", name);
    char unit[8];
    if (row < 0) {
        return false;
    }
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

static void convert_package(const Convert *c, int params, CpImportPart *part)
{
    const CpJsonTree *tree = c->source->tree;
    CpImportPackage *package = &part->package;
    int row = find_row(tree,
        cp_json_tree_member(tree, params, "package_information"), "name",
        "Package / Case");
    if (!cp_import_text(tree, cp_json_tree_member(tree, row, "value"),
                        package->name, sizeof package->name)
        || package->name[0] == '\0') {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "package_name_missing",
            "package_information", "The response gives no package name.");
    }
    CpImportPlace place;
    CpText text;
    cp_text_init(&text, package->evidence, sizeof package->evidence);
    if (locate_node(c, first_of(c, params, "_package_information_figures"),
                    &place)
        || locate_source(c, first_of(c, params, "_package_information_sources"),
                         &place)) {
        place_text(&place, &text);
    } else {
        cp_import_note(c->findings, CP_IMPORT_FINDING_MISSING, "evidence_unresolved",
            "package_information",
            "The data sheet text does not give the page of the package drawing.");
    }
    package->has_pitch = read_size(c, "package:pitch", &package->pitch);
    package->has_body = (bool)(
        read_size(c, "package:bodyLength", &package->body[0])
        && read_size(c, "package:bodyWidth", &package->body[1]));
    row = find_row(tree, cp_json_tree_member(tree, 0, "package_dimensions"),
                   "k", "package:leadCount");
    const Number leads = read_number(tree, row, "value");
    if (leads.usable && leads.micro > 0 && leads.micro % MICRO == 0
        && leads.micro / MICRO <= (int64_t)CP_PART_MAX_PINS) {
        package->has_leads = true;
        package->leads = (unsigned)(leads.micro / MICRO);
    }
    check_leads(c, part, package);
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
    const CpJsonNode *node = typed(tree,
        cp_json_tree_member(tree, params, "_warnings"),
        CP_JSON_TOKEN_ARRAY_BEGIN);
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

/* Keep letters, digits and hyphens only. */
static void copy_mark(const CpJsonTree *tree, const char *key, char *out,
                      size_t cap)
{
    if (!cp_import_text(tree, cp_json_tree_member(tree, 0, key), out, cap)) {
        out[0] = '\0';
    }
    for (size_t i = 0U; out[i] != '\0'; ++i) {
        char c = out[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
              || (c >= '0' && c <= '9') || c == '-')) {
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
    convert_pins(&c, params, part);
    convert_ratings(&c, params, "recommended_operating_conditions",
                    &part->recommended);
    convert_ratings(&c, params, "absolute_maximum_ratings",
                    &part->absolute_maximum);
    if (c.refused == NULL) {
        convert_package(&c, params, part);
        read_warnings(&c, params);
    }
    return c.refused;
}
