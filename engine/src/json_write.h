#ifndef COPPERLINE_JSON_WRITE_H
#define COPPERLINE_JSON_WRITE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "sink.h"

enum {
    CP_JSON_WRITE_DEPTH = 16
};

/* Bounded JSON writer. The writer keeps the first failure, so the caller can
 * check the result one time at the end. */
typedef struct {
    CpSink file;
    CpSink *sink;
    bool failed;
    unsigned depth;
    bool used[CP_JSON_WRITE_DEPTH + 1];
    bool array[CP_JSON_WRITE_DEPTH + 1];
} CpJsonWriter;

void cp_json_write_init(CpJsonWriter *w, FILE *out);
/* Write to a sink of the caller. Do not copy the writer after this call. */
void cp_json_write_init_sink(CpJsonWriter *w, CpSink *sink);
/* key is NULL for an array item and for the root. */
void cp_json_write_object(CpJsonWriter *w, const char *key);
void cp_json_write_array(CpJsonWriter *w, const char *key);
void cp_json_write_end(CpJsonWriter *w);
/* Bytes that are not valid UTF-8 are written as the replacement character. */
void cp_json_write_text(CpJsonWriter *w, const char *key, const char *value);
/* Write null when value is empty. */
void cp_json_write_optional(CpJsonWriter *w, const char *key, const char *value);
void cp_json_write_uint(CpJsonWriter *w, const char *key,
                        unsigned long long value);
void cp_json_write_bool(CpJsonWriter *w, const char *key, bool value);
void cp_json_write_null(CpJsonWriter *w, const char *key);
/* Write value / 1000000 as an exact decimal number. */
void cp_json_write_micro(CpJsonWriter *w, const char *key, int64_t value);
/* Write bytes that the caller already checked as one JSON value. */
void cp_json_write_checked(CpJsonWriter *w, const char *key, const char *json, // NOLINT(bugprone-easily-swappable-parameters)
                           size_t len);
/* True when all containers are closed and all output succeeded. */
bool cp_json_write_finish(CpJsonWriter *w);

#endif
