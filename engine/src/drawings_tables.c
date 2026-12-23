#include "drawings_html.h"
#include "schem_expect.h"
#include "text.h"

/* The tables of the review pages. All pins and nets come from the netlist of
 * KiCad and not from the texts on the sheets. */

/* A net with more pins has only a link to its line in the table of nets. */
enum { MAX_ENDS = 12 };

static const CpSnapshot *snapshot_of(const CpHtml *page)
{
    return &page->drawings->check.sides[0].snapshot;
}

static const char *reference_of(const CpHtml *page, size_t component)
{
    const CpSnapshot *s = snapshot_of(page);
    return cp_snap_text(s, s->components[component].reference);
}

static void write_mark(const CpHtml *page, char kind, size_t number) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_sink_char(page->sink, kind);
    cp_html_uint(page->sink, (unsigned long long)number);
}

/* The page and the zone of a place. */
static void write_where(const CpHtml *page, size_t instance, int64_t x, // NOLINT(bugprone-easily-swappable-parameters)
                        int64_t y)
{
    const CpDrawings *r = page->drawings;
    char zone[CP_RV_ZONE_CAP];
    cp_drawings_zone(&r->files[r->instances[instance].file], x, y, zone);
    cp_html_sheet_link(page, instance);
    cp_sink_text(page->sink, zone[0] == '\0' ? "" : ", zone ");
    cp_sink_text(page->sink, zone);
}

/* Findings about the drawing */

static void write_finding(const CpHtml *page, size_t position)
{
    const CpDrawings *r = page->drawings;
    CpSink *sink = page->sink;
    const CpRvFinding *f = &r->findings[r->finding_order[position]];
    const CpRvRuleText *rule = cp_drawings_rule(f->rule);
    size_t shown = 0U;
    cp_sink_text(sink, "<tr><td>");
    write_mark(page, 'D', position + 1U);
    cp_sink_text(sink, rule->error ? "</td><td class=\"bad\">ERROR</td><td>"
                                   : "</td><td>warning</td><td>");
    for (size_t i = 0U; i < r->instance_count; ++i) {
        if (cp_drawings_finding_here(r, f, i)) {
            cp_sink_text(sink, shown > 0U ? "<br>" : "");
            write_where(page, i, f->x, f->y);
            shown++;
        }
    }
    cp_sink_text(sink, shown == 0U ? "facts file</td>" : "</td>");
    cp_html_cell(page, cp_drawings_word(r, f->object));
    cp_html_cell(page, cp_drawings_word(r, f->other));
    cp_html_cell(page, rule->message);
    cp_sink_text(sink, "</tr>\n");
}

void cp_html_findings(const CpHtml *page, int instance)
{
    const CpDrawings *r = page->drawings;
    CpSink *sink = page->sink;
    size_t shown = 0U;
    cp_sink_text(sink, "<h2 id=\"drawing\">Findings about the drawing</h2>\n");
    for (size_t i = 0U; i < r->finding_count; ++i) {
        const CpRvFinding *f = &r->findings[r->finding_order[i]];
        if (instance >= 0
            && !cp_drawings_finding_here(r, f, (size_t)instance)) {
            continue;
        }
        if (shown == 0U) {
            cp_sink_text(sink, "<div class=\"wide\"><table>\n<tr><th>Mark</th><th>Severity</th><th>Place</th><th>Object</th><th>Other object</th><th>Finding</th></tr>\n");
        }
        write_finding(page, i);
        shown++;
    }
    cp_sink_text(sink, shown == 0U ? "<p>None.</p>\n" : "</table></div>\n");
    const size_t omitted = r->error_total + r->warning_total
        - r->finding_count;
    if (omitted > 0U) {
        cp_sink_text(sink, "<p class=\"bad\">");
        cp_html_uint(sink, (unsigned long long)omitted);
        cp_sink_text(sink, " more findings are not in the list.</p>\n");
    }
}

/* Findings of KiCad */

static void write_rule(const CpHtml *page, size_t index)
{
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = snapshot_of(page);
    const CpSnapFinding *f = &s->findings[index];
    const int instance = r->rule_instance[index];
    const char *severity = cp_snap_text(s, f->severity);
    cp_sink_text(page->sink, "<tr><td>");
    write_mark(page, 'E', index + 1U);
    cp_sink_text(page->sink, "</td>");
    if (f->excluded) {
        cp_html_cell(page, "excluded in KiCad");
    } else {
        cp_html_cell(page, cp_text_is(severity, "error") ? "ERROR"
                                                         : severity);
    }
    cp_sink_text(page->sink, "<td>");
    if (instance >= 0 && f->items.count > 0U) {
        write_where(page, (size_t)instance, s->items[f->items.start].x,
                    s->items[f->items.start].y);
    } else if (instance >= 0) {
        cp_html_sheet_link(page, (size_t)instance);
    }
    cp_sink_text(page->sink, r->rule_shared[index]
        ? "<br>or another page with this file</td>" : "</td>");
    cp_html_cell(page, cp_snap_text(s, f->rule));
    cp_sink_text(page->sink, "<td>");
    cp_html_text(page->sink, cp_snap_text(s, f->text));
    for (size_t i = 0U; i < f->items.count; ++i) {
        cp_sink_text(page->sink, "<br>");
        cp_html_text(page->sink,
                     cp_snap_text(s, s->items[f->items.start + i].text));
    }
    cp_sink_text(page->sink, "</td></tr>\n");
}

/* An ignored rule hides its findings, so a person must see its name. */
static void write_ignored(const CpHtml *page)
{
    const CpSnapshot *s = snapshot_of(page);
    CpSink *sink = page->sink;
    if (page->drawings->rules_off > 0U) {
        cp_sink_text(sink, "<p class=\"bad\">The project turns off rules of this check, so an electrical error can be hidden. See the list below.</p>\n");
    }
    cp_sink_text(sink, "<p>Rules without a check:");
    for (size_t i = 0U; i < s->ignored_count; ++i) {
        const char *rule = cp_snap_text(s, s->ignored[i]);
        const bool usual = cp_schem_default_ignored(rule);
        cp_sink_text(sink, i == 0U ? " " : ", ");
        cp_sink_text(sink, usual ? "" : "TURNED OFF BY THE PROJECT: ");
        cp_html_text(sink, rule);
    }
    cp_sink_text(sink, s->ignored_count == 0U ? " none.</p>\n" : ".</p>\n");
}

void cp_html_rules(const CpHtml *page, int instance)
{
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = snapshot_of(page);
    CpSink *sink = page->sink;
    size_t shown = 0U;
    cp_sink_text(sink, "<h2 id=\"electrical\">Findings of the KiCad rules check</h2>\n");
    if (!r->has_rules) {
        cp_sink_text(sink, "<p class=\"bad\">NOT CHECKED. ");
        cp_html_text(sink, r->electrical.message);
        cp_sink_text(sink, "</p>\n");
        return;
    }
    write_ignored(page);
    for (size_t i = 0U; i < s->finding_count; ++i) {
        if (instance >= 0 && !cp_drawings_rule_here(r, i, (size_t)instance)) {
            continue;
        }
        if (shown == 0U) {
            cp_sink_text(sink, "<div class=\"wide\"><table>\n<tr><th>Mark</th><th>Severity</th><th>Place</th><th>Rule</th><th>Finding</th></tr>\n");
        }
        write_rule(page, i);
        shown++;
    }
    cp_sink_text(sink, shown == 0U ? "<p>None.</p>\n" : "</table></div>\n");
}

/* Pins */

static void write_function(const CpHtml *page, size_t pin)
{
    char function[CP_NAME_CAP];
    cp_drawings_function(page->drawings, pin, function);
    cp_html_cell(page, function);
}

static void write_pin_place(const CpHtml *page, size_t pin)
{
    const CpRvSpot *spot = &page->drawings->spots[pin];
    cp_sink_text(page->sink, "<td>");
    if (spot->placed) {
        write_where(page, (size_t)spot->instance, spot->x, spot->y);
    } else {
        cp_sink_text(page->sink, "UNKNOWN");
    }
    cp_sink_text(page->sink, "</td>");
}

static void write_open_pin(const CpHtml *page, size_t pin, size_t number) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = snapshot_of(page);
    cp_sink_text(page->sink, "<tr><td>");
    write_mark(page, 'O', number);
    cp_sink_text(page->sink, "</td>");
    cp_html_cell(page, reference_of(page, s->pins[pin].component));
    cp_html_cell(page, cp_snap_text(s, s->pins[pin].number));
    write_function(page, pin);
    cp_html_cell(page, cp_drawings_net_label(page->drawings, s->pins[pin].net));
    write_pin_place(page, pin);
    cp_sink_text(page->sink, "</tr>\n");
}

static bool not_possible(const CpHtml *page)
{
    if (page->drawings->has_netlist) {
        return false;
    }
    cp_sink_text(page->sink, "<p class=\"bad\">NOT CHECKED. ");
    cp_html_text(page->sink, page->drawings->electrical.message);
    cp_sink_text(page->sink, "</p>\n");
    return true;
}

void cp_html_open_pins(const CpHtml *page, int instance)
{
    const CpDrawings *r = page->drawings;
    size_t shown = 0U;
    cp_sink_text(page->sink, "<h2 id=\"open\">Open pins</h2>\n");
    if (not_possible(page)) {
        return;
    }
    cp_sink_text(page->sink, "<p>A pin that no other pin connects and that has no no-connect mark. A label can give a name to such a net.</p>\n");
    for (size_t i = 0U; i < r->open_pins; ++i) {
        const size_t pin = r->open_list[i];
        if (instance >= 0 && r->spots[pin].instance != instance) {
            continue;
        }
        cp_sink_text(page->sink, shown == 0U ? "<table>\n<tr><th>Mark</th><th>Part</th><th>Pin</th><th>Function</th><th>Net name</th><th>Place</th></tr>\n" : "");
        write_open_pin(page, pin, i + 1U);
        shown++;
    }
    cp_sink_text(page->sink, shown == 0U ? "<p>None.</p>\n" : "</table>\n");
}

/* A part in this list can be fitted or not. */
static void write_units(const CpHtml *page)
{
    const CpComparison *c = &page->drawings->check.comparison;
    if (page->drawings->units.status == CP_STATUS_OK) {
        return;
    }
    cp_sink_text(page->sink, "<p class=\"bad\">NOT CERTAIN. ");
    cp_html_text(page->sink, page->drawings->units.message);
    cp_sink_text(page->sink, "</p>\n");
    for (size_t i = 0U; i < c->stored; ++i) {
        cp_sink_text(page->sink, i == 0U
            ? "<table>\n<tr><th>Part</th><th>First unit</th><th>Other unit</th></tr>\n<tr>"
            : "<tr>");
        cp_html_cell(page, c->items[i].subject);
        cp_html_cell(page, c->items[i].expected);
        cp_html_cell(page, c->items[i].actual);
        cp_sink_text(page->sink, "</tr>\n");
    }
    cp_sink_text(page->sink, c->stored == 0U ? "" : "</table>\n");
}

void cp_html_unfitted(const CpHtml *page)
{
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = snapshot_of(page);
    size_t shown = 0U;
    const char *none = r->units.status == CP_STATUS_OK
        ? "<p>None.</p>\n" : "<p>KiCad states none.</p>\n";
    cp_sink_text(page->sink, "<h2 id=\"unfitted\">Unfitted parts</h2>\n");
    if (not_possible(page)) {
        return;
    }
    write_units(page);
    for (size_t i = 0U; i < s->component_count; ++i) {
        const CpSnapComponent *c = &s->components[r->component_order[i]];
        if (c->fitted) {
            continue;
        }
        cp_sink_text(page->sink, shown == 0U
            ? "<table>\n<tr><th>Part</th><th>Value</th></tr>\n" : "");
        cp_sink_text(page->sink, "<tr>");
        cp_html_cell(page, cp_snap_text(s, c->reference));
        cp_html_cell(page, cp_snap_text(s, c->value));
        cp_sink_text(page->sink, "</tr>\n");
        shown++;
    }
    cp_sink_text(page->sink, shown > 0U ? "</table>\n" : none);
}

static void write_end(const CpHtml *page, size_t pin)
{
    const CpSnapshot *s = snapshot_of(page);
    const size_t component = s->pins[pin].component;
    cp_sink_text(page->sink, "<a href=\"#c");
    cp_html_uint(page->sink, (unsigned long long)component);
    cp_sink_text(page->sink, "\">");
    cp_html_text(page->sink, reference_of(page, component));
    cp_sink_text(page->sink, "</a>.");
    cp_html_text(page->sink, cp_snap_text(s, s->pins[pin].number));
    cp_sink_text(page->sink,
                 s->components[component].fitted ? "" : " (not fitted)");
}

/* Two cells: the net and its other pins. */
static void write_net_cells(const CpHtml *page, size_t pin)
{
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = snapshot_of(page);
    const size_t net = s->pins[pin].net;
    if (cp_drawings_net_alone(r, net)) {
        cp_sink_text(page->sink, cp_drawings_pin_open(r, pin)
            ? "<td>OPEN " : "<td>not used ");
        cp_html_text(page->sink, cp_drawings_net_label(r, net));
        cp_sink_text(page->sink, "</td>");
        cp_html_cell(page, "");
        return;
    }
    cp_sink_text(page->sink, "<td><a href=\"#n");
    cp_html_uint(page->sink, (unsigned long long)net);
    cp_sink_text(page->sink, "\">");
    cp_html_text(page->sink, cp_snap_text(s, s->nets[net].name));
    cp_sink_text(page->sink, "</a></td><td>");
    if (s->nets[net].pins > (size_t)MAX_ENDS) {
        cp_html_uint(page->sink, (unsigned long long)s->nets[net].pins - 1ULL);
        cp_sink_text(page->sink, " other pins, see the net</td>");
        return;
    }
    bool first = true;
    for (size_t k = r->net_start[net]; k < r->net_start[net + 1U]; ++k) {
        if (r->net_pins[k] != pin) {
            cp_sink_text(page->sink, first ? "" : ", ");
            write_end(page, r->net_pins[k]);
            first = false;
        }
    }
    cp_sink_text(page->sink, "</td>");
}

static void write_component(const CpHtml *page, size_t index)
{
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = snapshot_of(page);
    const CpSnapComponent *c = &s->components[index];
    cp_sink_text(page->sink, "<h3 id=\"c");
    cp_html_uint(page->sink, (unsigned long long)index);
    cp_sink_text(page->sink, "\">");
    cp_html_text(page->sink, cp_snap_text(s, c->reference));
    cp_sink_text(page->sink, ": ");
    cp_html_text(page->sink, cp_snap_text(s, c->value));
    cp_sink_text(page->sink, c->fitted ? "" : " (NOT FITTED)");
    cp_sink_text(page->sink, "</h3>\n<table>\n<tr><th>Pin</th><th>Function</th><th>Net</th><th>Goes to</th><th>Place</th></tr>\n");
    for (size_t k = r->pin_start[index]; k < r->pin_start[index + 1U]; ++k) {
        const size_t pin = r->pin_order[k];
        cp_sink_text(page->sink, "<tr>");
        cp_html_cell(page, cp_snap_text(s, s->pins[pin].number));
        write_function(page, pin);
        write_net_cells(page, pin);
        write_pin_place(page, pin);
        cp_sink_text(page->sink, "</tr>\n");
    }
    cp_sink_text(page->sink, "</table>\n");
}

void cp_html_components(const CpHtml *page)
{
    const CpDrawings *r = page->drawings;
    cp_sink_text(page->sink, "<h2 id=\"pins\">Pin index</h2>\n");
    if (not_possible(page)) {
        return;
    }
    cp_sink_text(page->sink,
                 "<p>From the netlist that KiCad reads.</p>\n");
    for (size_t i = 0U; i < snapshot_of(page)->component_count; ++i) {
        write_component(page, r->component_order[i]);
    }
}

void cp_html_nets(const CpHtml *page)
{
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = snapshot_of(page);
    cp_sink_text(page->sink, "<h2 id=\"nets\">Nets</h2>\n");
    if (not_possible(page)) {
        return;
    }
    cp_sink_text(page->sink, "<div class=\"wide\"><table>\n<tr><th>Net</th><th>Operating range</th><th>Test point</th><th>Pins</th></tr>\n");
    for (size_t i = 0U; i < s->net_count; ++i) {
        const size_t net = r->net_order[i];
        const CpRvNetFact *fact = cp_drawings_net_fact(r, net);
        const int point = cp_drawings_test_point(r, net);
        if (cp_drawings_net_alone(r, net)) {
            continue;
        }
        cp_sink_text(page->sink, "<tr id=\"n");
        cp_html_uint(page->sink, (unsigned long long)net);
        cp_sink_text(page->sink, "\">");
        cp_html_cell(page, cp_snap_text(s, s->nets[net].name));
        cp_html_fact(page, fact == NULL ? "" : fact->range);
        cp_html_fact(page, point < 0 ? ""
                                     : reference_of(page, (size_t)point));
        cp_sink_text(page->sink, "<td>");
        for (size_t k = r->net_start[net]; k < r->net_start[net + 1U]; ++k) {
            cp_sink_text(page->sink, k == r->net_start[net] ? "" : ", ");
            write_end(page, r->net_pins[k]);
        }
        cp_sink_text(page->sink, "</td></tr>\n");
    }
    cp_sink_text(page->sink, "</table></div>\n");
}

/* Connectors */

static void write_state(const CpHtml *page, const CpRvContact *contact)
{
    CpSink *sink = page->sink;
    if (contact == NULL) {
        cp_html_fact(page, "");
        return;
    }
    cp_sink_text(sink, "<td>");
    if (contact->conflict) {
        cp_sink_text(sink, "<span class=\"bad\">DOES NOT AGREE WITH THE NETLIST.</span> ");
    }
    if (contact->state == CP_FACT_DISPUTED) {
        cp_sink_text(sink, "<span class=\"bad\">DISPUTED:</span> ");
        cp_html_text(sink, contact->dispute);
    } else {
        cp_sink_text(sink, contact->state == CP_FACT_VERIFIED
            ? "verified" : "stated, not verified");
    }
    if (contact->source[0] != '\0') {
        cp_sink_text(sink, " (");
        cp_html_text(sink, contact->source);
        cp_sink_text(sink, ")");
    }
    cp_sink_text(sink, "</td>");
}

static void write_contact(const CpHtml *page, size_t pin)
{
    static const CpRvContact nothing = {.snap_pin = CP_RV_NONE};
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = snapshot_of(page);
    const size_t net = s->pins[pin].net;
    const CpRvContact *stated = cp_drawings_contact(r, pin);
    const CpRvContact *c = stated == NULL ? &nothing : stated;
    const CpRvNetFact *fact = cp_drawings_net_fact(r, net);
    const int point = cp_drawings_test_point(r, net);
    const char *range = fact == NULL ? "" : fact->range;
    const char *found = point < 0 ? "" : reference_of(page, (size_t)point);
    cp_sink_text(page->sink, "<tr>");
    cp_html_cell(page, cp_snap_text(s, s->pins[pin].number));
    cp_html_fact(page, c->socket);
    write_function(page, pin);
    write_net_cells(page, pin);
    cp_html_fact(page, c->harness);
    cp_html_fact(page, c->destination);
    cp_html_fact(page, c->range[0] == '\0' ? range : c->range);
    cp_html_fact(page, c->test_point[0] == '\0' ? found : c->test_point);
    write_state(page, stated);
    cp_sink_text(page->sink, "</tr>\n");
}

static void write_connector(const CpHtml *page, size_t index)
{
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = snapshot_of(page);
    const CpRvConnector *c = cp_drawings_connector(r, index);
    CpSink *sink = page->sink;
    cp_sink_text(sink, "<h3>");
    cp_html_text(sink, cp_snap_text(s, s->components[index].reference));
    cp_sink_text(sink, ": ");
    cp_html_text(sink, cp_snap_text(s, s->components[index].value));
    cp_sink_text(sink, "</h3>\n<table>\n<tr><th>Mating view</th>");
    cp_html_fact(page, c == NULL ? "" : c->view);
    cp_sink_text(sink, "</tr>\n<tr><th>Mating part</th>");
    cp_html_fact(page, c == NULL ? "" : c->mate);
    cp_sink_text(sink, "</tr>\n<tr><th>Source</th>");
    cp_html_fact(page, c == NULL ? "" : c->source);
    cp_sink_text(sink, "</tr>\n</table>\n<div class=\"wide\"><table>\n<tr><th>Connector pin</th><th>Socket position</th><th>Function</th><th>Net</th><th>Goes to on this board</th><th>Harness</th><th>Destination</th><th>Operating range</th><th>Test point</th><th>Status</th></tr>\n");
    for (size_t k = r->pin_start[index]; k < r->pin_start[index + 1U]; ++k) {
        write_contact(page, r->pin_order[k]);
    }
    cp_sink_text(sink, "</table></div>\n");
}

void cp_html_service(const CpHtml *page)
{
    const CpDrawings *r = page->drawings;
    size_t shown = 0U;
    cp_sink_text(page->sink, "<h2 id=\"connectors\">Connectors</h2>\n");
    if (not_possible(page)) {
        return;
    }
    cp_sink_text(page->sink, "<p>The pin, the function and the net come from KiCad. The other columns come from the facts file of a person. UNKNOWN means that nobody stated it.</p>\n");
    for (size_t i = 0U; i < snapshot_of(page)->component_count; ++i) {
        const size_t index = r->component_order[i];
        if (cp_drawings_in_service_table(r, index)) {
            write_connector(page, index);
            shown++;
        }
    }
    cp_sink_text(page->sink, shown == 0U ? "<p>None.</p>\n" : "");
}
