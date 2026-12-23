#include "measure_work.h"
#include <math.h>

/* The copper of a net after the edits of a fix.
 *
 * A fix must give the value that the rule has after its edits. The safest way is to measure
 * again: this file builds the copper of the net with the edits of CpMeasure.fix, and the rule
 * then uses the same functions as before. The copper uses the free end of the arrays, and
 * cp_measure_trial_end gives the space back. Filled copper does not change here: KiCad fills
 * the zones again later. */

static const CpBoardRef no_object = {CP_BOARD_KIND_NONE, 0U};

/* The edit of this object, or NULL. */
static const CpMeasureEdit *edit_of(const CpMeasure *m, CpBoardRef ref)
{
    for (uint32_t i = 0U; m->trial_on && i < m->fix.count; ++i) {
        if (m->edited[i].kind == ref.kind && m->edited[i].index == ref.index) {
            return &m->fix.edits[i];
        }
    }
    return NULL;
}

bool cp_measure_trial_box(const CpMeasure *m, CpBoardRef ref, CpBoardBox *box)
{
    const CpMeasureEdit *edit = edit_of(m, ref);
    CpBoardFacts facts;
    if (!cp_board_facts(m->index, ref, &facts)) {
        return false;
    }
    *box = facts.box;
    if (edit != NULL && edit->kind == CP_MEASURE_EDIT_WIDTH) {
        *box = cp_measure_larger_box(facts.box, edit->width);
    } else if (edit != NULL && ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardPoint by = cp_measure_apart(m->index->vias[ref.index].position, edit->at);
        box->min = cp_measure_moved(facts.box.min, by);
        box->max = cp_measure_moved(facts.box.max, by);
    }
    return true;
}

int32_t cp_measure_trial_width(const CpMeasure *m, uint32_t track)
{
    const CpBoardRef ref = {CP_BOARD_KIND_TRACK, track};
    const CpMeasureEdit *edit = edit_of(m, ref);
    return edit != NULL && edit->kind == CP_MEASURE_EDIT_WIDTH ? edit->width
                                                               : m->index->tracks[track].width;
}

bool cp_measure_trial_shapes(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer, CpGeomShapes *list)
{
    const uint32_t first = list->shape_count;
    const uint32_t points = list->point_count;
    const CpMeasureEdit *edit = edit_of(m, ref);
    if (edit != NULL && edit->kind == CP_MEASURE_EDIT_DELETE) {
        return true;
    }
    if (!cp_measure_shapes(m, ref, layer, list)) {
        return false;
    }
    if (edit != NULL && edit->kind == CP_MEASURE_EDIT_WIDTH) {
        for (uint32_t i = first; i < list->shape_count; ++i) {
            list->shapes[i].radius = edit->width / 2;
        }
    } else if (edit != NULL && ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardPoint by = cp_measure_apart(m->index->vias[ref.index].position, edit->at);
        for (uint32_t i = points; i < list->point_count; ++i) {
            list->points[i] = cp_measure_moved(list->points[i], by);
        }
    }
    return true;
}

/* ---- Meshes -------------------------------------------------------------------------- */

/* The copper of one net on one layer. */
typedef struct {
    uint32_t net;
    CpBoardLayer layer;
} Copper;

/* The edit adds a via to this net. */
static bool is_new_via(const CpMeasure *m, uint32_t edit, uint32_t net)
{
    return (bool)(m->fix.edits[edit].kind == CP_MEASURE_EDIT_VIA
                  && cp_board_net_find(m->index, m->fix.edits[edit].net) == net);
}

/* The edit adds a track to this copper. */
static bool is_new_track(const CpMeasure *m, uint32_t edit, Copper copper)
{
    const CpMeasureEdit *track = &m->fix.edits[edit];
    return (bool)(track->kind == CP_MEASURE_EDIT_TRACK
                  && cp_board_layer_find(m->index, track->layer) == copper.layer
                  && cp_board_net_find(m->index, track->net) == copper.net);
}

/* There is copper all around a round pad of this width, so the pad does not change the copper of
 * a plane. A new mesh of a large plane needs much time. */
static bool is_inside(const CpGeomMesh *mesh, CpBoardPoint at, int32_t width)
{
    enum { PLACES = 16, MORE = 5000 };
    const double radius = 0.5 * width + (double)MORE;
    bool inside = true;
    for (int i = 0; inside && i < (int)PLACES; ++i) {
        const double angle = 2.0 * 3.14159265358979323846 * i / (double)PLACES;
        const CpBoardPoint by = {(int32_t)lround(radius * cos(angle)),
                                 (int32_t)lround(radius * sin(angle))};
        int32_t part = 0;
        inside = (bool)(cp_geom_part_at(mesh, cp_measure_moved(at, by), &part) == CP_GEOM_OK
                        && part > 0);
    }
    return inside;
}

/* The edit changes the copper of the net on this layer. */
static bool changes(const CpMeasure *m, uint32_t edit, Copper copper, const CpGeomMesh *mesh)
{
    const CpMeasureEdit *change = &m->fix.edits[edit];
    const CpBoardRef ref = m->edited[edit];
    CpBoardFacts facts;
    if (is_new_via(m, edit, copper.net)) {
        return (bool)!is_inside(mesh, change->at, change->width);
    }
    if (ref.kind == CP_BOARD_KIND_NONE || !cp_board_facts(m->index, ref, &facts)
        || facts.net != copper.net || !cp_board_layer_has(facts.layers, copper.layer)) {
        return is_new_track(m, edit, copper);
    }
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &m->index->vias[ref.index];
        return (bool)(!is_inside(mesh, via->position, via->size)
                      || (change->kind == CP_MEASURE_EDIT_MOVE
                          && !is_inside(mesh, change->at, via->size)));
    }
    return true;
}

/* The copper of the net on this layer changes. */
static bool is_changed(const CpMeasure *m, Copper copper, const CpGeomMesh *mesh)
{
    bool changed = false;
    for (uint32_t i = 0U; !changed && i < m->fix.count; ++i) {
        changed = changes(m, i, copper, mesh);
    }
    return changed;
}

static CpGeomStatus add_all(CpMeasure *m, Copper copper, CpGeomMesh *mesh)
{
    const CpBoardNet *record = &m->index->nets[copper.net];
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < record->item_count; ++i) {
        cp_geom_shapes_clear(&m->others);
        if (!cp_measure_trial_shapes(m, m->index->net_items[record->first_item + i], copper.layer,
                                     &m->others)) {
            return CP_GEOM_FULL;
        }
        for (uint32_t k = 0U; status == CP_GEOM_OK && k < m->others.shape_count; ++k) {
            status = cp_geom_mesh_add(mesh, &m->others.shapes[k]);
        }
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < m->fix.count; ++i) {
        const CpMeasureEdit *edit = &m->fix.edits[i];
        const CpBoardPoint points[2] = {edit->at, edit->end};
        const bool track = is_new_track(m, i, copper);
        const CpGeomShape shape = {points, track ? 2U : 1U, edit->width / 2, false};
        status = track || is_new_via(m, i, copper.net) ? cp_geom_mesh_add(mesh, &shape) : status;
    }
    return status;
}

static bool build_layer(CpMeasure *m, Copper copper, CpGeomMesh *mesh)
{
    CpGeomStatus status = cp_geom_mesh_begin(mesh, &m->memory);
    if (status == CP_GEOM_OK) {
        status = add_all(m, copper, mesh);
        const CpGeomStatus last = cp_geom_mesh_finish(mesh);
        status = status == CP_GEOM_OK ? last : status;
    }
    return (bool)(status == CP_GEOM_OK);
}

/* ---- Vias ---------------------------------------------------------------------------- */

static bool add_link(CpMeasure *m, const CpGeomLink *link, uint32_t *count)
{
    const uint32_t place = m->link_count + m->trial_links + *count;
    if (place >= (uint32_t)CP_MEASURE_LINKS) {
        return false;
    }
    m->links[place] = *link;
    (*count)++;
    return true;
}

/* The links keep the order of the items of the net, and the new vias come last. */
static bool add_links(CpMeasure *m, uint32_t net, uint32_t *count)
{
    const CpBoardNet *record = &m->index->nets[net];
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        const CpMeasureEdit *edit = edit_of(m, ref);
        CpGeomLink link;
        if (!cp_geom_board_link(m->index, ref, &link)
            || (edit != NULL && edit->kind == CP_MEASURE_EDIT_DELETE)) {
            continue;
        }
        link.at = edit != NULL && ref.kind == CP_BOARD_KIND_VIA ? edit->at : link.at;
        if (!add_link(m, &link, count)) {
            return false;
        }
    }
    const uint32_t layers = m->index->copper_count >= (uint32_t)CP_GEOM_MAX_LAYERS
        ? UINT32_MAX : (1U << m->index->copper_count) - 1U;
    for (uint32_t i = 0U; i < m->fix.count; ++i) {
        /* As for a via of the board, the width is the circumference of the hole. */
        const CpMeasureEdit *edit = &m->fix.edits[i];
        const CpGeomLink link = {edit->at, layers,
                                 (int32_t)lround(3.14159265358979323846 * edit->drill)};
        if (is_new_via(m, i, net) && !add_link(m, &link, count)) {
            return false;
        }
    }
    return true;
}

/* ---- The net ------------------------------------------------------------------------- */

/* The edit fits this object of the board. */
static bool is_possible(const CpMeasureEdit *edit, CpBoardRef ref)
{
    const bool track = (bool)(ref.kind == CP_BOARD_KIND_TRACK);
    const bool via = (bool)(ref.kind == CP_BOARD_KIND_VIA);
    return edit->kind == CP_MEASURE_EDIT_DELETE ? (bool)(track || via)
        : edit->kind == CP_MEASURE_EDIT_WIDTH ? track : via;
}

/* Find the objects of the edits. New copper has none, but the board has its net. */
static bool find_objects(CpMeasure *m)
{
    for (uint32_t i = 0U; i < m->fix.count; ++i) {
        const CpMeasureEdit *edit = &m->fix.edits[i];
        const bool track = (bool)(edit->kind == CP_MEASURE_EDIT_TRACK);
        m->edited[i] = no_object;
        if ((track && cp_board_layer_find(m->index, edit->layer)
                 >= (CpBoardLayer)m->index->copper_count)
            || ((track || edit->kind == CP_MEASURE_EDIT_VIA)
                && cp_board_net_find(m->index, edit->net) == CP_BOARD_NONE)) {
            return false;
        }
        if (!track && edit->kind != CP_MEASURE_EDIT_VIA
            && (cp_board_uuid_find(m->index, edit->uuid, &m->edited[i]) != 1U
                || !is_possible(edit, m->edited[i]))) {
            return false;
        }
    }
    return true;
}

static bool build_net(CpMeasure *m, uint32_t net, CpGeomNet *result)
{
    const uint32_t layers = m->index->copper_count;
    const CpGeomMesh *old = &m->meshes[m->coppers[m->copper_of[net] - 1U].first_mesh];
    const uint32_t first = m->mesh_count + m->trial_meshes;
    const uint32_t state = m->state_count + m->trial_links * layers;
    CpGeomMesh *meshes = &m->meshes[first];
    uint32_t count = 0U;
    /* The second net comes after the first one. */
    m->trial_meshes += layers;
    if (first + layers > (uint32_t)CP_MEASURE_MESHES || !add_links(m, net, &count)
        || (uint64_t)count * layers + state > (uint64_t)CP_MEASURE_STATES) {
        return false;
    }
    for (uint32_t i = 0U; i < layers; ++i) {
        /* A copy of a mesh has the same triangles. So the net of the board is not ready until
         * cp_measure_net connects its vias again. */
        const Copper copper = {net, (CpBoardLayer)i};
        meshes[i] = old[i];
        if (is_changed(m, copper, &old[i]) && !build_layer(m, copper, &meshes[i])) {
            return false;
        }
    }
    const CpGeomNet geom = {
        .layers = meshes, .depth = m->depth, .layer_count = layers,
        .links = &m->links[m->link_count + m->trial_links], .link_count = count,
        .state = &m->states[state], .state_capacity = count * layers};
    *result = geom;
    m->trial_links += count;
    m->coppers[m->copper_of[net] - 1U].linked = false;
    return (bool)(cp_geom_net_init(result) == CP_GEOM_OK);
}

CpGeomNet *cp_measure_trial(CpMeasure *m, uint32_t net)
{
    cp_measure_trial_end(m);
    if (cp_measure_net(m, net) == NULL || !find_objects(m)) {
        return NULL;
    }
    m->trial_vertices = m->memory.vertices_used;
    m->trial_triangles = m->memory.triangles_used;
    m->trial_on = true;
    m->trial_kept = false;
    m->trial_links = 0U;
    m->trial_meshes = 0U;
    if (!build_net(m, net, &m->trial_geom)) {
        cp_measure_trial_end(m);
        return NULL;
    }
    return &m->trial_geom;
}

CpGeomNet *cp_measure_trial_more(CpMeasure *m, uint32_t net)
{
    /* The copper of a net that is new in the store would take the place of the first trial. */
    if (!m->trial_on || m->copper_of[net] == 0U || cp_measure_net(m, net) == NULL
        || !build_net(m, net, &m->trial_more)) {
        cp_measure_trial_end(m);
        return NULL;
    }
    return &m->trial_more;
}

void cp_measure_trial_end(CpMeasure *m)
{
    if (m->trial_on && !m->trial_kept) {
        m->memory.vertices_used = m->trial_vertices;
        m->memory.triangles_used = m->trial_triangles;
    }
    m->trial_on = false;
}

void cp_measure_trial_keep(CpMeasure *m)
{
    if (m->trial_on) {
        m->trial_kept = true;
        m->mesh_count += m->trial_meshes;
        m->link_count += m->trial_links;
        m->state_count += m->trial_links * m->index->copper_count;
        m->trial_meshes = 0U;
        m->trial_links = 0U;
    }
}
