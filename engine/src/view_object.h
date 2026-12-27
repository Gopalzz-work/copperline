#ifndef COPPERLINE_VIEW_OBJECT_H
#define COPPERLINE_VIEW_OBJECT_H

#include <stdint.h>
#include "board_index.h"
#include "view_say.h"

/* Describe one object of the board in one or more lines. at is its record. */

/* The number of pins of a part. A pad without copper, such as an opening for
 * solder paste, is not a pin. shown counts only the pins on the picture. */
uint32_t cp_view_count_pins(const CpViewWriter *w, uint32_t part, bool shown);
/* A part with its pins on the picture. pads also gives the form of each pad. */
void cp_view_say_part(CpViewWriter *w, uint32_t at, bool pads);
void cp_view_say_track(CpViewWriter *w, uint32_t at);
void cp_view_say_via(CpViewWriter *w, uint32_t at);
/* A zone or rule area with the corners of its outline. */
void cp_view_say_zone(CpViewWriter *w, uint32_t at);
/* For an area that the user selected: how much of it the filled copper of a zone
 * covers and where, with one line for each layer. A teardrop has no such line,
 * because its copper has the form of its outline. */
void cp_view_say_cover(CpViewWriter *w, uint32_t at);
void cp_view_say_shape(CpViewWriter *w, uint32_t at);
void cp_view_say_label(CpViewWriter *w, uint32_t at);
/* An object that the user selected. The line says if the picture shows it. */
void cp_view_say_object(CpViewWriter *w, CpBoardRef ref);

/* Add the form and the position of a shape to the line, without its layer. */
void cp_view_say_form(CpViewWriter *w, const CpBoardShape *shape);

#endif
