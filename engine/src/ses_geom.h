#ifndef COPPERLINE_SES_GEOM_H
#define COPPERLINE_SES_GEOM_H

#include <stdbool.h>
#include <stdint.h>
#include "board_types.h"
#include "dsn_job.h"

/* Distances between copper shapes for the check of a router session. All
 * coordinates must be within CP_DSN_MAX_NM of the origin. With other coordinates, the
 * result can be wrong, but the functions stay safe. */

/* A disc (one point), a line with round ends (more points) or a polygon
 * (closed). radius is half of the width of the line. solid is false for a
 * closed line without an inside, such as the edge of the board. */
typedef struct {
    const CpBoardPoint *points;
    uint32_t count;
    double radius;
    bool closed;
    bool solid;
} CpSesShape;

/* Return true when the space between the two shapes is less than gap. gap can
 * be negative: then the shapes must overlap by more than its size. If gap is 0,
 * shapes that touch give true. */
bool cp_ses_closer(const CpSesShape *left, const CpSesShape *right, double gap);

/* Return true when the boxes around the two shapes are so far apart that cp_ses_closer gives
 * false. The work grows with the sum of the points, and not with the product. */
bool cp_ses_apart(const CpSesShape *left, const CpSesShape *right, double gap);

/* Return true when the point is in the polygon or on its line. */
bool cp_ses_inside(const CpBoardPoint *points, uint32_t count, CpBoardPoint point);

typedef enum {
    CP_SES_FOR_TRACKS = 0,
    CP_SES_FOR_VIAS = 1,
    /* Only the areas without tracks that have no clearance of their own. */
    CP_SES_FOR_RULES = 2
} CpSesAreaUse;

/* Does the shape overlap an area without tracks, or without vias, on one of these
 * layers? */
bool cp_ses_in_area(const CpDsnJob *job, const CpSesShape *shape,
                    const CpBoardLayerSet *layers, CpSesAreaUse use);

/* Is the complete shape in the other one? The other one is a disc, one straight line
 * or a polygon. */
bool cp_ses_contains(const CpSesShape *other, const CpSesShape *shape);

/* Is the shape on the board, and not in a hole of the board? */
bool cp_ses_on_board(const CpDsnJob *job, const CpSesShape *shape);

#endif
