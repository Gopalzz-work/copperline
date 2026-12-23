#include "geom_board.h"
#include "geom_mesh.h"

/* The places where copper leaves a pad.
 *
 * A mesh with all shapes of the pad, a little larger than they are, gives the closed
 * lines around the pad. So copper on such a line is never copper of the pad, also where
 * two shapes of the pad cross. Each part of a line with copper is one contact, and each
 * contact gets positions with equal distances. The contact limits the width of a way that
 * starts there: the end of a track can touch only the edge. */

/* The distance from the pad to the line. A round edge in a mesh is up to
 * CP_GEOM_ROUND_ERROR_NM smaller than it is. */
enum {
    OUTSIDE_NM = 2 * CP_GEOM_ROUND_ERROR_NM,
    POSITIONS_MIN = 8,
    POSITIONS_MAX = 64,
    CONTACTS_MAX = 128,
    /* A contact through the first point of a line is two times in the list. */
    LIST_MAX = CONTACTS_MAX + 1,
    OPENINGS_MAX = LIST_MAX + 1,
    HALF_STEPS = 40
};

/* The length of a contact or of a gap is larger than this, in nanometres. */
static const double smallest = 4.0;

/* A closed line around the pad: from the corner first of its mesh through the corners
 * after it. */
typedef struct {
    const CpGeomMesh *pad;
    int32_t first;
    uint32_t count;
    double length;
} Line;

/* A part of the line, by the lengths from its first point. It can go through the first
 * point: start is then negative. */
typedef struct {
    double start;
    double end;
} Contact;

typedef struct {
    Contact list[LIST_MAX];
    uint32_t count;
    bool full;
} Contacts;

typedef struct {
    CpGeomMesh mesh; /* A copy, so that each search for a triangle starts near the last one. */
    const CpGeomShapes *shapes;
    CpGeomMesh pad;
    double width;
    Line line;
    double spacing;
    CpGeomPort *ports;
    uint32_t capacity;
    uint32_t count;
    uint32_t layer;
} Exits;

/* ---- The lines around the pad ------------------------------------------------- */

/* A shape without an area has no copper. */
static bool has_copper(const CpGeomShape *shape)
{
    return (bool)(shape->radius > 0
                  || (shape->filled && cp_geom_direction(shape->points, shape->count) != 0));
}

/* The mesh uses the free part of the memory, and gives it back at once. It is valid until
 * the next mesh starts. */
static CpGeomStatus draw_pad(const CpGeomShapes *shapes, CpGeomMemory *memory, CpGeomMesh *pad)
{
    const uint32_t vertices = memory->vertices_used;
    const uint32_t triangles = memory->triangles_used;
    CpGeomStatus status = cp_geom_mesh_begin(pad, memory);
    if (status != CP_GEOM_OK) {
        return status;
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < shapes->shape_count; ++i) {
        CpGeomShape larger = shapes->shapes[i];
        if (has_copper(&larger)) {
            larger.radius += (int32_t)OUTSIDE_NM;
            status = cp_geom_mesh_add(pad, &larger);
        }
    }
    status = cp_geom_mesh_finish(pad);
    memory->vertices_used = vertices;
    memory->triangles_used = triangles;
    return status;
}

/* The side of the line that starts at a corner. */
static CpGeomSide side_at(const CpGeomMesh *pad, int32_t corner)
{
    const CpGeomSide side = {
        pad->vertices[corner].at, pad->vertices[pad->vertices[corner].after].at};
    return side;
}

/* The line through a corner. Mark its corners. */
static Line line_from(const CpGeomMesh *pad, int32_t first)
{
    Line line = {pad, first, 0U, 0.0};
    int32_t corner = first;
    while (line.count < pad->vertex_count && pad->vertices[corner].back != CP_GEOM_MANY) {
        pad->vertices[corner].back = CP_GEOM_MANY;
        line.length += cp_geom_span(side_at(pad, corner));
        line.count++;
        corner = pad->vertices[corner].after;
    }
    return line;
}

/* The width of a long pad: for a rectangle, the area divided by half of the length of its
 * edge is not larger than its width. No corner has a mark then. */
static double width_of(const CpGeomMesh *pad)
{
    double length = 0.0;
    for (uint32_t i = 0U; i < pad->vertex_count; ++i) {
        pad->vertices[i].back = CP_GEOM_NONE;
        length += pad->vertices[i].after >= 0 ? cp_geom_span(side_at(pad, (int32_t)i)) : 0.0;
    }
    return length > 0.0 ? 2.0 * (double)pad->area / length : 0.0;
}

/* The point at a length from the first point. */
static CpBoardPoint point_on(const Line *line, double length)
{
    double left = length < 0.0 ? length + line->length : length;
    int32_t corner = line->first;
    left = left > line->length ? left - line->length : left;
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpGeomSide side = side_at(line->pad, corner);
        const double size = cp_geom_span(side);
        if (left < size) {
            return cp_geom_at(side, left / size);
        }
        left -= size;
        corner = line->pad->vertices[corner].after;
    }
    return line->pad->vertices[line->first].at;
}

/* ---- Contacts ----------------------------------------------------------------- */

static double distance_to(CpBoardPoint from, CpBoardPoint to)
{
    const CpGeomSide side = {from, to};
    return cp_geom_span(side);
}

/* The ends of an opening are rounded, so an opening through several sides can have very
 * small parts with copper between them. */
static void drop_small(Contacts *contacts)
{
    if (contacts->count > 0U) {
        const Contact last = contacts->list[contacts->count - 1U];
        contacts->count -= last.end - last.start <= smallest ? 1U : 0U;
    }
}

static void add_contact(Contacts *contacts, double start, double end)
{
    Contact *last = &contacts->list[contacts->count > 0U ? contacts->count - 1U : 0U];
    if (contacts->count > 0U && start <= last->end + smallest) {
        last->end = end;
        return;
    }
    drop_small(contacts);
    if (contacts->count < (uint32_t)LIST_MAX) {
        const Contact next = {start, end};
        contacts->list[contacts->count] = next;
        contacts->count++;
    } else {
        contacts->full = true;
    }
}

/* The parts of one side with copper. before is the length of the line before it. */
static CpGeomStatus cover_side(Exits *exits, CpGeomSide side, double before, Contacts *contacts)
{
    CpGeomOpening openings[OPENINGS_MAX] = {{{0, 0}, {0, 0}, 0, 0}};
    CpGeomCover cover = {.openings = openings, .capacity = (uint32_t)OPENINGS_MAX};
    const CpBoardPoint points[2] = {side.from, side.to};
    double low = 0.0;
    exits->mesh.last = cp_geom_tri_find(&exits->mesh, side.from);
    const CpGeomStatus status = cp_geom_cover(&exits->mesh, points, 2U, &cover);
    if (status != CP_GEOM_OK) {
        return status == CP_GEOM_CUT ? CP_GEOM_FULL : status;
    }
    for (uint32_t i = 0U; i < cover.count; ++i) {
        const double start = distance_to(side.from, openings[i].from);
        if (start > low) {
            add_contact(contacts, before + low, before + start);
        }
        low = start + (double)openings[i].length;
    }
    if (cp_geom_span(side) > low) {
        add_contact(contacts, before + low, before + cp_geom_span(side));
    }
    return contacts->full ? CP_GEOM_FULL : CP_GEOM_OK;
}

static CpGeomStatus find_contacts(Exits *exits, Contacts *contacts)
{
    const Line *line = &exits->line;
    CpGeomStatus status = CP_GEOM_OK;
    int32_t corner = line->first;
    double before = 0.0;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < line->count; ++i) {
        const CpGeomSide side = side_at(line->pad, corner);
        status = cover_side(exits, side, before, contacts);
        before += cp_geom_span(side);
        corner = line->pad->vertices[corner].after;
    }
    if (contacts->count > 1U && contacts->list[0].start <= smallest
        && contacts->list[contacts->count - 1U].end >= line->length - smallest) {
        contacts->count--;
        contacts->list[0].start = contacts->list[contacts->count].start - line->length;
    }
    drop_small(contacts);
    return status == CP_GEOM_OK && contacts->count > (uint32_t)CONTACTS_MAX ? CP_GEOM_FULL
                                                                            : status;
}

/* The largest distance from one end of the contact to a point of it. For a track this
 * is not less than its width. 0 is a contact all around the pad. */
static int32_t contact_width(const Line *line, Contact contact)
{
    const CpBoardPoint start = point_on(line, contact.start);
    const CpBoardPoint end = point_on(line, contact.end);
    double width = distance_to(start, end);
    double before = 0.0;
    int32_t corner = line->first;
    if (contact.end - contact.start >= line->length - smallest) {
        return 0;
    }
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpGeomSide side = side_at(line->pad, corner);
        const double other = before - line->length;
        if ((before > contact.start && before < contact.end)
            || (other > contact.start && other < contact.end)) {
            width = fmax(width, fmax(distance_to(start, side.from), distance_to(side.from, end)));
        }
        before += cp_geom_span(side);
        corner = line->pad->vertices[corner].after;
    }
    return (int32_t)cp_geom_round(fmin(fmax(width, 1.0), (double)INT32_MAX));
}

/* ---- Positions ---------------------------------------------------------------- */

/* The point of the pad that is nearest. */
static CpBoardPoint nearest_in_pad(const CpGeomShapes *shapes, CpBoardPoint point)
{
    const CpGeomShape one = {&point, 1U, 0, false};
    CpBoardPoint nearest = point;
    int64_t best = INT64_MAX;
    for (uint32_t i = 0U; i < shapes->shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (has_copper(&shapes->shapes[i])
            && cp_geom_distance(&one, &shapes->shapes[i], &gap) == CP_GEOM_OK
            && gap.distance < best) {
            best = gap.distance;
            nearest = gap.to;
        }
    }
    return nearest;
}

/* The copper goes on to the edge of the pad. It can also be beside the pad with a very
 * small gap. */
static bool touches_pad(const Exits *exits, CpBoardPoint point)
{
    CpGeomCover cover = {.capacity = 0U};
    const CpBoardPoint points[2] = {point, nearest_in_pad(exits->shapes, point)};
    const CpGeomStatus status = cp_geom_cover(&exits->mesh, points, 2U, &cover);
    return (bool)((status == CP_GEOM_OK || status == CP_GEOM_CUT)
                  && cover.open_length <= (int64_t)CP_GEOM_GRID_ERROR_NM);
}

/* Divide the contact in count equal parts, with a position in the middle of each one that
 * touches the pad. touching gets the first and the last of them. */
static CpGeomStatus add_positions(Exits *exits, Contact contact, uint32_t count,
                                  Contact *touching)
{
    const double length = contact.end - contact.start;
    const uint32_t before = exits->count;
    for (uint32_t i = 0U; i < count; ++i) {
        const double at = contact.start + length * ((double)i + 0.5) / (double)count;
        const CpGeomPort port = {point_on(&exits->line, at), exits->layer, 0};
        if (!touches_pad(exits, port.at)) {
            continue;
        }
        if (exits->count >= exits->capacity) {
            return CP_GEOM_FULL;
        }
        touching->start = exits->count == before ? at : touching->start;
        touching->end = at;
        exits->ports[exits->count] = port;
        exits->count++;
    }
    return CP_GEOM_OK;
}

/* The place between a touching position and the end of the contact where the other copper
 * does not touch the pad any more. */
static double end_of_touch(const Exits *exits, double touching, double end)
{
    double good = touching;
    double bad = end;
    if (touches_pad(exits, point_on(&exits->line, end))) {
        return end;
    }
    for (int i = 0; i < HALF_STEPS && fabs(bad - good) > 1.0; ++i) {
        const double middle = 0.5 * (good + bad);
        if (touches_pad(exits, point_on(&exits->line, middle))) {
            good = middle;
        } else {
            bad = middle;
        }
    }
    return good;
}

/* The other copper can go away from the pad at a very small angle. So look a second time
 * with more positions when no one touches the pad. Only the part that touches it has a
 * width. */
static CpGeomStatus add_contact_exits(Exits *exits, Contact contact)
{
    const uint32_t before = exits->count;
    const uint32_t count =
        (uint32_t)fmax(1.0, ceil((contact.end - contact.start) / exits->spacing));
    Contact touching = contact;
    CpGeomStatus status = add_positions(exits, contact, count, &touching);
    if (status == CP_GEOM_OK && exits->count == before) {
        status = add_positions(exits, contact, (uint32_t)POSITIONS_MAX, &touching);
    }
    if (status == CP_GEOM_OK && exits->count > before) {
        const Contact part = {end_of_touch(exits, touching.start, contact.start),
                              end_of_touch(exits, touching.end, contact.end)};
        const int32_t width = contact_width(&exits->line, part);
        for (uint32_t i = before; i < exits->count; ++i) {
            exits->ports[i].width = width;
        }
    }
    return status;
}

static CpGeomStatus go_around(Exits *exits)
{
    Contacts contacts = {.count = 0U, .full = false};
    const double length = exits->line.length;
    const double wanted = fmax((double)POSITIONS_MIN, length / fmax(exits->width, 1.0));
    exits->spacing = length / ceil(fmin(wanted, (double)POSITIONS_MAX));
    CpGeomStatus status = find_contacts(exits, &contacts);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < contacts.count; ++i) {
        status = add_contact_exits(exits, contacts.list[i]);
    }
    return status;
}

/* The exits on the layer of the mesh. */
static CpGeomStatus add_exits(Exits *exits)
{
    CpGeomStatus status = exits->mesh.status;
    if (status == CP_GEOM_OK) {
        status = draw_pad(exits->shapes, exits->mesh.memory, &exits->pad);
    }
    exits->width = status == CP_GEOM_OK ? width_of(&exits->pad) : 0.0;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < exits->pad.vertex_count; ++i) {
        const CpGeomVertex *corner = &exits->pad.vertices[i];
        if (corner->after >= 0 && corner->back != CP_GEOM_MANY) {
            exits->line = line_from(&exits->pad, (int32_t)i);
            status = go_around(exits);
        }
    }
    return status;
}

CpGeomStatus cp_geom_board_exits(const CpBoardIndex *index, CpBoardRef ref,
                                 const CpGeomMesh *meshes, CpGeomShapes *list,
                                 CpGeomPort *ports, uint32_t capacity, uint32_t *count)
{
    CpGeomStatus status = cp_geom_board_ports(index, ref, list, ports, capacity, count);
    const uint32_t middles = *count;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < middles; ++i) {
        const uint32_t layer = ports[i].layer;
        cp_geom_shapes_clear(list);
        status = cp_geom_board_shapes(index, ref, (CpBoardLayer)layer, list);
        if (status == CP_GEOM_OK) {
            Exits exits = {.mesh = meshes[layer], .shapes = list, .ports = ports,
                           .capacity = capacity, .count = *count, .layer = layer};
            status = add_exits(&exits);
            *count = exits.count;
        }
    }
    return status;
}
