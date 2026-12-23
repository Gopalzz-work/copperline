#include "sink.h"

static void sink_init(CpSink *sink, FILE *out, char *data, size_t cap)
{
    if (sink == NULL) {
        return;
    }
    sink->out = out;
    sink->data = data;
    sink->cap = cap;
    sink->len = 0U;
    sink->emit = NULL;
    sink->context = NULL;
    sink->held = 0U;
    sink->failed = (bool)(out == NULL && data == NULL);
}

void cp_sink_file(CpSink *sink, FILE *out)
{
    sink_init(sink, out, NULL, 0U);
}

void cp_sink_buffer(CpSink *sink, char *data, size_t cap)
{
    sink_init(sink, NULL, data, cap);
}

void cp_sink_blocks(CpSink *sink, char *data, size_t cap, CpSinkEmit emit,
                    void *context)
{
    sink_init(sink, NULL, data, cap);
    if (sink != NULL) {
        sink->emit = emit;
        sink->context = context;
        sink->failed = (bool)(sink->failed || cap == 0U || emit == NULL);
    }
}

static bool emit_held(CpSink *sink)
{
    if (sink->held > 0U
        && !sink->emit(sink->context, sink->data, sink->held)) {
        sink->failed = true;
        return false;
    }
    sink->held = 0U;
    return true;
}

void cp_sink_char(CpSink *sink, char value)
{
    if (sink == NULL || sink->failed) {
        return;
    }
    if (sink->out != NULL) {
        if (fputc((int)(unsigned char)value, sink->out) == EOF) {
            sink->failed = true;
            return;
        }
    } else if (sink->emit != NULL) {
        if (sink->held == sink->cap && !emit_held(sink)) {
            return;
        }
        sink->data[sink->held] = value;
        sink->held++;
    } else if (sink->len < sink->cap) {
        sink->data[sink->len] = value;
    }
    sink->len++;
}

void cp_sink_text(CpSink *sink, const char *text)
{
    if (sink == NULL || text == NULL) {
        return;
    }
    for (size_t i = 0U; text[i] != '\0' && !sink->failed; ++i) {
        cp_sink_char(sink, text[i]);
    }
}

void cp_sink_bytes(CpSink *sink, const char *data, size_t len)
{
    if (sink == NULL || data == NULL) {
        return;
    }
    for (size_t i = 0U; i < len && !sink->failed; ++i) {
        cp_sink_char(sink, data[i]);
    }
}

bool cp_sink_flush(CpSink *sink)
{
    if (sink == NULL || sink->failed) {
        return false;
    }
    if (sink->emit != NULL) {
        return emit_held(sink);
    }
    if (sink->out != NULL && fflush(sink->out) != 0) {
        sink->failed = true;
        return false;
    }
    return true;
}

bool cp_sink_overflowed(const CpSink *sink)
{
    return (bool)(sink != NULL && sink->out == NULL && sink->emit == NULL
                  && sink->len > sink->cap);
}
