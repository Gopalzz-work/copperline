#include "board_index_build.h"

/* An update reads the text between two objects that did not change. It puts
 * the new records in the place of the old ones, moves the records after them,
 * and then corrects each position and record number in the moved records. */

typedef struct {
    CpBoardIndex *index;
    /* The first changed item, and the first item after the change. */
    uint32_t low;
    uint32_t high;
    /* The end of the change in the old text, and the text difference as an
     * unsigned number: the additions wrap around. */
    uint32_t old_end;
    uint32_t bytes;
    /* The counts before the first changed item. */
    CpBoardCounts start;
    /* The counts before the moved records, old and new. */
    CpBoardCounts old_counts;
    CpBoardCounts new_counts;
    /* The differences of these counts, with wrap around. */
    CpBoardCounts moved;
} Splice;

static uint32_t count_of(CpBoardCounts counts, CpBoardTable table)
{
    return *cp_board_table_count(&counts, table);
}

typedef struct {
    void *records;
    size_t size;
} Array;

static Array array_of(const CpBoardIndex *index, CpBoardTable table)
{
    const Array arrays[] = {
        {index->items, sizeof *index->items},
        {index->footprints, sizeof *index->footprints},
        {index->pads, sizeof *index->pads},
        {index->copper, sizeof *index->copper},
        {index->tracks, sizeof *index->tracks},
        {index->vias, sizeof *index->vias},
        {index->zones, sizeof *index->zones},
        {index->polygons, sizeof *index->polygons},
        {index->shapes, sizeof *index->shapes},
        {index->labels, sizeof *index->labels},
        {index->others, sizeof *index->others},
        {index->points, sizeof *index->points},
        {index->arcs, sizeof *index->arcs}
    };
    const Array none = {NULL, 0U};
    return (size_t)table < sizeof arrays / sizeof arrays[0] ? arrays[table] : none;
}

typedef struct {
    uint32_t from;
    uint32_t to;
    uint32_t count;
} Move;

/* Move records to another position in their array. */
static void move_records(Array array, Move move)
{
    unsigned char *bytes = array.records;
    size_t source = (size_t)move.from * array.size;
    size_t target = (size_t)move.to * array.size;
    size_t total = (size_t)move.count * array.size;
    if (target > source) {
        for (size_t i = total; i > 0U; --i) {
            bytes[target + i - 1U] = bytes[source + i - 1U];
        }
    } else if (target < source) {
        for (size_t i = 0U; i < total; ++i) {
            bytes[target + i] = bytes[source + i];
        }
    }
}

static void shift_text(const Splice *splice, CpBoardText *text)
{
    if (text->len > 0U && text->start >= splice->old_end) {
        text->start += splice->bytes;
    }
}

static void shift_source(const Splice *splice, CpBoardSource *source)
{
    /* The primitives of a pad have no source. */
    if (source->end > 0U) {
        source->start += splice->bytes;
        source->end += splice->bytes;
        shift_text(splice, &source->uuid);
    }
}

static void shift_record(uint32_t *record, uint32_t moved)
{
    if (*record != CP_BOARD_NONE) {
        *record += moved;
    }
}

static void shift_items(const Splice *splice)
{
    CpBoardIndex *index = splice->index;
    for (uint32_t i = splice->new_counts.items; i < index->counts.items; ++i) {
        CpBoardItem *item = &index->items[i];
        item->start += splice->bytes;
        item->end += splice->bytes;
        for (int j = 0; j < (int)CP_BOARD_TABLE_COUNT; ++j) {
            *cp_board_table_count(&item->before, (CpBoardTable)j)
                += count_of(splice->moved, (CpBoardTable)j);
        }
        item->ref.index = cp_board_first_record(&item->before, item->ref.kind);
    }
}

static void shift_footprints(const Splice *splice)
{
    CpBoardIndex *index = splice->index;
    for (uint32_t i = splice->new_counts.footprints; i < index->counts.footprints; ++i) {
        CpBoardFootprint *footprint = &index->footprints[i];
        shift_source(splice, &footprint->source);
        shift_text(splice, &footprint->library_id);
        shift_text(splice, &footprint->reference);
        shift_text(splice, &footprint->value);
        shift_text(splice, &footprint->path);
        footprint->first_pad += splice->moved.pads;
        footprint->first_shape += splice->moved.shapes;
        footprint->first_label += splice->moved.labels;
        footprint->first_zone += splice->moved.zones;
    }
}

static void shift_pads(const Splice *splice)
{
    CpBoardIndex *index = splice->index;
    for (uint32_t i = splice->new_counts.pads; i < index->counts.pads; ++i) {
        CpBoardPad *pad = &index->pads[i];
        shift_source(splice, &pad->source);
        shift_text(splice, &pad->number);
        shift_text(splice, &pad->function);
        shift_text(splice, &pad->pin_type);
        shift_text(splice, &pad->net_name);
        shift_record(&pad->footprint, splice->moved.footprints);
        pad->first_copper += splice->moved.copper;
    }
    for (uint32_t i = splice->new_counts.copper; i < index->counts.copper; ++i) {
        CpBoardCopper *copper = &index->copper[i];
        if (copper->primitive_count > 0U) {
            copper->first_primitive += splice->moved.shapes;
        }
    }
}

static void shift_tracks(const Splice *splice)
{
    CpBoardIndex *index = splice->index;
    for (uint32_t i = splice->new_counts.tracks; i < index->counts.tracks; ++i) {
        shift_source(splice, &index->tracks[i].source);
        shift_text(splice, &index->tracks[i].net_name);
    }
    for (uint32_t i = splice->new_counts.vias; i < index->counts.vias; ++i) {
        shift_source(splice, &index->vias[i].source);
        shift_text(splice, &index->vias[i].net_name);
        index->vias[i].first_copper += splice->moved.copper;
    }
}

static void shift_zones(const Splice *splice)
{
    CpBoardIndex *index = splice->index;
    for (uint32_t i = splice->new_counts.zones; i < index->counts.zones; ++i) {
        CpBoardZone *zone = &index->zones[i];
        shift_source(splice, &zone->source);
        shift_text(splice, &zone->name);
        shift_text(splice, &zone->net_name);
        shift_record(&zone->footprint, splice->moved.footprints);
        zone->first_polygon += splice->moved.polygons;
    }
    for (uint32_t i = splice->new_counts.polygons; i < index->counts.polygons; ++i) {
        CpBoardPolygon *polygon = &index->polygons[i];
        polygon->zone += splice->moved.zones;
        polygon->first_point += splice->moved.points;
        polygon->first_arc += splice->moved.arcs;
    }
}

static void shift_shapes(const Splice *splice)
{
    CpBoardIndex *index = splice->index;
    for (uint32_t i = splice->new_counts.shapes; i < index->counts.shapes; ++i) {
        CpBoardShape *shape = &index->shapes[i];
        shift_source(splice, &shape->source);
        shift_text(splice, &shape->net_name);
        shape->first_point += splice->moved.points;
        shape->first_arc += splice->moved.arcs;
        if (shape->parent.kind == CP_BOARD_KIND_FOOTPRINT) {
            shape->parent.index += splice->moved.footprints;
        } else if (shape->parent.kind == CP_BOARD_KIND_PAD) {
            shape->parent.index += splice->moved.pads;
        }
    }
}

static void shift_labels(const Splice *splice)
{
    CpBoardIndex *index = splice->index;
    for (uint32_t i = splice->new_counts.labels; i < index->counts.labels; ++i) {
        CpBoardLabel *label = &index->labels[i];
        shift_source(splice, &label->source);
        shift_text(splice, &label->name);
        shift_text(splice, &label->text);
        shift_record(&label->footprint, splice->moved.footprints);
    }
    for (uint32_t i = splice->new_counts.others; i < index->counts.others; ++i) {
        CpBoardOther *other = &index->others[i];
        shift_source(splice, &other->source);
        shift_text(splice, &other->type);
        shift_record(&other->footprint, splice->moved.footprints);
    }
}

/* Find the items that the change does not touch. Return false when an update
 * is not possible, because the change touches a list that other lists use. The
 * text of a changed list is not there any more, but a net list is the only
 * list of the board whose type has three letters. */
static bool find_range(Splice *splice, const CpBoardChange *change)
{
    const CpBoardIndex *index = splice->index;
    uint32_t tables = 0U;
    uint32_t table = 0U;
    splice->low = 0U;
    splice->high = index->counts.items;
    for (uint32_t i = 0U; i < index->counts.items; ++i) {
        const CpBoardItem *item = &index->items[i];
        if (item->end <= change->start) {
            splice->low = i + 1U;
        }
        if (item->start >= splice->old_end && splice->high == index->counts.items) {
            splice->high = i;
        }
        if (item->ref.kind == CP_BOARD_KIND_NONE) {
            tables++;
            table = i;
        }
    }
    if (tables != 1U || table >= splice->low) {
        return false;
    }
    for (uint32_t i = splice->low; i < splice->high; ++i) {
        CpBoardRef ref = index->items[i].ref;
        if (ref.kind == CP_BOARD_KIND_OTHER && index->others[ref.index].type.len == 3U) {
            return false;
        }
    }
    return true;
}

/* Prepare a reader for the text between the two items. */
static void start_range(const Splice *splice, CpBoardBuilder *builder, bool counting)
{
    static const CpBoardBuilder empty = {0};
    const CpBoardIndex *index = splice->index;
    *builder = empty;
    builder->index = splice->index;
    builder->counting = counting;
    cp_board_lex_init(&builder->lexer, index->text, index->len);
    builder->lexer.pos = index->items[splice->low - 1U].end;
    builder->lexer.blank_line = false;
    builder->counts = splice->start;
}

/* Count the new records and move the records after the change. Return false,
 * without a change of the records, when a new build is necessary. */
static bool make_space(Splice *splice, size_t stop)
{
    CpBoardIndex *index = splice->index;
    CpBoardBuilder builder;
    start_range(splice, &builder, true);
    cp_board_read_items(&builder, stop);
    if (builder.broken || builder.shared) {
        return false;
    }
    splice->new_counts = builder.counts;
    for (int i = 0; i < (int)CP_BOARD_TABLE_MISSING_LAYERS; ++i) {
        CpBoardTable table = (CpBoardTable)i;
        uint32_t tail = count_of(index->counts, table) - count_of(splice->old_counts, table);
        if (count_of(splice->new_counts, table) + tail > count_of(index->capacity, table)) {
            return false;
        }
    }
    for (int i = 0; i < (int)CP_BOARD_TABLE_CONNECTED; ++i) {
        CpBoardTable table = (CpBoardTable)i;
        uint32_t from = count_of(splice->old_counts, table);
        Move move = {from, count_of(splice->new_counts, table),
                     count_of(index->counts, table) - from};
        move_records(array_of(index, table), move);
    }
    return true;
}

/* Store the new records and correct the moved ones. */
static bool fill_space(Splice *splice, size_t stop)
{
    CpBoardIndex *index = splice->index;
    CpBoardBuilder builder;
    start_range(splice, &builder, false);
    cp_board_read_items(&builder, stop);
    for (int i = 0; i < (int)CP_BOARD_TABLE_COUNT; ++i) {
        CpBoardTable table = (CpBoardTable)i;
        uint32_t now = count_of(builder.counts, table);
        uint32_t moved = now - count_of(splice->old_counts, table);
        if (i < (int)CP_BOARD_TABLE_CONNECTED && now != count_of(splice->new_counts, table)) {
            return false;
        }
        *cp_board_table_count(&splice->moved, table) = moved;
        *cp_board_table_count(&index->counts, table) += moved;
    }
    if (builder.broken || builder.full) {
        return false;
    }
    shift_items(splice);
    shift_footprints(splice);
    shift_pads(splice);
    shift_tracks(splice);
    shift_zones(splice);
    shift_shapes(splice);
    shift_labels(splice);
    index->missing_layers = index->counts.missing_layers;
    return cp_board_index_link(index);
}

static bool try_update(CpBoardIndex *index, const CpBoardWorkspace *workspace,
                       const CpBoardChange *change)
{
    static const CpBoardCounts zero = {0};
    if (index->text == NULL || index->text != workspace->data
        || index->memory != workspace->index || workspace->len > (size_t)INT32_MAX
        || change->start > index->len || change->old_len > index->len - change->start
        || workspace->len < change->new_len
        || workspace->len - change->new_len != index->len - change->old_len) {
        return false;
    }
    size_t end = change->start + change->old_len;
    Splice splice = {index, 0U, 0U, (uint32_t)end,
                     (uint32_t)change->new_len - (uint32_t)change->old_len,
                     zero, zero, zero, zero};
    if (!find_range(&splice, change)) {
        return false;
    }
    bool tail = (bool)(splice.high < index->counts.items);
    size_t stop = tail ? index->items[splice.high].start - end + change->start
        + change->new_len : workspace->len;
    splice.old_counts = tail ? index->items[splice.high].before : index->counts;
    splice.start = splice.low < index->counts.items ? index->items[splice.low].before
        : index->counts;
    index->len = workspace->len;
    return make_space(&splice, stop) ? fill_space(&splice, stop) : false;
}

bool cp_board_index_update(CpBoardIndex *index, const CpBoardWorkspace *workspace,
                           const CpBoardChange *change, CpError *error)
{
    if (index == NULL || workspace == NULL || change == NULL || error == NULL) {
        return false;
    }
    cp_error_clear(error);
    return try_update(index, workspace, change) ? true
        : cp_board_index_build(index, workspace, error);
}
