#include "board_inspect_out.h"
#include "text.h"

enum {
    /* The longest text of a board in a reply, with its null byte. */
    TEXT_SHOWN = 129,
    TEXT_CAP = TEXT_SHOWN + 3,
    /* The space for the end of a page and of the reply. */
    END_BYTES = 40
};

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

/* The number of bytes of a character in the JSON text. */
static size_t shown_bytes(char value)
{
    if ((unsigned char)value < 32U) {
        return sizeof "\\u0000" - 1U;
    }
    return value == '"' || value == '\\' ? 2U : 1U;
}

/* Cut a text that is too long in JSON, and make it valid UTF-8: an escape in a
 * board can give any byte. complete is false for a text that is cut already. */
static void limit_text(char text[TEXT_CAP], bool complete)
{
    static const char dots[] = "...";
    size_t end = 0U;
    size_t shown = 0U;
    while (text[end] != '\0' && shown + shown_bytes(text[end]) < (size_t)TEXT_SHOWN) {
        shown += shown_bytes(text[end]);
        end++;
    }
    if (!complete || text[end] != '\0') {
        text[end] = '\0';
        remove_part(text);
        end = length(text);
        for (size_t i = 0U; i < sizeof dots; ++i) {
            text[end + i] = dots[i];
        }
    }
    size_t len = length(text);
    bool valid = cp_utf8_valid(text, len);
    for (size_t i = 0U; !valid && i < len; ++i) {
        text[i] = (char)((unsigned char)text[i] < 0x80U ? text[i] : '?');
    }
}

static void copy_text(const CpBoardReply *reply, CpBoardText value, char out[TEXT_CAP])
{
    bool complete = cp_board_text_copy(reply->index, value, out, (size_t)TEXT_SHOWN);
    limit_text(out, complete);
}

void cp_board_out_text(CpBoardReply *reply, const char *name, CpBoardText value)
{
    cp_board_json_field(&reply->json, name);
    cp_board_out_value(reply, value);
}

void cp_board_out_query(CpBoardReply *reply)
{
    const char *value = reply->question->text;
    char text[TEXT_CAP];
    size_t len = 0U;
    while (len + 1U < (size_t)TEXT_SHOWN && value[len] != '\0') {
        text[len] = value[len];
        len++;
    }
    text[len] = '\0';
    limit_text(text, (bool)(value[len] == '\0'));
    cp_board_json_field(&reply->json, "query");
    cp_board_json_string(&reply->json, text);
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

void cp_board_out_value(CpBoardReply *reply, CpBoardText value)
{
    char text[TEXT_CAP];
    copy_text(reply, value, text);
    cp_board_json_string(&reply->json, text);
}

static void layer_name(CpBoardReply *reply, CpBoardLayer layer)
{
    cp_board_out_value(reply, reply->index->layers[layer].name);
}

static void out_layer_count(CpBoardReply *reply, const char *name, CpBoardLayerSet layers)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < reply->index->layer_count; ++i) {
        count += cp_board_layer_has(layers, (CpBoardLayer)i) ? 1U : 0U;
    }
    cp_board_json_raw(&reply->json, ",\"");
    cp_board_json_raw(&reply->json, name);
    cp_board_json_raw(&reply->json, "_count\":");
    cp_board_json_uint(&reply->json, count);
}

void cp_board_out_layers(CpBoardReply *reply, const char *name, CpBoardLayerSet layers)
{
    const CpBoardIndex *index = reply->index;
    uint32_t first = 0U;
    bool comma = false;
    if (reply->brief) {
        out_layer_count(reply, name, layers);
        return;
    }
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
    cp_board_json_field(&reply->json, "pad");
    cp_board_json_string(&reply->json, name);
}

void cp_board_page_start(CpBoardReply *reply, CpBoardPage *page, const char *name,
                         uint32_t total)
{
    uint32_t from = reply->question->from;
    page->total = total;
    page->first = from < total ? from : total;
    page->position = page->first;
    page->measuring = false;
    page->started = false;
    cp_board_json_field(&reply->json, name);
    cp_board_json_first(&reply->json, "total");
    cp_board_json_uint(&reply->json, total);
    cp_board_out_uint(reply, "from", from);
    cp_board_json_field(&reply->json, "items");
    cp_board_json_raw(&reply->json, "[");
}

void cp_board_page_single(CpBoardPage *page)
{
    static const CpBoardPage one = {1U, 0U, 0U, {NULL, false, 0U}, false, false};
    *page = one;
}

/* The entry was measured. Return true if the reply has space for it. */
static bool entry_fits(CpBoardReply *reply, CpBoardPage *page)
{
    size_t most = reply->question->limit == 0U ? (size_t)CP_BOARD_REPLY_BYTES
        : (size_t)CP_BOARD_REPLY_MAX_BYTES;
    size_t end = reply->json.bytes;
    reply->json = page->before;
    page->measuring = false;
    return (bool)(end + (size_t)END_BYTES <= most);
}

bool cp_board_page_open(CpBoardReply *reply, CpBoardPage *page)
{
    uint32_t limit = reply->question->limit;
    if (page->measuring) {
        bool fits = entry_fits(reply, page);
        if (!fits && page->started) {
            return false;
        }
        reply->brief = (bool)!fits;
        cp_board_json_raw(&reply->json, page->started ? "," : "");
        page->started = true;
        return true;
    }
    reply->brief = false;
    page->position += page->started ? 1U : 0U;
    if (page->position >= page->total
        || (limit != 0U && page->position - page->first >= limit)) {
        return false;
    }
    page->before = reply->json;
    page->measuring = true;
    reply->json.out = NULL;
    return true;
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
