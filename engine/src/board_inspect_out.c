#include "board_inspect_out.h"
#include "text.h"

enum {
    /* The longest text of a board in a reply, with its null byte. */
    TEXT_SHOWN = 129,
    TEXT_CAP = TEXT_SHOWN + 3,
    /* A page ends when less than this is left for the next entry. */
    ENTRY_BYTES = 400,
    /* The space for one long entry at the end of the largest reply. */
    LAST_ENTRY_BYTES = 4000
};

void cp_board_out_string(CpBoardReply *reply, const char *name, const char *value)
{
    cp_board_json_field(&reply->json, name);
    cp_board_json_string(&reply->json, value);
}

static size_t length(const char *text)
{
    size_t len = 0U;
    while (text[len] != '\0') {
        len++;
    }
    return len;
}

/* Remove a UTF-8 character that the limit cut in two. */
static void remove_part(char *text)
{
    size_t len = length(text);
    size_t start = len;
    while (start > 0U && ((unsigned char)text[start - 1U] & 0xC0U) == 0x80U) {
        start--;
    }
    if (start > 0U && !cp_utf8_valid(text + start - 1U, len - (start - 1U))) {
        text[start - 1U] = '\0';
    }
}

/* Copy a text of the board. JSON needs valid UTF-8, but an escape can give any
 * byte. */
static void copy_text(const CpBoardReply *reply, CpBoardText value, char out[TEXT_CAP])
{
    static const char dots[] = "...";
    if (!cp_board_text_copy(reply->index, value, out, (size_t)TEXT_SHOWN)) {
        remove_part(out);
        size_t end = length(out);
        for (size_t i = 0U; i < sizeof dots; ++i) {
            out[end + i] = dots[i];
        }
    }
    size_t len = length(out);
    bool valid = cp_utf8_valid(out, len);
    for (size_t i = 0U; !valid && i < len; ++i) {
        out[i] = (char)((unsigned char)out[i] < 0x80U ? out[i] : '?');
    }
}

void cp_board_out_text(CpBoardReply *reply, const char *name, CpBoardText value)
{
    char text[TEXT_CAP];
    copy_text(reply, value, text);
    cp_board_out_string(reply, name, text);
}

void cp_board_out_uint(CpBoardReply *reply, const char *name, uint32_t value)
{
    cp_board_json_field(&reply->json, name);
    cp_board_json_uint(&reply->json, value);
}

void cp_board_out_int(CpBoardReply *reply, const char *name, int32_t value)
{
    cp_board_json_field(&reply->json, name);
    cp_board_json_int(&reply->json, value);
}

void cp_board_out_bool(CpBoardReply *reply, const char *name, bool value)
{
    cp_board_json_field(&reply->json, name);
    cp_board_json_bool(&reply->json, value);
}

void cp_board_out_angle(CpBoardReply *reply, double value)
{
    cp_board_json_field(&reply->json, "angle");
    cp_board_json_angle(&reply->json, value);
}

void cp_board_out_position(CpBoardReply *reply, CpBoardPoint point)
{
    cp_board_out_int(reply, "x_nm", point.x);
    cp_board_out_int(reply, "y_nm", point.y);
}

void cp_board_out_point(CpBoardReply *reply, const char *name, CpBoardPoint point)
{
    cp_board_json_field(&reply->json, name);
    cp_board_json_first(&reply->json, "x_nm");
    cp_board_json_int(&reply->json, point.x);
    cp_board_out_int(reply, "y_nm", point.y);
    cp_board_json_raw(&reply->json, "}");
}

void cp_board_out_box(CpBoardReply *reply, CpBoardBox box)
{
    cp_board_json_field(&reply->json, "box");
    if (box.min.x > box.max.x) {
        cp_board_json_raw(&reply->json, "null");
        return;
    }
    cp_board_json_first(&reply->json, "min_x_nm");
    cp_board_json_int(&reply->json, box.min.x);
    cp_board_out_int(reply, "min_y_nm", box.min.y);
    cp_board_out_int(reply, "max_x_nm", box.max.x);
    cp_board_out_int(reply, "max_y_nm", box.max.y);
    cp_board_json_raw(&reply->json, "}");
}

static void layer_name(CpBoardReply *reply, CpBoardLayer layer)
{
    char text[TEXT_CAP];
    copy_text(reply, reply->index->layers[layer].name, text);
    cp_board_json_string(&reply->json, text);
}

void cp_board_out_layers(CpBoardReply *reply, const char *name, CpBoardLayerSet layers)
{
    const CpBoardIndex *index = reply->index;
    uint32_t first = 0U;
    bool comma = false;
    while (first < index->copper_count && cp_board_layer_has(layers, (CpBoardLayer)first)) {
        first++;
    }
    cp_board_json_field(&reply->json, name);
    cp_board_json_raw(&reply->json, "[");
    if (first == index->copper_count && first > 1U) {
        cp_board_json_string(&reply->json, "*.Cu");
        comma = true;
    } else {
        first = 0U;
    }
    for (uint32_t i = first; i < index->layer_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)) {
            cp_board_json_raw(&reply->json, comma ? "," : "");
            layer_name(reply, (CpBoardLayer)i);
            comma = true;
        }
    }
    cp_board_json_raw(&reply->json, "]");
}

void cp_board_out_layer(CpBoardReply *reply, const char *name, CpBoardLayer layer)
{
    cp_board_json_field(&reply->json, name);
    if (layer < reply->index->layer_count) {
        layer_name(reply, layer);
    } else {
        cp_board_json_raw(&reply->json, "null");
    }
}

void cp_board_out_net(CpBoardReply *reply, uint32_t net)
{
    if (net < reply->index->net_count) {
        cp_board_out_text(reply, "net", reply->index->nets[net].name);
    } else {
        cp_board_json_field(&reply->json, "net");
        cp_board_json_raw(&reply->json, "null");
    }
}

void cp_board_out_part(CpBoardReply *reply, uint32_t footprint)
{
    if (footprint < reply->index->counts.footprints) {
        cp_board_out_text(reply, "part", reply->index->footprints[footprint].reference);
    }
}

void cp_board_out_pad_name(CpBoardReply *reply, const CpBoardPad *pad)
{
    char part[TEXT_CAP];
    char number[TEXT_CAP];
    char name[2 * TEXT_CAP];
    copy_text(reply, reply->index->footprints[pad->footprint].reference, part);
    copy_text(reply, pad->number, number);
    size_t dot = length(part);
    size_t len = length(number);
    for (size_t i = 0U; i < dot; ++i) {
        name[i] = part[i];
    }
    name[dot] = '.';
    for (size_t i = 0U; i <= len; ++i) {
        name[dot + 1U + i] = number[i];
    }
    cp_board_out_string(reply, "pad", name);
}

void cp_board_page_start(CpBoardReply *reply, CpBoardPage *page, const char *name,
                         uint32_t total)
{
    uint32_t from = reply->question->from;
    page->total = total;
    page->first = from < total ? from : total;
    page->position = page->first;
    page->started = false;
    cp_board_json_field(&reply->json, name);
    cp_board_json_first(&reply->json, "total");
    cp_board_json_uint(&reply->json, total);
    cp_board_out_uint(reply, "from", from);
    cp_board_json_field(&reply->json, "items");
    cp_board_json_raw(&reply->json, "[");
}

bool cp_board_page_open(CpBoardReply *reply, CpBoardPage *page)
{
    uint32_t limit = reply->question->limit;
    uint32_t next = page->started ? page->position + 1U : page->first;
    size_t end = limit == 0U ? (size_t)CP_BOARD_REPLY_BYTES - (size_t)ENTRY_BYTES
        : (size_t)CP_BOARD_REPLY_MAX_BYTES - (size_t)LAST_ENTRY_BYTES;
    bool more = (bool)(next < page->total
        && (!page->started || reply->json.bytes < end)
        && (limit == 0U || next - page->first < limit));
    if (more) {
        cp_board_json_raw(&reply->json, page->started ? "," : "");
    }
    page->started = true;
    page->position = next;
    return more;
}

void cp_board_page_end(CpBoardReply *reply, CpBoardPage *page)
{
    cp_board_json_raw(&reply->json, "]");
    cp_board_json_field(&reply->json, "next");
    if (page->position < page->total) {
        cp_board_json_uint(&reply->json, page->position);
    } else {
        cp_board_json_raw(&reply->json, "null");
    }
    cp_board_json_raw(&reply->json, "}");
}
