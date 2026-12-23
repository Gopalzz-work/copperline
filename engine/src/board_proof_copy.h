#ifndef COPPERLINE_BOARD_PROOF_COPY_H
#define COPPERLINE_BOARD_PROOF_COPY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sink.h"
#include "status.h"

/* The board copies of the checks. These functions read the board text and
 * write a new text. They never write to the board file. */

typedef struct {
    /* Pads and footprints with their own clearance. KiCad uses such a value in
     * place of all other limits. */
    size_t overrides;
    /* Filled areas on copper of the zones of the board. */
    size_t fills;
    /* Filled areas that Copperline cannot copy, because they are in a
     * footprint. */
    size_t other_fills;
    /* Pads with a hole: without copper (np_thru_hole) and with it. */
    size_t plain_holes;
    size_t plated_holes;
    /* Pads with copper, also those without a hole. */
    size_t copper_pads;
    size_t microvias;
    /* Objects that KiCad does not examine in one check: plated pads with other
     * sizes on other layers, text boxes on copper, pads with an oval hole, and
     * footprints without a courtyard. */
    size_t pad_stacks;
    /* Plated pads and vias with a hole that is not in their copper. KiCad takes
     * the width of the ring without its sign. */
    size_t open_holes;
    /* Plated pads and vias that possibly have no ring on the front. KiCad then
     * measures the distance from the hole to the board edge. */
    size_t hidden_rings;
    /* Holes without copper that are on no copper layer. */
    size_t loose_holes;
    /* Blind, buried and microvias. */
    size_t partial_vias;
    /* Two vias have no common layer. */
    bool apart_vias;
    size_t text_boxes;
    size_t slots;
    size_t no_courtyard;
    /* Rule areas that forbid footprints, vias and pads. */
    size_t part_areas;
    size_t via_areas;
    size_t pad_areas;
    /* The smallest expansion of the solder mask above 0, and the minimum width of
     * its webs, in nanometres. They are 0 if the board has none. */
    int64_t mask_expansion;
    int64_t mask_web;
    /* Texts whose value KiCad takes from the place of the board file or from the
     * selected design variant, and the
     * dimensions with the decimal separator or the unit of the user. */
    size_t place_texts;
    /* Visible texts in a font of the computer, on a layer that KiCad checks. The
     * language and the fonts of the computer change the shape of such a text. */
    size_t font_texts;
    /* Footprints with a visible field that can have another value in a design
     * variant, and the texts with a variable that can show such a field. */
    size_t variant_texts;
} CpProofCopyFacts;

/* True if a text can use the git revision, the path of its board file, the name of
 * the design variant, a time or a random number, such as "${VCSHASH}" and
 * "@{vcsbranch()}". A name that is made of parts, such as "${VCS${X}}", counts
 * too, because its value is not known here. */
bool cp_proof_place_text(const char *text, size_t len);

/* False if a word before the quoted text says that KiCad does not draw it: the
 * path of a 3D model, the directory for plots and the name of a group. start is
 * the place after the first quote. */
bool cp_proof_is_text(const char *text, size_t start);

/* The board and its rules must not use a name of the canary. */
bool cp_proof_names_free(const char *text, size_t len, CpError *error);

/* Count the objects that the copies change. */
bool cp_proof_scan(const char *text, size_t len, CpProofCopyFacts *facts,
                   CpError *error);

/* Write the board with the canary footprint. */
bool cp_proof_copy_canary(const char *text, size_t len, CpSink *sink,
                          CpError *error);

/* Write the board of the second check. It has no local clearances, and each
 * filled area has a copper polygon with the same shape, net and UUID, because
 * KiCad compares the filled areas of two zones only if the rectangles around
 * them have a common part. text is the board that
 * KiCad saved after it filled the zones of the first copy. */
bool cp_proof_copy_limits(const char *text, size_t len, CpSink *sink,
                          CpError *error);

#endif
