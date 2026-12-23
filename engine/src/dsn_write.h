#ifndef COPPERLINE_DSN_WRITE_H
#define COPPERLINE_DSN_WRITE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dsn_job.h"
#include "status.h"

/* Working memory of the writer. links needs one entry for each net and two for
 * each pad of the job. */
typedef struct {
    uint32_t *links;
    size_t capacity;
} CpDsnWork;

/* Write the job as a Specctra design file for Freerouting. Each footprint is at
 * the origin without a rotation, and its pads are at their board positions.
 * Locked copper has the type "protect": Freerouting keeps it and returns it, so
 * that cp_ses_check can compare it. The job must be accepted by
 * cp_dsn_job_check. */
bool cp_dsn_write(const CpDsnJob *job, const CpDsnWork *work, CpText *out,
                  CpError *error);

#endif
