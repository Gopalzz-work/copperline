#include "netlist_read.h"
#include "index_sort.h"
#include "text.h"

typedef struct {
    CpNetlistWork *w;
    CpSnapshot *s;
    CpError *error;
    const char *version;
    int component;
    int net;
    size_t sheets;
    bool source_ok;
    bool tool_ok;
    bool has_components;
    bool has_nets;
} Netlist;

static bool tool_error(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure", reason,
            message,
            "Run the command again. If the result is the same, open the project in KiCad and export the netlist there.");
    }
    return false;
}

static bool limit_error(CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The project exceeds a documented budget of the schematic check.",
            "Read the limits in docs/schematic-check.md.");
    }
    return false;
}

static bool project_error(CpError *error, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *message, const char *subject)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, message);
    cp_text_add(&out, subject);
    cp_error_set(error, CP_STATUS_GATE, "incomplete_check", reason,
        out.failed ? message : text,
        "Annotate the schematic in KiCad so that each part has its own reference, and run the check again.");
    return false;
}

/* Hierarchy */

static int order_part(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpContext *c = context;
    const ParsedPart *a = &c->parts[left];
    const ParsedPart *b = &c->parts[right];
    int order = cp_string_compare(a->reference, b->reference);
    if (order == 0) {
        order = cp_string_compare(c->sheets[c->part_sheet[left]].path,
                                  c->sheets[c->part_sheet[right]].path);
    }
    return order != 0 ? order : cp_string_compare(a->uuid, b->uuid);
}

/* KiCad does not write power symbols and flags to a netlist. */
static bool is_virtual(const ParsedPart *part)
{
    return (bool)(part->reference[0] == '#');
}

static bool is_annotated(const char *reference)
{
    size_t length = 0U;
    while (reference[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && reference[length - 1U] != '?');
}

static bool add_unit(const CpContext *c, size_t index, CpSnapshot *s)
{
    const ParsedPart *part = &c->parts[index];
    CpSnapUnit *unit = cp_snap_add_unit(s);
    if (unit == NULL) {
        return false;
    }
    unit->path = cp_snap_store_path(s, c->sheets[c->part_sheet[index]].path,
                                    part->uuid);
    unit->number = part->unit;
    return (bool)!s->overflow;
}

/* True when the unit can belong to the last component. */
static bool same_component(const CpSnapshot *s, const ParsedPart *first,
                           const ParsedPart *part)
{
    const CpSnapComponent *item = &s->components[s->component_count - 1U];
    if (!cp_text_is(first->library_id, part->library_id)) {
        return false;
    }
    for (size_t i = 0U; i < item->units.count; ++i) {
        if (s->units[item->units.start + i].number == part->unit) {
            return false;
        }
    }
    return true;
}

/* Start a component, or keep the last one for the next unit of it. */
static bool settle_component(const ParsedPart **first, const ParsedPart *part,
                             CpSnapshot *s, CpError *error)
{
    if (!is_annotated(part->reference)) {
        return project_error(error, "unannotated_reference",
            "A part has no final reference: ", part->reference);
    }
    if (*first != NULL && cp_text_is((*first)->reference, part->reference)) {
        return (bool)(same_component(s, *first, part)
            || project_error(error, "duplicate_reference",
                "Two parts have the same reference: ", part->reference));
    }
    CpSnapComponent *item = cp_snap_add_component(s);
    if (item == NULL) {
        return limit_error(error);
    }
    item->reference = cp_snap_store(s, part->reference);
    *first = part;
    return true;
}

static bool add_parts(const CpContext *c, CpSnapshot *s, CpNetlistWork *w,
                      CpError *error)
{
    const ParsedPart *first = NULL;
    cp_index_order(w->part_order, c->part_count, order_part, c);
    for (size_t i = 0U; i < c->part_count; ++i) {
        const ParsedPart *part = &c->parts[w->part_order[i]];
        if (is_virtual(part)) {
            continue;
        }
        if (!settle_component(&first, part, s, error)) {
            return false;
        }
        if (!add_unit(c, w->part_order[i], s)) {
            return limit_error(error);
        }
    }
    return true;
}

bool cp_netlist_hierarchy(const CpContext *context, CpSnapshot *snapshot,
                          CpNetlistWork *work, CpError *error)
{
    if (context == NULL || snapshot == NULL || work == NULL || error == NULL) {
        return false;
    }
    cp_snap_reset(snapshot);
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        CpSnapSheet *sheet = cp_snap_add_sheet(snapshot);
        if (sheet == NULL) {
            return limit_error(error);
        }
        sheet->path = cp_snap_store(snapshot, context->sheets[i].path);
        sheet->name = cp_snap_store(snapshot, context->sheets[i].name);
        sheet->file = cp_snap_store(snapshot, context->sheets[i].file);
    }
    if (!add_parts(context, snapshot, work, error)) {
        return false;
    }
    return snapshot->overflow ? limit_error(error) : true;
}

/* Text */

/* The last name of a path of any platform. */
static const char *base_name(const char *path)
{
    const char *base = path;
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        if (path[i] == '/' || path[i] == '\\') {
            base = &path[i + 1U];
        }
    }
    return base;
}

/* "Eeschema 10.0.8-..." names the release 10.0.8, but not 10.0.80. */
static bool names_release(const char *tool, const char *version) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char program[] = "Eeschema ";
    size_t at = 0U;
    while (program[at] != '\0' && tool[at] == program[at]) {
        at++;
    }
    if (program[at] != '\0') {
        return false;
    }
    size_t i = 0U;
    while (version[i] != '\0' && tool[at + i] == version[i]) {
        i++;
    }
    const char next = tool[at + i];
    return (bool)(version[i] == '\0' && next != '.'
                  && (next < '0' || next > '9'));
}

static bool ends_with(const char *text, const char *end) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t length = 0U;
    size_t tail = 0U;
    while (text[length] != '\0') {
        length++;
    }
    while (end[tail] != '\0') {
        tail++;
    }
    return (bool)(tail > 0U && tail <= length
                  && cp_text_is(&text[length - tail], end));
}

static bool malformed(const Netlist *n)
{
    return tool_error(n->error, "netlist_malformed",
        "KiCad wrote a netlist that is malformed or that Copperline does not know.");
}

static bool attribute(const Netlist *n, const char *name, char *out)
{
    return (bool)(cp_xml_attribute(&n->w->reader, name, out,
                                   (size_t)CP_NETLIST_TEXT_CAP)
                  || malformed(n));
}

static bool store(const Netlist *n, CpSnapText *target, const char *text)
{
    *target = cp_snap_store(n->s, text);
    return (bool)(!n->s->overflow || limit_error(n->error));
}

/* Sheets */

/* The netlist path has no UUID of the root sheet and ends with a slash. */
static int find_sheet(const Netlist *n, const char *path)
{
    const CpSnapshot *s = n->s;
    const char *root = cp_snap_text(s, s->sheets[0].path);
    char *full = n->w->value;
    CpText text;
    cp_text_init(&text, full, (size_t)CP_NETLIST_TEXT_CAP);
    cp_text_add(&text, root);
    cp_text_add(&text, path);
    if (text.failed || text.len < 2U || full[text.len - 1U] != '/') {
        return CP_SNAP_NONE;
    }
    full[text.len - 1U] = '\0';
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->sheets[i].path), full)) {
            return (int)i;
        }
    }
    return CP_SNAP_NONE;
}

static bool read_sheet(Netlist *n)
{
    if (!attribute(n, "tstamps", n->w->text)) {
        return false;
    }
    const int at = find_sheet(n, n->w->text);
    if (at < 0 || n->w->sheet_seen[at]) {
        return tool_error(n->error, "netlist_sheets_differ",
            "The netlist of KiCad has another sheet than the project files.");
    }
    n->w->sheet_seen[at] = true;
    n->sheets++;
    return true;
}

/* Components */

static bool open_component(Netlist *n)
{
    if (!attribute(n, "ref", n->w->text)) {
        return false;
    }
    n->component = cp_snap_find_reference(n->s, n->w->component_order,
                                          n->w->text);
    if (n->component < 0 || n->w->seen[n->component]) {
        return tool_error(n->error, "netlist_parts_differ",
            "The netlist of KiCad has another part than the project files.");
    }
    n->w->seen[n->component] = true;
    CpSnapComponent *item = &n->s->components[n->component];
    item->fields.start = n->s->field_count;
    item->fields.count = 0U;
    return true;
}

static bool read_library(const Netlist *n)
{
    CpNetlistWork *w = n->w;
    CpText id;
    if (!attribute(n, "lib", w->text) || !attribute(n, "part", w->name)) {
        return false;
    }
    cp_text_init(&id, w->value, sizeof w->value);
    cp_text_add(&id, w->text);
    cp_text_add(&id, w->text[0] == '\0' ? "" : ":");
    cp_text_add(&id, w->name);
    return id.failed ? limit_error(n->error)
        : store(n, &n->s->components[n->component].library, w->value);
}

/* KiCad writes each field of the user as a property with a value. A statement of
 * KiCad has a name only, so a field with the name of one is not a statement. */
static bool has_value(const CpXmlReader *r)
{
    for (size_t i = 0U; i < r->attribute_count; ++i) {
        if (cp_xml_is(r, &r->attributes[i].name, "value")) {
            return true;
        }
    }
    return false;
}

static bool read_property(const Netlist *n)
{
    CpSnapComponent *item = &n->s->components[n->component];
    if (!attribute(n, "name", n->w->text)) {
        return false;
    }
    if (has_value(&n->w->reader)) {
        return true;
    }
    item->fitted = (bool)(item->fitted && !cp_text_is(n->w->text, "dnp"));
    item->in_bom = (bool)(item->in_bom
                          && !cp_text_is(n->w->text, "exclude_from_bom"));
    item->on_board = (bool)(item->on_board
                            && !cp_text_is(n->w->text, "exclude_from_board"));
    return true;
}

/* The fields of the components are added in the order of the netlist, so the
 * range of each one is contiguous. The footprint has its own member. */
static bool add_field(const Netlist *n)
{
    CpSnapshot *s = n->s;
    if (!attribute(n, "name", n->w->name)) {
        return false;
    }
    if (cp_text_is(n->w->name, "Footprint")) {
        return true;
    }
    if (s->field_count >= (size_t)CP_SNAP_MAX_FIELDS) {
        return limit_error(n->error);
    }
    CpSnapField *field = &s->fields[s->field_count];
    field->value = 0U;
    s->field_count++;
    s->components[n->component].fields.count++;
    return store(n, &field->name, n->w->name);
}

/* Each UUID of the netlist must be a unit of the component in the files. */
static bool check_units(const Netlist *n)
{
    const CpSnapComponent *item = &n->s->components[n->component];
    char *text = n->w->text;
    size_t start = 0U;
    for (size_t i = 0U; i < (size_t)CP_NETLIST_TEXT_CAP; ++i) {
        const bool end = (bool)(text[i] == '\0');
        if (!end && text[i] != ' ' && text[i] != '\n' && text[i] != '\t') {
            continue;
        }
        text[i] = '\0';
        bool known = (bool)(i == start);
        for (size_t k = 0U; k < item->units.count && !known; ++k) {
            known = ends_with(cp_snap_text(n->s,
                n->s->units[item->units.start + k].path), &text[start]);
        }
        if (!known) {
            return tool_error(n->error, "netlist_parts_differ",
                "A part of the netlist of KiCad has another UUID than the project files.");
        }
        if (end) {
            return true;
        }
        start = i + 1U;
    }
    return malformed(n);
}

static bool open_component_child(const Netlist *n)
{
    const CpXmlReader *r = &n->w->reader;
    if (r->depth == 4U && cp_xml_inside(r, 4U, "libsource")) {
        return read_library(n);
    }
    if (r->depth == 4U && cp_xml_inside(r, 4U, "property")) {
        return read_property(n);
    }
    if (r->depth == 5U && cp_xml_inside(r, 4U, "fields")) {
        return add_field(n);
    }
    return true;
}

static bool component_text(const Netlist *n)
{
    const CpXmlReader *r = &n->w->reader;
    CpSnapshot *s = n->s;
    CpSnapComponent *item = &s->components[n->component];
    CpSnapText *target = NULL;
    if (r->depth == 4U && cp_xml_inside(r, 4U, "value")) {
        target = &item->value;
    } else if (r->depth == 4U && cp_xml_inside(r, 4U, "footprint")) {
        target = &item->footprint;
    } else if (r->depth == 5U && cp_xml_inside(r, 4U, "fields")
               && item->fields.count > 0U
               && !cp_text_is(n->w->name, "Footprint")) {
        target = &s->fields[s->field_count - 1U].value;
    }
    const bool units = (bool)(r->depth == 4U
                              && cp_xml_inside(r, 4U, "tstamps"));
    if (target == NULL && !units) {
        return true;
    }
    if (!cp_xml_decode(r, &r->span, n->w->text, sizeof n->w->text)) {
        return malformed(n);
    }
    return units ? check_units(n) : store(n, target, n->w->text);
}

/* Nets */

static bool open_net(Netlist *n)
{
    CpSnapNet *net = cp_snap_add_net(n->s);
    if (net == NULL) {
        return limit_error(n->error);
    }
    n->net = (int)(n->s->net_count - 1U);
    return (bool)(attribute(n, "name", n->w->text)
                  && store(n, &net->name, n->w->text)
                  && attribute(n, "class", n->w->text)
                  && store(n, &net->net_class, n->w->text));
}

/* KiCad adds "+no_connect" to the type of a pin with a no-connect mark. */
static bool split_type(char *type)
{
    static const char mark[] = "+no_connect";
    if (!ends_with(type, mark)) {
        return false;
    }
    size_t length = 0U;
    while (type[length] != '\0') {
        length++;
    }
    type[length - (sizeof mark - 1U)] = '\0';
    return true;
}

static bool read_node(const Netlist *n)
{
    CpNetlistWork *w = n->w;
    if (!attribute(n, "ref", w->text) || !attribute(n, "pin", w->name)
        || w->name[0] == '\0') {
        return malformed(n);
    }
    const int component = cp_snap_find_reference(n->s, w->component_order,
                                                 w->text);
    if (component < 0) {
        return tool_error(n->error, "netlist_parts_differ",
            "A net of KiCad has a pin of a part that the project files do not have.");
    }
    CpSnapPin *pin = cp_snap_add_pin(n->s);
    if (pin == NULL) {
        return limit_error(n->error);
    }
    pin->component = (size_t)component;
    pin->net = (size_t)n->net;
    n->s->nets[n->net].pins++;
    (void)cp_xml_attribute(&w->reader, "pinfunction", w->value,
                           sizeof w->value);
    if (!store(n, &pin->number, w->name)
        || !store(n, &pin->function, w->value)
        || !attribute(n, "pintype", w->text)) {
        return false;
    }
    /* A pin of this type has no mark, but it is also open on purpose. */
    pin->no_connect = (bool)(split_type(w->text)
                             || cp_text_is(w->text, "no_connect"));
    return store(n, &pin->type, w->text);
}

/* Document */

static bool open_section(Netlist *n)
{
    const CpXmlReader *r = &n->w->reader;
    if (r->depth == 1U) {
        char version[8];
        return (bool)((cp_xml_inside(r, 1U, "export")
                       && cp_xml_attribute(r, "version", version,
                                           sizeof version)
                       && cp_text_is(version, "E")) || malformed(n));
    }
    if (r->depth == 2U && cp_xml_inside(r, 2U, "components")) {
        n->has_components = true;
    }
    if (r->depth == 2U && cp_xml_inside(r, 2U, "nets")) {
        n->has_nets = true;
        return (bool)(n->has_components || malformed(n));
    }
    return true;
}

static bool open_element(Netlist *n)
{
    const CpXmlReader *r = &n->w->reader;
    if (r->depth < 3U) {
        return open_section(n);
    }
    if (cp_xml_inside(r, 2U, "design") && r->depth == 3U
        && cp_xml_inside(r, 3U, "sheet")) {
        return read_sheet(n);
    }
    if (cp_xml_inside(r, 2U, "components") && cp_xml_inside(r, 3U, "comp")) {
        return r->depth == 3U ? open_component(n) : open_component_child(n);
    }
    if (cp_xml_inside(r, 2U, "nets") && cp_xml_inside(r, 3U, "net")) {
        if (r->depth == 3U) {
            return open_net(n);
        }
        return r->depth == 4U && cp_xml_inside(r, 4U, "node") ? read_node(n)
                                                              : malformed(n);
    }
    return true;
}

static bool design_text(Netlist *n)
{
    const CpXmlReader *r = &n->w->reader;
    const bool source = cp_xml_inside(r, 3U, "source");
    const bool tool = cp_xml_inside(r, 3U, "tool");
    if (r->depth != 3U || (!source && !tool)) {
        return true;
    }
    if (!cp_xml_decode(r, &r->span, n->w->text, sizeof n->w->text)) {
        return malformed(n);
    }
    if (source) {
        n->source_ok = cp_text_is(base_name(n->w->text),
            cp_snap_text(n->s, n->s->sheets[0].file));
    } else {
        n->tool_ok = names_release(n->w->text, n->version);
    }
    return true;
}

static bool element_text(Netlist *n)
{
    const CpXmlReader *r = &n->w->reader;
    if (cp_xml_inside(r, 2U, "design")) {
        return design_text(n);
    }
    if (cp_xml_inside(r, 2U, "components") && cp_xml_inside(r, 3U, "comp")) {
        return component_text(n);
    }
    return true;
}

static bool read_document(Netlist *n)
{
    CpXmlReader *r = &n->w->reader;
    for (size_t i = 0U; i <= (size_t)CP_XML_MAX_EVENTS; ++i) {
        const CpXmlEvent event = cp_xml_next(r);
        bool good = true;
        if (event == CP_XML_OPEN) {
            good = open_element(n);
        } else if (event == CP_XML_TEXT) {
            good = element_text(n);
        } else if (event == CP_XML_END) {
            return true;
        } else if (event == CP_XML_LIMIT) {
            return limit_error(n->error);
        } else if (event == CP_XML_MALFORMED) {
            return malformed(n);
        }
        if (!good) {
            return false;
        }
    }
    return limit_error(n->error);
}

/* Remove the marked pins and keep the order of the file. */
static void remove_repeated(CpSnapshot *s)
{
    size_t kept = 0U;
    for (size_t i = 0U; i < s->pin_count; ++i) {
        if (s->pins[i].component < s->component_count) {
            s->pins[kept] = s->pins[i];
            kept++;
        }
    }
    s->pin_count = kept;
}

/* KiCad lists each stacked pin and each unit, so one pin of one net can occur
 * more than once. One pin on two nets has no single place in a comparison. */
static bool join_pins(const Netlist *n)
{
    CpSnapshot *s = n->s;
    const size_t *order = n->w->pin_order;
    cp_index_order(n->w->pin_order, s->pin_count, cp_snap_order_pin, s);
    size_t last = 0U;
    for (size_t i = 1U; i < s->pin_count; ++i) {
        CpSnapPin *pin = &s->pins[order[i]];
        const CpSnapPin *first = &s->pins[order[last]];
        if (first->component != pin->component
            || !cp_text_is(cp_snap_text(s, first->number),
                           cp_snap_text(s, pin->number))) {
            last = i;
        } else if (first->net != pin->net) {
            return project_error(n->error, "pin_on_two_nets",
                "One physical pin number is on two nets. Part: ",
                cp_snap_text(s, s->components[pin->component].reference));
        } else {
            s->nets[pin->net].pins--;
            pin->component = s->component_count;
        }
    }
    remove_repeated(s);
    return true;
}

static bool check_complete(const Netlist *n)
{
    if (!n->has_components || !n->has_nets) {
        return tool_error(n->error, "netlist_partial",
            "The netlist of KiCad has no list of parts or nets.");
    }
    if (!n->source_ok) {
        return tool_error(n->error, "netlist_other_source",
            "The netlist of KiCad names another root sheet.");
    }
    if (!n->tool_ok) {
        return tool_error(n->error, "netlist_other_release",
            "The netlist was not written by the selected KiCad release.");
    }
    if (n->sheets != n->s->sheet_count) {
        return tool_error(n->error, "netlist_sheets_differ",
            "The netlist of KiCad does not have each sheet of the project files.");
    }
    for (size_t i = 0U; i < n->s->component_count; ++i) {
        if (!n->w->seen[i]) {
            return tool_error(n->error, "netlist_parts_differ",
                "The netlist of KiCad does not have each part of the project files.");
        }
    }
    return true;
}

bool cp_netlist_read(const char *text, size_t length, const char *version,
                     CpSnapshot *snapshot, CpNetlistWork *work, CpError *error)
{
    if (text == NULL || version == NULL || version[0] == '\0'
        || snapshot == NULL || work == NULL || error == NULL
        || snapshot->sheet_count == 0U) {
        return false;
    }
    Netlist n = {.w = work, .s = snapshot, .error = error, .version = version,
                 .component = CP_SNAP_NONE, .net = CP_SNAP_NONE};
    cp_zero_bytes(work->seen, sizeof work->seen);
    cp_zero_bytes(work->sheet_seen, sizeof work->sheet_seen);
    cp_index_order(work->component_order, snapshot->component_count,
                   cp_snap_order_reference, snapshot);
    snapshot->all_fields = true;
    if (!cp_xml_init(&work->reader, text, length)) {
        return malformed(&n);
    }
    return (bool)(read_document(&n) && check_complete(&n) && join_pins(&n));
}
