#ifndef COPPERLINE_VIEW_TEXT_H
#define COPPERLINE_VIEW_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "view_canvas.h"

/* Letters for board pictures. The letters are made of lines and were drawn for
 * Copperline, so no font file or font licence is necessary. The zero has a
 * slash, and 1, I and l have different forms.
 *
 * Text is UTF-8. A letter without a drawing, or a byte that is not UTF-8, gives
 * an empty box. A name between "~{" and "}" gets a line above it, as in KiCad. */

/* A line of text. x and y are the top left corner of its capital letters. */
typedef struct {
    const char *text;
    size_t len;
    CpCanvasPoint at;
    /* The height of a capital letter in units. */
    int32_t height;
} CpCanvasText;

/* The width of the text in units, without space around it. at is not used. Text that is too
 * long gives CP_CANVAS_MAX_COORD. */
int32_t cp_canvas_text_width(const CpCanvasText *text);

/* True when each letter of the text has a drawing. */
bool cp_canvas_text_known(const char *text, size_t len);

/* Remove the bytes of an incomplete letter at the end of a text that was cut.
 * Return the new length and end the text there. text needs len + 1 bytes. */
size_t cp_canvas_text_trim(char *text, size_t len);

/* Add the text to the mask. bold makes each line wider by extra units on both
 * sides, for an outline behind the letters. Return false when the text is
 * outside the coordinate limit. */
bool cp_canvas_text(CpCanvas *canvas, const CpCanvasText *text, int32_t extra);

#endif
