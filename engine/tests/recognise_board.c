#include "recognise_board.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    FIELDS = 10,
    FIELD = 256
};

static CpBoardText keep(TestBoard *b, const char *value)
{
    CpBoardText text = {0U, 0U};
    size_t len = strlen(value);
    if (b->used + len < sizeof b->text) {
        memcpy(b->text + b->used, value, len);
        text.start = (uint32_t)b->used;
        text.len = (uint32_t)len;
        b->used += len;
    }
    return text;
}

static size_t split(const char *line, size_t len, char fields[FIELDS][FIELD])
{
    size_t count = 1U;
    size_t used = 0U;
    memset(fields, 0, (size_t)FIELDS * (size_t)FIELD);
    for (size_t i = 0U; i < len; ++i) {
        if (line[i] == '|' && count < (size_t)FIELDS) {
            count++;
            used = 0U;
        } else if (used + 1U < (size_t)FIELD) {
            fields[count - 1U][used] = line[i];
            used++;
        }
    }
    return count;
}

static int32_t micro(const char *text, long other)
{
    return (int32_t)((text[0] == '\0' ? other : strtol(text, NULL, 10)) * 1000L);
}

static uint32_t net_of(TestBoard *b, const char *name)
{
    uint32_t count = b->index.net_count;
    size_t len = strlen(name);
    if (len == 0U) {
        return CP_BOARD_NONE;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        if (b->nets[i].name.len == len
            && memcmp(b->text + b->nets[i].name.start, name, len) == 0) {
            return i;
        }
    }
    if (count >= (uint32_t)TB_NETS) {
        return CP_BOARD_NONE;
    }
    b->nets[count].name = keep(b, name);
    b->index.net_count++;
    return count;
}

static void add_part(TestBoard *b, char fields[FIELDS][FIELD])
{
    char text[FIELD + 64];
    uint32_t at = b->index.counts.footprints;
    CpBoardFootprint *fp = &b->footprints[at];
    b->index.counts.footprints++;
    fp->reference = keep(b, fields[0]);
    fp->library_id = keep(b, fields[1]);
    fp->value = keep(b, fields[2]);
    (void)snprintf(text, sizeof text, "/%s/%08lx-0000-4000-8000-000000000000", fields[3],
                   (unsigned long)at);
    fp->path = keep(b, text);
    (void)snprintf(text, sizeof text, "%08lx-1111-4111-8111-111111111111", (unsigned long)at);
    fp->source.uuid = keep(b, text);
    fp->position.x = micro(fields[4], (long)(at % 20U) * 20000L);
    fp->position.y = micro(fields[5], (long)(at / 20U) * 20000L);
    fp->angle = strtod(fields[6], NULL);
    fp->first_pad = b->index.counts.pads;
}

static void add_pad(TestBoard *b, char fields[FIELDS][FIELD])
{
    uint32_t at = b->index.counts.pads;
    uint32_t part = b->index.counts.footprints - 1U;
    CpBoardFootprint *fp = &b->footprints[part];
    CpBoardPad *pad = &b->pads[at];
    CpBoardCopper *copper = &b->copper[at];
    long row = (long)(fp->pad_count % 2U);
    CpBoardPoint own;
    b->index.counts.pads++;
    b->index.counts.copper++;
    own.x = micro(fields[4], row * 6000L);
    own.y = micro(fields[5], (long)(fp->pad_count / 2U) * 1270L);
    fp->pad_count++;
    CpBoardPoint turned = cp_board_rotate(own, fp->angle);
    pad->number = keep(b, fields[0] + 1);
    pad->function = keep(b, fields[1]);
    pad->pin_type = keep(b, fields[2]);
    pad->net = net_of(b, fields[3]);
    pad->footprint = part;
    pad->type = fields[8][0] == 't' ? CP_BOARD_PAD_THRU_HOLE : CP_BOARD_PAD_SMD;
    pad->position.x = fp->position.x + turned.x;
    pad->position.y = fp->position.y + turned.y;
    pad->first_copper = at;
    pad->copper_count = 1U;
    copper->center = pad->position;
    copper->size.x = micro(fields[6], 600L);
    copper->size.y = micro(fields[7], 600L);
}

static void link_nets(TestBoard *b)
{
    uint32_t used = 0U;
    for (uint32_t net = 0U; net < b->index.net_count; ++net) {
        b->nets[net].first_item = used;
        for (uint32_t pad = 0U; pad < b->index.counts.pads; ++pad) {
            if (b->pads[pad].net == net) {
                b->net_items[used].kind = CP_BOARD_KIND_PAD;
                b->net_items[used].index = pad;
                used++;
                b->nets[net].pad_count++;
            }
        }
        b->nets[net].item_count = b->nets[net].pad_count;
    }
    b->index.net_item_count = used;
}

bool test_board_make(TestBoard *board, const char *source)
{
    static char fields[FIELDS][FIELD];
    memset(board, 0, sizeof *board);
    const char *line = source;
    while (*line != '\0') {
        const char *end = strchr(line, '\n');
        size_t len = end == NULL ? strlen(line) : (size_t)(end - line);
        bool pad = (bool)(line[0] == '.');
        if (board->index.counts.pads >= (uint32_t)TB_PADS
            || board->index.counts.footprints >= (uint32_t)TB_PARTS
            || (pad && board->index.counts.footprints == 0U)) {
            return false;
        }
        size_t count = split(line, len, fields);
        if (len > 0U && count < 3U) {
            return false;
        }
        if (len > 0U && pad) {
            add_pad(board, fields);
        } else if (len > 0U) {
            add_part(board, fields);
        }
        line += len + (end == NULL ? 0U : 1U);
    }
    link_nets(board);
    board->index.text = board->text;
    board->index.len = board->used;
    board->index.footprints = board->footprints;
    board->index.pads = board->pads;
    board->index.copper = board->copper;
    board->index.nets = board->nets;
    board->index.net_items = board->net_items;
    return (bool)(board->used < sizeof board->text);
}

void test_board_move(TestBoard *board, const char *reference, long x, long y)
{
    for (uint32_t i = 0U; i < board->index.counts.footprints; ++i) {
        CpBoardFootprint *fp = &board->footprints[i];
        if (!cp_board_text_is(&board->index, fp->reference, reference)) {
            continue;
        }
        int32_t dx = (int32_t)(x * 1000L) - fp->position.x;
        int32_t dy = (int32_t)(y * 1000L) - fp->position.y;
        fp->position.x += dx;
        fp->position.y += dy;
        for (uint32_t k = 0U; k < fp->pad_count; ++k) {
            board->pads[fp->first_pad + k].position.x += dx;
            board->pads[fp->first_pad + k].position.y += dy;
        }
    }
}
