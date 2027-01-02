#include "measure_return.h"

/* CP_OBL_RETURN_GROUND_SPLITS: areas of the ground planes on one layer that do not connect.
 *
 * The mesh of a net on a layer gives its areas, also the small ones, such as a ground pad on
 * an outer layer. cp_measure_area_group joins those that vias connect to one area of another
 * plane. */

enum {
    AREAS = CP_MEASURE_PLACES + 1 /* The largest one, and a place for each other one. */
};

/* One area. size is that of all its pieces on the layer, in square nanometres. */
typedef struct {
    uint32_t net;
    uint32_t piece;
    int64_t size;
} Area;

/* The largest areas of a layer, the largest one first. */
typedef struct {
    Area list[AREAS];
    uint32_t count;
} Areas;

static void keep_area(Areas *areas, const Area *area)
{
    uint32_t place = areas->count < (uint32_t)AREAS ? areas->count : (uint32_t)AREAS - 1U;
    if (areas->count == (uint32_t)AREAS && areas->list[place].size >= area->size) {
        return;
    }
    while (place > 0U && areas->list[place - 1U].size < area->size) {
        areas->list[place] = areas->list[place - 1U];
        place--;
    }
    areas->list[place] = *area;
    areas->count += areas->count < (uint32_t)AREAS ? 1U : 0U;
}

/* The size of all pieces of a group, for its first piece. Otherwise -1, and also for a piece
 * without filled copper. */
static int64_t group_size(const CpMeasure *m, const CpGeomMesh *mesh, CpBoardLayer layer,
                          uint32_t piece)
{
    const uint32_t group = cp_measure_area_group(m, layer, piece);
    int64_t size = group != CP_BOARD_NONE ? 0 : -1;
    for (uint32_t i = 1U; i <= mesh->piece_count; ++i) {
        int64_t area = 0;
        if (group == CP_BOARD_NONE || cp_measure_area_group(m, layer, i) != group) {
            continue;
        }
        if (i < piece) {
            return -1;
        }
        size += cp_geom_part_area(mesh, (int32_t)i, &area) == CP_GEOM_OK ? area : 0;
    }
    return size;
}

static void read_areas(CpMeasure *m, uint32_t net, CpBoardLayer layer, Areas *areas)
{
    CpMeasureGround ground;
    if (!cp_measure_ground_vias(m, net, &ground) || (ground.planes & (1U << layer)) == 0U) {
        return;
    }
    const CpGeomMesh *mesh = &ground.net->layers[layer];
    for (uint32_t i = 1U; i <= mesh->piece_count; ++i) {
        const Area area = {net, i, group_size(m, mesh, layer, i)};
        if (area.size >= 0) {
            keep_area(areas, &area);
        }
    }
}

CpBoardPoint cp_measure_piece_point(const CpGeomMesh *mesh, uint32_t piece)
{
    CpBoardPoint point = {0, 0};
    double largest = -1.0;
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i];
        if (triangle->part != (int32_t)piece) {
            continue;
        }
        const CpBoardPoint a = mesh->vertices[triangle->vertex[0]].at;
        const CpBoardPoint b = mesh->vertices[triangle->vertex[1]].at;
        const CpBoardPoint c = mesh->vertices[triangle->vertex[2]].at;
        const double size = ((double)b.x - a.x) * ((double)c.y - a.y)
            - ((double)b.y - a.y) * ((double)c.x - a.x);
        if (size > largest) {
            largest = size;
            point.x = (int32_t)(((int64_t)a.x + b.x + c.x) / 3);
            point.y = (int32_t)(((int64_t)a.y + b.y + c.y) / 3);
        }
    }
    return point;
}

/* The number of areas of all ground nets on each layer. */
typedef struct {
    CpMeasureNetList grounds;
    uint32_t counts[CP_GEOM_MAX_LAYERS];
    uint32_t planes; /* The layers with a ground plane. */
    uint32_t worst;  /* The layer with the most areas. */
    uint32_t most;
} Splits;

static bool count_areas(CpMeasure *m, Splits *splits)
{
    for (uint32_t i = 0U; i < splits->grounds.count; ++i) {
        CpMeasureGround ground;
        if (!cp_measure_ground_vias(m, splits->grounds.nets[i], &ground)) {
            return false;
        }
        splits->planes |= ground.planes;
        for (uint32_t k = 0U; k < m->index->copper_count; ++k) {
            splits->counts[k] += (ground.planes & (1U << k)) == 0U ? 0U
                : cp_measure_area_count(m, splits->grounds.nets[i], (CpBoardLayer)k);
        }
    }
    for (uint32_t k = 0U; k < m->index->copper_count; ++k) {
        if (splits->counts[k] > splits->most) {
            splits->most = splits->counts[k];
            splits->worst = k;
        }
    }
    return true;
}

static void say_splits(CpMeasure *m, const Splits *splits)
{
    bool first = true;
    cp_measure_say_layer(m, (CpBoardLayer)splits->worst);
    cp_measure_say(m, " has ");
    cp_measure_say_count(m, splits->most, "area");
    cp_measure_say(m, " of ground that do not connect:");
    for (uint32_t i = 0U; i < splits->grounds.count; ++i) {
        const uint32_t count = cp_measure_area_count(m, splits->grounds.nets[i],
                                                     (CpBoardLayer)splits->worst);
        if (count > 0U) {
            cp_measure_say(m, first ? " " : ", ");
            cp_text_uint(&m->note, count);
            cp_measure_say(m, " of ");
            cp_measure_say_net(m, splits->grounds.nets[i]);
            first = false;
        }
    }
    cp_measure_say(m, ".");
}

/* A place in each area, but not in the largest one. */
static void place_areas(CpMeasure *m, const Splits *splits)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    Areas areas = {.count = 0U};
    for (uint32_t i = 0U; i < splits->grounds.count; ++i) {
        read_areas(m, splits->grounds.nets[i], (CpBoardLayer)splits->worst, &areas);
    }
    for (uint32_t i = 1U; i < areas.count; ++i) {
        const CpGeomMesh *mesh = cp_measure_mesh(m, areas.list[i].net, (CpBoardLayer)splits->worst);
        if (mesh != NULL) {
            const CpMeasurePlace place = {cp_measure_piece_point(mesh, areas.list[i].piece),
                                          (CpBoardLayer)splits->worst, none, none};
            cp_measure_place(m, &place);
        }
    }
    m->answer->value.places_cut = (bool)(m->answer->value.places_cut
                                         || splits->most > (uint32_t)AREAS);
}

void cp_measure_splits(CpMeasure *m)
{
    Splits splits = {.planes = 0U};
    cp_measure_grounds(m, &splits.grounds);
    if (!cp_measure_planes_known(m) || splits.grounds.count == 0U || !count_areas(m, &splits)) {
        return;
    }
    if (splits.planes == 0U) {
        cp_measure_examined(m, splits.grounds.count);
        cp_measure_absent(m, "No layer has a ground plane.");
        return;
    }
    cp_measure_examined(m, splits.most);
    cp_measure_count(m, splits.most - 1U);
    if (splits.most > 1U) {
        say_splits(m, &splits);
        place_areas(m, &splits);
    }
}
