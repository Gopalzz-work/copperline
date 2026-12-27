#include "json_write.h"
#include "pcb.h"
#include "pcb_math.h"
#include "text.h"

/* The project settings and the custom rules of KiCad 10. Three properties of
 * KiCad give the order of the rules and their form:
 * - The last rule in the file that applies to an object has priority, so a
 *   general rule is always before a specific one.
 * - A custom rule hides the limit of the net class, so the net classes give
 *   only the defaults of the router.
 * - One rule with an error disables the whole file without a message, so each
 *   text here has a fixed form, and only checked names go into it. */

enum { SAME = CP_PCB_NONE };

/* Defaults of the router */

static int64_t layer_default(const CpPcbRun *run, size_t index, size_t layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpPcbBounds *width = &run->model.classes[index].width;
    const CpPcbPreference *price =
        &run->model.preferences[CP_PCB_LIMIT_TRACK_WIDTH];
    const CpPcbResult *r = cp_pcb_find(&run->check, CP_PCB_RESULT_WIDTH,
                                       (int)index, (int)layer);
    if (r == NULL) {
        return CP_PCB_NONE;
    }
    if (width->has_preferred) {
        return width->preferred;
    }
    int64_t value = price->stated && price->value > r->minimum
        ? price->value : r->minimum;
    return r->maximum >= 0 && value > r->maximum ? r->maximum : value;
}

int64_t cp_pcb_default_width(const CpPcbRun *run, size_t class_index)
{
    int64_t outer = layer_default(run, class_index, 0U);
    int64_t inner = layer_default(run, class_index, 1U);
    return outer > inner ? outer : inner;
}

int64_t cp_pcb_default_clearance(const CpPcbRun *run, size_t class_index)
{
    const CpPcbBounds *clearance = &run->model.classes[class_index].clearance;
    const CpPcbPreference *price =
        &run->model.preferences[CP_PCB_LIMIT_CLEARANCE];
    const CpPcbResult *r = cp_pcb_find(&run->check, CP_PCB_RESULT_CLEARANCE,
                                       (int)class_index, (int)class_index);
    if (r == NULL || clearance->has_preferred) {
        return r == NULL ? (int64_t)CP_PCB_NONE : clearance->preferred;
    }
    int64_t value = price->stated && price->value > r->minimum
        ? price->value : r->minimum;
    return r->maximum >= 0 && value > r->maximum ? r->maximum : value;
}

int64_t cp_pcb_via_diameter(const CpPcbRun *run)
{
    const CpPcbResult *r = cp_pcb_find(&run->check, CP_PCB_RESULT_VIA,
                                       CP_PCB_NONE, CP_PCB_NONE);
    if (r == NULL) {
        return CP_PCB_NONE;
    }
    return r->preferred > r->minimum ? r->preferred : r->minimum;
}

/* Names of rules */

static const char *class_id(const CpPcbRun *run, int index)
{
    return run->model.items[run->model.classes[index].item].id;
}

static void add_words(CpText *out, const char *kind, const char *first, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *second)
{
    cp_text_add(out, "copperline ");
    cp_text_add(out, kind);
    if (first[0] != '\0') {
        cp_text_char(out, ' ');
        cp_text_add(out, first);
    }
    if (second[0] != '\0') {
        cp_text_char(out, ' ');
        cp_text_add(out, second);
    }
}

bool cp_pcb_rule_name(const CpPcbRun *run, const CpPcbResult *result,
                      char out[CP_PCB_RULE_CAP])
{
    CpText text;
    if (run == NULL || result == NULL || out == NULL) {
        return false;
    }
    cp_text_init(&text, out, (size_t)CP_PCB_RULE_CAP);
    switch (result->kind) {
    case CP_PCB_RESULT_LIMIT:
        add_words(&text, "process",
                  cp_pcb_limit_name((CpPcbLimitKind)result->index), "");
        break;
    case CP_PCB_RESULT_WIDTH:
        add_words(&text, "width", class_id(run, result->index),
                  cp_pcb_layer_name((size_t)result->other));
        break;
    case CP_PCB_RESULT_LAYER:
        add_words(&text, "no routing", class_id(run, result->index),
                  cp_pcb_layer_name((size_t)result->other));
        break;
    case CP_PCB_RESULT_CLEARANCE:
        if (result->basis == CP_PCB_BASIS_PROCESS) {
            add_words(&text, "process",
                      cp_pcb_limit_name(CP_PCB_LIMIT_CLEARANCE), "");
            break;
        }
        add_words(&text, "clearance", class_id(run, result->index),
                  class_id(run, result->other));
        break;
    case CP_PCB_RESULT_CREEPAGE:
        add_words(&text, "creepage", class_id(run, result->index),
                  class_id(run, result->other));
        break;
    case CP_PCB_RESULT_NET: add_words(&text, "no net class", "", ""); break;
    case CP_PCB_RESULT_PREFERENCE:
    case CP_PCB_RESULT_VIA:
    case CP_PCB_RESULT_OBLIGATION:
    default: break;
    }
    return (bool)!text.failed;
}

bool cp_pcb_limit_rule_name(const CpPcbRun *run, size_t obligation, // NOLINT(bugprone-easily-swappable-parameters)
                            size_t limit, char out[CP_PCB_RULE_CAP])
{
    CpText text;
    if (run == NULL || out == NULL) {
        return false;
    }
    const CpPcbObligation *o = &run->model.obligations[obligation];
    cp_text_init(&text, out, (size_t)CP_PCB_RULE_CAP);
    if (limit != (size_t)CP_PCB_MAX_DISTANCE && o->limits[limit].stated) {
        add_words(&text, cp_pcb_quantity_name((CpPcbObligationLimit)limit),
                  run->model.items[o->item].id, "");
    }
    return (bool)!text.failed;
}

/* Rules */

static void add_mm(CpText *out, const char *key, int64_t value)
{
    char number[CP_PCB_MM_CAP] = {0};
    if (value < 0) {
        return;
    }
    if (!cp_pcb_format_mm(value, number)) {
        out->failed = true;
        return;
    }
    cp_text_add(out, " (");
    cp_text_add(out, key);
    cp_text_char(out, ' ');
    cp_text_add(out, number);
    cp_text_add(out, "mm)");
}

static void begin_rule(CpText *out, const char *name, const char *layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_text_add(out, "(rule \"");
    cp_text_add(out, name);
    cp_text_add(out, "\"\n  (severity error)\n");
    if (layer[0] != '\0') {
        cp_text_add(out, "  (layer ");
        cp_text_add(out, layer);
        cp_text_add(out, ")\n");
    }
}

typedef struct {
    const char *kind;
    int64_t min;
    int64_t opt;
    int64_t max;
} Constraint;

static void add_constraint(CpText *out, const Constraint *item)
{
    cp_text_add(out, "  (constraint ");
    cp_text_add(out, item->kind);
    add_mm(out, "min", item->min);
    add_mm(out, "opt", item->opt);
    add_mm(out, "max", item->max);
    cp_text_add(out, ")");
}

static void class_condition(CpText *out, const CpPcbRun *run, int left, // NOLINT(bugprone-easily-swappable-parameters)
                            int right)
{
    cp_text_add(out, "  (condition \"A.NetClass == '");
    cp_text_add(out, class_id(run, left));
    if (right != (int)SAME) {
        cp_text_add(out, "' && B.NetClass == '");
        cp_text_add(out, class_id(run, right));
    }
    cp_text_add(out, "'\")\n");
}

static void process_rules(const CpPcbRun *run, CpText *out)
{
    for (int i = 0; i < CP_PCB_LIMIT_COUNT; ++i) {
        const CpPcbLimit *limit = &run->model.limits[i];
        const Constraint item = {cp_pcb_limit_name((CpPcbLimitKind)i),
            limit->min, CP_PCB_NONE,
            limit->has_max ? limit->max : (int64_t)CP_PCB_NONE};
        cp_text_add(out, "(rule \"copperline process ");
        cp_text_add(out, item.kind);
        cp_text_add(out, "\"\n  (severity error)\n");
        add_constraint(out, &item);
        cp_text_add(out, ")\n");
    }
}

static void result_rule(const CpPcbRun *run, const CpPcbResult *r, CpText *out)
{
    char name[CP_PCB_RULE_CAP] = {0};
    const char *layer = r->kind == CP_PCB_RESULT_WIDTH
            || r->kind == CP_PCB_RESULT_LAYER
        ? cp_pcb_layer_name((size_t)r->other) : "";
    out->failed = (bool)(out->failed || !cp_pcb_rule_name(run, r, name));
    begin_rule(out, name, layer);
    class_condition(out, run, r->index, layer[0] == '\0' ? r->other
                                                         : (int)SAME);
    if (r->kind == CP_PCB_RESULT_LAYER) {
        cp_text_add(out, "  (constraint disallow track zone graphic))\n");
        return;
    }
    const bool width = (bool)(r->kind == CP_PCB_RESULT_WIDTH);
    const Constraint item = {width ? "track_width"
            : r->kind == CP_PCB_RESULT_CLEARANCE ? "clearance" : "creepage",
        r->minimum,
        width ? layer_default(run, (size_t)r->index, (size_t)r->other)
              : (int64_t)CP_PCB_NONE,
        width ? r->maximum : (int64_t)CP_PCB_NONE};
    add_constraint(out, &item);
    cp_text_add(out, ")\n");
}

static void result_rules(const CpPcbRun *run, CpPcbResultKind kind,
                         CpText *out)
{
    for (size_t i = 0U; i < run->check.result_count; ++i) {
        const CpPcbResult *r = &run->check.results[i];
        if (r->kind == kind && (kind != CP_PCB_RESULT_CLEARANCE
                                || r->basis != CP_PCB_BASIS_PROCESS)) {
            result_rule(run, r, out);
        }
    }
}

/* Obligations */

static void net_condition(const CpPcbRun *run, const CpPcbObligation *o,
                          CpText *out)
{
    cp_text_add(out, "  (condition \"");
    for (size_t i = 0U; i < o->nets.count; ++i) {
        int net = cp_circuit_find_net(&run->rail.facts.graph,
                                      run->model.nets[o->nets.start + i]);
        cp_text_add(out, i == 0U ? "A.NetName == '" : " || A.NetName == '");
        cp_text_add(out, net < 0 ? "" : run->nets[net].name);
        cp_text_char(out, '\'');
    }
    cp_text_add(out, "\")\n");
}

static void obligation_rule(const CpPcbRun *run, size_t index, size_t limit, // NOLINT(bugprone-easily-swappable-parameters)
                            CpText *out)
{
    static const char *const kinds[CP_PCB_LIMIT_KINDS] = {"", "length", "skew",
                                                          "via_count"};
    const CpPcbObligation *o = &run->model.obligations[index];
    char name[CP_PCB_RULE_CAP] = {0};
    out->failed = (bool)(out->failed
                         || !cp_pcb_limit_rule_name(run, index, limit, name));
    begin_rule(out, name, "");
    net_condition(run, o, out);
    if (limit == (size_t)CP_PCB_MAX_VIAS) {
        cp_text_add(out, "  (constraint via_count (max ");
        cp_text_uint(out, (unsigned long long)o->limits[limit].high);
        cp_text_add(out, ")))\n");
        return;
    }
    const Constraint item = {kinds[limit], CP_PCB_NONE, CP_PCB_NONE,
                             o->limits[limit].high};
    add_constraint(out, &item);
    cp_text_add(out, ")\n");
}

/* True if left is before right: the larger limit, and then the first one. */
static bool goes_before(const CpPcbRun *run, size_t limit, size_t left, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t right)
{
    int64_t a = run->model.obligations[left].limits[limit].high;
    int64_t b = run->model.obligations[right].limits[limit].high;
    return (bool)(a > b || (a == b && left < right));
}

/* The obligation after last in this order, or the count without one. */
static size_t next_obligation(const CpPcbRun *run, size_t limit, size_t last) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t count = run->model.obligation_count;
    size_t next = count;
    for (size_t i = 0U; i < count; ++i) {
        if (run->model.obligations[i].limits[limit].stated
            && (last == count || goes_before(run, limit, last, i))
            && (next == count || goes_before(run, limit, i, next))) {
            next = i;
        }
    }
    return next;
}

/* Two obligations can limit one net. The rule with the smallest limit is the
 * last one, so that it has priority. */
static void obligation_rules(const CpPcbRun *run, size_t limit, CpText *out)
{
    const size_t count = run->model.obligation_count;
    size_t next = next_obligation(run, limit, count);
    for (size_t step = 0U; step < count && next < count; ++step) {
        obligation_rule(run, next, limit, out);
        next = next_obligation(run, limit, next);
    }
}

bool cp_pcb_write_rules(const CpPcbRun *run, CpText *out)
{
    if (run == NULL || out == NULL) {
        return false;
    }
    cp_text_add(out,
        "(version 1)\n"
        "# Copperline made these rules from a constraint model. The file\n"
        "# copperline-constraints.json has the source of each value.\n"
        "# The last rule that applies has priority. After one error in this file\n"
        "# KiCad ignores all or some of its rules without a message.\n");
    process_rules(run, out);
    cp_text_add(out,
        "(rule \"copperline no net class\"\n  (severity error)\n"
        "  (condition \"A.NetClass == 'Default'\")\n"
        "  (constraint disallow track via zone))\n");
    result_rules(run, CP_PCB_RESULT_WIDTH, out);
    result_rules(run, CP_PCB_RESULT_LAYER, out);
    result_rules(run, CP_PCB_RESULT_CLEARANCE, out);
    result_rules(run, CP_PCB_RESULT_CREEPAGE, out);
    for (size_t i = (size_t)CP_PCB_MAX_TRACK; i < (size_t)CP_PCB_LIMIT_KINDS;
         ++i) {
        obligation_rules(run, i, out);
    }
    return (bool)!out->failed;
}

/* Project settings */

/* KiCad compares a pattern as a regular expression and with wildcards. Each
 * special character is escaped, so the pattern matches only its own name. */
bool cp_pcb_net_pattern(const char *name, CpText *out)
{
    static const char special[] = ".^$*+?()[]|";
    if (name == NULL || out == NULL) {
        return false;
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        bool escape = false;
        for (size_t k = 0U; special[k] != '\0'; ++k) {
            escape = (bool)(escape || special[k] == name[i]);
        }
        if (name[i] == '{' || name[i] == '}') {
            cp_text_char(out, '[');
            cp_text_char(out, name[i]);
            cp_text_char(out, ']');
            continue;
        }
        if (escape) {
            cp_text_char(out, '\\');
        }
        cp_text_char(out, name[i]);
    }
    return (bool)!out->failed;
}

static void board_limits(const CpPcbRun *run, CpJsonWriter *w)
{
    static const struct {
        const char *key;
        CpPcbLimitKind kind;
    } keys[] = {
        {"min_clearance", CP_PCB_LIMIT_CLEARANCE},
        {"min_copper_edge_clearance", CP_PCB_LIMIT_EDGE_CLEARANCE},
        {"min_hole_clearance", CP_PCB_LIMIT_HOLE_CLEARANCE},
        {"min_hole_to_hole", CP_PCB_LIMIT_HOLE_TO_HOLE},
        {"min_through_hole_diameter", CP_PCB_LIMIT_HOLE_SIZE},
        {"min_track_width", CP_PCB_LIMIT_TRACK_WIDTH},
        {"min_via_annular_width", CP_PCB_LIMIT_ANNULAR_WIDTH},
        {"min_via_diameter", CP_PCB_LIMIT_VIA_DIAMETER}};
    cp_json_write_object(w, "board");
    cp_json_write_object(w, "design_settings");
    cp_json_write_object(w, "rules");
    for (size_t i = 0U; i < sizeof keys / sizeof keys[0]; ++i) {
        cp_json_write_micro(w, keys[i].key, run->model.limits[keys[i].kind].min);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

typedef struct {
    const char *name;
    unsigned long long priority;
    int64_t width;
    int64_t clearance;
} NetClass;

/* The priority of the class Default is the value that KiCad writes. */
static void net_class(const CpPcbRun *run, CpJsonWriter *w,
                      const NetClass *item)
{
    const int64_t hole = cp_pcb_via_hole(&run->model);
    const int64_t via = cp_pcb_via_diameter(run);
    cp_json_write_object(w, NULL);
    cp_json_write_uint(w, "bus_width", 12U);
    cp_json_write_micro(w, "clearance", item->clearance);
    cp_json_write_micro(w, "diff_pair_gap", item->clearance);
    cp_json_write_micro(w, "diff_pair_via_gap", item->clearance);
    cp_json_write_micro(w, "diff_pair_width", item->width);
    cp_json_write_uint(w, "line_style", 0U);
    cp_json_write_micro(w, "microvia_diameter", via);
    cp_json_write_micro(w, "microvia_drill", hole);
    cp_json_write_text(w, "name", item->name);
    cp_json_write_text(w, "pcb_color", "rgba(0, 0, 0, 0.000)");
    cp_json_write_uint(w, "priority", item->priority);
    cp_json_write_text(w, "schematic_color", "rgba(0, 0, 0, 0.000)");
    cp_json_write_micro(w, "track_width", item->width);
    cp_json_write_micro(w, "via_diameter", via);
    cp_json_write_micro(w, "via_drill", hole);
    cp_json_write_uint(w, "wire_width", 6U);
    cp_json_write_end(w);
}

static void net_classes(const CpPcbRun *run, CpJsonWriter *w)
{
    const NetClass standard = {"Default", 2147483647U,
        run->model.limits[CP_PCB_LIMIT_TRACK_WIDTH].min,
        run->model.limits[CP_PCB_LIMIT_CLEARANCE].min};
    cp_json_write_array(w, "classes");
    net_class(run, w, &standard);
    for (size_t i = 0U; i < run->model.class_count; ++i) {
        const NetClass item = {class_id(run, (int)i), (unsigned long long)i,
                               cp_pcb_default_width(run, i),
                               cp_pcb_default_clearance(run, i)};
        net_class(run, w, &item);
    }
    cp_json_write_end(w);
}

static bool net_patterns(const CpPcbRun *run, CpJsonWriter *w)
{
    char pattern[(CP_PCB_KICAD_NAME_CAP * 3) + 1] = {0};
    bool good = true;
    cp_json_write_null(w, "netclass_assignments");
    cp_json_write_array(w, "netclass_patterns");
    for (size_t i = 0U; i < run->rail.facts.graph.net_count; ++i) {
        CpText text;
        if (run->check.class_of[i] < 0 || run->nets[i].name[0] == '\0') {
            continue;
        }
        cp_text_init(&text, pattern, sizeof pattern);
        good = (bool)(cp_pcb_net_pattern(run->nets[i].name, &text) && good);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "netclass",
                           class_id(run, run->check.class_of[i]));
        cp_json_write_text(w, "pattern", pattern);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    return good;
}

/* The members are those of the generated project file, and the settings. */
bool cp_pcb_write_project(const CpPcbRun *run, CpText *out)
{
    CpSink sink;
    CpJsonWriter w;
    char file[CP_NAME_CAP] = {0};
    CpText name;
    if (run == NULL || out == NULL) {
        return false;
    }
    cp_text_init(&name, file, sizeof file);
    cp_text_add(&name, run->project.project);
    cp_text_add(&name, ".kicad_pro");
    cp_sink_buffer(&sink, out->data, out->cap);
    cp_json_write_init_sink(&w, &sink);
    cp_json_write_object(&w, NULL);
    board_limits(run, &w);
    cp_json_write_array(&w, "boards");
    cp_json_write_end(&w);
    cp_json_write_object(&w, "meta");
    cp_json_write_text(&w, "filename", file);
    cp_json_write_uint(&w, "version", 3U);
    cp_json_write_end(&w);
    cp_json_write_object(&w, "net_settings");
    net_classes(run, &w);
    cp_json_write_object(&w, "meta");
    cp_json_write_uint(&w, "version", 5U);
    cp_json_write_end(&w);
    bool good = net_patterns(run, &w);
    cp_json_write_end(&w);
    cp_json_write_object(&w, "schematic");
    cp_json_write_end(&w);
    cp_json_write_array(&w, "sheets");
    cp_json_write_end(&w);
    cp_json_write_object(&w, "text_variables");
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    if (!good || name.failed || !cp_json_write_finish(&w)
        || cp_sink_overflowed(&sink)) {
        return false;
    }
    out->len = sink.len;
    return true;
}
