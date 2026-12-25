#ifndef COPPERLINE_SCHEM_OVERVIEW_DRAW_H
#define COPPERLINE_SCHEM_OVERVIEW_DRAW_H

#include "schem_layout_parts.h"
#include "schem_overview.h"

/* The parts of the overview layout share this state. Lengths are in
 * nanometres, and each contact is on the PITCH grid. The lengths are enum
 * constants, because a macro here gives the header an empty coverage region. */
enum {
    CP_DRAW_LINE = 2070000,      /* The step between two lines of one text. */
    CP_DRAW_CHARACTER = 1300000,
    CP_DRAW_RISE = 2100000       /* The upper edge of a text above a wire. */
};

/* The note at a jump with too many ends for the space there. */
extern const char cp_draw_more[];

enum {
    CP_DRAW_NOTE_CAP = CP_LAYOUT_TEXT_CAP,
    CP_DRAW_MAX_NOTES = CP_OVERVIEW_MAX_PINS,
    CP_DRAW_MAX_LANES = 64,
    CP_DRAW_NOTE_COLUMNS = 32
};

/* Where the wire of a pin goes: to a lane above, straight, or to a lane
 * below. */
typedef enum {
    CP_PLACE_UP = 0,
    CP_PLACE_MIDDLE = 1,
    CP_PLACE_LOW = 2
} CpWirePlace;

/* slot counts from the first pin of its section. bend is the place of the
 * vertical wire, and end is the height of the lane. */
typedef struct {
    CpWirePlace place;
    bool right;
    bool stub;
    size_t slot;
    int64_t x;
    int64_t y;
    int64_t bend;
    int64_t end;
} CpDrawPin;

typedef struct {
    int64_t x;
    int64_t y;
    int64_t width;
    int64_t height;
    size_t item;
} CpDrawBlock;

/* A text about the ends of a net, at the left or the right of a label. pin is
 * the pin with the label, or the first pin of the lane. room is the free width
 * at a lane. */
typedef struct {
    size_t net;
    int pin;
    bool lane;
    int64_t x;
    int64_t y;
    int64_t room;
    bool left;
} CpDrawNote;

/* A text with its top left corner at x and y. The role and the names identify
 * it on the sheet. */
typedef struct {
    CpLayoutTextRole role;
    const char *names[3];
    int64_t x;
    int64_t y;
    int64_t size;
    bool bold;
} CpDrawText;

typedef struct {
    CpOverview model;
    const CpSchematic *design;
    const CpSchemSheet *sheet;
    CpLayout *out;
    CpSchemError *error;
    CpDrawPin pins[CP_OVERVIEW_MAX_PINS];
    CpDrawBlock blocks[CP_OVERVIEW_MAX_BLOCKS];
    CpDrawNote notes[CP_DRAW_MAX_NOTES];
    size_t note_count;
    /* The local nets in the natural order of their names. */
    size_t by_name[CP_CIRCUIT_MAX_NETS];
    size_t net_count;
    CpOverviewRoute routes[CP_CIRCUIT_MAX_NETS];
    bool labels_only;
    /* A text does not fit in the width of the paper. */
    bool too_wide;
    int64_t left;
    int64_t right;
    int64_t bottom;
    int64_t cursor;
} CpDrawing;

/* The width that the drawing keeps for a text, or 0 for an empty one. */
int64_t cp_draw_text_width(const char *text);
/* Round up to the grid. */
int64_t cp_draw_on_grid(int64_t length);
bool cp_draw_text(CpDrawing *drawing, const CpDrawText *place,
                  const char *text);
const char *cp_draw_block_name(const CpDrawing *drawing, size_t block);
/* An end of a net is a block or a pin of a part, with its zone of the paper.
 * Describe all ends of a lane. */
void cp_draw_lane_ends(const CpDrawing *drawing, size_t net,
                       char out[CP_DRAW_NOTE_CAP]);
/* Describe the ends of the net without this pin of a block, or without the pins
 * of this part. pin can be NONE, and part can be NULL. The index of the paths
 * has the ends that are too long for a note. */
void cp_draw_other_ends(const CpDrawing *drawing, size_t net, int pin,
                        const CpLayoutItem *part, char out[CP_DRAW_NOTE_CAP]);
/* The parts and the power flags of the overview below the cursor. Each one has
 * the other ends of its nets below it. */
bool cp_draw_parts(CpDrawing *drawing, bool *fits);
/* The index of the paths and the pin index of the controller, below the
 * cursor. fits is false if the paper is too small. */
bool cp_draw_indexes(CpDrawing *drawing, bool *fits);

#endif
