#ifndef COPPERLINE_REVIEW_HTML_H
#define COPPERLINE_REVIEW_HTML_H

#include "review.h"

/* The pages of the review package. They are static: no script, no font and no
 * address outside the package. Each text of the project goes through
 * cp_html_text, so it cannot become a tag. */
enum { CP_HTML_NAME_CAP = 32 };

/* Where a page is: the index, or a sheet page one directory below it. */
typedef struct {
    const CpReview *review;
    CpSink *sink;
    /* The path from the page to the index: "" or "../". */
    const char *up;
} CpHtml;

/* Write a text. A control character and a character that can turn or hide other
 * text become visible as [U+202E]. A line feed becomes a space. */
void cp_html_text(CpSink *sink, const char *text);
void cp_html_uint(CpSink *sink, unsigned long long value);
/* Millimetres with two digits. */
void cp_html_length(CpSink *sink, int64_t length);
/* The start of a page: the head, the style and the draft statement. */
void cp_html_start(const CpHtml *page, const char *title);
void cp_html_end(const CpHtml *page);
/* A cell of a table. */
void cp_html_cell(const CpHtml *page, const char *text);
/* A cell for a stated fact, or the word UNKNOWN. */
void cp_html_fact(const CpHtml *page, const char *text);
/* The name of the page of an instance, without the directory: sheet-03. */
void cp_html_sheet_name(size_t instance, char out[CP_HTML_NAME_CAP]);
/* A link to the page of an instance. The text is the page and the name. */
void cp_html_sheet_link(const CpHtml *page, size_t instance);

/* The tables, in review_tables.c. */
void cp_html_components(const CpHtml *page);
void cp_html_nets(const CpHtml *page);
void cp_html_service(const CpHtml *page);
/* The lists of one sheet, or of all sheets for NONE. */
void cp_html_findings(const CpHtml *page, int instance);
void cp_html_rules(const CpHtml *page, int instance);
void cp_html_open_pins(const CpHtml *page, int instance);
void cp_html_unfitted(const CpHtml *page);
/* True when the finding of KiCad is on this sheet. */
bool cp_html_rule_here(const CpReview *review, size_t finding,
                       size_t instance);

#endif
