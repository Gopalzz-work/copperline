#include "measure_return.h"
#include "measure_work.h"

/* The copper of the nets: meshes that stay until their net changes. */

/* ---- Needs ------------------------------------------------------------------- */

void cp_measure_reads(CpMeasure *m, unsigned reads)
{
    m->answer->needs.reads |= reads;
}

void cp_measure_reads_net(CpMeasure *m, uint32_t net)
{
    if (!m->alone && net < m->index->net_count) {
        cp_measure_need_net(&m->answer->needs, cp_measure_net_name(m->index, net));
    }
}

void cp_measure_reads_layer(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    if (!m->alone) {
        cp_measure_need_net(&m->answer->needs, cp_measure_layer_name(m->index, net, layer));
    }
}

void cp_measure_reads_pins(CpMeasure *m, uint32_t net)
{
    if (net < m->index->net_count) {
        cp_measure_need_net(&m->answer->needs, cp_measure_pins_name(m->index, net));
    }
}

/* The need of all parts includes each part. */
void cp_measure_reads_part(CpMeasure *m, uint32_t part)
{
    if (part < m->index->counts.footprints
        && (m->answer->needs.reads & (unsigned)CP_MEASURE_READ_PARTS) == 0U) {
        cp_measure_need_net(&m->answer->needs, cp_measure_part_name(m->index, part));
    }
}

void cp_measure_reads_area(CpMeasure *m, CpBoardLayerSet layers, CpBoardBox box)
{
    cp_measure_reads_area_of(m, CP_BOARD_NONE, layers, box);
}

void cp_measure_reads_area_of(CpMeasure *m, uint32_t net, CpBoardLayerSet layers, CpBoardBox box)
{
    if (!m->alone) {
        cp_measure_need_area(&m->answer->needs, layers, box);
        cp_measure_reads_strange(m, net, layers, box);
    }
}

/* ---- The store ---------------------------------------------------------------- */

void cp_measure_copper_reset(CpMeasure *m)
{
    cp_measure_clear(m->copper_of, sizeof m->copper_of / sizeof m->copper_of[0]);
    cp_measure_kept_reset(m);
    m->copper_count = 0U;
    m->mesh_count = 0U;
    m->link_count = 0U;
    m->state_count = 0U;
    m->solid_count = 0U;
    m->bare_count = 0U;
    m->planes.text = 0U;
    m->own.text = 0U;
    m->trial_on = false;
    cp_measure_pieces_reset(m);
    cp_geom_memory_reset(&m->memory);
}

static void forget_fills(CpMeasure *m)
{
    m->fill_count = 0U;
    m->fill_holes.mesh = NULL;
    cp_geom_memory_reset(&m->fill_memory);
}

void cp_measure_copper_start(CpMeasure *m)
{
    forget_fills(m);
    cp_measure_copper_reset(m);
}

static uint64_t text_of(const CpMeasure *m, uint64_t name)
{
    const CpMeasureNetSlot *slot = cp_measure_net_slot(&m->history, name);
    return slot != NULL ? slot->text : 0U;
}

/* Forget each layer that changed. */
static void check_layers(CpMeasure *m, CpMeasureCopper *copper)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const uint64_t text = text_of(m, cp_measure_layer_name(m->index, copper->net,
                                                               (CpBoardLayer)i));
        const uint32_t bit = copper->texts[i] == text && text != 0U ? 0U : 1U << i;
        copper->texts[i] = text;
        copper->built &= ~bit;
        copper->broken &= ~bit;
        copper->bored &= ~bit;
    }
}

/* The memory of a layer that changed is free only after a reset. */
void cp_measure_copper_round(CpMeasure *m)
{
    cp_measure_clear(m->copper_of, sizeof m->copper_of / sizeof m->copper_of[0]);
    cp_measure_kept_reset(m);
    cp_measure_pieces_reset(m); /* An object can have another place in the list of its net. */
    if (m->history.reads[0] == m->history.round) {
        /* The same text can be on other layers of the board now. */
        cp_measure_join_forget(&m->join);
        cp_measure_copper_start(m);
        return;
    }
    for (uint32_t i = 0U; i < m->copper_count; ++i) {
        CpMeasureCopper *copper = &m->coppers[i];
        const CpMeasureNetSlot *slot = cp_measure_net_slot(&m->history, copper->name);
        if (slot == NULL) {
            copper->text = 0U;
            continue;
        }
        copper->net = slot->net;
        m->copper_of[slot->net] = i + 1U;
        if (slot->text != copper->text) {
            copper->text = slot->text;
            copper->linked = false;
            copper->has_links = false;
            check_layers(m, copper);
        }
    }
}

/* The place for the copper of a net, or NULL if the store is full. */
static CpMeasureCopper *copper_of(CpMeasure *m, uint32_t net)
{
    if (m->copper_of[net] != 0U) {
        return &m->coppers[m->copper_of[net] - 1U];
    }
    cp_measure_trial_keep(m);
    if (m->copper_count >= (uint32_t)CP_MEASURE_COPPERS
        || m->index->copper_count > (uint32_t)CP_MEASURE_MESHES - m->mesh_count) {
        return NULL;
    }
    CpMeasureCopper *copper = &m->coppers[m->copper_count];
    cp_measure_zero(copper, sizeof *copper);
    copper->name = cp_measure_net_name(m->index, net);
    copper->text = text_of(m, copper->name);
    copper->net = net;
    copper->first_mesh = m->mesh_count;
    check_layers(m, copper);
    cp_measure_zero(&m->meshes[copper->first_mesh], m->index->copper_count * sizeof m->meshes[0]);
    m->mesh_count += m->index->copper_count;
    m->copper_count++;
    m->copper_of[net] = m->copper_count;
    return copper;
}

/* The same, and say it if the store is full. */
static CpMeasureCopper *need_copper(CpMeasure *m, uint32_t net)
{
    CpMeasureCopper *copper = net < m->index->net_count ? copper_of(m, net) : NULL;
    if (net < m->index->net_count && copper == NULL) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
    }
    return copper;
}

/* ---- Meshes -------------------------------------------------------------------- */

static bool has_machined(const CpMeasure *m, const CpMeasureCopper *copper, CpBoardLayer layer)
{
    const CpBoardNet *record = &m->index->nets[copper->net];
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpBoardFacts facts;
        if (cp_measure_is_machined(m->index, ref) && cp_board_facts(m->index, ref, &facts)
            && cp_board_layer_has(facts.layers, layer)) {
            return true;
        }
    }
    return false;
}

static bool build_mesh(CpMeasure *m, CpMeasureCopper *copper, CpBoardLayer layer)
{
    CpGeomMesh *mesh = &m->meshes[copper->first_mesh + layer];
    cp_measure_trial_keep(m);
    const CpGeomStatus status = cp_geom_board_mesh(m->index, copper->net, layer, &m->others,
                                                   &m->memory, mesh);
    const uint32_t bit = 1U << layer;
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    copper->built |= bit;
    copper->linked = false;
    copper->bored |= has_machined(m, copper, layer) ? bit : 0U;
    copper->broken |= mesh->hatched > 0U ? bit : copper->bored & bit;
    return true;
}

/* Copper of a net without a known shape. */
typedef struct {
    uint32_t net;
    unsigned kinds;
} Unknown;

static void say_unknown(CpMeasure *m, Unknown unknown)
{
    if ((unknown.kinds & ~m->unread) == 0U) {
        return;
    }
    const bool first = (bool)!m->answer->value.incomplete;
    cp_measure_unknown(m, unknown.kinds, "The copper of ");
    if (first) {
        cp_measure_say_net(m, unknown.net);
        cp_measure_say(m, " has a hatched shape or a counterbore.");
    }
}

static void check_mesh(CpMeasure *m, const CpMeasureCopper *copper, CpBoardLayer layer)
{
    if (m->unchecked) {
        return;
    }
    if ((copper->broken & (1U << layer)) != 0U) {
        /* The place of the other copper is not known. */
        const bool bored = (bool)((copper->bored & (1U << layer)) != 0U);
        const CpGeomMesh *mesh = &m->meshes[copper->first_mesh + layer];
        cp_measure_need_net(&m->answer->needs, cp_measure_layer_name(m->index, copper->net, layer));
        const bool open = (bool)(mesh->hatched > 0U);
        const Unknown unknown = {copper->net, (bored ? (unsigned)CP_MEASURE_STRANGE_CUT : 0U)
                                                  | (open ? (unsigned)CP_MEASURE_STRANGE_OPEN : 0U)};
        say_unknown(m, unknown);
    }
}

static bool read_layer(CpMeasure *m, CpMeasureCopper *copper, CpBoardLayer layer)
{
    const bool good = (bool)((copper->built & (1U << layer)) != 0U || build_mesh(m, copper, layer));
    cp_measure_step(m, CP_MEASURE_STEP_COPPER, good);
    if (good) {
        check_mesh(m, copper, layer);
    }
    return good;
}

const CpGeomMesh *cp_measure_mesh(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    if (net >= m->index->net_count || layer >= (CpBoardLayer)m->index->copper_count) {
        return NULL;
    }
    CpMeasureCopper *copper = need_copper(m, net);
    cp_measure_reads_layer(m, net, layer);
    return copper != NULL && read_layer(m, copper, layer) ? &m->meshes[copper->first_mesh + layer] : NULL;
}

/* ---- Meshes of the filled zones --------------------------------------------------- */

/* Add only the filled zones of the net, without teardrops. */
static CpGeomStatus build_fills(CpMeasure *m, CpMeasureLayerOf of, CpGeomMesh *mesh)
{
    const CpBoardNet *record = &m->index->nets[of.net];
    const uint32_t first = record->first_item + record->pad_count + record->track_count + record->via_count;
    CpGeomStatus status = cp_geom_mesh_begin(mesh, &m->fill_memory);
    if (status != CP_GEOM_OK) {
        return status;
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < record->zone_count; ++i) {
        const CpBoardRef ref = m->index->net_items[first + i];
        if (m->index->zones[ref.index].teardrop) {
            continue;
        }
        cp_geom_shapes_clear(&m->others);
        status = cp_geom_board_shapes(m->index, ref, of.layer, &m->others);
        for (uint32_t k = 0U; status == CP_GEOM_OK && k < m->others.shape_count; ++k) {
            status = cp_geom_mesh_add(mesh, &m->others.shapes[k]);
        }
    }
    const CpGeomStatus last = cp_geom_mesh_finish(mesh);
    return status == CP_GEOM_OK ? last : status;
}

/* The mesh from before. Without a text, the net has nothing on the layer that the history knows. */
static const CpGeomMesh *known_fills(const CpMeasure *m, uint64_t name, uint64_t text)
{
    const CpGeomMesh *mesh = NULL;
    for (uint32_t i = 0U; text != 0U && mesh == NULL && i < m->fill_count; ++i) {
        mesh = m->fills[i].name == name && m->fills[i].text == text ? &m->fills[i].mesh : NULL;
    }
    return mesh;
}

static CpGeomStatus add_fills(CpMeasure *m, CpMeasureLayerOf of)
{
    return m->fill_count < (uint32_t)CP_MEASURE_FILLS ? build_fills(m, of, &m->fills[m->fill_count].mesh) : CP_GEOM_FULL;
}

/* These meshes have their own memory. So they do not take the place of the copper, which is slow to read again, and they stay
 * when the memory of the copper starts again. If their memory is full, they go away one time for each answer. */
const CpGeomMesh *cp_measure_fill_mesh(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    if (cp_measure_mesh(m, net, layer) == NULL) {
        return NULL;
    }
    const uint64_t name = cp_measure_layer_name(m->index, net, layer);
    const uint64_t text = text_of(m, name);
    const CpGeomMesh *known = known_fills(m, name, text);
    if (known != NULL || m->full) {
        return known; /* After a full memory, the answer starts again or has no value. */
    }
    const CpMeasureLayerOf of = {net, layer};
    CpGeomStatus status = add_fills(m, of);
    if (status == CP_GEOM_FULL && !m->fills_again) {
        m->fills_again = true;
        forget_fills(m);
        status = add_fills(m, of);
    }
    if (status != CP_GEOM_OK) {
        forget_fills(m);
        cp_measure_geom_failed(m, status);
        return NULL;
    }
    CpMeasureFill *fill = &m->fills[m->fill_count];
    fill->name = name;
    fill->text = text;
    m->fill_count++;
    return &fill->mesh;
}

/* ---- Nets ----------------------------------------------------------------------- */

/* Read the vias and the plated holes of the net. */
static bool read_links(CpMeasure *m, CpMeasureCopper *copper)
{
    const CpBoardNet *record = &m->index->nets[copper->net];
    uint64_t text = copper->name;
    if (copper->has_links) {
        return true;
    }
    cp_measure_trial_keep(m);
    copper->first_link = m->link_count;
    copper->link_count = 0U;
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpGeomLink link;
        CpBoardFacts facts;
        if (!cp_geom_board_link(m->index, ref, &link) || !cp_board_facts(m->index, ref, &facts)) {
            continue;
        }
        if (m->link_count >= (uint32_t)CP_MEASURE_LINKS) {
            return false;
        }
        m->links[m->link_count] = link;
        m->link_boxes[m->link_count] = facts.box;
        m->link_items[m->link_count] = i;
        m->link_count++;
        copper->link_count++;
        text = cp_measure_mixed(text, ((uint64_t)link.layers << 32U) | (uint32_t)link.at.x);
        text = cp_measure_mixed(text, ((uint64_t)(uint32_t)link.width << 32U)
                                    | (uint32_t)link.at.y);
    }
    copper->links_text = text;
    copper->has_links = true;
    return true;
}

static bool add_links(CpMeasure *m, CpMeasureCopper *copper)
{
    const bool had = copper->has_links;
    if (!read_links(m, copper)) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    const uint64_t states = (uint64_t)copper->link_count * m->index->copper_count;
    if (had) {
        return true;
    }
    if (states > (uint64_t)CP_MEASURE_STATES - m->state_count) {
        copper->has_links = false;
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    copper->first_state = m->state_count;
    m->state_count += (uint32_t)states;
    return true;
}

CpGeomNet *cp_measure_net(CpMeasure *m, uint32_t net)
{
    CpMeasureCopper *copper = need_copper(m, net);
    if (copper == NULL) {
        return NULL;
    }
    cp_measure_reads_net(m, net);
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (!read_layer(m, copper, (CpBoardLayer)i)) {
            return NULL;
        }
    }
    if (copper->linked) {
        return &copper->geom;
    }
    if (!add_links(m, copper)) {
        return NULL;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        m->depth[i] = cp_measure_stack_middle(&m->stack, i);
    }
    const CpGeomNet empty = {
        .layers = &m->meshes[copper->first_mesh], .depth = m->depth,
        .layer_count = m->index->copper_count, .links = &m->links[copper->first_link],
        .link_count = copper->link_count, .state = &m->states[copper->first_state],
        .state_capacity = copper->link_count * m->index->copper_count};
    copper->geom = empty;
    const CpGeomStatus status = cp_geom_net_init(&copper->geom);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return NULL;
    }
    copper->linked = true;
    return &copper->geom;
}

/* The meshes of the other layers can be there from before, but do not use them. */
const CpGeomNet *cp_measure_plane_net(CpMeasure *m, uint32_t net, CpBoardLayerSet layers)
{
    CpMeasureCopper *copper = need_copper(m, net);
    if (copper == NULL) {
        return NULL;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)
            && !read_layer(m, copper, (CpBoardLayer)i)) {
            return NULL;
        }
    }
    if (!add_links(m, copper)) {
        return NULL;
    }
    const CpGeomNet geom = {
        .layers = &m->meshes[copper->first_mesh], .layer_count = m->index->copper_count,
        .links = &m->links[copper->first_link], .link_count = copper->link_count,
        .status = CP_GEOM_NOT_READY};
    copper->planes = geom;
    return &copper->planes;
}

/* Do not build the other layers: an outline there that KiCad cannot fill has no effect. */
CpGeomNet *cp_measure_layer_net(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    if (cp_measure_mesh(m, net, layer) == NULL) {
        return NULL;
    }
    CpMeasureCopper *copper = &m->coppers[m->copper_of[net] - 1U];
    CpGeomStatus status = CP_GEOM_OK;
    if (copper->linked) {
        status = cp_geom_net_layer(&copper->geom, layer, &copper->single);
    } else {
        m->depth[layer] = cp_measure_stack_middle(&m->stack, layer);
        const CpGeomNet single = {.layers = &m->meshes[copper->first_mesh + layer],
                                  .depth = &m->depth[layer], .layer_count = 1U};
        copper->single = single;
        status = cp_geom_net_init(&copper->single);
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return NULL;
    }
    return &copper->single;
}

CpBoardRef cp_measure_link_ref(const CpMeasure *m, uint32_t net, uint32_t link)
{
    const CpMeasureCopper *copper = &m->coppers[m->copper_of[net] - 1U];
    return m->index->net_items[m->index->nets[net].first_item
                               + m->link_items[copper->first_link + link]];
}

int32_t cp_measure_link_part(const CpGeomNet *geom, uint32_t link, uint32_t layer)
{
    const CpGeomLinkState *state = &geom->state[link * geom->layer_count + layer];
    return state->triangle >= 0 ? geom->layers[layer].triangles[state->triangle].part : 0;
}

/* ---- Shapes --------------------------------------------------------------------- */

bool cp_measure_shapes(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpGeomShapes *list)
{
    const uint32_t hatched = list->hatched;
    const CpGeomStatus status = cp_geom_board_shapes(m->index, ref, layer, list);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    if (!m->quiet && list->hatched > hatched) {
        cp_measure_unknown(m, CP_MEASURE_STRANGE_OPEN, "A shape on copper is hatched.");
    }
    return true;
}

/* ---- Copper that is not known --------------------------------------------------- */

/* Only a drawing and a pad with its own drawing can have such a shape. */
static bool can_be_unknown(const CpMeasure *m, CpBoardRef ref, CpBoardLayer layer)
{
    const CpBoardCopper *copper = ref.kind == CP_BOARD_KIND_PAD
        ? cp_board_copper_at(m->index, ref, layer) : NULL;
    return (bool)(ref.kind == CP_BOARD_KIND_SHAPE
                  || (copper != NULL && copper->primitive_count > 0U));
}

/* A hatched shape. */
static bool is_unknown(CpMeasure *m, CpBoardRef ref, CpBoardLayerSet layers)
{
    bool unknown = false;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        if (!cp_board_layer_has(layers, layer) || !can_be_unknown(m, ref, layer)) {
            continue;
        }
        cp_geom_shapes_clear(&m->others);
        const CpGeomStatus status = cp_geom_board_shapes(m->index, ref, layer, &m->others);
        if (status != CP_GEOM_OK) {
            cp_measure_geom_failed(m, status);
            return true;
        }
        unknown = (bool)(unknown || m->others.hatched > 0U);
    }
    return unknown;
}

/* Also look for a counterbore at some distance from the box, because its size is not known. */
void cp_measure_reads_copper(CpMeasure *m, uint32_t net, CpBoardLayerSet layers,
                             const CpBoardBox *box)
{
    const CpBoardNet *record = &m->index->nets[net];
    const CpBoardBox none = {{0, 0}, {0, 0}};
    const CpBoardBox wide = box == NULL ? none
        : cp_measure_larger_box(*box, (int64_t)CP_MEASURE_MACHINED_MORE);
    unsigned unknown = 0U;
    for (uint32_t i = 0U; box == NULL && i < m->index->copper_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)) {
            cp_measure_reads_layer(m, net, (CpBoardLayer)i);
        }
    }
    if (box != NULL) {
        cp_measure_reads_area_of(m, net, layers, *box);
    }
    for (uint32_t i = 0U; !m->unchecked && i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts) || !cp_board_layer_overlap(facts.layers, layers)
            || (box != NULL && !cp_measure_boxes_touch(facts.box, wide))) {
            continue;
        }
        const bool inside = (bool)(box == NULL || cp_measure_boxes_touch(facts.box, *box));
        unknown |= cp_measure_is_machined(m->index, ref) ? (unsigned)CP_MEASURE_STRANGE_CUT : 0U;
        unknown |= inside && is_unknown(m, ref, layers) ? (unsigned)CP_MEASURE_STRANGE_OPEN : 0U;
    }
    cp_measure_step(m, CP_MEASURE_STEP_COPPER, true);
    if (unknown != 0U) {
        say_unknown(m, (Unknown){net, unknown});
    }
}

/* The hole of a via or a pad, if it has a plating on this layer. */
static bool wall_of(const CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpMeasureHole *hole)
{
    CpGeomLink link;
    if (!cp_geom_board_link(m->index, ref, &link) || (link.layers & (1U << layer)) == 0U) {
        return false;
    }
    if (ref.kind == CP_BOARD_KIND_PAD) {
        return cp_measure_hole(m, ref.index, hole);
    }
    const CpGeomShape round = {hole->points, 1U, m->index->vias[ref.index].drill / 2, false};
    hole->points[0] = link.at;
    hole->shape = round;
    return true;
}

bool cp_measure_add_wall(const CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpGeomShapes *list)
{
    CpMeasureHole hole;
    return (bool)(!wall_of(m, ref, layer, &hole) || cp_measure_add_shape(list, &hole.shape));
}

/* The outline of a pad or via that a lower layer has too. */
static bool same_as_above(const CpMeasure *m, CpBoardRef ref, CpBoardLayer layer)
{
    const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, layer);
    return (bool)(copper != NULL && layer > 0U
                  && cp_board_copper_at(m->index, ref, (CpBoardLayer)(layer - 1U)) == copper);
}

bool cp_measure_all_shapes(CpMeasure *m, CpBoardRef ref, CpGeomShapes *list)
{
    const uint32_t first = list->shape_count;
    uint32_t last = first;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        /* A ring that is not there on one layer can be there on the next one. */
        if (same_as_above(m, ref, layer) && list->shape_count > last) {
            continue;
        }
        last = list->shape_count;
        if (!cp_measure_shapes(m, ref, layer, list)) {
            return false;
        }
    }
    /* A via can be without a ring on all layers. */
    for (uint32_t i = 0U; list->shape_count == first && i < m->index->copper_count; ++i) {
        if (!cp_measure_add_wall(m, ref, (CpBoardLayer)i, list)) {
            cp_measure_geom_failed(m, CP_GEOM_FULL);
            return false;
        }
    }
    return true;
}

/* ---- Copper without an outline -------------------------------------------------- */

bool cp_measure_text_near(const CpMeasure *m, CpBoardLayerSet layers, CpBoardBox box)
{
    if (cp_board_unmeasured(m->index, layers) == 0U) {
        return false;
    }
    for (uint32_t i = 0U; i < m->index->counts.labels; ++i) {
        const CpBoardLabel *label = &m->index->labels[i];
        if (!label->hidden && cp_board_layer_has(layers, label->layer)
            && cp_measure_boxes_touch(cp_measure_text_box(m->index, label), box)) {
            return true;
        }
    }
    for (uint32_t i = 0U; i < m->index->counts.others; ++i) {
        const CpBoardOther *other = &m->index->others[i];
        if (cp_board_layer_has(layers, other->layer) && cp_measure_has_copper(m->index, other)) {
            return true;
        }
    }
    return false;
}
