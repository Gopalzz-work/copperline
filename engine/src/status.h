#ifndef COPPERLINE_STATUS_H
#define COPPERLINE_STATUS_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"

/* Exit codes follow docs/architecture.md. */
typedef enum {
    CP_STATUS_OK = 0,
    CP_STATUS_INTERNAL = 1,
    CP_STATUS_INPUT = 2,
    CP_STATUS_GATE = 3,
    CP_STATUS_SCOPE = 4,
    CP_STATUS_TOOL = 5,
    CP_STATUS_TIMEOUT = 6,
    CP_STATUS_ENV = 7
} CpStatus;

typedef struct {
    CpStatus status;
    char category[24];
    char reason[40];
    char message[CP_ERROR_CAP];
    char recovery[CP_RECOVERY_CAP];
} CpError;

/* Append-only text builder with an explicit full-buffer state. */
typedef struct {
    char *data;
    size_t cap;
    size_t len;
    bool failed;
} CpText;

void cp_error_clear(CpError *error);
void cp_error_set(CpError *error, CpStatus status, const char *category,
                  const char *reason, const char *message, const char *recovery);
/* The same, but the new recovery also names each directory that the recovery of the
 * earlier error names. Use this for an error that can come after a failed removal.
 * The error must be clear or set before. */
void cp_error_replace(CpError *error, CpStatus status, const char *category,
                      const char *reason, const char *message, const char *recovery);
/* Name each directory that the recovery of another error names. */
void cp_error_keep_directories(CpError *error, const char *earlier);
/* The error cleanup_failed for a private directory that stays. The recovery names
 * the directory, then has the text next, and then names the directories of an
 * earlier error. */
void cp_error_cleanup(CpError *error, const char *category, const char *message,
                      const char *directory, const char *next);
/* Another error came first and stays. Its recovery also names the directory, one
 * time. */
void cp_error_add_directory(CpError *error, const char *directory);
void cp_text_init(CpText *text, char *data, size_t cap);
void cp_text_add(CpText *text, const char *value);
void cp_text_char(CpText *text, char value);
void cp_text_uint(CpText *text, unsigned long long value);

#endif
