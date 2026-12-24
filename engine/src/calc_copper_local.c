#include "calc_copper_local.h"

#include <math.h>

enum {
    ROWS = 32,          /* The frame has this many rows and columns of small squares. */
    MOST_LINES = 256,   /* A frame with more lines is too fine. */
    MOST_PIECES = 64,   /* The same for pieces between the lines of a polygon. */
    MOST_SWEEPS = ROWS * ROWS / 2,
    NEAR_ROWS = 2       /* The width of a drawn edge in small squares. */
};

/* Copper of the width 2.12 s + 2.83 e at any angle has a path of squares of the size s with a
 * common side that are fully in the copper, if e is the edge tolerance: a square is only copper
 * if one that is larger by e on each side is. Copper that is not wider than this is narrow. The
 * other part is for shapes that overlap only a little. */
static const double width_sizes = 2.2;
static const double width_edges = 3.4;
/* From the middle of a small square to its corner. */
static const double half_diagonal = 0.70710678118654757;

/* One bit for each small square. */
typedef struct {
    uint32_t row[ROWS];
} Bits;

typedef struct {
    double x; /* The middle of the first small square. */
    double y;
    double step;
    double edge;
    uint32_t line[MOST_LINES]; /* The numbers of the entries. */
    uint32_t lines;
} Frame;

/* A line with round ends. The edge of a polygon has no width. */
typedef struct {
    double x[2];
    double y[2];
    double radius;
} Line;

/* The small squares that are surely copper, those that can be copper, and the contacts. */
typedef struct {
    Bits sure;
    Bits all;
    Bits contact;
} Picture;

/* The distance from each small square to the nearest edge of a shape, and the ones whose
 * middle is in the shape. */
typedef struct {
    double away[ROWS][ROWS];
    Bits inside;
} Field;

/* The parts of a frame: the drawn edges in the middle square or not farther from it than the
 * tolerance, everything that is not farther from them than the width of narrow copper, and the
 * edge of this area. */
typedef struct {
    Bits drawn;
    Bits area;
    Bits ring;
} Zones;

static const CpCopperShape *shape_of(const CpSheetProblem *problem, uint32_t index)
{
    const uint32_t count = problem->drawing.shape_count;
    return index < count ? &problem->drawing.shapes[index]
                         : &problem->contacts[index - count].area;
}

static bool in_layer(const CpSheetProblem *problem, uint32_t index, uint32_t layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t count = problem->drawing.shape_count;
    if (index < count) {
        return (bool)(problem->drawing.shapes[index].layer == layer);
    }
    return (bool)(problem->contacts[index - count].top <= layer
                  && problem->contacts[index - count].bottom >= layer);
}

static Line line_of(const CpSheetProblem *problem, CpLocalEntry entry)
{
    const CpCopperShape *shape = shape_of(problem, entry.shape);
    CpBoardPoint a = shape->start;
    CpBoardPoint b = shape->form == CP_COPPER_TRACK ? shape->end : shape->start;
    double radius = 0.5 * (double)shape->width;
    if (shape->form == CP_COPPER_POLYGON) {
        const uint32_t next = entry.edge + 1U < shape->point_count ? entry.edge + 1U : 0U;
        a = problem->drawing.points[shape->first_point + entry.edge];
        b = problem->drawing.points[shape->first_point + next];
        radius = 0.0;
    }
    const Line line = {{(double)a.x, (double)b.x}, {(double)a.y, (double)b.y}, radius};
    return line;
}

static uint32_t band_of(const CpLocalIndex *index, double y)
{
    const double band = floor((y - index->low) / index->height);
    return (uint32_t)fmin(fmax(band, 0.0), (double)index->band_count - 1.0);
}

/* Call it two times: first to count the entries of each band, then to write them. */
static uint64_t add_shape(CpSheetWork *work, const CpSheetProblem *problem, uint32_t shape, // NOLINT(bugprone-easily-swappable-parameters)
                          bool put)
{
    CpLocalIndex *index = &work->local;
    const CpCopperShape *from = shape_of(problem, shape);
    const bool polygon = (bool)(from->form == CP_COPPER_POLYGON);
    const uint32_t count = polygon ? from->point_count : 1U;
    uint64_t added = 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        CpLocalEntry entry = {shape, i, 0U};
        const Line line = line_of(problem, entry);
        if (polygon && shape < problem->drawing.shape_count
            && !work->shapes.edge[from->first_point + i]) {
            continue;
        }
        const uint32_t first = band_of(index, fmin(line.y[0], line.y[1]) - line.radius);
        const uint32_t last = band_of(index, fmax(line.y[0], line.y[1]) + line.radius);
        entry.band = first;
        added += (uint64_t)last - first + 1U;
        for (uint32_t k = first; k <= last && put; ++k) {
            index->entries[index->band_end[k]] = entry;
            index->band_end[k]++;
        }
        for (uint32_t k = first; k <= last && !put; ++k) {
            index->band_end[k]++;
        }
    }
    return added;
}

static uint64_t add_shapes(CpSheetWork *work, const CpSheetProblem *problem, bool put)
{
    uint64_t added = 0U;
    for (uint32_t i = 0U; i < problem->drawing.shape_count + problem->contact_count; ++i) {
        added += add_shape(work, problem, i, put);
    }
    return added;
}

void cp_local_prepare(CpSheetWork *work, const CpSheetProblem *problem)
{
    CpLocalIndex *index = &work->local;
    double low = INFINITY;
    double high = -INFINITY;
    for (uint32_t i = 0U; i < problem->drawing.shape_count + problem->contact_count; ++i) {
        const CpBoardBox box = cp_shape_box(&problem->drawing, shape_of(problem, i));
        low = fmin(low, (double)box.min.y);
        high = fmax(high, (double)box.max.y);
    }
    index->low = low;
    uint64_t count = UINT64_MAX;
    /* With one band, each line has one entry, and all of them have room. */
    for (uint32_t bands = (uint32_t)CP_LOCAL_BANDS;
         bands > 0U && count > (uint64_t)CP_LOCAL_ENTRIES; bands /= 2U) {
        index->band_count = bands;
        index->height = fmax((high - low) / (double)bands, 1.0);
        for (uint32_t i = 0U; i < (uint32_t)CP_LOCAL_BANDS; ++i) {
            index->band_end[i] = 0U;
        }
        count = add_shapes(work, problem, false);
    }
    uint32_t sum = 0U;
    for (uint32_t i = 0U; i < index->band_count; ++i) {
        const uint32_t here = index->band_end[i];
        index->band_end[i] = sum;
        sum += here;
    }
    (void)add_shapes(work, problem, true);
}

static uint32_t band_start(const CpLocalIndex *index, uint32_t band)
{
    return band > 0U ? index->band_end[band - 1U] : 0U;
}

/* True if a line comes into the frame. */
static bool is_near(const Frame *frame, const Line *line)
{
    const double side = (double)(ROWS - 1) * frame->step;
    const double reach = frame->edge + frame->step + line->radius;
    return (bool)(fmax(line->x[0], line->x[1]) >= frame->x - reach
                  && fmin(line->x[0], line->x[1]) <= frame->x + side + reach
                  && fmax(line->y[0], line->y[1]) >= frame->y - reach
                  && fmin(line->y[0], line->y[1]) <= frame->y + side + reach);
}

/* False if the frame has too many lines. */
static bool add_line(const CpLocalIndex *index, const CpSheetProblem *problem, uint32_t entry,
                     Frame *frame)
{
    const Line line = line_of(problem, index->entries[entry]);
    if (!is_near(frame, &line)) {
        return true;
    }
    if (frame->lines == (uint32_t)MOST_LINES) {
        return false;
    }
    frame->line[frame->lines] = entry;
    frame->lines++;
    return true;
}

/* Collect the lines of one band. first is the first band of the frame. */
static bool add_band(const CpLocalIndex *index, const CpSheetProblem *problem, uint32_t layer, // NOLINT(bugprone-easily-swappable-parameters)
                     uint32_t band, uint32_t first, Frame *frame) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool room = true;
    for (uint32_t i = band_start(index, band); i < index->band_end[band] && room; ++i) {
        const CpLocalEntry entry = index->entries[i];
        /* A line is in each of its bands. Use only the first one in the frame. */
        if ((entry.band < first ? first : entry.band) == band
            && in_layer(problem, entry.shape, layer)) {
            room = add_line(index, problem, i, frame);
        }
    }
    return room;
}

/* Collect the lines of a layer that come into the frame. False if there are too many. */
static bool find_lines(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                       Frame *frame)
{
    const CpLocalIndex *index = &work->local;
    const double far = frame->edge + frame->step;
    const uint32_t first = band_of(index, frame->y - far);
    const uint32_t last = band_of(index, frame->y + (double)(ROWS - 1) * frame->step + far);
    frame->lines = 0U;
    bool room = true;
    for (uint32_t band = first; band <= last && room; ++band) {
        room = add_band(index, problem, layer, band, first, frame);
    }
    return room;
}

static double distance_to(const Line *line, double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double dx = line->x[1] - line->x[0];
    const double dy = line->y[1] - line->y[0];
    const double length = dx * dx + dy * dy;
    double along = 0.0;
    if (length > 0.0) {
        along = fmin(fmax(((x - line->x[0]) * dx + (y - line->y[0]) * dy) / length, 0.0), 1.0);
    }
    return hypot(x - line->x[0] - along * dx, y - line->y[0] - along * dy);
}

/* Bring a line into the field of its shape. A track has its inside from the distance. */
static void draw_line(const Frame *frame, const Line *line, Field *field)
{
    for (uint32_t i = 0U; i < (uint32_t)(ROWS * ROWS); ++i) {
        const uint32_t row = i / (uint32_t)ROWS;
        const uint32_t column = i % (uint32_t)ROWS;
        const double away = distance_to(line, frame->x + (double)column * frame->step,
                                        frame->y + (double)row * frame->step) - line->radius;
        field->away[row][column] = fmin(field->away[row][column], fabs(away));
        if (away < 0.0) {
            field->inside.row[row] |= UINT32_C(1) << column;
        }
    }
}

static bool is_empty(const Bits *bits)
{
    uint32_t any = 0U;
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        any |= bits->row[i];
    }
    return (bool)(any == 0U);
}

static Bits both(const Bits *a, const Bits *b)
{
    Bits result;
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        result.row[i] = a->row[i] & b->row[i];
    }
    return result;
}

static Bits without(const Bits *a, const Bits *b)
{
    Bits result;
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        result.row[i] = a->row[i] & ~b->row[i];
    }
    return result;
}

static uint32_t grow_row(uint32_t row)
{
    return row | (row << 1U) | (row >> 1U);
}

/* Add the small squares around each one, also those at its corners, a number of times. */
static Bits grow(Bits bits, uint32_t times)
{
    for (uint32_t k = 0U; k < times && k < (uint32_t)ROWS; ++k) {
        const Bits from = bits;
        for (size_t i = 0U; i < (size_t)ROWS; ++i) {
            bits.row[i] = grow_row(from.row[i]) | (i > 0U ? grow_row(from.row[i - 1U]) : 0U)
                | (i + 1U < (size_t)ROWS ? grow_row(from.row[i + 1U]) : 0U);
        }
    }
    return bits;
}

/* Add everything that is not farther than this number of rows. Each second time, the small
 * squares at the corners are not added. The result is at most 8 % larger than a disc. */
static Bits grow_round(Bits bits, uint32_t rows)
{
    for (uint32_t k = 0U; k < rows && k < (uint32_t)ROWS; ++k) {
        const Bits from = bits;
        if (k % 2U == 0U) {
            bits = grow(from, 1U);
            continue;
        }
        for (size_t i = 0U; i < (size_t)ROWS; ++i) {
            bits.row[i] = grow_row(from.row[i]) | (i > 0U ? from.row[i - 1U] : 0U)
                | (i + 1U < (size_t)ROWS ? from.row[i + 1U] : 0U);
        }
    }
    return bits;
}

/* The first small square of a picture that is not empty. */
static Bits first_of(const Bits *bits)
{
    Bits result = {{0U}};
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        if (bits->row[i] != 0U) {
            result.row[i] = bits->row[i] & (~bits->row[i] + 1U);
            return result;
        }
    }
    return result;
}

/* All small squares of the area that have a path to the seed. corners permits a path over a
 * common corner. */
static Bits flood(const Bits *area, const Bits *seed, bool corners)
{
    Bits found = both(area, seed);
    bool changed = true;
    for (int k = 0; k < MOST_SWEEPS && changed; ++k) {
        changed = false;
        for (int i = 0; i < 2 * ROWS; ++i) {
            const int row = i < ROWS ? i : 2 * ROWS - 1 - i;
            uint32_t beside = row > 0 ? found.row[row - 1] : 0U;
            beside |= row + 1 < ROWS ? found.row[row + 1] : 0U;
            beside = corners ? grow_row(beside) : beside;
            const uint32_t next =
                (found.row[row] | beside | grow_row(found.row[row])) & area->row[row];
            changed = (bool)(changed || next != found.row[row]);
            found.row[row] = next;
        }
    }
    return found;
}

/* True if a point is in a polygon. */
static bool in_polygon(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t shape, // NOLINT(bugprone-easily-swappable-parameters)
                       double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpLocalIndex *index = &work->local;
    const uint32_t band = band_of(index, y);
    bool inside = false;
    for (uint32_t i = band_start(index, band); i < index->band_end[band]; ++i) {
        if (index->entries[i].shape != shape) {
            continue;
        }
        const Line line = line_of(problem, index->entries[i]);
        if ((line.y[0] <= y) == (line.y[1] <= y)) {
            continue;
        }
        const double part = (y - line.y[0]) / (line.y[1] - line.y[0]);
        inside = (bool)(inside != (line.x[0] + part * (line.x[1] - line.x[0]) < x));
    }
    return inside;
}

/* The lines of a polygon divide the frame into pieces. Each one is fully in the polygon or
 * fully outside. False if there are too many pieces. */
static bool fill_polygon(const CpSheetWork *work, const CpSheetProblem *problem,
                         const Frame *frame, uint32_t shape, Field *field)
{
    Bits rest = {{0U}};
    for (uint32_t i = 0U; i < (uint32_t)(ROWS * ROWS); ++i) {
        const uint32_t row = i / (uint32_t)ROWS;
        const uint32_t column = i % (uint32_t)ROWS;
        if (field->away[row][column] > half_diagonal * frame->step) {
            rest.row[row] |= UINT32_C(1) << column;
        }
    }
    const Bits area = rest;
    for (int k = 0; k < MOST_PIECES && !is_empty(&rest); ++k) {
        const Bits seed = first_of(&rest);
        const Bits piece = flood(&area, &seed, false);
        uint32_t at = 0U;
        while (at + 1U < (uint32_t)(ROWS * ROWS)
               && ((seed.row[at / (uint32_t)ROWS] >> (at % (uint32_t)ROWS)) & 1U) == 0U) {
            ++at;
        }
        const uint32_t row = at / (uint32_t)ROWS;
        const uint32_t column = at % (uint32_t)ROWS;
        const bool inside = in_polygon(work, problem, shape,
                                       frame->x + (double)column * frame->step,
                                       frame->y + (double)row * frame->step);
        for (size_t i = 0U; i < (size_t)ROWS && inside; ++i) {
            field->inside.row[i] |= piece.row[i];
        }
        rest = without(&rest, &piece);
    }
    return is_empty(&rest);
}

/* Add a shape to a picture. edge is the largest distance to its real edge. */
static void add_field(const Frame *frame, const Field *field, double edge, bool contact, // NOLINT(bugprone-easily-swappable-parameters)
                      Picture *picture)
{
    const double near = half_diagonal * frame->step + edge;
    for (uint32_t i = 0U; i < (uint32_t)(ROWS * ROWS); ++i) {
        const uint32_t row = i / (uint32_t)ROWS;
        const uint32_t bit = UINT32_C(1) << (i % (uint32_t)ROWS);
        const bool line = (bool)(field->away[row][i % (uint32_t)ROWS] <= near);
        const bool inside = (bool)((field->inside.row[row] & bit) != 0U);
        if (contact) {
            picture->contact.row[row] |= inside || line ? bit : 0U;
            continue;
        }
        picture->all.row[row] |= inside || line ? bit : 0U;
        picture->sure.row[row] |= inside && !line ? bit : 0U;
    }
}

/* Draw one shape or contact into the picture of the drawn edges and into that of all edges
 * in the tolerance. */
static bool draw_shape(const CpSheetWork *work, const CpSheetProblem *problem,
                       const Frame *frame, uint32_t shape, Picture pictures[2])
{
    Field field = {{{0.0}}, {{0U}}};
    for (uint32_t i = 0U; i < (uint32_t)(ROWS * ROWS); ++i) {
        field.away[i / (uint32_t)ROWS][i % (uint32_t)ROWS] = INFINITY;
    }
    for (uint32_t i = 0U; i < frame->lines; ++i) {
        const CpLocalEntry entry = work->local.entries[frame->line[i]];
        if (entry.shape == shape) {
            const Line line = line_of(problem, entry);
            draw_line(frame, &line, &field);
        }
    }
    if (shape_of(problem, shape)->form == CP_COPPER_POLYGON
        && !fill_polygon(work, problem, frame, shape, &field)) {
        return false;
    }
    const bool contact = (bool)(shape >= problem->drawing.shape_count);
    add_field(frame, &field, 0.0, contact, &pictures[0]);
    add_field(frame, &field, frame->edge, contact, &pictures[1]);
    return true;
}

static bool draw_shapes(const CpSheetWork *work, const CpSheetProblem *problem,
                        const Frame *frame, Picture pictures[2])
{
    for (uint32_t i = 0U; i < frame->lines; ++i) {
        const uint32_t shape = work->local.entries[frame->line[i]].shape;
        bool first = true;
        for (uint32_t k = 0U; k < i && first; ++k) {
            first = (bool)(work->local.entries[frame->line[k]].shape != shape);
        }
        if (first && !draw_shape(work, problem, frame, shape, pictures)) {
            return false;
        }
    }
    return true;
}

/* The number of places where a piece meets the edge of the frame. */
static uint32_t count_places(const Bits *piece, const Bits *ring)
{
    uint32_t places = 0U;
    Bits rest = both(piece, ring);
    for (int k = 0; k < ROWS * ROWS && !is_empty(&rest); ++k) {
        const Bits seed = first_of(&rest);
        const Bits place = flood(&rest, &seed, true);
        rest = without(&rest, &place);
        places++;
    }
    return places;
}

/* Copper that ends at a contact: the current goes from the edge of the frame into the
 * contact. False only if there is one way, and it is wide everywhere. */
static bool is_narrow_at(const Bits *piece, const Bits *contact, const Bits *empty,
                         const Bits *ring, uint32_t half_width)
{
    const Bits around = grow(*piece, 1U);
    const Bits met = both(&around, contact);
    const Bits seed = first_of(&met);
    const Bits one = flood(contact, &seed, true);
    const Bits others = without(&met, &one);
    const Bits outside = both(empty, ring);
    const Bits open = flood(empty, &outside, false);
    const Bits islands = without(empty, &open);
    if (!is_empty(&others) || !is_empty(&islands)) {
        return true;
    }
    const Bits near = grow(*empty, half_width);
    Bits metal = *piece;
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        metal.row[i] |= one.row[i];
    }
    const Bits wide = without(&metal, &near);
    const Bits reached = flood(&wide, &one, true);
    const Bits end = both(&reached, ring);
    const Bits left = both(&end, piece);
    return is_empty(&left);
}

/* True if two shapes meet in the middle, but the overlap is so small that the real edges can
 * have a gap there. Then the drawn edges can be far from a place without copper. */
static bool is_loose(const Picture pictures[2], const Bits *middle, uint32_t rows)
{
    Bits empty;
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        empty.row[i] = ~(pictures[0].all.row[i] | pictures[0].contact.row[i]);
    }
    const Bits contact = grow(pictures[0].contact, 2U);
    const Bits seen = grow_round(empty, rows);
    Bits seam = without(middle, &pictures[1].sure);
    seam = both(&seam, &pictures[0].all);
    seam = without(&seam, &contact);
    seam = without(&seam, &seen);
    return (bool)!is_empty(&seam);
}

/* True if a drawn edge has no place without copper near it. There can be a gap that is too
 * narrow for this picture, or that the real edges can close. */
static bool is_hidden(const Picture *picture, const Bits *drawn, uint32_t rows)
{
    Bits empty;
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        empty.row[i] = ~(picture->all.row[i] | picture->contact.row[i]);
    }
    /* The other side of an edge at a contact is not important. */
    const Bits contact = grow(picture->contact, 2U);
    const Bits edge = without(drawn, &contact);
    const Bits seen = grow(empty, rows);
    const Bits hidden = without(&edge, &seen);
    return (bool)!is_empty(&hidden);
}

/* Look at each piece of copper at the drawn edges in the middle square. */
static bool is_narrow(const Picture *picture, const Zones *zones, uint32_t half_width)
{
    /* The edge of a pad is often at the edge of the copper. One row more leaves no rest there. */
    const Bits contact = grow(picture->contact, 1U);
    Bits copper = without(&picture->all, &contact);
    Bits empty = without(&zones->area, &picture->all);
    empty = without(&empty, &contact);
    copper = both(&copper, &zones->area);
    Bits rest = both(&copper, &zones->drawn);
    for (int k = 0; k < ROWS * ROWS && !is_empty(&rest); ++k) {
        const Bits seed = first_of(&rest);
        const Bits piece = flood(&copper, &seed, true);
        const Bits around = grow(piece, 1U);
        const Bits met = both(&around, &contact);
        const uint32_t places = count_places(&piece, &zones->ring);
        if (places > 1U) {
            return true;
        }
        if (!is_empty(&met) && places == 1U
            && is_narrow_at(&piece, &contact, &empty, &zones->ring, half_width)) {
            return true;
        }
        rest = without(&rest, &piece);
    }
    return false;
}

/* The small squares in the middle square of a frame. */
static Bits find_middle(double size, double margin, double step) // NOLINT(bugprone-easily-swappable-parameters)
{
    Bits middle = {{0U}};
    for (uint32_t i = 0U; i < (uint32_t)(ROWS * ROWS); ++i) {
        const uint32_t row = i / (uint32_t)ROWS;
        const uint32_t column = i % (uint32_t)ROWS;
        const double x = ((double)column + 0.5) * step - margin - 0.5 * size;
        const double y = ((double)row + 0.5) * step - margin - 0.5 * size;
        if (fmax(fabs(x), fabs(y)) <= 0.5 * (size + step)) {
            middle.row[row] |= UINT32_C(1) << column;
        }
    }
    return middle;
}

static Zones find_zones(const Bits *drawn, uint32_t rows)
{
    Zones zones = {*drawn, grow_round(*drawn, rows), {{0U}}};
    Bits outside;
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        outside.row[i] = ~zones.area.row[i];
        zones.ring.row[i] = i == 0U || i + 1U == (size_t)ROWS ? UINT32_MAX : UINT32_C(0x80000001);
    }
    const Bits near = grow(outside, 1U);
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        zones.ring.row[i] = (zones.ring.row[i] | near.row[i]) & zones.area.row[i];
    }
    return zones;
}

CpLocalFit cp_local_fit(const CpSheetWork *work, const CpSheetProblem *problem, uint32_t cell, // NOLINT(bugprone-easily-swappable-parameters)
                        uint32_t layer)
{
    static const Picture none = {{{0U}}, {{0U}}, {{0U}}};
    const double size = (double)cp_tree_size(&work->tree, cell);
    const double edge = (double)problem->edge_nm;
    const double width = width_sizes * size + width_edges * edge;
    const double margin = 1.1 * width + edge;
    Frame frame;
    Picture pictures[2] = {none, none};
    frame.step = (size + 2.0 * margin) / (double)ROWS;
    frame.x = (double)work->tree.cells[cell].x - margin + 0.5 * frame.step;
    frame.y = (double)work->tree.cells[cell].y - margin + 0.5 * frame.step;
    frame.edge = edge;
    if (!find_lines(work, problem, layer, &frame)
        || !draw_shapes(work, problem, &frame, pictures)) {
        return CP_LOCAL_NARROW;
    }
    /* More than one shape together can fill the square. */
    Bits middle = find_middle(size, margin, frame.step);
    const Bits rest = without(&middle, &pictures[1].sure);
    if (is_empty(&rest)) {
        return CP_LOCAL_FULL;
    }
    /* The tolerance of an edge beside the square also comes into it. */
    const uint32_t rows = (uint32_t)ceil(edge / frame.step);
    middle = grow_round(middle, rows);
    Bits drawn = without(&pictures[0].all, &pictures[0].sure);
    drawn = both(&drawn, &middle);
    const Zones zones = find_zones(&drawn, (uint32_t)ceil(width / frame.step));
    const bool narrow = (bool)(is_loose(pictures, &middle, (uint32_t)NEAR_ROWS + rows)
        || is_hidden(&pictures[0], &drawn, (uint32_t)NEAR_ROWS)
        || is_hidden(&pictures[1], &drawn,
                     (uint32_t)NEAR_ROWS + (uint32_t)ceil(2.0 * edge / frame.step))
        || is_narrow(&pictures[0], &zones, (uint32_t)(0.5 * width / frame.step)));
    return narrow ? CP_LOCAL_NARROW : CP_LOCAL_PLAIN;
}
