#ifndef COPPERLINE_JSON_PULL_H
#define COPPERLINE_JSON_PULL_H

#include <stdbool.h>
#include <stddef.h>
#include "json_scan.h"

/* Read a JSON document that is too large for the document tree, in one pass
 * with the shared scanner. The first failure stays, so a caller can check it
 * one time after a list. */
enum {
    CP_JSON_PULL_TEXT = 4096,
    CP_JSON_PULL_BYTES = 33554432,
    CP_JSON_PULL_TOKENS = 4194304
};

typedef struct {
    CpJsonScanner scanner;
    CpJsonToken token;
    char text[CP_JSON_PULL_TEXT];
    bool failed;
    bool limit;
} CpJsonPull;

/* Read the first token of the document. */
bool cp_json_pull_init(CpJsonPull *pull, const char *text, size_t length);
bool cp_json_pull_fail(CpJsonPull *pull);
/* The current token must open an object. Then each call of
 * cp_json_pull_member gives the next name in text, and the caller reads its
 * value. It returns false at the end of the object and after a failure. */
bool cp_json_pull_object(CpJsonPull *pull);
bool cp_json_pull_member(CpJsonPull *pull);
bool cp_json_pull_array(CpJsonPull *pull);
/* Read the first token of the next item. */
bool cp_json_pull_item(CpJsonPull *pull);
/* Read the first token of the value of a member. */
bool cp_json_pull_value(CpJsonPull *pull);
/* Skip the value whose first token is the current token. */
bool cp_json_pull_skip(CpJsonPull *pull);
/* The current token is a string without a null character that fits in text. */
bool cp_json_pull_string(CpJsonPull *pull);
bool cp_json_pull_boolean(CpJsonPull *pull, bool *value);
bool cp_json_pull_unsigned(CpJsonPull *pull, unsigned *value);
/* Only white space can follow. */
bool cp_json_pull_finish(CpJsonPull *pull);
/* Set the bit of a known member. A repeated member is a failure. */
bool cp_json_pull_once(CpJsonPull *pull, unsigned *seen, unsigned bit);

#endif
