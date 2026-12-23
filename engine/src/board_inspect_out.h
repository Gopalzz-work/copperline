#ifndef COPPERLINE_BOARD_INSPECT_OUT_H
#define COPPERLINE_BOARD_INSPECT_OUT_H

#include <stdbool.h>
#include <stdint.h>
#include "board_index.h"
#include "board_inspect.h"
#include "board_json.h"

/* The parts of an answer about a board. Each function writes one member of the
 * current object, with its comma. */
typedef struct {
    CpBoardJson json;
    const CpBoardIndex *index;
    const CpBoardQuestion *question;
} CpBoardReply;

void cp_board_out_string(CpBoardReply *reply, const char *name, const char *value);
/* Write a text of the board. A very long text ends with "...". */
void cp_board_out_text(CpBoardReply *reply, const char *name, CpBoardText value);
void cp_board_out_uint(CpBoardReply *reply, const char *name, uint32_t value);
void cp_board_out_int(CpBoardReply *reply, const char *name, int32_t value);
void cp_board_out_bool(CpBoardReply *reply, const char *name, bool value);
void cp_board_out_angle(CpBoardReply *reply, double value);
/* Write "x_nm" and "y_nm". */
void cp_board_out_position(CpBoardReply *reply, CpBoardPoint point);
/* Write an object with "x_nm" and "y_nm". */
void cp_board_out_point(CpBoardReply *reply, const char *name, CpBoardPoint point);
/* Write a box, or null for an empty box. */
void cp_board_out_box(CpBoardReply *reply, CpBoardBox box);
/* Write a list of layer names. "*.Cu" is every copper layer. */
void cp_board_out_layers(CpBoardReply *reply, const char *name, CpBoardLayerSet layers);
/* Write the name of a layer or of a net, or null. */
void cp_board_out_layer(CpBoardReply *reply, const char *name, CpBoardLayer layer);
void cp_board_out_net(CpBoardReply *reply, uint32_t net);
/* Write the reference of a footprint, if there is one. */
void cp_board_out_part(CpBoardReply *reply, uint32_t footprint);
/* Write "pad": "U3.12". */
void cp_board_out_pad_name(CpBoardReply *reply, const CpBoardPad *pad);

/* Write the entries of a long list:
 *     cp_board_page_start(reply, &page, name, total);
 *     while (cp_board_page_open(reply, &page)) { write entry page.position; }
 *     cp_board_page_end(reply, &page); */
typedef struct {
    uint32_t total;
    uint32_t first;
    uint32_t position;
    bool started;
} CpBoardPage;

void cp_board_page_start(CpBoardReply *reply, CpBoardPage *page, const char *name,
                         uint32_t total);
/* Move to the next entry. Return false at the end of the page. */
bool cp_board_page_open(CpBoardReply *reply, CpBoardPage *page);
void cp_board_page_end(CpBoardReply *reply, CpBoardPage *page);

/* Write an object with all facts of one record. */
void cp_board_out_object(CpBoardReply *reply, CpBoardRef ref);
/* Write the facts of a footprint into the current object. */
void cp_board_out_footprint(CpBoardReply *reply, uint32_t record);
/* Write a short object for one item of a net. */
void cp_board_out_item(CpBoardReply *reply, CpBoardRef ref);

#endif
