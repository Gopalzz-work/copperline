#include "drawings_html.h"
#include "text.h"

/* The page of one sheet: the drawing of KiCad, with the marks of the findings
 * and the links to the child sheets above it. The marks are not part of the
 * drawing, so a reader can hide them. The three kinds of marks have three
 * shapes, because a print has no colour. */

enum {
    MAX_TAGS = 512,
    RING = 2000000,
    TAG_HEIGHT = 3000000,
    TAG_LETTER = 1600000,
    TAG_TRIES = 48,
    TAG_STEP = 1500000
};

typedef enum {
    MARK_DRAWING = 0,
    MARK_RULE = 1,
    MARK_OPEN = 2
} MarkKind;

typedef struct {
    CpSchemBox tags[MAX_TAGS];
    size_t count;
    size_t omitted;
} Tags;

/* One drawing at a time. */
static Tags tags; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void write_attribute(CpSink *sink, const char *name, int64_t length)
{
    cp_sink_char(sink, ' ');
    cp_sink_text(sink, name);
    cp_sink_text(sink, "=\"");
    cp_html_length(sink, length);
    cp_sink_char(sink, '"');
}

static void write_box(CpSink *sink, const CpSchemBox *box)
{
    write_attribute(sink, "x", box->left);
    write_attribute(sink, "y", box->top);
    write_attribute(sink, "width", box->right - box->left);
    write_attribute(sink, "height", box->bottom - box->top);
}

/* Tags */

static bool is_free(const CpSchemBox *box)
{
    for (size_t i = 0U; i < tags.count; ++i) {
        if (cp_rv_boxes_meet(&tags.tags[i], box)) {
            return false;
        }
    }
    return true;
}

/* A place next to the ring that no other tag has. The tries go around the ring
 * and then away from it. The last try is used in any case. */
static CpSchemBox place_tag(int64_t x, int64_t y, int64_t width) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const int sides[8][2] = {{1, -1}, {1, 1}, {-1, -1}, {-1, 1},
                                    {0, -1}, {0, 1}, {1, 0}, {-1, 0}};
    CpSchemBox box = {0, 0, 0, 0};
    for (size_t i = 0U; i < (size_t)TAG_TRIES; ++i) {
        const int *side = sides[i % 8U];
        const int64_t away = (int64_t)RING
            + ((int64_t)(i / 8U) * (int64_t)TAG_STEP);
        const int64_t mid_x = x + (side[0] * (away + (width / 2)));
        const int64_t mid_y = y
            + (side[1] * (away + ((int64_t)TAG_HEIGHT / 2)));
        const CpSchemBox next = {mid_x - (width / 2),
            mid_y - ((int64_t)TAG_HEIGHT / 2), mid_x + (width / 2),
            mid_y + ((int64_t)TAG_HEIGHT / 2)};
        box = next;
        if (is_free(&box)) {
            break;
        }
    }
    return box;
}

static void write_shape(CpSink *sink, MarkKind kind, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox square = {x - RING, y - RING, x + RING, y + RING};
    if (kind == MARK_DRAWING) {
        cp_sink_text(sink, "<circle");
        write_attribute(sink, "cx", x);
        write_attribute(sink, "cy", y);
        write_attribute(sink, "r", RING);
    } else {
        cp_sink_text(sink, "<rect");
        write_box(sink, &square);
    }
    if (kind == MARK_RULE) {
        cp_sink_text(sink, " transform=\"rotate(45 ");
        cp_html_length(sink, x);
        cp_sink_char(sink, ' ');
        cp_html_length(sink, y);
        cp_sink_text(sink, ")\"");
    }
    cp_sink_text(sink, "/>");
}

static void write_mark(const CpHtml *page, MarkKind kind, size_t number, // NOLINT(bugprone-easily-swappable-parameters)
                       int64_t x, int64_t y)
{
    static const char letters[] = "DEO";
    CpSink *sink = page->sink;
    char name[CP_RV_ZONE_CAP];
    CpText text;
    if (tags.count >= (size_t)MAX_TAGS) {
        tags.omitted++;
        return;
    }
    cp_text_init(&text, name, sizeof name);
    cp_text_char(&text, letters[(size_t)kind]);
    cp_text_uint(&text, (unsigned long long)number);
    const CpSchemBox box = place_tag(x, y,
        (int64_t)text.len * (int64_t)TAG_LETTER);
    tags.tags[tags.count] = box;
    tags.count++;
    cp_sink_text(sink, "<g>");
    write_shape(sink, kind, x, y);
    cp_sink_text(sink, "<rect class=\"tag\"");
    write_box(sink, &box);
    cp_sink_text(sink, "/><text text-anchor=\"middle\"");
    write_attribute(sink, "x", (box.left + box.right) / 2);
    write_attribute(sink, "y", box.bottom - 700000);
    cp_sink_char(sink, '>');
    cp_sink_text(sink, name);
    cp_sink_text(sink, "</text></g>\n");
}

static void write_marks(const CpHtml *page, size_t instance)
{
    const CpDrawings *r = page->drawings;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    tags.count = 0U;
    tags.omitted = 0U;
    for (size_t i = 0U; i < s->finding_count && r->has_rules; ++i) {
        const CpSnapRange items = s->findings[i].items;
        if (cp_drawings_rule_here(r, i, instance) && items.count > 0U) {
            write_mark(page, MARK_RULE, i + 1U, s->items[items.start].x,
                       s->items[items.start].y);
        }
    }
    for (size_t i = 0U; i < r->finding_count; ++i) {
        const CpRvFinding *f = &r->findings[r->finding_order[i]];
        if (cp_drawings_finding_here(r, f, instance)) {
            write_mark(page, MARK_DRAWING, i + 1U, f->x, f->y);
        }
    }
    for (size_t i = 0U; i < r->open_pins; ++i) {
        const CpRvSpot *spot = &r->spots[r->open_list[i]];
        if (spot->placed && spot->instance == (int)instance) {
            write_mark(page, MARK_OPEN, i + 1U, spot->x, spot->y);
        }
    }
}

/* Links to other sheets */

static void write_children(const CpHtml *page, size_t instance)
{
    const CpDrawings *r = page->drawings;
    for (size_t i = 0U; i < r->instance_count; ++i) {
        const CpRvInstance *child = &r->instances[i];
        char name[CP_HTML_NAME_CAP];
        if (child->parent != (int)instance) {
            continue;
        }
        cp_html_sheet_name(i, name);
        cp_sink_text(page->sink, "<a href=\"");
        cp_sink_text(page->sink, name);
        cp_sink_text(page->sink, ".html\"><title>Open page ");
        cp_html_text(page->sink, cp_drawings_page(r, i));
        cp_sink_text(page->sink, ": ");
        cp_html_text(page->sink, cp_drawings_word(r, child->name));
        cp_sink_text(page->sink, "</title><rect");
        write_box(page->sink, &r->links[child->link].box);
        cp_sink_text(page->sink, "/></a>\n");
    }
}

static void write_navigation(const CpHtml *page, size_t instance)
{
    const CpDrawings *r = page->drawings;
    const int parent = r->instances[instance].parent;
    cp_sink_text(page->sink, "<nav><a href=\"../index.html\">Results</a>");
    if (parent >= 0) {
        cp_sink_text(page->sink, "Up to ");
        cp_html_sheet_link(page, (size_t)parent);
    }
    if (instance > 0U) {
        cp_sink_text(page->sink, "Previous: ");
        cp_html_sheet_link(page, instance - 1U);
    }
    if (instance + 1U < r->instance_count) {
        cp_sink_text(page->sink, "Next: ");
        cp_html_sheet_link(page, instance + 1U);
    }
    cp_sink_text(page->sink, "</nav>\n");
}

static void write_drawing(const CpHtml *page, size_t instance)
{
    const CpDrawings *r = page->drawings;
    const CpRvInstance *at = &r->instances[instance];
    const CpRvFile *file = &r->files[at->file];
    CpSink *sink = page->sink;
    char name[CP_HTML_NAME_CAP];
    if (!at->drawn) {
        cp_sink_text(sink, "<p class=\"bad\">NO DRAWING. ");
        cp_html_text(sink, r->drawing.message);
        cp_sink_text(sink, "</p>\n");
        return;
    }
    cp_html_sheet_name(instance, name);
    cp_sink_text(sink, "<input type=\"checkbox\" id=\"marks\" checked> <label for=\"marks\">Show the marks. Circle D: finding about the drawing. Diamond E: finding of KiCad. Square O: open pin.</label> <a href=\"../drawings/");
    cp_sink_text(sink, name);
    cp_sink_text(sink, ".svg\">Drawing only</a>\n<div class=\"sheet\"><img alt=\"Drawing of the sheet\" src=\"../drawings/");
    cp_sink_text(sink, name);
    cp_sink_text(sink, ".svg\">\n<svg viewBox=\"0 0 ");
    cp_html_length(sink, file->width);
    cp_sink_char(sink, ' ');
    cp_html_length(sink, file->height);
    cp_sink_text(sink, "\">\n");
    write_children(page, instance);
    cp_sink_text(sink, "<g class=\"marks\">\n");
    write_marks(page, instance);
    cp_sink_text(sink, "</g>\n</svg></div>\n");
    if (tags.omitted > 0U) {
        cp_sink_text(sink, "<p class=\"bad\">");
        cp_html_uint(sink, (unsigned long long)tags.omitted);
        cp_sink_text(sink, " more marks are only in the lists below.</p>\n");
    }
}

void cp_drawings_sheet_page(const CpDrawings *drawings, size_t instance,
                            CpSink *sink)
{
    const CpHtml page = {drawings, sink, "../"};
    const CpRvInstance *at = &drawings->instances[instance];
    const CpRvFile *file = &drawings->files[at->file];
    const char *title = cp_drawings_word(drawings, file->title);
    cp_html_start(&page, cp_drawings_word(drawings, at->name));
    write_navigation(&page, instance);
    cp_sink_text(sink, "<h1>Page ");
    cp_html_text(sink, cp_drawings_page(drawings, instance));
    cp_sink_text(sink, ": ");
    cp_html_text(sink, title[0] == '\0' ? cp_drawings_word(drawings, at->name)
                                        : title);
    cp_sink_text(sink, "</h1>\n<p>");
    cp_html_text(sink, cp_drawings_word(drawings, at->place));
    cp_sink_text(sink, ", file ");
    cp_html_text(sink, file->name);
    cp_sink_text(sink, ", revision ");
    cp_html_text(sink, file->revision == 0U ? "UNKNOWN"
        : cp_drawings_word(drawings, file->revision));
    cp_sink_text(sink, "</p>\n");
    write_drawing(&page, instance);
    cp_html_rules(&page, (int)instance);
    cp_html_open_pins(&page, (int)instance);
    cp_html_findings(&page, (int)instance);
    cp_html_end(&page);
}
