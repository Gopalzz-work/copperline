#ifndef COPPERLINE_STOP_H
#define COPPERLINE_STOP_H

#include <stdbool.h>

/* A request of the user or the system to stop: SIGINT, SIGTERM or SIGHUP on
 * POSIX, Ctrl+C or Ctrl+Break on Windows. Between watch and end, a request only
 * sets a flag, and each further one has no other effect. One process has one
 * watch at a time. A request that the caller ignores stays ignored. */
void cp_platform_stop_watch(void);
bool cp_platform_stop_asked(void);

/* Restore the earlier actions. The flag keeps its value. */
void cp_platform_stop_end(void);

#ifdef COPPERLINE_TEST_FAULTS
/* Send a request to this process. */
void cp_platform_stop_test(void);
#endif

#endif
