#include "spice_element.h"

static const char no_value[] = "An element has no value, or more than one.";
static const char no_nodes[] = "An element is not complete.";

/* Parts */

bool cp_spice_at_number(CpSpiceCursor *cursor)
{
    cp_spice_skip_spaces(cursor);
    const char c = cursor->text[cursor->at];
    return (bool)(cp_spice_is_digit(c)
                  || (c != '\0' && cp_spice_in_list("+-.{'", c)));
}

bool cp_spice_take_word(CpSpiceCursor *cursor, const char *const *list,
                        size_t count)
{
    cp_spice_skip_spaces(cursor);
    const CpSpiceWord word = cp_spice_item(cursor);
    if (!cp_spice_word_in(&word, list, count)) {
        return false;
    }
    cursor->at += word.count;
    return true;
}

bool cp_spice_take_key(CpSpiceCursor *cursor, CpSpiceWord *key)
{
    if (!cp_spice_at_key(cursor)) {
        return cp_spice_fault(cursor, "A parameter has no value.");
    }
    *key = cp_spice_item(cursor);
    if (!cp_spice_is_identifier(key)) {
        return cp_spice_fault(cursor, "The name of a parameter is not valid.");
    }
    cursor->at += key->count;
    return cp_spice_take(cursor, '=');
}

/* Parameters */

/* The names of ngspice 42 for one parameter: the rows of its command devhelp with
 * one number. type is the type of a model, or the first letter of an element, or
 * NULL for all of them. test_aliases in test_spice_data.c has the same list for
 * each type. */
typedef struct {
    const char *type;
    const char *names[4];
} Alias;

static const Alias aliases[] = {{"d", {"is", "js"}}, {"d", {"vj", "pb"}},
    {"d", {"m", "mj"}}, {"d", {"cjo", "cj0", "cj"}}, {"d", {"cjp", "cjsw"}},
    {"d", {"cta", "ctc"}}, {"d", {"tpb", "tvj"}}, {"d", {"ibv", "ib"}},
    {"d", {"trs", "trs1"}}, {"c", {"cj", "cox"}}, {"cap", {"cj", "cox"}},
    {"z", {"area", "m"}}, {NULL, {"cjsw", "capsw"}}, {NULL, {"vbi", "pb"}},
    {NULL, {"vo", "v0"}}, {NULL, {"cbeo", "cbe0"}}, {NULL, {"cbco", "cbc0"}},
    {NULL, {"qco", "qc0"}}, {NULL, {"xvo", "xv0"}}, {NULL, {"xrcx", "xrc"}},
    {NULL, {"xrbx", "xrb"}}, {NULL, {"vbe_max", "bvbe"}},
    {NULL, {"vbc_max", "bvbc"}}, {NULL, {"vce_max", "bvce"}},
    {NULL, {"vsub_max", "bvsub"}}, {NULL, {"noisy", "noise"}},
    {NULL, {"tnom", "tref"}}, {NULL, {"ikf", "ik"}}, {NULL, {"vaf", "va"}},
    {NULL, {"var", "vb"}}, {NULL, {"ise", "c2"}}, {NULL, {"isc", "c4"}},
    {NULL, {"vje", "pe"}}, {NULL, {"mje", "me"}}, {NULL, {"vjc", "pc"}},
    {NULL, {"mjc", "mc"}}, {NULL, {"cjs", "csub", "ccs"}},
    {NULL, {"vjs", "ps"}}, {NULL, {"mjs", "ms"}}, {NULL, {"trb1", "trb"}},
    {NULL, {"trc1", "trc"}}, {NULL, {"tre1", "tre"}}, {NULL, {"nkf", "nk"}},
    {NULL, {"vto", "vt0", "vth0"}}, {NULL, {"u0", "uo"}},
    {NULL, {"delvto", "delvt0"}}, {NULL, {"tcvth", "vtotc"}},
    {NULL, {"mu", "bex"}}, {NULL, {"tc1", "tc", "tc1r"}},
    {NULL, {"tc2", "tc2r"}}, {NULL, {"defw", "w"}}, {NULL, {"defl", "l"}},
    {NULL, {"narrow", "dw"}}, {NULL, {"short", "dlr"}}, {NULL, {"r", "res"}},
    {NULL, {"z0", "zo"}}};

/* True if ngspice has one parameter for two names. */
static bool same_parameter(const CpSpiceWord *type, const CpSpiceWord *left,
                           const CpSpiceWord *right)
{
    if (cp_spice_same_word(left, right)) {
        return true;
    }
    for (size_t i = 0U; i < sizeof aliases / sizeof aliases[0]; ++i) {
        const Alias *alias = &aliases[i];
        size_t count = 0U;
        while (alias->names[count] != NULL) {
            count++;
        }
        if ((alias->type == NULL || cp_spice_word_is(type, alias->type))
            && cp_spice_word_in(left, alias->names, count)
            && cp_spice_word_in(right, alias->names, count)) {
            return true;
        }
    }
    return false;
}

/* The parameters that an element or a model has. */
typedef struct {
    CpSpiceWord type;
    size_t count;
    CpSpiceWord names[CP_SPICE_MAX_KEYS];
} Keys;

/* ngspice silently uses the last value of a parameter. */
static bool keep_key(CpSpiceCursor *c, Keys *keys, const CpSpiceWord *key)
{
    for (size_t i = 0U; i < keys->count; ++i) {
        if (same_parameter(&keys->type, &keys->names[i], key)) {
            return cp_spice_fault(c, "A parameter has two values.");
        }
    }
    if (keys->count >= (size_t)CP_SPICE_MAX_KEYS) {
        return cp_spice_fault(c, "A statement has too many parameters.");
    }
    keys->names[keys->count] = *key;
    keys->count++;
    return true;
}

static bool has_key(const Keys *keys, const char *name)
{
    for (size_t i = 0U; i < keys->count; ++i) {
        if (cp_spice_word_is(&keys->names[i], name)) {
            return true;
        }
    }
    return false;
}

/* Elements with a value or a model */

/* words is the count of the words that must come first: the name, the nodes, and
 * the model if it is always necessary. key is the parameter with the same
 * meaning as the value. */
typedef struct {
    size_t words;
    const char *key;
    char kind;
    bool value;
    /* The value can be a name, of a model or of a parameter. */
    bool name;
} Rule;

typedef struct {
    CpSpiceCursor *c;
    const Rule *rule;
    CpSpiceEvaluator evaluator;
    size_t values;
    size_t names;
    /* The words on and off. */
    size_t states;
    /* The value has its key. */
    bool keyed;
    bool signal;
    /* A parameter has an initial condition of 0. */
    bool initial;
    Keys keys;
} Element;

static bool take_words(CpSpiceCursor *c, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        cp_spice_skip_spaces(c);
        const CpSpiceWord word = cp_spice_item(c);
        if (word.count == 0U || cp_spice_at_key(c)) {
            return cp_spice_fault(c, no_nodes);
        }
        c->at += word.count;
        /* ngspice permits a comma between two nodes. */
        if (c->text[c->at] == ',') {
            c->at++;
        }
    }
    return true;
}

/* True if the key is the value of the element. */
static bool is_value_key(const Element *e, const CpSpiceWord *key)
{
    static const char *const names[] = {"q", "resistance", "capacitance", "cap",
                                        "inductance", "coefficient"};
    return (bool)(cp_spice_word_is(key, e->rule->key)
                  || (e->rule->name && cp_spice_word_in(key, names,
                          sizeof names / sizeof names[0])));
}

/* The next number of a list such as tc=1 2 or ic=0,0. */
static bool at_next_number(CpSpiceCursor *c)
{
    CpSpiceCursor next = *c;
    (void)cp_spice_take(&next, ',');
    if (!cp_spice_at_number(&next)) {
        return false;
    }
    c->at = next.at;
    return true;
}

/* tc=1 2 is tc1=1 tc2=2. */
static bool take_second(Element *e)
{
    static const CpSpiceWord second = {"tc2", 3U};
    return !at_next_number(e->c)
        || (keep_key(e->c, &e->keys, &second)
            && cp_spice_value(e->c, e->evaluator));
}

/* ic, icvds, icvbe and others, and for a line t also v1, i1, v2 and i2. */
static bool is_initial(const Element *e, const CpSpiceWord *key)
{
    static const char *const names[] = {"ic", "icvds", "icvgs", "icvbs",
                                        "icvbe", "icvce"};
    static const char *const ends[] = {"v1", "i1", "v2", "i2"};
    return (bool)(cp_spice_word_in(key, names, sizeof names / sizeof names[0])
                  || (e->rule->kind == 't'
                      && cp_spice_word_in(key, ends,
                                          sizeof ends / sizeof ends[0])));
}

/* ngspice uses an initial condition only with uic, and Copperline writes each
 * analysis without it. Many models have ic=0, which changes nothing. */
static bool take_initial(Element *e)
{
    CpSpiceCursor *c = e->c;
    size_t left = 4U;
    do {
        double value = 1.0;
        cp_spice_skip_spaces(c);
        const size_t start = c->at;
        if (!cp_spice_value(c, CP_SPICE_PARAMETERS)) {
            return false;
        }
        const CpSpiceWord text = {&c->text[start], c->at - start};
        if (!cp_spice_read_number(&text, &value) || value < 0.0
            || value > 0.0) {
            return cp_spice_fault(c,
                "An initial condition has no effect, because each run starts from the operating point. Only the number 0 is permitted, after the value of the element.");
        }
        left--;
    } while (left > 0U && at_next_number(c));
    e->initial = true;
    return true;
}

/* For an expression of the simulation, ngspice makes a source from the element.
 * It ignores the other parameters. */
static bool signal_key_ok(const CpSpiceWord *key)
{
    static const char *const names[] = {"r", "c", "q", "l", "m", "tc1", "tc2"};
    return cp_spice_word_in(key, names, sizeof names / sizeof names[0]);
}

static bool take_parameter(Element *e)
{
    CpSpiceWord key = {NULL, 0U};
    if (!cp_spice_take_key(e->c, &key)) {
        return false;
    }
    if (is_initial(e, &key)) {
        return keep_key(e->c, &e->keys, &key) && take_initial(e);
    }
    if (e->signal && !signal_key_ok(&key)) {
        return cp_spice_fault(e->c,
            "ngspice ignores this parameter of an element with an expression of the simulation.");
    }
    if (!keep_key(e->c, &e->keys, &key)
        || !cp_spice_value(e->c, e->evaluator)) {
        return false;
    }
    if (is_value_key(e, &key)) {
        e->values++;
        e->keyed = true;
    }
    return !cp_spice_word_is(&key, "tc") || take_second(e);
}

/* The initial state of a switch, off for a transistor or a diode, or the word
 * thermal. */
static bool take_flag(Element *e)
{
    static const char *const states[] = {"off", "on"};
    static const char *const others[] = {"thermal"};
    if (!cp_spice_take_word(e->c, states, sizeof states / sizeof states[0])) {
        return cp_spice_take_word(e->c, others,
                                  sizeof others / sizeof others[0]);
    }
    e->states++;
    return true;
}

/* ngspice gives an error for d1 a k model 2. */
static bool take_number(Element *e)
{
    e->values++;
    if (e->rule->value) {
        return cp_spice_value(e->c, e->evaluator);
    }
    return cp_spice_fault(e->c, e->rule->kind == 'd'
        ? "The area of a diode needs its name, as in area=2." : no_value);
}

static bool take_item(Element *e)
{
    CpSpiceCursor *c = e->c;
    if (cp_spice_at_key(c)) {
        return take_parameter(e);
    }
    if (cp_spice_at_number(c)) {
        return take_number(e);
    }
    if (cp_spice_take(c, ',')) {
        return cp_spice_at_key(c) ? true : cp_spice_fault(c, no_value);
    }
    if (!e->rule->name && take_flag(e)) {
        return true;
    }
    const CpSpiceWord name = cp_spice_item(c);
    if (!e->rule->name || !cp_spice_is_letter(name.text[0])) {
        return cp_spice_fault(c, "An element has a text that is not one of its values.");
    }
    e->names++;
    c->at += name.count;
    return true;
}

/* The value of r, c, l and k is a number, a name, or both a model and a
 * number. For each other element, it is optional. */
static bool value_ok(const Element *e)
{
    const bool passive = e->rule->name;
    if (e->values > 1U || e->names > 1U
        || (passive && e->values + e->names == 0U)
        || (e->rule->kind == 'k' && e->values + e->names != 1U)
        || (e->signal && e->names > 0U)) {
        return cp_spice_fault(e->c, no_value);
    }
    if (e->states > 1U) {
        return cp_spice_fault(e->c, "An element has two initial states.");
    }
    if (e->rule->kind == 't' && has_key(&e->keys, "td")
        && (has_key(&e->keys, "f") || has_key(&e->keys, "nl"))) {
        return cp_spice_fault(e->c, "ngspice ignores f= and nl= of a line with td=.");
    }
    /* ngspice reads c1 a b {v(a)} as a charge. */
    if (e->rule->kind == 'c' && e->signal && !e->keyed) {
        return cp_spice_fault(e->c,
            "A capacitor with an expression of the simulation needs c= or q=.");
    }
    return true;
}

static bool check_rule(CpSpiceCursor *c, const Rule *rule, size_t words,
                       bool *initial)
{
    Element e = {.c = c, .rule = rule, .keys.type = {c->text, 1U}};
    if (!take_words(c, words)) {
        return false;
    }
    /* The names of the nodes are not a part of the value. */
    e.signal = cp_spice_has_signal(&c->text[c->at]);
    e.evaluator = e.signal ? CP_SPICE_SIGNALS : CP_SPICE_PARAMETERS;
    while (c->fault == NULL && !cp_spice_at(c, '\0')) {
        (void)take_item(&e);
    }
    *initial = e.initial;
    return (bool)(c->fault == NULL && value_ok(&e));
}

/* Elements with more than one count of nodes */

/* The words before the first number in braces, key or flag. last is the last of
 * them. */
static size_t count_words(const CpSpiceCursor *cursor, CpSpiceWord *last)
{
    static const char *const flags[] = {"off", "thermal"};
    CpSpiceCursor c = *cursor;
    size_t count = 0U;
    cp_spice_skip_spaces(&c);
    CpSpiceWord word = cp_spice_item(&c);
    while (word.count > 0U && !cp_spice_at_key(&c)
           && (count < 5U || !cp_spice_word_in(&word, flags,
                                  sizeof flags / sizeof flags[0]))) {
        *last = word;
        count++;
        c.at += word.count;
        cp_spice_skip_spaces(&c);
        word = cp_spice_item(&c);
    }
    return count;
}

static bool has_word(const char *text, const char *expected) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t position = 0U;
    CpSpiceWord word = cp_spice_next_word(text, &position);
    while (word.count > 0U && !cp_spice_word_is(&word, expected)) {
        word = cp_spice_next_word(text, &position);
    }
    return (bool)(word.count > 0U);
}

/* The name, the nodes and the model. A transistor q can have its area after
 * them. A diode has a third node only with the word thermal. */
static size_t find_words(const CpSpiceCursor *c, const Rule *rule)
{
    CpSpiceWord last = {NULL, 0U};
    if (rule->kind == 'd') {
        return has_word(c->text, "thermal") ? 5U : 4U;
    }
    if (rule->kind != 'q' && rule->kind != 'm') {
        return rule->words;
    }
    const size_t count = count_words(c, &last);
    return rule->kind == 'q' && count > rule->words && cp_spice_is_number(&last)
        ? count - 1U : (count > rule->words ? count : rule->words);
}

/* A name has a letter. ngspice reads the area 2: or 2_ as 2. */
static bool area_ok(CpSpiceCursor *c)
{
    CpSpiceWord last = {NULL, 0U};
    if (count_words(c, &last) <= 5U || cp_spice_is_number(&last)) {
        return true;
    }
    for (size_t i = 0U; i < last.count; ++i) {
        if (cp_spice_is_letter(last.text[i])) {
            return true;
        }
    }
    return cp_spice_fault(c, "The area of a transistor is not a number.");
}

bool cp_spice_has_bulk(const char *text, CpSpiceWord *model)
{
    CpSpiceCursor c = {text, 0U, NULL};
    CpSpiceWord source = {NULL, 0U};
    CpSpiceWord bulk = {NULL, 0U};
    const size_t count = count_words(&c, model);
    for (size_t i = 0U; i < 5U; ++i) {
        cp_spice_skip_spaces(&c);
        source = bulk;
        bulk = cp_spice_item(&c);
        c.at += bulk.count;
    }
    return (bool)(count > 6U ? !has_word(text, "thermal")
                             : count == 6U && !cp_spice_same_word(&source, &bulk));
}

bool cp_spice_take_model(const char *text, CpSpiceWord *name)
{
    CpSpiceCursor c = {text, 0U, NULL};
    if (!cp_spice_in_list("rcl", text[0]) || !take_words(&c, 3U)) {
        return false;
    }
    if (cp_spice_at_number(&c)) {
        (void)cp_spice_value(&c, CP_SPICE_SIGNALS);
    }
    cp_spice_skip_spaces(&c);
    *name = cp_spice_item(&c);
    return (bool)(name->count > 0U && !cp_spice_at_key(&c));
}

bool cp_spice_check_element(CpSpiceCursor *cursor, bool *initial)
{
    static const Rule rules[] = {{3U, "r", 'r', true, true},
        {3U, "c", 'c', true, true}, {3U, "l", 'l', true, true},
        {3U, "k", 'k', true, true}, {4U, "area", 'd', false, false},
        {5U, "area", 'q', true, false}, {5U, "", 'm', false, false},
        {5U, "area", 'j', true, false}, {5U, "", 'z', false, false},
        {6U, "", 's', false, false}, {5U, "", 'w', false, false},
        {5U, "", 't', false, false}};
    const char kind = cursor->text[0];
    if (kind == 'q' && !area_ok(cursor)) {
        return false;
    }
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        if (rules[i].kind == kind) {
            return check_rule(cursor, &rules[i], find_words(cursor, &rules[i]),
                              initial);
        }
    }
    if (!take_words(cursor, 3U)) {
        return false;
    }
    if (kind == 'b') {
        return cp_spice_check_behaviour(cursor);
    }
    return kind == 'v' || kind == 'i' ? cp_spice_check_source(cursor, kind)
                                      : cp_spice_check_controlled(cursor, kind);
}

/* Models */

typedef struct {
    CpSpiceCursor *c;
    CpSpiceEvaluator evaluator;
    /* ngspice rewrites a model of the type vdmos: it drops each text after a
     * closing parenthesis, and pchan in any text changes the type. */
    bool power;
    bool diode;
    Keys keys;
} Model;

static bool starts_with(const CpSpiceWord *word, const char *start)
{
    size_t i = 0U;
    while (i < word->count && start[i] != '\0' && word->text[i] == start[i]) {
        i++;
    }
    return (bool)(start[i] == '\0');
}

static bool contains(const CpSpiceWord *word, const char *part)
{
    for (size_t i = 0U; i < word->count; ++i) {
        const CpSpiceWord rest = {&word->text[i], word->count - i};
        if (starts_with(&rest, part)) {
            return true;
        }
    }
    return false;
}

/* The name of a parameter and its value: is=1n or is 1n. */
static bool take_model_parameter(Model *m)
{
    static const char *const texts[] = {"mfg"};
    CpSpiceCursor *c = m->c;
    const CpSpiceWord key = cp_spice_item(c);
    if (!cp_spice_is_identifier(&key) || starts_with(&key, "inf")
        || starts_with(&key, "nan")) {
        return cp_spice_fault(c, "A model has a text that is not a parameter.");
    }
    if (!m->diode && cp_spice_word_is(&key, "m")) {
        return cp_spice_fault(c, "ngspice ignores the parameter m of this type of model.");
    }
    if (!keep_key(c, &m->keys, &key)) {
        return false;
    }
    c->at += key.count;
    if (!cp_spice_take(c, '=') && !cp_spice_at_number(c)) {
        return cp_spice_fault(c, "A parameter of a model has no value.");
    }
    cp_spice_skip_spaces(c);
    const CpSpiceWord value = cp_spice_item(c);
    if (m->power && contains(&value, "pchan")) {
        return cp_spice_fault(c, "The word pchan in a value changes the type of the model.");
    }
    if (m->power && value.count > 0U
        && cp_spice_word_in(&key, texts, sizeof texts / sizeof texts[0])) {
        c->at += value.count;
        return true;
    }
    return cp_spice_value(c, m->evaluator);
}

static bool take_model_item(Model *m)
{
    static const char *const channels[] = {"nchan", "pchan"};
    CpSpiceCursor *c = m->c;
    if (cp_spice_at(c, ')')) {
        c->at++;
        return !m->power || cp_spice_at(c, '\0') ? true
            : cp_spice_fault(c, "ngspice ignores the text after a model of the type vdmos.");
    }
    if (cp_spice_at(c, '(') || cp_spice_at(c, ',')) {
        c->at++;
        return m->power ? cp_spice_fault(c,
            "A model of the type vdmos has a bracket or a comma between its parameters.")
            : true;
    }
    if (m->power && !cp_spice_at_key(c)
        && cp_spice_take_word(c, channels, sizeof channels / sizeof channels[0])) {
        return true;
    }
    return take_model_parameter(m);
}

bool cp_spice_check_parameters(CpSpiceCursor *cursor, const CpSpiceWord *type)
{
    Model m = {.c = cursor, .keys.type = *type};
    m.evaluator = cp_spice_has_signal(&cursor->text[cursor->at])
        ? CP_SPICE_SIGNALS : CP_SPICE_PARAMETERS;
    m.power = cp_spice_word_is(type, "vdmos");
    m.diode = cp_spice_word_is(type, "d");
    (void)cp_spice_take(cursor, '(');
    while (cursor->fault == NULL && !cp_spice_at(cursor, '\0')) {
        (void)take_model_item(&m);
    }
    return (bool)(cursor->fault == NULL);
}
