#ifndef COPPERLINE_BOARD_INDEX_H
#define COPPERLINE_BOARD_INDEX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_copy.h"
#include "board_types.h"
#include "board_workspace.h"
#include "status.h"

/* The index of one open board: every object with its position, net and layers.
 *
 *     cp_board_workspace_open_indexed(&workspace, path, 0, &error)
 *     cp_board_read(workspace.data, workspace.len, ...)
 *     cp_board_index_build(&index, &workspace, &error)
 *
 * The records are arrays in file order. They are in the allocation of the
 * workspace, so they need no release. Read the arrays directly, but never
 * change them.
 *
 * A coordinate or box outside the range of int32_t stops at its limit.
 *
 * If the file has no width, size, drill, clearance or thickness, the record of a
 * track, via, pad, zone or shape has the value that KiCad uses then. For the drill
 * of a via, this is the value of a board without a project. KiCad always writes
 * the layer of copper. An object without a layer has no layer here. */

/* The type of a layer. The first four are copper layers. */
typedef enum {
    CP_BOARD_LAYER_SIGNAL = 0,
    CP_BOARD_LAYER_POWER = 1,
    CP_BOARD_LAYER_MIXED = 2,
    CP_BOARD_LAYER_JUMPER = 3,
    CP_BOARD_LAYER_OTHER = 4
} CpBoardLayerType;

/* One row of the layer table. name is the KiCad name, for example "F.Cu".
 * user_name is the name that the user gave, or empty. */
typedef struct {
    CpBoardText name;
    CpBoardText user_name;
    uint32_t number;
    CpBoardLayerType type;
} CpBoardLayerRow;

typedef enum {
    CP_BOARD_PAD_THRU_HOLE = 0,
    CP_BOARD_PAD_SMD = 1,
    CP_BOARD_PAD_CONNECT = 2,
    CP_BOARD_PAD_NP_THRU_HOLE = 3
} CpBoardPadType;

typedef enum {
    CP_BOARD_OUTLINE_CIRCLE = 0,
    CP_BOARD_OUTLINE_RECT = 1,
    CP_BOARD_OUTLINE_OVAL = 2,
    CP_BOARD_OUTLINE_TRAPEZOID = 3,
    CP_BOARD_OUTLINE_ROUNDRECT = 4,
    CP_BOARD_OUTLINE_CUSTOM = 5
} CpBoardOutline;

/* Corners with a chamfer, as bits, before the rotation of the pad. */
enum {
    CP_BOARD_CHAMFER_TOP_LEFT = 1,
    CP_BOARD_CHAMFER_TOP_RIGHT = 2,
    CP_BOARD_CHAMFER_BOTTOM_LEFT = 4,
    CP_BOARD_CHAMFER_BOTTOM_RIGHT = 8
};

/* The outline of one pad or via on the layers in the set. Most pads have one.
 * A pad with a pad stack has one for each different layer. The set also has the
 * mask and paste layers of the pad; their openings use this outline and a
 * margin. center is the middle of the copper on the board. It is not the position of
 * the hole when the pad has an offset. size is the size before the rotation
 * by the angle of the pad. A custom outline is the anchor (a circle or a
 * rectangle of this size) together with its primitives, which are records of
 * the shapes array. chamfer names the corners of a round rectangle that are
 * cut by chamfer_ratio. As in KiCad, a pad that has a cut corner or a
 * chamfer_ratio above 0 in the file is a round rectangle, for each form in the
 * file. delta is only for a trapezoid.
 * box contains the rotated outline. */
typedef struct {
    CpBoardLayerSet layers;
    CpBoardOutline outline;
    CpBoardOutline anchor;
    CpBoardPoint center;
    CpBoardPoint size;
    CpBoardPoint delta;
    double round_ratio;
    double chamfer_ratio;
    uint32_t chamfer;
    uint32_t first_primitive;
    uint32_t primitive_count;
    CpBoardBox box;
} CpBoardCopper;

/* Attributes of a footprint, as bits. */
enum {
    CP_BOARD_FOOTPRINT_SMD = 1,
    CP_BOARD_FOOTPRINT_THROUGH_HOLE = 2,
    CP_BOARD_FOOTPRINT_BOARD_ONLY = 4,
    CP_BOARD_FOOTPRINT_NOT_IN_POSITION_FILE = 8,
    CP_BOARD_FOOTPRINT_NOT_IN_BOM = 16,
    CP_BOARD_FOOTPRINT_DNP = 32
};

/* How a zone connects to a pad of its net. For a pad or a footprint, DEFAULT is what the next larger object says. A zone
 * always has another value. HOLES is a relief at a plated hole, and no relief at another pad. */
enum {
    CP_BOARD_CONNECT_DEFAULT = 0,
    CP_BOARD_CONNECT_NONE = 1,
    CP_BOARD_CONNECT_RELIEF = 2,
    CP_BOARD_CONNECT_SOLID = 3,
    CP_BOARD_CONNECT_HOLES = 4
};
typedef uint8_t CpBoardConnect; /* One byte, because a board can have many pads. */

/* The pads, shapes, labels and zones of a footprint are the records from
 * first_* in their arrays. shape_count includes the primitives of its custom
 * pads. bottom is true for a footprint on the bottom side. path is the path of
 * its schematic symbol. net_tie is true when the footprint connects the nets of
 * some of its pads. */
typedef struct {
    CpBoardSource source;
    CpBoardText library_id;
    CpBoardText reference;
    CpBoardText value;
    CpBoardText path;
    CpBoardPoint position;
    double angle;
    uint32_t first_pad;
    uint32_t pad_count;
    uint32_t first_shape;
    uint32_t shape_count;
    uint32_t first_label;
    uint32_t label_count;
    uint32_t first_zone;
    uint32_t zone_count;
    uint32_t attributes;
    bool bottom;
    bool locked;
    bool net_tie;
    CpBoardConnect connect;
} CpBoardFootprint;

/* How KiCad removes the copper of a pad or via from layers without a
 * connection. The copper records have the outline for every layer, as if no
 * copper was removed. Use cp_board_copper_state to find the copper that exists.
 *   ALWAYS: copper on every layer.
 *   REMOVE_ALL: remove it from each layer without a connection.
 *   KEEP_ENDS: the same, but keep the first and the last layer.
 *   ENDS_ONLY: copper only on the first and the last layer. */
typedef enum {
    CP_BOARD_UNUSED_ALWAYS = 0,
    CP_BOARD_UNUSED_REMOVE_ALL = 1,
    CP_BOARD_UNUSED_KEEP_ENDS = 2,
    CP_BOARD_UNUSED_ENDS_ONLY = 3
} CpBoardUnused;

/* The drills that remove copper from a pad or via after the board has its holes.
 * layers has the copper layers that a back drill goes through: they have no
 * copper, but a hole with the diameter size. If there are two back drills, size
 * is the larger one for all these layers. tertiary is true when that is the
 * tertiary_drill of the file: KiCad does not use its size to find the copper that
 * has a connection. machined is true for a counterbore or a countersink. Its
 * depth is not in the index, so its layers and its larger hole are not known, and
 * the object is in unmeasured_copper. */
typedef struct {
    CpBoardLayerSet layers;
    int32_t size;
    bool machined;
    bool tertiary;
} CpBoardDrills;

/* position is the position of the pad and its hole on the board. angle is the
 * angle of the pad on the board. A footprint can have more than one pad with
 * the same number, and a pad can have no number. layers contains all layers,
 * also mask and paste. A pad with a plated hole has all copper layers, as in
 * KiCad, also when the file has only some of them. Another pad can have no
 * copper layer, for example an opening for paste. drill is 0 for a pad without a
 * hole. zone_layers has the layers where a zone connects to the pad. */
typedef struct {
    CpBoardSource source;
    CpBoardText number;
    CpBoardText function;
    CpBoardText pin_type;
    CpBoardText net_name;
    uint32_t net;
    uint32_t footprint;
    CpBoardLayerSet layers;
    CpBoardPoint position;
    double angle;
    CpBoardPoint drill;
    uint32_t first_copper;
    uint32_t copper_count;
    CpBoardPadType type;
    CpBoardUnused unused;
    CpBoardLayerSet zone_layers;
    int32_t thermal_gap; /* 0 is the value of the zone. */
    CpBoardConnect connect;
    bool drill_oval;
    CpBoardDrills drills;
    CpBoardBox box;
} CpBoardPad;

/* A straight track or an arc. mid is a point on the arc, or equal to start for
 * a straight track. mask_open is true when the solder mask has an opening for
 * it on its side of the board. */
typedef struct {
    CpBoardSource source;
    CpBoardText net_name;
    uint32_t net;
    int32_t width;
    CpBoardPoint start;
    CpBoardPoint mid;
    CpBoardPoint end;
    CpBoardBox box;
    CpBoardLayer layer;
    bool arc;
    bool locked;
    bool mask_open;
} CpBoardSegment;

typedef enum {
    CP_BOARD_VIA_THROUGH = 0,
    CP_BOARD_VIA_BLIND = 1,
    CP_BOARD_VIA_BURIED = 2,
    CP_BOARD_VIA_MICRO = 3
} CpBoardViaType;

/* layers contains every copper layer from top to bottom. unused and zone_layers
 * have the same meaning as for a pad. */
typedef struct {
    CpBoardSource source;
    CpBoardText net_name;
    uint32_t net;
    int32_t size;
    int32_t drill;
    CpBoardPoint position;
    CpBoardLayerSet layers;
    uint32_t first_copper;
    uint32_t copper_count;
    CpBoardViaType type;
    CpBoardLayer top;
    CpBoardLayer bottom;
    bool locked;
    CpBoardUnused unused;
    CpBoardLayerSet zone_layers;
    CpBoardDrills drills;
    CpBoardBox box;
} CpBoardVia;

/* Items that a rule area does not allow, as bits. */
enum {
    CP_BOARD_KEEPOUT_TRACKS = 1,
    CP_BOARD_KEEPOUT_VIAS = 2,
    CP_BOARD_KEEPOUT_PADS = 4,
    CP_BOARD_KEEPOUT_COPPER = 8,
    CP_BOARD_KEEPOUT_FOOTPRINTS = 16
};

/* A copper zone, a rule area or a teardrop. A rule area and a zone
 * without a copper layer have no net. The first outlines records of its
 * polygons are the outline and then its holes. The other polygons are the
 * filled copper. A zone without filled polygons has no copper: fill the zones
 * in KiCad first. */
typedef struct {
    CpBoardSource source;
    CpBoardText name;
    CpBoardText net_name;
    uint32_t net;
    uint32_t footprint;
    CpBoardLayerSet layers;
    uint32_t priority;
    int32_t clearance;
    int32_t min_thickness;
    uint32_t first_polygon;
    uint32_t outline_count;
    uint32_t fill_count;
    uint16_t thermal_gap; /* In micrometres, rounded up. */
    uint8_t keepout;
    bool rule_area;
    bool teardrop;
    bool locked;
    CpBoardConnect connect;
    CpBoardBox box;
} CpBoardZone;

/* A closed line through its points. The last point is not equal to the first
 * by rule: connect them. An arc has three points: start, mid and end. arcs has
 * the start of each arc in rising order, counted from first_point. The filled copper of a zone
 * has no arcs, and its holes are connected to its edge by a line that occurs
 * two times. layer is CP_BOARD_NO_LAYER for the outline of a zone. */
typedef struct {
    uint32_t zone;
    uint32_t first_point;
    uint32_t point_count;
    uint32_t first_arc;
    uint32_t arc_count;
    CpBoardBox box;
    CpBoardLayer layer;
    bool island;
} CpBoardPolygon;

typedef enum {
    CP_BOARD_SHAPE_LINE = 0,
    CP_BOARD_SHAPE_ARC = 1,
    CP_BOARD_SHAPE_CIRCLE = 2,
    CP_BOARD_SHAPE_RECT = 3,
    CP_BOARD_SHAPE_CURVE = 4,
    CP_BOARD_SHAPE_POLYGON = 5
} CpBoardShapeKind;

/* The fill of a shape. A hatch is lines across the area. */
typedef enum {
    CP_BOARD_FILL_NONE = 0,
    CP_BOARD_FILL_SOLID = 1,
    CP_BOARD_FILL_HATCH = 2
} CpBoardFill;

/* A graphic line of the board or of a footprint, or a primitive of a custom
 * pad. Its points in the points array are:
 *   line: start, end            arc: start, mid, end
 *   circle: center, a point on the circle
 *   rect: 4 corners in order    curve: 4 control points
 *   polygon: its corners. arcs has the arcs, as for a zone.
 * width is the width of the line. A shape with a solid fill also has its area as
 * copper or ink. The parent is a footprint, a pad, or nothing for the board. A
 * primitive has no source and its layer is CP_BOARD_NO_LAYER: use the layers
 * of its copper record. The number box and the spoke template of a custom pad
 * are not copper and have no record. mask_open has the same meaning as for a track.
 * corner_radius is for a rectangle with round corners.
 * The board outline is the shapes on the layer "Edge.Cuts". */
typedef struct {
    CpBoardSource source;
    CpBoardRef parent;
    CpBoardText net_name;
    uint32_t net;
    int32_t width;
    int32_t corner_radius;
    uint32_t first_point;
    uint32_t point_count;
    uint32_t first_arc;
    uint32_t arc_count;
    CpBoardBox box;
    CpBoardShapeKind kind;
    CpBoardLayer layer;
    CpBoardFill fill;
    bool locked;
    bool mask_open;
} CpBoardShape;

/* Text on the board or in a footprint. name is the name of a footprint field,
 * for example "Reference", or empty. text can contain variables, such as
 * "${REFERENCE}". size is the width and height of one letter. The index has no
 * outline of the letters. A field without a position has no layer. */
typedef struct {
    CpBoardSource source;
    CpBoardText name;
    CpBoardText text;
    uint32_t footprint;
    CpBoardPoint position;
    double angle;
    CpBoardPoint size;
    int32_t thickness;
    CpBoardLayer layer;
    bool hidden;
    bool mirrored;
    bool left;
    bool right;
    bool top;
    bool bottom;
} CpBoardLabel;

/* An object of the board or of a footprint that has no other record: a text box,
 * a table, a dimension, a barcode, an image, a group, a setting. type is the
 * name of its list. The index has no geometry of these objects. */
typedef struct {
    CpBoardSource source;
    CpBoardText type;
    uint32_t footprint;
    CpBoardLayer layer;
} CpBoardOther;

/* Items of the net are the references from first_item in net_items: pads,
 * tracks, vias, zones and shapes, in this order. The primitives of a pad are
 * part of the pad and are not items. */
typedef struct {
    CpBoardText name;
    uint32_t first_item;
    uint32_t item_count;
    uint32_t pad_count;
    uint32_t track_count;
    uint32_t via_count;
    uint32_t zone_count;
    uint32_t shape_count;
} CpBoardNet;

/* The number of records in each array. */
typedef struct {
    uint32_t items;
    uint32_t footprints;
    uint32_t pads;
    uint32_t copper;
    uint32_t tracks;
    uint32_t vias;
    uint32_t zones;
    uint32_t polygons;
    uint32_t shapes;
    uint32_t labels;
    uint32_t others;
    uint32_t points;
    uint32_t arcs;
    /* Records with a net, without the primitives of pads. */
    uint32_t connected;
    /* References to a layer that the layer table does not have. */
    uint32_t missing_layers;
} CpBoardCounts;

/* One child list of the board, in file order. ref is its record. The kind is
 * NONE for the layer table. before has the number of records that come from
 * earlier lists. */
typedef struct {
    CpBoardRef ref;
    uint32_t start;
    uint32_t end;
    CpBoardCounts before;
} CpBoardItem;

typedef struct {
    const char *text;
    size_t len;
    CpBoardCounts counts;
    CpBoardCounts capacity;
    CpBoardItem *items;
    CpBoardFootprint *footprints;
    CpBoardPad *pads;
    CpBoardCopper *copper;
    CpBoardSegment *tracks;
    CpBoardVia *vias;
    CpBoardZone *zones;
    CpBoardPolygon *polygons;
    CpBoardShape *shapes;
    CpBoardLabel *labels;
    CpBoardOther *others;
    CpBoardPoint *points;
    uint32_t *arcs;
    CpBoardNet *nets;
    uint32_t net_count;
    uint32_t net_capacity;
    CpBoardRef *net_items;
    uint32_t net_item_count;
    uint32_t *net_table;
    uint32_t net_table_size;
    CpBoardLayerRow layers[CP_BOARD_MAX_LAYERS];
    uint32_t layer_count;
    uint32_t copper_count;
    /* References to a layer that the layer table does not have. */
    uint32_t missing_layers;
    /* Labels, other objects and hatched shapes on a copper layer, and pads and
     * vias with a counterbore or a countersink. The index does not have the
     * outline of their copper, so a measurement of the copper is not complete. */
    uint32_t unmeasured_copper;
    unsigned char *memory;
    size_t memory_size;
    size_t memory_used;
} CpBoardIndex;

/* Build the index of a board that cp_board_read accepted. The workspace must
 * be open with cp_board_workspace_open_indexed. Return false with the reason
 * limit_exceeded when the memory for the index is too small, or with
 * unsupported_object when an object has a form that KiCad does not write: more
 * than 128 layers, a curve without 4 points, more than 33 outlines in a pad, or
 * two lists of primitives with another list between them. A text that
 * cp_board_read refuses has no useful result, but it is safe. */
bool cp_board_index_build(CpBoardIndex *index, const CpBoardWorkspace *workspace,
                          CpError *error);

/* Follow one change of the bytes in the workspace. Call it after the change
 * and after cp_board_read accepted the result. The change is the difference
 * from the text of the last build or update, not from the source file. It
 * reads only the changed objects again. The result is equal to the result of a
 * build. After false, the index is not valid until the next build. */
bool cp_board_index_update(CpBoardIndex *index, const CpBoardWorkspace *workspace,
                           const CpBoardChange *change, CpError *error);

/* Compare a text of the board with a terminated text. Escapes are read. */
bool cp_board_text_is(const CpBoardIndex *index, CpBoardText text,
                      const char *value);
bool cp_board_text_equal(const CpBoardIndex *index, CpBoardText left,
                         CpBoardText right);
/* Copy a text and replace its escapes. Return false if out is too small: out
 * then has the first part of the text. */
bool cp_board_text_copy(const CpBoardIndex *index, CpBoardText text, char *out,
                        size_t cap);

/* Find a net by its complete name. Return CP_BOARD_NONE if there is none. */
uint32_t cp_board_net_find(const CpBoardIndex *index, const char *name);

/* Find the next footprint with a reference such as "U3", from the record
 * first. Return CP_BOARD_NONE if there is none. A board can use a reference
 * more than one time: search again from the result plus 1. */
uint32_t cp_board_footprint_find(const CpBoardIndex *index, const char *reference,
                                 uint32_t first);
/* Find the next pad of a footprint with this number, from the pad record
 * first. Start with first = 0. */
uint32_t cp_board_pad_find(const CpBoardIndex *index, uint32_t footprint,
                           const char *number, uint32_t first);
/* Find an object by its UUID. Letter case has no meaning. Return the number of
 * objects with this UUID, and the first one. */
size_t cp_board_uuid_find(const CpBoardIndex *index, const char *uuid,
                          CpBoardRef *ref);
/* Find a layer by its KiCad name, or else by its user name. */
CpBoardLayer cp_board_layer_find(const CpBoardIndex *index, const char *name);

bool cp_board_layer_has(CpBoardLayerSet set, CpBoardLayer layer);
bool cp_board_layer_overlap(CpBoardLayerSet left, CpBoardLayerSet right);

/* The common facts of an object. The net is CP_BOARD_NONE for an object without
 * a net. The box of a footprint contains its pads and shapes, and its layers
 * are the copper layer of its side. A primitive has the source, net and layers
 * of its pad. A label has a box at its position without a size. An object
 * without geometry has an empty box. */
typedef struct {
    const CpBoardSource *source;
    uint32_t net;
    uint32_t footprint;
    CpBoardLayerSet layers;
    CpBoardBox box;
} CpBoardFacts;

bool cp_board_facts(const CpBoardIndex *index, CpBoardRef ref, CpBoardFacts *facts);

/* The outline of a pad or via on one layer, or NULL. */
const CpBoardCopper *cp_board_copper_at(const CpBoardIndex *index, CpBoardRef ref,
                                        CpBoardLayer layer);

/* The copper of a pad or via on one copper layer:
 *   NONE: no copper, because the layer is not in its set, because KiCad always
 *     removes it, or because a back drill or the drill of an unplated hole
 *     removes it.
 *   PRESENT: copper.
 *   IF_CONNECTED: copper only with a connection. A track on this layer counts
 *     when it touches the hole. A via or another pad that has this layer counts
 *     when the two touch on at least one copper layer. For this test, use the
 *     hole and not the outline of an object on each layer where it can lose its
 *     copper. These never count: a pad of the same part, a pad that can also
 *     lose its copper (for a pad), and a shape. A zone does not count here,
 *     because zone_layers has its layers and gives PRESENT. */
typedef enum {
    CP_BOARD_COPPER_NONE = 0,
    CP_BOARD_COPPER_PRESENT = 1,
    CP_BOARD_COPPER_IF_CONNECTED = 2
} CpBoardCopperState;

CpBoardCopperState cp_board_copper_state(const CpBoardIndex *index, CpBoardRef ref,
                                         CpBoardLayer layer);

/* Step through the pads, tracks, vias, zones and shapes that have a layer of
 * the set and a box that touches the area. Start with *ref = {0}. Return false
 * at the end. A box is only a first test: measure the real copper after it.
 * Primitives come only with their pad. Labels and other objects do not occur:
 * see unmeasured_copper. */
typedef struct {
    CpBoardLayerSet layers;
    CpBoardBox area;
} CpBoardSearch;

bool cp_board_search_next(const CpBoardIndex *index, const CpBoardSearch *search,
                          CpBoardRef *ref);

/* The number of objects with copper on these layers that the index cannot
 * measure. unmeasured_copper is the number for all copper layers. */
uint32_t cp_board_unmeasured(const CpBoardIndex *index, CpBoardLayerSet layers);

/* Rotate a point around the origin in the same way as KiCad. */
CpBoardPoint cp_board_rotate(CpBoardPoint point, double angle);
/* The board position of a point in the file coordinates of a footprint. */
CpBoardPoint cp_board_place(const CpBoardFootprint *footprint, CpBoardPoint point);

#endif
