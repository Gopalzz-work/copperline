#include "system_sim.h"
#include "text.h"

/* A reader for the variables in <Name>_init.xml. It reads the subset of XML
 * that OpenModelica writes: a declaration, comments, start tags, end tags and
 * empty tags with quoted attributes. A name with an escape cannot be the name
 * of a port or a parameter, so the reader does not decode escapes. */

enum { TAG_CAP = 32 };

typedef struct {
    char name[TAG_CAP];
    bool ends; /* An end tag, for example </Real>. */
    bool empty; /* <Real ... /> */
} Tag;

/* Copy a text, or give an empty text when it does not fit. */
static void keep(char *out, size_t cap, const char *text, size_t len) // NOLINT(bugprone-easily-swappable-parameters)
{
    out[0] = '\0';
    if (len < cap) {
        for (size_t i = 0U; i < len; ++i) {
            out[i] = text[i];
        }
        out[len] = '\0';
    }
}

static char peek(const CpSystemVariables *l, size_t ahead)
{
    return (char)(ahead < l->len - l->at ? l->text[l->at + ahead] : '\0');
}

static bool at_text(const CpSystemVariables *l, const char *text)
{
    size_t i = 0U;
    while (text[i] != '\0' && peek(l, i) == text[i]) {
        i++;
    }
    return (bool)(text[i] == '\0');
}

/* Go to the byte after the text. */
static bool skip_past(CpSystemVariables *l, const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    while (l->at < l->len) {
        if (at_text(l, text)) {
            l->at += length;
            return true;
        }
        l->at++;
    }
    return false;
}

static bool is_space(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static void skip_space(CpSystemVariables *l)
{
    while (is_space(peek(l, 0U))) {
        l->at++;
    }
}

static bool is_name(char c)
{
    return (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                  || (c >= '0' && c <= '9') || c == '_' || c == '-'
                  || c == ':' || c == '.');
}

static bool read_name(CpSystemVariables *l, char out[TAG_CAP])
{
    const size_t start = l->at;
    while (is_name(peek(l, 0U))) {
        l->at++;
    }
    const size_t length = l->at - start;
    keep(out, TAG_CAP, &l->text[start], length);
    return (bool)(length > 0U);
}

/* Attributes */

static bool is_true(const char *value, size_t len)
{
    return (bool)(len == 4U && value[0] == 't' && value[1] == 'r'
                  && value[2] == 'u' && value[3] == 'e');
}

/* unit belongs to the child element. The other attributes belong to the
 * element ScalarVariable. */
static void take_attribute(const char *tag, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *value, size_t len, CpSystemVariable *v)
{
    if (!cp_text_is(tag, "ScalarVariable")) {
        if (cp_text_is(key, "unit")) {
            keep(v->unit, sizeof v->unit, value, len);
        }
    } else if (cp_text_is(key, "name")) {
        keep(v->name, sizeof v->name, value, len);
    } else if (cp_text_is(key, "isValueChangeable")) {
        v->changeable = is_true(value, len);
    } else if (cp_text_is(key, "variability")) {
        char text[TAG_CAP];
        keep(text, sizeof text, value, len);
        v->is_parameter = cp_text_is(text, "parameter");
        v->is_constant = (bool)(!cp_text_is(text, "continuous")
                                && !cp_text_is(text, "discrete"));
    }
}

static bool read_attribute(CpSystemVariables *l, const char *tag,
                           CpSystemVariable *v)
{
    char key[TAG_CAP];
    if (!read_name(l, key)) {
        return false;
    }
    skip_space(l);
    if (peek(l, 0U) != '=') {
        return false;
    }
    l->at++;
    skip_space(l);
    const char quote = peek(l, 0U);
    if (quote != '"' && quote != '\'') {
        return false;
    }
    l->at++;
    const size_t start = l->at;
    while (l->at < l->len && l->text[l->at] != quote) {
        l->at++;
    }
    if (l->at >= l->len) {
        return false;
    }
    take_attribute(tag, key, &l->text[start], l->at - start, v);
    l->at++;
    return true;
}

/* Read one tag after its first character. */
static bool read_tag(CpSystemVariables *l, Tag *tag, CpSystemVariable *v)
{
    l->at++;
    tag->ends = (bool)(peek(l, 0U) == '/');
    tag->empty = false;
    if (tag->ends) {
        l->at++;
    }
    if (!read_name(l, tag->name)) {
        return false;
    }
    /* Each pass reads at least one byte or returns. */
    while (l->at < l->len) {
        skip_space(l);
        if (peek(l, 0U) == '>') {
            l->at++;
            return true;
        }
        if (at_text(l, "/>") && !tag->ends) {
            l->at += 2U;
            tag->empty = true;
            return true;
        }
        if (tag->ends || !read_attribute(l, tag->name, v)) {
            return false;
        }
    }
    return false;
}

/* Read the next tag. CP_SYSTEM_DONE is the end of the text. */
static CpSystemStep next_tag(CpSystemVariables *l, Tag *tag,
                             CpSystemVariable *v)
{
    while (l->at < l->len) {
        const char c = peek(l, 0U);
        bool good = true;
        if (at_text(l, "<!--")) {
            l->at += 4U;
            good = skip_past(l, "-->");
        } else if (at_text(l, "<?")) {
            good = skip_past(l, "?>");
        } else if (c == '<') {
            return read_tag(l, tag, v) ? CP_SYSTEM_ITEM : CP_SYSTEM_INVALID;
        } else {
            good = is_space(c);
            l->at++;
        }
        if (!good) {
            return CP_SYSTEM_INVALID;
        }
    }
    return CP_SYSTEM_DONE;
}

/* Variables */

bool cp_system_variables_open(CpSystemVariables *list, const char *text,
                              size_t len)
{
    if (list == NULL || text == NULL || len == 0U
        || len > (size_t)CP_SYSTEM_LIST_MAX_BYTES) {
        return false;
    }
    list->text = text;
    list->len = len;
    list->at = 0U;
    list->closed = false;
    return true;
}

/* A variable has one child element, which is its type, and an end tag. */
static bool read_type(CpSystemVariables *l, CpSystemVariable *v)
{
    Tag tag;
    if (next_tag(l, &tag, v) != CP_SYSTEM_ITEM || tag.ends || !tag.empty
        || cp_text_is(tag.name, "ScalarVariable")) {
        return false;
    }
    v->is_real = cp_text_is(tag.name, "Real");
    return (bool)(next_tag(l, &tag, v) == CP_SYSTEM_ITEM && tag.ends
                  && cp_text_is(tag.name, "ScalarVariable"));
}

CpSystemStep cp_system_variables_next(CpSystemVariables *list,
                                      CpSystemVariable *variable)
{
    Tag tag;
    if (list == NULL || variable == NULL || list->text == NULL) {
        return CP_SYSTEM_INVALID;
    }
    /* Each pass reads one tag. */
    while (list->at < list->len) {
        cp_zero_bytes(variable, sizeof *variable);
        const CpSystemStep step = next_tag(list, &tag, variable);
        if (step == CP_SYSTEM_DONE) {
            break;
        }
        if (step == CP_SYSTEM_INVALID || list->closed) {
            return CP_SYSTEM_INVALID;
        }
        if (cp_text_is(tag.name, "ScalarVariable")) {
            return !tag.ends && !tag.empty && read_type(list, variable)
                ? CP_SYSTEM_ITEM : CP_SYSTEM_INVALID;
        }
        list->closed = (bool)(tag.ends
                              && cp_text_is(tag.name, "fmiModelDescription"));
    }
    return list->closed ? CP_SYSTEM_DONE : CP_SYSTEM_INVALID;
}

/* Check */

typedef struct {
    const CpSystemVariablesInput *input;
    CpError *error;
    bool ports[CP_SYSTEM_MAX_PORTS];
    bool parameters[CP_SYSTEM_MAX_TESTS][CP_SYSTEM_MAX_PARAMETERS];
} Checker;

static bool refuse(const Checker *c, const char *reason, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *text, const char *detail)
{
    const CpSystemRefusal refusal = {
        CP_STATUS_INPUT, "invalid_input", reason,
        "Correct the scenario file or the model file, and run the command again.",
        {"Model variable ", name, ": ", text, detail}};
    return cp_system_refuse(c->error, &refusal);
}

static bool refuse_list(CpError *error, const char *text)
{
    const CpSystemRefusal refusal = {
        CP_STATUS_TOOL, "external_tool_failure", "variable_list_malformed",
        "Use a tested version of OpenModelica, and run the command again.",
        {text}};
    return cp_system_refuse(error, &refusal);
}

static bool check_unit(const Checker *c, const CpSystemVariable *v,
                       CpDimension dimension)
{
    const char *needed = cp_sim_model_unit(dimension);
    if (needed[0] != '\0' && cp_text_is(v->unit, needed)) {
        return true;
    }
    return refuse(c, "incompatible_unit", v->name,
        "the model does not declare the necessary unit ", needed);
}

static bool check_port(Checker *c, const CpSystemVariable *v, size_t index)
{
    const CpSystemPort *port = &c->input->scenario->ports[index];
    if (!cp_text_is(port->variable, v->name)) {
        return true;
    }
    if (c->ports[index]) {
        return refuse_list(c->error, "The variable list has a name two times.");
    }
    c->ports[index] = true;
    if (!v->is_real || v->is_constant) {
        return refuse(c, "unsupported_variable", v->name,
            "a port needs a variable of the type Real that is not a parameter or a constant.",
            "");
    }
    return check_unit(c, v, port->dimension);
}

static bool check_parameter(Checker *c, const CpSystemVariable *v, size_t test, // NOLINT(bugprone-easily-swappable-parameters)
                            size_t index)
{
    const CpSystemTest *t = &c->input->scenario->tests[test];
    if (!cp_text_is(t->parameters[index].name, v->name)) {
        return true;
    }
    if (c->parameters[test][index]) {
        return refuse_list(c->error, "The variable list has a name two times.");
    }
    c->parameters[test][index] = true;
    if (!v->is_real || !v->is_parameter || !v->changeable) {
        return refuse(c, "unsupported_variable", v->name,
            "a test can set only a parameter of the type Real that can change after the compilation.",
            "");
    }
    return check_unit(c, v, c->input->binding->tests[test].parameters[index]);
}

static bool check_parameters(Checker *c, const CpSystemVariable *v, size_t test)
{
    const size_t count = c->input->scenario->tests[test].parameter_count;
    for (size_t i = 0U; i < count; ++i) {
        if (!check_parameter(c, v, test, i)) {
            return false;
        }
    }
    return true;
}

static bool check_variable(Checker *c, const CpSystemVariable *v)
{
    const CpSystemScenario *s = c->input->scenario;
    if (v->name[0] == '\0') {
        return true;
    }
    for (size_t i = 0U; i < s->port_count; ++i) {
        if (!check_port(c, v, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < s->test_count; ++i) {
        if (!check_parameters(c, v, i)) {
            return false;
        }
    }
    return true;
}

static const char absent[] = "the compiled model does not have it.";

static bool parameters_found(const Checker *c, size_t test)
{
    const CpSystemTest *t = &c->input->scenario->tests[test];
    for (size_t i = 0U; i < t->parameter_count; ++i) {
        if (!c->parameters[test][i]) {
            return refuse(c, "unknown_variable", t->parameters[i].name, absent,
                          "");
        }
    }
    return true;
}

static bool all_found(const Checker *c)
{
    const CpSystemScenario *s = c->input->scenario;
    for (size_t i = 0U; i < s->port_count; ++i) {
        if (!c->ports[i]) {
            return refuse(c, "unknown_variable", s->ports[i].variable,
                          absent, "");
        }
    }
    for (size_t t = 0U; t < s->test_count; ++t) {
        if (!parameters_found(c, t)) {
            return false;
        }
    }
    return true;
}

bool cp_system_variables_check(const CpSystemVariablesInput *input,
                               CpError *error)
{
    CpSystemVariables list;
    CpSystemVariable variable;
    if (input == NULL || input->scenario == NULL || input->binding == NULL
        || error == NULL) {
        return false;
    }
    cp_error_clear(error);
    Checker c;
    cp_zero_bytes(&c, sizeof c);
    c.input = input;
    c.error = error;
    if (!cp_system_variables_open(&list, input->text, input->len)) {
        return refuse_list(error,
            "The variable list of the compiled model is empty or larger than 8 MiB.");
    }
    CpSystemStep step = cp_system_variables_next(&list, &variable);
    while (step == CP_SYSTEM_ITEM) {
        if (!check_variable(&c, &variable)) {
            return false;
        }
        step = cp_system_variables_next(&list, &variable);
    }
    if (step == CP_SYSTEM_INVALID) {
        return refuse_list(error,
            "The variable list of the compiled model is not complete, or it has an unknown form.");
    }
    return all_found(&c);
}
