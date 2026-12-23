#include <stdio.h>
#include <string.h>
#include "../src/cp_limits.h"
#include "board_index_helpers.h"
#include "geom_board_testing.h"

static CpBoardPoint points[GT_VERTICES];
static CpGeomShape shapes[GT_SHAPES];
static CpGeomVertex vertices[GT_VERTICES];
static CpGeomTriangle triangles[2 * GT_VERTICES];
static CpGeomLine lines[2 * GT_VERTICES];
static CpGeomStep steps[4 * GT_VERTICES];
static CpGeomLinkState states[GT_LINKS * GT_LAYERS];
static const int64_t depth[GT_LAYERS] = {0, 200000, 1300000, 1500000};
static char work_path[CP_PATH_CAP];
static char scratch[GT_TEXT];

GeomBoardTest gt = {
    .list = {.shapes = shapes, .shape_capacity = GT_SHAPES, .points = points,
             .point_capacity = GT_VERTICES},
    .memory = {.vertices = vertices, .vertex_capacity = GT_VERTICES, .triangles = triangles,
               .triangle_capacity = 2 * GT_VERTICES, .lines = lines,
               .line_capacity = 2 * GT_VERTICES, .steps = steps,
               .step_capacity = 4 * GT_VERTICES}};

void gt_init(const char *work_directory)
{
    cp_error_clear(&gt.error);
    gt_check((bool)(snprintf(work_path, sizeof work_path, "%s/geom.kicad_pcb", work_directory)
                    > 0), "the path of the board");
}

void gt_close(void)
{
    cp_board_workspace_release(&gt.board);
}

void gt_check(bool ok, const char *label)
{
    if (!ok) {
        gt.failures++;
        printf("FAIL %s (reason %s: %s)\n", label, gt.error.reason, gt.error.message);
    }
}

bool gt_open_path(const char *path)
{
    if (!cp_board_workspace_open_indexed(&gt.board, path, 0U, &gt.error)) {
        return false;
    }
    if (!cp_board_read(gt.board.data, gt.board.len, NULL, &gt.info, &gt.error)
        || !cp_board_index_build(&gt.index, &gt.board, &gt.error)) {
        cp_board_workspace_release(&gt.board);
        return false;
    }
    return true;
}

bool gt_open(const char *body)
{
    int written = snprintf(scratch, sizeof scratch,
        "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
        "(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" power)\n"
        "(2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user))\n%s)\n", body);
    return (bool)(written > 0 && (size_t)written < sizeof scratch
                  && file_write(work_path, scratch, (size_t)written) && gt_open_path(work_path));
}

CpBoardRef gt_object(const char *uuid)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    if (cp_board_uuid_find(&gt.index, uuid, &ref) != 1U) {
        gt.failures++;
        printf("FAIL object %s is not in the index one time\n", uuid);
    }
    return ref;
}

uint32_t gt_net(const char *name)
{
    uint32_t found = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < gt.index.net_count; ++i) {
        if (cp_board_text_is(&gt.index, gt.index.nets[i].name, name)) {
            found = i;
        }
    }
    return found;
}

CpGeomStatus gt_object_mesh(const char *uuid, CpBoardLayer layer)
{
    cp_geom_memory_reset(&gt.memory);
    cp_geom_shapes_clear(&gt.list);
    CpGeomStatus status = cp_geom_board_shapes(&gt.index, gt_object(uuid), layer, &gt.list);
    CpGeomStatus started = cp_geom_mesh_begin(&gt.meshes[0], &gt.memory);
    status = status == CP_GEOM_OK ? started : status;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < gt.list.shape_count; ++i) {
        status = cp_geom_mesh_add(&gt.meshes[0], &gt.list.shapes[i]);
    }
    CpGeomStatus last = cp_geom_mesh_finish(&gt.meshes[0]);
    return status == CP_GEOM_OK ? last : status;
}

CpGeomStatus gt_net_meshes(const char *name)
{
    const uint32_t number = gt_net(name);
    CpGeomNet empty = {.layers = gt.meshes, .depth = depth, .layer_count = GT_LAYERS,
                       .links = gt.links, .state = states, .state_capacity = GT_LINKS * GT_LAYERS};
    CpGeomStatus status = CP_GEOM_OK;
    cp_geom_memory_reset(&gt.memory);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < (uint32_t)GT_LAYERS; ++i) {
        status = cp_geom_board_mesh(&gt.index, number, (CpBoardLayer)i, &gt.list, &gt.memory,
                                    &gt.meshes[i]);
    }
    gt.net = empty;
    if (status == CP_GEOM_OK) {
        status = cp_geom_board_links(&gt.index, number, gt.links, GT_LINKS, &gt.net.link_count);
    }
    return status == CP_GEOM_OK ? cp_geom_net_init(&gt.net) : status;
}

GtResult gt_measure(const char *from, const char *to)
{
    static CpGeomPort ports[2 * GT_PORTS];
    static CpGeomStop stops[64];
    GtResult result = {.path_status = CP_GEOM_NOT_READY, .neck_status = CP_GEOM_NOT_READY};
    uint32_t first = 0U;
    uint32_t second = 0U;
    result.path.stops = stops;
    result.path.stop_capacity = 64U;
    if (gt_net_meshes("A") != CP_GEOM_OK) {
        return result;
    }
    const CpBoardRef start = gt_object(from);
    const CpBoardRef end = gt_object(to);
    if (cp_geom_board_ports(&gt.index, start, &gt.list, ports, GT_PORTS, &first) != CP_GEOM_OK
        || cp_geom_board_ports(&gt.index, end, &gt.list, ports + first, GT_PORTS, &second)
            != CP_GEOM_OK) {
        return result;
    }
    const CpGeomEnds middles = {ports, first, ports + first, second};
    result.path_status = cp_geom_path(&gt.net, &middles, &result.path);
    if (cp_geom_board_exits(&gt.index, start, gt.meshes, &gt.list, ports, GT_PORTS, &first)
            != CP_GEOM_OK
        || cp_geom_board_exits(&gt.index, end, gt.meshes, &gt.list, ports + first, GT_PORTS,
                               &second) != CP_GEOM_OK) {
        return result;
    }
    const CpGeomEnds exits = {ports, first, ports + first, second};
    result.neck_status = cp_geom_neck(&gt.net, &exits, &result.neck);
    return result;
}
