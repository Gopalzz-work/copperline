#ifndef COPPERLINE_BOARD_PROOF_COPY_H
#define COPPERLINE_BOARD_PROOF_COPY_H

#include <stdbool.h>
#include <stddef.h>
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
} CpProofCopyFacts;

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
