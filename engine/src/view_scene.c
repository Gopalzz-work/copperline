#include "view_board.h"
#include "text.h"

enum {
    /* The space around a subject: a quarter of its size, but at least 1 mm. */
    MARGIN_PART = 4,
    MARGIN_MIN = 1000000,
    /* The space around the complete board. */
    BOARD_MARGIN_PART = 25
};

static bool fail(CpError *error, const char *reason, const char *message,
                 const char *recovery)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message, recovery);
    return false;
}

static CpViewArea no_area(void)
{
    CpViewArea area = {INT64_MAX, INT64_MAX, INT64_MIN, INT64_MIN};
    return area;
}

static bool is_empty(const CpViewArea *area)
{
    return (bool)(area->left > area->right || area->top > area->bottom);
}

static void include(CpViewArea *area, CpBoardBox box)
{
    if (box.min.x > box.max.x || box.min.y > box.max.y) {
        return;
    }
    area->left = box.min.x < area->left ? box.min.x : area->left;
    area->top = box.min.y < area->top ? box.min.y : area->top;
    area->right = box.max.x > area->right ? box.max.x : area->right;
    area->bottom = box.max.y > area->bottom ? box.max.y : area->bottom;
}

static void include_object(CpViewArea *area, const CpBoardIndex *index, CpBoardRef ref)
{
    CpBoardFacts facts;
    if (cp_board_facts(index, ref, &facts)) {
        include(area, facts.box);
    }
}

static void add_margin(CpViewArea *area, int64_t part)
{
    int64_t across = area->right - area->left;
    int64_t down = area->bottom - area->top;
    int64_t margin = (across > down ? across : down) / part;
    margin = margin < MARGIN_MIN ? MARGIN_MIN : margin;
    area->left -= margin;
    area->top -= margin;
    area->right += margin;
    area->bottom += margin;
}

static bool is_copper_shape(const CpBoardIndex *index, uint32_t at)
{
    return (bool)((uint32_t)index->shapes[at].layer < index->copper_count);
}

/* The area of the board outline, or of all copper and parts when there is
 * none. */
static CpViewArea board_area(const CpViewScene *scene, const CpBoardIndex *index)
{
    CpViewArea area = no_area();
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        if (index->shapes[i].layer == scene->edge && scene->edge != CP_BOARD_NO_LAYER) {
            include(&area, index->shapes[i].box);
        }
    }
    if (!is_empty(&area)) {
        return area;
    }
    const CpBoardKind kinds[4] = {CP_BOARD_KIND_FOOTPRINT, CP_BOARD_KIND_TRACK,
                                  CP_BOARD_KIND_VIA, CP_BOARD_KIND_ZONE};
    const uint32_t counts[4] = {index->counts.footprints, index->counts.tracks,
                                index->counts.vias, index->counts.zones};
    for (size_t k = 0U; k < 4U; ++k) {
        for (uint32_t i = 0U; i < counts[k]; ++i) {
            const CpBoardRef ref = {kinds[k], i};
            include_object(&area, index, ref);
        }
    }
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        if (is_copper_shape(index, i)) {
            include(&area, index->shapes[i].box);
        }
    }
    return area;
}

static bool find_part(CpViewScene *scene, const CpBoardIndex *index,
                      const CpViewRequest *request, CpViewArea *area, CpError *error)
{
    scene->part = cp_board_footprint_find(index, request->name, 0U);
    if (scene->part == CP_BOARD_NONE) {
        return fail(error, "object_not_found", "The board has no part with this reference.",
                    "Use the reference on the board, for example U3. 'copperline inspect' lists the parts.");
    }
    if (cp_board_footprint_find(index, request->name, scene->part + 1U) != CP_BOARD_NONE) {
        return fail(error, "object_ambiguous", "The board has more than one part with this reference.",
                    "Use --object with the UUID of the part.");
    }
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, scene->part};
    include_object(area, index, ref);
    scene->bottom_first = index->footprints[scene->part].bottom;
    return true;
}

static bool find_net(CpViewScene *scene, const CpBoardIndex *index,
                     const CpViewRequest *request, CpViewArea *area, CpError *error)
{
    scene->net = cp_board_net_find(index, request->name);
    if (scene->net == CP_BOARD_NONE) {
        return fail(error, "object_not_found", "The board has no net with this name.",
                    "Use the complete name, for example /Power/VDD. 'copperline inspect' lists the nets.");
    }
    const CpBoardNet *net = &index->nets[scene->net];
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        include_object(area, index, index->net_items[net->first_item + i]);
    }
    return true;
}

static bool is_bottom_layer(const CpBoardIndex *index, uint32_t layer)
{
    char name[4];
    (void)cp_board_text_copy(index, index->layers[layer].name, name, sizeof name);
    return (bool)(name[0] == 'B' && name[1] == '.');
}

/* True when an object is on layers of the bottom side only. The names of these
 * layers start with "B.". */
static bool only_bottom(const CpBoardIndex *index, CpBoardRef ref)
{
    CpBoardFacts facts;
    uint32_t bottom = 0U;
    uint32_t other = 0U;
    if (!cp_board_facts(index, ref, &facts)) {
        return false;
    }
    for (uint32_t i = 0U; i < index->layer_count; ++i) {
        if (cp_board_layer_has(facts.layers, (CpBoardLayer)i)) {
            bool is_bottom = is_bottom_layer(index, i);
            bottom += is_bottom ? 1U : 0U;
            other += is_bottom ? 0U : 1U;
        }
    }
    return (bool)(bottom > 0U && other == 0U);
}

static bool find_objects(CpViewScene *scene, const CpBoardIndex *index,
                         const CpViewRequest *request, CpViewArea *area, CpError *error)
{
    bool bottom = true;
    for (size_t i = 0U; i < request->object_count && i < (size_t)CP_VIEW_MAX_OBJECTS; ++i) {
        CpBoardRef *ref = &scene->objects[i];
        size_t found = cp_board_uuid_find(index, request->objects[i], ref);
        if (found == 0U) {
            return fail(error, "object_not_found", "The board has no object with this UUID.",
                        "Use a UUID from this board or from a KiCad finding for it.");
        }
        if (found > 1U) {
            return fail(error, "object_ambiguous", "More than one object has this UUID.",
                        "Save the board in KiCad to give each object its own UUID.");
        }
        include_object(area, index, *ref);
        bottom = (bool)(bottom && only_bottom(index, *ref));
        scene->object_count++;
    }
    scene->bottom_first = (bool)(bottom && scene->object_count > 0U);
    return true;
}

static bool find_subject(CpViewScene *scene, const CpBoardIndex *index,
                         const CpViewRequest *request, CpViewArea *area, CpError *error)
{
    bool found = true;
    *area = no_area();
    if (request->crop == CP_VIEW_PART) {
        found = find_part(scene, index, request, area, error);
    } else if (request->crop == CP_VIEW_NET) {
        found = find_net(scene, index, request, area, error);
    } else if (request->crop == CP_VIEW_OBJECTS) {
        found = find_objects(scene, index, request, area, error);
    } else if (request->crop == CP_VIEW_AREA) {
        *area = request->area;
        return true;
    } else {
        *area = board_area(scene, index);
    }
    if (found && is_empty(area)) {
        return fail(error, "nothing_to_draw", "The subject has no copper, line or area that can be drawn.",
                    "Select a part, net or object with a pad, track or shape.");
    }
    if (found) {
        add_margin(area, request->crop == CP_VIEW_BOARD ? BOARD_MARGIN_PART : MARGIN_PART);
    }
    return found;
}

static void set_layer(CpBoardLayerSet *set, uint32_t layer)
{
    if (layer < (uint32_t)CP_BOARD_MAX_LAYERS) {
        set->bits[layer / 64U] |= (uint64_t)1U << (layer % 64U);
    }
}

/* Read a list of copper layer names with commas. */
static bool find_layers(CpViewScene *scene, const CpBoardIndex *index, const char *names,
                        CpError *error)
{
    char name[CP_NAME_CAP];
    size_t len = 0U;
    for (size_t i = 0U; i < (size_t)CP_PATH_CAP; ++i) {
        bool end = (bool)(names[i] == ',' || names[i] == '\0');
        if (!end && len + 1U < sizeof name) {
            name[len] = names[i];
            len++;
            continue;
        }
        name[len] = '\0';
        CpBoardLayer layer = cp_board_layer_find(index, name);
        if (!end || layer == CP_BOARD_NO_LAYER || (uint32_t)layer >= index->copper_count) {
            return fail(error, "invalid_layer", "The board has no copper layer with this name.",
                        "Use names of copper layers with commas, for example F.Cu,In1.Cu.");
        }
        set_layer(&scene->copper, layer);
        len = 0U;
        if (names[i] == '\0') {
            return true;
        }
    }
    return fail(error, "invalid_layer", "The list of layers is too long.", "Use fewer layers.");
}

bool cp_view_scene_find(CpViewScene *scene, const CpBoardIndex *index,
                        const CpViewRequest *request, CpError *error)
{
    static const CpViewScene empty = {0};
    CpViewArea area = no_area();
    *scene = empty;
    scene->crop = request->crop;
    scene->part = CP_BOARD_NONE;
    scene->net = CP_BOARD_NONE;
    scene->note = request->note;
    scene->edge = cp_board_layer_find(index, "Edge.Cuts");
    for (uint32_t i = 0U; request->layers == NULL && i < index->copper_count; ++i) {
        set_layer(&scene->copper, i);
    }
    if (request->layers != NULL && !find_layers(scene, index, request->layers, error)) {
        return false;
    }
    if (!find_subject(scene, index, request, &area, error)) {
        return false;
    }
    if (request->side != CP_VIEW_SIDE_AUTO) {
        scene->bottom_first = (bool)(request->side == CP_VIEW_SIDE_BOTTOM);
    }
    scene->silk = cp_board_layer_find(index, scene->bottom_first ? "B.SilkS" : "F.SilkS");
    if (!cp_view_frame_fit(&scene->frame, &area, request->size)) {
        return fail(error, "invalid_area", "The size of the picture or the area is outside its limits.",
                    "Use a size from 400 to 1280 pixels and an area on the board.");
    }
    return true;
}

static bool on_copper(const CpViewScene *scene, CpBoardLayerSet layers)
{
    return cp_board_layer_overlap(layers, scene->copper);
}

static bool shows_shape(const CpViewScene *scene, const CpBoardShape *shape)
{
    CpBoardLayer layer = shape->layer;
    return (bool)(layer != CP_BOARD_NO_LAYER
                  && (layer == scene->silk || layer == scene->edge
                      || cp_board_layer_has(scene->copper, layer)));
}

bool cp_view_shows(const CpViewScene *scene, const CpBoardIndex *index, CpBoardRef ref)
{
    CpBoardFacts facts;
    if (!cp_board_facts(index, ref, &facts) || !cp_view_touches(&scene->frame, facts.box)) {
        return false;
    }
    if (ref.kind == CP_BOARD_KIND_FOOTPRINT) {
        return true;
    }
    if (ref.kind == CP_BOARD_KIND_SHAPE) {
        return shows_shape(scene, &index->shapes[ref.index]);
    }
    return (bool)(ref.kind != CP_BOARD_KIND_LABEL && ref.kind != CP_BOARD_KIND_OTHER
                  && on_copper(scene, facts.layers));
}

bool cp_view_has_pin_layer(const CpViewScene *scene, const CpBoardIndex *index, uint32_t part)
{
    const CpBoardFootprint *footprint = &index->footprints[part];
    bool pins = false;
    for (uint32_t i = 0U; i < footprint->pad_count; ++i) {
        CpBoardLayerSet layers = index->pads[footprint->first_pad + i].layers;
        for (uint32_t layer = 0U; layer < index->copper_count; ++layer) {
            pins = (bool)(pins || cp_board_layer_has(layers, (CpBoardLayer)layer));
        }
        if (on_copper(scene, layers)) {
            return true;
        }
    }
    return !pins;
}

CpBoardLayerSet cp_view_unfilled(const CpViewScene *scene, const CpBoardIndex *index,
                                 const CpBoardZone *zone)
{
    const CpBoardPolygon *fills = index->polygons + zone->first_polygon + zone->outline_count;
    CpBoardLayerSet filled = {{0U, 0U}};
    CpBoardLayerSet result = {{0U, 0U}};
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        set_layer(&filled, fills[i].layer);
    }
    for (size_t i = 0U; i < 2U; ++i) {
        result.bits[i] = zone->layers.bits[i] & scene->copper.bits[i] & ~filled.bits[i];
    }
    return result;
}

bool cp_view_is_subject(const CpViewScene *scene, const CpBoardIndex *index,
                        CpBoardRef ref)
{
    CpBoardFacts facts;
    for (size_t i = 0U; i < scene->object_count; ++i) {
        if (scene->objects[i].kind == ref.kind && scene->objects[i].index == ref.index) {
            return true;
        }
    }
    if (scene->part == CP_BOARD_NONE && scene->net == CP_BOARD_NONE
        && scene->object_count == 0U) {
        return false;
    }
    if (!cp_board_facts(index, ref, &facts)) {
        return false;
    }
    if (scene->net != CP_BOARD_NONE) {
        return (bool)(facts.net == scene->net);
    }
    for (size_t i = 0U; i < scene->object_count; ++i) {
        if (scene->objects[i].kind == CP_BOARD_KIND_FOOTPRINT
            && scene->objects[i].index == facts.footprint && ref.kind != CP_BOARD_KIND_FOOTPRINT) {
            return true;
        }
    }
    return (bool)(scene->part != CP_BOARD_NONE
                  && (ref.kind == CP_BOARD_KIND_FOOTPRINT ? ref.index : facts.footprint)
                      == scene->part);
}
