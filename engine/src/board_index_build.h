#ifndef COPPERLINE_BOARD_INDEX_BUILD_H
#define COPPERLINE_BOARD_INDEX_BUILD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_index.h"
#include "board_lex.h"

/* The parts of the index that only its own files use. */

/* A reader for the lists of a board. A counting builder reads the same text and
 * only counts the records, so that the arrays get their exact sizes. */
typedef struct {
    CpBoardIndex *index;
    CpBoardLexer lexer;
    CpBoardToken token;
    /* The first byte of the last opened list. */
    uint32_t open;
    CpBoardCounts counts;
    CpBoardLayer last_layer;
    bool counting;
    /* An array is too small. */
    bool full;
    /* The text is not a board that cp_board_read accepts, or an object has a
     * form that the index cannot store. */
    bool broken;
    /* The reader found the layer table, a net list or a net without its name. An
     * update needs a new build then. */
    bool shared;
} CpBoardBuilder;

/* The number of points and arcs of one line. */
typedef struct {
    uint32_t points;
    uint32_t arcs;
} CpBoardRun;

typedef enum {
    CP_BOARD_FIELD_END = 0,
    CP_BOARD_FIELD_LIST = 1,
    CP_BOARD_FIELD_VALUE = 2
} CpBoardField;

/* Step through the content of the current list. LIST is the start of a child
 * list, and token is its name: read or skip the child to its end. VALUE is a
 * token between the lists. */
CpBoardField cp_board_field_next(CpBoardBuilder *builder);
/* Go to the end of the current list. */
void cp_board_field_skip(CpBoardBuilder *builder);

/* Move to the next child list, or to the next value, of the current list. Skip
 * the other fields. Return false at the end of the current list. */
bool cp_board_next_list(CpBoardBuilder *builder);

bool cp_board_next_value(CpBoardBuilder *builder);
/* The position of the token in names, or count. */
size_t cp_board_field_pick(const CpBoardBuilder *builder, const char *const *names,
                           size_t count);
bool cp_board_token_is(const CpBoardBuilder *builder, const char *name);
CpBoardText cp_board_token_text(const CpBoardBuilder *builder);
/* Read the token as a length. */
void cp_board_token_length(CpBoardBuilder *builder, int32_t *length);
/* Read the token as a layer name. */
CpBoardLayer cp_board_layer_row(CpBoardBuilder *builder);

/* Read the values of the current list to its end. A missing value keeps the
 * content of the output. */
void cp_board_field_point(CpBoardBuilder *builder, CpBoardPoint *point);
void cp_board_field_length(CpBoardBuilder *builder, int32_t *length);
void cp_board_field_position(CpBoardBuilder *builder, CpBoardPoint *point,
                             double *angle);
void cp_board_field_number(CpBoardBuilder *builder, double *number);
void cp_board_field_count(CpBoardBuilder *builder, uint32_t *number);
/* (zone_connect 2) of a pad or a footprint. */
void cp_board_field_connect(CpBoardBuilder *builder, CpBoardConnect *connect);
void cp_board_field_text(CpBoardBuilder *builder, CpBoardText *text);
/* A list without a value, such as "(locked)", is true. */
void cp_board_field_flag(CpBoardBuilder *builder, bool *flag);
void cp_board_field_layer(CpBoardBuilder *builder, CpBoardLayer *layer);
void cp_board_field_layers(CpBoardBuilder *builder, CpBoardLayerSet *layers);
/* Read the layers of a shape or track on copper. It can name its solder mask
 * layer too: mask is then true. */
void cp_board_field_mask(CpBoardBuilder *builder, CpBoardLayer *layer, bool *mask);
/* Read a net. An old board can name it by its number. */
void cp_board_field_net(CpBoardBuilder *builder, CpBoardText *name);
/* Find the name of a net by its number. Without a declaration, name keeps its
 * content. */
void cp_board_declared_net(const CpBoardBuilder *builder, const CpBoardToken *number,
                           CpBoardText *name);
/* Add the last record, which is a net list, to the numbers. */
void cp_board_declare_net(CpBoardBuilder *builder);
void cp_board_clear_nets(CpBoardIndex *index);
void cp_board_read_layer_table(CpBoardBuilder *builder);

/* Read one list whose name is the current token, to its end. */
void cp_board_read_label(CpBoardBuilder *builder, const CpBoardFootprint *parent,
                         CpBoardLabel *label);
/* Return false and read nothing if the current token is not a shape.
 * parent.kind is NONE, FOOTPRINT or PAD. With a footprint, the points move to
 * the board. The points of a primitive stay as they are in the file. */
bool cp_board_read_shape(CpBoardBuilder *builder, CpBoardRef parent,
                         const CpBoardFootprint *footprint);
/* Find the box of a shape from its points and width. */
void cp_board_shape_box(const CpBoardIndex *index, CpBoardShape *shape);
void cp_board_read_track(CpBoardBuilder *builder, bool arc);
void cp_board_read_via(CpBoardBuilder *builder);
void cp_board_read_zone(CpBoardBuilder *builder, uint32_t footprint);
void cp_board_read_pad(CpBoardBuilder *builder, uint32_t footprint,
                       const CpBoardFootprint *parent);
/* Read the content of (pts ...) and add its points. */
void cp_board_read_points(CpBoardBuilder *builder, CpBoardRun *run);
/* Read the child lists of the board to the end of the board, or to the list
 * that starts at stop. */
void cp_board_read_items(CpBoardBuilder *builder, size_t stop);

/* Add one record. A counting builder only counts it. */
void cp_board_put_item(CpBoardBuilder *builder, const CpBoardItem *item);
void cp_board_put_footprint(CpBoardBuilder *builder, const CpBoardFootprint *footprint);
void cp_board_put_point(CpBoardBuilder *builder, CpBoardPoint point);
void cp_board_put_arc(CpBoardBuilder *builder, uint32_t start);
void cp_board_put_copper(CpBoardBuilder *builder, const CpBoardCopper *copper);
void cp_board_put_pad(CpBoardBuilder *builder, const CpBoardPad *pad);
void cp_board_put_track(CpBoardBuilder *builder, const CpBoardSegment *track);
void cp_board_put_via(CpBoardBuilder *builder, const CpBoardVia *via);
void cp_board_put_zone(CpBoardBuilder *builder, const CpBoardZone *zone);
void cp_board_put_polygon(CpBoardBuilder *builder, const CpBoardPolygon *polygon);
void cp_board_put_shape(CpBoardBuilder *builder, const CpBoardShape *shape);
void cp_board_put_label(CpBoardBuilder *builder, const CpBoardLabel *label);
void cp_board_put_other(CpBoardBuilder *builder, const CpBoardOther *other);
/* True when the records of this builder are in the arrays. */
bool cp_board_stored(const CpBoardBuilder *builder);

/* Boxes and layer sets. */
CpBoardBox cp_board_box_empty(void);
void cp_board_box_point(CpBoardBox *box, CpBoardPoint point);
void cp_board_box_merge(CpBoardBox *box, CpBoardBox other);
/* Move each edge out by a distance. */
void cp_board_box_grow(CpBoardBox *box, int64_t distance);
void cp_board_box_arc(CpBoardBox *box, const CpBoardPoint points[3]);
/* Add the points and arcs of one line. */
void cp_board_box_line(CpBoardBox *box, const CpBoardIndex *index,
                       uint32_t first_point, CpBoardRun run, uint32_t first_arc);
int64_t cp_board_distance(CpBoardPoint left, CpBoardPoint right);
CpBoardPoint cp_board_add(CpBoardPoint left, CpBoardPoint right);
void cp_board_layer_add(CpBoardLayerSet *set, CpBoardLayer layer);
CpBoardLayerSet cp_board_layer_range(uint32_t first, uint32_t last);

/* A position in a text. KiCad reads escapes only in a string with quotes. */
typedef struct {
    const char *text;
    uint32_t pos;
    uint32_t end;
    bool escapes;
} CpBoardCursor;

CpBoardCursor cp_board_text_open(const CpBoardIndex *index, CpBoardText text);
/* Read one byte of a text, or return -1 at its end. */
int cp_board_text_next(CpBoardCursor *cursor);

/* The number of records of a kind. */
uint32_t cp_board_kind_count(const CpBoardIndex *index, CpBoardKind kind);

/* Make the nets from the records. Return false if there is not enough space. */
bool cp_board_index_link(CpBoardIndex *index);

/* The numbers in CpBoardCounts, in the same order. The last two have no array
 * with records of their own. */
typedef enum {
    CP_BOARD_TABLE_ITEMS = 0,
    CP_BOARD_TABLE_FOOTPRINTS = 1,
    CP_BOARD_TABLE_PADS = 2,
    CP_BOARD_TABLE_COPPER = 3,
    CP_BOARD_TABLE_TRACKS = 4,
    CP_BOARD_TABLE_VIAS = 5,
    CP_BOARD_TABLE_ZONES = 6,
    CP_BOARD_TABLE_POLYGONS = 7,
    CP_BOARD_TABLE_SHAPES = 8,
    CP_BOARD_TABLE_LABELS = 9,
    CP_BOARD_TABLE_OTHERS = 10,
    CP_BOARD_TABLE_POINTS = 11,
    CP_BOARD_TABLE_ARCS = 12,
    CP_BOARD_TABLE_CONNECTED = 13,
    CP_BOARD_TABLE_MISSING_LAYERS = 14,
    CP_BOARD_TABLE_COUNT = 15
} CpBoardTable;

/* The number of the first record of a kind that comes after these counts. */
uint32_t cp_board_first_record(const CpBoardCounts *before, CpBoardKind kind);
uint32_t *cp_board_table_count(CpBoardCounts *counts, CpBoardTable table);

#endif
