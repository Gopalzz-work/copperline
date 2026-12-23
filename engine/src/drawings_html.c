#include "drawings_html.h"
#include "text.h"

static const char style[] =
    "body{font:15px/1.45 system-ui,sans-serif;margin:0 auto;padding:1rem 1.5rem 4rem;max-width:90rem;color:#111;background:#fff}\n"
    "h1{font-size:1.5rem;margin:.6rem 0}h2{font-size:1.15rem;margin:2rem 0 .5rem}h3{font-size:1rem;margin:1.2rem 0 .3rem}\n"
    "a{color:#0b4a8f}nav a{margin-right:1rem}.draft{border:2px solid #111;padding:.4rem .8rem;font-weight:700;display:inline-block}\n"
    "table{border-collapse:collapse;margin:.3rem 0 1rem}th,td{border:1px solid #999;padding:.2rem .5rem;text-align:left;vertical-align:top}\n"
    "th{background:#eee}td.unknown{font-weight:700;background:repeating-linear-gradient(45deg,#fff 0 6px,#e4e4e4 6px 8px)}\n"
    ".wide{overflow-x:auto}.bad{font-weight:700}.results td:nth-child(2){font-weight:700}\n"
    ".sheet{position:relative;border:1px solid #999}.sheet img{display:block;width:100%}\n"
    ".sheet svg{position:absolute;inset:0;width:100%;height:100%}.sheet a rect{fill:transparent;stroke:none}\n"
    ".sheet a:hover rect,.sheet a:focus rect{stroke:#0b4a8f;stroke-width:.6}\n"
    "#marks:not(:checked)~.sheet .marks{display:none}\n"
    ".marks{fill:none;stroke:#111;stroke-width:.3;font:2.4px sans-serif}.marks text{fill:#111;stroke:none}.marks .tag{fill:#fff}\n"
    "@media print{nav,#marks,label{display:none}body{max-width:none;padding:0}}\n";

/* Characters */

/* Controls, and characters that turn, join or hide the text around them. */
static bool is_hidden(uint32_t code)
{
    return (bool)(code < 0x20U || (code >= 0x7FU && code <= 0x9FU)
        || code == 0xADU || code == 0x61CU || code == 0x180EU
        || (code >= 0x200BU && code <= 0x200FU)
        || (code >= 0x2028U && code <= 0x202EU)
        || (code >= 0x2060U && code <= 0x206FU) || code == 0xFEFFU
        || (code >= 0xFFF9U && code <= 0xFFFBU)
        || (code >= 0xE0000U && code <= 0xE007FU));
}

static void write_code(CpSink *sink, uint32_t code)
{
    static const char digits[] = "0123456789ABCDEF";
    cp_sink_text(sink, "[U+");
    for (size_t i = code > 0xFFFFU ? 5U : 4U; i > 0U; --i) {
        cp_sink_char(sink, digits[(code >> (4U * (i - 1U))) & 0xFU]);
    }
    cp_sink_char(sink, ']');
}

static void write_plain(CpSink *sink, char value)
{
    switch (value) {
    case '&':
        cp_sink_text(sink, "&amp;");
        break;
    case '<':
        cp_sink_text(sink, "&lt;");
        break;
    case '>':
        cp_sink_text(sink, "&gt;");
        break;
    case '"':
        cp_sink_text(sink, "&quot;");
        break;
    case '\'':
        cp_sink_text(sink, "&#39;");
        break;
    default:
        cp_sink_char(sink, value);
        break;
    }
}

void cp_html_text(CpSink *sink, const char *text)
{
    size_t left = 0U;
    while (text[left] != '\0') {
        left++;
    }
    for (size_t at = 0U; left > 0U;) {
        uint32_t code = 0U;
        const size_t size = cp_utf8_next(&text[at], left, &code);
        if (size == 0U) {
            cp_sink_text(sink, "\xEF\xBF\xBD");
            at++;
            left--;
            continue;
        }
        if (code == (uint32_t)'\n' || code == (uint32_t)'\t'
            || code == (uint32_t)'\r') {
            cp_sink_char(sink, ' ');
        } else if (is_hidden(code)) {
            write_code(sink, code);
        } else if (size == 1U) {
            write_plain(sink, text[at]);
        } else {
            cp_sink_bytes(sink, &text[at], size);
        }
        at += size;
        left -= size;
    }
}

void cp_html_uint(CpSink *sink, unsigned long long value)
{
    char digits[24];
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    cp_sink_text(sink, digits);
}

void cp_html_length(CpSink *sink, int64_t length)
{
    const int64_t size = (length < 0 ? -length : length) + 5000;
    const int64_t part = size / 10000;
    cp_sink_text(sink, length < 0 && part > 0 ? "-" : "");
    cp_html_uint(sink, (unsigned long long)(part / 100));
    cp_sink_char(sink, '.');
    cp_html_uint(sink, (unsigned long long)(part / 10 % 10));
    cp_html_uint(sink, (unsigned long long)(part % 10));
}

/* Parts of a page */

void cp_html_start(const CpHtml *page, const char *title)
{
    CpSink *sink = page->sink;
    cp_sink_text(sink, "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n"
        "<meta charset=\"utf-8\">\n"
        "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; img-src 'self' file:; style-src 'unsafe-inline'\">\n"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
        "<title>");
    cp_html_text(sink, title);
    cp_sink_text(sink, "</title>\n<style>\n");
    cp_sink_text(sink, style);
    cp_sink_text(sink, "</style>\n</head>\n<body>\n"
        "<p class=\"draft\">DRAFT, NOT APPROVED</p>\n");
}

void cp_html_end(const CpHtml *page)
{
    cp_sink_text(page->sink, "<p>Made by Copperline from the inputs ");
    cp_html_text(page->sink, page->drawings->digest);
    cp_sink_text(page->sink, " with KiCad ");
    cp_html_text(page->sink, page->drawings->check.kicad.tool.version);
    cp_sink_text(page->sink, ".</p>\n</body>\n</html>\n");
}

void cp_html_cell(const CpHtml *page, const char *text)
{
    cp_sink_text(page->sink, "<td>");
    cp_html_text(page->sink, text);
    cp_sink_text(page->sink, "</td>");
}

void cp_html_fact(const CpHtml *page, const char *text)
{
    if (text[0] == '\0') {
        cp_sink_text(page->sink, "<td class=\"unknown\">UNKNOWN</td>");
    } else {
        cp_html_cell(page, text);
    }
}

void cp_html_sheet_name(size_t instance, char out[CP_HTML_NAME_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_HTML_NAME_CAP);
    cp_text_add(&text, instance < 9U ? "sheet-0" : "sheet-");
    cp_text_uint(&text, (unsigned long long)instance + 1ULL);
}

void cp_html_sheet_link(const CpHtml *page, size_t instance)
{
    const CpDrawings *r = page->drawings;
    char name[CP_HTML_NAME_CAP];
    cp_html_sheet_name(instance, name);
    cp_sink_text(page->sink, "<a href=\"");
    cp_sink_text(page->sink, page->up);
    cp_sink_text(page->sink, "sheets/");
    cp_sink_text(page->sink, name);
    cp_sink_text(page->sink, ".html\">page ");
    cp_html_text(page->sink, cp_drawings_page(r, instance));
    cp_sink_text(page->sink, ": ");
    cp_html_text(page->sink, cp_drawings_word(r, r->instances[instance].name));
    cp_sink_text(page->sink, "</a>");
}

/* Index page */

static void write_problem(const CpHtml *page, const CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        return;
    }
    cp_sink_text(page->sink, " <span class=\"bad\">");
    cp_html_text(page->sink, error->message);
    cp_sink_text(page->sink, "</span>");
}

static void write_count(const CpHtml *page, size_t count, const char *text)
{
    cp_html_uint(page->sink, (unsigned long long)count);
    cp_sink_text(page->sink, text);
}

static const char *result_words(const char *result)
{
    static const char *const words[][2] = {{"errors", "ERRORS"},
        {"incomplete", "INCOMPLETE"}, {"warnings", "Warnings"},
        {"no_findings", "No findings"}, {"no_errors", "No errors"}};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_text_is(words[i][0], result)) {
            return words[i][1];
        }
    }
    return result;
}

/* Three lines, and no sum of them. The first line is the worst result. */
static void write_results(const CpHtml *page)
{
    const CpDrawings *r = page->drawings;
    CpSink *sink = page->sink;
    cp_sink_text(sink, "<h2 id=\"results\">Results</h2>\n"
        "<table class=\"results\">\n<tr><th>Part</th><th>Result</th><th>Details</th></tr>\n<tr><td>Overall</td>");
    cp_html_cell(page, result_words(cp_drawings_result(r)));
    cp_sink_text(sink, "<td>The worse result of the two parts below. A clear drawing never hides an electrical error.</td></tr>\n"
        "<tr><td>Electrical, from KiCad</td>");
    cp_html_cell(page, result_words(cp_drawings_electrical_result(r)));
    cp_sink_text(sink, "<td>");
    if (r->has_rules) {
        cp_sink_text(sink, "Rules check: errors ");
        write_count(page, r->rule_errors, ", warnings ");
        write_count(page, r->rule_warnings, ", excluded in KiCad ");
        write_count(page, r->rule_excluded, ".");
    } else {
        cp_sink_text(sink, "The rules check was not possible.");
    }
    if (r->has_netlist) {
        cp_sink_text(sink, " Open pins: ");
        write_count(page, r->open_pins, ". Unfitted parts: ");
        write_count(page, r->unfitted, ".");
    } else {
        cp_sink_text(sink, " There is no netlist, so there is no pin index and no list of open pins.");
    }
    write_problem(page, &r->electrical);
    write_problem(page, &r->units);
    cp_sink_text(sink, "</td></tr>\n<tr><td>Drawing</td>");
    cp_html_cell(page, result_words(cp_drawings_drawing_result(r)));
    cp_sink_text(sink, "<td>");
    cp_sink_text(sink, "Errors, which can make a person read another circuit: ");
    write_count(page, r->error_total, ". Warnings: ");
    write_count(page, r->warning_total, ".");
    cp_sink_text(sink, r->drawn_monochrome && r->drawn == r->instance_count
        ? " All drawings are black on white." : "");
    cp_sink_text(sink, r->drawn_monochrome ? ""
        : " NOT ALL DRAWINGS ARE BLACK ON WHITE.");
    write_problem(page, &r->drawing);
    cp_sink_text(sink, "</td></tr>\n<tr><td>Connector facts</td><td>");
    if (r->has_netlist) {
        write_count(page, r->unknown_facts, " unknown");
    } else {
        cp_sink_text(sink, "NOT CHECKED: without a netlist, Copperline cannot count the unknown facts.");
    }
    cp_sink_text(sink, "</td><td>");
    write_count(page, r->disputed_facts, " disputed. See the connector table.</td></tr>\n</table>\n");
}

static void write_sheets(const CpHtml *page)
{
    const CpDrawings *r = page->drawings;
    CpSink *sink = page->sink;
    cp_sink_text(sink, "<h2 id=\"sheets\">Sheets</h2>\n<div class=\"wide\"><table>\n<tr><th>Sheet</th><th>Title</th><th>Revision</th><th>Path</th><th>File</th><th>Paper</th><th>Drawing</th></tr>\n");
    for (size_t i = 0U; i < r->instance_count; ++i) {
        const CpRvInstance *at = &r->instances[i];
        const CpRvFile *file = &r->files[at->file];
        cp_sink_text(sink, "<tr><td>");
        cp_html_sheet_link(page, i);
        cp_sink_text(sink, "</td>");
        cp_html_fact(page, cp_drawings_word(r, file->title));
        cp_html_fact(page, cp_drawings_word(r, file->revision));
        cp_html_cell(page, cp_drawings_word(r, at->place));
        cp_html_cell(page, file->name);
        cp_html_cell(page, cp_drawings_word(r, file->paper));
        cp_html_cell(page, file->missing ? "FILE MISSING"
            : (at->drawn ? "complete" : "NO DRAWING"));
        cp_sink_text(sink, "</tr>\n");
    }
    cp_sink_text(sink, "</table></div>\n");
}

static void write_limits(const CpHtml *page)
{
    cp_sink_text(page->sink,
                 "<h2 id=\"limits\">Not checked</h2>\n<ul>\n");
    for (size_t i = 0U; i < cp_drawings_limit_count(); ++i) {
        cp_sink_text(page->sink, "<li>");
        cp_html_text(page->sink, cp_drawings_limit_message(i));
        cp_sink_text(page->sink, "</li>\n");
    }
    cp_sink_text(page->sink, "</ul>\n");
}

void cp_drawings_index_page(const CpDrawings *drawings, CpSink *sink)
{
    const CpHtml page = {drawings, sink, ""};
    cp_html_start(&page, drawings->project);
    cp_sink_text(sink, "<h1>Review of ");
    cp_html_text(sink, drawings->project);
    cp_sink_text(sink, "</h1>\n<nav><a href=\"#results\">Results</a><a href=\"#sheets\">Sheets</a><a href=\"#electrical\">KiCad findings</a><a href=\"#open\">Open pins</a><a href=\"#unfitted\">Unfitted parts</a><a href=\"#drawing\">Drawing findings</a><a href=\"#connectors\">Connectors</a><a href=\"#pins\">Pin index</a><a href=\"#nets\">Nets</a><a href=\"#limits\">Not checked</a></nav>\n");
    write_results(&page);
    write_sheets(&page);
    cp_html_rules(&page, CP_RV_NONE);
    cp_html_open_pins(&page, CP_RV_NONE);
    cp_html_unfitted(&page);
    cp_html_findings(&page, CP_RV_NONE);
    cp_html_service(&page);
    cp_html_components(&page);
    cp_html_nets(&page);
    write_limits(&page);
    cp_html_end(&page);
}
