#ifndef COPPERLINE_SINK_H
#define COPPERLINE_SINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* Take one block of output. Return false when the output failed. */
typedef bool (*CpSinkEmit)(void *context, const char *data, size_t len);

/* One output target for a report: a stream, a fixed buffer, or a fixed buffer
 * that the sink gives to emit each time that it is full. All report
 * writers use it, so each interface gives the same bytes. The sink keeps the
 * first output error. len counts all bytes, also those that do not fit in the
 * buffer, so a caller can report the exact size of an omitted report. */
typedef struct {
    FILE *out;
    char *data;
    size_t cap;
    size_t len;
    CpSinkEmit emit;
    void *context;
    size_t held;
    bool failed;
} CpSink;

void cp_sink_file(CpSink *sink, FILE *out);
void cp_sink_buffer(CpSink *sink, char *data, size_t cap);
void cp_sink_blocks(CpSink *sink, char *data, size_t cap, CpSinkEmit emit,
                    void *context);
void cp_sink_char(CpSink *sink, char value);
void cp_sink_text(CpSink *sink, const char *text);
void cp_sink_bytes(CpSink *sink, const char *data, size_t len);
/* Flush a stream, or emit the last block. Return false when an output operation failed. */
bool cp_sink_flush(CpSink *sink);
/* True when a buffer sink dropped bytes. */
bool cp_sink_overflowed(const CpSink *sink);

#endif
