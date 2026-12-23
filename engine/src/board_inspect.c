#include "board_inspect.h"
#include "board_index_build.h"
#include "board_inspect_out.h"
#include "text.h"

enum {
    /* The largest number of UUIDs in a reply, and the size of the reply after
     * which no other one follows. */
    UUIDS_SHOWN = 8,
    UUIDS_END = 1000
};

/* Start the answer: the question, and if there is something to show. */
static bool out_found(CpBoardReply *reply, bool found)
{
    static const char *const kinds[] = {
        "", "part", "pad", "net", "layer", "object", "list"
    };
    cp_board_json_field(&reply->json, "selection");
    cp_board_json_first(&reply->json, "kind");
    cp_board_json_string(&reply->json, kinds[reply->question->ask]);
    cp_board_out_query(reply);
    cp_board_out_bool(reply, "found", found);
    return found;
}

/* True for a pad that has no copper, for example an opening for paste or a hole
 * as large as its pad. If a layer of the board is not known, nobody can say it. */
static bool without_copper(const CpBoardIndex *index, uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    if (index->missing_layers > 0U || index->copper_count == 0U) {
        return false;
    }
    for (uint32_t i = 0U; i < index->copper_count; ++i) {
        if (cp_board_copper_state(index, ref, (CpBoardLayer)i) != CP_BOARD_COPPER_NONE) {
            return false;
        }
    }
    return true;
}

static void out_part_pads(CpBoardReply *reply, const CpBoardFootprint *footprint)
{
    CpBoardPage page;
    cp_board_page_start(reply, &page, "pads", footprint->pad_count);
    while (cp_board_page_open(reply, &page)) {
        uint32_t record = footprint->first_pad + page.position;
        const CpBoardPad *pad = &reply->index->pads[record];
        cp_board_json_raw(&reply->json, "{\"kind\":\"pad\"");
        cp_board_out_text(reply, "number", pad->number);
        cp_board_out_net(reply, pad->net);
        if (without_copper(reply->index, record)) {
            cp_board_out_bool(reply, "copper", false);
        }
        cp_board_out_position(reply, pad->position);
        cp_board_json_raw(&reply->json, "}");
    }
    cp_board_page_end(reply, &page);
}

/* A board can use a reference more than one time. Show the first part, and the
 * UUIDs of the parts for --object. */
static void answer_part(CpBoardReply *reply)
{
    const CpBoardIndex *index = reply->index;
    const char *text = reply->question->text;
    uint32_t first = cp_board_footprint_find(index, text, 0U);
    uint32_t matches = 0U;
    if (!out_found(reply, (bool)(first != CP_BOARD_NONE))) {
        return;
    }
    for (uint32_t i = first; i != CP_BOARD_NONE;
         i = cp_board_footprint_find(index, text, i + 1U)) {
        matches++;
    }
    cp_board_out_uint(reply, "matches", matches);
    if (matches > 1U) {
        uint32_t record = first;
        cp_board_json_field(&reply->json, "uuids");
        cp_board_json_raw(&reply->json, "[");
        for (uint32_t i = 0U; i < matches && i < (uint32_t)UUIDS_SHOWN
             && (i == 0U || reply->json.bytes < (size_t)UUIDS_END); ++i) {
            cp_board_json_raw(&reply->json, i > 0U ? "," : "");
            cp_board_out_value(reply, index->footprints[record].source.uuid);
            record = cp_board_footprint_find(index, text, record + 1U);
        }
        cp_board_json_raw(&reply->json, "]");
    }
    cp_board_out_footprint(reply, first);
    out_part_pads(reply, &index->footprints[first]);
}

/* A search for all pads with a reference and a number. A reference or a number
 * can have a dot too, so the text can name different pads: "J3.A.B" is the pad
 * "A.B" of "J3" and the pad "B" of "J3.A". next is the text after the last dot
 * that was a separator. */
typedef struct {
    char reference[CP_PATH_CAP];
    const char *text;
    size_t next;
    uint32_t footprint;
    uint32_t pad;
} PadSearch;

static void start_search(PadSearch *search, const char *text)
{
    search->text = text;
    search->next = 0U;
    search->footprint = CP_BOARD_NONE;
    search->pad = CP_BOARD_NONE;
}

/* Split the text at the next dot. */
static bool next_split(const CpBoardIndex *index, PadSearch *search)
{
    size_t i = search->next;
    while (i < sizeof search->reference && search->text[i] != '.' && search->text[i] != '\0') {
        search->reference[i] = search->text[i];
        i++;
    }
    if (i >= sizeof search->reference || search->text[i] == '\0') {
        return false;
    }
    search->reference[i] = '\0';
    search->next = i + 1U;
    search->pad = CP_BOARD_NONE;
    search->footprint = cp_board_footprint_find(index, search->reference, 0U);
    /* The next split has this dot in its reference. */
    search->reference[i] = '.';
    return true;
}

/* Move to the next pad, also in the next footprint with the same reference. */
static bool next_pad(const CpBoardIndex *index, PadSearch *search)
{
    uint32_t first = search->pad == CP_BOARD_NONE ? 0U : search->pad + 1U;
    while (search->footprint != CP_BOARD_NONE) {
        search->pad = cp_board_pad_find(index, search->footprint,
                                        search->text + search->next, first);
        if (search->pad != CP_BOARD_NONE) {
            return true;
        }
        first = 0U;
        search->reference[search->next - 1U] = '\0';
        search->footprint = cp_board_footprint_find(index, search->reference,
                                                    search->footprint + 1U);
        search->reference[search->next - 1U] = '.';
    }
    return false;
}

static bool next_match(const CpBoardIndex *index, PadSearch *search)
{
    bool found = next_pad(index, search);
    while (!found && next_split(index, search)) {
        found = next_pad(index, search);
    }
    return found;
}

static void answer_pad(CpBoardReply *reply)
{
    const char *text = reply->question->text;
    PadSearch search;
    CpBoardPage page;
    uint32_t position = 0U;
    uint32_t count = 0U;
    start_search(&search, text);
    while (next_match(reply->index, &search)) {
        count++;
    }
    if (!out_found(reply, (bool)(count > 0U))) {
        return;
    }
    start_search(&search, text);
    cp_board_page_start(reply, &page, "pads", count);
    while (cp_board_page_open(reply, &page)) {
        while (position <= page.position && next_match(reply->index, &search)) {
            position++;
        }
        CpBoardRef ref = {CP_BOARD_KIND_PAD, search.pad};
        cp_board_out_object(reply, ref);
    }
    cp_board_page_end(reply, &page);
}

static void out_net_counts(CpBoardReply *reply, const CpBoardNet *net)
{
    cp_board_out_uint(reply, "pads", net->pad_count);
    cp_board_out_uint(reply, "tracks", net->track_count);
    cp_board_out_uint(reply, "vias", net->via_count);
    cp_board_out_uint(reply, "zones", net->zone_count);
    cp_board_out_uint(reply, "shapes", net->shape_count);
}

static void answer_net(CpBoardReply *reply)
{
    const CpBoardIndex *index = reply->index;
    uint32_t record = cp_board_net_find(index, reply->question->text);
    CpBoardPage page;
    if (!out_found(reply, (bool)(record != CP_BOARD_NONE))) {
        return;
    }
    const CpBoardNet *net = &index->nets[record];
    out_net_counts(reply, net);
    cp_board_page_start(reply, &page, "items", net->item_count);
    while (cp_board_page_open(reply, &page)) {
        cp_board_out_item(reply, index->net_items[net->first_item + page.position]);
    }
    cp_board_page_end(reply, &page);
}

static void out_layer_row(CpBoardReply *reply, CpBoardLayer layer)
{
    static const char *const types[] = {"signal", "power", "mixed", "jumper", "other"};
    const CpBoardLayerRow *row = &reply->index->layers[layer];
    if (row->user_name.len > 0U) {
        cp_board_out_text(reply, "user_name", row->user_name);
    }
    cp_board_out_bool(reply, "copper", (bool)(layer < reply->index->copper_count));
    if (layer < reply->index->copper_count) {
        cp_board_json_field(&reply->json, "type");
        cp_board_json_string(&reply->json, types[row->type]);
    }
}

/* Count the records of a kind on a layer. */
static uint32_t count_on(CpBoardKind kind, const CpBoardIndex *index, CpBoardLayer layer)
{
    uint32_t total = cp_board_kind_count(index, kind);
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < total; ++i) {
        CpBoardRef ref = {kind, i};
        CpBoardFacts facts;
        bool primitive = (bool)(kind == CP_BOARD_KIND_SHAPE
                                && index->shapes[i].parent.kind == CP_BOARD_KIND_PAD);
        if (!primitive && cp_board_facts(index, ref, &facts)
            && cp_board_layer_has(facts.layers, layer)) {
            count++;
        }
    }
    return count;
}

static void answer_layer(CpBoardReply *reply)
{
    static const CpBoardKind kinds[] = {
        CP_BOARD_KIND_PAD, CP_BOARD_KIND_TRACK, CP_BOARD_KIND_VIA, CP_BOARD_KIND_ZONE,
        CP_BOARD_KIND_SHAPE, CP_BOARD_KIND_LABEL, CP_BOARD_KIND_OTHER
    };
    static const char *const names[] = {
        "pads", "tracks", "vias", "zones", "shapes", "texts", "others"
    };
    CpBoardLayer layer = cp_board_layer_find(reply->index, reply->question->text);
    if (!out_found(reply, (bool)(layer != (CpBoardLayer)CP_BOARD_NO_LAYER))) {
        return;
    }
    cp_board_out_layer(reply, "layer", layer);
    out_layer_row(reply, layer);
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        cp_board_out_uint(reply, names[i], count_on(kinds[i], reply->index, layer));
    }
    if (layer < reply->index->copper_count) {
        CpBoardLayerSet one = {{0U, 0U}};
        cp_board_layer_add(&one, layer);
        cp_board_out_uint(reply, "unmeasured_copper", cp_board_unmeasured(reply->index, one));
    }
}

static void answer_object(CpBoardReply *reply)
{
    CpBoardPage page;
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    size_t matches = cp_board_uuid_find(reply->index, reply->question->text, &ref);
    if (out_found(reply, (bool)(matches > 0U))) {
        cp_board_out_uint(reply, "matches", (uint32_t)matches);
        cp_board_json_field(&reply->json, "object");
        cp_board_page_single(&page);
        while (cp_board_page_open(reply, &page)) {
            cp_board_out_object(reply, ref);
        }
    }
}

typedef enum {
    LIST_PARTS = 0,
    LIST_NETS = 1,
    LIST_LAYERS = 2,
    LIST_ZONES = 3,
    LIST_UNKNOWN = 4
} List;

static List list_of(const char *text)
{
    static const char *const names[] = {"parts", "nets", "layers", "zones"};
    size_t i = 0U;
    while (i < sizeof names / sizeof names[0] && !cp_text_is(text, names[i])) {
        i++;
    }
    return (List)i;
}

bool cp_board_list_name(const char *text)
{
    return (bool)(list_of(text) != LIST_UNKNOWN);
}

static void out_list_part(CpBoardReply *reply, uint32_t record)
{
    const CpBoardFootprint *footprint = &reply->index->footprints[record];
    cp_board_json_raw(&reply->json, "{\"kind\":\"part\"");
    cp_board_out_text(reply, "part", footprint->reference);
    cp_board_out_text(reply, "value", footprint->value);
    cp_board_json_field(&reply->json, "side");
    cp_board_json_string(&reply->json, footprint->bottom ? "bottom" : "top");
    cp_board_out_position(reply, footprint->position);
    cp_board_out_angle(reply, footprint->angle);
    cp_board_out_uint(reply, "pads", footprint->pad_count);
    cp_board_json_raw(&reply->json, "}");
}

static void out_entry(CpBoardReply *reply, List list, const CpBoardPage *page)
{
    uint32_t record = page->position;
    CpBoardRef ref = {CP_BOARD_KIND_ZONE, record};
    switch (list) {
    case LIST_PARTS:
        out_list_part(reply, record);
        break;
    case LIST_NETS:
        cp_board_json_raw(&reply->json, "{\"kind\":\"net\"");
        cp_board_out_net(reply, record);
        out_net_counts(reply, &reply->index->nets[record]);
        cp_board_json_raw(&reply->json, "}");
        break;
    case LIST_LAYERS:
        cp_board_json_raw(&reply->json, "{\"kind\":\"layer\"");
        cp_board_out_layer(reply, "layer", (CpBoardLayer)record);
        out_layer_row(reply, (CpBoardLayer)record);
        cp_board_json_raw(&reply->json, "}");
        break;
    case LIST_ZONES:
    case LIST_UNKNOWN:
    default:
        cp_board_out_object(reply, ref);
        break;
    }
}

static void answer_list(CpBoardReply *reply)
{
    const CpBoardIndex *index = reply->index;
    const uint32_t totals[] = {
        index->counts.footprints, index->net_count, index->layer_count,
        index->counts.zones, 0U
    };
    List list = list_of(reply->question->text);
    CpBoardPage page;
    if (!out_found(reply, (bool)(list != LIST_UNKNOWN))) {
        return;
    }
    cp_board_page_start(reply, &page, "items", totals[list]);
    while (cp_board_page_open(reply, &page)) {
        out_entry(reply, list, &page);
    }
    cp_board_page_end(reply, &page);
}

static void answer(CpBoardReply *reply)
{
    switch (reply->question->ask) {
    case CP_BOARD_ASK_PART:
        answer_part(reply);
        break;
    case CP_BOARD_ASK_PAD:
        answer_pad(reply);
        break;
    case CP_BOARD_ASK_NET:
        answer_net(reply);
        break;
    case CP_BOARD_ASK_LAYER:
        answer_layer(reply);
        break;
    case CP_BOARD_ASK_OBJECT:
        answer_object(reply);
        break;
    case CP_BOARD_ASK_LIST:
    case CP_BOARD_ASK_NOTHING:
    default:
        answer_list(reply);
        break;
    }
    cp_board_json_raw(&reply->json, "}");
}

bool cp_board_answer(const CpBoardResult *result, const CpBoardIndex *index,
                     const CpBoardQuestion *question, CpSink *out)
{
    static const CpBoardHeading heading = {"copperline.board-query.v1", "inspect"};
    CpBoardReply reply;
    cp_board_json_init(&reply.json, out);
    reply.index = index;
    reply.question = question;
    reply.brief = false;
    if (cp_board_report_heading(&reply.json, &heading, result)) {
        answer(&reply);
    }
    return cp_board_json_finish(&reply.json);
}
