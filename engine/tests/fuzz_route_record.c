/* Fuzz mode "route-record" of copperline-fuzz-parser. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../src/route_record.h"
#include "parts_fuzz.h"

CpPartsFuzz cp_fuzz_route_record;

/* Each value has at most a small multiple of its bytes in the input, because each escape has six bytes at
 * most. */
enum { TEXT_CAP = 16 * 1024 * 1024, MEMORY_BYTES = 32 * 1024 * 1024 };

typedef union {
    uint64_t align;
    unsigned char bytes[MEMORY_BYTES];
} Memory;

static void write_all(const CpRouteRecord *record, char *out, size_t *len)
{
    CpSink sink;
    cp_sink_buffer(&sink, out, (size_t)TEXT_CAP);
    if (!cp_route_record_write(record, &sink)) {
        abort();
    }
    *len = sink.len;
}

/* A file that the reader accepts gives the same bytes after a second round. Each other file gives an empty
 * record. */
int cp_fuzz_route_record(const CpFuzzInput *input, unsigned *sink)
{
    static Memory memory; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpRouteRecord record; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char first[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static char second[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const CpRouteMemory space = {memory.bytes, sizeof memory.bytes};
    size_t len = 0U;
    size_t again = 0U;
    const CpRouteRecordState state = cp_route_record_parse(&record, input->data, input->len, "p.kicad_pcb", &space);
    *sink ^= (unsigned)state + record.object_count;
    if (state != CP_ROUTE_RECORD_GOOD) {
        if (record.route_count != 0U || record.object_count != 0U || record.name_count != 0U) {
            abort();
        }
        return 0;
    }
    write_all(&record, first, &len);
    if (cp_route_record_parse(&record, first, len, "p.kicad_pcb", &space) != CP_ROUTE_RECORD_GOOD) {
        abort();
    }
    write_all(&record, second, &again);
    if (again != len || memcmp(first, second, len) != 0) {
        abort();
    }
    return 0;
}
