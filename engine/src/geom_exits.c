#include "geom_board.h"
#include "geom_mesh.h"

/* The places where copper leaves a pad.
 *
 * A closed line goes around each shape of the pad, a little outside its edge. Copper
 * on this line is not copper of the pad. Each part of the line with copper is one
 * contact, and each contact gets positions with equal distances. The contact limits
 * the width of a way that starts there: the end of a track can touch only the edge. */

static const double pi = 3.14159265358979323846;
/* The mesh of a round pad is up to CP_GEOM_ROUND_ERROR_NM smaller than the pad. */
static const double outside = 2.0 * (double)CP_GEOM_ROUND_ERROR_NM;
/* The length of a contact or of a gap is larger than this, in nanometres. */
static const double smallest = 4.0;

enum {
    POSITIONS_MIN = 8,
    POSITIONS_MAX = 64,
    CONTACTS_MAX = 128,
    OPENINGS_MAX = 128,
    HALF_STEPS = 40
};

/* The edge of a shape: a closed line of points, and all around it the distance
 * out. A track goes forward and back. */
typedef struct {
    const CpBoardPoint *points;
    uint32_t count;
    bool backwards;
    double out;
} Edge;

typedef struct {
    double x;
    double y;
} Vector;

/* The line around a shape, with the distance out from its edge. The last point is
 * connected to the first one. */
typedef struct {
    CpBoardPoint *points;
    uint32_t capacity;
    uint32_t count;
    double out;
    double length;
} Line;

/* A part of the line, by the lengths from its first point. It can go through the first
 * point: start is then negative. */
typedef struct {
    double start;
    double end;
} Contact;

typedef struct {
    Contact list[CONTACTS_MAX];
    uint32_t count;
    bool full;
} Contacts;

typedef struct {
    CpGeomMesh mesh; /* A copy, so that each search for a triangle starts near the last one. */
    const CpGeomShapes *pad;
    Line line;
    double spacing;
    CpGeomPort *ports;
    uint32_t capacity;
    uint32_t count;
    uint32_t layer;
} Exits;

static CpGeomSide side_at(const Edge *edge, uint32_t index)
{
    const uint32_t count = edge->count > 0U ? edge->count : 1U;
    const uint32_t first = index % count;
    const uint32_t second = (index + 1U) % count;
    const uint32_t last = count - 1U;
    const CpGeomSide side = {
        edge->points[edge->backwards ? last - first : first],
        edge->points[edge->backwards ? last - second : second]};
    return side;
}

/* The direction out of the shape, with the length 1. The side has a length. */
static Vector normal_of(CpGeomSide side)
{
    const double size = cp_geom_span(side);
    const Vector normal = {
        ((double)side.to.y - (double)side.from.y) / size,
        ((double)side.from.x - (double)side.to.x) / size};
    return normal;
}

/* The angle between two sides of the edge. It is 0 where the edge bends to the inside. */
static double bend_between(Vector first, Vector second)
{
    const double turn = first.x * second.y - first.y * second.x;
    const double same = first.x * second.x + first.y * second.y;
    return same < 0.0 && fabs(turn) < 1e-9 ? pi : fmax(atan2(turn, same), 0.0);
}

static CpBoardPoint point_out(CpBoardPoint from, Vector way, double distance)
{
    const CpBoardPoint point = {
        (int32_t)cp_geom_round((double)from.x + way.x * distance),
        (int32_t)cp_geom_round((double)from.y + way.y * distance)};
    return point;
}

/* ---- The line around a shape -------------------------------------------------- */

static bool add_point(Line *line, CpBoardPoint point)
{
    if (line->count >= line->capacity) {
        return false;
    }
    line->points[line->count] = point;
    line->count++;
    return true;
}

/* A part of a circle around a point, from the direction way. */
static bool add_arc(Line *line, CpBoardPoint middle, Vector way, double angle)
{
    const double sides = (double)cp_geom_round_sides(line->out);
    const uint32_t steps = (uint32_t)ceil(sides * angle / (2.0 * pi));
    bool done = true;
    for (uint32_t i = 1U; done && i <= steps; ++i) {
        const double turn = angle * (double)i / (double)steps;
        const Vector next = {
            way.x * cos(turn) - way.y * sin(turn), way.x * sin(turn) + way.y * cos(turn)};
        done = add_point(line, point_out(middle, next, line->out));
    }
    return done;
}

/* The outline of a pad can have the same point two times. A side without a length has
 * no direction, so the line does not use it. */
static bool draw_line(Line *line, const Edge *edge)
{
    const Vector right = {1.0, 0.0};
    Vector before = right;
    line->count = 0U;
    line->out = edge->out;
    bool done = edge->count > 1U || add_arc(line, edge->points[0], right, 2.0 * pi);
    for (uint32_t i = 0U; i < edge->count; ++i) {
        const CpGeomSide side = side_at(edge, i);
        before = cp_geom_is_point(side) ? before : normal_of(side);
    }
    for (uint32_t i = 0U; done && i < edge->count; ++i) {
        const CpGeomSide side = side_at(edge, i);
        if (!cp_geom_is_point(side)) {
            const Vector normal = normal_of(side);
            const double angle = bend_between(before, normal);
            done = add_arc(line, side.from, before, angle)
                && add_point(line, point_out(side.from, normal, line->out))
                && add_point(line, point_out(side.to, normal, line->out));
            before = normal;
        }
    }
    line->length = 0.0;
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpGeomSide side = {line->points[i], line->points[(i + 1U) % line->count]};
        line->length += cp_geom_span(side);
    }
    return done;
}

/* The point at a length from the first point. */
static CpBoardPoint point_on(const Line *line, double length)
{
    double left = length < 0.0 ? length + line->length : length;
    left = left > line->length ? left - line->length : left;
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpGeomSide side = {line->points[i], line->points[(i + 1U) % line->count]};
        const double size = cp_geom_span(side);
        if (left < size) {
            return cp_geom_at(side, left / size);
        }
        left -= size;
    }
    return line->points[0];
}

/* ---- Contacts ----------------------------------------------------------------- */

static double distance_to(CpBoardPoint from, CpBoardPoint to)
{
    const CpGeomSide side = {from, to};
    return cp_geom_span(side);
}

/* The ends of an opening are rounded, so an opening through several sides can have very
 * small parts with copper between them. The next contact replaces such a part. */
static void add_contact(Contacts *contacts, double start, double end)
{
    Contact *last = &contacts->list[contacts->count > 0U ? contacts->count - 1U : 0U];
    if (contacts->count > 0U && start <= last->end + smallest) {
        last->end = end;
        return;
    }
    if (contacts->count > 0U && last->end - last->start <= smallest) {
        contacts->count--;
    }
    if (contacts->count < (uint32_t)CONTACTS_MAX) {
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
    double before = 0.0;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < line->count; ++i) {
        const CpGeomSide side = {line->points[i], line->points[(i + 1U) % line->count]};
        if (!cp_geom_is_point(side)) {
            status = cover_side(exits, side, before, contacts);
            before += cp_geom_span(side);
        }
    }
    if (contacts->count > 1U && contacts->list[0].start <= smallest
        && contacts->list[contacts->count - 1U].end >= line->length - smallest) {
        contacts->count--;
        contacts->list[0].start = contacts->list[contacts->count].start - line->length;
    }
    return status;
}

/* The largest distance from one end of the contact to a point of it. For a track this
 * is not less than its width. 0 is a contact all around the shape. */
static int32_t contact_width(const Line *line, Contact contact)
{
    const CpBoardPoint start = point_on(line, contact.start);
    const CpBoardPoint end = point_on(line, contact.end);
    double width = distance_to(start, end);
    double before = 0.0;
    if (contact.end - contact.start >= line->length - smallest) {
        return 0;
    }
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpBoardPoint point = line->points[i];
        const double other = before - line->length;
        if ((before > contact.start && before < contact.end)
            || (other > contact.start && other < contact.end)) {
            width = fmax(width, fmax(distance_to(start, point), distance_to(point, end)));
        }
        before += distance_to(point, line->points[(i + 1U) % line->count]);
    }
    return (int32_t)cp_geom_round(fmax(width, 1.0));
}

/* ---- Positions ---------------------------------------------------------------- */

/* The point of the pad that is nearest. The distance is 0 for a point in the pad. */
static int64_t nearest_in_pad(const CpGeomShapes *pad, CpBoardPoint point, CpBoardPoint *nearest)
{
    const CpGeomShape one = {&point, 1U, 0, false};
    int64_t best = INT64_MAX;
    for (uint32_t i = 0U; i < pad->shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (cp_geom_distance(&one, &pad->shapes[i], &gap) == CP_GEOM_OK && gap.distance < best) {
            best = gap.distance;
            *nearest = gap.to;
        }
    }
    return best;
}

static bool is_in_pad(const Exits *exits, double length)
{
    CpBoardPoint nearest = {0, 0};
    return (bool)(nearest_in_pad(exits->pad, point_on(&exits->line, length), &nearest) == 0);
}

/* The copper goes on to the edge of the pad. It can also be beside the pad with a very
 * small gap. */
static bool touches_pad(const Exits *exits, CpBoardPoint point)
{
    CpBoardPoint nearest = point;
    CpGeomCover cover = {.capacity = 0U};
    (void)nearest_in_pad(exits->pad, point, &nearest);
    const CpBoardPoint points[2] = {point, nearest};
    const CpGeomStatus status = cp_geom_cover(&exits->mesh, points, 2U, &cover);
    return (bool)((status == CP_GEOM_OK || status == CP_GEOM_CUT)
                  && cover.open_length <= (int64_t)CP_GEOM_GRID_ERROR_NM);
}

static CpGeomStatus add_positions(Exits *exits, Contact contact)
{
    const double length = contact.end - contact.start;
    const uint32_t count = (uint32_t)fmax(1.0, ceil(length / exits->spacing));
    const int32_t width = contact_width(&exits->line, contact);
    for (uint32_t i = 0U; i < count; ++i) {
        const double at = contact.start + length * ((double)i + 0.5) / (double)count;
        const CpGeomPort port = {point_on(&exits->line, at), exits->layer, width};
        if (is_in_pad(exits, at) || !touches_pad(exits, port.at)) {
            continue;
        }
        if (exits->count >= exits->capacity) {
            return CP_GEOM_FULL;
        }
        exits->ports[exits->count] = port;
        exits->count++;
    }
    return CP_GEOM_OK;
}

/* The place between two lengths where the line goes into another shape of the pad, or
 * out of it. */
static double border_of_pad(const Exits *exits, double low, double high)
{
    const bool first = is_in_pad(exits, low);
    for (int i = 0; i < HALF_STEPS && high - low > 1.0; ++i) {
        const double middle = 0.5 * (low + high);
        if (is_in_pad(exits, middle) == first) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return first ? high : low;
}

/* The line around one shape can go through another shape of the pad. This part is no
 * contact. */
static CpGeomStatus divide_contact(Exits *exits, Contact contact)
{
    const double length = contact.end - contact.start;
    const uint32_t count = (uint32_t)fmax(1.0, ceil(length / exits->spacing));
    CpGeomStatus status = CP_GEOM_OK;
    double start = contact.start;
    double last = start;
    bool in_pad = is_in_pad(exits, last);
    for (uint32_t i = 1U; status == CP_GEOM_OK && i <= count; ++i) {
        const double next = contact.start + length * (double)i / (double)count;
        const bool next_in_pad = is_in_pad(exits, next);
        if (next_in_pad != in_pad) {
            const double border = border_of_pad(exits, last, next);
            const Contact part = {start, border};
            status = in_pad ? CP_GEOM_OK : add_positions(exits, part);
            start = border;
        }
        in_pad = next_in_pad;
        last = next;
    }
    const Contact rest = {start, contact.end};
    return status != CP_GEOM_OK || in_pad ? status : add_positions(exits, rest);
}

/* Go around one edge. For a rectangle, the area divided by half of the length of
 * the edge is not larger than its width. */
static CpGeomStatus go_around(Exits *exits, const Edge *edge)
{
    Contacts contacts = {.count = 0U, .full = false};
    double area = pi * edge->out * edge->out;
    for (uint32_t i = 0U; edge->count > 1U && i < edge->count; ++i) {
        const CpGeomSide side = side_at(edge, i);
        area += cp_geom_span(side) * edge->out
            + 0.5 * (double)cp_geom_side_of((CpGeomSide){edge->points[0], side.from}, side.to);
    }
    if (!draw_line(&exits->line, edge)) {
        return CP_GEOM_FULL;
    }
    const double length = exits->line.length;
    const double wanted = fmax((double)POSITIONS_MIN, 0.5 * length * length / area);
    exits->spacing = length / ceil(fmin(wanted, (double)POSITIONS_MAX));
    CpGeomStatus status = find_contacts(exits, &contacts);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < contacts.count; ++i) {
        status = divide_contact(exits, contacts.list[i]);
    }
    return status;
}

static CpGeomStatus add_exits(Exits *exits, const CpGeomShape *shape)
{
    const double out = (double)shape->radius + outside;
    if (shape->filled) {
        const Edge edge = {
            shape->points, shape->count,
            cp_geom_direction(shape->points, shape->count) < 0, out};
        return go_around(exits, &edge);
    }
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < cp_geom_side_count(shape); ++i) {
        const CpGeomSide side = cp_geom_shape_side(shape, i);
        const CpBoardPoint points[2] = {side.from, side.to};
        const Edge edge = {points, cp_geom_is_point(side) ? 1U : 2U, false, out};
        status = go_around(exits, &edge);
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
        /* The line uses the free points of the list. */
        const Line line = {
            list->points + list->point_count, list->point_capacity - list->point_count, 0U, 0.0,
            0.0};
        Exits exits = {meshes[layer], list, line, 0.0, ports, capacity, *count, layer};
        for (uint32_t j = 0U; status == CP_GEOM_OK && j < list->shape_count; ++j) {
            status = add_exits(&exits, &list->shapes[j]);
        }
        *count = exits.count;
    }
    return status;
}
