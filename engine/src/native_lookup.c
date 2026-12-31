#include "native.h"
#include "text.h"

/* The nets with a name. The search uses the joined nodes of the session. */

void cp_native_sheet_path(const CpReadProject *p, size_t instance,
                          char out[CP_NATIVE_PATH_CAP])
{
    size_t chain[CP_READ_MAX_FILES];
    size_t depth = 0U;
    size_t at = instance;
    while (p->instances[at].parent != CP_SCHEM_NONE
           && depth < (size_t)CP_READ_MAX_FILES) {
        chain[depth] = at;
        depth++;
        at = (size_t)p->instances[at].parent;
    }
    CpText text;
    cp_text_init(&text, out, CP_NATIVE_PATH_CAP);
    if (depth == 0U) {
        cp_text_char(&text, '/');
    }
    for (size_t i = depth; i > 0U; --i) {
        cp_text_char(&text, '/');
        cp_text_add(&text, p->children[p->instances[chain[i - 1U]].child].name);
    }
}

const CpReadUse *cp_native_use(const CpReadProject *p, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                               size_t symbol)
{
    const CpReadSymbol *s = &p->symbols[symbol];
    for (size_t i = 0U; i < s->uses.count; ++i) {
        if (cp_text_is(p->uses[s->uses.start + i].path,
                       p->instances[instance].path)) {
            return &p->uses[s->uses.start + i];
        }
    }
    return NULL;
}

/* The name of a local label with the path of its sheet, as KiCad writes it. */
static bool has_full_name(const char *path, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *name)
{
    size_t at = 0U;
    while (path[at] != '\0' && path[at] == name[at]) {
        at++;
    }
    if (path[at] != '\0') {
        return false;
    }
    /* The path of the root already ends with the divider. */
    if (path[1] != '\0') {
        if (name[at] != '/') {
            return false;
        }
        at++;
    }
    return cp_text_is(&name[at], label);
}

static bool add_net(CpNative *n, unsigned net)
{
    for (size_t i = 0U; i < n->net_count; ++i) {
        if (n->nets[i] == net) {
            return true;
        }
    }
    if (n->net_count >= (size_t)CP_NATIVE_MAX_NETS) {
        return cp_schem_limit(&n->error, n->request.name);
    }
    n->nets[n->net_count] = net;
    n->net_count++;
    return true;
}

static bool find_in(CpNative *n, CpReadProject *p, size_t instance)
{
    const char *name = n->request.name;
    const CpReadSheet *file = &p->files[p->instances[instance].file];
    char path[CP_NATIVE_PATH_CAP];
    cp_native_sheet_path(p, instance, path);
    for (size_t i = 0U; i < file->points.count; ++i) {
        const CpReadPoint *point = &p->points[file->points.start + i];
        const bool local = (bool)(point->kind == CP_POINT_LABEL
                                  || point->kind == CP_POINT_PORT);
        const bool same = (bool)(point->kind <= CP_POINT_GLOBAL
            && (cp_text_is(point->name, name)
                || (local && has_full_name(path, point->name, name))));
        if (same && !add_net(n, cp_read_point_net(p, instance,
                                                  file->points.start + i))) {
            return false;
        }
    }
    for (size_t i = 0U; i < file->symbols.count; ++i) {
        const size_t symbol = file->symbols.start + i;
        if (cp_read_names_net(p, &p->symbols[symbol])
            && cp_text_is(p->symbols[symbol].value, name)
            && !add_net(n, cp_read_pin_net(p, instance, symbol, 0U))) {
            return false;
        }
    }
    return true;
}

bool cp_native_find_net(CpNative *n)
{
    CpSession *s = n->session;
    CpReadProject *p = &s->models[s->current].project;
    for (size_t i = 0U; i < p->instance_count; ++i) {
        if (!find_in(n, p, i)) {
            return false;
        }
    }
    return true;
}
