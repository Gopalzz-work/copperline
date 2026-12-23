#include "measure_change.h"
#include <math.h>
#include "measure_box.h"

/* The difference between the filled copper of two rounds.
 *
 * KiCad fills a zone again after each edit, and then the text of the complete zone is another one.
 * But most of its copper stays as it is. Each border between copper that is new or removed and the
 * other copper is a side of the new outlines or of the old ones, and not of both. So the sides that
 * only one of the two rounds has are around all of the difference.
 *
 * A place in the difference can be far from these sides, for example in the middle of an opening
 * that a zone gets. So a grid finds all of the difference. In a cell without a side, each place is
 * in the difference if the middle of the cell is. This is so if a line from the middle to the
 * outside crosses an odd number of the sides, because the sides of each round are closed lines and
 * those that both rounds have count two times. */

enum {
    NEAR = 1000000, /* Changes that are near to each other have one box. */
    GRID = 64       /* The cells of the grid in each direction. */
};

/* In cells: larger than the error of a place in the grid. */
static const double guard = 1e-6;

/* ---- The other text of a zone ------------------------------------------------------------ */

static bool is_space(char sign)
{
    return (bool)(sign == ' ' || sign == '\t' || sign == '\n' || sign == '\r');
}

/* A part of the text without the space around it. */
static uint64_t add_text(uint64_t hash, const char *text, size_t len)
{
    size_t first = 0U;
    size_t end = len;
    while (first < end && is_space(text[first])) {
        first++;
    }
    while (end > first && is_space(text[end - 1U])) {
        end--;
    }
    return end > first ? cp_measure_mixed(hash, cp_measure_bytes_hash(text + first, end - first))
                       : hash;
}

static bool is_fill(const char *text, size_t len)
{
    static const char name[] = "(filled_polygon";
    bool same = (bool)(len > sizeof name - 1U);
    for (size_t i = 0U; same && i < sizeof name - 1U; ++i) {
        same = (bool)(text[i] == name[i]);
    }
    return (bool)(same && (is_space(text[sizeof name - 1U]) || text[sizeof name - 1U] == '('));
}

/* A place in the text of a zone. depth is the number of open lists in it. */
typedef struct {
    size_t at;
    unsigned depth;
    bool quoted;
} Reader;

static void read_sign(Reader *reader, char sign)
{
    if (reader->quoted) {
        reader->at += sign == '\\' ? 1U : 0U;
        reader->quoted = (bool)(sign != '"');
    } else if (sign == '"') {
        reader->quoted = true;
    } else if (sign == '(') {
        reader->depth++;
    } else if (sign == ')' && reader->depth > 0U) {
        reader->depth--;
    } else {
        /* All other signs change nothing. */
    }
    reader->at++;
}

uint64_t cp_measure_fill_head(const CpBoardIndex *index, const CpBoardZone *zone)
{
    const char *text = index->text + zone->source.start;
    const size_t len = (size_t)zone->source.end - zone->source.start;
    Reader reader = {1U, 0U, false};
    uint64_t hash = zone->fill_count > 0U ? 1U : 2U;
    size_t kept = 0U;
    bool inside = false;
    while (reader.at < len) {
        const size_t at = reader.at;
        const bool outer = (bool)(reader.depth == 0U && !reader.quoted);
        if (outer && text[at] == '(' && is_fill(text + at, len - at)) {
            hash = add_text(hash, text + kept, at - kept);
            inside = true;
        }
        read_sign(&reader, text[at]);
        if (inside && reader.depth == 0U) {
            kept = reader.at;
            inside = false;
        }
    }
    hash = add_text(hash, text + kept, kept < len ? len - kept : 0U);
    return hash == 0U ? 1U : hash;
}

/* ---- The sides --------------------------------------------------------------------------- */

/* The slot of a name, or a free one. The table is at most half full. */
static uint32_t side_slot(const CpMeasureFills *fills, uint64_t name)
{
    const uint32_t size = (uint32_t)CP_MEASURE_FILL_SLOTS;
    uint32_t slot = (uint32_t)(name % (uint64_t)size);
    while (fills->slots[slot] != 0U && fills->sides[fills->slots[slot] - 1U].name != name) {
        slot = (slot + 1U) % size;
    }
    return slot;
}

/* A second side at the same place gets another name. */
static bool add_side(CpMeasureFills *fills, const CpMeasureFillSide *side)
{
    CpMeasureFillSide next = *side;
    if (fills->side_count >= (uint32_t)CP_MEASURE_FILL_SIDES) {
        return false;
    }
    uint32_t slot = side_slot(fills, next.name);
    while (fills->slots[slot] != 0U) {
        next.name = cp_measure_mixed(next.name, 1U);
        slot = side_slot(fills, next.name);
    }
    fills->sides[fills->side_count] = next;
    fills->side_count++;
    fills->slots[slot] = fills->side_count;
    return true;
}

static uint64_t point_name(CpBoardPoint point)
{
    return ((uint64_t)(uint32_t)point.x << 32U) | (uint32_t)point.y;
}

static bool add_polygon(CpMeasureFills *fills, const CpBoardIndex *index, uint32_t zone,
                        const CpBoardPolygon *polygon)
{
    const CpBoardPoint *points = &index->points[polygon->first_point];
    const uint64_t kind = (uint64_t)polygon->layer * 2U + (polygon->island ? 1U : 0U);
    const uint64_t head = cp_measure_mixed(fills->zones[zone], kind);
    bool good = true;
    for (uint32_t i = 0U; good && i < polygon->point_count; ++i) {
        const CpBoardPoint to = points[i + 1U < polygon->point_count ? i + 1U : 0U];
        const uint64_t from = cp_measure_mixed(head, point_name(points[i]));
        const CpMeasureFillSide side = {cp_measure_mixed(from, point_name(to)), points[i], to,
                                        zone, polygon->layer};
        good = add_side(fills, &side);
    }
    return good;
}

void cp_measure_fill_sides(CpMeasureFills *fills, const CpBoardIndex *index)
{
    cp_measure_clear(fills->slots, sizeof fills->slots / sizeof fills->slots[0]);
    fills->side_count = 0U;
    fills->complete = (bool)(index->counts.zones <= (uint32_t)CP_MEASURE_FILL_ZONES);
    for (uint32_t i = 0U; fills->complete && i < fills->zone_count; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        const uint32_t first = zone->first_polygon + zone->outline_count;
        for (uint32_t k = 0U; fills->complete && fills->zones[i] != 0U && k < zone->fill_count;
             ++k) {
            fills->complete = add_polygon(fills, index, i, &index->polygons[first + k]);
        }
    }
}

bool cp_measure_fill_has(const CpMeasureFills *fills, uint64_t head)
{
    bool found = false;
    for (uint32_t i = 0U; head != 0U && !found && i < fills->zone_count; ++i) {
        found = (bool)(fills->zones[i] == head);
    }
    return found;
}

/* ---- The difference ---------------------------------------------------------------------- */

static const CpMeasureFillSide *side_of(const CpMeasureFills rounds[2],
                                        const CpMeasureFillChanges *changes, uint32_t place)
{
    const uint32_t round = place < changes->now_count ? changes->now : 1U - changes->now;
    return &rounds[round].sides[changes->sides[place]];
}

/* The name of its zone. */
static uint64_t head_of(const CpMeasureFills rounds[2], const CpMeasureFillChanges *changes,
                        uint32_t place)
{
    const uint32_t round = place < changes->now_count ? changes->now : 1U - changes->now;
    return rounds[round].zones[side_of(rounds, changes, place)->zone];
}

/* Add the sides of one round that the other one does not have. */
static bool add_changes(const CpMeasureFills *fills, const CpMeasureFills *other,
                        CpMeasureFillChanges *changes)
{
    for (uint32_t i = 0U; i < fills->side_count; ++i) {
        if (other->slots[side_slot(other, fills->sides[i].name)] != 0U) {
            continue;
        }
        if (changes->count >= (uint32_t)CP_MEASURE_FILL_CHANGES) {
            return false;
        }
        changes->sides[changes->count] = i;
        changes->done[changes->count] = false;
        changes->count++;
    }
    return true;
}

bool cp_measure_fill_changes(const CpMeasureFills rounds[2], uint32_t now,
                             CpMeasureFillChanges *changes)
{
    changes->now = now;
    changes->count = 0U;
    const bool good = add_changes(&rounds[now], &rounds[1U - now], changes);
    changes->now_count = changes->count;
    return (bool)(good && add_changes(&rounds[1U - now], &rounds[now], changes));
}

/* ---- The grid ---------------------------------------------------------------------------- */

/* One bit for each cell of a row. */
typedef struct {
    CpBoardBox box;
    double width; /* Of a cell. */
    double height;
    uint64_t passed[GRID]; /* A side goes through the cell. */
    uint64_t inside[GRID]; /* The middle of the cell is in the difference. */
} Grid;

/* A side in the grid, with cells as the unit. */
typedef struct {
    double from[2];
    double to[2];
} Line;

/* The cells of a row from this one to the last. */
static uint64_t cells_from(double first)
{
    if (first <= 0.0) {
        return UINT64_MAX;
    }
    return first >= (double)GRID ? 0U : UINT64_MAX << (unsigned)first;
}

static double line_at(const Line *line, double row)
{
    const double part = (row - line->from[1]) / (line->to[1] - line->from[1]);
    return line->from[0] + part * (line->to[0] - line->from[0]);
}

/* The cells of one row that the line goes through. */
static uint64_t passed_cells(const Line *line, double row)
{
    const double low = fmin(line->from[1], line->to[1]);
    const double high = fmax(line->from[1], line->to[1]);
    double one = line->from[0];
    double two = line->to[0];
    if (high - low > guard) {
        one = line_at(line, fmin(high, fmax(low, row - guard)));
        two = line_at(line, fmin(high, fmax(low, row + 1.0 + guard)));
    }
    return cells_from(floor(fmin(one, two) - guard))
        & ~cells_from(floor(fmax(one, two) + guard) + 1.0);
}

static void mark_side(Grid *grid, const CpMeasureFillSide *side)
{
    const Line line = {{((double)side->from.x - (double)grid->box.min.x) / grid->width,
                        ((double)side->from.y - (double)grid->box.min.y) / grid->height},
                       {((double)side->to.x - (double)grid->box.min.x) / grid->width,
                        ((double)side->to.y - (double)grid->box.min.y) / grid->height}};
    const double low = fmax(fmin(line.from[1], line.to[1]) - guard, 0.0);
    const double high = fmax(line.from[1], line.to[1]) + guard;
    for (uint32_t i = (uint32_t)low; i < (uint32_t)GRID && (double)i <= high; ++i) {
        const double middle = (double)i + 0.5;
        grid->passed[i] |= passed_cells(&line, (double)i);
        if ((line.from[1] <= middle) != (line.to[1] <= middle)) {
            grid->inside[i] ^= cells_from(ceil(line_at(&line, middle) - 0.5));
        }
    }
}

/* ---- The boxes --------------------------------------------------------------------------- */

/* The area of a box with NEAR on each side. */
static double area_of(CpBoardBox box)
{
    const CpBoardBox wide = cp_measure_larger_box(box, (int64_t)NEAR);
    return ((double)wide.max.x - (double)wide.min.x) * ((double)wide.max.y - (double)wide.min.y);
}

/* Add a place to the box that grows the least. If this needs more area than one more box, and there
 * is space, the place gets its own box. */
static void add_box(CpMeasureFillBoxes *list, CpBoardBox box)
{
    double least = area_of(box);
    uint32_t place = list->count;
    for (uint32_t i = 0U; i < list->count; ++i) {
        const double more = area_of(cp_measure_both_boxes(list->boxes[i], box))
            - area_of(list->boxes[i]);
        if (more <= least || (place == list->count
                              && list->count >= (uint32_t)CP_MEASURE_FILL_BOXES)) {
            least = more;
            place = i;
        }
    }
    list->boxes[place] = place < list->count
        ? cp_measure_both_boxes(list->boxes[place], box) : box;
    list->count += place == list->count ? 1U : 0U;
}

/* The place of a line between two cells, at most at the end of the grid. */
static int32_t line_after(int32_t start, double size, uint32_t cells)
{
    return (int32_t)fmin((double)start + size * (double)cells, (double)INT32_MAX);
}

/* The next cells of a row, with the same cells of the rows below it. They are then not in the grid
 * any more. */
static CpBoardBox take_cells(Grid *grid, uint32_t row)
{
    uint32_t columns[2] = {0U, 0U};
    uint32_t rows[2] = {row, row};
    while ((grid->passed[row] >> columns[0] & 1U) == 0U) {
        columns[0]++;
    }
    columns[1] = columns[0];
    while (columns[1] < (uint32_t)GRID && (grid->passed[row] >> columns[1] & 1U) != 0U) {
        columns[1]++;
    }
    const uint64_t cells = cells_from((double)columns[0]) & ~cells_from((double)columns[1]);
    while (rows[1] < (uint32_t)GRID && (grid->passed[rows[1]] & cells) == cells) {
        grid->passed[rows[1]] &= ~cells;
        rows[1]++;
    }
    const CpBoardPoint start = grid->box.min;
    const CpBoardBox box = {{line_after(start.x, grid->width, columns[0]),
                             line_after(start.y, grid->height, rows[0])},
                            {line_after(start.x, grid->width, columns[1]),
                             line_after(start.y, grid->height, rows[1])}};
    return cp_measure_larger_box(box, 1);
}

/* ---- One zone on one layer --------------------------------------------------------------- */

/* The next side of this zone and layer, or the number of the changes. */
static uint32_t next_side(const CpMeasureFills rounds[2], const CpMeasureFillChanges *changes,
                          uint32_t first, uint32_t from)
{
    const CpMeasureFillSide *own = side_of(rounds, changes, first);
    const uint64_t head = head_of(rounds, changes, first);
    uint32_t place = from;
    while (place < changes->count && (side_of(rounds, changes, place)->layer != own->layer
                                      || head_of(rounds, changes, place) != head)) {
        place++;
    }
    return place;
}

static void find_boxes(const CpMeasureFills rounds[2], CpMeasureFillChanges *changes,
                       uint32_t first, CpMeasureFillBoxes *list)
{
    const CpMeasureFillSide *own = side_of(rounds, changes, first);
    Grid grid = {.box = {own->from, own->from}};
    for (uint32_t i = first; i < changes->count; i = next_side(rounds, changes, first, i + 1U)) {
        const CpMeasureFillSide *side = side_of(rounds, changes, i);
        const CpGeomSide line = {side->from, side->to};
        grid.box = cp_measure_both_boxes(grid.box, cp_measure_line_box(line));
    }
    grid.width = fmax((double)grid.box.max.x - (double)grid.box.min.x, 1.0) / (double)GRID;
    grid.height = fmax((double)grid.box.max.y - (double)grid.box.min.y, 1.0) / (double)GRID;
    for (uint32_t i = first; i < changes->count; i = next_side(rounds, changes, first, i + 1U)) {
        mark_side(&grid, side_of(rounds, changes, i));
        changes->done[i] = true;
    }
    for (uint32_t i = 0U; i < (uint32_t)GRID; ++i) {
        grid.passed[i] |= grid.inside[i];
    }
    for (uint32_t i = 0U; i < (uint32_t)GRID; ++i) {
        while (grid.passed[i] != 0U) {
            add_box(list, take_cells(&grid, i));
        }
    }
}

bool cp_measure_fill_next(const CpMeasureFills rounds[2], CpMeasureFillChanges *changes,
                          CpMeasureFillBoxes *list)
{
    list->count = 0U;
    while (list->next < changes->count && changes->done[list->next]) {
        list->next++;
    }
    if (list->next >= changes->count) {
        return false;
    }
    const CpMeasureFillSide *side = side_of(rounds, changes, list->next);
    list->now = (bool)(list->next < changes->now_count);
    list->zone = side->zone;
    list->layer = side->layer;
    find_boxes(rounds, changes, list->next, list);
    return true;
}
