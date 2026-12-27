/* Fuzz functions for the files of a fabrication package. */
#include <stdbool.h>
#include <stdlib.h>
#include "parts_fuzz.h"
#include "../src/drill_read.h"
#include "../src/fab_netlist.h"
#include "../src/fab_profile.h"
#include "../src/fab_table.h"
#include "../src/gerber_grid.h"

CpPartsFuzz cp_fuzz_fab_gerber;
CpPartsFuzz cp_fuzz_fab_drill;
CpPartsFuzz cp_fuzz_fab_netlist;
CpPartsFuzz cp_fuzz_fab_table;
CpPartsFuzz cp_fuzz_fab_profile;

/* These objects are too large for the process stack. */
static CpGerberStore store; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpGerberGrid grid; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* Stop the process, so that the fuzzer finds the fault. */
static void require(bool ok)
{
    if (!ok) {
        abort();
    }
}

static void check_store(void)
{
    uint32_t shape = 0U;
    for (size_t i = 0U; i < store.object_count; ++i) {
        const CpGerberObject *object = &store.objects[i];
        require((bool)(object->shape >= shape && object->shapes > 0U
                       && (size_t)object->shape + object->shapes <= store.shape_count));
        shape = object->shape + object->shapes;
    }
    for (size_t i = 0U; i < store.shape_count; ++i) {
        require((bool)(store.shapes[i].count > 0U && store.shapes[i].radius >= 0
                       && (size_t)store.shapes[i].first + store.shapes[i].count <= store.point_count));
    }
}

int cp_fuzz_fab_gerber(const CpFuzzInput *input, unsigned *sink)
{
    const char *data = input->data;
    size_t len = input->len;
    static CpGerberTables tables;
    static CpGerberHits hits;
    CpGerberFile file;
    CpGerberError error;
    cp_gerber_store_init(&store);
    if (!cp_gerber_read(data, len, 0U, &tables, &store, &file, &error)) {
        require((bool)(error.status != CP_GERBER_OK && error.message != NULL));
        return 0;
    }
    require((bool)(error.status == CP_GERBER_OK && !store.full));
    check_store();
    *sink ^= (unsigned)store.object_count;
    grid.steps = 0U;
    grid.incomplete = false;
    if (store.object_count == 0U || store.object_count > 2000U
        || !cp_gerber_grid_build(&grid, &store, 0U, store.object_count, 1000)) {
        return 0;
    }
    /* The position of a flash is a location that a search must find. */
    for (size_t i = 0U; i < store.object_count && i < 50U; ++i) {
        CpGerberProbe probe = {store.objects[i].a, store.objects[i].a, 0};
        bool found = false;
        cp_gerber_find(&grid, &probe, 0, &hits);
        for (size_t j = 0U; j < hits.count; ++j) {
            found = (bool)(found || hits.objects[j] == i);
        }
        require((bool)(found || grid.incomplete
                       || cp_gerber_probe_gap(&grid, &probe, (uint32_t)i) > 0.0));
    }
    return 0;
}

int cp_fuzz_fab_drill(const CpFuzzInput *input, unsigned *sink)
{
    const char *data = input->data;
    size_t len = input->len;
    static CpDrillList list;
    CpGerberError error;
    list.count = 0U;
    bool read = cp_drill_read(data, len, 5U, &list, &error);
    require((bool)(read == (error.status == CP_GERBER_OK)));
    for (size_t i = 0U; i < list.count && read; ++i) {
        const CpDrillHole *hole = &list.holes[i];
        require((bool)(hole->diameter > 0 && hole->from >= 1U && hole->from < hole->to
                       && hole->file == 5U));
    }
    *sink ^= (unsigned)list.count;
    return 0;
}

int cp_fuzz_fab_netlist(const CpFuzzInput *input, unsigned *sink)
{
    const char *data = input->data;
    size_t len = input->len;
    static CpFabNetlist netlist;
    CpGerberError error;
    cp_gerber_store_init(&store);
    bool read = cp_fab_netlist_read(data, len, &store, &netlist, &error);
    require((bool)(read == (error.status == CP_GERBER_OK)));
    for (size_t i = 0U; i < netlist.count && read; ++i) {
        require((bool)(netlist.points[i].net_name < store.name_bytes && netlist.points[i].drill >= 0));
    }
    *sink ^= (unsigned)netlist.count;
    return 0;
}

int cp_fuzz_fab_table(const CpFuzzInput *input, unsigned *sink)
{
    const char *data = input->data;
    size_t len = input->len;
    static CpFabRow row;
    CpFabTable table;
    CpFabRowStatus status = CP_FAB_ROW_OK;
    cp_fab_table_init(&table, data, len);
    while (status == CP_FAB_ROW_OK) {
        size_t before = table.pos;
        status = cp_fab_table_next(&table, &row);
        require((bool)(table.pos <= len && (status != CP_FAB_ROW_OK || table.pos > before)
                       && row.count <= (size_t)CP_FAB_MAX_COLUMNS));
    }
    *sink ^= (unsigned)table.line;
    return 0;
}

int cp_fuzz_fab_profile(const CpFuzzInput *input, unsigned *sink)
{
    const char *data = input->data;
    size_t len = input->len;
    static CpJsonTree tree;
    static CpFabProfile profile;
    CpError error;
    cp_error_clear(&error);
    bool read = cp_fab_profile_read(data, len, &tree, &profile, &error);
    require((bool)(read == (error.status == CP_STATUS_OK)));
    *sink ^= (unsigned)read;
    return 0;
}
