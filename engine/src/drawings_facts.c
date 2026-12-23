#include "drawings.h"
#include "text.h"

/* What a person states about connectors and nets. KiCad does not have these
 * facts, so the review shows each one with its source, or as unknown. A fact
 * that disagrees with the netlist is an error of the review. */

typedef struct {
    const char *key;
    char *out;
    size_t cap;
    bool required;
} TextField;

typedef bool (*ReadItem)(CpDrawings *r, int node);

static bool fail(CpDrawings *r, int node, const char *reason)
{
    char path[CP_NAME_CAP];
    cp_json_tree_path(&r->tree, node, path, sizeof path);
    return cp_drawings_refuse(r, reason, path,
        "The facts file has a member that this version does not permit. See docs/review-drawings.md.");
}

static const CpJsonNode *of_kind(const CpDrawings *r, int node, // NOLINT(bugprone-easily-swappable-parameters)
                                 CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(&r->tree, node);
    return found != NULL && found->kind == kind ? found : NULL;
}

static bool known(CpDrawings *r, int object, const char *const *keys,
                  size_t count)
{
    const CpJsonNode *node = of_kind(r, object, CP_JSON_TOKEN_OBJECT_BEGIN);
    if (node == NULL) {
        return fail(r, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        bool found = false;
        for (size_t k = 0U; k < count && !found; ++k) {
            found = cp_text_is(cp_json_tree_key(&r->tree, child), keys[k]);
        }
        if (!found) {
            return fail(r, child, "unsupported_field");
        }
        child = cp_json_tree_node(&r->tree, child)->next;
    }
    return true;
}

/* A fact is one line of clean text, or it is not there. */
static bool read_texts(CpDrawings *r, int object, const TextField *fields,
                       size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const int node = cp_json_tree_member(&r->tree, object, fields[i].key);
        if (node < 0 && !fields[i].required) {
            continue;
        }
        if (node < 0) {
            return fail(r, object, "missing_field");
        }
        if (of_kind(r, node, CP_JSON_TOKEN_STRING) == NULL) {
            return fail(r, node, "malformed_field");
        }
        const char *text = cp_json_tree_text(&r->tree, node);
        if (text[0] == '\0'
            || !cp_text_clean(text, fields[i].cap, CP_TEXT_NAME)) {
            return fail(r, node, "invalid_value");
        }
        (void)cp_copy(fields[i].out, fields[i].cap, text);
    }
    return true;
}

static bool read_items(CpDrawings *r, int object, const char *key, ReadItem read)
{
    const int array = cp_json_tree_member(&r->tree, object, key);
    if (array < 0) {
        return true;
    }
    const CpJsonNode *node = of_kind(r, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(r, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read(r, child)) {
            return false;
        }
        child = cp_json_tree_node(&r->tree, child)->next;
    }
    return true;
}

/* A verified fact has a source. A disputed fact has the reason. */
static bool read_state(CpDrawings *r, int node, CpRvContact *contact)
{
    const int at = cp_json_tree_member(&r->tree, node, "status");
    contact->state = CP_FACT_STATED;
    if (at < 0) {
        return contact->dispute[0] == '\0' ? true
                                           : fail(r, node, "missing_field");
    }
    const char *state = of_kind(r, at, CP_JSON_TOKEN_STRING) == NULL ? ""
        : cp_json_tree_text(&r->tree, at);
    if (cp_text_is(state, "verified")) {
        contact->state = CP_FACT_VERIFIED;
        return contact->source[0] != '\0' && contact->dispute[0] == '\0'
            ? true : fail(r, node, "missing_field");
    }
    if (cp_text_is(state, "disputed")) {
        contact->state = CP_FACT_DISPUTED;
        return contact->dispute[0] != '\0' ? true
                                           : fail(r, node, "missing_field");
    }
    return cp_text_is(state, "stated") && contact->dispute[0] == '\0' ? true
        : fail(r, at, "invalid_value");
}

static bool read_contact(CpDrawings *r, int node)
{
    static const char *const keys[] = {"pin", "net", "socket", "harness",
        "destination", "range", "test_point", "source", "status", "dispute"};
    CpRvFacts *f = &r->facts;
    CpRvConnector *connector = &f->connectors[f->connector_count - 1U];
    if (f->contact_count >= (size_t)CP_RV_MAX_CONTACTS) {
        return fail(r, node, "limit_exceeded");
    }
    CpRvContact *c = &f->contacts[f->contact_count];
    cp_zero_bytes(c, sizeof *c);
    c->snap_pin = CP_RV_NONE;
    const TextField fields[] = {{"pin", c->pin, sizeof c->pin, true},
        {"net", c->net, sizeof c->net, false},
        {"socket", c->socket, sizeof c->socket, false},
        {"harness", c->harness, sizeof c->harness, false},
        {"destination", c->destination, sizeof c->destination, false},
        {"range", c->range, sizeof c->range, false},
        {"test_point", c->test_point, sizeof c->test_point, false},
        {"source", c->source, sizeof c->source, false},
        {"dispute", c->dispute, sizeof c->dispute, false}};
    if (!known(r, node, keys, sizeof keys / sizeof keys[0])
        || !read_texts(r, node, fields, sizeof fields / sizeof fields[0])
        || !read_state(r, node, c)) {
        return false;
    }
    for (size_t i = 0U; i < connector->contact_count; ++i) {
        if (cp_text_is(f->contacts[connector->contact_start + i].pin,
                       c->pin)) {
            return fail(r, node, "duplicate_item");
        }
    }
    f->contact_count++;
    connector->contact_count++;
    return true;
}

static bool read_connector(CpDrawings *r, int node)
{
    static const char *const keys[] = {"reference", "view", "mate", "source",
                                       "pins"};
    CpRvFacts *f = &r->facts;
    if (f->connector_count >= (size_t)CP_RV_MAX_CONNECTORS) {
        return fail(r, node, "limit_exceeded");
    }
    CpRvConnector *c = &f->connectors[f->connector_count];
    cp_zero_bytes(c, sizeof *c);
    c->contact_start = f->contact_count;
    c->component = CP_RV_NONE;
    const TextField fields[] = {
        {"reference", c->reference, sizeof c->reference, true},
        {"view", c->view, sizeof c->view, false},
        {"mate", c->mate, sizeof c->mate, false},
        {"source", c->source, sizeof c->source, false}};
    if (!known(r, node, keys, sizeof keys / sizeof keys[0])
        || !read_texts(r, node, fields, sizeof fields / sizeof fields[0])) {
        return false;
    }
    for (size_t i = 0U; i < f->connector_count; ++i) {
        if (cp_text_is(f->connectors[i].reference, c->reference)) {
            return fail(r, node, "duplicate_item");
        }
    }
    f->connector_count++;
    return read_items(r, node, "pins", read_contact);
}

static bool read_net(CpDrawings *r, int node)
{
    static const char *const keys[] = {"net", "range", "source"};
    CpRvFacts *f = &r->facts;
    if (f->net_count >= (size_t)CP_RV_MAX_NET_FACTS) {
        return fail(r, node, "limit_exceeded");
    }
    CpRvNetFact *n = &f->nets[f->net_count];
    cp_zero_bytes(n, sizeof *n);
    n->snap_net = CP_RV_NONE;
    const TextField fields[] = {{"net", n->net, sizeof n->net, true},
        {"range", n->range, sizeof n->range, true},
        {"source", n->source, sizeof n->source, false}};
    if (!known(r, node, keys, sizeof keys / sizeof keys[0])
        || !read_texts(r, node, fields, sizeof fields / sizeof fields[0])) {
        return false;
    }
    for (size_t i = 0U; i < f->net_count; ++i) {
        if (cp_text_is(f->nets[i].net, n->net)) {
            return fail(r, node, "duplicate_item");
        }
    }
    f->net_count++;
    return true;
}

static bool read_paper(CpDrawings *r)
{
    const int node = cp_json_tree_member(&r->tree, 0, "print_paper");
    if (node < 0) {
        return true;
    }
    const char *text = of_kind(r, node, CP_JSON_TOKEN_STRING) == NULL ? ""
        : cp_json_tree_text(&r->tree, node);
    int64_t width = 0;
    int64_t height = 0;
    return cp_rv_paper(text, &width, &height)
        ? cp_copy(r->facts.print_paper, sizeof r->facts.print_paper, text)
        : fail(r, node, "invalid_value");
}

static bool read_document(CpDrawings *r)
{
    static const char *const keys[] = {"schema", "print_paper", "connectors",
                                       "nets"};
    if (!known(r, 0, keys, sizeof keys / sizeof keys[0])) {
        return false;
    }
    const int schema = cp_json_tree_member(&r->tree, 0, "schema");
    if (schema < 0 || of_kind(r, schema, CP_JSON_TOKEN_STRING) == NULL
        || !cp_text_is(cp_json_tree_text(&r->tree, schema),
                       "copperline.review-facts.v1")) {
        return fail(r, schema < 0 ? 0 : schema, "unsupported_schema");
    }
    return (bool)(read_paper(r)
                  && read_items(r, 0, "connectors", read_connector)
                  && read_items(r, 0, "nets", read_net));
}

bool cp_drawings_facts_read(CpDrawings *drawings, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *text, size_t length)
{
    cp_zero_bytes(&drawings->facts, sizeof drawings->facts);
    if (cp_json_tree_parse(&drawings->tree, text, length) != CP_JSON_TREE_OK) {
        return cp_drawings_refuse(drawings, "malformed_facts", subject,
            "The facts file is not JSON that this version can read.");
    }
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    drawings->facts.given = true;
    return (bool)(cp_hash_format(drawings->facts.digest, hash)
                  && read_document(drawings));
}

bool cp_drawings_facts_load(CpDrawings *drawings, const char *file)
{
    /* The text of the tree is a copy, so this buffer is only for the read. */
    static char text[CP_JSON_TREE_MAX_BYTES + 1];
    char path[CP_PATH_CAP];
    size_t length = 0U;
    cp_zero_bytes(&drawings->facts, sizeof drawings->facts);
    if (file == NULL) {
        return true;
    }
    if (!cp_platform_canonical(path, file)
        || cp_project_read_bounded(NULL, path, text,
                                   (size_t)CP_JSON_TREE_MAX_BYTES, &length)
            != CP_READ_OK) {
        return cp_drawings_refuse(drawings, "unreadable_facts", file,
            "The facts file cannot be read, or it is larger than 256 KiB.");
    }
    return cp_drawings_facts_read(drawings, file, text, length);
}

/* Classes of components */

static bool has_prefix(const char *reference, const char *prefix)
{
    size_t i = 0U;
    while (prefix[i] != '\0' && reference[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0' && reference[i] >= '0'
                  && reference[i] <= '9');
}

bool cp_drawings_is_connector(const char *reference)
{
    static const char *const prefixes[] = {"J", "P", "X", "CN", "CON"};
    for (size_t i = 0U; i < sizeof prefixes / sizeof prefixes[0]; ++i) {
        if (has_prefix(reference, prefixes[i])) {
            return true;
        }
    }
    return false;
}

bool cp_drawings_is_test_point(const char *reference)
{
    return has_prefix(reference, "TP");
}

/* Comparison with the netlist */

static void report(CpDrawings *r, CpRvRule rule, const char *object, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *other)
{
    CpRvFinding finding;
    cp_zero_bytes(&finding, sizeof finding);
    finding.rule = rule;
    finding.instance = CP_RV_NONE;
    finding.object = cp_drawings_keep(r, object);
    finding.other = cp_drawings_keep(r, other);
    cp_drawings_find(r, &finding);
}

static int find_component(const CpSnapshot *s, const char *reference)
{
    for (size_t i = 0U; i < s->component_count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->components[i].reference),
                       reference)) {
            return (int)i;
        }
    }
    return CP_RV_NONE;
}

static int find_pin(const CpDrawings *r, int component, const char *number)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    for (size_t k = r->pin_start[component]; k < r->pin_start[component + 1];
         ++k) {
        const size_t pin = r->pin_order[k];
        if (cp_text_is(cp_snap_text(s, s->pins[pin].number), number)) {
            return (int)pin;
        }
    }
    return CP_RV_NONE;
}

/* A name with a slash is the full name. A name without one can be the last part
 * of the name of exactly one net. */
static int find_net(const CpSnapshot *s, const char *name)
{
    int found = CP_RV_NONE;
    size_t count = 0U;
    for (size_t i = 0U; i < s->net_count; ++i) {
        const char *net = cp_snap_text(s, s->nets[i].name);
        if (cp_drawings_same_name(net, name)) {
            return (int)i;
        }
        if (cp_drawings_net_is(net, name)) {
            found = (int)i;
            count++;
        }
    }
    return count == 1U ? found : CP_RV_NONE;
}

static bool on_net(const CpDrawings *r, int component, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    for (size_t k = r->pin_start[component]; k < r->pin_start[component + 1];
         ++k) {
        if (s->pins[r->pin_order[k]].net == net) {
            return true;
        }
    }
    return false;
}

static CpRvName contact_name(CpDrawings *r, const CpRvConnector *connector,
                             const CpRvContact *contact)
{
    const CpRvName pin = cp_drawings_keep_two(r, connector->reference, ".");
    return cp_drawings_keep_two(r, cp_drawings_word(r, pin), contact->pin);
}

static void join_contact(CpDrawings *r, const CpRvConnector *connector,
                         CpRvContact *contact)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const CpRvName name = contact_name(r, connector, contact);
    const char *object = cp_drawings_word(r, name);
    contact->snap_pin = find_pin(r, connector->component, contact->pin);
    if (contact->snap_pin < 0) {
        report(r, CP_RULE_FACT_WITHOUT_OBJECT, object, "");
        return;
    }
    const size_t net = s->pins[contact->snap_pin].net;
    const char *found = cp_snap_text(s, s->nets[net].name);
    if (contact->net[0] != '\0' && !cp_drawings_net_is(found, contact->net)) {
        const CpRvName other = cp_drawings_keep_two(r, "net ", found);
        contact->conflict = true;
        report(r, CP_RULE_FACT_CONFLICT, object, cp_drawings_word(r, other));
    }
    if (contact->test_point[0] == '\0') {
        return;
    }
    const int point = find_component(s, contact->test_point);
    if (point < 0) {
        report(r, CP_RULE_FACT_WITHOUT_OBJECT, contact->test_point, "");
    } else if (!on_net(r, point, net)) {
        contact->conflict = true;
        report(r, CP_RULE_FACT_CONFLICT, contact->test_point,
               "a net without this pin");
    }
}

/* Two names can state one net: its short name and its full name. */
static bool is_stated_before(const CpRvFacts *f, size_t index)
{
    size_t i = 0U;
    while (i < index && f->nets[i].snap_net != f->nets[index].snap_net) {
        i++;
    }
    return (bool)(i < index);
}

static void join_nets(CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    CpRvFacts *f = &r->facts;
    for (size_t i = 0U; i < f->net_count; ++i) {
        const int net = find_net(s, f->nets[i].net);
        f->nets[i].snap_net = net;
        if (net < 0) {
            report(r, CP_RULE_FACT_WITHOUT_OBJECT, f->nets[i].net, "");
        } else if (is_stated_before(f, i)) {
            report(r, CP_RULE_FACT_CONFLICT, f->nets[i].net,
                   "a second statement about the same net");
        }
    }
}

void cp_drawings_facts_join(CpDrawings *drawings)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    CpRvFacts *f = &drawings->facts;
    for (size_t i = 0U; i < f->connector_count; ++i) {
        CpRvConnector *c = &f->connectors[i];
        c->component = find_component(s, c->reference);
        if (c->component < 0) {
            report(drawings, CP_RULE_FACT_WITHOUT_OBJECT, c->reference, "");
            continue;
        }
        for (size_t k = 0U; k < c->contact_count; ++k) {
            join_contact(drawings, c, &f->contacts[c->contact_start + k]);
        }
    }
    join_nets(drawings);
}

/* Statements that are missing. Each pin of each connector counts. */

static const CpRvContact *find_contact(const CpDrawings *r, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                                       size_t pin)
{
    const CpRvConnector *connector = cp_drawings_connector(r, component);
    for (size_t i = 0U; connector != NULL && i < connector->contact_count;
         ++i) {
        const CpRvContact *contact =
            &r->facts.contacts[connector->contact_start + i];
        if (contact->snap_pin == (int)pin) {
            return contact;
        }
    }
    return NULL;
}

const CpRvContact *cp_drawings_contact(const CpDrawings *drawings, size_t pin)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    return find_contact(drawings, s->pins[pin].component, pin);
}

const CpRvConnector *cp_drawings_connector(const CpDrawings *drawings,
                                           size_t component)
{
    for (size_t i = 0U; i < drawings->facts.connector_count; ++i) {
        if (drawings->facts.connectors[i].component == (int)component) {
            return &drawings->facts.connectors[i];
        }
    }
    return NULL;
}

bool cp_drawings_in_service_table(const CpDrawings *drawings, size_t component)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    return (bool)(cp_drawings_connector(drawings, component) != NULL
        || cp_drawings_is_connector(
               cp_snap_text(s, s->components[component].reference)));
}

int cp_drawings_test_point(const CpDrawings *drawings, size_t net)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    for (size_t k = drawings->net_start[net]; k < drawings->net_start[net + 1U];
         ++k) {
        const size_t component = s->pins[drawings->net_pins[k]].component;
        if (cp_drawings_is_test_point(
                cp_snap_text(s, s->components[component].reference))) {
            return (int)component;
        }
    }
    return CP_RV_NONE;
}

const CpRvNetFact *cp_drawings_net_fact(const CpDrawings *drawings, size_t net)
{
    for (size_t i = 0U; i < drawings->facts.net_count; ++i) {
        if (drawings->facts.nets[i].snap_net == (int)net) {
            return &drawings->facts.nets[i];
        }
    }
    return NULL;
}

static size_t count_unknown(const CpDrawings *r, size_t pin)
{
    static const CpRvContact nothing = {.snap_pin = CP_RV_NONE};
    const size_t net = r->check.sides[0].snapshot.pins[pin].net;
    const CpRvContact *stated = cp_drawings_contact(r, pin);
    const CpRvContact *c = stated == NULL ? &nothing : stated;
    size_t count = 0U;
    count += c->socket[0] == '\0' ? 1U : 0U;
    count += c->harness[0] == '\0' ? 1U : 0U;
    count += c->destination[0] == '\0' ? 1U : 0U;
    count += c->range[0] == '\0' && cp_drawings_net_fact(r, net) == NULL
        ? 1U : 0U;
    count += c->test_point[0] == '\0' && cp_drawings_test_point(r, net) < 0
        ? 1U : 0U;
    return count;
}

void cp_drawings_facts_count(CpDrawings *drawings)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    drawings->unknown_facts = 0U;
    drawings->disputed_facts = 0U;
    for (size_t i = 0U; i < drawings->facts.contact_count; ++i) {
        drawings->disputed_facts +=
            drawings->facts.contacts[i].state == CP_FACT_DISPUTED ? 1U : 0U;
    }
    if (!drawings->has_netlist) {
        return;
    }
    for (size_t i = 0U; i < s->component_count; ++i) {
        const CpRvConnector *connector = cp_drawings_connector(drawings, i);
        if (!cp_drawings_in_service_table(drawings, i)) {
            continue;
        }
        drawings->unknown_facts += connector == NULL
            || connector->view[0] == '\0' ? 1U : 0U;
        for (size_t k = drawings->pin_start[i]; k < drawings->pin_start[i + 1U];
             ++k) {
            drawings->unknown_facts += count_unknown(drawings,
                                                     drawings->pin_order[k]);
        }
    }
}
