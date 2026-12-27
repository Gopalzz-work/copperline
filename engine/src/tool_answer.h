#ifndef COPPERLINE_TOOL_ANSWER_H
#define COPPERLINE_TOOL_ANSWER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_write.h"
#include "mcp_message.h"
#include "tool.h"

/* The result of one call. report is one JSON object without its line end. The
 * same bytes are the text and the structured content. picture is a PNG file, or
 * NULL. note is a second text, or NULL. */
typedef struct {
    const char *report;
    size_t length;
    const uint8_t *picture;
    size_t picture_size;
    const char *note;
    bool is_error;
} CpToolAnswer;

/* Write one message with the result of a call. */
void cp_tool_write_answer(CpSink *sink, const CpMcpId *id, CpMcpEra era,
                          const CpToolAnswer *answer);
/* Write the members of the result into an open object. */
void cp_tool_write_result(CpJsonWriter *w, CpSink *sink, const CpToolAnswer *answer);
/* Add the description of a tool to an open array. */
void cp_tool_write_schema(CpJsonWriter *w, const CpTool *tool);

#endif
