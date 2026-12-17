/* Disposable source-record trial. Trusted, size-limited fixture input only. */
#include <jv.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

enum { MAX_BYTES = 1048576, MAX_ROWS = 4096, MAX_ITEMS = 512, WIDTH = 64 };
typedef char Text[WIDTH];
typedef struct {
    Text id;
    Text name;
} Item;
typedef struct {
    Item items[MAX_ITEMS];
    size_t count;
} Index;
typedef struct {
    Index parts;
    Index nets;
    Index pins;
    Index links;
} Graph;
typedef struct {
    char bytes[MAX_BYTES + 1];
    Graph graph;
} Workspace;

static jv field(jv row, const char *key)
{
    return jv_object_get(jv_copy(row), jv_string(key));
}

/* Consume the value. The output is also safe for a space-separated pin list. */
static bool token(jv value, Text out)
{
    const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";
    if (jv_get_kind(value) != JV_KIND_STRING) {
        jv_free(value);
        return false;
    }
    const int length = jv_string_length_bytes(jv_copy(value));
    const char *text = jv_string_value(value);
    const bool valid = (bool)(length > 0 && length < WIDTH && strspn(text, alphabet) == (size_t)length);
    if (valid) {
        for (int i = 0; i <= length; ++i) {
            out[i] = text[i];
        }
    }
    jv_free(value);
    return valid;
}

static bool single(jv row, const char *key, Text out)
{
    jv values = field(row, key);
    if (jv_get_kind(values) != JV_KIND_ARRAY || jv_array_length(jv_copy(values)) != 1) {
        jv_free(values);
        return false;
    }
    return token(jv_array_get(values, 0), out);
}

static const char *lookup(const Index *index, const char *id)
{
    for (size_t i = 0; i < index->count; ++i) {
        if (strcmp(index->items[i].id, id) == 0) {
            return index->items[i].name;
        }
    }
    return NULL;
}

static bool insert(Index *index, const Item *item, bool unique_name)
{
    if (index->count >= MAX_ITEMS || lookup(index, item->id) != NULL) {
        return false;
    }
    for (size_t i = 0; unique_name && i < index->count; ++i) {
        if (strcmp(index->items[i].name, item->name) == 0) {
            return false;
        }
    }
    index->items[index->count] = *item;
    ++index->count;
    return true;
}

static bool named(jv row, const char *key, Index *index)
{
    Item item = {0};
    return (bool)(token(field(row, key), item.id) && token(field(row, "name"), item.name)
        && insert(index, &item, true));
}

/* Pin numbers in this trial have one to three decimal digits. */
static bool node_name(Text out, const char *ref, unsigned number)
{
    const size_t length = strlen(ref);
    const size_t digits = number >= 100U ? 3U : (number >= 10U ? 2U : 1U);
    if (length + digits + 2U > WIDTH) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        out[i] = ref[i];
    }
    out[length] = '.';
    for (size_t i = digits; i > 0U; --i) {
        out[length + i] = (char)('0' + (number % 10U));
        number /= 10U;
    }
    out[length + digits + 1U] = '\0';
    return true;
}

static bool pin(jv row, Graph *graph)
{
    Text owner = {0};
    Item item = {0};
    if (!token(field(row, "source_component_id"), owner)
        || !token(field(row, "source_port_id"), item.id)) {
        return false;
    }
    const char *ref = lookup(&graph->parts, owner);
    jv number = field(row, "pin_number");
    const double n = jv_get_kind(number) == JV_KIND_NUMBER ? jv_number_value(number) : 0.0;
    jv_free(number);
    if (ref == NULL || !(n >= 1.0 && n <= 999.0) || n != (double)(int)n) {
        return false;
    }
    return (bool)(node_name(item.name, ref, (unsigned)n) && insert(&graph->pins, &item, true));
}

static bool trace(jv row, Graph *graph)
{
    Item item = {0};
    return (bool)(single(row, "connected_source_port_ids", item.id)
        && single(row, "connected_source_net_ids", item.name)
        && lookup(&graph->pins, item.id) != NULL && lookup(&graph->nets, item.name) != NULL
        && insert(&graph->links, &item, false));
}

/* Three bounded passes allow any record order. Geometry is not connectivity. */
static bool accept(jv row, Graph *graph, int pass)
{
    Text type = {0};
    if (jv_get_kind(row) != JV_KIND_OBJECT || !token(field(row, "type"), type)
        || strstr(type, "error") != NULL) {
        return false;
    }
    if (strcmp(type, "source_component") == 0) {
        return (bool)(pass != 0 || named(row, "source_component_id", &graph->parts));
    }
    if (strcmp(type, "source_net") == 0) {
        return (bool)(pass != 0 || named(row, "source_net_id", &graph->nets));
    }
    if (strcmp(type, "source_port") == 0) {
        return (bool)(pass != 1 || pin(row, graph));
    }
    if (strcmp(type, "source_trace") == 0) {
        return (bool)(pass != 2 || trace(row, graph));
    }
    return (bool)(strncmp(type, "pcb_", 4) == 0 || strncmp(type, "schematic_", 10) == 0
        || strcmp(type, "source_group") == 0 || strcmp(type, "source_board") == 0);
}

static bool collect_pass(jv rows, int count, Graph *graph, int pass)
{
    for (int i = 0; i < count; ++i) {
        jv row = jv_array_get(jv_copy(rows), i);
        const bool valid = accept(row, graph, pass);
        jv_free(row);
        if (!valid) {
            return false;
        }
    }
    return true;
}

static bool collect(jv rows, Graph *graph)
{
    if (jv_get_kind(rows) != JV_KIND_ARRAY) {
        return false;
    }
    const int count = jv_array_length(jv_copy(rows));
    if (count < 1 || count > MAX_ROWS) {
        return false;
    }
    for (int pass = 0; pass < 3; ++pass) {
        if (!collect_pass(rows, count, graph, pass)) {
            return false;
        }
    }
    return (bool)(graph->pins.count > 0U && graph->links.count == graph->pins.count);
}

static bool emit(const Graph *graph)
{
    for (size_t i = 0; i < graph->links.count; ++i) {
        const Item *link = &graph->links.items[i];
        const char *node = lookup(&graph->pins, link->id);
        const char *net = lookup(&graph->nets, link->name);
        if (node == NULL || net == NULL || printf("%s %s\n", node, net) < 0) {
            return false;
        }
    }
    return fflush(stdout) == 0;
}

int main(void)
{
    static Workspace work;
    const size_t size = fread(work.bytes, 1U, sizeof(work.bytes), stdin);
    if (size == 0U || size > MAX_BYTES || ferror(stdin) != 0 || feof(stdin) == 0) {
        return 2;
    }
    jv records = jv_parse_sized(work.bytes, (int)size);
    const bool valid = collect(records, &work.graph);
    jv_free(records);
    if (!valid) {
        return 2;
    }
    return emit(&work.graph) ? 0 : 1;
}
