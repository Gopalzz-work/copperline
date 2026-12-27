#include "spice_names.h"
#include "text.h"

/* The rules between the names of all model files. ngspice 42 follows none of
 * them and gives no message. */

/* The line of a defect is the line of the later one of its two parts. A part
 * can be in a file that was read before, and its line has no use then. */
static void place(CpSpiceNames *n, const CpSpiceName *name,
                  const CpSpiceDefinition *definition)
{
    const bool here = (bool)(name->file == n->file);
    if (here) {
        n->line = name->line;
    }
    if (definition != NULL && definition->file == n->file
        && (!here || definition->line > name->line)) {
        n->line = definition->line;
    }
}

static bool refuse(CpSpiceNames *n, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    n->reason = reason;
    n->message = message;
    return false;
}

static bool clash(CpSpiceNames *n, const CpSpiceName *left,
                  const CpSpiceName *right, const char *message)
{
    place(n, left > right ? left : right, NULL);
    return refuse(n, "repeated_model", message);
}

static bool is_parameter(const CpSpiceName *name)
{
    return (bool)(name->kind == CP_SPICE_NAME_PARAMETER
                  || name->kind == CP_SPICE_NAME_HEADER);
}

/* The parameter with this name in a scope, or NULL. */
static const CpSpiceName *find_parameter(const CpSpiceLibrary *l, int scope,
                                         const char *name)
{
    for (size_t i = 0U; i < l->name_count; ++i) {
        if (l->names[i].scope == scope && is_parameter(&l->names[i])
            && cp_text_is(l->names[i].name, name)) {
            return &l->names[i];
        }
    }
    return NULL;
}

/* Parameters */

/* ngspice replaces each word of an element that is a parameter, also the name of
 * a model. A name of one subcircuit has no effect in another one. */
static bool check_other_kinds(CpSpiceNames *n, const CpSpiceName *parameter)
{
    static const char message[] =
        "A parameter has the name of a function, a model or a subcircuit.";
    const CpSpiceLibrary *l = n->library;
    const bool global = (bool)(parameter->scope == CP_SPICE_NONE);
    for (size_t i = 0U; i < l->name_count; ++i) {
        const CpSpiceName *other = &l->names[i];
        if ((other->kind == CP_SPICE_NAME_FUNCTION
             || other->kind == CP_SPICE_NAME_MODEL)
            && (global || other->scope == CP_SPICE_NONE
                || other->scope == parameter->scope)
            && cp_text_is(other->name, parameter->name)) {
            return clash(n, other, parameter, message);
        }
    }
    for (size_t i = 0U; i < l->definition_count; ++i) {
        if ((global || l->definitions[i].type != CP_SPICE_SUBCIRCUIT)
            && cp_text_is(l->definitions[i].name, parameter->name)) {
            place(n, parameter, &l->definitions[i]);
            return refuse(n, "repeated_model", message);
        }
    }
    return true;
}

/* A parameter of a subcircuit also has effect in the subcircuits that it calls
 * and in the functions that it uses. There, it replaces a global parameter. */
static bool check_hidden(CpSpiceNames *n, const CpSpiceName *parameter)
{
    const CpSpiceLibrary *l = n->library;
    if (parameter->scope == CP_SPICE_NONE) {
        return true;
    }
    const CpSpiceName *global = find_parameter(l, CP_SPICE_NONE,
                                               parameter->name);
    if (global == NULL) {
        return true;
    }
    for (size_t i = 0U; i < l->name_count; ++i) {
        const CpSpiceName *other = &l->names[i];
        if ((other->kind == CP_SPICE_NAME_CALL
             && other->scope == parameter->scope)
            || (other->kind == CP_SPICE_NAME_FUNCTION_USE
                && cp_text_is(other->name, parameter->name))) {
            return clash(n, global > other ? global : other, parameter,
                "A parameter of a subcircuit changes a global parameter with this name in a function or in another subcircuit.");
        }
    }
    return true;
}

/* ngspice evaluates a default value after the .param statements of the
 * subcircuit. */
static bool check_default(CpSpiceNames *n, const CpSpiceName *use)
{
    const CpSpiceName *inner = find_parameter(n->library, use->scope,
                                              use->name);
    return inner == NULL || inner->kind == CP_SPICE_NAME_HEADER ? true
        : clash(n, use, inner,
            "A default value of a parameter has the name of a .param in the subcircuit.");
}

/* Calls */

static bool malformed(CpSpiceNames *n, const CpSpiceName *name, int target,
                      const char *message)
{
    place(n, name, &n->library->definitions[target]);
    return refuse(n, "malformed_model", message);
}

static int find_subcircuit(const CpSpiceLibrary *l, const char *name)
{
    for (size_t i = 0U; i < l->definition_count; ++i) {
        if (l->definitions[i].type == CP_SPICE_SUBCIRCUIT
            && cp_text_is(l->definitions[i].name, name)) {
            return (int)i;
        }
    }
    return CP_SPICE_NONE;
}

/* True if a call gives a parameter its own name as its value. first is the
 * index of the name after the call. */
static bool passes_same(const CpSpiceLibrary *l, size_t first, const char *name)
{
    for (size_t i = first; i < l->name_count
         && (l->names[i].kind == CP_SPICE_NAME_ARGUMENT
             || l->names[i].kind == CP_SPICE_NAME_ARGUMENT_USE); ++i) {
        if (l->names[i].kind == CP_SPICE_NAME_ARGUMENT && l->names[i].same
            && cp_text_is(l->names[i].name, name)) {
            return true;
        }
    }
    return false;
}

static bool is_repeated(const CpSpiceLibrary *l, size_t first, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = first; i < at; ++i) {
        if (l->names[i].kind == CP_SPICE_NAME_ARGUMENT
            && cp_text_is(l->names[i].name, l->names[at].name)) {
            return true;
        }
    }
    return false;
}

/* One parameter of a call, or one name in its value. first is the index of the
 * name after the call. */
static bool check_argument(CpSpiceNames *n, int target, size_t first, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSpiceLibrary *l = n->library;
    const CpSpiceName *name = &l->names[at];
    const CpSpiceName *parameter = find_parameter(l, target, name->name);
    if (name->kind == CP_SPICE_NAME_ARGUMENT_USE) {
        /* ngspice takes the value of the called subcircuit. */
        return parameter == NULL || passes_same(l, first, name->name) ? true
            : malformed(n, name, target,
                "A value in a call has the name of another parameter of the called subcircuit.");
    }
    if (parameter == NULL || parameter->kind != CP_SPICE_NAME_HEADER) {
        return malformed(n, name, target,
            "A call has a parameter that the .subckt line of the subcircuit does not have.");
    }
    return !is_repeated(l, first, at) ? true
        : malformed(n, name, target,
                    "A call has a parameter two times.");
}

/* A subcircuit that no file has is a defect that ngspice reports. */
static bool check_call(CpSpiceNames *n, size_t at)
{
    CpSpiceLibrary *l = n->library;
    CpSpiceName *call = &l->names[at];
    const int target = find_subcircuit(l, call->name);
    call->target = target;
    if (target == CP_SPICE_NONE) {
        return true;
    }
    if (call->count != l->definitions[target].terminal_count) {
        return malformed(n, call, target,
            "A call has another number of nodes than the subcircuit.");
    }
    for (size_t i = at + 1U; i < l->name_count
         && (l->names[i].kind == CP_SPICE_NAME_ARGUMENT
             || l->names[i].kind == CP_SPICE_NAME_ARGUMENT_USE); ++i) {
        if (!check_argument(n, target, at + 1U, i)) {
            return false;
        }
    }
    return true;
}

/* ngspice connects the bulk of a vdmos transistor to its source, and it ignores
 * another node. */
static bool check_bulk(CpSpiceNames *n, const CpSpiceName *bulk)
{
    static const char message[] =
        "A transistor with a vdmos model has only a drain, a gate and a source.";
    const CpSpiceLibrary *l = n->library;
    for (size_t i = 0U; i < l->name_count; ++i) {
        if (l->names[i].kind == CP_SPICE_NAME_MODEL
            && l->names[i].scope == bulk->scope
            && cp_text_is(l->names[i].name, bulk->name)) {
            place(n, bulk > &l->names[i] ? bulk : &l->names[i], NULL);
            return !l->names[i].power
                || refuse(n, "malformed_model", message);
        }
    }
    for (size_t i = 0U; i < l->definition_count; ++i) {
        if (l->definitions[i].power
            && cp_text_is(l->definitions[i].name, bulk->name)) {
            return malformed(n, bulk, (int)i, message);
        }
    }
    return true;
}

/* ngspice uses the value of the parameter, but it also gives a warning that the
 * model is absent, and that is an error for another name. */
static bool check_value(CpSpiceNames *n, const CpSpiceName *value)
{
    const CpSpiceName *inner = find_parameter(n->library, value->scope,
                                              value->name);
    const CpSpiceName *found = inner != NULL ? inner
        : find_parameter(n->library, CP_SPICE_NONE, value->name);
    if (found == NULL) {
        return true;
    }
    if (value->file != n->file) {
        place(n, found, NULL);
        return refuse(n, "malformed_model",
            "An earlier model file has the name of this parameter as a value without braces. Write it there as in {rval}.");
    }
    place(n, value, NULL);
    return refuse(n, "malformed_model",
        "The value of an element is the name of a parameter without braces. Write it as in {rval}.");
}

/* Add the elements of each call to its subcircuit. True if a sum changed. */
static bool expand_calls(CpSpiceLibrary *l)
{
    bool changed = false;
    for (size_t i = 0U; i < l->definition_count; ++i) {
        l->definitions[i].sum = l->definitions[i].elements;
    }
    for (size_t i = 0U; i < l->name_count; ++i) {
        const CpSpiceName *call = &l->names[i];
        if (call->kind == CP_SPICE_NAME_CALL && call->target != CP_SPICE_NONE
            && call->scope != CP_SPICE_NONE) {
            l->definitions[call->scope].sum
                += l->definitions[call->target].expanded;
        }
    }
    for (size_t i = 0U; i < l->definition_count; ++i) {
        CpSpiceDefinition *d = &l->definitions[i];
        changed = (bool)(changed || d->expanded != d->sum);
        d->expanded = d->sum;
    }
    return changed;
}

static bool sizes_ok(CpSpiceNames *n)
{
    for (size_t i = 0U; i < n->library->definition_count; ++i) {
        const CpSpiceDefinition *d = &n->library->definitions[i];
        if (d->expanded > (size_t)CP_SPICE_MAX_ELEMENTS) {
            n->line = d->file == n->file ? d->line : n->line;
            return refuse(n, "limit_exceeded",
                "A subcircuit has too many elements with the subcircuits that it calls.");
        }
    }
    return true;
}

/* The time of ngspice has a limit, but its memory does not. A subcircuit that
 * calls another one two times, and so on, needs much memory with few lines. Each
 * round adds one more level of calls. */
static bool check_size(CpSpiceNames *n)
{
    CpSpiceLibrary *l = n->library;
    for (size_t i = 0U; i < l->definition_count; ++i) {
        l->definitions[i].expanded = 0U;
    }
    for (size_t round = 0U; round <= l->definition_count; ++round) {
        if (!expand_calls(l)) {
            return true;
        }
        if (!sizes_ok(n)) {
            return false;
        }
    }
    return refuse(n, "malformed_model", "A subcircuit calls itself.");
}

static bool check_name(CpSpiceNames *n, size_t at)
{
    const CpSpiceName *name = &n->library->names[at];
    if (is_parameter(name)) {
        return (bool)(check_other_kinds(n, name) && check_hidden(n, name));
    }
    if (name->kind == CP_SPICE_NAME_HEADER_USE) {
        return check_default(n, name);
    }
    if (name->kind == CP_SPICE_NAME_BULK) {
        return check_bulk(n, name);
    }
    if (name->kind == CP_SPICE_NAME_VALUE) {
        return check_value(n, name);
    }
    return name->kind != CP_SPICE_NAME_CALL || check_call(n, at);
}

bool cp_spice_names_check(CpSpiceNames *names)
{
    for (size_t i = 0U; i < names->library->name_count; ++i) {
        if (!check_name(names, i)) {
            return false;
        }
    }
    return check_size(names);
}
