#include "handoff_internal.h"
#include "table_write.h"
#include "text.h"

#include <string.h>

/* The derived files of a package that a person reads. Each text of an input is
 * escaped, and the page has no script and no address outside the package. */

const char cp_handoff_scope[] =
    "This package is for the schematic only. It gives no permission to make a board, to order parts or to start production. No board exists, so each check that needs one is still open.";

/* Requirements matrix */

typedef struct {
    const CpReviewRow *row;
    const CpRequirement *requirement;
    char limits[CP_REVIEW_LIMITS_CAP];
    char measured[96];
} RowText;

static void row_text(const CpHandoff *h, size_t index, RowText *out)
{
    out->row = &h->review.rows[index];
    out->requirement = &h->review.requirements.requirements
        .requirements[out->row->requirement];
    if (!cp_review_limits_text(out->requirement, out->limits)) {
        out->limits[0] = '\0';
    }
    if (!out->row->has_measured
        || !cp_quantity_format(&out->row->measured, out->measured,
                               sizeof out->measured)) {
        out->measured[0] = '\0';
    }
}

/* The columns of the table, in this order. */
enum { COLUMNS = 11 };

static const char *const column_names[COLUMNS] = {"Requirement", "Subject",
    "Case", "Method", "Stage", "Mandatory", "Limits", "Measured", "Result",
    "Reason", "Evidence"};

static const char *cell_of(const RowText *t, size_t column)
{
    const CpReviewRow *row = t->row;
    const char *const cells[COLUMNS] = {t->requirement->id,
        t->requirement->subject, cp_operating_point_name(row->point),
        t->requirement->verifications[row->method].name,
        row->due ? "schematic" : "production", row->mandatory ? "yes" : "no",
        t->limits, t->measured, cp_evidence_state_name(row->state),
        row->reason, row->evidence};
    return cells[column];
}

void cp_handoff_write_matrix(const CpHandoff *h, CpSink *sink)
{
    RowText text;
    for (size_t c = 0U; c < (size_t)COLUMNS; ++c) {
        cp_csv_cell(sink, column_names[c], (bool)(c + 1U == (size_t)COLUMNS));
    }
    for (size_t i = 0U; i < h->review.row_count; ++i) {
        row_text(h, i, &text);
        for (size_t c = 0U; c < (size_t)COLUMNS; ++c) {
            cp_csv_cell(sink, cell_of(&text, c),
                        (bool)(c + 1U == (size_t)COLUMNS));
        }
    }
}

/* Draft */

void cp_handoff_write_draft(const CpHandoff *h, CpSink *sink)
{
    cp_sink_text(sink, "DRAFT. NOT APPROVED.\r\n\r\nNo valid approval of a person covered this exact revision when Copperline\r\nwrote this package.\r\n\r\nReview:   ");
    cp_sink_text(sink, h->review.name);
    cp_sink_text(sink, "\r\nManifest: ");
    cp_sink_text(sink, h->review.manifest);
    cp_sink_text(sink, h->complete
        ? "\r\n\r\nEach necessary file is in the package, and no result blocks it.\r\n"
        : "\r\n\r\nTHE PACKAGE IS NOT COMPLETE. See " CP_HANDOFF_PAGE ".\r\n");
    cp_sink_text(sink, "An approval changes this file only when Copperline writes a new package.\r\n");
}

/* Page */

static void html(CpSink *sink, const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        const char c = text[i];
        if (c == '&') {
            cp_sink_text(sink, "&amp;");
        } else if (c == '<') {
            cp_sink_text(sink, "&lt;");
        } else if (c == '>') {
            cp_sink_text(sink, "&gt;");
        } else if (c == '"') {
            cp_sink_text(sink, "&quot;");
        } else {
            cp_sink_char(sink, c);
        }
    }
}

static bool is_plain(char c)
{
    return (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                  || (c >= '0' && c <= '9') || c == '/' || c == '.'
                  || c == '-' || c == '_');
}

/* "./" makes each path relative, also one with a ':'. */
static void link_to(CpSink *sink, const char *path)
{
    static const char digits[] = "0123456789ABCDEF";
    cp_sink_text(sink, "<a href=\"./");
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        const unsigned byte = (unsigned)(unsigned char)path[i];
        if (is_plain(path[i])) {
            cp_sink_char(sink, path[i]);
        } else {
            cp_sink_char(sink, '%');
            cp_sink_char(sink, digits[byte / 16U]);
            cp_sink_char(sink, digits[byte % 16U]);
        }
    }
    cp_sink_text(sink, "\">");
    html(sink, path);
    cp_sink_text(sink, "</a>");
}

static void cell(CpSink *sink, const char *text)
{
    cp_sink_text(sink, "<td>");
    html(sink, text);
    cp_sink_text(sink, "</td>");
}

static void number(CpSink *sink, unsigned long long value)
{
    char digits[32];
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    cp_sink_text(sink, digits);
}

static void head(const CpHandoff *h, CpSink *sink)
{
    cp_sink_text(sink, "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>");
    cp_sink_text(sink, h->mark ? "" : "DRAFT ");
    html(sink, h->review.inputs[CP_REVIEW_IN_DESIGN].path);
    cp_sink_text(sink, " handoff</title>\n<style>\n"
        "body{font:16px/1.5 system-ui,sans-serif;margin:2rem auto;max-width:75rem;padding:0 1rem;color:#1a1a1a;background:#fff}\n"
        "table{border-collapse:collapse;width:100%}th,td{border:1px solid #999;padding:.3rem .5rem;text-align:left;vertical-align:top;overflow-wrap:break-word}\n"
        "div.t{overflow-x:auto}p.m{border:3px solid #a40000;padding:1rem;font-weight:700}p.a{border-color:#00602b}code,a{overflow-wrap:anywhere}\n"
        "</style>\n</head>\n<body>\n<h1>Schematic handoff: ");
    html(sink, h->review.inputs[CP_REVIEW_IN_DESIGN].path);
    cp_sink_text(sink, "</h1>\n");
}

static void status(const CpHandoff *h, CpSink *sink)
{
    cp_sink_text(sink, h->mark ? "<p class=\"m a\">APPROVED. "
                                   : "<p class=\"m\">DRAFT. NOT APPROVED. ");
    cp_sink_text(sink, h->mark
        ? "A person approved this exact manifest."
        : (h->complete
           ? "Each necessary file is here, and no result blocks the approval. A person must review and sign the exact manifest."
           : "THE PACKAGE IS NOT COMPLETE. The parts below that are missing or that block it must be corrected first."));
    cp_sink_text(sink, "</p>\n<p>");
    html(sink, cp_handoff_scope);
    cp_sink_text(sink, "</p>\n<p>Review file: ");
    link_to(sink, h->review.name);
    cp_sink_text(sink, "<br>Manifest: <code>");
    html(sink, h->review.manifest);
    cp_sink_text(sink, "</code></p>\n");
}

static void open_list(CpSink *sink, size_t *count, const char *title)
{
    if (*count == 0U) {
        cp_sink_text(sink, "<h2>");
        cp_sink_text(sink, title);
        cp_sink_text(sink, "</h2>\n<ul>\n");
    }
    (*count)++;
    cp_sink_text(sink, "<li>");
}

static void problems(const CpHandoff *h, CpSink *sink)
{
    size_t count = 0U;
    static const char title[] = "What is missing or blocks";
    for (size_t i = 0U; i < h->missing_count; ++i) {
        open_list(sink, &count, title);
        cp_sink_text(sink, "No file with the role ");
        html(sink, h->missing[i]);
        cp_sink_text(sink, "</li>\n");
    }
    for (size_t i = 0U; i < h->review.input_count; ++i) {
        const char *problem = cp_review_input_problem(&h->review, i);
        if (problem != NULL) {
            open_list(sink, &count, title);
            html(sink, h->review.inputs[i].path);
            cp_sink_text(sink, cp_text_is(problem, "check_not_passed")
                ? ": this check did not pass</li>\n"
                : ": made from another revision</li>\n");
        }
    }
    for (size_t i = 0U; i < h->review.row_count; ++i) {
        const CpReviewRow *row = &h->review.rows[i];
        if (cp_review_row_blocks(row)) {
            open_list(sink, &count, title);
            html(sink, row->key);
            cp_sink_text(sink, ": ");
            html(sink, cp_evidence_state_name(row->state));
            cp_sink_text(sink, ", ");
            html(sink, row->reason);
            cp_sink_text(sink, "</li>\n");
        }
    }
    cp_sink_text(sink, count == 0U ? "" : "</ul>\n");
}

/* The files that a person opens first. A directory of drawings has one index. */
static bool is_first(const CpHandoffFile *file)
{
    static const char *const roles[] = {
        CP_REVIEW_KIND_BOM, CP_REVIEW_KIND_ASSUMPTIONS,
        CP_REVIEW_KIND_TEST_POINTS, CP_REVIEW_KIND_BENCH};
    static const char index[] = "/index.html";
    const size_t length = strlen(file->path);
    const size_t tail = sizeof index - 1U;
    if (cp_text_is(file->role, CP_REVIEW_KIND_DRAWINGS)) {
        return (bool)(length > tail
                      && cp_text_is(&file->path[length - tail], index));
    }
    for (size_t i = 0U; i < sizeof roles / sizeof roles[0]; ++i) {
        if (cp_text_is(file->role, roles[i])) {
            return true;
        }
    }
    return cp_text_is(file->role, "settings");
}

static void first_files(const CpHandoff *h, CpSink *sink)
{
    cp_sink_text(sink, "<h2>Open these files first</h2>\n<ul>\n");
    for (size_t i = 0U; i < h->files.count; ++i) {
        if (is_first(&h->files.files[i])) {
            cp_sink_text(sink, "<li>");
            link_to(sink, h->files.files[i].path);
            cp_sink_text(sink, " (");
            html(sink, h->files.files[i].role);
            cp_sink_text(sink, ")</li>\n");
        }
    }
    cp_sink_text(sink, "</ul>\n");
}

const char *cp_handoff_decision_state(const CpHandoff *h)
{
    return h->mark ? "approved" : "open";
}

static void decisions(const CpHandoff *h, CpSink *sink)
{
    cp_sink_text(sink, "<h2>Decisions</h2>\n<p>In a draft, each decision is open here. <code>copperline review</code> shows the decisions of a person after that time.</p>\n<div class=\"t\"><table>\n<tr><th>Item</th><th>Decision</th><th>Open risk</th><th>State</th><th>Person</th></tr>\n");
    for (size_t i = 0U; i < h->review.item_count; ++i) {
        const CpReviewItem *item = &h->review.items[i];
        cp_sink_text(sink, "<tr>");
        cell(sink, item->id);
        cell(sink, item->title);
        cell(sink, item->risk);
        cell(sink, cp_handoff_decision_state(h));
        cell(sink, h->mark && item->last != NULL
            ? item->last->authority.person : "");
        cp_sink_text(sink, "</tr>\n");
    }
    cp_sink_text(sink, "</table></div>\n");
}

static void matrix(const CpHandoff *h, CpSink *sink)
{
    RowText text;
    cp_sink_text(sink, "<h2>Requirements</h2>\n<p>A row with the stage \"production\" needs the board or a measurement. It is still open.</p>\n<div class=\"t\"><table>\n<tr>");
    for (size_t c = 0U; c < (size_t)COLUMNS; ++c) {
        cp_sink_text(sink, "<th>");
        cp_sink_text(sink, column_names[c]);
        cp_sink_text(sink, "</th>");
    }
    cp_sink_text(sink, "</tr>\n");
    for (size_t i = 0U; i < h->review.row_count; ++i) {
        row_text(h, i, &text);
        cp_sink_text(sink, "<tr>");
        for (size_t c = 0U; c < (size_t)COLUMNS; ++c) {
            cell(sink, cell_of(&text, c));
        }
        cp_sink_text(sink, "</tr>\n");
    }
    cp_sink_text(sink, "</table></div>\n");
}

static void files(const CpHandoff *h, CpSink *sink)
{
    cp_sink_text(sink, "<h2>Files</h2>\n<div class=\"t\"><table>\n<tr><th>Role</th><th>File</th><th>Input</th><th>Bytes</th><th>SHA-256</th></tr>\n");
    for (size_t i = 0U; i < h->files.count; ++i) {
        const CpHandoffFile *file = &h->files.files[i];
        cp_sink_text(sink, "<tr>");
        cell(sink, file->role);
        cp_sink_text(sink, "<td>");
        link_to(sink, file->path);
        cp_sink_text(sink, "</td>");
        cell(sink, file->id);
        cp_sink_text(sink, "<td>");
        number(sink, file->bytes);
        cp_sink_text(sink, "</td><td><code>");
        html(sink, file->hash);
        cp_sink_text(sink, "</code></td></tr>\n");
    }
    cp_sink_text(sink, "</table></div>\n");
}

void cp_handoff_write_page(const CpHandoff *h, CpSink *sink)
{
    head(h, sink);
    status(h, sink);
    problems(h, sink);
    first_files(h, sink);
    cp_sink_text(sink, "<h2>How to check this package</h2>\n<p>Run <code>copperline check handoff &lt;this directory&gt;</code>. It calculates each digest, each result and the approval again. It also makes this page again and compares it.</p>\n");
    decisions(h, sink);
    matrix(h, sink);
    files(h, sink);
    cp_sink_text(sink, "</body>\n</html>\n");
}
