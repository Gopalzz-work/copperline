#ifndef COPPERLINE_SCHEM_LAYOUT_PARTS_H
#define COPPERLINE_SCHEM_LAYOUT_PARTS_H

#include "schem_layout.h"

/* What the layout styles share. Each style has its own file and one function
 * here, and cp_layout_sheet calls it. The writer does not use this header. */
enum {
    CP_LAYOUT_PAPERS = 5,
    CP_LAYOUT_GRID = 1270000,
    CP_LAYOUT_PITCH = 2540000,
    CP_LAYOUT_TEXT_SIZE = 1270000
};

/* The text below the title of each overview. A layout change finds an overview
 * by this text. */
extern const char cp_layout_overview_legend[];

/* Styles. */
bool cp_layout_simple(const CpSchematic *design, size_t sheet,
                      CpLayout *layout, CpSchemError *error);
bool cp_layout_detail(const CpSchematic *design, size_t sheet,
                      CpLayout *layout, CpSchemError *error);
/* A sheet with child sheets as functional blocks. See schem_overview.h. */
bool cp_layout_overview(const CpSchematic *design, size_t sheet,
                        CpLayout *layout, CpSchemError *error);
/* Append the components and the power flags of a sheet below top on the paper of
 * the layout. bottom is the first free place below them, and it can be below
 * the page: false without an error means that a component is too wide for the
 * page. For a style that places the other elements itself. */
bool cp_layout_parts(const CpSchematic *design, size_t sheet, CpLayout *layout,
                     int64_t top, int64_t *bottom, CpSchemError *error);

/* Remove all elements and select a paper: 0 is A4 and 4 is A0. This also sets
 * the regions. */
void cp_layout_start(CpLayout *layout, size_t paper);
/* Select a paper and its regions, and keep the elements. */
void cp_layout_set_paper(CpLayout *layout, size_t paper);
/* The width of one line of text at the usual size. */
int64_t cp_layout_text_width(const char *text);
/* The width of the longest reference of a component: each instance of the sheet
 * has its own one, and a unit adds a letter. */
int64_t cp_layout_reference_width(const CpSchematic *design, size_t sheet,
                                  size_t component);
/* The width of the wider field, the reference or the value. */
int64_t cp_layout_field_width(const CpSchematic *design, size_t sheet,
                              size_t component);

/* Append one element. False without space for it. */
bool cp_layout_add_item(CpLayout *layout, const CpLayoutItem *item,
                        size_t *index);
bool cp_layout_add_wire(CpLayout *layout, const CpLayoutWire *wire);
bool cp_layout_add_junction(CpLayout *layout, const CpLayoutPoint *point);
bool cp_layout_add_no_connect(CpLayout *layout, const CpLayoutPoint *point);
bool cp_layout_add_label(CpLayout *layout, const CpLayoutLabel *label);
bool cp_layout_add_sheet_pin(CpLayout *layout, const CpLayoutSheetPin *pin);
bool cp_layout_add_text(CpLayout *layout, const CpLayoutText *text);

/* The elements between two marks are one part of the drawing. */
typedef struct {
    size_t item;
    size_t wire;
    size_t junction;
    size_t no_connect;
    size_t label;
    size_t sheet_pin;
} CpLayoutMark;

CpLayoutMark cp_layout_mark(const CpLayout *layout);
void cp_layout_shift(CpLayout *layout, const CpLayoutMark *from,
                     const CpLayoutMark *to, int64_t dx, int64_t dy);
/* Append one item with the short wires, labels and fields of the simple style,
 * at the origin. item gives the kind, the index and the unit. area is the space
 * that it needs. */
bool cp_layout_cell(const CpSchematic *design, size_t sheet, CpLayout *layout,
                    const CpLayoutItem *item, CpSchemBox *area,
                    CpSchemError *error);

/* The local net of the pin of an element, or CP_SCHEM_NONE for an open pin. */
int cp_layout_owner_net(const CpSchematic *design, size_t sheet,
                        const CpLayout *layout, const CpLayoutOwner *owner);
/* The area on the sheet of the body and the pins of an item. */
CpSchemBox cp_layout_item_box(const CpSchematic *design, const CpLayoutItem *item);
/* The body alone. right is below left for a symbol without graphics. */
CpSchemBox cp_layout_body_box(const CpSchematic *design, const CpLayoutItem *item);
CpSchemBox cp_layout_label_box(const CpSchematic *design,
                               const CpLayoutLabel *label);
CpSchemBox cp_layout_text_box(const CpLayoutText *text);

/* Compare the finished layout with the rules of the approved style. The style
 * detail calls this as its last step, and each new style must do so too. The
 * refusal names the object:
 *   layout_off_page  an element is outside the page or in the title block
 *   layout_overlap   two bodies or texts overlap, or a wire goes through one
 *   layout_contact   elements of two nets touch, a wire touches an open pin, or
 *                    three wires meet without a junction
 *   layout_wire      a wire has no length, or it is not flat or upright
 *   layout_name      a wire at a pin of a component has no name
 *   layout_crossing  a crossing is less than one grid step from the end of a
 *                    wire, a pin, a label or a junction, or four wires of one
 *                    net meet at one point */
bool cp_layout_check(const CpSchematic *design, size_t sheet,
                     const CpLayout *layout, CpSchemError *error);

/* The same rules for a drawing in work: a wire can be without a name. */
bool cp_layout_places(const CpSchematic *design, size_t sheet,
                      const CpLayout *layout, CpSchemError *error);
/* A stricter rule for a style that searches for its places: the body of each item
 * from this one has a free space of one grid step to the bodies before it, and
 * no wire is on the body or on its edge. */
bool cp_layout_clear(const CpSchematic *design, const CpLayout *layout,
                     size_t from);

/* The areas and the pins that this check compares with the wires, for a router.
 * bodies is true for the body of a symbol or a sheet. labels is the index of the
 * first label: the areas of all labels come one after the other. */
enum { CP_LAYOUT_MAX_AREAS = 16384, CP_LAYOUT_MAX_PINS = 65536 };

typedef struct {
    CpSchemBox areas[CP_LAYOUT_MAX_AREAS];
    bool bodies[CP_LAYOUT_MAX_AREAS];
    size_t area_count;
    size_t labels;
    CpLayoutPoint pins[CP_LAYOUT_MAX_PINS];
    size_t pin_count;
} CpLayoutObstacles;

bool cp_layout_obstacles(const CpSchematic *design, size_t sheet,
                         const CpLayout *layout, CpLayoutObstacles *out);

#endif
