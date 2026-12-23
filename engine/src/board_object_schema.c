#include "board_number.h"
#include "board_object.h"
#include "text.h"

#include <string.h>

/* The form of a footprint in the libraries of the newest supported format. A
 * library text is accepted only if each list has a rule here and has the values
 * and the lists that the rule needs. Then KiCad can open the footprint on the
 * board and saves it again without a change. */

enum {
    MAX_NESTED = 12,
    /* Elements in the values of a rule. */
    MAX_ELEMENTS = 4,
    MAX_DECIMALS = 6,
    MAX_WHOLE_DIGITS = 10,
    /* The bits of a stack after B.Cu and In1.Cu to In30.Cu. */
    FRONT_BIT = 31,
    INNER_BIT = 32
};

/* The rules for the lists in a list. IN_ANY has no rules. */
typedef enum {
    IN_NOTHING = 0,
    IN_ANY,
    IN_FOOTPRINT,
    IN_PROPERTY,
    IN_UNITS,
    IN_UNIT,
    IN_VARIANT,
    IN_FIELD,
    IN_CLASSES,
    IN_STACKUP,
    IN_JUMPERS,
    IN_LINE,
    IN_RECT,
    IN_CIRCLE,
    IN_ARC,
    IN_POLY,
    IN_CURVE,
    IN_STROKE,
    IN_ANY_STROKE,
    IN_OUTLINE,
    IN_FOUR,
    IN_TWO,
    IN_PTS_ARC,
    IN_TEXT,
    IN_EFFECTS,
    IN_FONT,
    IN_CACHE,
    IN_CACHE_POLYGON,
    IN_LETTERS,
    IN_BOX,
    IN_BARCODE,
    IN_IMAGE,
    IN_TABLE,
    IN_TABLE_BORDER,
    IN_SEPARATORS,
    IN_CELLS,
    IN_CELL,
    IN_DIMENSION,
    IN_FORMAT,
    IN_STYLE,
    IN_DIMENSION_TEXT,
    IN_POINT,
    IN_PAD,
    IN_DRILL,
    IN_SIDE_DRILL,
    IN_MACHINING,
    IN_OPTIONS,
    IN_STACK_OPTIONS,
    IN_PRIMITIVES,
    IN_PART_LINE,
    IN_PART_VECTOR,
    IN_PART_RECT,
    IN_PART_BOX,
    IN_PART_CIRCLE,
    IN_PART_ARC,
    IN_PART_POLY,
    IN_PART_CURVE,
    IN_TEARDROPS,
    IN_TENTING,
    IN_PADSTACK,
    IN_STACK_LAYER,
    IN_ZONE,
    IN_CONNECT,
    IN_KEEPOUT,
    IN_PLACEMENT,
    IN_ZONE_FILL,
    IN_HATCH_PROPERTY,
    IN_POSITION,
    IN_ZONE_POLYGON,
    IN_FILLED,
    IN_GROUP,
    IN_FILES,
    IN_FILE,
    IN_MODEL,
    IN_XYZ
} Context;

typedef enum {
    /* The list is optional or necessary. */
    MAY = 0,
    NEED,
    /* Exactly one of the lists with this mark is there. */
    ONE,
    /* Any number. */
    MANY,
    /* One or more. */
    SOME,
    /* Any number, at any place. The fields of some KiCad libraries are not at the
     * place where KiCad writes them. */
    FREE
} Times;

/* values describes the values of the list, separated by spaces. An element is a
 * choice of words or of these signs, separated by a bar:
 *   #  a number               %  a length in millimetres    =  a whole number
 *   >  a length, not negative !  a length of more than 0    /  a number from 0 to 0.5
 *   $  a text in quotes       @  a UUID in quotes
 *   &  a layer                ~  a layer or a name such as "*.Cu"
 *   ^  a layer or "Inner"
 * After an element, ? means that it is optional, + that there is one or more, and
 * * that there is any number. */
typedef struct {
    Context context;
    Times times;
    Context inner;
    const char *name;
    const char *values;
} Rule;

/* The rules of a context are in the order in which KiCad writes the lists. Lists
 * with the mark MANY that follow each other here can be mixed. KiCad stops, or
 * writes the lists in another order, if the order is wrong. */
static const Rule rules[] = {
    {IN_FOOTPRINT, NEED, IN_NOTHING, "version", "="},
    {IN_FOOTPRINT, NEED, IN_NOTHING, "generator", "$"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "generator_version", "$"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "locked", "yes"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "placed", "yes"},
    {IN_FOOTPRINT, NEED, IN_NOTHING, "layer", "\"F.Cu\""},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "descr", "$"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "tags", "$"},
    {IN_FOOTPRINT, FREE, IN_PROPERTY, "property", "$|ki_fp_filters $"},
    {IN_FOOTPRINT, MAY, IN_CLASSES, "component_classes", ""},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "path", "$"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "sheetname", "$"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "sheetfile", "$"},
    {IN_FOOTPRINT, MAY, IN_UNITS, "units", ""},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "solder_mask_margin", "%"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "solder_paste_margin", "%"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "solder_paste_margin_ratio", "#"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "solder_paste_ratio", "#"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "clearance", "%"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "zone_connect", "0|1|2|3"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "attr",
     "smd|through_hole|board_only|exclude_from_pos_files|"
     "exclude_from_bom|allow_missing_courtyard|dnp|allow_soldermask_bridges+"},
    {IN_FOOTPRINT, MAY, IN_STACKUP, "stackup", ""},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "private_layers", "&+"},
    {IN_FOOTPRINT, MAY, IN_NOTHING, "net_tie_pad_groups", "$+"},
    {IN_FOOTPRINT, NEED, IN_NOTHING, "duplicate_pad_numbers_are_jumpers", "yes|no"},
    {IN_FOOTPRINT, MAY, IN_JUMPERS, "jumper_pad_groups", ""},
    {IN_FOOTPRINT, FREE, IN_VARIANT, "variant", ""},
    {IN_FOOTPRINT, MANY, IN_LINE, "fp_line", ""},
    {IN_FOOTPRINT, MANY, IN_RECT, "fp_rect", ""},
    {IN_FOOTPRINT, MANY, IN_CIRCLE, "fp_circle", ""},
    {IN_FOOTPRINT, MANY, IN_ARC, "fp_arc", ""},
    {IN_FOOTPRINT, MANY, IN_POLY, "fp_poly", ""},
    {IN_FOOTPRINT, MANY, IN_CURVE, "fp_curve", ""},
    {IN_FOOTPRINT, MANY, IN_TEXT, "fp_text", "user $"},
    {IN_FOOTPRINT, MANY, IN_BOX, "fp_text_box", "$"},
    {IN_FOOTPRINT, MANY, IN_BARCODE, "barcode", ""},
    {IN_FOOTPRINT, MANY, IN_IMAGE, "image", ""},
    {IN_FOOTPRINT, MANY, IN_TABLE, "table", ""},
    {IN_FOOTPRINT, MANY, IN_DIMENSION, "dimension", ""},
    {IN_FOOTPRINT, MANY, IN_POINT, "point", ""},
    {IN_FOOTPRINT, MANY, IN_PAD, "pad",
     "$ thru_hole|smd|connect|np_thru_hole circle|rect|oval|"
     "trapezoid|roundrect|custom"},
    {IN_FOOTPRINT, MANY, IN_ZONE, "zone", ""},
    {IN_FOOTPRINT, MANY, IN_GROUP, "group", "$"},
    {IN_FOOTPRINT, NEED, IN_NOTHING, "embedded_fonts", "yes|no"},
    {IN_FOOTPRINT, MAY, IN_FILES, "embedded_files", ""},
    {IN_FOOTPRINT, MANY, IN_MODEL, "model", "$"},
    {IN_PROPERTY, MAY, IN_NOTHING, "locked", "yes"},
    {IN_PROPERTY, NEED, IN_NOTHING, "at", "% % #"},
    {IN_PROPERTY, MAY, IN_NOTHING, "unlocked", "yes"},
    {IN_PROPERTY, NEED, IN_NOTHING, "layer", "& knockout?"},
    {IN_PROPERTY, MAY, IN_NOTHING, "hide", "yes"},
    {IN_PROPERTY, MAY, IN_NOTHING, "uuid", "@"},
    {IN_PROPERTY, NEED, IN_EFFECTS, "effects", ""},
    {IN_PROPERTY, MAY, IN_CACHE, "render_cache", "$ #"},
    {IN_UNITS, MANY, IN_UNIT, "unit", ""},
    {IN_UNIT, NEED, IN_NOTHING, "name", "$"},
    {IN_UNIT, NEED, IN_NOTHING, "pins", "$*"},
    {IN_VARIANT, NEED, IN_NOTHING, "name", "$"},
    {IN_VARIANT, MAY, IN_NOTHING, "dnp", "yes|no"},
    {IN_VARIANT, MAY, IN_NOTHING, "exclude_from_bom", "yes|no"},
    {IN_VARIANT, MAY, IN_NOTHING, "exclude_from_pos_files", "yes|no"},
    {IN_VARIANT, MANY, IN_FIELD, "field", ""},
    {IN_FIELD, NEED, IN_NOTHING, "name", "$"},
    {IN_FIELD, NEED, IN_NOTHING, "value", "$"},
    {IN_CLASSES, MANY, IN_NOTHING, "class", "$"},
    {IN_STACKUP, MANY, IN_NOTHING, "layer", "&"},
    {IN_JUMPERS, MANY, IN_NOTHING, "", "$*"},
    {IN_LINE, NEED, IN_NOTHING, "start", "% %"},
    {IN_LINE, NEED, IN_NOTHING, "end", "% %"},
    {IN_LINE, NEED, IN_STROKE, "stroke", ""},
    {IN_LINE, MAY, IN_NOTHING, "locked", "yes"},
    {IN_LINE, ONE, IN_NOTHING, "layer", "&"},
    {IN_LINE, ONE, IN_NOTHING, "layers", "& &"},
    {IN_LINE, MAY, IN_NOTHING, "solder_mask_margin", "%"},
    {IN_LINE, MAY, IN_NOTHING, "net", "$"},
    {IN_LINE, MAY, IN_NOTHING, "uuid", "@"},
    {IN_RECT, NEED, IN_NOTHING, "start", "% %"},
    {IN_RECT, NEED, IN_NOTHING, "end", "% %"},
    {IN_RECT, MAY, IN_NOTHING, "radius", ">"},
    {IN_RECT, NEED, IN_STROKE, "stroke", ""},
    {IN_RECT, NEED, IN_NOTHING, "fill", "yes|no|hatch|reverse_hatch|cross_hatch"},
    {IN_RECT, MAY, IN_NOTHING, "locked", "yes"},
    {IN_RECT, ONE, IN_NOTHING, "layer", "&"},
    {IN_RECT, ONE, IN_NOTHING, "layers", "& &"},
    {IN_RECT, MAY, IN_NOTHING, "solder_mask_margin", "%"},
    {IN_RECT, MAY, IN_NOTHING, "net", "$"},
    {IN_RECT, MAY, IN_NOTHING, "uuid", "@"},
    {IN_CIRCLE, NEED, IN_NOTHING, "center", "% %"},
    {IN_CIRCLE, NEED, IN_NOTHING, "end", "% %"},
    {IN_CIRCLE, NEED, IN_STROKE, "stroke", ""},
    {IN_CIRCLE, NEED, IN_NOTHING, "fill", "yes|no|hatch|reverse_hatch|cross_hatch"},
    {IN_CIRCLE, MAY, IN_NOTHING, "locked", "yes"},
    {IN_CIRCLE, ONE, IN_NOTHING, "layer", "&"},
    {IN_CIRCLE, ONE, IN_NOTHING, "layers", "& &"},
    {IN_CIRCLE, MAY, IN_NOTHING, "solder_mask_margin", "%"},
    {IN_CIRCLE, MAY, IN_NOTHING, "net", "$"},
    {IN_CIRCLE, MAY, IN_NOTHING, "uuid", "@"},
    {IN_ARC, NEED, IN_NOTHING, "start", "% %"},
    {IN_ARC, NEED, IN_NOTHING, "mid", "% %"},
    {IN_ARC, NEED, IN_NOTHING, "end", "% %"},
    {IN_ARC, NEED, IN_STROKE, "stroke", ""},
    {IN_ARC, MAY, IN_NOTHING, "locked", "yes"},
    {IN_ARC, ONE, IN_NOTHING, "layer", "&"},
    {IN_ARC, ONE, IN_NOTHING, "layers", "& &"},
    {IN_ARC, MAY, IN_NOTHING, "solder_mask_margin", "%"},
    {IN_ARC, MAY, IN_NOTHING, "net", "$"},
    {IN_ARC, MAY, IN_NOTHING, "uuid", "@"},
    {IN_POLY, NEED, IN_OUTLINE, "pts", ""},
    {IN_POLY, NEED, IN_STROKE, "stroke", ""},
    {IN_POLY, NEED, IN_NOTHING, "fill", "yes|no|hatch|reverse_hatch|cross_hatch"},
    {IN_POLY, MAY, IN_NOTHING, "locked", "yes"},
    {IN_POLY, ONE, IN_NOTHING, "layer", "&"},
    {IN_POLY, ONE, IN_NOTHING, "layers", "& &"},
    {IN_POLY, MAY, IN_NOTHING, "solder_mask_margin", "%"},
    {IN_POLY, MAY, IN_NOTHING, "net", "$"},
    {IN_POLY, MAY, IN_NOTHING, "uuid", "@"},
    {IN_CURVE, NEED, IN_FOUR, "pts", ""},
    {IN_CURVE, NEED, IN_STROKE, "stroke", ""},
    {IN_CURVE, MAY, IN_NOTHING, "locked", "yes"},
    {IN_CURVE, ONE, IN_NOTHING, "layer", "&"},
    {IN_CURVE, ONE, IN_NOTHING, "layers", "& &"},
    {IN_CURVE, MAY, IN_NOTHING, "solder_mask_margin", "%"},
    {IN_CURVE, MAY, IN_NOTHING, "net", "$"},
    {IN_CURVE, MAY, IN_NOTHING, "uuid", "@"},
    {IN_STROKE, NEED, IN_NOTHING, "width", ">"},
    {IN_STROKE, NEED, IN_NOTHING, "type", "dash|dot|dash_dot|dash_dot_dot|solid|default"},
    {IN_STROKE, MAY, IN_NOTHING, "color", "= = = #"},

    /* A width below 0 is a text box or table without a line. */
    {IN_ANY_STROKE, NEED, IN_NOTHING, "width", "%"},
    {IN_ANY_STROKE, NEED, IN_NOTHING, "type", "dash|dot|dash_dot|dash_dot_dot|solid|default"},
    {IN_ANY_STROKE, MAY, IN_NOTHING, "color", "= = = #"},
    {IN_OUTLINE, MANY, IN_NOTHING, "xy", "% %"},
    {IN_OUTLINE, MANY, IN_PTS_ARC, "arc", ""},
    {IN_FOUR, MANY, IN_NOTHING, "xy", "% %"},
    {IN_TWO, MANY, IN_NOTHING, "xy", "% %"},
    {IN_PTS_ARC, NEED, IN_NOTHING, "start", "% %"},
    {IN_PTS_ARC, NEED, IN_NOTHING, "mid", "% %"},
    {IN_PTS_ARC, NEED, IN_NOTHING, "end", "% %"},
    {IN_TEXT, MAY, IN_NOTHING, "locked", "yes"},
    {IN_TEXT, NEED, IN_NOTHING, "at", "% % #"},
    {IN_TEXT, MAY, IN_NOTHING, "unlocked", "yes"},
    {IN_TEXT, NEED, IN_NOTHING, "layer", "& knockout?"},
    {IN_TEXT, MAY, IN_NOTHING, "uuid", "@"},
    {IN_TEXT, NEED, IN_EFFECTS, "effects", ""},
    {IN_TEXT, MAY, IN_CACHE, "render_cache", "$ #"},
    {IN_EFFECTS, NEED, IN_FONT, "font", ""},
    {IN_EFFECTS, MAY, IN_NOTHING, "justify", "left|right|top|bottom|mirror+"},
    {IN_FONT, MAY, IN_NOTHING, "face", "$"},
    {IN_FONT, NEED, IN_NOTHING, "size", "! !"},
    {IN_FONT, MAY, IN_NOTHING, "line_spacing", "#"},
    {IN_FONT, MAY, IN_NOTHING, "thickness", "!"},
    {IN_FONT, MAY, IN_NOTHING, "bold", "yes"},
    {IN_FONT, MAY, IN_NOTHING, "italic", "yes"},
    {IN_CACHE, MANY, IN_CACHE_POLYGON, "polygon", ""},
    {IN_CACHE_POLYGON, MANY, IN_LETTERS, "pts", ""},
    {IN_LETTERS, MANY, IN_NOTHING, "xy", "% %"},
    {IN_BOX, MAY, IN_NOTHING, "locked", "yes"},
    {IN_BOX, ONE, IN_FOUR, "pts", ""},
    {IN_BOX, ONE, IN_NOTHING, "start", "% %"},
    {IN_BOX, MAY, IN_NOTHING, "end", "% %"},
    {IN_BOX, NEED, IN_NOTHING, "margins", "% % % %"},
    {IN_BOX, MAY, IN_NOTHING, "angle", "#"},
    {IN_BOX, NEED, IN_NOTHING, "layer", "&"},
    {IN_BOX, MAY, IN_NOTHING, "uuid", "@"},
    {IN_BOX, NEED, IN_EFFECTS, "effects", ""},
    {IN_BOX, NEED, IN_NOTHING, "border", "yes|no"},
    {IN_BOX, NEED, IN_ANY_STROKE, "stroke", ""},
    {IN_BOX, NEED, IN_NOTHING, "knockout", "yes|no"},
    {IN_BOX, MAY, IN_CACHE, "render_cache", "$ #"},
    {IN_BARCODE, MAY, IN_NOTHING, "locked", "yes"},
    {IN_BARCODE, NEED, IN_NOTHING, "at", "% % #"},
    {IN_BARCODE, NEED, IN_NOTHING, "layer", "&"},
    {IN_BARCODE, NEED, IN_NOTHING, "size", "! !"},
    {IN_BARCODE, NEED, IN_NOTHING, "text", "$"},
    {IN_BARCODE, NEED, IN_NOTHING, "text_height", "!"},
    {IN_BARCODE, NEED, IN_NOTHING, "type", "code39|code128|datamatrix|qr|microqr"},
    {IN_BARCODE, MAY, IN_NOTHING, "ecc_level", "L|M|Q|H"},
    {IN_BARCODE, NEED, IN_NOTHING, "hide", "yes|no"},
    {IN_BARCODE, NEED, IN_NOTHING, "knockout", "yes|no"},
    {IN_BARCODE, MAY, IN_NOTHING, "margins", "% %"},
    {IN_BARCODE, MAY, IN_NOTHING, "uuid", "@"},
    {IN_IMAGE, NEED, IN_NOTHING, "at", "% %"},
    {IN_IMAGE, NEED, IN_NOTHING, "layer", "&"},
    {IN_IMAGE, MAY, IN_NOTHING, "scale", "#"},
    {IN_IMAGE, MAY, IN_NOTHING, "locked", "yes"},
    {IN_IMAGE, NEED, IN_NOTHING, "data", "$+"},
    {IN_IMAGE, MAY, IN_NOTHING, "uuid", "@"},
    {IN_TABLE, NEED, IN_NOTHING, "column_count", "="},
    {IN_TABLE, MAY, IN_NOTHING, "uuid", "@"},
    {IN_TABLE, MAY, IN_NOTHING, "locked", "yes"},
    {IN_TABLE, NEED, IN_NOTHING, "layer", "&"},
    {IN_TABLE, NEED, IN_TABLE_BORDER, "border", ""},
    {IN_TABLE, NEED, IN_SEPARATORS, "separators", ""},
    {IN_TABLE, NEED, IN_NOTHING, "column_widths", ">+"},
    {IN_TABLE, NEED, IN_NOTHING, "row_heights", ">+"},
    {IN_TABLE, NEED, IN_CELLS, "cells", ""},
    {IN_TABLE_BORDER, NEED, IN_NOTHING, "external", "yes|no"},
    {IN_TABLE_BORDER, NEED, IN_NOTHING, "header", "yes|no"},
    {IN_TABLE_BORDER, MAY, IN_ANY_STROKE, "stroke", ""},
    {IN_SEPARATORS, NEED, IN_NOTHING, "rows", "yes|no"},
    {IN_SEPARATORS, NEED, IN_NOTHING, "cols", "yes|no"},
    {IN_SEPARATORS, MAY, IN_ANY_STROKE, "stroke", ""},
    {IN_CELLS, MANY, IN_CELL, "table_cell", "$"},
    {IN_CELL, ONE, IN_NOTHING, "start", "% %"},
    {IN_CELL, MAY, IN_NOTHING, "end", "% %"},
    {IN_CELL, ONE, IN_FOUR, "pts", ""},
    {IN_CELL, NEED, IN_NOTHING, "margins", "% % % %"},
    {IN_CELL, NEED, IN_NOTHING, "span", "= ="},
    {IN_CELL, MAY, IN_NOTHING, "angle", "#"},
    {IN_CELL, MAY, IN_NOTHING, "locked", "yes"},
    {IN_CELL, NEED, IN_NOTHING, "layer", "&"},
    {IN_CELL, MAY, IN_NOTHING, "uuid", "@"},
    {IN_CELL, NEED, IN_EFFECTS, "effects", ""},
    {IN_CELL, MAY, IN_CACHE, "render_cache", "$ #"},
    {IN_DIMENSION, NEED, IN_NOTHING, "type", "aligned|orthogonal|leader|center|radial"},
    {IN_DIMENSION, MAY, IN_NOTHING, "locked", "yes"},
    {IN_DIMENSION, NEED, IN_NOTHING, "layer", "&"},
    {IN_DIMENSION, MAY, IN_NOTHING, "uuid", "@"},
    {IN_DIMENSION, NEED, IN_TWO, "pts", ""},
    {IN_DIMENSION, MAY, IN_NOTHING, "height", "%"},
    {IN_DIMENSION, MAY, IN_NOTHING, "orientation", "0|1"},
    {IN_DIMENSION, MAY, IN_NOTHING, "leader_length", "%"},
    {IN_DIMENSION, MAY, IN_FORMAT, "format", ""},
    {IN_DIMENSION, NEED, IN_STYLE, "style", ""},
    {IN_DIMENSION, MAY, IN_DIMENSION_TEXT, "gr_text", "$"},
    {IN_FORMAT, NEED, IN_NOTHING, "prefix", "$"},
    {IN_FORMAT, NEED, IN_NOTHING, "suffix", "$"},
    {IN_FORMAT, NEED, IN_NOTHING, "units", "0|1|2|3"},
    {IN_FORMAT, NEED, IN_NOTHING, "units_format", "0|1|2"},
    {IN_FORMAT, NEED, IN_NOTHING, "precision", "0|1|2|3|4|5|6|7|8|9"},
    {IN_FORMAT, MAY, IN_NOTHING, "override_value", "$"},
    {IN_FORMAT, MAY, IN_NOTHING, "suppress_zeroes", "yes"},
    {IN_STYLE, NEED, IN_NOTHING, "thickness", ">"},
    {IN_STYLE, NEED, IN_NOTHING, "arrow_length", ">"},
    {IN_STYLE, NEED, IN_NOTHING, "text_position_mode", "0|1|2"},
    {IN_STYLE, MAY, IN_NOTHING, "arrow_direction", "inward|outward"},
    {IN_STYLE, MAY, IN_NOTHING, "extension_height", "%"},
    {IN_STYLE, MAY, IN_NOTHING, "text_frame", "0|1|2|3"},
    {IN_STYLE, NEED, IN_NOTHING, "extension_offset", "%"},
    {IN_STYLE, MAY, IN_NOTHING, "keep_text_aligned", "yes"},
    {IN_DIMENSION_TEXT, NEED, IN_NOTHING, "at", "% % #"},
    {IN_DIMENSION_TEXT, MAY, IN_NOTHING, "locked", "yes"},
    {IN_DIMENSION_TEXT, NEED, IN_NOTHING, "layer", "&"},
    {IN_DIMENSION_TEXT, MAY, IN_NOTHING, "uuid", "@"},
    {IN_DIMENSION_TEXT, NEED, IN_EFFECTS, "effects", ""},
    {IN_DIMENSION_TEXT, MAY, IN_CACHE, "render_cache", "$ #"},
    {IN_POINT, NEED, IN_NOTHING, "at", "% %"},
    {IN_POINT, NEED, IN_NOTHING, "size", "!"},
    {IN_POINT, NEED, IN_NOTHING, "layer", "&"},
    {IN_POINT, MAY, IN_NOTHING, "uuid", "@"},
    {IN_PAD, NEED, IN_NOTHING, "at", "% % #?"},
    {IN_PAD, MAY, IN_NOTHING, "locked", "yes"},
    {IN_PAD, NEED, IN_NOTHING, "size", "! !"},
    {IN_PAD, MAY, IN_NOTHING, "rect_delta", "% %"},
    {IN_PAD, MAY, IN_DRILL, "drill", "oval? !? !?"},
    {IN_PAD, MAY, IN_SIDE_DRILL, "backdrill", ""},
    {IN_PAD, MAY, IN_SIDE_DRILL, "tertiary_drill", ""},
    {IN_PAD, MAY, IN_MACHINING, "front_post_machining", "counterbore|countersink"},
    {IN_PAD, MAY, IN_MACHINING, "back_post_machining", "counterbore|countersink"},
    {IN_PAD, MAY, IN_NOTHING, "property",
     "pad_prop_bga|pad_prop_fiducial_glob|pad_prop_fiducial_loc|"
     "pad_prop_testpoint|pad_prop_castellated|pad_prop_heatsink|pad_prop_mechanical|pad_prop_pressfit"},
    {IN_PAD, NEED, IN_NOTHING, "layers", "~+"},
    {IN_PAD, MAY, IN_NOTHING, "remove_unused_layers", "yes|no"},
    {IN_PAD, MAY, IN_NOTHING, "keep_end_layers", "yes|no"},
    {IN_PAD, MAY, IN_NOTHING, "roundrect_rratio", "/"},
    {IN_PAD, MAY, IN_NOTHING, "chamfer_ratio", "/"},
    {IN_PAD, MAY, IN_NOTHING, "chamfer", "top_left|top_right|bottom_left|bottom_right*"},
    {IN_PAD, MAY, IN_NOTHING, "net", "$"},
    {IN_PAD, MAY, IN_NOTHING, "pinfunction", "$"},
    {IN_PAD, MAY, IN_NOTHING, "pintype", "$"},
    {IN_PAD, MAY, IN_NOTHING, "die_length", ">"},
    {IN_PAD, MAY, IN_NOTHING, "die_delay", "#"},
    {IN_PAD, MAY, IN_NOTHING, "solder_mask_margin", "%"},
    {IN_PAD, MAY, IN_NOTHING, "solder_paste_margin", "%"},
    {IN_PAD, MAY, IN_NOTHING, "solder_paste_margin_ratio", "#"},
    {IN_PAD, MAY, IN_NOTHING, "clearance", "%"},
    {IN_PAD, MAY, IN_NOTHING, "zone_connect", "0|1|2|3"},
    {IN_PAD, MAY, IN_NOTHING, "thermal_bridge_width", ">"},
    {IN_PAD, MAY, IN_NOTHING, "thermal_bridge_angle", "#"},
    {IN_PAD, MAY, IN_NOTHING, "thermal_gap", ">"},
    {IN_PAD, MAY, IN_OPTIONS, "options", ""},
    {IN_PAD, MAY, IN_PRIMITIVES, "primitives", ""},
    {IN_PAD, MAY, IN_TEARDROPS, "teardrops", ""},
    {IN_PAD, MAY, IN_TENTING, "tenting", ""},
    {IN_PAD, MAY, IN_NOTHING, "uuid", "@"},
    {IN_PAD, MAY, IN_PADSTACK, "padstack", ""},
    {IN_DRILL, MAY, IN_NOTHING, "offset", "% %"},
    {IN_SIDE_DRILL, NEED, IN_NOTHING, "size", "!"},
    {IN_SIDE_DRILL, NEED, IN_NOTHING, "layers", "& &"},
    {IN_MACHINING, MAY, IN_NOTHING, "size", "!"},
    {IN_MACHINING, MAY, IN_NOTHING, "depth", ">"},
    {IN_MACHINING, MAY, IN_NOTHING, "angle", "#"},
    {IN_OPTIONS, NEED, IN_NOTHING, "clearance", "outline|convexhull"},
    {IN_OPTIONS, NEED, IN_NOTHING, "anchor", "circle|rect"},
    {IN_STACK_OPTIONS, NEED, IN_NOTHING, "anchor", "circle|rect"},
    {IN_PRIMITIVES, MANY, IN_PART_LINE, "gr_line", ""},
    {IN_PRIMITIVES, MANY, IN_PART_VECTOR, "gr_vector", ""},
    {IN_PRIMITIVES, MANY, IN_PART_RECT, "gr_rect", ""},
    {IN_PRIMITIVES, MANY, IN_PART_BOX, "gr_bbox", ""},
    {IN_PRIMITIVES, MANY, IN_PART_CIRCLE, "gr_circle", ""},
    {IN_PRIMITIVES, MANY, IN_PART_ARC, "gr_arc", ""},
    {IN_PRIMITIVES, MANY, IN_PART_POLY, "gr_poly", ""},
    {IN_PRIMITIVES, MANY, IN_PART_CURVE, "gr_curve", ""},
    {IN_PART_LINE, NEED, IN_NOTHING, "start", "% %"},
    {IN_PART_LINE, NEED, IN_NOTHING, "end", "% %"},
    {IN_PART_LINE, NEED, IN_NOTHING, "width", ">"},
    {IN_PART_VECTOR, NEED, IN_NOTHING, "start", "% %"},
    {IN_PART_VECTOR, NEED, IN_NOTHING, "end", "% %"},
    {IN_PART_RECT, NEED, IN_NOTHING, "start", "% %"},
    {IN_PART_RECT, NEED, IN_NOTHING, "end", "% %"},
    {IN_PART_RECT, MAY, IN_NOTHING, "radius", ">"},
    {IN_PART_RECT, NEED, IN_NOTHING, "width", ">"},
    {IN_PART_RECT, MAY, IN_NOTHING, "fill", "yes|no"},
    {IN_PART_BOX, NEED, IN_NOTHING, "start", "% %"},
    {IN_PART_BOX, NEED, IN_NOTHING, "end", "% %"},
    {IN_PART_BOX, MAY, IN_NOTHING, "fill", "yes|no"},
    {IN_PART_CIRCLE, NEED, IN_NOTHING, "center", "% %"},
    {IN_PART_CIRCLE, NEED, IN_NOTHING, "end", "% %"},
    {IN_PART_CIRCLE, NEED, IN_NOTHING, "width", ">"},
    {IN_PART_CIRCLE, MAY, IN_NOTHING, "fill", "yes|no"},
    {IN_PART_ARC, NEED, IN_NOTHING, "start", "% %"},
    {IN_PART_ARC, NEED, IN_NOTHING, "mid", "% %"},
    {IN_PART_ARC, NEED, IN_NOTHING, "end", "% %"},
    {IN_PART_ARC, NEED, IN_NOTHING, "width", ">"},
    {IN_PART_POLY, NEED, IN_OUTLINE, "pts", ""},
    {IN_PART_POLY, NEED, IN_NOTHING, "width", ">"},
    {IN_PART_POLY, MAY, IN_NOTHING, "fill", "yes|no"},
    {IN_PART_CURVE, NEED, IN_FOUR, "pts", ""},
    {IN_PART_CURVE, NEED, IN_NOTHING, "width", ">"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "best_length_ratio", "#"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "max_length", ">"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "best_width_ratio", "#"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "max_width", ">"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "curved_edges", "yes|no"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "filter_ratio", "#"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "enabled", "yes|no"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "allow_two_segments", "yes|no"},
    {IN_TEARDROPS, NEED, IN_NOTHING, "prefer_zone_connections", "yes|no"},
    {IN_TENTING, NEED, IN_NOTHING, "front", "yes|no|none"},
    {IN_TENTING, NEED, IN_NOTHING, "back", "yes|no|none"},
    {IN_PADSTACK, NEED, IN_NOTHING, "mode", "front_inner_back|custom"},
    {IN_PADSTACK, MANY, IN_STACK_LAYER, "layer", "^"},
    {IN_STACK_LAYER, NEED, IN_NOTHING, "shape", "circle|rect|oval|trapezoid|roundrect|custom"},
    {IN_STACK_LAYER, NEED, IN_NOTHING, "size", "> >"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "rect_delta", "% %"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "offset", "% %"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "roundrect_rratio", "/"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "chamfer_ratio", "/"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "chamfer", "top_left|top_right|bottom_left|bottom_right*"},
    {IN_STACK_LAYER, MAY, IN_STACK_OPTIONS, "options", ""},
    {IN_STACK_LAYER, MAY, IN_PRIMITIVES, "primitives", ""},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "thermal_bridge_angle", "#"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "thermal_gap", ">"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "thermal_bridge_width", ">"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "clearance", "%"},
    {IN_STACK_LAYER, MAY, IN_NOTHING, "zone_connect", "-1|0|1|2|3"},
    {IN_ZONE, MAY, IN_NOTHING, "net", "$|="},
    {IN_ZONE, MAY, IN_NOTHING, "net_name", "$"},
    {IN_ZONE, ONE, IN_NOTHING, "layer", "~"},
    {IN_ZONE, ONE, IN_NOTHING, "layers", "~+"},
    {IN_ZONE, MAY, IN_NOTHING, "locked", "yes"},
    {IN_ZONE, MAY, IN_NOTHING, "uuid", "@"},
    {IN_ZONE, MAY, IN_NOTHING, "name", "$"},
    {IN_ZONE, NEED, IN_NOTHING, "hatch", "none|edge|full %"},
    {IN_ZONE, MAY, IN_NOTHING, "priority", "="},
    {IN_ZONE, NEED, IN_CONNECT, "connect_pads", "thru_hole_only|yes|no?"},
    {IN_ZONE, NEED, IN_NOTHING, "min_thickness", ">"},
    {IN_ZONE, MAY, IN_NOTHING, "filled_areas_thickness", "yes|no"},
    {IN_ZONE, MAY, IN_KEEPOUT, "keepout", ""},
    {IN_ZONE, MAY, IN_PLACEMENT, "placement", ""},
    {IN_ZONE, NEED, IN_ZONE_FILL, "fill", "yes?"},
    {IN_ZONE, MANY, IN_HATCH_PROPERTY, "property", ""},
    {IN_ZONE, SOME, IN_ZONE_POLYGON, "polygon", ""},
    {IN_ZONE, MANY, IN_FILLED, "filled_polygon", ""},
    {IN_CONNECT, NEED, IN_NOTHING, "clearance", "%"},
    {IN_KEEPOUT, NEED, IN_NOTHING, "tracks", "allowed|not_allowed"},
    {IN_KEEPOUT, NEED, IN_NOTHING, "vias", "allowed|not_allowed"},
    {IN_KEEPOUT, NEED, IN_NOTHING, "pads", "allowed|not_allowed"},
    {IN_KEEPOUT, NEED, IN_NOTHING, "copperpour", "allowed|not_allowed"},
    {IN_KEEPOUT, NEED, IN_NOTHING, "footprints", "allowed|not_allowed"},
    {IN_PLACEMENT, NEED, IN_NOTHING, "enabled", "yes|no"},
    {IN_PLACEMENT, ONE, IN_NOTHING, "sheetname", "$"},
    {IN_PLACEMENT, ONE, IN_NOTHING, "component_class", "$"},
    {IN_PLACEMENT, ONE, IN_NOTHING, "group", "$"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "mode", "hatch"},
    {IN_ZONE_FILL, NEED, IN_NOTHING, "thermal_gap", ">"},
    {IN_ZONE_FILL, NEED, IN_NOTHING, "thermal_bridge_width", ">"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "smoothing", "chamfer|fillet"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "radius", ">"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "island_removal_mode", "0|1|2"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "island_area_min", "#"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "hatch_thickness", ">"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "hatch_gap", ">"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "hatch_orientation", "#"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "hatch_smoothing_level", "="},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "hatch_smoothing_value", "#"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "hatch_border_algorithm", "hatch_thickness|min_thickness"},
    {IN_ZONE_FILL, MAY, IN_NOTHING, "hatch_min_hole_area", "#"},
    {IN_HATCH_PROPERTY, NEED, IN_NOTHING, "layer", "&"},
    {IN_HATCH_PROPERTY, NEED, IN_POSITION, "hatch_position", ""},
    {IN_POSITION, NEED, IN_NOTHING, "xy", "% %"},
    {IN_ZONE_POLYGON, NEED, IN_OUTLINE, "pts", ""},
    {IN_FILLED, NEED, IN_NOTHING, "layer", "&"},
    {IN_FILLED, MAY, IN_NOTHING, "island", "yes"},
    {IN_FILLED, NEED, IN_LETTERS, "pts", ""},
    {IN_GROUP, MAY, IN_NOTHING, "uuid", "@"},
    {IN_GROUP, MAY, IN_NOTHING, "locked", "yes"},
    {IN_GROUP, MAY, IN_NOTHING, "lib_id", "$"},
    {IN_GROUP, NEED, IN_NOTHING, "members", "@+"},
    {IN_FILES, MANY, IN_FILE, "file", ""},
    {IN_FILE, NEED, IN_NOTHING, "name", "$"},
    {IN_FILE, NEED, IN_NOTHING, "type", "datasheet|font|model|worksheet|other"},
    {IN_FILE, MAY, IN_ANY, "data", ""},
    {IN_FILE, MAY, IN_NOTHING, "checksum", "$"},
    {IN_MODEL, MAY, IN_NOTHING, "hide", "yes"},
    {IN_MODEL, MAY, IN_NOTHING, "opacity", "#"},
    {IN_MODEL, NEED, IN_XYZ, "offset", ""},
    {IN_MODEL, NEED, IN_XYZ, "scale", ""},
    {IN_MODEL, NEED, IN_XYZ, "rotate", ""},
    {IN_XYZ, NEED, IN_NOTHING, "xyz", "# # #"}
};

#define RULE_COUNT (sizeof rules / sizeof rules[0])

/* The number of points in an outline. A list of an arc counts as three. */
typedef struct {
    Context context;
    size_t least;
    size_t most;
} PointCount;

static const PointCount point_counts[] = {
    {IN_OUTLINE, 3U, SIZE_MAX}, {IN_FOUR, 4U, 4U}, {IN_TWO, 2U, 2U}
};

/* One open list. seen has a bit for each rule of the context. */
typedef struct {
    Context context;
    const char *values;
    /* The start of the list in the text. */
    size_t start;
    /* The element of values has a value already. */
    bool repeated;
    bool lists;
    bool complete;
    uint64_t seen;
    size_t points;
    /* The rule of the list before, or the first rule of its mixed lists. */
    size_t last;
} Frame;

typedef struct {
    CpBoardLexer lexer;
    CpBoardToken token;
    CpObjectText text;
    const CpObjectLayers *layers;
    CpError *error;
    Frame frames[MAX_NESTED];
    size_t depth;
    size_t fields;
} Checker;

static bool refuse(const Checker *checker, const char *problem)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Line ");
    cp_text_uint(&text, checker->token.line);
    cp_text_add(&text, " of the library footprint: ");
    cp_text_add(&text, problem);
    return cp_object_refuse(checker->error, "invalid_footprint", message,
        "Nothing was changed. Use a footprint that this KiCad version saved.");
}

static CpObjectText unquoted(CpObjectText text)
{
    size_t quote = text.len >= 2U && text.data[0] == '"' ? 1U : 0U;
    CpObjectText value = {text.data + quote, text.len - 2U * quote};
    return value;
}

static bool same_text(CpObjectText text, const char *value, size_t len)
{
    CpObjectText other = {value, len};
    return cp_object_same(text, other);
}

/* A layer name that KiCad always knows, for example "User.12" or "*.Mask". */
static bool is_kicad_layer(CpObjectText token)
{
    static const char *const kinds[] = {"Cu", "Adhes", "Paste", "SilkS", "Mask", "CrtYd", "Fab"};
    static const char *const others[] = {"Dwgs.User", "Cmts.User", "Eco1.User", "Eco2.User",
                                         "Edge.Cuts", "Margin"};
    CpObjectText name = unquoted(token);
    size_t dot = 0U;
    while (dot < name.len && name.data[dot] != '.') {
        dot++;
    }
    CpObjectText side = {name.data, dot};
    CpObjectSpan all = {0U, name.len};
    bool sided = (bool)(same_text(side, "F", 1U) || same_text(side, "B", 1U)
                        || same_text(side, "*", 1U) || same_text(side, "F&B", 3U));
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        if (cp_object_is(name, all, others[i])) {
            return true;
        }
    }
    if (dot + 1U >= name.len) {
        return false;
    }
    CpObjectSpan rest = {dot + 1U, name.len};
    for (size_t i = 0U; sided && i < sizeof kinds / sizeof kinds[0]; ++i) {
        if (cp_object_is(name, rest, kinds[i])) {
            return true;
        }
    }
    bool digits = true;
    size_t number = 0U;
    bool user = same_text(side, "User", 4U);
    size_t first = user ? dot + 1U : 2U;
    size_t last = user ? name.len : dot;
    for (size_t i = first; i < last; ++i) {
        digits = (bool)(digits && name.data[i] >= '0' && name.data[i] <= '9' && last - first < 3U);
        number = digits ? number * 10U + (size_t)(name.data[i] - '0') : number;
    }
    bool inner = (bool)(dot > 2U && name.data[0] == 'I' && name.data[1] == 'n'
                        && cp_object_is(name, rest, "Cu"));
    return (bool)(digits && (user || inner) && number > 0U && number <= (user ? 45U : 30U));
}

static bool is_digits(CpObjectText token, size_t from, size_t to)
{
    bool digits = (bool)(from < to);
    for (size_t i = from; i < to; ++i) {
        digits = (bool)(digits && token.data[i] >= '0' && token.data[i] <= '9');
    }
    return digits;
}

/* A whole number of 32 bits, as KiCad stores it. */
static bool is_whole(CpObjectText token)
{
    return (bool)(token.len <= (size_t)MAX_WHOLE_DIGITS && is_digits(token, 0U, token.len)
                  && (token.len < (size_t)MAX_WHOLE_DIGITS
                      || memcmp(token.data, "2147483647", token.len) <= 0));
}

/* KiCad writes a length with at most six decimals and without an exponent. */
static bool is_length(CpObjectText token, int32_t least)
{
    int32_t nm = 0;
    size_t dot = 0U;
    while (dot < token.len && token.data[dot] != '.') {
        dot++;
    }
    size_t start = token.len > 0U && token.data[0] == '-' ? 1U : 0U;
    bool whole = is_digits(token, start, dot);
    bool part = (bool)(dot == token.len || (token.len - dot - 1U <= (size_t)MAX_DECIMALS
                                            && is_digits(token, dot + 1U, token.len)));
    return (bool)(whole && part && cp_object_length_parse(token, &nm)
                  && nm < CP_BOARD_MAX_NM && nm > -CP_BOARD_MAX_NM && nm >= least);
}

bool cp_object_is_quoted(CpObjectText token)
{
    bool valid = (bool)(token.len >= 2U && token.data[0] == '"');
    for (size_t i = 1U; valid && i + 1U < token.len; ++i) {
        if (token.data[i] == '\\') {
            i++;
            valid = (bool)(token.data[i] == '\\' || token.data[i] == '"'
                           || token.data[i] == 'n' || token.data[i] == 'r');
        }
    }
    return valid;
}

static bool is_base_64(CpObjectText text)
{
    bool valid = true;
    for (size_t i = 0U; valid && i < text.len; ++i) {
        char c = text.data[i];
        valid = (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                       || c == '+' || c == '/' || c == '=');
    }
    return valid;
}

static bool is_uuid(CpObjectText token)
{
    static const char form[] = "\"xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx\"";
    bool valid = (bool)(token.len + 1U == sizeof form);
    for (size_t i = 0U; valid && i < token.len; ++i) {
        char c = token.data[i];
        bool digit = (bool)((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
                            || (c >= 'A' && c <= 'F'));
        valid = form[i] == 'x' ? digit : (bool)(c == form[i]);
    }
    return valid;
}

static bool is_layer(const Checker *checker, CpObjectText token, char sign)
{
    if (sign == '^' && same_text(token, "\"Inner\"", 7U)) {
        return true;
    }
    bool wide = (bool)(token.len > 2U && (token.data[1] == '*' || token.data[2] == '&'));
    return (bool)((!wide || sign == '~')
                  && (is_kicad_layer(token) || cp_object_layer_known(checker->layers, token)));
}

/* The token is one choice of an element. */
static bool is_choice(const Checker *checker, const char *choice, size_t len)
{
    CpObjectText token = {checker->text.data + checker->token.start, checker->token.len};
    bool quoted = (bool)(checker->token.kind == CP_BOARD_STRING);
    bool number = (bool)(checker->token.kind == CP_BOARD_NUMBER);
    int64_t angle = 0;
    switch (len == 1U ? choice[0] : '\0') {
    case '#':
        return number && cp_object_angle_parse(token.data, token.len, &angle);
    case '%':
        return number && is_length(token, -CP_BOARD_MAX_NM);
    case '>':
        return number && is_length(token, 0);
    case '!':
        return number && is_length(token, 1);
    case '/':
        return number && cp_object_angle_parse(token.data, token.len, &angle) && angle >= 0
            && angle <= CP_OBJECT_DEGREE / 2;
    case '=':
        return is_whole(token);
    case '$':
        return cp_object_is_quoted(token);
    case '@':
        return quoted && is_uuid(token);
    case '&':
    case '~':
    case '^':
        return quoted && is_layer(checker, token, choice[0]);
    default:
        return same_text(token, choice, len);
    }
}

typedef struct {
    size_t len;
    bool matches;
    bool optional;
    bool repeat;
} Element;

/* Read the first element of values, and compare it with the token. */
static Element read_element(const Checker *checker, const char *values)
{
    Element element = {0U, false, false, false};
    size_t start = 0U;
    size_t end = 0U;
    while (values[end] != '\0' && values[end] != ' ') {
        end++;
    }
    element.len = values[end] == ' ' ? end + 1U : end;
    const char *last = &values[end > 1U ? end - 1U : 0U];
    element.optional = (bool)(end > 1U && (*last == '?' || *last == '*'));
    element.repeat = (bool)(end > 1U && (*last == '+' || *last == '*'));
    end -= element.optional || element.repeat ? 1U : 0U;
    for (size_t i = 0U; i <= end; ++i) {
        if (i == end || values[i] == '|') {
            element.matches = (bool)(element.matches
                                     || is_choice(checker, &values[start], i - start));
            start = i + 1U;
        }
    }
    return element;
}

/* Take the next value of a list. */
static bool take_value(Checker *checker, Frame *frame)
{
    for (size_t step = 0U; step <= (size_t)MAX_ELEMENTS && frame->values[0] != '\0'; ++step) {
        Element element = read_element(checker, frame->values);
        if (element.matches) {
            frame->repeated = element.repeat;
            frame->values += element.repeat ? 0U : element.len;
            return true;
        }
        if (!element.optional && !frame->repeated) {
            break;
        }
        frame->values += element.len;
        frame->repeated = false;
    }
    return refuse(checker, "This value is not possible here.");
}

/* No value is missing. */
static bool has_values(const Checker *checker, const Frame *frame)
{
    const char *values = frame->values;
    bool repeated = frame->repeated;
    bool complete = true;
    for (size_t step = 0U; step <= (size_t)MAX_ELEMENTS && values[0] != '\0'; ++step) {
        Element element = read_element(checker, values);
        complete = (bool)(complete && (element.optional || repeated));
        repeated = false;
        values += element.len;
    }
    return complete;
}

/* A field with the filters of the library has no place and no letters. */
static bool is_filter(const Checker *checker, const Frame *frame)
{
    return (bool)(frame->context == IN_PROPERTY && checker->token.kind == CP_BOARD_SYMBOL);
}

static bool read_value(Checker *checker)
{
    Frame *frame = &checker->frames[checker->depth - 1U];
    if (frame->lists) {
        return refuse(checker, "This value is after a list.");
    }
    frame->complete = (bool)(frame->complete || is_filter(checker, frame));
    return take_value(checker, frame);
}

static size_t first_rule(Context context)
{
    size_t first = 0U;
    while (first < RULE_COUNT && rules[first].context != context) {
        first++;
    }
    return first;
}

static bool child_is(CpObjectText object, CpObjectName name, const char *value)
{
    CpObjectSpan span;
    return (bool)(cp_object_child_value(object, name, 0U, &span)
                  && cp_object_is(object, span, value));
}

/* The drill has the values that its shape needs. */
static bool check_drill(CpObjectText pad, bool hole)
{
    CpObjectSpan value;
    bool one = cp_object_child_value(pad, CP_NAME_DRILL, 0U, &value);
    bool two = cp_object_child_value(pad, CP_NAME_DRILL, 1U, &value);
    bool oval = child_is(pad, CP_NAME_DRILL, "oval");
    if (!hole) {
        return oval ? !two : !one;
    }
    /* An oval hole with equal sides has one size. */
    return oval ? two : (bool)(one && !two);
}

/* The kind and the shape of a pad need some of its lists. */
static bool check_pad(CpObjectText pad)
{
    CpObjectSpan kind;
    CpObjectSpan shape;
    CpObjectSpan span;
    if (!cp_object_value(pad, 1U, &kind) || !cp_object_value(pad, 2U, &shape)) {
        return false;
    }
    bool copper = cp_object_is(pad, kind, "thru_hole");
    bool hole = (bool)(copper || cp_object_is(pad, kind, "np_thru_hole"));
    bool custom = cp_object_is(pad, shape, "custom");
    return (bool)(check_drill(pad, hole)
        && (!copper || cp_object_child(pad, CP_NAME_REMOVE_UNUSED_LAYERS, 0U, &span))
        && cp_object_is(pad, shape, "roundrect")
            == cp_object_child(pad, CP_NAME_ROUNDRECT_RRATIO, 0U, &span)
        && custom == cp_object_child(pad, CP_NAME_PRIMITIVES, 0U, &span)
        && cp_object_child(pad, CP_NAME_CHAMFER, 0U, &span)
            == cp_object_child(pad, CP_NAME_CHAMFER_RATIO, 0U, &span));
}

/* Two layers are the outer copper and the mask of one side. KiCad reads another
 * pair as copper with a mask opening too. */
static bool check_mask(CpObjectText shape)
{
    CpObjectSpan list;
    CpObjectSpan copper;
    CpObjectSpan mask;
    if (!cp_object_child(shape, CP_NAME_LAYERS, 0U, &list)) {
        return true;
    }
    CpObjectText layers = cp_object_part(shape, list);
    if (!cp_object_value(layers, 0U, &copper) || !cp_object_value(layers, 1U, &mask)) {
        return false;
    }
    return (bool)((cp_object_is(layers, copper, "F.Cu") && cp_object_is(layers, mask, "F.Mask"))
                  || (cp_object_is(layers, copper, "B.Cu") && cp_object_is(layers, mask, "B.Mask")));
}

/* Only a filled shape can have a line without a width. */
static bool check_line(CpObjectText shape)
{
    CpObjectSpan stroke;
    CpObjectSpan width;
    CpObjectSpan fill;
    int32_t nm = 0;
    if (!check_mask(shape) || !cp_object_child(shape, CP_NAME_STROKE, 0U, &stroke)) {
        return false;
    }
    CpObjectText list = cp_object_part(shape, stroke);
    bool filled = (bool)(cp_object_child(shape, CP_NAME_FILL, 0U, &fill)
                         && !child_is(shape, CP_NAME_FILL, "no"));
    return cp_object_child_value(list, CP_NAME_WIDTH, 0U, &width)
        && cp_object_length_parse(cp_object_part(list, width), &nm) && (nm > 0 || filled);
}

/* The same for a shape of a pad. A shape without a fill list is filled if it has no
 * line. A width below 0 is not possible here. */
static bool check_part_line(CpObjectText shape, bool area)
{
    CpObjectSpan width;
    int32_t nm = 0;
    return cp_object_child_value(shape, CP_NAME_WIDTH, 0U, &width)
        && cp_object_length_parse(cp_object_part(shape, width), &nm)
        && (nm > 0 || (area && !child_is(shape, CP_NAME_FILL, "no")));
}

/* Only the removal of small islands has an area. */
static bool check_islands(CpObjectText fill)
{
    CpObjectSpan span;
    return child_is(fill, CP_NAME_ISLAND_REMOVAL_MODE, "2")
        == cp_object_child(fill, CP_NAME_ISLAND_AREA_MIN, 0U, &span);
}

/* A list that only some types of dimensions have. The types have different first
 * letters. */
typedef struct {
    CpObjectName name;
    const char *types;
} DimensionList;

static bool has_lists(CpObjectText object, char type, const DimensionList *lists, size_t count)
{
    CpObjectSpan span;
    bool valid = true;
    for (size_t i = 0U; valid && i < count; ++i) {
        bool wanted = false;
        for (size_t j = 0U; lists[i].types[j] != '\0'; ++j) {
            wanted = (bool)(wanted || lists[i].types[j] == type);
        }
        valid = (bool)(cp_object_child(object, lists[i].name, 0U, &span) == wanted);
    }
    return valid;
}

/* KiCad stops at a list that belongs to another type of dimension. It moves a
 * dimension away from the copper. */
static bool check_dimension(const Checker *checker, CpObjectText dimension)
{
    static const DimensionList lists[] = {
        {CP_NAME_HEIGHT, "ao"}, {CP_NAME_ORIENTATION, "o"}, {CP_NAME_LEADER_LENGTH, "r"},
        {CP_NAME_FORMAT, "aolr"}, {CP_NAME_GR_TEXT, "aolr"}
    };
    static const DimensionList styles[] = {
        {CP_NAME_ARROW_DIRECTION, "ao"}, {CP_NAME_EXTENSION_HEIGHT, "ao"},
        {CP_NAME_TEXT_FRAME, "l"}
    };
    CpObjectSpan type;
    CpObjectSpan style;
    CpObjectSpan layer;
    if (!cp_object_child_value(dimension, CP_NAME_TYPE, 0U, &type)
        || !cp_object_child(dimension, CP_NAME_STYLE, 0U, &style)) {
        return false;
    }
    char letter = dimension.data[type.start];
    return has_lists(dimension, letter, lists, sizeof lists / sizeof lists[0])
        && has_lists(cp_object_part(dimension, style), letter, styles,
                     sizeof styles / sizeof styles[0])
        && cp_object_child_value(dimension, CP_NAME_LAYER, 0U, &layer)
        && cp_object_layer_copper(checker->layers, cp_object_part(dimension, layer))
            >= checker->layers->copper_count;
}

/* Count the values of a list, or the lists of cells. */
static size_t count_items(CpObjectText object, CpObjectName name)
{
    CpObjectSpan span;
    CpObjectWalk walk;
    size_t count = 0U;
    if (!cp_object_child(object, name, 0U, &span)) {
        return 0U;
    }
    CpObjectText list = cp_object_part(object, span);
    cp_object_init(&walk, list);
    for (size_t step = 0U; step <= list.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        count += event == CP_WALK_VALUE && walk.depth == 1U ? 1U : 0U;
        count += event == CP_WALK_OPEN && walk.depth == 2U ? 1U : 0U;
    }
    return count;
}

/* A table has a width for each column, a height for each row, and all cells. */
static bool check_table(CpObjectText table)
{
    size_t columns = count_items(table, CP_NAME_COLUMN_WIDTHS);
    size_t rows = count_items(table, CP_NAME_ROW_HEIGHTS);
    CpObjectSpan value;
    CpObjectSpan none = {0U, 0U};
    size_t stated = 0U;
    value = cp_object_child_value(table, CP_NAME_COLUMN_COUNT, 0U, &value) ? value : none;
    for (size_t i = value.start; i < value.end; ++i) {
        stated = stated * 10U + (size_t)(table.data[i] - '0');
    }
    return (bool)(columns > 0U && stated == columns && rows <= table.len
                  && count_items(table, CP_NAME_CELLS) == columns * rows);
}

/* The bit of a copper layer: B.Cu, then the inner layers, F.Cu and "Inner". */
static bool stack_bit(CpObjectText name, size_t *bit)
{
    CpObjectSpan all = {0U, name.len};
    *bit = 0U;
    if (cp_object_is(name, all, "B.Cu")) {
        return true;
    }
    if (cp_object_is(name, all, "F.Cu") || cp_object_is(name, all, "Inner")) {
        *bit = name.data[0] == 'F' ? (size_t)FRONT_BIT : (size_t)INNER_BIT;
        return true;
    }
    if (name.len < 3U || name.data[0] != 'I') {
        return false;
    }
    for (size_t i = 2U; i < name.len && name.data[i] >= '0' && name.data[i] <= '9'
             && *bit < (size_t)FRONT_BIT; ++i) {
        *bit = *bit * 10U + (size_t)(name.data[i] - '0');
    }
    return (bool)(*bit > 0U && *bit < (size_t)FRONT_BIT);
}

/* The bits of the copper layers in a stack. Each layer is there one time, and no
 * other layer. */
static bool read_stack(CpObjectText stack, uint64_t *layers)
{
    CpObjectWalk walk;
    cp_object_init(&walk, stack);
    *layers = 0U;
    for (size_t step = 0U; step <= stack.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            return event == CP_WALK_END;
        }
        if (event != CP_WALK_VALUE || walk.depth != 2U || walk.names[2] != CP_NAME_LAYER) {
            continue;
        }
        CpObjectText token = {stack.data + walk.token.start, walk.token.len};
        size_t bit = 0U;
        if (!stack_bit(unquoted(token), &bit) || (*layers >> bit & 1U) != 0U) {
            return false;
        }
        *layers |= UINT64_C(1) << bit;
    }
    return false;
}

/* KiCad writes all layers of a pad stack, also those that no board has. */
static bool check_pad_stack(CpObjectText stack)
{
    const uint64_t each = (UINT64_C(1) << (unsigned)FRONT_BIT) - 1U;
    const uint64_t inner = UINT64_C(1) << (unsigned)INNER_BIT | 1U;
    uint64_t layers = 0U;
    return read_stack(stack, &layers)
        && layers == (child_is(stack, CP_NAME_MODE, "custom") ? each : inner);
}

/* The own layers of a footprint are both outer layers, and an even number of inner
 * layers from the first one. */
static bool check_stack(CpObjectText stack)
{
    const uint64_t outer = UINT64_C(1) << (unsigned)FRONT_BIT | 1U;
    uint64_t layers = 0U;
    if (!read_stack(stack, &layers) || (layers & outer) != outer
        || (layers >> (unsigned)INNER_BIT) != 0U) {
        return false;
    }
    uint64_t inner = (layers & ~outer) >> 1U;
    size_t count = 0U;
    while ((inner >> count & 1U) != 0U) {
        count++;
    }
    return (bool)(inner >> count == 0U && count % 2U == 0U);
}

/* The data has the start of a type of picture that KiCad reads, in base 64. */
static bool check_image(CpObjectText image)
{
    static const char *const starts[] = {"iVBORw0KGgo", "/9j/", "R0lGOD", "Qk", "SUkq", "TU0A"};
    CpObjectWalk walk;
    CpObjectSpan span;
    bool known = false;
    if (!cp_object_child(image, CP_NAME_DATA, 0U, &span)) {
        return false;
    }
    CpObjectText data = cp_object_part(image, span);
    if (!cp_object_value(data, 0U, &span)) {
        return false;
    }
    CpObjectText first = unquoted(cp_object_part(data, span));
    for (size_t i = 0U; i < sizeof starts / sizeof starts[0]; ++i) {
        size_t len = 0U;
        while (starts[i][len] != '\0' && len < first.len && starts[i][len] == first.data[len]) {
            len++;
        }
        known = (bool)(known || starts[i][len] == '\0');
    }
    cp_object_init(&walk, data);
    for (size_t step = 0U; known && step <= data.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END) {
            return true;
        }
        CpObjectText token = {data.data + walk.token.start, walk.token.len};
        known = (bool)(event != CP_WALK_BAD
                       && (event != CP_WALK_VALUE || is_base_64(unquoted(token))));
    }
    return false;
}

static bool read_point(CpObjectText object, CpObjectName name, CpBoardPoint *point)
{
    CpObjectSpan x;
    CpObjectSpan y;
    return cp_object_child_value(object, name, 0U, &x) && cp_object_child_value(object, name, 1U, &y)
        && cp_object_length_parse(cp_object_part(object, x), &point->x)
        && cp_object_length_parse(cp_object_part(object, y), &point->y);
}

/* The middle point is near the real middle of the arc. A graphic arc also has the
 * direction that KiCad writes. */
static bool check_arc(CpObjectText arc, bool graphic)
{
    CpBoardPoint points[3];
    CpBoardPoint middle;
    if (!read_point(arc, CP_NAME_START, &points[0]) || !read_point(arc, CP_NAME_MID, &points[1])
        || !read_point(arc, CP_NAME_END, &points[2])) {
        return false;
    }
    /* Some KiCad libraries have full circles and arcs without a size. */
    if (points[0].x == points[2].x && points[0].y == points[2].y) {
        return true;
    }
    return cp_object_arc_middle(points, &middle)
        && middle.x == points[1].x && middle.y == points[1].y
        && (!graphic || cp_object_direction(points[0], points[1], points[2]) > 0);
}

/* KiCad removes a point that is equal to the point before it. */
static bool check_outline(CpObjectText outline)
{
    CpObjectWalk walk;
    CpBoardPoint points[2] = {{0, 0}, {0, 0}};
    size_t count = 0U;
    cp_object_init(&walk, outline);
    for (size_t step = 0U; step <= outline.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        CpObjectText token = {outline.data + walk.token.start, walk.token.len};
        if (event != CP_WALK_VALUE || walk.names[2] != CP_NAME_XY
            || !cp_object_length_parse(token, walk.index == 0U ? &points[1].x : &points[1].y)
            || walk.index == 0U) {
            continue;
        }
        if (count > 0U && !cp_object_outline_valid(points, 2U, false)) {
            return false;
        }
        points[0] = points[1];
        count++;
    }
    return true;
}

/* A box has two corners, or four points if its letters are at an angle between two
 * axes. KiCad stops with a memory error if such letters have two corners. */
static bool check_box(CpObjectText box)
{
    CpObjectSpan span;
    int64_t angle = 0;
    bool corners = cp_object_child(box, CP_NAME_START, 0U, &span);
    if (corners != cp_object_child(box, CP_NAME_END, 0U, &span)) {
        return false;
    }
    if (!corners || !cp_object_child_value(box, CP_NAME_ANGLE, 0U, &span)) {
        return true;
    }
    return cp_object_angle_parse(box.data + span.start, span.end - span.start, &angle)
        && angle % (CP_OBJECT_TURN / 4) == 0;
}

/* The rules between the lists of one object. */
static bool check_object(Checker *checker, const Frame *frame)
{
    static const size_t empty = 2U;
    CpObjectSpan span = {frame->start, checker->token.start + 1U};
    CpObjectText object = cp_object_part(checker->text, span);
    switch (frame->context) {
    case IN_PROPERTY:
        checker->fields++;
        return checker->fields <= (size_t)CP_OBJECT_MAX_FIELDS
            && cp_object_value(object, 0U, &span) && span.end - span.start > empty;
    case IN_OUTLINE:
        return check_outline(object);
    case IN_PAD:
        return check_pad(object);
    case IN_LINE:
    case IN_RECT:
    case IN_CIRCLE:
    case IN_POLY:
    case IN_CURVE:
        return check_line(object);
    case IN_ARC:
        return check_arc(object, true) && check_line(object);
    case IN_PART_LINE:
    case IN_PART_CURVE:
        return check_part_line(object, false);
    case IN_PART_RECT:
    case IN_PART_CIRCLE:
    case IN_PART_POLY:
        return check_part_line(object, true);
    case IN_PART_ARC:
        return check_arc(object, true) && check_part_line(object, false);
    case IN_PTS_ARC:
        return check_arc(object, false);
    case IN_BOX:
    case IN_CELL:
        return check_box(object);
    case IN_ZONE_FILL:
        return check_islands(object);
    case IN_DIMENSION:
        return check_dimension(checker, object);
    case IN_TABLE:
        return check_table(object);
    case IN_PADSTACK:
        return check_pad_stack(object);
    case IN_STACKUP:
        return check_stack(object);
    case IN_IMAGE:
        return check_image(object);
    case IN_ZONE:
        return cp_object_child(object, CP_NAME_KEEPOUT, 0U, &span)
            == cp_object_child(object, CP_NAME_PLACEMENT, 0U, &span);
    default:
        return true;
    }
}

static bool close_list(Checker *checker)
{
    const Frame *frame = &checker->frames[checker->depth - 1U];
    size_t first = first_rule(frame->context);
    size_t ones = 0U;
    bool needs_one = false;
    bool complete = has_values(checker, frame);
    for (size_t i = first; i < RULE_COUNT && rules[i].context == frame->context; ++i) {
        bool seen = (bool)((frame->seen >> (i - first) & 1U) != 0U);
        complete = (bool)(complete && (seen || (rules[i].times != NEED && rules[i].times != SOME)
                                     || frame->complete));
        needs_one = (bool)(needs_one || rules[i].times == ONE);
        ones += seen && rules[i].times == ONE ? 1U : 0U;
    }
    for (size_t i = 0U; i < sizeof point_counts / sizeof point_counts[0]; ++i) {
        complete = (bool)(complete && (frame->context != point_counts[i].context
                                       || (frame->points >= point_counts[i].least
                                           && frame->points <= point_counts[i].most)));
    }
    if (!complete || (needs_one && ones != 1U)) {
        return refuse(checker, "The list that ends here is not complete.");
    }
    if (!check_object(checker, frame)) {
        return refuse(checker, "The object that ends here is not possible in KiCad.");
    }
    checker->depth--;
    return true;
}

/* Go to the end of a list without rules. */
static bool skip_list(Checker *checker)
{
    size_t depth = 1U;
    for (size_t step = 0U; step <= checker->text.len && depth > 0U; ++step) {
        cp_board_lex_next(&checker->lexer, &checker->token);
        if (checker->token.kind == CP_BOARD_END || checker->token.kind == CP_BOARD_BAD) {
            return refuse(checker, "The text ends in a list.");
        }
        depth += checker->token.kind == CP_BOARD_OPEN ? 1U : 0U;
        depth -= checker->token.kind == CP_BOARD_CLOSE ? 1U : 0U;
    }
    return true;
}

static bool is_in_order(Frame *frame, size_t first, size_t rule)
{
    size_t place = rule;
    while (rules[rule].times == MANY && place > first && rules[place - 1U].times == MANY) {
        place--;
    }
    if (rules[rule].times == FREE) {
        return true;
    }
    bool ordered = (bool)(place >= frame->last);
    frame->last = place;
    return ordered;
}

static bool open_list(Checker *checker)
{
    Frame *frame = &checker->frames[checker->depth - 1U];
    size_t start = checker->token.start;
    cp_board_lex_next(&checker->lexer, &checker->token);
    /* A list without a name has texts, or is empty. */
    bool empty = (bool)(checker->token.kind == CP_BOARD_CLOSE);
    bool unnamed = (bool)(empty || checker->token.kind == CP_BOARD_STRING);
    CpObjectText name = {checker->text.data + checker->token.start,
                         unnamed ? 0U : checker->token.len};
    CpObjectSpan all = {0U, name.len};
    size_t first = first_rule(frame->context);
    size_t i = first;
    while (i < RULE_COUNT && rules[i].context == frame->context
           && !cp_object_is(name, all, rules[i].name)) {
        i++;
    }
    if (i >= RULE_COUNT || rules[i].context != frame->context) {
        return refuse(checker, "KiCad does not write a list with this name here.");
    }
    uint64_t bit = UINT64_C(1) << (i - first);
    if (rules[i].times < MANY && (frame->seen & bit) != 0U) {
        return refuse(checker, "This list is there two times.");
    }
    if (!is_in_order(frame, first, i)) {
        return refuse(checker, "KiCad writes this list before the list that is before it here.");
    }
    frame->seen |= bit;
    frame->lists = true;
    frame->points += rules[i].inner == IN_PTS_ARC ? 3U : 1U;
    if (rules[i].inner == IN_ANY) {
        return skip_list(checker);
    }
    if (checker->depth >= (size_t)MAX_NESTED) {
        return refuse(checker, "The lists are nested too deeply.");
    }
    Frame inner = {rules[i].inner, rules[i].values, start, false, false, false, 0U, 0U, 0U};
    checker->frames[checker->depth] = inner;
    checker->depth++;
    if (empty) {
        return close_list(checker);
    }
    return unnamed ? read_value(checker) : true;
}

bool cp_object_library_check(CpObjectText library, const CpObjectLayers *layers, CpError *error)
{
    Checker checker = {.text = library, .layers = layers, .error = error, .depth = 1U};
    Frame root = {IN_FOOTPRINT, "$", 0U, false, false, false, 0U, 0U, 0U};
    checker.frames[0] = root;
    cp_board_lex_init(&checker.lexer, library.data, library.len);
    cp_board_lex_next(&checker.lexer, &checker.token);
    bool valid = (bool)(checker.token.kind == CP_BOARD_OPEN);
    cp_board_lex_next(&checker.lexer, &checker.token);
    for (size_t step = 0U; step <= library.len && valid && checker.depth > 0U; ++step) {
        cp_board_lex_next(&checker.lexer, &checker.token);
        switch (checker.token.kind) {
        case CP_BOARD_OPEN:
            valid = open_list(&checker);
            break;
        case CP_BOARD_CLOSE:
            valid = close_list(&checker);
            break;
        case CP_BOARD_END:
        case CP_BOARD_BAD:
            return refuse(&checker, "The text ends in a list.");
        default:
            valid = read_value(&checker);
            break;
        }
    }
    if (!valid) {
        return false;
    }
    cp_board_lex_next(&checker.lexer, &checker.token);
    return checker.token.kind == CP_BOARD_END ? true
        : refuse(&checker, "The text has more than one footprint.");
}
