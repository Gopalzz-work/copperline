#ifndef COPPERLINE_BOARD_OBJECT_H
#define COPPERLINE_BOARD_OBJECT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_lex.h"
#include "board_types.h"
#include "board.h"
#include "status.h"

/* Edits of the text of one board object. Each function reads one complete list
 * and writes its new text. All bytes that the edit does not name stay the same.
 * The input must come from a board that cp_board_read accepted. */

/* The list names that an edit knows. Keep the order of the table in
 * board_object_walk.c. */
typedef enum {
    CP_NAME_OTHER = 0,
    CP_NAME_ANGLE,
    CP_NAME_ARC,
    CP_NAME_ARROW_DIRECTION,
    CP_NAME_AT,
    CP_NAME_ATTR,
    CP_NAME_BACK,
    CP_NAME_BACK_POST_MACHINING,
    CP_NAME_BACKDRILL,
    CP_NAME_BARCODE,
    CP_NAME_BORDER,
    CP_NAME_CELLS,
    CP_NAME_CENTER,
    CP_NAME_CHAMFER,
    CP_NAME_CHAMFER_RATIO,
    CP_NAME_CLEARANCE,
    CP_NAME_COLUMN_COUNT,
    CP_NAME_COLUMN_WIDTHS,
    CP_NAME_COMPONENT_CLASSES,
    CP_NAME_COVERING,
    CP_NAME_DATA,
    CP_NAME_DESCR,
    CP_NAME_DIMENSION,
    CP_NAME_DRILL,
    CP_NAME_EFFECTS,
    CP_NAME_EMBEDDED_FILES,
    CP_NAME_EMBEDDED_FONTS,
    CP_NAME_END,
    CP_NAME_EXTENSION_HEIGHT,
    CP_NAME_FILL,
    CP_NAME_FILLED_AREAS_THICKNESS,
    CP_NAME_FILLED_POLYGON,
    CP_NAME_FONT,
    CP_NAME_FOOTPRINT,
    CP_NAME_FORMAT,
    CP_NAME_FP_ARC,
    CP_NAME_FP_CIRCLE,
    CP_NAME_FP_CURVE,
    CP_NAME_FP_LINE,
    CP_NAME_FP_POLY,
    CP_NAME_FP_RECT,
    CP_NAME_FP_TEXT,
    CP_NAME_FP_TEXT_BOX,
    CP_NAME_FRONT,
    CP_NAME_FRONT_POST_MACHINING,
    CP_NAME_GENERAL,
    CP_NAME_GENERATED,
    CP_NAME_GENERATOR,
    CP_NAME_GENERATOR_VERSION,
    CP_NAME_GR_ARC,
    CP_NAME_GR_BBOX,
    CP_NAME_GR_CIRCLE,
    CP_NAME_GR_CURVE,
    CP_NAME_GR_LINE,
    CP_NAME_GR_POLY,
    CP_NAME_GR_RECT,
    CP_NAME_GR_TEXT,
    CP_NAME_GR_TEXT_BOX,
    CP_NAME_GROUP,
    CP_NAME_HATCH,
    CP_NAME_HEIGHT,
    CP_NAME_HIDE,
    CP_NAME_IMAGE,
    CP_NAME_ISLAND_AREA_MIN,
    CP_NAME_ISLAND_REMOVAL_MODE,
    CP_NAME_JUSTIFY,
    CP_NAME_KEEP_END_LAYERS,
    CP_NAME_KEEPOUT,
    CP_NAME_LAYER,
    CP_NAME_LAYERS,
    CP_NAME_LEADER_LENGTH,
    CP_NAME_LOCKED,
    CP_NAME_MEMBERS,
    CP_NAME_MID,
    CP_NAME_MODE,
    CP_NAME_MODEL,
    CP_NAME_MODULE,
    CP_NAME_NAME,
    CP_NAME_NET,
    CP_NAME_NET_NAME,
    CP_NAME_OFFSET,
    CP_NAME_ORIENTATION,
    CP_NAME_PAD,
    CP_NAME_PAD_TO_MASK_CLEARANCE,
    CP_NAME_PAD_TO_PASTE_CLEARANCE,
    CP_NAME_PADSTACK,
    CP_NAME_PAPER,
    CP_NAME_PATH,
    CP_NAME_PINFUNCTION,
    CP_NAME_PINTYPE,
    CP_NAME_PLACED,
    CP_NAME_PLACEMENT,
    CP_NAME_PLUGGING,
    CP_NAME_POINT,
    CP_NAME_POLYGON,
    CP_NAME_PRIMITIVES,
    CP_NAME_PROPERTY,
    CP_NAME_PTS,
    CP_NAME_RADIUS,
    CP_NAME_RECT_DELTA,
    CP_NAME_REMOVE_UNUSED_LAYERS,
    CP_NAME_RENDER_CACHE,
    CP_NAME_ROUNDRECT_RRATIO,
    CP_NAME_ROW_HEIGHTS,
    CP_NAME_SEGMENT,
    CP_NAME_SETUP,
    CP_NAME_SHEETFILE,
    CP_NAME_SHEETNAME,
    CP_NAME_SIZE,
    CP_NAME_SOLDER_MASK_MARGIN,
    CP_NAME_SOLDER_MASK_MIN_WIDTH,
    CP_NAME_SOLDER_PASTE_MARGIN,
    CP_NAME_SOLDER_PASTE_MARGIN_RATIO,
    CP_NAME_SOLDER_PASTE_RATIO,
    CP_NAME_STACKUP,
    CP_NAME_START,
    CP_NAME_STROKE,
    CP_NAME_STYLE,
    CP_NAME_TABLE,
    CP_NAME_TABLE_CELL,
    CP_NAME_TAGS,
    CP_NAME_TARGET,
    CP_NAME_TENTING,
    CP_NAME_TERTIARY_DRILL,
    CP_NAME_TEXT_FRAME,
    CP_NAME_TITLE_BLOCK,
    CP_NAME_TSTAMP,
    CP_NAME_TYPE,
    CP_NAME_UNITS,
    CP_NAME_UNLOCKED,
    CP_NAME_UUID,
    CP_NAME_VARIANT,
    CP_NAME_VARIANTS,
    CP_NAME_VERSION,
    CP_NAME_VIA,
    CP_NAME_WIDTH,
    CP_NAME_XY,
    CP_NAME_ZONE,
    CP_NAME_ZONE_CONNECT,
    CP_NAME_ZONE_LAYER_CONNECTIONS,
    CP_NAME_COUNT
} CpObjectName;

/* A part of a board text. The bytes are not terminated by a null byte. */
typedef struct {
    const char *data;
    size_t len;
} CpObjectText;

/* A range in an object text: from start to end - 1. */
typedef struct {
    size_t start;
    size_t end;
} CpObjectSpan;

typedef enum {
    CP_WALK_END = 0,
    CP_WALK_BAD = 1,
    CP_WALK_OPEN = 2,
    CP_WALK_CLOSE = 3,
    CP_WALK_VALUE = 4
} CpWalkEvent;

/* A step through the lists of a text. depth counts the open lists, with the
 * list that opens or closes now. index is the number of the value in its list,
 * from 0. An opening list has its parenthesis in token and its name in name. */
typedef struct {
    CpBoardLexer lexer;
    CpBoardToken token;
    CpBoardToken name;
    size_t depth;
    size_t index;
    bool closing;
    CpObjectName names[CP_BOARD_MAX_DEPTH + 1];
    size_t values[CP_BOARD_MAX_DEPTH + 1];
} CpObjectWalk;

void cp_object_init(CpObjectWalk *walk, CpObjectText text);
CpWalkEvent cp_object_next(CpObjectWalk *walk);
/* After CP_WALK_OPEN: go to the end of this list. */
bool cp_object_skip(CpObjectWalk *walk);
CpObjectName cp_object_name(const char *text, size_t len);
/* The name of the list in a board file, or an empty text for CP_NAME_OTHER. */
const char *cp_object_name_text(CpObjectName name);

/* The type of the object: the name of its list. */
CpObjectName cp_object_type(CpObjectText object);
/* Find the first direct child list with this name, or its number after
 * another one with nth. */
bool cp_object_child(CpObjectText object, CpObjectName name, size_t nth,
                     CpObjectSpan *span);
/* Find a value of the object itself by its number, from 0. */
bool cp_object_value(CpObjectText object, size_t index, CpObjectSpan *span);
/* Find the direct value of the first child list with this name. */
bool cp_object_child_value(CpObjectText object, CpObjectName name, size_t index,
                           CpObjectSpan *span);
CpObjectText cp_object_part(CpObjectText object, CpObjectSpan span);
bool cp_object_is(CpObjectText object, CpObjectSpan span, const char *value);
bool cp_object_same(CpObjectText left, CpObjectText right);
/* Compare a UUID token with a UUID. Letter case has no meaning. */
bool cp_object_uuid_is(CpObjectText token, const char *uuid);

/* Write with the length, not with a null byte. */
void cp_object_add(CpText *out, const char *data, size_t start, size_t end);
/* Copy the object with the bytes of the span replaced. */
void cp_object_splice(CpObjectText object, CpObjectSpan span,
                      const char *replacement, CpText *out);
/* Move the text from start to the end of the output to the position target. */
void cp_object_move_down(CpText *out, size_t target, size_t start);
/* The span of a list together with the white space before it. */
CpObjectSpan cp_object_with_space(const char *data, CpObjectSpan span);

/* Angles are exact decimals: whole units of 1e-10 degrees. */
#define CP_OBJECT_DEGREE INT64_C(10000000000)
#define CP_OBJECT_TURN (INT64_C(360) * CP_OBJECT_DEGREE)

/* The largest angle of an edit is one turn in each direction. */
bool cp_object_angle_valid(int64_t angle);
bool cp_object_angle_parse(const char *text, size_t len, int64_t *angle);
/* Write an angle in the form that KiCad writes: at most 10 digits. */
void cp_object_angle_add(CpText *out, int64_t angle);
/* The same angle from 0 to less than 360 degrees. */
int64_t cp_object_angle_turn(int64_t angle);
/* Write a signed length in millimetres in the form that KiCad writes. */
void cp_object_length_add(CpText *out, int32_t nm);
/* Write a text in quotes with the escapes that KiCad writes. */
void cp_object_quoted_add(CpText *out, const char *value);
bool cp_object_length_valid(int32_t nm);
/* Read a length in millimetres. The text can be any value, for example from a
 * library footprint that no reader has checked. */
bool cp_object_length_parse(CpObjectText text, int32_t *nm);
bool cp_object_points_valid(const CpBoardPoint *points, size_t count);
/* No two neighbours are equal. With closed, the last and the first point are
 * neighbours too. KiCad removes such points. */
bool cp_object_outline_valid(const CpBoardPoint *points, size_t count, bool closed);
/* The side of b on the way from a to c: -1, 0 or 1. 0 means one line, or an arc
 * with a radius that KiCad cannot keep. KiCad writes a graphic arc in the
 * direction 1. */
int cp_object_direction(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c);
/* KiCad draws a graphic arc on the wrong side if its middle point is far from the
 * real middle. Get the given point if it is near the real middle of the arc, or
 * else the real middle. False for a flat arc, or outside the board. */
bool cp_object_arc_middle(const CpBoardPoint points[3], CpBoardPoint *middle);
/* Add with the limits of a board coordinate. False if the result is outside. */
bool cp_object_add_nm(int32_t left, int64_t right, int32_t *sum);

/* A movement of an object on the board. The order is: mirror from left to
 * right about the vertical line through center, rotate about center
 * counterclockwise, and move. A mirrored object goes to the other side of the
 * board. */
typedef struct {
    bool mirror;
    int64_t angle;
    CpBoardPoint center;
    int32_t dx;
    int32_t dy;
} CpObjectMotion;

/* Apply the movement to one point of the board. False outside the range of
 * KiCad coordinates. */
bool cp_object_motion_point(const CpObjectMotion *motion, CpBoardPoint point,
                            CpBoardPoint *out);

/* The layers of the board that an edit needs. row 0 to copper_count - 1 are the
 * copper layers from top to bottom. */
enum {
    CP_OBJECT_LAYER_CAP = 40,
    CP_OBJECT_MAX_COPPER = 32,
    /* The numbers of KiCad: F.Cu is 0, B.Cu 2, In1.Cu 4, In30.Cu 62 and User.45 127. */
    CP_OBJECT_LAST_INNER = 62,
    CP_OBJECT_LAYER_NUMBERS = 128
};

typedef struct {
    char copper[CP_OBJECT_MAX_COPPER][CP_OBJECT_LAYER_CAP];
    /* The numbers of the layers. KiCad sorts most layer lists by number. */
    size_t copper_number[CP_OBJECT_MAX_COPPER];
    size_t copper_count;
    char other[CP_BOARD_MAX_LAYERS][CP_OBJECT_LAYER_CAP];
    size_t other_number[CP_BOARD_MAX_LAYERS];
    /* A user layer that belongs to one side of the board. */
    bool sided[CP_BOARD_MAX_LAYERS];
    size_t other_count;
} CpObjectLayers;

/* Read the layer table: the complete "layers" list of the board. */
bool cp_object_layers_read(CpObjectText table, CpObjectLayers *layers);
/* The place of a copper layer from the top, or copper_count. */
size_t cp_object_layer_copper(const CpObjectLayers *layers, CpObjectText name);
bool cp_object_layer_known(const CpObjectLayers *layers, CpObjectText name);
/* The same for a name without quotes that an edit gives. */
bool cp_object_layer_named(const CpObjectLayers *layers, const char *name);
/* The name that KiCad gives to the layer with this number. */
bool cp_object_layer_standard(size_t number, char out[CP_OBJECT_LAYER_CAP]);
/* The number of a layer, also of one that the board does not have. False for a
 * name such as "*.Cu". */
bool cp_object_layer_number(const CpObjectLayers *layers, CpObjectText name,
                            size_t *number);
/* The layer on the other side. False when Copperline cannot know it. */
bool cp_object_layer_mirror(const CpObjectLayers *layers, CpObjectText name,
                            char out[CP_OBJECT_LAYER_CAP]);

/* A rectangle that is not parallel to the axes of the board is a polygon in
 * KiCad, and a text box then has corners. Copy the object, and write each
 * rectangle and text box in it with its corners. */
bool cp_object_add_corners(CpObjectText object, CpText *out);

/* KiCad writes the copper of a zone in the order of the layer numbers. Copy the
 * object, and sort these lists for the layers that they have after a flip. */
bool cp_object_sort_fills(CpObjectText object, const CpObjectLayers *layers, CpText *out);

/* Write each text box of a footprint with corners, or with a start and an end if
 * KiCad does. angle is the angle of the footprint. */
bool cp_object_split_boxes(CpObjectText object, int64_t angle, CpText *out);
bool cp_object_join_boxes(CpObjectText object, int64_t angle, CpText *out);

/* Move, rotate or mirror a complete object of the board. */
bool cp_object_move(CpObjectText object, const CpObjectMotion *motion,
                    const CpObjectLayers *layers, CpText *out, CpError *error);
/* The position that the object has in KiCad: its "at", or false. */
bool cp_object_anchor(CpObjectText object, CpBoardPoint *point);

/* The position and angle of a footprint on the board. */
typedef struct {
    CpBoardPoint origin;
    int64_t angle;
} CpObjectPlace;

bool cp_object_place(CpObjectText footprint, CpObjectPlace *place);
/* The coordinates in the footprint of a point of the board. */
bool cp_object_unplace(const CpObjectPlace *place, CpBoardPoint point,
                       CpBoardPoint *local);
/* The position of an object in a footprint on the board. */
bool cp_object_child_anchor(CpObjectText child, const CpObjectPlace *place,
                            CpBoardPoint *point);
/* Move or rotate one text or graphic of a footprint. The movement is in the
 * coordinates of the board. A pad cannot move, and only a complete footprint
 * can go to the other side. */
bool cp_object_move_child(CpObjectText child, const CpObjectPlace *place,
                          const CpObjectMotion *motion, const CpObjectLayers *layers,
                          CpText *out, CpError *error);

/* The changes of single properties. An object without a child list for the
 * property is refused, except for locked, hidden and net. */
bool cp_object_set_locked(CpObjectText object, bool locked, CpText *out,
                          CpError *error);
bool cp_object_is_locked(CpObjectText object);
bool cp_object_set_text(CpObjectText object, const char *value, CpText *out,
                        CpError *error);
bool cp_object_set_hidden(CpObjectText object, bool hidden, CpText *out,
                          CpError *error);
bool cp_object_set_layer(CpObjectText object, const char *layer, CpText *out,
                         CpError *error);
bool cp_object_set_net(CpObjectText object, const char *net, CpText *out,
                       CpError *error);
/* The width of a track or of the line of a graphic. */
bool cp_object_set_width(CpObjectText object, int32_t nm, CpText *out,
                         CpError *error);
bool cp_object_set_via(CpObjectText object, int32_t size, int32_t drill,
                       CpText *out, CpError *error);
/* Replace the points: start and end of a line, or the outline of a polygon. */
bool cp_object_set_points(CpObjectText object, const CpBoardPoint *points,
                          size_t count, CpText *out, CpError *error);
bool cp_object_has_member(CpObjectText group, const char *uuid);
/* Remove one UUID from the members of a group. *empty is true when no member
 * is left. */
bool cp_object_remove_member(CpObjectText object, const char *uuid, bool *empty,
                             CpText *out, CpError *error);

/* A new object. type selects a track (segment or arc), a via, a zone, a
 * graphic (gr_line, gr_rect, gr_circle, gr_arc, gr_poly) or a text (gr_text).
 * Each type uses only its own fields. The net can be empty for a rule area and
 * for copper without a net. */
enum {
    CP_OBJECT_MAX_OUTLINE = 1024
};

typedef struct {
    CpObjectName type;
    const char *uuid;
    /* line, rect: 2 corners. circle: center, point. arc: start, mid, end.
     * via, text: position. zone, poly: the outline. */
    const CpBoardPoint *points;
    size_t point_count;
    /* The first layer. last_layer is the other end of a via, or NULL for a via
     * through the board. The layer of such a via is NULL or an outer copper layer.
     * A zone has all copper layers from layer to last_layer. */
    const char *layer;
    const char *last_layer;
    const char *net;
    int32_t width;
    int32_t size;
    int32_t drill;
    bool micro;
    bool filled;
    const char *text;
    int64_t angle;
    /* Zone: name can be NULL. A rule area has keepout bits (CP_BOARD_KEEPOUT_*)
     * for the items that it does not allow. */
    const char *name;
    int32_t clearance;
    int32_t min_thickness;
    int32_t thermal_gap;
    int32_t thermal_bridge;
    uint32_t priority;
    uint32_t keepout;
} CpObjectSpec;

/* Write a new object in the form of KiCad, with line feeds and one tab before
 * each line after the first one. */
bool cp_object_create(const CpObjectSpec *spec, const CpObjectLayers *layers,
                      CpText *out, CpError *error);

/* Limits of the complete board. The first three are in the setup of the board
 * file. The others are rules in the project file, with the KiCad name. */
typedef enum {
    CP_LIMIT_MASK_CLEARANCE = 0,
    CP_LIMIT_MASK_MIN_WIDTH,
    CP_LIMIT_PASTE_CLEARANCE,
    CP_LIMIT_MIN_CLEARANCE,
    CP_LIMIT_MIN_CONNECTION,
    CP_LIMIT_MIN_COPPER_EDGE_CLEARANCE,
    CP_LIMIT_MIN_HOLE_CLEARANCE,
    CP_LIMIT_MIN_HOLE_TO_HOLE,
    CP_LIMIT_MIN_MICROVIA_DIAMETER,
    CP_LIMIT_MIN_MICROVIA_DRILL,
    CP_LIMIT_MIN_SILK_CLEARANCE,
    CP_LIMIT_MIN_TEXT_HEIGHT,
    CP_LIMIT_MIN_TEXT_THICKNESS,
    CP_LIMIT_MIN_THROUGH_HOLE_DIAMETER,
    CP_LIMIT_MIN_TRACK_WIDTH,
    CP_LIMIT_MIN_VIA_ANNULAR_WIDTH,
    CP_LIMIT_MIN_VIA_DIAMETER,
    CP_LIMIT_COUNT
} CpBoardLimit;

/* The name that KiCad writes for the limit. */
const char *cp_board_limit_name(CpBoardLimit limit);
bool cp_board_limit_in_project(CpBoardLimit limit);
/* Set a limit in the "setup" list of the board. */
bool cp_object_set_limit(CpObjectText setup, CpBoardLimit limit, int32_t nm,
                         CpText *out, CpError *error);
/* Set a limit in the complete text of a .kicad_pro file. All other bytes stay
 * the same. */
bool cp_project_set_limit(CpObjectText project, CpBoardLimit limit, int32_t nm,
                          CpText *out, CpError *error);

enum {
    CP_OBJECT_UUID_CAP = 37,
    /* A space and a UUID in quotes. */
    CP_OBJECT_UUID_RECORD = 39,
    CP_OBJECT_MAX_FIELDS = 512,
    CP_OBJECT_MAX_PADS = 8192
};

/* Make the UUID of a new object from the revision of the board, the number of
 * the edit and a label. The same edit of the same board gives the same UUID. */
void cp_object_uuid_make(char out[CP_OBJECT_UUID_CAP], uint64_t seed,
                         CpObjectText label, size_t number);

/* One pad of the old footprint: parts of its text. used is true when the new
 * footprint has a pad with the same number. */
typedef struct {
    CpObjectSpan number;
    CpObjectSpan net;
    CpObjectSpan function;
    CpObjectSpan type;
    bool used;
} CpObjectPad;

/* Work memory of one replacement. */
typedef struct {
    CpObjectPad items[CP_OBJECT_MAX_PADS];
    size_t count;
} CpObjectPads;

/* library is the complete text of a .kicad_mod file with the same format as the
 * board. name is the new library name, for example "Resistor_SMD:R_0603". */
typedef struct {
    CpObjectText library;
    const char *name;
    uint32_t format;
    uint64_t seed;
} CpObjectReplacement;

/* Check the text of a .kicad_mod file. True only for lists and values that KiCad
 * can open on a board. */
bool cp_object_library_check(CpObjectText library, const CpObjectLayers *layers, CpError *error);
/* A text in quotes with only the escapes that KiCad writes. Two such names are equal
 * if their bytes are equal. */
bool cp_object_is_quoted(CpObjectText token);
/* Write the checked text as KiCad saves it on a board with these layers. */
bool cp_object_library_read(CpObjectText library, const CpObjectLayers *layers, CpText *out,
                            CpError *error);
/* Sort records of CP_OBJECT_UUID_RECORD bytes, and count the records that are equal
 * to one record: 0, 1 or 2 for more than one. */
void cp_object_uuids_sort(char *records, size_t count);
size_t cp_object_uuids_count(const char *records, size_t count, const char *record);

/* Replace the pads, graphics and models of a footprint. The position, side,
 * UUID, fields, schematic links, own clearances and the nets of its pads stay.
 * out needs space for six times the size of the result. */
bool cp_object_replace_footprint(CpObjectText footprint,
                                 const CpObjectReplacement *replacement,
                                 const CpObjectLayers *layers, CpObjectPads *pads,
                                 CpText *out, CpError *error);

bool cp_object_refuse(CpError *error, const char *reason, const char *message,
                      const char *recovery);

#endif
