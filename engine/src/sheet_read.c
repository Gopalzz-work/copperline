#include "sheet_read.h"
#include "schem_symbol.h"
#include "sexpr_walk.h"
#include "text.h"

/* Parse the sheets. The file can be changed by another program, so each step
 * is bounded and each unknown element that can carry a connection is a
 * refusal. */

enum { SHEET_TOKENS = 4194304 };

typedef struct {
    CpReadProject *project;
    CpReadSheet *file;
    CpSexprReader reader;
    CpSchemError *error;
    bool child_name;
    bool child_file;
} Reader;

static bool malformed(const Reader *r)
{
    return cp_schem_refuse(r->error, "sheet_malformed", r->file->name,
                           "The sheet cannot be read completely.");
}

static bool unsupported(const Reader *r, const char *subject,
                        const char *message)
{
    return cp_schem_refuse(r->error, "sheet_unsupported", subject, message);
}

static bool full(const Reader *r)
{
    return cp_schem_limit(r->error, r->file->name);
}

static bool good(const Reader *r, CpKlibStatus status)
{
    return (bool)(status == CP_KLIB_OK || malformed(r));
}

/* Read a net name. KiCad writes {slash} for the character /. */
static CpKlibStatus read_net_name(CpSexprReader *r, char out[CP_NAME_CAP])
{
    static const char token[] = "{slash}";
    char raw[CP_NAME_CAP * 8];
    CpKlibStatus status = cp_walk_text(r, raw, sizeof raw);
    CpText text;
    cp_text_init(&text, out, CP_NAME_CAP);
    for (size_t i = 0U; status == CP_KLIB_OK && raw[i] != '\0';) {
        size_t k = 0U;
        while (token[k] != '\0' && raw[i + k] == token[k]) {
            k++;
        }
        cp_text_char(&text, (char)(token[k] == '\0' ? '/' : raw[i]));
        i += token[k] == '\0' ? k : 1U;
    }
    return text.failed ? CP_KLIB_LIMIT : status;
}

static CpKlibStatus read_uuid(Reader *r, char out[CP_UUID_CAP])
{
    char uuid[CP_UUID_CAP];
    CpKlibStatus status = cp_walk_text(&r->reader, uuid, sizeof uuid);
    CpReadProject *p = r->project;
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (p->uuid_count >= (size_t)CP_READ_MAX_UUIDS) {
        return CP_KLIB_LIMIT;
    }
    (void)cp_copy(p->uuids[p->uuid_count], CP_UUID_CAP, uuid);
    p->uuid_count++;
    if (out != NULL) {
        (void)cp_copy(out, CP_UUID_CAP, uuid);
    }
    return CP_KLIB_OK;
}

static CpKlibStatus read_number(CpSexprReader *r, unsigned *out)
{
    int64_t value = 0;
    CpKlibStatus status = cp_walk_length(r, &value);
    *out = (unsigned)(value / 1000000);
    return status == CP_KLIB_OK && (value < 0 || value % 1000000 != 0)
        ? CP_KLIB_MALFORMED : status;
}

static CpKlibStatus read_yes(CpSexprReader *r, bool *out)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(r, &token);
    *out = (bool)(status == CP_KLIB_OK && cp_sexpr_token_is(r, &token, "yes"));
    return status;
}

/* Definitions */

static bool take_pins(Reader *r, CpReadDefinition *definition)
{
    CpReadProject *p = r->project;
    definition->pins.start = p->pin_count;
    for (size_t i = 0U; i < p->symbol.pin_count; ++i) {
        const CpKlibPin *pin = &p->symbol.pins[i];
        if (p->pin_count >= (size_t)CP_READ_MAX_PINS) {
            return full(r);
        }
        CpReadPin *out = &p->pins[p->pin_count];
        (void)cp_copy(out->number, sizeof out->number, pin->number);
        (void)cp_copy(out->name, sizeof out->name, pin->name);
        out->type = pin->type;
        out->unit = pin->unit;
        out->style = pin->style;
        out->hidden = pin->hidden;
        out->x = pin->x;
        out->y = pin->y;
        p->pin_count++;
        definition->pins.count++;
    }
    return true;
}

/* The reader is after the word symbol. */
static bool read_definition(Reader *r)
{
    CpReadProject *p = r->project;
    size_t start = r->reader.pos;
    while (start > 0U && p->text[start] != '(') {
        start--;
    }
    if (p->definition_count >= (size_t)CP_READ_MAX_DEFINITIONS) {
        return full(r);
    }
    CpReadDefinition *d = &p->definitions[p->definition_count];
    cp_zero_bytes(d, sizeof *d);
    CpKlibStatus status = cp_walk_text(&r->reader, d->id, sizeof d->id);
    status = status == CP_KLIB_OK ? cp_walk_skip(&r->reader, 3U) : status;
    status = status == CP_KLIB_OK
        ? cp_klib_symbol_at(p->text, r->reader.pos, start, &p->symbol)
        : status;
    if (status != CP_KLIB_OK || p->symbol.extends[0] != '\0'
        || !cp_symbol_token_hash(&p->text[start], r->reader.pos - start,
                                 d->hash)) {
        return malformed(r);
    }
    if (p->symbol.power_local) {
        return unsupported(r, d->id, "A local power symbol is not supported.");
    }
    d->power = p->symbol.power;
    d->use = p->symbol.use;
    p->definition_count++;
    r->file->definitions.count++;
    return take_pins(r, d);
}

static bool read_definitions(Reader *r)
{
    for (size_t i = 0U; i <= (size_t)CP_READ_MAX_DEFINITIONS; ++i) {
        char word[CP_WALK_WORD_CAP];
        CpKlibStatus status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_END) {
            return true;
        }
        if (status != CP_KLIB_OK || !cp_text_is(word, "symbol")) {
            return malformed(r);
        }
        if (!read_definition(r)) {
            return false;
        }
    }
    return full(r);
}

/* Points and wires */

static CpReadPoint *new_point(Reader *r, CpPointKind kind)
{
    CpReadProject *p = r->project;
    if (p->point_count >= (size_t)CP_READ_MAX_POINTS) {
        (void)full(r);
        return NULL;
    }
    CpReadPoint *point = &p->points[p->point_count];
    cp_zero_bytes(point, sizeof *point);
    point->kind = kind;
    p->point_count++;
    r->file->points.count++;
    return point;
}

/* The place and the identifier of an element at this depth. */
static bool read_place(Reader *r, unsigned depth, CpReadPoint *point)
{
    char word[CP_WALK_WORD_CAP];
    bool placed = false;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK; ++i) {
        CpKlibStatus status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_END) {
            return (bool)(placed || malformed(r));
        }
        if (status == CP_KLIB_OK && cp_text_is(word, "at")) {
            placed = true;
            status = cp_walk_point(&r->reader, &point->x, &point->y);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "uuid")) {
            status = read_uuid(r, NULL);
        }
        status = status == CP_KLIB_OK ? cp_walk_skip(&r->reader, depth + 1U)
                                      : status;
        if (!good(r, status)) {
            return false;
        }
    }
    return full(r);
}

static bool read_point(Reader *r, CpPointKind kind)
{
    CpReadPoint *point = new_point(r, kind);
    if (point == NULL) {
        return false;
    }
    if (kind != CP_POINT_JUNCTION && kind != CP_POINT_NO_CONNECT
        && !good(r, read_net_name(&r->reader, point->name))) {
        return false;
    }
    return read_place(r, 2U, point);
}

static CpKlibStatus read_ends(Reader *r, CpReadWire *wire)
{
    char word[CP_WALK_WORD_CAP];
    CpKlibStatus status = CP_KLIB_OK;
    int64_t *const ends[] = {&wire->x1, &wire->y1, &wire->x2, &wire->y2};
    for (size_t i = 0U; i < 2U && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "xy")) {
            status = cp_walk_point(&r->reader, ends[2U * i], ends[2U * i + 1U]);
        }
        status = status == CP_KLIB_OK ? cp_walk_skip(&r->reader, 4U) : status;
    }
    return status == CP_KLIB_END ? CP_KLIB_MALFORMED : status;
}

static bool read_wire(Reader *r)
{
    CpReadProject *p = r->project;
    if (p->wire_count >= (size_t)CP_READ_MAX_WIRES) {
        return full(r);
    }
    CpReadWire *wire = &p->wires[p->wire_count];
    cp_zero_bytes(wire, sizeof *wire);
    p->wire_count++;
    r->file->wires.count++;
    char word[CP_WALK_WORD_CAP];
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK; ++i) {
        CpKlibStatus status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_END) {
            bool straight = (bool)((wire->x1 == wire->x2)
                                   != (wire->y1 == wire->y2));
            return (bool)(straight || unsupported(r, r->file->name,
                "A wire is not horizontal or vertical."));
        }
        if (status == CP_KLIB_OK && cp_text_is(word, "pts")) {
            status = read_ends(r, wire);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "uuid")) {
            status = read_uuid(r, NULL);
        }
        status = status == CP_KLIB_OK ? cp_walk_skip(&r->reader, 3U) : status;
        if (!good(r, status)) {
            return false;
        }
    }
    return full(r);
}

/* Placed symbols */

static CpKlibStatus read_property(Reader *r, CpReadSymbol *s)
{
    char name[CP_NAME_CAP];
    CpKlibStatus status = cp_walk_text(&r->reader, name, sizeof name);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (cp_text_is(name, "Value")) {
        return cp_walk_text(&r->reader, s->value, sizeof s->value);
    }
    if (cp_text_is(name, "Footprint")) {
        return cp_walk_text(&r->reader, s->footprint, sizeof s->footprint);
    }
    if (cp_text_is(name, "Manufacturer")) {
        return cp_walk_text(&r->reader, s->manufacturer,
                            sizeof s->manufacturer);
    }
    return cp_text_is(name, "MPN")
        ? cp_walk_text(&r->reader, s->mpn, sizeof s->mpn) : CP_KLIB_OK;
}

static bool read_use(Reader *r, CpReadSymbol *s)
{
    CpReadProject *p = r->project;
    char word[CP_WALK_WORD_CAP];
    if (p->use_count >= (size_t)CP_READ_MAX_USES) {
        return full(r);
    }
    CpReadUse *use = &p->uses[p->use_count];
    cp_zero_bytes(use, sizeof *use);
    p->use_count++;
    s->uses.count++;
    CpKlibStatus status = cp_walk_text(&r->reader, use->path, sizeof use->path);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_END) {
            return true;
        }
        if (status == CP_KLIB_OK && cp_text_is(word, "reference")) {
            status = cp_walk_text(&r->reader, use->reference,
                                  sizeof use->reference);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "unit")) {
            status = read_number(&r->reader, &use->unit);
        }
        status = status == CP_KLIB_OK ? cp_walk_skip(&r->reader, 6U) : status;
    }
    return malformed(r);
}

/* Only the instances of this project. */
static bool read_uses(Reader *r, CpReadSymbol *s)
{
    char word[CP_WALK_WORD_CAP];
    char name[CP_NAME_CAP];
    CpKlibStatus status = cp_walk_child(&r->reader, word);
    if (status != CP_KLIB_OK || !cp_text_is(word, "project")
        || cp_walk_text(&r->reader, name, sizeof name) != CP_KLIB_OK) {
        return malformed(r);
    }
    if (!cp_text_is(name, r->project->project)) {
        return unsupported(r, name, "The sheet belongs to another project.");
    }
    for (size_t i = 0U; i <= (size_t)CP_READ_MAX_FILES; ++i) {
        status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_END) {
            return good(r, cp_walk_skip(&r->reader, 3U));
        }
        if (status != CP_KLIB_OK || !cp_text_is(word, "path")) {
            return malformed(r);
        }
        if (!read_use(r, s)) {
            return false;
        }
    }
    return full(r);
}

static CpKlibStatus read_symbol_place(Reader *r, CpReadSymbol *s, bool *turned)
{
    CpKlibStatus status = cp_walk_point(&r->reader, &s->x, &s->y);
    if (status != CP_KLIB_OK) {
        return status;
    }
    CpSexprToken token;
    status = cp_walk_next(&r->reader, &token);
    if (status == CP_KLIB_OK && token.kind != CP_SEXPR_TOKEN_CLOSE) {
        *turned = (bool)(*turned || !cp_sexpr_token_is(&r->reader, &token, "0"));
    }
    return status;
}

typedef struct {
    char name[CP_SCHEM_ID_CAP];
    bool turned;
} Placement;

/* NULL for a word that is not a statement about the use. */
static bool *use_field(CpKlibUse *use, const char *word)
{
    if (cp_text_is(word, "exclude_from_sim")) {
        return &use->exclude_from_sim;
    }
    if (cp_text_is(word, "in_bom")) {
        return &use->in_bom;
    }
    if (cp_text_is(word, "on_board")) {
        return &use->on_board;
    }
    return cp_text_is(word, "in_pos_files") ? &use->in_pos_files : NULL;
}

static CpKlibStatus read_symbol_field(Reader *r, const char *word,
                                      CpReadSymbol *s, Placement *place)
{
    CpSexprReader *reader = &r->reader;
    bool *use = use_field(&s->use, word);
    if (use != NULL) {
        return read_yes(reader, use);
    }
    if (cp_text_is(word, "lib_id")) {
        return cp_walk_text(reader, s->id, sizeof s->id);
    }
    if (cp_text_is(word, "lib_name")) {
        return cp_walk_text(reader, place->name, sizeof place->name);
    }
    if (cp_text_is(word, "at")) {
        return read_symbol_place(r, s, &place->turned);
    }
    if (cp_text_is(word, "mirror")) {
        place->turned = true;
        return CP_KLIB_OK;
    }
    if (cp_text_is(word, "unit")) {
        return read_number(reader, &s->unit);
    }
    if (cp_text_is(word, "body_style")) {
        unsigned style = 0U;
        CpKlibStatus status = read_number(reader, &style);
        place->turned = (bool)(place->turned || style != 1U);
        return status;
    }
    if (cp_text_is(word, "dnp")) {
        bool dnp = false;
        CpKlibStatus status = read_yes(reader, &dnp);
        s->fitted = (bool)!dnp;
        return status;
    }
    if (cp_text_is(word, "uuid")) {
        return read_uuid(r, NULL);
    }
    return cp_text_is(word, "property") ? read_property(r, s) : CP_KLIB_OK;
}

/* The identifier of one pin of a placed symbol, or of a text. depth is that of
 * its members. */
static CpKlibStatus read_own_uuid(Reader *r, unsigned depth)
{
    char word[CP_WALK_WORD_CAP];
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < 8U && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "uuid")) {
            status = read_uuid(r, NULL);
        }
        status = status == CP_KLIB_OK ? cp_walk_skip(&r->reader, depth) : status;
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : CP_KLIB_MALFORMED;
}

static bool link_definition(const Reader *r, CpReadSymbol *s,
                            const Placement *place)
{
    const CpReadProject *p = r->project;
    const char *name = place->name[0] == '\0' ? s->id : place->name;
    if (place->turned) {
        return unsupported(r, s->id,
            "A symbol with a rotation, a mirror or another body style is not supported.");
    }
    for (size_t i = 0U; i < r->file->definitions.count; ++i) {
        s->definition = r->file->definitions.start + i;
        if (cp_text_is(p->definitions[s->definition].id, name)) {
            return true;
        }
    }
    return unsupported(r, s->id, "The sheet has no definition of this symbol.");
}

static bool read_symbol_item(Reader *r, const char *word, CpReadSymbol *s,
                             Placement *place)
{
    if (cp_text_is(word, "instances")) {
        return read_uses(r, s);
    }
    if (cp_text_is(word, "pin")) {
        return good(r, read_own_uuid(r, 4U));
    }
    CpKlibStatus status = read_symbol_field(r, word, s, place);
    return good(r, status == CP_KLIB_OK ? cp_walk_skip(&r->reader, 3U)
                                        : status);
}

static bool read_symbol(Reader *r)
{
    CpReadProject *p = r->project;
    char word[CP_WALK_WORD_CAP];
    if (p->symbol_count >= (size_t)CP_READ_MAX_SYMBOLS) {
        return full(r);
    }
    CpReadSymbol *s = &p->symbols[p->symbol_count];
    Placement place;
    cp_zero_bytes(s, sizeof *s);
    cp_zero_bytes(&place, sizeof place);
    s->fitted = true;
    s->use = (CpKlibUse){false, true, true, true};
    s->uses.start = p->use_count;
    p->symbol_count++;
    r->file->symbols.count++;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_PINS * 2U; ++i) {
        CpKlibStatus status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_END) {
            return link_definition(r, s, &place);
        }
        if (!good(r, status) || !read_symbol_item(r, word, s, &place)) {
            return false;
        }
    }
    return full(r);
}

/* Child sheets */

static bool read_sheet_pin(Reader *r)
{
    CpReadPoint *point = new_point(r, CP_POINT_SHEET_PIN);
    if (point == NULL
        || !good(r, read_net_name(&r->reader, point->name))) {
        return false;
    }
    point->child = r->project->child_count - 1U;
    return read_place(r, 3U, point);
}

/* KiCad finds the two fields of a child sheet without the case of the letters,
 * also with their old names "Sheet name" and "Sheet file". expected is in small
 * letters without a space. */
/* NOLINTNEXTLINE(bugprone-easily-swappable-parameters) */
static bool is_child_field(const char *name, const char *expected)
{
    size_t length = 0U;
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        char c = name[i];
        if (c == ' ') {
            continue;
        }
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (expected[length] == '\0' || c != expected[length]) {
            return false;
        }
        ++length;
    }
    return expected[length] == '\0';
}

/* KiCad uses the first field, thus a second one is not a correct sheet. */
static CpKlibStatus read_once(Reader *r, bool exact, bool *seen, char *text,
                              size_t capacity)
{
    if (!exact || *seen) {
        return CP_KLIB_MALFORMED;
    }
    *seen = true;
    return cp_walk_text(&r->reader, text, capacity);
}

static CpKlibStatus read_child_field(Reader *r, const char *word,
                                     CpReadChild *child)
{
    if (cp_text_is(word, "uuid")) {
        return read_uuid(r, child->uuid);
    }
    if (!cp_text_is(word, "property")) {
        return CP_KLIB_OK;
    }
    char name[CP_NAME_CAP];
    CpKlibStatus status = cp_walk_text(&r->reader, name, sizeof name);
    if (status == CP_KLIB_OK && is_child_field(name, "sheetname")) {
        status = read_once(r, cp_text_is(name, "Sheetname"), &r->child_name,
                           child->name, sizeof child->name);
    } else if (status == CP_KLIB_OK && is_child_field(name, "sheetfile")) {
        status = read_once(r, cp_text_is(name, "Sheetfile"), &r->child_file,
                           child->file, sizeof child->file);
    }
    return status;
}

static bool read_child_item(Reader *r, const char *word, CpReadChild *child)
{
    if (cp_text_is(word, "pin")) {
        return read_sheet_pin(r);
    }
    CpKlibStatus status = read_child_field(r, word, child);
    return good(r, status == CP_KLIB_OK ? cp_walk_skip(&r->reader, 3U)
                                        : status);
}

static bool plain_file(const char *name)
{
    if (!cp_is_relative_name(name)) {
        return false;
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (name[i] == '/' || name[i] == '\\') {
            return false;
        }
    }
    return true;
}

static bool read_child(Reader *r)
{
    CpReadProject *p = r->project;
    char word[CP_WALK_WORD_CAP];
    if (p->child_count >= (size_t)CP_READ_MAX_CHILDREN) {
        return full(r);
    }
    CpReadChild *child = &p->children[p->child_count];
    cp_zero_bytes(child, sizeof *child);
    p->child_count++;
    r->file->children.count++;
    r->child_name = false;
    r->child_file = false;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_PINS; ++i) {
        CpKlibStatus status = cp_walk_child(&r->reader, word);
        if (status == CP_KLIB_END) {
            return (bool)(plain_file(child->file) || unsupported(r, child->file,
                "A child sheet is not in the directory of the project."));
        }
        if (!good(r, status) || !read_child_item(r, word, child)) {
            return false;
        }
    }
    return full(r);
}

/* The sheet */

static bool carries_connection(const char *word)
{
    static const char *const words[] = {"bus", "bus_entry", "bus_alias",
        "directive_label", "netclass_flag", "rule_area", "group"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_text_is(word, words[i])) {
            return true;
        }
    }
    return false;
}

static bool read_version(Reader *r)
{
    unsigned version = 0U;
    CpKlibStatus status = cp_walk_version(&r->reader, &version);
    if (status == CP_KLIB_OK && version != cp_adapter_schematic_format()) {
        return unsupported(r, r->file->name,
                           "The sheet does not have the KiCad 10 format.");
    }
    return good(r, status == CP_KLIB_OK ? cp_walk_skip(&r->reader, 2U)
                                        : status);
}

static bool read_element(Reader *r, const char *word)
{
    static const char *const names[] = {"label", "hierarchical_label",
        "global_label", "", "junction", "no_connect"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(word, names[i])) {
            return read_point(r, (CpPointKind)i);
        }
    }
    if (cp_text_is(word, "version")) {
        return read_version(r);
    }
    if (cp_text_is(word, "lib_symbols")) {
        return read_definitions(r);
    }
    if (cp_text_is(word, "wire")) {
        return read_wire(r);
    }
    if (cp_text_is(word, "symbol")) {
        return read_symbol(r);
    }
    if (cp_text_is(word, "sheet")) {
        return read_child(r);
    }
    if (cp_text_is(word, "text")) {
        return good(r, read_own_uuid(r, 3U));
    }
    if (carries_connection(word)) {
        return unsupported(r, word, "The sheet has an element that Copperline does not write.");
    }
    CpKlibStatus status = CP_KLIB_OK;
    if (cp_text_is(word, "uuid")) {
        status = read_uuid(r, r->file->uuid);
    }
    return good(r, status == CP_KLIB_OK ? cp_walk_skip(&r->reader, 2U)
                                        : status);
}

static void start_file(CpReadProject *p, CpReadSheet *file, const char *name)
{
    cp_zero_bytes(file, sizeof *file);
    (void)cp_copy(file->name, sizeof file->name, name);
    file->symbols.start = p->symbol_count;
    file->definitions.start = p->definition_count;
    file->points.start = p->point_count;
    file->wires.start = p->wire_count;
    file->children.start = p->child_count;
    file->uuids.start = p->uuid_count;
    file->from = CP_SCHEM_NONE;
}

bool cp_read_sheet(CpReadProject *project, const char *file, size_t length,
                   CpSchemError *error)
{
    if (project == NULL || file == NULL || error == NULL
        || length > (size_t)CP_READ_FILE_BYTES) {
        return false;
    }
    if (project->file_count >= (size_t)CP_READ_MAX_FILES) {
        return cp_schem_limit(error, file);
    }
    Reader r;
    cp_zero_bytes(&r, sizeof r);
    r.project = project;
    r.file = &project->files[project->file_count];
    r.error = error;
    start_file(project, r.file, file);
    project->file_count++;
    if (cp_walk_open(&r.reader, project->text, length, "kicad_sch")
        != CP_KLIB_OK) {
        return malformed(&r);
    }
    for (size_t i = 0U; i < (size_t)SHEET_TOKENS; ++i) {
        char word[CP_WALK_WORD_CAP];
        CpKlibStatus status = cp_walk_child(&r.reader, word);
        if (status == CP_KLIB_END) {
            r.file->uuids.count = project->uuid_count - r.file->uuids.start;
            return good(&r, cp_walk_close(&r.reader));
        }
        if (!good(&r, status) || !read_element(&r, word)) {
            return false;
        }
    }
    return malformed(&r);
}

static bool file_known(const CpReadProject *p, const char *name)
{
    for (size_t i = 0U; i < p->file_count; ++i) {
        if (cp_text_is(p->files[i].name, name)) {
            return true;
        }
    }
    return false;
}

static bool load_file(CpReadProject *p, const char *name,
                      const CpReadSource *source,
                      const CpReadPrevious *previous, CpSchemError *error)
{
    size_t length = 0U;
    if (!source->read(source->context, name, p->text,
                      (size_t)CP_READ_FILE_BYTES, &length)) {
        return cp_schem_refuse(error, "sheet_missing", name,
                               "A sheet of the project cannot be read.");
    }
    const int index = previous == NULL ? CP_SCHEM_NONE
        : previous->same(previous->context, name, p->text, length);
    return index == CP_SCHEM_NONE
        ? cp_read_sheet(p, name, length, error)
        : cp_read_reuse(p, previous->project, index, error);
}

static void clear(CpReadProject *p)
{
    p->file_count = 0U;
    p->instance_count = 0U;
    p->symbol_count = 0U;
    p->use_count = 0U;
    p->definition_count = 0U;
    p->pin_count = 0U;
    p->point_count = 0U;
    p->wire_count = 0U;
    p->child_count = 0U;
    p->uuid_count = 0U;
    p->local_count = 0U;
    p->set_count = 0U;
}

bool cp_read_project(CpReadProject *project, const char *name,
                     const CpReadSource *source, CpSchemError *error)
{
    return cp_read_project_again(project, name, source, NULL, error);
}

bool cp_read_project_again(CpReadProject *project, const char *name,
                           const CpReadSource *source,
                           const CpReadPrevious *previous, CpSchemError *error)
{
    if (project == NULL || name == NULL || source == NULL || error == NULL) {
        return false;
    }
    clear(project);
    char root[CP_SCHEM_FILE_CAP];
    CpText text;
    cp_text_init(&text, root, sizeof root);
    cp_text_add(&text, name);
    cp_text_add(&text, ".kicad_sch");
    if (text.failed || !cp_copy(project->project, sizeof project->project,
                                name)) {
        return cp_schem_limit(error, name);
    }
    if (!load_file(project, root, source, previous, error)) {
        return false;
    }
    for (size_t i = 0U; i < project->child_count; ++i) {
        const char *file = project->children[i].file;
        if (!file_known(project, file)
            && !load_file(project, file, source, previous, error)) {
            return false;
        }
    }
    return true;
}
