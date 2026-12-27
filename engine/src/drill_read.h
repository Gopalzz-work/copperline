#ifndef COPPERLINE_DRILL_READ_H
#define COPPERLINE_DRILL_READ_H

#include "gerber_read.h"

enum {
    CP_DRILL_MAX_HOLES = 65536,
    CP_DRILL_MAX_TOOLS = 512
};

/* One round hole, or one slot from a to b. */
typedef struct {
    CpGerberPoint a;
    CpGerberPoint b;
    int32_t diameter;
    uint32_t file;
    uint16_t from;
    uint16_t to;
    bool plated;
    bool via;
} CpDrillHole;

typedef struct {
    CpDrillHole holes[CP_DRILL_MAX_HOLES];
    size_t count;
} CpDrillList;

/* The layers and the plating of a drill file, from its .FileFunction. */
typedef struct {
    bool plated;
    uint16_t from;
    uint16_t to;
} CpDrillSpan;

/* Read a value such as "Plated,1,4,PTH". */
bool cp_drill_span(const char *function, CpDrillSpan *span);
/* Read one Excellon file with decimal coordinates and add its holes to the
 * list. tag is kept in each hole. */
bool cp_drill_read(const char *text, size_t len, uint32_t tag, CpDrillList *list,
                   CpGerberError *error);

#endif
