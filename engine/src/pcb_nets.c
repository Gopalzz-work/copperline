#include "inspect.h"
#include "pcb.h"
#include "platform/platform.h"
#include "schem_text.h"
#include "text.h"

#include <string.h>

/* The KiCad name of each circuit net. The names come from the labels of the
 * sheets, and the nets from the pins. A name that is not clear is a refusal,
 * because a net without its class would lose its limits. */

typedef struct {
    CpPcbRun *run;
    const char *root;
    CpPcbFound *nets;
    bool *seen;
} Finder;

static bool refuse(const Finder *f, const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    return cp_pcb_refuse(f->run, reason, subject, message);
}

static const char *net_name(const Finder *f, size_t net)
{
    return f->run->rail.facts.graph.nets[net].name;
}

/* Files */

static bool read_text(const Finder *f, const char *name, char *text, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t limit, size_t *length)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, f->root, name)
                  && cp_project_read_bounded(f->root, path, text, limit, length)
                      == CP_READ_OK);
}

/* A part of the text of a sheet: a bracket, a word or a quoted text without its
 * quotation marks. */
typedef struct {
    const char *text;
    size_t length;
    size_t at; /* The end of the token. */
    size_t start;
    size_t count;
    bool quoted;
} Token;

static bool is_space(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static bool is_bracket(char c)
{
    return (bool)(c == '(' || c == ')');
}

static void read_quoted(Token *t)
{
    t->quoted = true;
    t->start = t->at + 1U;
    t->at = t->start;
    while (t->at < t->length && t->text[t->at] != '"') {
        t->at += t->text[t->at] == '\\' ? 2U : 1U;
    }
    t->at = t->at < t->length ? t->at : t->length;
    t->count = t->at - t->start;
    t->at += t->at < t->length ? 1U : 0U;
}

static bool next_token(Token *t)
{
    while (t->at < t->length && is_space(t->text[t->at])) {
        t->at++;
    }
    if (t->at >= t->length) {
        return false;
    }
    t->quoted = false;
    t->start = t->at;
    if (t->text[t->at] == '"') {
        read_quoted(t);
        return true;
    }
    t->at++;
    while (!is_bracket(t->text[t->start]) && t->at < t->length
           && !is_space(t->text[t->at]) && !is_bracket(t->text[t->at])
           && t->text[t->at] != '"') {
        t->at++;
    }
    t->count = t->at - t->start;
    return true;
}

static bool token_is(const Token *t, const char *word)
{
    size_t i = 0U;
    while (!t->quoted && i < t->count && word[i] == t->text[t->start + i]
           && word[i] != '\0') {
        i++;
    }
    return (bool)(!t->quoted && i == t->count && word[i] == '\0');
}

/* True for the name of a field that gives a net class: Netclass or Net Class.
 * An escape is not decoded, so a name with a backslash is also a class. */
static bool class_field(const Token *t)
{
    static const char word[] = "netclass";
    size_t match = 0U;
    for (size_t i = 0U; i < t->count; ++i) {
        const char c = t->text[t->start + i];
        if (c == '\\') {
            return true;
        }
        if (c == ' ' || c == '_') {
            continue;
        }
        const int lower = c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : (int)c;
        if (match >= sizeof word - 1U || lower != (int)word[match]) {
            return false;
        }
        match++;
    }
    return (bool)(match == sizeof word - 1U);
}

typedef struct {
    Token token;
    size_t depth;
    size_t owner; /* The depth of the open label or child sheet, or 0. */
    bool sheet;   /* The owner is a child sheet. */
    bool named;   /* The child sheet has its name. */
    bool filed;   /* The child sheet has its file. */
    bool open;    /* The token before this one is an open bracket. */
    bool name;    /* The next token is the name of a field. */
} Scan;

static bool is_label(const Token *t)
{
    static const char *const words[] = {"label", "global_label",
        "hierarchical_label", "directive_label", "netclass_flag"};
    bool found = false;
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        found = (bool)(found || token_is(t, words[i]));
    }
    return found;
}

static bool field_is(const Token *t, const char *word)
{
    const size_t length = strlen(word);
    return (bool)(t->count == length
        && memcmp(t->text + t->start, word, length) == 0);
}

/* KiCad uses the first field with the file of a child sheet, and it knows more
 * names for it. Thus each of the two necessary fields can occur one time. */
static bool sheet_field(Scan *s)
{
    const Token *t = &s->token;
    if (field_is(t, "Sheetname") && !s->named) {
        s->named = true;
        return true;
    }
    if (field_is(t, "Sheetfile") && !s->filed) {
        s->filed = true;
        return true;
    }
    return false;
}

/* The name of a field is after the word property, and KiCad can write the word
 * private between them. KiCad knows the class field of a label by its name in
 * each of its languages, so a label can have only the field that KiCad adds for
 * the sheet numbers. The result is the reason for a refusal, or NULL. */
static const char *scan_field(Scan *s)
{
    const Token *t = &s->token;
    const bool skip = (bool)(s->name && token_is(t, "private"));
    const bool field = (bool)(s->name && !skip);
    s->name = (bool)(skip || (s->open && token_is(t, "property")));
    if (!field) {
        return NULL;
    }
    if (s->owner != 0U && s->sheet) {
        return sheet_field(s) ? NULL : "unsupported_sheet_field";
    }
    const bool good = s->owner != 0U
        ? field_is(t, "Intersheetrefs") : (bool)!class_field(t);
    return good ? NULL : "net_class_in_sheet";
}

static void scan_depth(Scan *s)
{
    const Token *t = &s->token;
    const bool sheet = token_is(t, "sheet");
    if (s->open && s->owner == 0U && (sheet || is_label(t))) {
        s->owner = s->depth;
        s->sheet = sheet;
        s->named = false;
        s->filed = false;
    }
    s->open = token_is(t, "(");
    if (s->open) {
        s->depth++;
    }
    if (token_is(t, ")") && s->depth > 0U) {
        s->owner = s->depth == s->owner ? 0U : s->owner;
        s->depth--;
    }
}

/* A label with a class field adds a second class to its net. The limits of that
 * class can then replace those of the first one. KiCad ignores a line that
 * starts with a number sign, and the reader of the sheets does not. */
static bool read_sheet(void *context, const char *name, char *text, size_t cap,
                       size_t *length)
{
    const Finder *f = context;
    if (!read_text(f, name, text, cap, length)) {
        return false;
    }
    Scan s = {{text, *length, 0U, 0U, 0U, false}, 0U, 0U,
              false, false, false, false, false};
    for (size_t i = 0U; i < *length && next_token(&s.token); ++i) {
        if (!s.token.quoted && text[s.token.start] == '#') {
            return refuse(f, "comment_in_sheet", name,
                "The sheet has a comment line, which KiCad does not read. Save the sheet in KiCad to remove it.");
        }
        const char *reason = scan_field(&s);
        if (reason != NULL) {
            return refuse(f, reason, name,
                "A label or a child sheet has a field that can give a net class or another file. Only the constraint model can give the class of a net. Remove this field.");
        }
        scan_depth(&s);
    }
    return true;
}

static bool hash_text(const char *text, size_t length, char out[32])
{
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    return cp_hash_format(out, hash);
}

/* Manifest */

static const char *string_of(const CpJsonTree *tree, int object,
                             const char *key)
{
    int at = cp_json_tree_member(tree, object, key);
    const CpJsonNode *node = cp_json_tree_node(tree, at);
    return node != NULL && node->kind == CP_JSON_TOKEN_STRING
        ? cp_json_tree_text(tree, at) : "";
}

static int first_item(const CpJsonTree *tree, const char *key)
{
    const CpJsonNode *node =
        cp_json_tree_node(tree, cp_json_tree_member(tree, 0, key));
    return node != NULL && node->kind == CP_JSON_TOKEN_ARRAY_BEGIN
        ? node->first : CP_JSON_TREE_NONE;
}

static bool take_references(const Finder *f, const CpJsonTree *tree)
{
    const CpCircuitGraph *graph = &f->run->rail.facts.graph;
    size_t count = 0U;
    int at = first_item(tree, "components");
    for (size_t i = 0U; i < (size_t)CP_JSON_TREE_MAX_NODES && at >= 0; ++i) {
        int component = cp_circuit_find_component_id(
            graph, string_of(tree, at, "component"));
        const char *reference = string_of(tree, at, "reference");
        if (component < 0 || reference[0] == '\0'
            || !cp_copy(f->run->references[component], (size_t)CP_NAME_CAP,
                        reference)) {
            return refuse(f, "invalid_manifest", reference,
                "A component of the manifest is not in the circuit.");
        }
        count++;
        at = cp_json_tree_node(tree, at)->next;
    }
    return count == graph->component_count
        ? true : refuse(f, "invalid_manifest", "components",
            "The manifest does not have each component of the circuit.");
}

static const char *file_hash(const CpRailFacts *facts, const char *role)
{
    for (size_t i = 0U; i < facts->file_count; ++i) {
        if (cp_text_is(facts->files[i].role, role)) {
            return facts->files[i].hash;
        }
    }
    return "";
}

static bool project_file(const Finder *f, const char *extension,
                         char out[CP_NAME_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_NAME_CAP);
    cp_text_add(&text, f->run->project.project);
    cp_text_add(&text, extension);
    return (bool)!text.failed;
}

/* The output replaces the project file, so this file must be as generated. */
static bool project_unchanged(const Finder *f, const CpJsonTree *tree)
{
    char name[CP_NAME_CAP] = {0};
    char hash[32] = {0};
    size_t length = 0U;
    if (!project_file(f, ".kicad_pro", name)
        || !read_text(f, name, f->run->readback, (size_t)CP_MAX_PROJECT_BYTES,
                      &length)
        || !hash_text(f->run->readback, length, hash)) {
        return refuse(f, "unreadable_input", name,
                      "The project file cannot be read.");
    }
    int at = first_item(tree, "files");
    for (size_t i = 0U; i < (size_t)CP_JSON_TREE_MAX_NODES && at >= 0; ++i) {
        if (cp_text_is(string_of(tree, at, "name"), name)
            && cp_text_is(string_of(tree, at, "hash"), hash)) {
            return true;
        }
        at = cp_json_tree_node(tree, at)->next;
    }
    return refuse(f, "edited_project", name,
        "The project file changed after the generation. Its settings would be lost.");
}

static bool no_rules(const Finder *f)
{
    char name[CP_NAME_CAP] = {0};
    char path[CP_PATH_CAP] = {0};
    if (!project_file(f, ".kicad_dru", name)
        || !cp_path_join(path, f->root, name)) {
        return refuse(f, "limit_exceeded", name, "The path is too long.");
    }
    return cp_platform_entry_kind(path) == CP_ENTRY_NONE
        ? true : refuse(f, "existing_rules", name,
            "The project already has custom rules. Copperline does not replace them.");
}

static bool load_manifest(Finder *f)
{
    static const char name[] = "copperline-schematic.json";
    CpPcbRun *run = f->run;
    CpJsonTree *tree = &run->rail.work.tree;
    size_t length = 0U;
    if (!read_text(f, name, run->text, (size_t)CP_JSON_TREE_MAX_BYTES, &length)
        || cp_json_tree_parse(tree, run->text, length) != CP_JSON_TREE_OK
        || !cp_text_is(string_of(tree, 0, "schema"),
                       "copperline.schematic-manifest.v1")) {
        return refuse(f, "invalid_manifest", name,
            "The directory does not have a manifest of the command copperline generate schematic.");
    }
    const char *stem = string_of(tree, 0, "project");
    int input = cp_json_tree_member(tree, 0, "input");
    if (!cp_schem_stem_ok(stem)
        || !cp_copy(run->project.project, sizeof run->project.project, stem)
        || !hash_text(run->text, length, run->manifest_hash)) {
        return refuse(f, "invalid_manifest", name,
                      "The manifest does not have a valid project name.");
    }
    /* The plan tells which parts are fitted, and thus the currents. */
    if (!cp_text_is(string_of(tree, input, "circuit_hash"),
                    file_hash(&run->rail.facts, "circuit"))
        || !cp_text_is(string_of(tree, input, "plan_hash"),
                       file_hash(&run->rail.facts, "plan"))) {
        return refuse(f, "stale_project", name,
            "The project comes from another circuit file or plan than the rail model.");
    }
    return (bool)(take_references(f, tree) && project_unchanged(f, tree)
                  && no_rules(f));
}

/* Pins */

static int component_of(const Finder *f, const char *reference)
{
    size_t count = f->run->rail.facts.graph.component_count;
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(f->run->references[i], reference)) {
            return (int)i;
        }
    }
    return CP_PCB_NONE;
}

static const char *reference_in(const CpReadProject *p, const CpReadSymbol *s,
                                const char *path)
{
    for (size_t i = 0U; i < s->uses.count; ++i) {
        const CpReadUse *use = &p->uses[s->uses.start + i];
        if (cp_text_is(use->path, path)) {
            return use->reference;
        }
    }
    return "";
}

static int net_of_node(const Finder *f, unsigned node)
{
    size_t count = f->run->rail.facts.graph.net_count;
    for (size_t i = 0U; i < count; ++i) {
        if (f->nets[i].found && f->nets[i].node == node) {
            return (int)i;
        }
    }
    return CP_PCB_NONE;
}

typedef struct {
    int component;
    const char *number;
    unsigned node;
} PinAt;

/* The first step: the circuit gives the net of each node. */
static bool take_pin(Finder *f, const PinAt *at)
{
    const CpRailFacts *facts = &f->run->rail.facts;
    int pin = cp_rail_pin(facts, at->component, at->number);
    if (pin < 0 || facts->graph.pins[pin].net_index < 0 || f->seen[pin]) {
        return true;
    }
    size_t net = (size_t)facts->graph.pins[pin].net_index;
    CpPcbFound *found = &f->nets[net];
    f->seen[pin] = true;
    found->pins++;
    if (!found->found) {
        int other = net_of_node(f, at->node);
        found->found = true;
        found->node = at->node;
        return other < 0
            ? true : refuse(f, "different_connection", net_name(f, net),
                            "The sheets connect this net to another net.");
    }
    return found->node == at->node
        ? true : refuse(f, "different_connection", net_name(f, net),
                        "The sheets divide this net.");
}

/* The second step: no other pin is on a net. An extra pad of a known component
 * is not in the circuit, and it is acceptable. */
static bool check_pin(Finder *f, const PinAt *at)
{
    const CpRailFacts *facts = &f->run->rail.facts;
    int net = net_of_node(f, at->node);
    if (net < 0) {
        return true;
    }
    if (at->component < 0) {
        return refuse(f, "different_connection", net_name(f, (size_t)net),
            "The sheets connect a component that is not in the circuit.");
    }
    int pin = cp_rail_pin(facts, at->component, at->number);
    return pin < 0 || facts->graph.pins[pin].net_index == net
        ? true : refuse(f, "different_connection", net_name(f, (size_t)net),
                        "The sheets connect another pin to this net.");
}

typedef bool (*PinStep)(Finder *f, const PinAt *at);

static bool symbol_pins(Finder *f, size_t instance, size_t symbol, // NOLINT(bugprone-easily-swappable-parameters)
                        PinStep step)
{
    CpReadProject *p = &f->run->project;
    const CpReadSymbol *s = &p->symbols[symbol];
    const CpReadDefinition *d = &p->definitions[s->definition];
    if (d->power) {
        return true;
    }
    const char *reference = reference_in(p, s, p->instances[instance].path);
    const int component = component_of(f, reference);
    if (component >= 0
        && s->fitted != f->run->rail.facts.components[component].fitted) {
        return refuse(f, "different_parts", reference,
            "The sheet and the plan do not agree if this part is fitted. The currents are those of the plan.");
    }
    for (size_t i = 0U; i < d->pins.count; ++i) {
        const CpReadPin *pin = &p->pins[d->pins.start + i];
        if (!cp_read_pin_used(pin, s->unit)) {
            continue;
        }
        const PinAt at = {component, pin->number,
                          cp_read_pin_net(p, instance, symbol, i)};
        if (!step(f, &at)) {
            return false;
        }
    }
    return true;
}

static bool instance_pins(Finder *f, size_t instance, PinStep step)
{
    const CpReadProject *p = &f->run->project;
    const CpReadRange symbols = p->files[p->instances[instance].file].symbols;
    for (size_t i = 0U; i < symbols.count; ++i) {
        if (!symbol_pins(f, instance, symbols.start + i, step)) {
            return false;
        }
    }
    return true;
}

static bool each_pin(Finder *f, PinStep step)
{
    for (size_t i = 0U; i < f->run->project.instance_count; ++i) {
        if (!instance_pins(f, i, step)) {
            return false;
        }
    }
    return true;
}

static bool all_pins_found(const Finder *f)
{
    const CpCircuitGraph *graph = &f->run->rail.facts.graph;
    for (size_t i = 0U; i < graph->net_count; ++i) {
        if (f->nets[i].pins != (size_t)graph->nets[i].pin_count) {
            return refuse(f, "different_connection", net_name(f, i),
                          "The sheets do not have each pin of this net.");
        }
    }
    return true;
}

/* Names */

/* KiCad writes the character / of a label as {slash}. */
static void add_label(CpText *out, const char *label)
{
    for (size_t i = 0U; label[i] != '\0'; ++i) {
        if (label[i] == '/') {
            cp_text_add(out, "{slash}");
        } else {
            cp_text_char(out, label[i]);
        }
    }
}

/* The names of the sheets from the root to this instance. Return the depth, or
 * a value above the limit for a name that is not supported. */
static size_t add_sheets(const CpReadProject *p, size_t instance, CpText *out)
{
    size_t chain[CP_READ_MAX_FILES];
    size_t depth = 0U;
    int at = (int)instance;
    while (at > 0 && depth < (size_t)CP_READ_MAX_FILES) {
        chain[depth] = p->instances[at].child;
        at = p->instances[at].parent;
        depth++;
    }
    cp_text_char(out, '/');
    for (size_t i = depth; i > 0U; --i) {
        const char *name = p->children[chain[i - 1U]].name;
        for (size_t k = 0U; name[k] != '\0'; ++k) {
            out->failed = (bool)(out->failed || name[k] == '/'
                                 || name[k] == '{' || name[k] == '$');
        }
        cp_text_add(out, name);
        cp_text_char(out, '/');
    }
    return depth;
}

static void take_name(Finder *f, size_t net, const char *name)
{
    CpPcbFound *found = &f->nets[net];
    (void)cp_copy(f->run->nets[net].name, sizeof f->run->nets[net].name, name);
    found->ambiguous = false;
}

/* A global name goes before each local name. */
static bool global_name(Finder *f, unsigned node, const char *label)
{
    char name[CP_PCB_KICAD_NAME_CAP] = {0};
    int net = net_of_node(f, node);
    if (net < 0) {
        return true;
    }
    CpText text;
    cp_text_init(&text, name, sizeof name);
    add_label(&text, label);
    CpPcbFound *found = &f->nets[net];
    if (found->global && !cp_text_is(f->run->nets[net].name, name)) {
        return refuse(f, "ambiguous_net_name", net_name(f, (size_t)net),
                      "The net has more than one global name.");
    }
    take_name(f, (size_t)net, name);
    found->global = true;
    return text.failed ? refuse(f, "limit_exceeded", label,
                                "The net name is too long.") : true;
}

/* The label of the sheet nearest to the root gives the name. */
static bool local_name(Finder *f, size_t instance, size_t point)
{
    CpReadProject *p = &f->run->project;
    const CpReadPoint *item = &p->points[point];
    char name[CP_PCB_KICAD_NAME_CAP] = {0};
    const CpPcbRank rank = item->kind == CP_POINT_LABEL ? CP_PCB_RANK_LABEL : CP_PCB_RANK_PORT;
    int net = net_of_node(f, cp_read_point_net(p, instance, point));
    if (net < 0 || f->nets[net].global) {
        return true;
    }
    CpText text;
    cp_text_init(&text, name, sizeof name);
    size_t depth = add_sheets(p, instance, &text);
    add_label(&text, item->name);
    if (text.failed) {
        return refuse(f, "unsupported_net_name", net_name(f, (size_t)net),
            "A sheet name of the net has a character that is not supported, or the name is too long.");
    }
    CpPcbFound *found = &f->nets[net];
    if (found->rank == CP_PCB_RANK_NONE || depth < found->depth
        || (depth == found->depth && rank > found->rank)) {
        found->rank = rank;
        found->depth = depth;
        take_name(f, (size_t)net, name);
    } else if (depth == found->depth && rank == found->rank
               && !cp_text_is(f->run->nets[net].name, name)) {
        found->ambiguous = true;
    }
    return true;
}

static bool point_name(Finder *f, size_t instance, size_t point)
{
    CpReadProject *p = &f->run->project;
    switch (p->points[point].kind) {
    case CP_POINT_GLOBAL:
        return global_name(f, cp_read_point_net(p, instance, point),
                           p->points[point].name);
    case CP_POINT_LABEL:
    case CP_POINT_PORT:
    case CP_POINT_SHEET_PIN: return local_name(f, instance, point);
    case CP_POINT_JUNCTION:
    case CP_POINT_NO_CONNECT:
    default: return true;
    }
}

/* A power symbol gives its value as a global name. */
static bool power_name(Finder *f, size_t instance, size_t symbol) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpReadProject *p = &f->run->project;
    const CpReadSymbol *s = &p->symbols[symbol];
    const CpReadDefinition *d = &p->definitions[s->definition];
    if (!d->power || d->pins.count == 0U
        || p->pins[d->pins.start].type != CP_PIN_POWER_IN) {
        return true;
    }
    return global_name(f, cp_read_pin_net(p, instance, symbol, 0U), s->value);
}

static bool instance_names(Finder *f, size_t instance)
{
    const CpReadProject *p = &f->run->project;
    const CpReadSheet *file = &p->files[p->instances[instance].file];
    for (size_t i = 0U; i < file->symbols.count; ++i) {
        if (!power_name(f, instance, file->symbols.start + i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < file->points.count; ++i) {
        if (!point_name(f, instance, file->points.start + i)) {
            return false;
        }
    }
    return true;
}

/* KiCad replaces words such as {lt} in a label. After ~, ^ and _ the bracket
 * is a text style, and {slash} is the form that KiCad uses for a slash. */
static bool replaced_word(const char *name, size_t at)
{
    static const char slash[] = "{slash}";
    if (name[at] != '{'
        || (at > 0U && (name[at - 1U] == '~' || name[at - 1U] == '^'
                        || name[at - 1U] == '_'))) {
        return false;
    }
    for (size_t i = 0U; slash[i] != '\0'; ++i) {
        if (name[at + i] != slash[i]) {
            return true;
        }
    }
    return false;
}

static bool name_clear(const Finder *f, size_t net)
{
    const CpPcbFound *found = &f->nets[net];
    const char *name = f->run->nets[net].name;
    if (!found->global && (found->rank != CP_PCB_RANK_LABEL || found->ambiguous)) {
        return refuse(f, "ambiguous_net_name", net_name(f, net),
            "The sheet nearest to the root does not have one label for this net.");
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (name[i] == '\\' || name[i] == '"' || name[i] == '\'') {
            return refuse(f, "unsupported_net_name", net_name(f, net),
                "A KiCad rule cannot name a net with a quotation mark or a backslash.");
        }
        /* KiCad replaces a text variable, and then the name is another one.
         * An incomplete variable disables the whole rule file. */
        if ((name[i] == '$' || name[i] == '@') && name[i + 1U] == '{') {
            return refuse(f, "unsupported_net_name", net_name(f, net),
                "KiCad reads ${ and @{ in a net name as the start of a variable.");
        }
        if (replaced_word(name, i)) {
            return refuse(f, "unsupported_net_name", net_name(f, net),
                "KiCad replaces a word in brackets, such as {lt}, in a net name.");
        }
    }
    for (size_t i = 0U; i < net; ++i) {
        if (cp_text_is(f->run->nets[i].name, name)) {
            return refuse(f, "ambiguous_net_name", net_name(f, net),
                          "Two nets have the same KiCad name.");
        }
    }
    return true;
}

static bool find_names(Finder *f)
{
    const CpCircuitGraph *graph = &f->run->rail.facts.graph;
    for (size_t i = 0U; i < f->run->project.instance_count; ++i) {
        if (!instance_names(f, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < graph->net_count; ++i) {
        if (graph->nets[i].pin_count > 0U && !name_clear(f, i)) {
            return false;
        }
    }
    return true;
}

/* A rule for one net compares its name. KiCad ignores the case of the letters
 * there, and the characters * and ? are wildcards. */
static bool rule_name_clear(const Finder *f, size_t net)
{
    const char *name = f->run->nets[net].name;
    size_t count = f->run->rail.facts.graph.net_count;
    if (name[0] == '\0') {
        return refuse(f, "unsupported_net_name", net_name(f, net),
                      "The net has no pin, so a rule cannot name it.");
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (name[i] == '*' || name[i] == '?') {
            return refuse(f, "unsupported_net_name", net_name(f, net),
                "A KiCad rule for one net cannot have a wildcard character in the name.");
        }
    }
    for (size_t i = 0U; i < count; ++i) {
        if (i != net && cp_schem_same_name(f->run->nets[i].name, name)) {
            return refuse(f, "unsupported_net_name", net_name(f, net),
                "A KiCad rule for one net also applies to a net that differs only in the case of the letters.");
        }
    }
    return true;
}

static bool obligation_names_clear(const Finder *f, const CpPcbObligation *o)
{
    const CpPcbModel *m = &f->run->model;
    if (!o->limits[CP_PCB_MAX_TRACK].stated
        && !o->limits[CP_PCB_MAX_SKEW].stated
        && !o->limits[CP_PCB_MAX_VIAS].stated) {
        return true;
    }
    for (size_t i = 0U; i < o->nets.count; ++i) {
        int net = cp_circuit_find_net(&f->run->rail.facts.graph,
                                      m->nets[o->nets.start + i]);
        if (net < 0 || !rule_name_clear(f, (size_t)net)) {
            return false;
        }
    }
    return true;
}

static bool rule_names_clear(const Finder *f)
{
    const CpPcbModel *m = &f->run->model;
    for (size_t i = 0U; i < m->obligation_count; ++i) {
        if (!obligation_names_clear(f, &m->obligations[i])) {
            return false;
        }
    }
    return true;
}

static bool load_sheets(Finder *f)
{
    CpPcbRun *run = f->run;
    char name[CP_STEM_CAP] = {0};
    const CpReadSource source = {read_sheet, f};
    CpSchemError *error = &run->project_error;
    (void)cp_copy(name, sizeof name, run->project.project);
    /* A refusal of read_sheet is the first error, and it stays. */
    return cp_read_project(&run->project, name, &source, error)
            && cp_read_connect(&run->project, error)
        ? true : refuse(f, error->error.reason, error->subject,
                        error->error.message);
}

bool cp_pcb_nets_find(const char *root, CpPcbRun *run)
{
    Finder f = {NULL, NULL, NULL, NULL};
    if (root == NULL || run == NULL) {
        return false;
    }
    cp_zero_bytes(run->nets, sizeof run->nets);
    cp_zero_bytes(run->references, sizeof run->references);
    cp_zero_bytes(run->found, sizeof run->found);
    cp_zero_bytes(run->seen, sizeof run->seen);
    f.run = run;
    f.root = root;
    f.nets = run->found;
    f.seen = run->seen;
    return (bool)(load_manifest(&f) && load_sheets(&f)
                  && each_pin(&f, take_pin) && all_pins_found(&f)
                  && each_pin(&f, check_pin) && find_names(&f)
                  && rule_names_clear(&f));
}
