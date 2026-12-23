#include "board_index_build.h"

/* Add an object without a record of its own kind: only its type, UUID and
 * layer. The current token is its name. */
static void read_other(CpBoardBuilder *builder, uint32_t footprint)
{
    static const char *const names[] = {"uuid", "tstamp", "id", "layer"};
    static const CpBoardOther empty = {0};
    CpBoardOther other = empty;
    other.source.start = builder->open;
    other.type = cp_board_token_text(builder);
    other.footprint = footprint;
    other.layer = (CpBoardLayer)CP_BOARD_NO_LAYER;
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            size_t name = cp_board_field_pick(builder, names,
                                              sizeof names / sizeof names[0]);
            if (name < 3U) {
                cp_board_field_text(builder, &other.source.uuid);
            } else if (name == 3U) {
                cp_board_field_layer(builder, &other.layer);
            } else {
                cp_board_field_skip(builder);
            }
        }
        field = cp_board_field_next(builder);
    }
    other.source.end = (uint32_t)builder->lexer.pos;
    cp_board_put_other(builder, &other);
}

/* Find the position and the side of a footprint before its objects. KiCad
 * writes both near the start. The reader is a copy, so builder does not move. */
static void read_place(const CpBoardBuilder *builder, CpBoardFootprint *footprint)
{
    CpBoardBuilder reader = *builder;
    bool position = false;
    bool side = false;
    CpBoardField field = cp_board_field_next(&reader);
    while (field != CP_BOARD_FIELD_END && !(position && side)) {
        if (field == CP_BOARD_FIELD_LIST && cp_board_token_is(&reader, "at")) {
            cp_board_field_position(&reader, &footprint->position, &footprint->angle);
            position = true;
        } else if (field == CP_BOARD_FIELD_LIST && cp_board_token_is(&reader, "layer")) {
            CpBoardText name = {0U, 0U};
            cp_board_field_text(&reader, &name);
            footprint->bottom = cp_board_text_is(reader.index, name, "B.Cu");
            side = true;
        } else if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(&reader);
        }
        field = cp_board_field_next(&reader);
    }
}

static void read_attributes(CpBoardBuilder *builder, uint32_t *attributes)
{
    static const char *const names[] = {
        "smd", "through_hole", "board_only", "exclude_from_pos_files",
        "exclude_from_bom", "dnp"
    };
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        size_t name = cp_board_field_pick(builder, names, sizeof names / sizeof names[0]);
        if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        } else if (name < sizeof names / sizeof names[0]) {
            *attributes |= (uint32_t)1U << name;
        }
        field = cp_board_field_next(builder);
    }
}

/* Read a text of a footprint. A property is a field, and a board from before
 * the fields has a text of the type "reference" or "value". */
static void read_text(CpBoardBuilder *builder, CpBoardFootprint *footprint)
{
    bool property = cp_board_token_is(builder, "property");
    const CpBoardIndex *index = builder->index;
    CpBoardLabel label;
    cp_board_read_label(builder, footprint, &label);
    if (cp_board_text_is(index, label.name, property ? "Reference" : "reference")) {
        footprint->reference = label.text;
    } else if (cp_board_text_is(index, label.name, property ? "Value" : "value")) {
        footprint->value = label.text;
    }
}

/* Read a child that has records. Return false for another child. */
static bool read_part(CpBoardBuilder *builder, CpBoardFootprint *footprint)
{
    static const char *const names[] = {
        "pad", "property", "fp_text", "zone", "fp_text_box", "table", "image",
        "barcode", "dimension", "group", "point"
    };
    uint32_t record = builder->counts.footprints - 1U;
    CpBoardRef parent = {CP_BOARD_KIND_FOOTPRINT, record};
    if (cp_board_read_shape(builder, parent, footprint)) {
        return true;
    }
    size_t name = cp_board_field_pick(builder, names, sizeof names / sizeof names[0]);
    if (name == 0U) {
        cp_board_read_pad(builder, record, footprint);
    } else if (name == 1U || name == 2U) {
        read_text(builder, footprint);
    } else if (name == 3U) {
        cp_board_read_zone(builder, record);
    } else if (name < sizeof names / sizeof names[0]) {
        read_other(builder, record);
    } else {
        return false;
    }
    return true;
}

static void read_footprint_field(CpBoardBuilder *builder, CpBoardFootprint *footprint)
{
    static const char *const names[] = {
        "uuid", "tstamp", "path", "attr", "locked", "net_tie_pad_groups"
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
    case 1U:
        cp_board_field_text(builder, &footprint->source.uuid);
        break;
    case 2U:
        cp_board_field_text(builder, &footprint->path);
        break;
    case 3U:
        read_attributes(builder, &footprint->attributes);
        break;
    case 4U:
        cp_board_field_flag(builder, &footprint->locked);
        break;
    case 5U:
        footprint->net_tie = true;
        cp_board_field_skip(builder);
        break;
    default:
        cp_board_field_skip(builder);
        break;
    }
}

static void read_footprint(CpBoardBuilder *builder)
{
    static const CpBoardFootprint empty = {0};
    CpBoardFootprint footprint = empty;
    footprint.source.start = builder->open;
    footprint.first_pad = builder->counts.pads;
    footprint.first_shape = builder->counts.shapes;
    footprint.first_label = builder->counts.labels;
    footprint.first_zone = builder->counts.zones;
    read_place(builder, &footprint);
    /* The pads and labels name this record, so take its place now. */
    cp_board_put_footprint(builder, &footprint);
    uint32_t record = builder->counts.footprints - 1U;
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            if (!read_part(builder, &footprint)) {
                read_footprint_field(builder, &footprint);
            }
        } else if (cp_board_token_is(builder, "locked")) {
            footprint.locked = true;
        } else if (footprint.library_id.len == 0U && !cp_board_token_is(builder, "placed")) {
            footprint.library_id = cp_board_token_text(builder);
        }
        field = cp_board_field_next(builder);
    }
    footprint.source.end = (uint32_t)builder->lexer.pos;
    footprint.pad_count = builder->counts.pads - footprint.first_pad;
    footprint.shape_count = builder->counts.shapes - footprint.first_shape;
    footprint.label_count = builder->counts.labels - footprint.first_label;
    footprint.zone_count = builder->counts.zones - footprint.first_zone;
    if (cp_board_stored(builder)) {
        builder->index->footprints[record] = footprint;
    }
}

/* Read one child list of the board and return the kind of its first record. */
static CpBoardKind read_object(CpBoardBuilder *builder)
{
    static const char *const names[] = {
        "footprint", "module", "segment", "arc", "via", "zone", "gr_text", "layers"
    };
    static const CpBoardRef board = {CP_BOARD_KIND_NONE, 0U};
    CpBoardLabel label;
    if (cp_board_read_shape(builder, board, NULL)) {
        return CP_BOARD_KIND_SHAPE;
    }
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
    case 1U:
        read_footprint(builder);
        return CP_BOARD_KIND_FOOTPRINT;
    case 2U:
        cp_board_read_track(builder, false);
        return CP_BOARD_KIND_TRACK;
    case 3U:
        cp_board_read_track(builder, true);
        return CP_BOARD_KIND_TRACK;
    case 4U:
        cp_board_read_via(builder);
        return CP_BOARD_KIND_VIA;
    case 5U:
        cp_board_read_zone(builder, CP_BOARD_NONE);
        return CP_BOARD_KIND_ZONE;
    case 6U:
        cp_board_read_label(builder, NULL, &label);
        return CP_BOARD_KIND_LABEL;
    case 7U:
        builder->shared = true;
        cp_board_read_layer_table(builder);
        return CP_BOARD_KIND_NONE;
    default:
        builder->shared = (bool)(builder->shared || cp_board_token_is(builder, "net"));
        read_other(builder, CP_BOARD_NONE);
        return CP_BOARD_KIND_OTHER;
    }
}

uint32_t cp_board_first_record(const CpBoardCounts *before, CpBoardKind kind)
{
    switch (kind) {
    case CP_BOARD_KIND_FOOTPRINT:
        return before->footprints;
    case CP_BOARD_KIND_TRACK:
        return before->tracks;
    case CP_BOARD_KIND_VIA:
        return before->vias;
    case CP_BOARD_KIND_ZONE:
        return before->zones;
    case CP_BOARD_KIND_SHAPE:
        return before->shapes;
    case CP_BOARD_KIND_LABEL:
        return before->labels;
    case CP_BOARD_KIND_OTHER:
        return before->others;
    case CP_BOARD_KIND_PAD:
    case CP_BOARD_KIND_NONE:
    default:
        return 0U;
    }
}

void cp_board_read_items(CpBoardBuilder *builder, size_t stop)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END && !builder->full) {
        if (field == CP_BOARD_FIELD_LIST) {
            if (builder->open >= stop) {
                builder->broken = (bool)(builder->broken || builder->open != stop);
                return;
            }
            CpBoardItem item = {{CP_BOARD_KIND_NONE, 0U}, builder->open, 0U,
                                builder->counts};
            item.ref.kind = read_object(builder);
            item.ref.index = cp_board_first_record(&item.before, item.ref.kind);
            item.end = (uint32_t)builder->lexer.pos;
            cp_board_put_item(builder, &item);
        }
        field = cp_board_field_next(builder);
    }
    builder->broken = (bool)(builder->broken || (stop < builder->lexer.len && !builder->full));
}
